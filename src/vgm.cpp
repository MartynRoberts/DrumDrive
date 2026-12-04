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
    bool open=false;
};
struct Parser {
    std::array<std::array<uint8_t,256>,2> regs{};
    std::array<Gate,10> gates{};
    std::array<bool,10> seen{};
    std::array<int,3> divider{};
    std::array<int,4> atten{15,15,15,15};
    std::map<int,Track> tracks;
    uint64_t time=0;
    unsigned fmClock=7670454, psgClock=3579545, dacWrites=0, ignored=0, notes=0;
    int latch=0, noise=0;
    bool dac=false;
    VgmImport result;

    float fmPitch(int channel) const {
        const auto& r=regs[channel/3];
        const int c=channel%3, high=r[0xa4+c], fnum=(high&7)*256+r[0xa0+c];
        const auto hz=std::ldexp(fnum*fmClock/(144.0*2097152),high>>3&7);
        return hz>0?float(69+12*std::log2(hz/440)):0;
    }
    float psgPitch(int channel) const {
        const int period=channel==3?((noise&3)==3?divider[2]:16<<(noise&3)):divider[channel];
        return float(69+12*std::log2(psgClock/(32.0*std::max(period,1)*440)));
    }
    int patch(int channel) {
        const auto& r=regs[channel/3];
        const int c=channel%3;
        FmPatch fm;
        fm.algorithmFeedback=r[0xb0+c]&0x3f;
        fm.modulation=r[0xb4+c]&0x37;
        fm.lfo=regs[0][0x22]&15;
        for (int op=0;op<4;++op) for (int field=0;field<7;++field)
            fm.operators[op][field]=r[0x30+16*field+4*op+c];
        const auto found=std::find_if(result.instruments.begin(),result.instruments.end(),
            [&](const Instrument& i){return i.patch==fm;});
        if (found!=result.instruments.end()) return int(found-result.instruments.begin());
        if (result.instruments.size()>=253) throw std::runtime_error("VGM exceeds 253 unique FM patches");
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
        if (++notes>250000) throw std::runtime_error("VGM exceeds 250,000 notes");
        auto& track=tracks[channel];
        if (track.steps.empty() && channel<6) track.instrument=gate.instrument;
        track.channel=channel<6?channel:channel-6;
        track.name=(channel<6?"VGM FM ":"VGM PSG ")+std::to_string(track.channel+1);
        track.engine=channel<6?Engine::Ym2612:Engine::Psg;
        const double start=gate.start/vgmRate, duration=std::max(0.01,(time-gate.start)/vgmRate);
        Note note{start,duration,gate.pitch,gate.velocity,0,0,gate.expression};
        if (channel<6) note.instrument=gate.instrument;
        if (channel==9) note.psgNoise=gate.instrument;
        if (!track.steps.empty() && start==track.steps.back().time) track.steps.back().notes.push_back(note);
        else track.steps.push_back({start,{note}});
    }
    void fm(int port,unsigned address,unsigned value) {
        regs[port][address]=uint8_t(value);
        if (!port && address==0x2b) {
            dac=(value&0x80)!=0;
            if (dac) close(5);
        } else if (!port && address==0x2a) ++dacWrites;
        if (!port && address==0x28 && (value&3)!=3) {
            const int channel=(value&3)+((value&4)?3:0);
            seen[channel]=true;
            close(channel);
            if ((value&0xf0) && !(channel==5 && dac)) open(channel,patch(channel),fmPitch(channel),110);
        }
        if (address>=0xa0 && address<=0xa2) bend(port*3+int(address-0xa0),fmPitch(port*3+int(address-0xa0)));
    }
    void psg(unsigned value) {
        if (value&128) latch=(value>>4)&7;
        const int channel=latch/2, index=channel+6;
        seen[index]=true;
        if (latch&1) {
            const int level=value&15;
            if (level==atten[channel]) return;
            if (level==15) close(index);
            else if (atten[channel]==15)
                open(index,channel==3?noise:-1,psgPitch(channel),int(127*std::pow(10.0,-level/10.0)));
            atten[channel]=level;
        } else if (channel==3) {
            if (gates[index].open) close(index);
            noise=value&7;
            if (atten[channel]<15) open(index,noise,psgPitch(channel),int(127*std::pow(10.0,-atten[channel]/10.0)));
        } else {
            if (value&128) divider[channel]=(divider[channel]&0x3f0)|(value&15);
            else divider[channel]=(divider[channel]&15)|((value&63)<<4);
            bend(index,psgPitch(channel));
            if (channel==2 && (noise&3)==3) bend(9,psgPitch(3));
        }
    }
};
}
VgmImport readVgm(const std::filesystem::path& path) {
    const auto size=std::filesystem::file_size(path);
    if (size>maxSize) throw std::runtime_error("VGM input exceeds 64 MiB");
    std::ifstream stream(path,std::ios::binary);
    if (!stream) throw std::runtime_error("Cannot open VGM file");
    auto bytes=decompress(Bytes{std::istreambuf_iterator<char>(stream),{}});
    if (bytes.size()<0x40 || little(bytes,0,4)!=0x206d6756) throw std::runtime_error("Expected a VGM or VGZ file");
    const auto version=little(bytes,8,4), relative=little(bytes,0x34,4);
    const auto rawEnd=little(bytes,4,4);
    const auto end=rawEnd?std::size_t(rawEnd)+4:bytes.size();
    std::size_t at=(version>=0x150 && relative)?std::size_t(relative)+0x34:0x40;
    if (at<0x40 || at>=end || end>bytes.size()) throw std::runtime_error("Invalid VGM offsets");
    Parser parser;
    if (const auto rate=little(bytes,0x0c,4)&0x3fffffff) parser.psgClock=rate;
    if (const auto rate=little(bytes,0x2c,4)&0x3fffffff) parser.fmClock=rate;
    auto read=[&](int count) {
        if (std::size_t(count)>end-at) throw std::runtime_error("Truncated VGM command");
        const auto value=little(bytes,at,count);
        at+=count;
        return value;
    };
    auto skip=[&](unsigned count) {
        if (count>end-at) throw std::runtime_error("Truncated VGM command payload");
        at+=count;
    };
    unsigned wait62=735,wait63=882;
    bool ended=false;
    unsigned commands=0;
    while (at<end && !ended) {
        const auto cmd=read(1);
        if (++commands>8'000'000 || parser.time>vgmRate*7200)
            throw std::runtime_error("VGM exceeds analysis limits");
        switch (cmd) {
            case 0x50: parser.psg(read(1)); break;
            case 0x52: case 0x53: {
                const auto address=read(1);
                parser.fm(int(cmd-0x52),address,read(1));
                break;
            }
            case 0x61: parser.time+=read(2); break;
            case 0x62: parser.time+=wait62; break;
            case 0x63: parser.time+=wait63; break;
            case 0x64: {
                const auto target=read(1), value=read(2);
                if (target==0x62) wait62=value;
                else if (target==0x63) wait63=value;
                else throw std::runtime_error("Invalid VGM wait override");
                break;
            }
            case 0x66: ended=true; break;
            case 0x67: {
                if (read(1)!=0x66) throw std::runtime_error("Invalid VGM data block");
                read(1);
                skip(read(4)&0x7fffffff);
                break;
            }
            case 0x68: skip(11); ++parser.ignored; break;
            case 0x90: case 0x91: skip(4); ++parser.ignored; break;
            case 0x92: skip(5); ++parser.ignored; break;
            case 0x93: skip(10); ++parser.ignored; break;
            case 0x94: skip(1); ++parser.ignored; break;
            case 0x95: skip(4); ++parser.ignored; break;
            default:
                if (cmd>=0x70 && cmd<=0x7f) parser.time+=(cmd&15)+1;
                else if (cmd>=0x80 && cmd<=0x8f) { parser.time+=cmd&15; ++parser.dacWrites; }
                else {
                    if (cmd>=0x30 && cmd<=0x4f) skip(cmd>=0x40 && cmd<=0x4e && version>=0x161?2:1);
                    else if ((cmd>=0x51 && cmd<=0x5f) || (cmd>=0xa0 && cmd<=0xbf)) skip(2);
                    else if (cmd>=0xc0 && cmd<=0xdf) skip(3);
                    else if (cmd>=0xe0) skip(4);
                    else throw std::runtime_error("Unsupported VGM command "+std::to_string(cmd));
                    ++parser.ignored;
                }
        }
    }
    if (!ended) throw std::runtime_error("VGM end command missing");
    for (int i=0;i<10;++i) parser.close(i);
    auto& result=parser.result;
    for (auto& [key, track] : parser.tracks) result.song.push_back(std::move(track));
    result.fmChannels=unsigned(std::count(parser.seen.begin(),parser.seen.begin()+6,true));
    result.psgChannels=unsigned(std::count(parser.seen.begin()+6,parser.seen.end(),true));
    result.dacWrites=parser.dacWrites;
    result.ignoredCommands=parser.ignored;
    if (result.song.empty() && !result.dacWrites) throw std::runtime_error("No supported YM2612 or PSG activity in VGM");
    return std::move(result);
}
}
