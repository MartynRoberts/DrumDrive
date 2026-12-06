#include "vgm.hpp"
#include "miniz.h"
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>

namespace dd {
namespace {
constexpr std::size_t maxSize=64*1024*1024;
constexpr double vgmRate=44100;
using Bytes=std::vector<uint8_t>;
unsigned little(const Bytes& data,std::size_t at,int count) {
    if (at>data.size() || count>data.size()-at) throw std::runtime_error("Truncated VGM data");
    unsigned result=0;
    for (int i=0;i<count;++i) result|=unsigned(data[at+i])<<(8*i);
    return result;
}
Bytes decompress(Bytes input) {
    if (input.size()<2 || input[0]!=0x1f || input[1]!=0x8b) return input;
    if (input.size()<18 || input[2]!=8 || (input[3]&0xe0)) throw std::runtime_error("Invalid VGZ gzip header");
    const auto footer=input.size()-8;
    const auto size=little(input,footer+4,4);
    if (size<0x40 || size>maxSize) throw std::runtime_error("Invalid VGZ decompressed size");
    std::size_t offset=10;
    const auto flags=input[3];
    if (flags&4) { const auto extra=little(input,offset,2); offset+=2+extra; }
    for (unsigned flag : {8u,16u}) if (flags&flag) {
        while (offset<footer && input[offset]) ++offset;
        ++offset;
    }
    if (flags&2) offset+=2;
    if (offset>=footer) throw std::runtime_error("Truncated VGZ gzip header");
    Bytes result(size);
    const auto length=tinfl_decompress_mem_to_mem(result.data(),size,input.data()+offset,footer-offset,0);
    if (length!=size || mz_crc32(0,result.data(),result.size())!=little(input,footer,4))
        throw std::runtime_error("Corrupt VGZ data");
    return result;
}
struct Gate {
    int instrument=-1, velocity=100, pitch=60;
    uint64_t start=0;
    Expression expression;
    VgmClip clip;
    bool open=false;
};
struct Parser {
    VgmVoiceState registers;
    std::array<Gate,10> gates{};
    std::array<bool,10> seen{};
    std::map<int,Track> tracks;
    uint64_t time=0;
    unsigned fmClock=7670454, psgClock=3579545, dacWrites=0, notes=0, activeEvent=0;
    bool dac=false;
    VgmImport result;

