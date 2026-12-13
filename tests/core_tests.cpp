#include "core.hpp"
#include "vgm.hpp"
#include <numeric>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace dd;
void check(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}
int main(int argc,char** argv) {
    if (argc!=2) return 2;
    const auto temp = std::filesystem::temp_directory_path() /
        ("drumdrive-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directory(temp);
        BeatTransport beats;
        check(beats.hit(24000) && beats.currentBeat()==1 && beats.frames(30000)==24000,"first together beat");
        check(beats.hit(48000) && !beats.hit(72000),"one early hit is buffered");
        beats.advance(24000);
        check(beats.currentBeat()==2 && beats.position()==24000 && beats.active(),"queued beat follows on the same playhead");
        beats.advance(24000);
        beats.advance(999);
        check(!beats.active() && beats.position()==48000,"waiting freezes the playhead");
        check(beats.hit(76000) && beats.lastResume()==48000,"next hit resumes without rewinding");
        MidiTiming timing;
        auto song=readMidi(argv[1],&timing);
        check(timing.beatEnd(1)==24000,"MIDI tempo drives the beat grid");
        timing.tempos.push_back({timing.division,0.5,1.0/timing.division});
        check(timing.beatEnd(2)==72000,"beat grid follows a MIDI tempo change");
        const auto fixtures=std::filesystem::path(argv[1]).parent_path().parent_path()/"tests"/"fixtures";
        const auto expression=readMidi(fixtures/"expression.mid")[0].steps[0].notes[0];
        check(expression.program==40 && expression.expression.count==2 &&
            std::abs(expression.expression.points[1].time-.25f)<.001f &&
            std::abs(expression.expression.points[1].bend-1)<.001f &&
            expression.expression.points[0].modulation>.7f,"MIDI program, bend and modulation");
        auto vgm=readVgm(fixtures/"original.vgm");
        auto vgz=readVgm(fixtures/"original.vgz");
        check(vgm.fmChannels==1 && vgm.psgChannels==1 && vgm.dacWrites==1 && vgm.song.size()==2 &&
            vgm.instruments.size()==1 && vgm.instruments[0].patch==vgz.instruments[0].patch,"VGM/VGZ chip and patch analysis");
        const auto& vgmNote=vgm.song[0].steps[0].notes[0];
        check(std::abs(vgmNote.duration-.2)<.001 && vgmNote.expression.count>=2,"VGM note duration and bend");
        saveBank(temp/"patch.ddfm",vgm.instruments);
        check(loadBank(temp/"patch.ddfm")[0].patch==vgm.instruments[0].patch,"FM bank round trip");
        check(song.size()==3,"demo channels");
        check(song[2].steps.front().notes.size()==3,"chord grouping");
        check(std::abs(song[0].steps[1].time-.25)<.001,"preview tempo");
        check(song[0].steps[0].notes[0].duration>0,"note duration");
        const auto malformed=temp/"invalid.mid";
        { std::ofstream out(malformed); out<<"MThd"; }
        bool rejected=false;
        try { readMidi(malformed); } catch (const std::exception&) { rejected=true; }
        check(rejected,"truncated MIDI accepted");
        check(midiHit(0x99,36,110) && !midiHit(0x89,36,110) && !midiHit(0x99,36,0)
            && !midiHit(0x99,200,110),"MIDI note-on validation");

        Settings settings;
        for (int i=0;i<3;++i) settings.pads[i].track=i;
        settings.pads[0].first=1;
        settings.pads[0].last=2;
        Sequencer sequence;
        std::vector<int> played;
        const auto play=[&](const Pad&,const Note& note){played.push_back(note.pitch);};
        sequence.advance(0,song,settings,play);
        sequence.advance(0,song,settings,play);
        check(played.size()==2 && played[0]==played[1],"loop section");
        check(sequence.position(0,false)==2 && sequence.position(1,false)==0,"independent sequences");
        settings.pads[0].loop=false;
        sequence.advance(0,song,settings,play);
        check(played.size()==2,"non-looping sequence");
        sequence.reset();
        check(sequence.position(0,false)==0,"reset sequence");
        settings.sync=true;
        played.clear();
        sequence.advance(1,song,settings,play);
        check(played.size()==5 && sequence.position(2,true)==1,"synchronised chord playback");

        settings.midi[0]=9*128+36;
        check(boundAction(settings.keys,4)==0 && boundAction(settings.midi,9*128+36)==0,
            "keyboard and MIDI dispatch to the same pad");
        settings.master=.42f;
        std::string path="a song.mid";
        settings.mode=Mode::Hybrid;
        settings.soundFont="bank.sf2";
        settings.instruments.push_back(vgm.instruments[0]);
        settings.pads[0].engine=Engine::Ym2612;
        settings.pads[0].instrument=int(settings.instruments.size()-1);
        settings.pads[1].engine=Engine::SoundFont;
        settings.pads[1].fontPreset=42;
        save(temp/"session.ddsong",settings,path,false);
        Settings restored;
        std::string restoredPath;
        load(temp/"session.ddsong",restored,restoredPath,false);
        check(restoredPath==path && restored.sync && restored.master==settings.master &&
            restored.pads[0].first==1 && restored.midi[0]==settings.midi[0],"session round trip");
        check(restored.mode==Mode::Hybrid && restored.soundFont==settings.soundFont &&
            restored.pads[0].engine==Engine::Ym2612 && restored.pads[1].fontPreset==42 &&
            restored.instruments.back().patch==settings.instruments.back().patch,"sound settings round trip");
        {
            const auto v1=temp/"legacy.ddsong";
            std::ofstream out(v1);
            out<<"DRUMDRIVE-SESSION 1\n";
            for (auto key : Settings().keys) out<<key<<" -1\n";
            out<<"0\n\"legacy.mid\"\n0 0.5 4\n";
            for (int i=0;i<padCount;++i) out<<"-1 0 0 0 0 0 0.7 1 0.004 0.12 0.55 0.09 0 1\n";
            out.close();
            auto previous=restored;
            std::string legacyPath;
            load(v1,previous,legacyPath,false);
            check(previous.mode==Mode::StandardMidi && previous.soundFont.empty() &&
                previous.pads[0].engine==Engine::Legacy && legacyPath=="legacy.mid","legacy session migration");
        }
        settings.keys[0]=99;
        save(temp/"layout.ddmap",settings,path,true);
        load(temp/"layout.ddmap",restored,restoredPath,true);
        check(restored.keys[0]==99 && restoredPath==path,"mapping profile round trip");
        settings.keys[1]=99;
        save(temp/"conflict.ddmap",settings,path,true);
        rejected=false;
        try {load(temp/"conflict.ddmap",restored,restoredPath,true);}
        catch (const std::exception&) {rejected=true;}
        check(rejected && restored.keys[1]!=99,"mapping conflict");

        Synth synth;
        synth.play({0,60});
        synth.play({1,67});
        std::array<float,1024> output{};
        synth.render(output.data(),int(output.size()));
        check(std::any_of(output.begin(),output.end(),[](float n){return std::abs(n)>.001f;}),"audio output");
        check(std::all_of(output.begin(),output.end(),[](float n){return std::isfinite(n) && std::abs(n)<=1;}),"clipping protection");
        synth.panic();
        synth.render(output.data(),int(output.size()));
        check(std::all_of(output.begin(),output.end(),[](float n){return n==0;}),"panic");
        const auto signal=[&] {
            synth.render(output.data(),int(output.size()));
            const auto [lo,hi]=std::minmax_element(output.begin(),output.end());
            return *hi-*lo;
        };
        Tone fm{0,69,.8f,.25f,.001f,.03f,1,.08f};
        fm.engine=Engine::Ym2612;
        fm.patch=vgm.instruments[0].patch;
        synth.play(fm);
        check(signal()>.01f,"YM2612 audio output");
        int crossings=0;
        const auto center=std::accumulate(output.begin(),output.end(),0.f)/output.size();
        for (std::size_t i=1;i<output.size();++i) crossings+=output[i-1]<=center && output[i]>center;
        check(crossings>=8 && crossings<=11,"YM2612 A4 pitch");
        synth.panic();
        Tone psg=fm;
        psg.engine=Engine::Psg;
        synth.play(psg);
        check(signal()>.05f,"SN76489 tone");
        synth.panic();
        psg.psgNoise=4;
        synth.play(psg);
        check(signal()>.05f,"SN76489 noise");
        synth.panic();
        auto font=std::make_unique<SoundFont>(fixtures/"original.sf2");
        check(font->presetCount()==1 && font->presetIndex(0,0)==0,"SoundFont preset index");
        synth.replaceFont(std::move(font));
        Tone sf=fm;
        sf.engine=Engine::SoundFont;
        sf.preset=0;
        synth.play(sf);
        check(signal()>.01f,"SoundFont audio output");
        std::array<float,512> stereo{};
        synth.renderStereo(stereo.data(),256);
        double left=0,right=0;
        for (unsigned i=0;i<stereo.size();i+=2) {
            left+=stereo[i]*stereo[i]; right+=stereo[i+1]*stereo[i+1];
        }
        check(left>0.001 && right<left*.01,"SoundFont stereo pan");
        synth.play(fm);
        check(signal()>.01f,"hybrid playback");
        synth.panic();
        check(signal()==0,"hybrid panic");
        std::filesystem::remove_all(temp);
    } catch (const std::exception& e) {
        std::filesystem::remove_all(temp);
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
