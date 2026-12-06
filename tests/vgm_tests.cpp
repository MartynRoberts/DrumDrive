#include "vgm.hpp"
#include "vgm_audio.hpp"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct Energy {
    double left=0,right=0;
    void add(dd::Stereo sample) { left+=sample.left*sample.left; right+=sample.right*sample.right; }
};
Energy segment(dd::VgmPlayer& player,int frames) {
    Energy result;
    for (int i=0;i<frames;++i) result.add(player.tick());
    return result;
}
}

int main(int argc,char** argv) {
    if (argc!=2) return 2;
    namespace fs=std::filesystem;
    const auto path=fs::path(argv[1]);
    try {
        const auto plain=dd::readVgm(path/"native.vgm");
        const auto packed=dd::readVgm(path/"native.vgz");
        const auto& program=*plain.native;
        check(program.length==4968 && program.loop && program.loopSample==2668,"VGM timing and loop offset");
        check(program.fmClock==8000000 && program.psgClock==4000000,"header chip clocks");
        check(packed.native->events.size()==program.events.size(),"VGZ event tape");
        check(program.unsupported[0x51]==1,"unsupported chip write diagnostic");
        check(program.banks[0].blocks.size()==3,"PCM block boundaries");
        const auto& bytes=program.banks[0].bytes;
        check(bytes.size()==260 && bytes[256]==1 && bytes[259]==4,"compressed YM2612 bank decode");
        check(program.samples.size()>=2 && std::any_of(program.samples.begin(),program.samples.end(), [&] (const dd::VgmSample& item) { return item.bytes.front()==bytes[255] && item.bytes.size()==64; }),
            "extract reverse strided DAC fast stream");
        check(!program.samples.empty(),"DAC sample extraction");

        dd::VgmPlayer player;
        dd::VgmMix route;
        route.solo=1<<dd::vgmDacChannel;
        player.start(program,route);
        const auto pcm=segment(player,468);
        const auto dac=player.status();
        check(pcm.left==0 && pcm.right>0.01,"DAC uses channel six stereo routing");
        check(dac.dacReplayed==113 && dac.dacDisabled==1 && dac.dacDropped==0,"DAC direct/seek/stream accounting");
        segment(player,16);
        check(player.status().channels[0].keyMask==1,"individual operator key-on");
        route.solo=1;
        player.setMix(route);
        const auto before=segment(player,960);
        segment(player,24);
        const auto after=segment(player,970);
        check(before.left>.01 && before.right==0,"FM panning and output");
        check(after.left>0 && after.left<before.left*.6,"mid-note total level change");
        check(player.status().channels[0].frequency==0x2ff,"F-number update");

        route.solo=1<<6;
        dd::VgmPlayer isolated,unmuted;
        isolated.start(program,route);
        unmuted.start(program);
        const auto muteDelay=program.loopSample;
        segment(isolated,int(muteDelay)); segment(unmuted,int(muteDelay));
        const auto loud=segment(isolated,1300); segment(unmuted,1300);
        const auto quiet=segment(isolated,920); segment(unmuted,920);
        check(loud.left>0 && loud.right==0 && quiet.left<loud.left*.2,"PSG attenuation and panning");
        unmuted.setMix(route);
        for (int i=0;i<30;++i) {
            const auto a=unmuted.tick(), b=isolated.tick();
            check(a.left==b.left && a.right==b.right,"isolation must leave chip state untouched");
        }

        route.solo=1<<9;
        player.start(program,route);
        segment(player,int(program.loopSample));
        const auto noise=segment(player,1000);
        check(noise.left>0 && noise.right==0,"PSG noise activity");
        route.loop=true;
        player.setMix(route);
        segment(player,int(program.length-program.loopSample));
        check(player.status().loops==1 && player.active(),"loop continues with active chip state");

        const auto& clip=program.clips.at(plain.song.front().steps.front().notes.front().vgmClip);
        check(clip.initial.keys[0]==1 && clip.initial.fm[0][0xb4]==0x80,"authentic clip keeps key mask and stereo");
        player.startClip(program,clip);
        const auto hit=segment(player,900);
        check(hit.left>0 && hit.right==0,"authentic clip replays original register snapshot");
        auto invalid=dd::readVgmBytes(path/"native.vgm");
        invalid[0x1c]=0xff; invalid[0x1d]=0xff; invalid[0x1e]=0xff; invalid[0x1f]=0x7f;
        check(dd::decodeVgm(invalid).invalidLoop,"invalid loop diagnosed");
        invalid.resize(73);
        bool rejected=false;
        try {dd::decodeVgm(invalid);} catch (const std::exception&) {rejected=true;}
        check(rejected,"truncated command rejected");

        const auto timestamp=std::chrono::steady_clock::now().time_since_epoch().count();
        const auto wav=fs::temp_directory_path()/("drumdrive-native-"+std::to_string(timestamp)+".wav");
        const auto report=dd::renderVgmWav(program,wav,1);
        const auto fileSize=fs::file_size(wav);
        fs::remove(wav);
        check(report.frames==7268 && fileSize==44+4*report.frames,"WAV frame count and loop");
        check(report.playback.loops==1 && report.leftPeak>0 && report.rightPeak>0,"WAV stereo report");
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
    return 0;
}