    float fmPitch(int channel) const {
        const auto& r=registers.fm[channel/3];
        const int c=channel%3, high=r[0xa4+c], fnum=(high&7)*256+r[0xa0+c];
        const auto hz=std::ldexp(fnum*fmClock/(144.0*2097152),high>>3&7);
        return hz>0?float(69+12*std::log2(hz/440)):0;
    }
    float psgPitch(int channel) const {
        const int period=channel==3?((registers.noise&3)==3?registers.period[2]:16<<(registers.noise&3)):registers.period[channel];
        return float(69+12*std::log2(psgClock/(32.0*std::max(period,1)*440)));
    }
    int patch(int channel) {
        const auto& r=registers.fm[channel/3];
        const int c=channel%3;
        FmPatch fm;
        fm.algorithmFeedback=r[0xb0+c]&0x3f;
        fm.modulation=r[0xb4+c]&0x37;
        fm.lfo=registers.fm[0][0x22]&15;
        for (int op=0;op<4;++op) for (int field=0;field<7;++field)
            fm.operators[op][field]=r[0x30+16*field+4*op+c];
        const auto found=std::find_if(result.instruments.begin(),result.instruments.end(),
            [&](const Instrument& i){return i.patch==fm;});
        if (found!=result.instruments.end()) return int(found-result.instruments.begin());
        if (result.instruments.size()>=253) return -1;
        result.instruments.push_back({"VGM FM "+std::to_string(result.instruments.size()+1)+
            " / ch "+std::to_string(channel+1),fm});
        return int(result.instruments.size()-1);
    }
    void open(int channel,int instrument,float pitch,int velocity) {
        auto& gate=gates[channel];
        gate={};
        gate.open=true;
        gate.start=time;
        gate.pitch=std::clamp(int(std::round(pitch)),0,127);
        gate.velocity=velocity;
        gate.instrument=instrument;
        gate.clip={registers,uint32_t(time),0,activeEvent+1,uint8_t(channel)};
        bend(channel,pitch);
    }
    void bend(int channel,float pitch) {
        auto& gate=gates[channel];
        if (gate.open) gate.expression.add({float((time-gate.start)/vgmRate),pitch-gate.pitch,0});
    }
    void close(int channel) {
        auto& gate=gates[channel];
        if (!gate.open) return;
        gate.open=false;
        if (notes>=250000) { result.clipLimitReached=true; return; }
        ++notes;
        auto& track=tracks[channel];
        if (track.steps.empty() && channel<6) track.instrument=gate.instrument;
        track.channel=channel<6?channel:channel-6;
        track.name=(channel<6?"VGM FM ":"VGM PSG ")+std::to_string(track.channel+1);
        track.engine=channel<6?Engine::Ym2612:Engine::Psg;
        const double start=gate.start/vgmRate, duration=std::max(0.01,(time-gate.start)/vgmRate);
        Note note{start,duration,gate.pitch,gate.velocity,0,0,gate.expression};
        if (channel<6) note.instrument=gate.instrument;
        if (channel==9) note.psgNoise=gate.instrument;
        gate.clip.end=uint32_t(std::min<uint64_t>(result.native->length,std::max(time,gate.start+1)));
        note.vgmClip=int(result.native->clips.size());
        result.native->clips.push_back(std::move(gate.clip));
        if (!track.steps.empty() && start==track.steps.back().time) track.steps.back().notes.push_back(note);
        else track.steps.push_back({start,{note}});
    }
    void fm(int port,unsigned address,unsigned value) {
        registers.fm[port][address]=uint8_t(value);
        if (!port && address==0x2b) {
            dac=(value&0x80)!=0;
            if (dac) close(5);
        } else if (!port && address==0x2a) ++dacWrites;
        if (!port && address==0x28 && (value&3)!=3) {
            const int channel=(value&3)+((value&4)?3:0);
            seen[channel]=true;
            close(channel);
            registers.keys[channel]=value>>4;
            if ((value&0xf0) && !(channel==5 && dac)) open(channel,patch(channel),fmPitch(channel),110);
        }
        if (address>=0xa0 && address<=0xa2) bend(port*3+int(address-0xa0),fmPitch(port*3+int(address-0xa0)));
    }
    void psg(unsigned value) {
        if (value&128) registers.psgLatch=(value>>4)&7;
        const auto latch=registers.psgLatch;
        const int channel=latch/2, index=channel+6;
        seen[index]=true;
        if (latch&1) {
            const int level=value&15;
            if (level==registers.attenuation[channel]) return;
            if (level==15) close(index);
            else if (registers.attenuation[channel]==15) {
                registers.attenuation[channel]=level;
                open(index,channel==3?registers.noise:-1,psgPitch(channel),int(127*std::pow(10.0,-level/10.0)));
            }
            registers.attenuation[channel]=level;
        } else if (channel==3) {
            if (gates[index].open) close(index);
            registers.noise=value&7;
            if (registers.attenuation[channel]<15) open(index,registers.noise,psgPitch(channel),int(127*std::pow(10.0,-registers.attenuation[channel]/10.0)));
        } else {
            if (value&128) registers.period[channel]=(registers.period[channel]&0x3f0)|(value&15);
            else registers.period[channel]=(registers.period[channel]&15)|((value&63)<<4);
            bend(index,psgPitch(channel));
            if (channel==2 && (registers.noise&3)==3) bend(9,psgPitch(3));
        }
    }
};
}
VgmBytes readVgmBytes(const std::filesystem::path& path) {
    const auto size=std::filesystem::file_size(path);
    if (size>maxSize) throw std::runtime_error("VGM input exceeds 64 MiB");
    std::ifstream stream(path,std::ios::binary);
    if (!stream) throw std::runtime_error("Cannot open VGM file");
    return decompress(Bytes{std::istreambuf_iterator<char>(stream),{}});
}
VgmImport readVgm(const std::filesystem::path& path) {
    Parser parser;
    auto& result=parser.result;
    result.native=std::make_shared<VgmProgram>(decodeVgm(readVgmBytes(path)));
    auto& native=*result.native;
    parser.fmClock=native.fmClock;
    parser.psgClock=native.psgClock;
    for (auto& port : parser.registers.fm) port[0xb4]=port[0xb5]=port[0xb6]=0xc0;
    for (const auto& e : native.events) {
        parser.time=e.sample;
        switch (e.op) {
            case VgmOp::Fm: parser.fm(e.a,e.b,e.c); break;
            case VgmOp::Psg: parser.psg(e.a); break;
            case VgmOp::StereoMask: parser.registers.psgPan=e.a; break;
            case VgmOp::Dac: ++parser.dacWrites; break;
            default: break;
        }
        ++parser.activeEvent;
    }
    parser.time=native.length;
    for (int i=0;i<10;++i) parser.close(i);
    for (auto& [channel,track] : parser.tracks) result.song.push_back(std::move(track));
    result.fmChannels=unsigned(std::count(parser.seen.begin(),parser.seen.begin()+6,true));
    result.psgChannels=unsigned(std::count(parser.seen.begin()+6,parser.seen.end(),true));
    result.dacWrites=parser.dacWrites;
    for (auto count : native.unsupported) result.ignoredCommands+=unsigned(count);
    return std::move(result);
}
}
