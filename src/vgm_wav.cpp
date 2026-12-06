#include "vgm_playback.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace dd {
AudioReport renderVgmWav(const VgmProgram& program,const std::filesystem::path& output,unsigned loops,const VgmMix& mix) {
    if (loops && !program.loop) throw std::runtime_error("VGM has no valid loop marker");
    const uint64_t frames=program.length+uint64_t(program.length-program.loopSample)*loops;
    if (frames>uint64_t(vgmSampleRate)*7200) throw std::runtime_error("WAV exceeds two hours");
    std::ofstream out(output,std::ios::binary);
    if (!out) throw std::runtime_error("Could not open WAV output");
    const auto le=[&](uint32_t value,int bytes) {
        for (int i=0;i<bytes;++i) out.put(char(value>>(8*i)));
    };
    const auto length=uint32_t(frames*4);
    out.write("RIFF",4); le(length+36,4); out.write("WAVEfmt ",8);
    le(16,4); le(1,2); le(2,2); le(vgmSampleRate,4); le(vgmSampleRate*4,4); le(4,2); le(16,2);
    out.write("data",4); le(length,4);
    VgmPlayer player;
    auto options=mix;
    options.loop=loops!=0;
    player.start(program,options);
    AudioReport report;
    report.frames=frames;
    auto pcm=[](float sample){return uint16_t(int16_t(std::lround(std::clamp(sample,-1.f,1.f)*32767)));};
    std::array<char,4096> buffer{};
    std::size_t pos=0;
    for (uint64_t i=0;i<frames;++i) {
        const auto s=player.tick();
        report.leftPeak=std::max(report.leftPeak,std::abs(s.left));
        report.rightPeak=std::max(report.rightPeak,std::abs(s.right));
        report.clipped+=std::abs(s.left)>1 || std::abs(s.right)>1;
        for (float side : {s.left,s.right}) {
            const auto value=pcm(side);
            buffer[pos++]=char(value);
            buffer[pos++]=char(value>>8);
        }
        if (pos==buffer.size()) { out.write(buffer.data(),std::streamsize(pos)); pos=0; }
    }
    out.write(buffer.data(),std::streamsize(pos));
    out.close();
    if (!out) throw std::runtime_error("Could not write complete WAV");
    options.loop=false;
    player.setMix(options);
    player.tick(); // consume terminal zero-wait writes when reporting counters
    report.playback=player.status();
    return report;
}
}
