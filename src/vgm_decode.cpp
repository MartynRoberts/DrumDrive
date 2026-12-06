#include "vgm_playback.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace dd {
namespace {
constexpr uint32_t limit=vgmSampleRate*7200;
struct Reader {
    const VgmBytes& bytes;
    std::size_t at=0,end=0;
    uint32_t read(unsigned n) {
        if (at>end || n>end-at) throw std::runtime_error("Truncated VGM command");
        uint32_t result=0;
        for (unsigned i=0;i<n;++i) result|=uint32_t(bytes[at++])<<(8*i);
        return result;
    }
    std::size_t skip(uint32_t n) {
        if (n>end-at) throw std::runtime_error("Truncated VGM command payload");
        const auto start=at;
        at+=n;
        return start;
    }
};
}
VgmProgram decodeVgm(const VgmBytes& bytes,bool extract) {
    const auto field=[&](std::size_t at,unsigned size){return Reader{bytes,at,bytes.size()}.read(size);};
    if (bytes.size()<0x40 || field(0,4)!=0x206d6756) throw std::runtime_error("Expected a VGM or VGZ file");
    const auto version=field(8,4), relative=field(0x34,4);
    const auto rawEnd=field(4,4);
    const auto end=rawEnd?std::size_t(rawEnd)+4:bytes.size();
    const auto start=(version>=0x150 && relative)?std::size_t(relative)+0x34:0x40;
    if (start<0x40 || start>=end || end>bytes.size()) throw std::runtime_error("Invalid VGM offsets");
    Reader in{bytes,start,end};
    VgmProgram result;
    const auto fm=version>=0x110?field(0x2c,4):0;
    const auto psg=field(0xc,4);
    result.fmClock=fm&0x3fffffff;
    result.psgClock=psg&0x3fffffff;
    if (version>=0x110 && (fm&0x80000000)) ++result.unsupportedHeaders; // YM3438 flag
    result.dualFm=(fm&0x40000000)!=0;
    result.dualPsg=(psg&0x40000000)!=0;
    if (psg&0x80000000) ++result.unsupportedHeaders;
    if (version>=0x110) {
        if (const auto feedback=field(0x28,2)) result.psgFeedback=uint16_t(feedback);
        if (const auto width=field(0x2a,1)) result.psgWidth=uint8_t(std::clamp(width,1u,31u));
        if (version>=0x151) result.psgFlags=uint8_t(field(0x2b,1));
    }
    // Header clock offsets for known chips outside the Mega Drive pair.
    for (auto offset : {0x10,0x38,0x40,0x44,0x48,0x4c,0x50,0x54,0x58,0x5c,0x60,0x64,
            0x68,0x6c,0x70,0x74,0x80,0x84,0x88,0x8c,0x90,0x98,0x9c,0xa0,0xa4,0xa8,0xac,
            0xb0,0xb4,0xb8,0xc0,0xc4,0xc8,0xcc,0xd0,0xd8,0xdc,0xe0,0xe4,0xe8})
        if ((offset==0x10 || version>=0x151) && std::size_t(offset+4)<=start && field(offset,4))
            ++result.unsupportedHeaders;
    const auto loop=field(0x1c,4);
    const auto loopOffset=loop?std::size_t(loop)+0x1c:0;
    uint32_t time=0;
    unsigned wait62=735, wait63=882, commands=0;
    bool ended=false, hasFm=false, hasPsg=false;
    auto event=[&](VgmOp op,unsigned a=0,unsigned b=0,unsigned c=0,uint32_t x=0,uint32_t y=0) {
        result.events.push_back({time,op,uint8_t(a),uint8_t(b),uint8_t(c),x,y});
    };
    auto read=[&](unsigned n=1){return in.read(n);};
    while (in.at<in.end && !ended) {
        if (in.at==loopOffset) {
            result.loop=true;
            result.loopSample=time;
            result.loopEvent=uint32_t(result.events.size());
        }
        unsigned cmd=read();
        if (++commands>8'000'000 || time>limit) throw std::runtime_error("VGM exceeds playback limits");
        ++result.supported;
        switch (cmd) {
            case 0x4f: event(VgmOp::StereoMask,read()); hasPsg=true; break;
            case 0x50: event(VgmOp::Psg,read()); hasPsg=true; break;
            case 0x52: case 0x53: {
                const auto addr=read();
                event(VgmOp::Fm,cmd-0x52,addr,read()); hasFm=true; break;
            }
            case 0x61: time+=read(2); break;
            case 0x62: time+=wait62; break;
            case 0x63: time+=wait63; break;
            case 0x64: {
                const auto target=read(), value=read(2);
                if (target==0x62) wait62=value;
                else if (target==0x63) wait63=value;
                else throw std::runtime_error("Invalid VGM wait override");
                break;
            }
            case 0x66: ended=true; break;
            case 0x67: {
                if (read()!=0x66) throw std::runtime_error("Invalid VGM data block");
                const auto bank=read(), length=read(4)&0x7fffffff;
                const auto offset=in.skip(length);
                if (bank>=result.banks.size()) { ++result.unsupported[cmd]; --result.supported; break; }
                auto& dest=result.banks[bank];
                const auto address=uint32_t(dest.bytes.size());
                dest.blocks.push_back({address,length});
                dest.bytes.insert(dest.bytes.end(),bytes.begin()+offset,bytes.begin()+offset+length);
                event(VgmOp::Bank,bank,0,0,address+length,uint32_t(dest.blocks.size()));
                break;
            }
            case 0xe0: event(VgmOp::Seek,0,0,0,read(4)); break;
            case 0x90: {
                const auto id=read(), chip=read(), port=read(), address=read();
                if (chip!=2 || port!=0 || address!=0x2a) { ++result.unsupported[cmd]; --result.supported; }
                event(VgmOp::Setup,id,chip,port,address);
                break;
            }
            case 0x91: {
                const auto id=read(),bank=read(),stride=read(),base=read();
                event(VgmOp::Data,id,bank,stride,base); break;
            }
            case 0x92: {
                const auto id=read(),rate=read(4);
                event(VgmOp::Rate,id,0,0,rate); break;
            }
            case 0x93: {
                const auto id=read(),offset=read(4),mode=read(),length=read(4);
                event(VgmOp::Start,id,mode,0,offset,length); break;
            }
            case 0x94: event(VgmOp::Stop,read()); break;
            case 0x95: {
                const auto id=read(),block=read(2),flags=read();
                event(VgmOp::Fast,id,flags,0,block); break;
            }
            default:
                if (cmd>=0x70 && cmd<=0x7f) time+=(cmd&15)+1;
                else if (cmd>=0x80 && cmd<=0x8f) { event(VgmOp::Dac); time+=cmd&15; hasFm=true; }
                else {
                    if (cmd==0x68) in.skip(11);
                    else if (cmd>=0x30 && cmd<=0x4e) in.skip(cmd>=0x40 && version>=0x161?2:1);
                    else if ((cmd>=0x51 && cmd<=0x5f) || (cmd>=0xa0 && cmd<=0xbf)) in.skip(2);
                    else if (cmd>=0xc0 && cmd<=0xdf) in.skip(3);
                    else if (cmd>=0xe1) in.skip(4);
                    else throw std::runtime_error("Unsupported VGM command "+std::to_string(cmd));
                    ++result.unsupported[cmd]; --result.supported;
                }
        }
    }
    if (!ended || time>limit) throw std::runtime_error("Missing or out-of-range VGM end");
    result.length=time;
    if (result.loopSample>=time) result.loop=false;
    result.invalidLoop=loop && !result.loop;
    if (!result.fmClock && hasFm) result.fmClock=7670454;
    if (!result.psgClock && hasPsg) result.psgClock=3579545;
    if (result.fmClock>50'000'000 || result.psgClock>20'000'000)
        throw std::runtime_error("VGM Mega Drive clock values exceed playback limits");
    if (!result.fmClock && !result.psgClock) throw std::runtime_error("VGM has no supported Mega Drive chip activity");
    if (extract) {
        // A PCM seek or stream block is often the start of a reusable unsigned PCM phrase.
        struct Run { unsigned bank; uint32_t start,end,rate; uint8_t pan; };
        std::vector<Run> runs;
        std::array<uint8_t,256> banks{};
        std::array<uint32_t,256> rates{};
        uint32_t cursor=0,begin=0,t0=0,last=0;
        uint8_t pan=0xc0;
        bool dac=false,run=false;
        auto add=[&](unsigned bank,uint32_t from,uint32_t to,uint32_t rate,uint8_t stereo) {
            if (to>from && to-from>=32 && to-from<=2'000'000 && rate>=1000 && rate<=192000 &&
                bank<result.banks.size() && to<=result.banks[bank].bytes.size() && runs.size()<4096)
                runs.push_back({bank,from,to,rate,stereo});
        };
        auto close=[&] {
            if (run && last>t0 && cursor>begin)
                add(0,begin,cursor,uint32_t(uint64_t(cursor-begin-1)*vgmSampleRate/(last-t0)),pan);
            run=false;
        };
        for (const auto& e : result.events) switch (e.op) {
            case VgmOp::Fm:
                if (!e.a && e.b==0x2b) { close(); dac=(e.c&128)!=0; }
                if (e.a && e.b==0xb6) { close(); pan=e.c&0xc0; }
                break;
            case VgmOp::Seek: close(); cursor=e.x; break;
            case VgmOp::Dac:
                if (dac && cursor<result.banks[0].bytes.size()) {
                    if (run && e.sample-last>200) close();
                    if (!run) { begin=cursor; t0=e.sample; run=true; }
                    last=e.sample;
                }
                if (cursor!=std::numeric_limits<uint32_t>::max()) ++cursor;
                break;
            case VgmOp::Data: banks[e.a]=e.b; break;
            case VgmOp::Rate: rates[e.a]=e.x; break;
            case VgmOp::Fast: {
                const auto bank=banks[e.a];
                if (bank<result.banks.size() && e.x<result.banks[bank].blocks.size()) {
                    const auto block=result.banks[bank].blocks[e.x];
                    add(bank,block.offset,block.offset+block.size,rates[e.a],pan);
                }
                break;
            }
            default: break;
        }
        close();
        std::size_t total=0;
        for (const auto& r : runs) {
            const auto& bytesInBank=result.banks[r.bank].bytes;
            const auto first=bytesInBank.begin()+r.start, lastByte=bytesInBank.begin()+r.end;
            const auto& samples=result.samples;
            if (std::any_of(samples.begin(),samples.end(),[&](const VgmSample& s) {
                return s.rate==r.rate && s.bytes.size()==r.end-r.start && std::equal(first,lastByte,s.bytes.begin());
            })) continue;
            total+=r.end-r.start;
            if (samples.size()>=128 || total>8*1024*1024) break;
            result.samples.push_back({{first,lastByte},r.rate,r.pan});
        }
    }
    return result;
}
}
