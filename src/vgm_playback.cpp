#include "vgm_playback.hpp"
#include "ymfm_opn.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace dd {
namespace {
constexpr unsigned outputRate=48000;
constexpr float ymScale=128.f*64/(6*65*32768);
using Stems=std::array<Stereo,vgmChannels>;

// Preserve ymfm's OPN2 output scaling while exposing taps after one shared clock.
struct FmChip : ymfm::ym2612 {
    using ymfm::ym2612::ym2612;
    void generateStems(Stems& output) {
        m_fm.clock(fm_engine::ALL_CHANNELS);
        for (int i=0;i<6;++i) {
            output_data voice;
            voice.clear();
            if (i!=5 || !m_dac_enable) m_fm.output(voice,5,256,1<<i);
            const auto idle=dac_discontinuity(0);
            output[i]={(dac_discontinuity(voice.data[0])-idle)*ymScale,(dac_discontinuity(voice.data[1])-idle)*ymScale};
        }
        output[vgmDacChannel]={};
        if (m_dac_enable) {
            const int value=dac_discontinuity(int16_t(m_dac_data<<7)>>7);
            const float signal=(value-dac_discontinuity(0))*ymScale;
            if (m_fm.regs().ch_output_0(0x102)) output[vgmDacChannel].left=signal;
            if (m_fm.regs().ch_output_1(0x102)) output[vgmDacChannel].right=signal;
        }
    }
};
struct Psg {
    std::array<unsigned,4> counter{};
    std::array<bool,4> high{};
    std::array<float,16> volume{};
    unsigned lfsr=0, width=16, feedback=9, divider=16, phase=0;
    unsigned clock=0;
    uint8_t flags=0;
    Psg() {
        for (unsigned i=0;i<15;++i) volume[i]=0.125f*std::pow(10.f,-float(i)/10);
    }
    void reset(const VgmProgram& p) {
        counter.fill(0); high.fill(false);
        phase=0;
        width=p.psgWidth; feedback=p.psgFeedback;
        clock=p.psgClock; flags=p.psgFlags;
        divider=flags&8?2:16;
        lfsr=1u<<(width-1);
    }
    unsigned period(const VgmVoiceState& v,unsigned ch) const {
        const auto value=v.period[ch];
        return value?value:((flags&1)?1024:1);
    }
    void write(VgmVoiceState& v,uint8_t data) {
        if (data&128) v.psgLatch=(data>>4)&7;
        const auto latch=v.psgLatch;
        const auto channel=latch/2;
        if (latch&1) v.attenuation[channel]=data&15;
        else if (channel==3) {
            v.noise=data&7;
            lfsr=1u<<(width-1);
        } else if (data&128) v.period[channel]=(v.period[channel]&0x3f0)|(data&15);
        else v.period[channel]=(v.period[channel]&15)|((data&63)<<4);
    }
    void step(const VgmVoiceState& v) {
        for (unsigned ch=0;ch<3;++ch) {
            if (counter[ch]>0) --counter[ch];
            if (!counter[ch]) { counter[ch]=period(v,ch); high[ch]=!high[ch]; }
        }
        const auto control=v.noise&3;
        if (counter[3]>1) { --counter[3]; return; }
        counter[3]=control==3?period(v,2)*2:32u<<control;
        const auto bit=v.noise&4 ? std::popcount(lfsr&feedback)&1 : lfsr&1;
        lfsr=(lfsr>>1)|(bit<<(width-1));
        high[3]=(lfsr&1)!=0;
    }
    void render(const VgmVoiceState& v,Stems& stems) {
        if (!clock) return;
        std::array<float,4> accum{};
        const auto threshold=vgmSampleRate*divider;
        // Average over the integral chip clocks within this output interval.
        unsigned count=0;
        phase+=clock;
        do {
            if (phase>=threshold) { phase-=threshold; step(v); }
            for (unsigned ch=0;ch<4;++ch) accum[ch]+=high[ch]?1.f:-1.f;
            ++count;
        } while (phase>=threshold);
        const auto pan=(flags&4)?255:v.psgPan;
        for (unsigned ch=0;ch<4;++ch) {
            const auto signal=accum[ch]*volume[v.attenuation[ch]]/count*((flags&2)?-1:1);
            stems[ch+6]={pan&(1<<(ch+4))?signal:0,pan&(1<<ch)?signal:0};
        }
    }
};
struct Stream {
    uint32_t phase=0, rate=0, offset=0, count=0, position=0;
    uint8_t bank=0, stride=1, base=0;
    bool target=false, running=false, reverse=false, loop=false;
};
}

