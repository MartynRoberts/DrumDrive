#include "core.hpp"
#include "ymfm_opn.h"
#define TSF_NO_STDIO
#define TSF_IMPLEMENTATION
#include "tsf.h"
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace dd {
namespace {
constexpr unsigned fmClock=7670454;
constexpr double psgClock=3579545;
constexpr double sampleRate=48000;
constexpr int fontChannels=24;
double frequency(int pitch,float bend) { return 440.0*std::exp2((pitch-69+bend)/12.0); }
struct OPNVoice {
    ymfm::ymfm_interface interface;
    ymfm::ym2612 chip{interface};
    Stereo previous{}, current{};
    double phase=0;
    unsigned lastFrequency=0xffff;
    void reg(uint8_t address,uint8_t value) {
        chip.write_address(address);
        chip.write_data(value);
    }
    void pitch(double hz) {
        unsigned block=0;
        double fnum=hz*144*1048576/(fmClock*0.5);
        while (fnum>2047 && block<7) { fnum*=0.5; ++block; }
        const unsigned f=std::clamp(int(std::round(fnum)),0,2047);
        const unsigned value=(block<<11)|f;
        if (value==lastFrequency) return;
        lastFrequency=value;
        reg(0xa4,uint8_t(value>>8));
        reg(0xa0,uint8_t(f));
    }
    void attack(const Tone& tone) {
        chip.reset();
        lastFrequency=0xffff;
        phase=0;
        previous=current={};
        reg(0x22,tone.patch.lfo);
        reg(0xb0,tone.patch.algorithmFeedback);
        reg(0xb4,tone.pan|tone.patch.modulation);
        for (int op=0;op<4;++op)
            for (int field=0;field<7;++field)
                reg(uint8_t(0x30+field*16+4*op),tone.patch.operators[op][field]);
        pitch(frequency(tone.pitch,0));
        reg(0x28,0xf0);
    }
    Stereo tick() {
        phase+=chip.sample_rate(fmClock)/sampleRate;
        while (phase>=1) {
            ymfm::ym2612::output_data out;
            chip.generate(&out);
            previous=current;
            current={out.data[0]/32768.f,out.data[1]/32768.f};
            phase-=1;
        }
        return {float(previous.left+(current.left-previous.left)*phase),
            float(previous.right+(current.right-previous.right)*phase)};
    }
};
struct FontChannel {
    int pitch=60, step=0;
    unsigned frames=0, stopAt=0;
    Expression expression;
    bool active=false;
    float bend=0, modulation=0;
    int wheel=8192;
};
}

struct SoundFont::Data {
    tsf* font=nullptr;
    ~Data() { if (font) tsf_close(font); }
};
SoundFont::SoundFont(const std::filesystem::path& path) : data(std::make_unique<Data>()) {
    const auto size=std::filesystem::file_size(path);
    if (size<12 || size>128*1024*1024) throw std::runtime_error("SF2 must be between 12 bytes and 128 MiB");
    std::ifstream in(path,std::ios::binary);
    std::vector<char> bytes(size);
    if (!in.read(bytes.data(),std::streamsize(size)) || std::string_view(bytes.data(),4)!="RIFF" ||
        std::string_view(bytes.data()+8,4)!="sfbk") throw std::runtime_error("Expected a SoundFont 2 file");
    data->font=tsf_load_memory(bytes.data(),int(bytes.size()));
    auto* font=data->font;
    if (!font || tsf_get_presetcount(font)==0) throw std::runtime_error("SoundFont contains no playable presets");
    tsf_set_output(font,TSF_STEREO_INTERLEAVED,int(sampleRate),0);
    if (!tsf_set_max_voices(font,96)) throw std::runtime_error("Could not allocate SoundFont voices");
    for (int i=0;i<fontChannels;++i)
        if (!tsf_channel_set_presetindex(font,i,0)) throw std::runtime_error("Could not initialise SoundFont channels");
}
SoundFont::~SoundFont()=default;
int SoundFont::presetCount() const { return tsf_get_presetcount(data->font); }
const char* SoundFont::presetName(int index) const { return tsf_get_presetname(data->font,index); }
int SoundFont::presetIndex(int bank,int program) const { return tsf_get_presetindex(data->font,bank,program); }

struct Synth::Retro {
    std::array<OPNVoice,16> fm;
    std::unique_ptr<SoundFont> soundFont;
    std::array<FontChannel,fontChannels> channels{};
    static constexpr unsigned fontFrames=16;
    std::array<float,2*fontFrames> fontAudio{};
    unsigned fontPosition=fontFrames, nextChannel=0;
    void silence() {
        if (soundFont) {
            auto* font=soundFont->data->font;
            // The public MIDI all-sounds-off API applies a short fade. Panic drops every voice.
            for (int i=0;i<font->voiceNum;++i) tsf_voice_kill(&font->voices[i]);
        }
        channels.fill({});
        fontPosition=fontFrames;
    }
    void note(const Tone& tone) {
        if (!soundFont || tone.preset<0 || tone.preset>=soundFont->presetCount()) return;
        const int index=int(nextChannel++%channels.size());
        auto* font=soundFont->data->font;
        tsf_channel_sounds_off_all(font,index);
        tsf_channel_set_presetindex(font,index,tone.preset);
        tsf_channel_set_pitchrange(font,index,24);
        tsf_channel_set_pitchwheel(font,index,8192);
        tsf_channel_set_volume(font,index,tone.gain);
        tsf_channel_note_on(font,index,tone.pitch,std::clamp(tone.velocity,0.01f,1.f));
        channels[index]={tone.pitch,0,0,unsigned(tone.duration*sampleRate),tone.expression,true};
    }
    Stereo fontTick() {
        if (!soundFont) return {};
        if (fontPosition==fontFrames) {
            auto* font=soundFont->data->font;
            for (int i=0;i<fontChannels;++i) {
                auto& channel=channels[i];
                if (!channel.active) continue;
                while (channel.step<channel.expression.count &&
                    channel.frames>=channel.expression.points[channel.step].time*sampleRate) {
                    const auto point=channel.expression.points[channel.step++];
                    channel.bend=point.bend;
                    channel.modulation=point.modulation;
                }
                const auto vibrato=0.2*channel.modulation*std::sin(6.283185307179586*5.5*channel.frames/sampleRate);
                const auto wheel=std::clamp(int(8192+8192*(channel.bend+vibrato)/24),0,16383);
                if (channel.wheel!=wheel) { tsf_channel_set_pitchwheel(font,i,wheel); channel.wheel=wheel; }
                if (channel.frames>=channel.stopAt) {
                    tsf_channel_note_off(font,i,channel.pitch);
                    channel.active=false;
                }
                channel.frames+=fontFrames;
            }
            tsf_render_float(font,fontAudio.data(),fontFrames,0);
            fontPosition=0;
        }
        const auto index=2*fontPosition++;
        return {fontAudio[index],fontAudio[index+1]};
    }
};

Synth::Synth() : retro(std::make_unique<Retro>()) {}
Synth::~Synth()=default;
const SoundFont* Synth::font() const { return retro->soundFont.get(); }
void Synth::replaceFont(std::unique_ptr<SoundFont> font) {
    retro->silence();
    retro->soundFont=std::move(font);
    panic();
}
void Synth::play(Tone tone) {
    const auto at=head.load(std::memory_order_relaxed);
    if (at-tail.load(std::memory_order_acquire)==queue.size()) return;
    queue[at%queue.size()]={tone,generation.load(std::memory_order_relaxed)};
    head.store(at+1,std::memory_order_release);
}
void Synth::panic() { generation.fetch_add(1,std::memory_order_release); }

void Synth::render(float* output,int frames) { renderOutput(output,frames,false); }
void Synth::renderStereo(float* output,int frames) { renderOutput(output,frames,true); }
void Synth::renderOutput(float* output,int frames,bool stereo) {
    constexpr double sampleTime=1/sampleRate;
    constexpr double tau=6.283185307179586;
    const auto end=head.load(std::memory_order_acquire);
    const auto current=generation.load(std::memory_order_acquire);
    auto at=tail.load(std::memory_order_relaxed);
    if (seenGeneration!=current) {
        for (auto& v : voices) v.active=false;
        retro->silence();
        seenGeneration=current;
    }
    while (at!=end) {
        const auto request=queue[at++%queue.size()];
        if (request.generation!=current) continue;
        const auto& tone=request.tone;
        if (tone.engine==Engine::SoundFont) {
            retro->note(tone);
            continue;
        }
        const unsigned index=tone.engine==Engine::Ym2612 ? nextFm++%retro->fm.size() :
            retro->fm.size()+nextVoice++%(voices.size()-retro->fm.size());
        auto& v=voices[index];
        v={};
        v.tone=tone;
        v.frequency=frequency(tone.pitch,0);
        v.noise=0x8000;
        v.active=true;
        if (tone.engine==Engine::Ym2612) retro->fm[index].attack(tone);
    }
    tail.store(at,std::memory_order_release);
    const auto level=master.load(std::memory_order_relaxed);
    for (int i=0;i<frames;++i) {
        auto sum=retro->fontTick()*0.48f;
        for (unsigned index=0;index<voices.size();++index) {
            auto& v=voices[index];
            if (!v.active) continue;
            const auto& t=v.tone;
            if (v.age>=t.duration+t.release) { v.active=false; continue; }
            while (v.expressionIndex<t.expression.count && t.expression.points[v.expressionIndex].time<=v.age) {
                const auto point=t.expression.points[v.expressionIndex++];
                v.frequency=frequency(t.pitch,point.bend);
                v.modulation=point.modulation;
            }
            auto envelope=[&](double age)->double {
                if (age<t.attack) return age/t.attack;
                if (age<t.attack+t.decay) return 1-(1-t.sustain)*(age-t.attack)/t.decay;
                return t.sustain;
            };
            const double gain=v.age<t.duration ? envelope(v.age) : envelope(t.duration)*(1-(v.age-t.duration)/t.release);
            double signal=0, hz=v.frequency;
            hz*=1+0.012*v.modulation*std::sin(tau*5.5*v.age);
            if (t.engine==Engine::Ym2612) {
                auto& chip=retro->fm[index];
                if (!v.released && v.age>=t.duration) { chip.reg(0x28,0); v.released=true; }
                if (v.pitchFrames++%32==0) chip.pitch(hz);
                sum+=chip.tick()*float(gain*t.gain*0.6);
                v.age+=sampleTime;
                continue;
            } else if (t.engine==Engine::Psg) {
                const double divider=std::clamp(std::round(psgClock/(32*hz)),1.0,1023.0);
                hz=psgClock/(32*divider);
                if (t.psgNoise>=0) {
                    const unsigned control=unsigned(t.psgNoise);
                    if ((control&3)!=3) hz=psgClock/(512u<<(control&3));
                    if (v.phase+hz*sampleTime>=1) {
                        const auto feedback=(control&4)?((v.noise^(v.noise>>3))&1):(v.noise&1);
                        v.noise=(v.noise>>1)|(feedback<<15);
                    }
                    signal=(v.noise&1)?0.8:-0.8;
                } else signal=v.phase<0.5?0.8:-0.8;
            } else switch (t.voice) {
                case 0: signal=std::sin(tau*v.phase+2.3*std::exp(-v.age*4)*std::sin(tau*2*v.phase)); break;
                case 1: signal=v.phase<0.5?0.6:-0.6; break;
                case 2: signal=1-4*std::abs(v.phase-0.5); break;
                case 3: signal=v.phase<0.22?0.7:-0.35; break;
                case 4: signal=2*v.phase-1; break;
                case 5: hz=46+120*std::exp(-v.age*38); signal=std::sin(tau*v.phase)*std::exp(-v.age*13); break;
                case 8:
                    hz*=1+std::exp(-v.age*44)*.85;
                    signal=std::sin(tau*v.phase)*std::exp(-v.age*18);
                    break;
                default:
                    noise^=noise<<13; noise^=noise>>17; noise^=noise<<5;
                    signal=(double(noise)/2147483648.0-1)*std::exp(-v.age*(t.voice==6?20:55));
            }
            const auto sample=float(signal*gain*t.gain*0.3);
            if (t.pan&128) sum.left+=sample;
            if (t.pan&64) sum.right+=sample;
            v.phase+=hz*sampleTime;
            v.phase-=std::floor(v.phase);
            v.age+=sampleTime;
        }
        if (stereo) { output[i*2]=sum.left; output[i*2+1]=sum.right; }
        else output[i]=std::tanh((sum.left+sum.right)*0.5f*level);
    }
}
}
