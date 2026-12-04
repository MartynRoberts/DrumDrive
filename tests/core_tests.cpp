#include "core.hpp"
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
        auto song=readMidi(argv[1]);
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
        save(temp/"session.ddsong",settings,path,false);
        Settings restored;
        std::string restoredPath;
        load(temp/"session.ddsong",restored,restoredPath,false);
        check(restoredPath==path && restored.sync && restored.master==settings.master &&
            restored.pads[0].first==1 && restored.midi[0]==settings.midi[0],"session round trip");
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
        std::filesystem::remove_all(temp);
    } catch (const std::exception& e) {
        std::filesystem::remove_all(temp);
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