struct VgmPlayer::State {
    ymfm::ymfm_interface interface;
    FmChip fm{interface};
    Psg psg;
    const VgmProgram* program=nullptr;
    VgmMix mix;
    VgmVoiceState regs;
    VgmStatus result;
    Stems fmStems{};
    std::array<Stream,255> streams{};
    std::array<uint32_t,64> availableBytes{},availableBlocks{};
    // Bitset of running streams avoids scanning every possible ID on every sample.
    std::array<uint64_t,4> running{};
    uint32_t event=0, cursor=0, sample=0, end=0, fmPhase=0,fmRate=0, fraction=0;
    Stereo from{}, to{};
    bool playing=false, clip=false, primed=false;
    unsigned clipChannel=0, releaseFrames=0;
    double position=0, scale=1;

    void reset(const VgmProgram& p,const VgmMix& next) {
        program=&p; mix=next; result={}; regs={}; fmStems={};
        streams.fill({}); availableBytes.fill(0); availableBlocks.fill(0); running.fill(0);
        end=p.length;
        event=cursor=sample=fmPhase=fraction=0;
        from=to={};
        position=0; scale=1;
        playing=p.length>0; clip=primed=false; releaseFrames=0;
        fm.reset(); psg.reset(p);
        fmRate=fm.sample_rate(p.fmClock);
        for (auto& port : regs.fm) port[0xb4]=port[0xb5]=port[0xb6]=0xc0;
    }
    void writeFm(unsigned port,unsigned addr,uint8_t data) {
        regs.fm[port][addr]=data;
        if (port==0 && addr==0x28 && (data&3)!=3) regs.keys[(data&3)+((data&4)?3:0)]=data>>4;
        if (port==0 && addr==0x2a) regs.dac=data;
        fm.write(port*2,uint8_t(addr));
        fm.write(port*2+1,data);
    }
    void writeDac(uint8_t data) {
        if (regs.fm[0][0x2b]&128) ++result.dacReplayed;
        else ++result.dacDisabled;
        writeFm(0,0x2a,data);
    }
    void setRunning(unsigned id,bool active) {
        streams[id].running=active;
        const auto bit=uint64_t(1)<<(id%64);
        if (active) running[id/64]|=bit;
        else running[id/64]&=~bit;
    }
    void send(unsigned id) {
        auto& s=streams[id];
        const auto index=s.reverse?s.count-s.position-1:s.position;
        const auto address=uint64_t(s.offset)+uint64_t(index)*s.stride;
        if (s.target && s.bank<64 && address<availableBytes[s.bank])
            writeDac(program->banks[s.bank].bytes[std::size_t(address)]);
        else ++result.dacDropped;
        if (++s.position>=s.count) {
            if (s.loop) s.position=0;
            else setRunning(id,false);
        }
    }
    void startStream(unsigned id,uint32_t offset,unsigned mode,uint32_t length,uint32_t ceiling) {
        auto& s=streams[id];
        if (!s.target || !s.rate || s.bank>=64) {
            setRunning(id,false);
            ++result.dacDropped;
            return;
        }
        const uint64_t address=offset==0xffffffff?s.offset:uint64_t(offset)+s.base;
        s.offset=uint32_t(std::min<uint64_t>(address,0xffffffff));
        const auto available=std::min(ceiling,availableBytes[s.bank]);
        const uint64_t possible=address<available?1+(available-address-1)/s.stride:0;
        uint64_t count=0;
        switch (mode&15) {
            case 0: count=s.count; break;
            case 1: count=length; break;
            case 2: count=uint64_t(length)*s.rate/1000; break;
            case 3: count=possible; break;
            case 15: count=length/s.stride; break;
        }
        if (count>possible) result.dacDropped+=count-possible;
        s.count=uint32_t(std::min(count,possible));
        s.position=0;
        s.phase=vgmSampleRate;
        s.reverse=(mode&16)!=0;
        s.loop=(mode&128)!=0;
        setRunning(id,s.count>0);
        if (!s.count && !count) ++result.dacDropped;
    }
    void apply(const VgmEvent& e) {
        switch (e.op) {
            case VgmOp::Fm:
                if (!e.a && e.b==0x2a) writeDac(e.c);
                else writeFm(e.a,e.b,e.c);
                return;
            case VgmOp::Psg: psg.write(regs,e.a); return;
            case VgmOp::StereoMask: regs.psgPan=e.a; return;
            case VgmOp::Bank:
                availableBytes[e.a]=std::max(availableBytes[e.a],e.x);
                availableBlocks[e.a]=std::max(availableBlocks[e.a],e.y);
                return;
            case VgmOp::Seek: cursor=e.x; return;
            case VgmOp::Dac:
                if (cursor<availableBytes[0]) writeDac(program->banks[0].bytes[cursor++]);
                else {
                    ++result.dacDropped;
                    if (cursor!=std::numeric_limits<uint32_t>::max()) ++cursor;
                }
                return;
            default: break;
        }
        const unsigned id=e.a;
        if (id==255) {
            if (e.op==VgmOp::Stop) {
                for (unsigned i=0;i<streams.size();++i) setRunning(i,false);
            }
            return;
        }
        auto& s=streams[id];
        switch (e.op) {
            case VgmOp::Setup:
                setRunning(id,false);
                s.target=e.b==2 && e.c==0 && e.x==0x2a;
                s.rate=0;
                break;
            case VgmOp::Data: s.bank=e.b; s.stride=std::max(uint8_t(1),e.c); s.base=uint8_t(e.x); break;
            case VgmOp::Rate: s.rate=std::min(e.x,192000u); break;
            case VgmOp::Start: startStream(id,e.x,e.b,e.y,0xffffffff); break;
            case VgmOp::Stop: setRunning(id,false); break;
            case VgmOp::Fast:
                if (s.bank<64 && e.x<availableBlocks[s.bank]) {
                    const auto b=program->banks[s.bank].blocks[e.x];
                    startStream(id,b.offset,3|(e.b&16)|((e.b&1)<<7),0,b.offset+b.size);
                } else ++result.dacDropped;
                break;
            default: break;
        }
    }
    void runStreams() {
        for (unsigned word=0;word<running.size();++word) {
            auto ids=running[word];
            while (ids) {
                unsigned id=word*64+std::countr_zero(ids);
                ids&=ids-1;
                auto& s=streams[id];
                while (s.phase>=vgmSampleRate && s.running) { s.phase-=vgmSampleRate; send(id); }
                s.phase+=s.rate;
            }
        }
    }
    Stereo renderChips() {
        fmPhase+=fmRate;
        while (fmPhase>=vgmSampleRate) {
            fm.generateStems(fmStems);
            fmPhase-=vgmSampleRate;
        }
        Stems stems=fmStems;
        psg.render(regs,stems);
        Stereo output;
        for (unsigned i=0;i<stems.size();++i) {
            unsigned bit=1u<<i;
            if ((mix.mute&bit) || (mix.solo && !(mix.solo&bit))) continue;
            const auto bus=i<6?mix.fm:i==vgmDacChannel?mix.dac:mix.psg;
            output+=stems[i]*(mix.gain[i]*bus);
        }
        return output;
    }
    Stereo step() {
        if (!playing) return {};
        const auto target=clip?uint32_t(position):sample;
        if (clip && target>=end && clipChannel<6) {
            if (!releaseFrames) writeFm(0,0x28,uint8_t(clipChannel%3|(clipChannel>=3?4:0)));
            if (releaseFrames++<vgmSampleRate/5) return renderChips();
        }
        if (target>=end) {
            if (!clip) {
                while (event<program->events.size() && program->events[event].sample==end)
                    apply(program->events[event++]);
            }
            if (!clip && mix.loop && program->loop) {
                sample=program->loopSample;
                event=program->loopEvent;
                ++result.loops;
            } else { playing=false; result.position=end; return {}; }
        }
        const auto now=clip?target:sample;
        while (event<program->events.size() && program->events[event].sample<=now) apply(program->events[event++]);
        runStreams();
        const auto output=renderChips();
        result.position=now;
        if (clip) position+=1/scale;
        else ++sample;
        return output;
    }
};
VgmPlayer::VgmPlayer():state(std::make_unique<State>()) {}
VgmPlayer::~VgmPlayer()=default;
void VgmPlayer::start(const VgmProgram& p,const VgmMix& mix) { state->reset(p,mix); }
void VgmPlayer::startClip(const VgmProgram& p,const VgmClip& clip,float durationScale) {
    VgmMix mix;
    mix.solo=1u<<clip.channel;
    auto& s=*state;
    s.reset(p,mix);
    s.clip=true;
    s.clipChannel=clip.channel;
    s.scale=std::clamp(durationScale,.1f,4.f);
    s.position=clip.begin;
    s.event=clip.firstEvent;
    s.end=clip.end;
    s.regs=clip.initial;
    for (unsigned i=0;i<64;++i) {
        s.availableBytes[i]=uint32_t(p.banks[i].bytes.size());
        s.availableBlocks[i]=uint32_t(p.banks[i].blocks.size());
    }
    for (unsigned port=0;port<2;++port) {
        const auto& r=clip.initial.fm[port];
        for (unsigned a=0x30;a<0xa0;++a) s.writeFm(port,a,r[a]);
        for (unsigned a=0xb0;a<=0xb6;++a) s.writeFm(port,a,r[a]);
        for (unsigned a=0;a<3;++a) {
            s.writeFm(port,0xa4+a,r[0xa4+a]); s.writeFm(port,0xa0+a,r[0xa0+a]);
            s.writeFm(port,0xac+a,r[0xac+a]); s.writeFm(port,0xa8+a,r[0xa8+a]);
        }
    }
    for (auto a : {0x22u,0x24u,0x25u,0x26u,0x27u,0x2au,0x2bu,0x2cu})
        s.writeFm(0,a,clip.initial.fm[0][a]);
    for (unsigned i=0;i<6;++i) if (clip.initial.keys[i])
        s.writeFm(0,0x28,uint8_t((clip.initial.keys[i]<<4)|(i%3)|(i>=3?4:0)));
}
void VgmPlayer::stop() { state->playing=false; state->primed=false; state->program=nullptr; state->from=state->to={}; }
void VgmPlayer::setMix(const VgmMix& m) { state->mix=m; }
bool VgmPlayer::active() const { return state->playing; }
Stereo VgmPlayer::tick() { return state->step(); }
Stereo VgmPlayer::tick48k() {
    auto& s=*state;
    if (!s.primed) {
        s.from=s.step();
        s.to=s.step();
        s.primed=true;
    }
    const auto phase=float(s.fraction)/outputRate;
    const Stereo output{s.from.left+(s.to.left-s.from.left)*phase,s.from.right+(s.to.right-s.from.right)*phase};
    s.fraction+=vgmSampleRate;
    if (s.fraction>=outputRate) {
        s.fraction-=outputRate;
        s.from=s.to;
        s.to=s.step();
    }
    return output;
}
VgmStatus VgmPlayer::status() const {
    const auto& s=*state;
    auto result=s.result;
    if (!s.program) return result;
    const auto& r=s.regs;
    for (unsigned i=0;i<6;++i) {
        const auto port=i/3,c=i%3;
        const auto& regs=r.fm[port];
        const unsigned fnum=regs[0xa0+c]|((regs[0xa4+c]&7)<<8);
        const unsigned block=(regs[0xa4+c]>>3)&7;
        const unsigned tl=std::min({regs[0x40+c]&127,regs[0x44+c]&127,regs[0x48+c]&127,regs[0x4c+c]&127});
        result.channels[i]={float(std::ldexp(fnum*double(s.program->fmClock)/(144.0*2097152),block)),
            float(127-tl)/127,uint16_t(fnum),r.keys[i],uint8_t(regs[0xb0+c]&7),uint8_t(regs[0xb0+c]>>3&7),
            uint8_t(regs[0xb4+c]&0xc0),s.playing && r.keys[i]!=0 && (i!=5 || !(r.fm[0][0x2b]&128))};
        auto& patch=result.channels[i].patch;
        patch.algorithmFeedback=regs[0xb0+c]&63;
        patch.modulation=regs[0xb4+c]&0x37;
        patch.lfo=r.fm[0][0x22]&15;
        for (unsigned op=0;op<4;++op) for (unsigned field=0;field<7;++field)
            patch.operators[op][field]=regs[0x30+field*16+4*op+c];
    }
    for (unsigned i=0;i<4;++i) {
        const unsigned period=i==3?((r.noise&3)==3?s.psg.period(r,2):16u<<(r.noise&3)):s.psg.period(r,i);
        unsigned pan=r.psgPan;
        result.channels[i+6]={float(double(s.program->psgClock)/(32*period)),s.psg.volume[r.attenuation[i]]*8,
            uint16_t(period),0,0,0,uint8_t(((pan>>(i+4))&1)*128+((pan>>i)&1)*64),s.playing && r.attenuation[i]<15};
    }
    result.channels[vgmDacChannel]={0,float(std::abs(int(r.dac)-128))/128,r.dac,0,0,0,
        uint8_t(r.fm[1][0xb6]&0xc0),s.playing && (r.fm[0][0x2b]&128)!=0};
    return result;
}
}
