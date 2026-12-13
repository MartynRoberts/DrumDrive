#include "core.hpp"
#include "vgm.hpp"
#include "vgm_audio.hpp"
#include <cmath>
#include <cctype>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <RtMidi.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dd;
std::filesystem::path fromUtf8(std::string_view path) {
    return std::filesystem::path(std::u8string(path.begin(),path.end()));
}
std::string utf8Path(const std::filesystem::path& path) {
    const auto value=path.u8string();
    return {value.begin(),value.end()};
}
const char* actions[] = {"Pad 1","Pad 2","Pad 3","Pad 4","Pad 5","Pad 6","Pad 7","Pad 8",
    "Reset","Panic","Preview / stop","Next section","Next song","Mute selected"};
const char* modes[]={"Standard MIDI","Custom SoundFont","Mega Drive hardware","VGM Creative Performance","Hybrid",
    "Original VGM","VGM Channel Solo","VGM Authentic Performance","Play Together"};
const char* engines[]={"Standard","YM2612 FM","SN76489 PSG","SoundFont"};
const char* presets[] = {"Drive FM","8-bit square","8-bit triangle","64 pulse","64 saw"};
struct FileChoice { int operation; std::string path; };
struct Preview { double time; Tone tone; };
struct BeatNote { uint64_t frame; Tone tone; };
struct AudioGuard {
    SDL_AudioStream* stream;
    explicit AudioGuard(SDL_AudioStream* audio):stream(audio) {
        if (stream && !SDL_LockAudioStream(stream)) throw std::runtime_error(SDL_GetError());
    }
    ~AudioGuard() { if (stream) SDL_UnlockAudioStream(stream); }
};
struct App {
    Settings settings;
    Sequencer sequencer;
    Synth synth;
    std::shared_ptr<VgmProgram> native;
    VgmAudio vgmAudio;
    std::atomic<bool> mono{false};
    std::atomic<float> leftPeak{0}, rightPeak{0};
    std::atomic<uint64_t> clipped{0};
    Song song;
    MidiTiming midiTiming;
    BeatTransport together;
    std::vector<BeatNote> beatNotes;
    std::size_t beatNote=0;
    uint64_t togetherLength=0;
    bool togetherEngaged=false;
    Uint64 lastTempoTap=0;
    std::string source, status = "Choose a pad or play its assigned key.";
    std::filesystem::path root;
    std::vector<std::string> songs;
    std::vector<Preview> preview;
    std::size_t previewIndex = 0;
    Uint64 previewStart = 0;
    std::array<Uint64,padCount> flash{};
    std::unique_ptr<RtMidiIn> input;
    int midiPort = -1, learnKey = -1, learnMidi = -1;
    std::string midiName;
    std::mutex mutex;
    std::deque<std::pair<int,int>> hits;
    std::deque<FileChoice> files;
    SDL_AudioStream* audio = nullptr;
    SDL_AudioDeviceID audioId = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    SDL_Window* window = nullptr;
    bool mapping=false, help=false, dialogOpen=false, instrumentEditor=false;
    int editedInstrument=0, auditionPitch=60;
    bool inspector=false;
    int activeSolo=0;
    std::string vgmReport;

    static void SDLCALL audioCallback(void* data, SDL_AudioStream* stream, int bytes, int) {
        auto& app=*static_cast<App*>(data);
        std::array<float,512> buffer;
        const float master=app.synth.master.load(std::memory_order_relaxed);
        const bool mono=app.mono.load(std::memory_order_relaxed);
        float leftPeak=0,rightPeak=0;
        uint64_t clipped=0;
        app.vgmAudio.acceptHits();
        for (int remaining=bytes/int(2*sizeof(float));remaining>0;) {
            const int frames=std::min(remaining,int(buffer.size()/2));
            const auto sounding=app.togetherEngaged?app.renderBeat(buffer.data(),frames):frames;
            if (!app.togetherEngaged) app.synth.renderStereo(buffer.data(),frames);
            for (int i=0;i<frames;++i) {
                const auto native=app.togetherEngaged?Stereo{}:app.vgmAudio.tick();
                float left=i<sounding?(buffer[2*i]+native.left)*master:0;
                float right=i<sounding?(buffer[2*i+1]+native.right)*master:0;
                if (mono) left=right=(left+right)*0.5f;
                leftPeak=std::max(leftPeak,std::abs(left));
                rightPeak=std::max(rightPeak,std::abs(right));
                clipped+=std::abs(left)>1 || std::abs(right)>1;
                buffer[2*i]=std::clamp(left,-1.f,1.f);
                buffer[2*i+1]=std::clamp(right,-1.f,1.f);
            }
            if (!SDL_PutAudioStreamData(stream,buffer.data(),frames*2*sizeof(float))) break;
            remaining-=frames;
        }
        app.leftPeak.store(leftPeak,std::memory_order_relaxed);
        app.rightPeak.store(rightPeak,std::memory_order_relaxed);
        app.clipped.fetch_add(clipped,std::memory_order_relaxed);
    }
    int renderBeat(float* buffer,int frames) {
        int rendered=0;
        while (rendered<frames && together.active()) {
            auto count=together.frames(frames-rendered);
            auto* out=buffer+2*rendered;
            if (native) {
                for (unsigned i=0;i<count;++i) {
                    const auto audio=vgmAudio.arrangement.tick48k();
                    out[2*i]=audio.left;
                    out[2*i+1]=audio.right;
                }
            } else {
                const auto position=together.position();
                synth.renderStereo(out,0);
                while (beatNote<beatNotes.size() && beatNotes[beatNote].frame<=position)
                    synth.startTone(beatNotes[beatNote++].tone);
                if (beatNote<beatNotes.size()) count=unsigned(std::min<uint64_t>(count,beatNotes[beatNote].frame-position));
                synth.renderStereo(out,int(count));
            }
            const auto fromResume=together.position()-together.lastResume();
            const auto toEnd=together.boundary()-together.position();
            if (fromResume<96 || (!together.buffered() && toEnd<count+96)) {
                for (unsigned i=0;i<count;++i) {
                    const auto fadeOut=together.buffered()?1.f:float(toEnd-i-1)/96;
                    const auto gain=std::min({1.f,float(fromResume+i)/96,fadeOut});
                    out[2*i]*=gain;
                    out[2*i+1]*=gain;
                }
            }
            together.advance(count);
            rendered+=int(count);
        }
        return rendered;
    }
    void openAudio(SDL_AudioDeviceID id) {
        const SDL_AudioSpec spec{SDL_AUDIO_F32,2,48000};
        auto* next = SDL_OpenAudioDeviceStream(id,&spec,audioCallback,this);
        if (!next) { status=SDL_GetError(); return; }
        if (audio) SDL_DestroyAudioStream(audio);
        audio = next;
        audioId = id;
        if (!SDL_ResumeAudioStreamDevice(audio)) status = SDL_GetError();
    }
    static void midiCallback(double, std::vector<unsigned char>* bytes, void* data) {
        if (bytes->size()!=3 || !midiHit((*bytes)[0],(*bytes)[1],(*bytes)[2])) return;
        auto& app=*static_cast<App*>(data);
        std::scoped_lock lock(app.mutex);
        if (app.hits.size()<512) app.hits.emplace_back(((*bytes)[0]&15)*128+(*bytes)[1],(*bytes)[2]);
    }
    void connect(int port) {
        if (!input) return;
        try {
            input->closePort();
            midiPort=-1;
            midiName.clear();
            if (port >= 0) {
                auto name = input->getPortName(port);
                input->openPort(port,"DrumDrive input");
                midiPort=port;
                midiName=std::move(name);
                status="Connected " + midiName;
            }
        } catch (const std::exception& e) { status=e.what(); }
    }
    void stop() {
        preview.clear(); previewIndex=0;
        const AudioGuard guard(audio);
        together={};
        togetherEngaged=false;
        vgmAudio.stop();
        synth.panic();
        if (audio) SDL_ClearAudioStream(audio);
    }
    void setNative(std::shared_ptr<VgmProgram> program) {
        const AudioGuard guard(audio);
        vgmAudio.setProgram(program.get());
        native.swap(program);
    }
    bool originalPlaying() {
        const AudioGuard guard(audio);
        return !togetherEngaged && vgmAudio.arrangement.active();
    }
    void playOriginal(bool solo,bool toggle=true) {
        if (!native) return;
        const auto wasPlaying=originalPlaying();
        stop();
        if (toggle && wasPlaying) return;
        const AudioGuard guard(audio);
        auto mix=settings.vgmMix;
        if (solo) mix.solo=1u<<activeSolo;
        vgmAudio.arrangement.start(*native,mix);
    }
    static std::string extension(const std::string& file) {
        auto value=utf8Path(fromUtf8(file).extension());
        for (auto& c : value) c=char(std::tolower(static_cast<unsigned char>(c)));
        return value;
    }
    static int addInstrument(InstrumentBank& bank,const Instrument& i) {
        const auto found=std::find_if(bank.begin(),bank.end(),[&](const Instrument& entry){return entry.patch==i.patch;});
        if (found!=bank.end()) return int(found-bank.begin());
        if (bank.size()>=256) throw std::runtime_error("FM bank is full (256 presets).");
        bank.push_back(i);
        return int(bank.size()-1);
    }
    VgmImport scanVgm(const std::string& path,InstrumentBank& bank) {
        auto analysis=readVgm(fromUtf8(path));
        auto next=bank;
        std::vector<int> ids;
        for (const auto& i : analysis.instruments) {
            const auto found=std::find_if(next.begin(),next.end(),[&](const Instrument& patch){return patch.patch==i.patch;});
            ids.push_back(found!=next.end()?int(found-next.begin()):next.size()<256?addInstrument(next,i):-1);
        }
        for (auto& track : analysis.song) {
            if (track.instrument>=0) track.instrument=ids.at(track.instrument);
            for (auto& step : track.steps) for (auto& note : step.notes)
                if (note.instrument>=0) note.instrument=ids.at(note.instrument);
        }
        bank=std::move(next);
        vgmReport=std::to_string(analysis.fmChannels)+" FM channels, "+std::to_string(analysis.psgChannels)+
            " PSG channels, "+std::to_string(analysis.instruments.size())+" patches, "+
            std::to_string(analysis.dacWrites)+" direct/cursor DAC instructions, "+
            std::to_string(analysis.native->supported)+" supported commands, "+
            std::to_string(analysis.ignoredCommands)+" unsupported commands and "+
            std::to_string(analysis.native->samples.size())+" percussion candidates.";
        if (analysis.clipLimitReached) vgmReport+=" The pad arrangement reached its note limit.";
        return analysis;
    }
    void swapFont(std::unique_ptr<SoundFont> font) {
        stop();
        const AudioGuard guard(audio);
        synth.replaceFont(std::move(font));
    }
    void loadFont(const std::string& path) {
        auto next=std::make_unique<SoundFont>(fromUtf8(path));
        swapFont(std::move(next));
        settings.soundFont=path;
        for (auto& p : settings.pads) p.fontPreset=-1;
        if (settings.mode!=Mode::PlayTogether) settings.mode=Mode::SoundFont;
        status="SoundFont loaded.";
    }
    void import(std::string path,InstrumentBank* sessionBank=nullptr) {
        const auto suffix=extension(path);
        const bool vgm=suffix==".vgm" || suffix==".vgz";
        VgmImport imported;
        if (vgm) imported=scanVgm(path,sessionBank?*sessionBank:settings.instruments);
        MidiTiming timing;
        auto next=vgm?std::move(imported.song):readMidi(fromUtf8(path),&timing);
        stop();
        setNative(std::move(imported.native));
        if (settings.mode!=Mode::PlayTogether) {
            if (vgm) settings.mode=Mode::OriginalVgm;
            else if (settings.mode>=Mode::OriginalVgm || settings.mode==Mode::Vgm) settings.mode=Mode::StandardMidi;
        }
        midiTiming=std::move(timing);
        song=std::move(next);
        source=std::move(path);
        if (std::find(songs.begin(),songs.end(),source)==songs.end()) songs.push_back(source);
        sequencer.reset();
        for (int i=0; i<padCount; ++i) {
            auto& pad=settings.pads[i];
            pad.first=pad.last=0;
            pad.sample=-1;
            if (vgm) pad.drum=0;
            pad.track=i<int(song.size())?i:-1;
            if (vgm && pad.track>=0) {
                const auto& track=song[pad.track];
                pad.engine=track.engine;
                if (track.instrument>=0) pad.instrument=-1;
            }
        }
        status=vgm?vgmReport:"Loaded "+std::to_string(song.size())+" track/channel groups.";
    }
    void demo() {
        import(utf8Path(root/"assets"/"night-circuit.mid"));
        const auto second=utf8Path(root/"assets"/"blue-shift.mid");
        if (std::find(songs.begin(),songs.end(),second)==songs.end()) songs.push_back(second);
        settings.pads[0].voice=0;
        settings.pads[1].voice=2;
        settings.pads[2].voice=3;
        for (int i=0;i<3;++i) settings.pads[i].drum=i+1;
        for (int i=3;i<padCount;++i) settings.pads[i].drum=(i-3)%3+1;
    }
    Engine engine(const Pad& pad,const Track* track,Mode mode) const {
        switch (mode) {
            case Mode::PlayTogether: case Mode::StandardMidi: return synth.font()?Engine::SoundFont:Engine::Legacy;
            case Mode::SoundFont: return Engine::SoundFont;
            case Mode::MegaDrive: return pad.engine==Engine::Psg?Engine::Psg:Engine::Ym2612;
            case Mode::OriginalVgm: case Mode::VgmSolo: case Mode::VgmAuthentic:
            case Mode::Vgm: return track && track->engine==Engine::Psg?Engine::Psg:Engine::Ym2612;
            case Mode::Hybrid: return pad.engine;
        }
        return Engine::Legacy;
    }
    Tone tone(const Pad& pad,const Note& note,const Track* track=nullptr,bool converted=false) {
        const auto mode=converted && settings.mode==Mode::PlayTogether?Mode::Vgm:settings.mode;
        Tone sound{pad.voice,std::clamp(note.pitch+pad.transpose,0,127),pad.gain*note.velocity/127,
            float(std::clamp(note.duration*pad.duration,0.01,120.0)),pad.attack,pad.decay,pad.sustain,pad.release};
        sound.expression=note.expression;
        for (unsigned i=0;i<sound.expression.count;++i) sound.expression.points[i].time*=pad.duration;
        sound.engine=engine(pad,track,mode);
        if (sound.engine==Engine::SoundFont) {
            if (const auto* font=synth.font()) {
                const int bank=font->presetIndex(note.bank,note.program);
                const int general=font->presetIndex(0,note.program);
                sound.preset=mode!=Mode::StandardMidi && mode!=Mode::PlayTogether?pad.fontPreset:-1;
                if (sound.preset<0 || sound.preset>=font->presetCount()) sound.preset=bank>=0?bank:general>=0?general:0;
                sound.gain=pad.gain;
                sound.velocity=note.velocity/127.f;
            } else sound.engine=Engine::Legacy;
        } else if (sound.engine==Engine::Ym2612) {
            int suggested=note.instrument;
            if (suggested<0) {
                // Original patches in this bank are ordered brass, bass, and keys.
                const auto family=note.program/8;
                suggested=family==4?1:family<=2 || family==5 || family==11?2:0;
            }
            const auto requested=pad.instrument<0?suggested:pad.instrument;
            const auto instrument=requested>=0 && requested<int(settings.instruments.size())?requested:0;
            sound.patch=settings.instruments[instrument].patch;
        } else if (sound.engine==Engine::Psg && track) sound.psgNoise=note.psgNoise;
        if (track && track->channel==9 && track->engine==Engine::Legacy && sound.engine!=Engine::SoundFont) {
            const bool kick=note.pitch==35 || note.pitch==36;
            const bool snare=note.pitch==37 || note.pitch==38 || note.pitch==39 || note.pitch==40;
            const bool hat=note.pitch==42 || note.pitch==44 || note.pitch==46;
            const bool openHat=note.pitch==46;
            const int voice=kick?5:snare?6:hat?7:8;
            const float drumLength=kick?.25f:snare?.18f:openHat?.2f:hat?.08f:.15f;
            if (mode==Mode::MegaDrive || mode==Mode::Vgm) {
                sound.engine=Engine::Psg;
                sound.psgNoise=kick?1:snare?4:hat?7:-1;
                sound.pitch=hat?88:note.pitch;
                sound.duration=std::min(sound.duration,drumLength);
            } else if (mode==Mode::StandardMidi || sound.engine==Engine::Legacy) {
                sound={voice,note.pitch,sound.gain,std::min(sound.duration,drumLength),.002f,.09f,.4f,openHat?.09f:.04f};
            }
        }
        return sound;
    }
    void playPreview(int group,bool forceConverted=false) {
        if (native && !forceConverted && (settings.mode==Mode::PlayTogether || settings.mode==Mode::OriginalVgm || settings.mode==Mode::VgmSolo || settings.mode==Mode::VgmAuthentic)) {
            if (group>=0 && group<int(song.size())) {
                const auto& track=song[group];
                activeSolo=track.channel+(track.engine==Engine::Psg?6:0);
                playOriginal(true,false);
            } else playOriginal(settings.mode==Mode::VgmSolo);
            return;
        }
        const bool active=previewIndex<preview.size();
        stop();
        if (active && group<0) return;
        for (int i=0;i<int(song.size());++i) {
            if (group>=0 && i!=group) continue;
            Pad preset;
            const auto& track=song[i];
            preset.voice=track.channel%5;
            preset.engine=track.engine;
            preset.instrument=-1;
            const auto found=std::find_if(settings.pads.begin(),settings.pads.end(),[&](const Pad& pad){return pad.track==i;});
            if (found!=settings.pads.end() && (settings.mode!=Mode::PlayTogether || forceConverted)) preset=*found;
            if (preset.mute) continue;
            for (const auto& step : track.steps) for (const auto& note : step.notes) {
                auto sound=tone(preset,note,&track,forceConverted && bool(native));
                if (native && note.vgmClip>=0) sound.pan=clipPan(note);
                preview.push_back({note.start,sound});
            }
        }
        std::stable_sort(preview.begin(),preview.end(),[](const auto& a,const auto& b){return a.time<b.time;});
        previewStart=SDL_GetTicks();
    }
    uint8_t clipPan(const Note& note) const {
        const auto& clip=native->clips[note.vgmClip];
        if (clip.channel<6) return clip.initial.fm[clip.channel/3][0xb4+clip.channel%3]&0xc0;
        const auto ch=clip.channel-6;
        return uint8_t(((clip.initial.psgPan>>(ch+4))&1)*128+((clip.initial.psgPan>>ch)&1)*64);
    }
    void hitTogether() {
        if (!native && song.empty()) return;
        bool restart=!togetherEngaged;
        if (!restart) {
            const AudioGuard guard(audio);
            restart=!together.active() && (native?!vgmAudio.arrangement.active():together.position()>=togetherLength);
        }
        if (restart) {
            stop();
            // Prepare the arrangement outside the audio callback, from every imported track.
            std::vector<BeatNote> notes;
            uint64_t end=0;
            if (!native) {
                for (const auto& track : song) {
                    Pad preset;
                    preset.voice=track.channel%5;
                    for (const auto& step : track.steps) for (const auto& note : step.notes) {
                        const auto sound=tone(preset,note,&track);
                        end=std::max(end,performanceFrame(note.start+sound.duration+sound.release));
                        notes.push_back({performanceFrame(note.start),sound});
                    }
                }
                std::stable_sort(notes.begin(),notes.end(),[](const auto& a,const auto& b){return a.frame<b.frame;});
            }
            const AudioGuard guard(audio);
            beatNotes.swap(notes);
            beatNote=0;
            togetherLength=end;
            if (native) vgmAudio.arrangement.start(*native,settings.vgmMix);
            togetherEngaged=true;
        }
        const AudioGuard guard(audio);
        auto end=native?together.boundary()+performanceFrame(60.0/settings.vgmBpm):
            std::min(togetherLength,std::max(together.boundary()+1,midiTiming.beatEnd(together.nextBeat())));
        together.hit(end);
    }
    void action(int index,int velocity) {
        if (index<0) return;
        if (index<padCount) {
            flash[index]=SDL_GetTicks();
            if (settings.mode==Mode::PlayTogether) { hitTogether(); return; }
            const auto& pad=settings.pads[index];
            const bool authentic=native && settings.mode>=Mode::OriginalVgm;
            if (native && pad.sample>=0 && !pad.mute) vgmAudio.trigger(pad.sample,pad.gain*(authentic && !pad.authenticVelocity?1.f:velocity/127.f),1,true);
            if (pad.drum && !pad.mute && !authentic)
                synth.play({pad.drum+4,60,pad.gain*velocity/127,0.24f,0.002f,0.08f,0.65f,0.05f});
            sequencer.advance(index,song,settings,[&](const Pad& current,const Note& note){
                if (authentic && note.vgmClip>=0) {
                    vgmAudio.trigger(note.vgmClip,current.gain*(current.authenticVelocity?velocity/127.f:1.f),
                        current.authenticDuration?current.duration:1.f);
                    return;
                }
                auto sound=tone(current,note,&song[current.track]);
                if (native && note.vgmClip>=0) sound.pan=clipPan(note);
                if (sound.engine==Engine::SoundFont) sound.velocity*=velocity/127.f;
                else sound.gain*=velocity/127.f;
                synth.play(sound);
            });
            return;
        }
        auto& pad=settings.pads[settings.selected];
        switch (index) {
            case 8: sequencer.reset(); if (settings.mode==Mode::PlayTogether) stop(); break;
            case 9: stop(); break;
            case 10: playPreview(-1); break;
            case 11:
                if (pad.track>=0 && pad.track<int(song.size())) {
                    const auto size=int(song[pad.track].steps.size());
                    pad.first=pad.last==0 || pad.last>=size ? 0 : pad.last;
                    pad.last=std::min(size,pad.first+8);
                    sequencer.reset();
                }
                break;
            case 12:
                if (!songs.empty()) {
                    auto it=std::find(songs.begin(),songs.end(),source);
                    const auto next=it==songs.end() || ++it==songs.end()?songs.front():*it;
                    import(next);
                }
                break;
            case 13: pad.mute=!pad.mute; break;
        }
    }
    void dispatch(std::array<int,actionCount>& bindings,int& learn,int value,int velocity) {
        const auto assigned=boundAction(bindings,value);
        if (learn>=0) {
            if (assigned>=0 && assigned!=learn) status=std::string("Already assigned to ")+actions[assigned]+". Clear it or choose another.";
            else {
                bindings[learn]=value;
                status=std::string("Assigned ")+actions[learn];
                learn=-1;
            }
        } else action(assigned,velocity);
    }
    static void SDLCALL fileCallback(void* data,const char* const* paths,int) {
        std::unique_ptr<std::pair<App*,int>> context(static_cast<std::pair<App*,int>*>(data));
        auto& app=*context->first;
        std::scoped_lock lock(app.mutex);
        app.files.push_back({context->second,paths && paths[0]?paths[0]:""});
    }
    void dialog(int op) {
        if (dialogOpen) return;
        dialogOpen=true;
        static const SDL_DialogFileFilter songFilter{"MIDI, VGM and VGZ files","mid;midi;vgm;vgz"};
        static const SDL_DialogFileFilter sessionFilter{"DrumDrive sessions","ddsong"};
        static const SDL_DialogFileFilter profileFilter{"Mapping profiles","ddmap"};
        static const SDL_DialogFileFilter sf2Filter{"SoundFont 2","sf2"};
        static const SDL_DialogFileFilter vgmFilter{"VGM and VGZ","vgm;vgz"};
        static const SDL_DialogFileFilter bankFilter{"DrumDrive FM banks","ddfm"};
        const auto* filter=op==0?&songFilter:op<=2?&sessionFilter:op<=4?&profileFilter:
            op==5?&sf2Filter:op<=7?&vgmFilter:&bankFilter;
        auto* context=new std::pair{this,op};
        if (op==2 || op==4 || op==9) SDL_ShowSaveFileDialog(fileCallback,context,window,filter,1,nullptr);
        else SDL_ShowOpenFileDialog(fileCallback,context,window,filter,1,nullptr,false);
    }
    void file(const FileChoice& choice) {
        if (choice.path.empty()) return;
        auto path=fromUtf8(choice.path);
        switch (choice.operation) {
            case 0: import(choice.path); break;
            case 1: {
                auto next=settings;
                std::string fileName;
                load(path,next,fileName,false);
                std::unique_ptr<SoundFont> font;
                if (!next.soundFont.empty()) {
                    auto fontPath=fromUtf8(next.soundFont);
                    if (fontPath.is_relative()) fontPath=path.parent_path()/fontPath;
                    font=std::make_unique<SoundFont>(fontPath);
                    next.soundFont=utf8Path(fontPath);
                }
                if (fileName.empty()) {
                    stop();
                    setNative(nullptr);
                    song.clear();
                    source.clear();
                } else {
                    auto midiPath=fromUtf8(fileName);
                    if (midiPath.is_relative()) midiPath=path.parent_path()/midiPath;
                    const auto utf8=midiPath.u8string();
                    import(std::string(utf8.begin(),utf8.end()),&next.instruments);
                    for (const auto& pad : next.pads) if (pad.track>=int(song.size())) {
                        status="Some saved tracks are missing from this MIDI file.";
                        break;
                    }
                }
                swapFont(std::move(font));
                settings=std::move(next);
                sequencer.reset();
                break;
            }
            case 2: {
                if (path.extension().empty()) path.replace_extension(".ddsong");
                save(path,settings,source,false);
                status="Session saved.";
                break;
            }
            case 3: load(path,settings,source,true); status="Mappings loaded."; break;
            case 4:
                if (path.extension().empty()) path.replace_extension(".ddmap");
                save(path,settings,source,true);
                status="Mappings saved.";
                break;
            case 5: loadFont(choice.path); break;
            case 6: scanVgm(choice.path,settings.instruments); status=vgmReport; instrumentEditor=true; break;
            case 7: import(choice.path); break;
            case 8: {
                auto next=settings.instruments;
                for (const auto& item : loadBank(path)) addInstrument(next,item);
                settings.instruments=std::move(next);
                status="FM bank imported.";
                break;
            }
            case 9:
                if (path.extension().empty()) path.replace_extension(".ddfm");
                saveBank(path,settings.instruments);
                status="FM bank saved.";
                break;
        }
    }
    void drop(std::string path) {
        const auto suffix=extension(path);
        if (suffix==".sf2") { loadFont(path); return; }
        if (suffix==".ddfm") { file({8,std::move(path)}); return; }
        if (suffix==".ddsong") { file({1,std::move(path)}); return; }
        import(std::move(path));
    }
    void update() {
        std::deque<std::pair<int,int>> incoming;
        std::deque<FileChoice> results;
        {
            std::scoped_lock lock(mutex);
            incoming.swap(hits);
            results.swap(files);
        }
        for (const auto& choice : results) {
            dialogOpen=false;
            file(choice);
        }
        for (const auto& [id,velocity] : incoming) dispatch(settings.midi,learnMidi,id,velocity);
        const double elapsed=(SDL_GetTicks()-previewStart)/1000.0;
        while (previewIndex<preview.size() && preview[previewIndex].time<=elapsed)
            synth.play(preview[previewIndex++].tone);
        synth.master.store(settings.master,std::memory_order_relaxed);
        mono.store(settings.mono,std::memory_order_relaxed);
    }
    void devices() {
        const auto now=SDL_GetTicks();
        static Uint64 lastCheck=0;
        if (input && now-lastCheck>=750) {
            lastCheck=now;
            try {
                if (midiPort>=0 && (midiPort>=int(input->getPortCount()) || input->getPortName(midiPort)!=midiName))
                    connect(-1);
            } catch (const std::exception& e) { status=e.what(); }
        }
        if (ImGui::BeginCombo("MIDI input",midiName.empty()?"Keyboard and mouse":midiName.c_str())) {
            if (ImGui::Selectable("Disconnect MIDI",midiPort<0)) connect(-1);
            if (input) for (unsigned i=0;i<input->getPortCount();++i) {
                ImGui::PushID(int(i));
                const auto name=input->getPortName(i);
                if (ImGui::Selectable(name.c_str(),midiPort==int(i))) connect(int(i));
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        const auto* name=audioId==SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK?"System default":SDL_GetAudioDeviceName(audioId);
        if (ImGui::BeginCombo("Audio output",name?name:"Unavailable")) {
            if (ImGui::Selectable("System default",audioId==SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK)) openAudio(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
            int count=0;
            auto* ids=SDL_GetAudioPlaybackDevices(&count);
            for (int i=0;i<count;++i) {
                ImGui::PushID(i);
                const auto* label=SDL_GetAudioDeviceName(ids[i]);
                if (ImGui::Selectable(label?label:"Unnamed output",audioId==ids[i])) openAudio(ids[i]);
                ImGui::PopID();
            }
            SDL_free(ids);
            ImGui::EndCombo();
        }
    }
    void pads() {
        ImGui::SliderInt("Pads per row",&settings.columns,2,8);
        if (!ImGui::BeginTable("pads",settings.columns,ImGuiTableFlags_SizingStretchSame)) return;
        for (int i=0;i<padCount;++i) {
            ImGui::TableNextColumn();
            ImGui::PushID(i);
            const auto& pad=settings.pads[i];
            const bool lit=flash[i] && SDL_GetTicks()-flash[i]<135;
            ImGui::PushStyleColor(ImGuiCol_Button,lit?ImVec4(.12f,.63f,.49f,1):ImVec4(.13f,.20f,.29f,1));
            const auto* key=SDL_GetScancodeName(SDL_Scancode(settings.keys[i]));
            auto label=std::string(actions[i])+"  "+(key && *key?key:"Unbound");
            if (ImGui::Button(label.c_str(),ImVec2(-1,70))) action(i,110);
            ImGui::PopStyleColor();
            if (ImGui::RadioButton("Edit",settings.selected==i)) settings.selected=i;
            ImGui::SameLine();
            ImGui::Checkbox("Mute",&settings.pads[i].mute);
            if (pad.track>=0 && pad.track<int(song.size())) {
                const auto size=song[pad.track].steps.size();
                const auto end=std::min(pad.last?std::size_t(pad.last):size,size);
                const auto count=end>std::size_t(pad.first)?end-pad.first:0;
                if (count) {
                    auto cursor=sequencer.position(i,settings.sync);
                    if (pad.loop && cursor>count) cursor=(cursor-1)%count+1;
                    const auto caption=std::to_string(std::min(cursor,count))+" / "+std::to_string(count);
                    ImGui::ProgressBar(float(std::min(cursor,count))/count,ImVec2(-1,0),caption.c_str());
                }
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    void editPad() {
        auto& p=settings.pads[settings.selected];
        ImGui::SeparatorText(actions[settings.selected]);
        const auto trackName=[](const Track& track){return track.name+" / Ch "+std::to_string(track.channel+1);};
        const auto label=p.track>=0 && p.track<int(song.size())?trackName(song[p.track]):"No track";
        if (ImGui::BeginCombo("Track and channel",label.c_str())) {
            if (ImGui::Selectable("No track",p.track==-1)) p.track=-1;
            for (int i=0;i<int(song.size());++i) {
                ImGui::PushID(i);
                if (ImGui::Selectable(trackName(song[i]).c_str(),p.track==i)) {
                    p.track=i; p.first=p.last=0; sequencer.reset();
                    if (song[i].instrument>=0) p.instrument=-1;
                    if (song[i].engine!=Engine::Legacy) p.engine=song[i].engine;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (p.track>=0 && p.track<int(song.size())) {
            if (ImGui::Button("Preview this track")) playPreview(p.track);
            const auto count=int(song[p.track].steps.size());
            int first=std::min(p.first+1,count);
            int last=p.last?std::min(p.last,count):count;
            if (ImGui::SliderInt("First step",&first,1,std::max(1,last))) { p.first=first-1; sequencer.reset(); }
            if (ImGui::SliderInt("Last step",&last,first,count)) { p.last=last; sequencer.reset(); }
        }
        ImGui::Checkbox("Loop section",&p.loop);
        auto binding=int(p.engine);
        if (settings.mode==Mode::Hybrid && ImGui::Combo("Engine",&binding,engines,4)) p.engine=Engine(binding);
        if (settings.mode==Mode::MegaDrive) {
            bool psg=p.engine==Engine::Psg;
            if (ImGui::Checkbox("Use SN76489 PSG",&psg)) p.engine=psg?Engine::Psg:Engine::Ym2612;
        }
        const auto* group=p.track>=0 && p.track<int(song.size()) ? &song[p.track] : nullptr;
        const auto selectedEngine=engine(p,group,settings.mode);
        if (selectedEngine==Engine::Legacy) ImGui::Combo("Synth preset",&p.voice,presets,5);
        if (selectedEngine==Engine::Ym2612) instrumentCombo("FM instrument",p.instrument,group && group->instrument>=0?"Follow VGM patches":"Auto (MIDI program)");
        if (selectedEngine==Engine::SoundFont && settings.mode!=Mode::StandardMidi) fontCombo(p.fontPreset);
        const char* percussion[]={"None","Kick","Snare","Hat"};
        if (!native || settings.mode<Mode::OriginalVgm) ImGui::Combo("Drum layer",&p.drum,percussion,4);
        if (native && !native->samples.empty()) {
            const auto label=p.sample>=0 && p.sample<int(native->samples.size())?"Sample "+std::to_string(p.sample+1):"None";
            if (ImGui::BeginCombo("DAC percussion",label.c_str())) {
                if (ImGui::Selectable("None",p.sample<0)) p.sample=-1;
                for (int i=0;i<int(native->samples.size());++i) {
                    const auto& sample=native->samples[i];
                    const auto name="Sample "+std::to_string(i+1)+" ("+std::to_string(sample.rate)+" Hz)";
                    if (ImGui::Selectable(name.c_str(),p.sample==i)) p.sample=i;
                }
                ImGui::EndCombo();
            }
            if (p.sample>=0 && ImGui::Button("Audition DAC sample")) vgmAudio.trigger(p.sample,p.gain,1,true);
        }
        if (native && settings.mode>=Mode::OriginalVgm) {
            ImGui::Checkbox("Use hit velocity",&p.authenticVelocity);
            ImGui::Checkbox("Override original note length",&p.authenticDuration);
        }
        ImGui::SliderFloat("Pad gain",&p.gain,0,1);
        ImGui::SliderInt("Transpose",&p.transpose,-48,48,"%d semitones");
        ImGui::SliderFloat("Note duration",&p.duration,.1f,4,"%.2fx");
        if (ImGui::TreeNode("Envelope")) {
            ImGui::SliderFloat("Attack",&p.attack,0,2,"%.3f s");
            ImGui::SliderFloat("Decay",&p.decay,0,2,"%.3f s");
            ImGui::SliderFloat("Sustain",&p.sustain,0,1);
            ImGui::SliderFloat("Release",&p.release,0,4,"%.3f s");
            ImGui::TreePop();
        }
    }
    void instrumentCombo(const char* label,int& selected,const char* automatic=nullptr) {
        selected=std::clamp(selected,automatic?-1:0,int(settings.instruments.size())-1);
        const auto* current=selected<0?automatic:settings.instruments[selected].name.c_str();
        if (!ImGui::BeginCombo(label,current)) return;
        if (automatic && ImGui::Selectable(automatic,selected<0)) selected=-1;
        for (int i=0;i<int(settings.instruments.size());++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(settings.instruments[i].name.c_str(),selected==i)) selected=i;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    void fontCombo(int& selected) {
        const auto* font=synth.font();
        if (!font) { ImGui::TextDisabled("Load an SF2 in Instruments."); return; }
        const auto name=selected>=0 && selected<font->presetCount()?font->presetName(selected):"Follow MIDI bank/program";
        if (!ImGui::BeginCombo("SF2 instrument",name)) return;
        if (ImGui::Selectable("Follow MIDI bank/program",selected<0)) selected=-1;
        ImGuiListClipper clipper;
        clipper.Begin(font->presetCount());
        while (clipper.Step()) for (int i=clipper.DisplayStart;i<clipper.DisplayEnd;++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(font->presetName(i),selected==i)) selected=i;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    static void field(const char* label,uint8_t& reg,int shift,int bits,int limit=-1) {
        const int mask=(1<<bits)-1;
        int value=(reg>>shift)&mask;
        if (ImGui::SliderInt(label,&value,0,limit<0?mask:limit)) reg=uint8_t((reg&~(mask<<shift))|(value<<shift));
    }
    void instruments() {
        if (!instrumentEditor) return;
        ImGui::SetNextWindowSize(ImVec2(640,640),ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Instruments",&instrumentEditor)) {
            if (ImGui::Button("Load SoundFont")) dialog(5);
            ImGui::SameLine(); if (ImGui::Button("Extract VGM patches")) dialog(6);
            ImGui::SameLine(); if (ImGui::Button("Open VGM as song")) dialog(7);
            if (!settings.soundFont.empty()) {
                ImGui::TextWrapped("%s",utf8Path(fromUtf8(settings.soundFont).filename()).c_str());
                ImGui::SameLine(); if (ImGui::Button("Unload SF2")) {
                    try { swapFont(nullptr); settings.soundFont.clear(); } catch (const std::exception& e) { status=e.what(); }
                }
            }
            if (!vgmReport.empty()) ImGui::TextWrapped("%s",vgmReport.c_str());
            ImGui::SeparatorText("YM2612 patches");
            editedInstrument=std::clamp(editedInstrument,0,int(settings.instruments.size())-1);
            if (ImGui::Button("Import bank")) dialog(8);
            ImGui::SameLine(); if (ImGui::Button("Export bank")) dialog(9);
            ImGui::SameLine(); if (ImGui::Button("Duplicate patch") && settings.instruments.size()<256) {
                auto copy=settings.instruments[editedInstrument];
                copy.name=copy.name.substr(0,120)+" copy";
                settings.instruments.push_back(std::move(copy));
                editedInstrument=int(settings.instruments.size()-1);
            }
            instrumentCombo("Patch",editedInstrument);
            auto& item=settings.instruments[editedInstrument];
            std::array<char,128> name{};
            std::copy_n(item.name.data(),std::min(item.name.size(),name.size()-1),name.data());
            if (ImGui::InputText("Name",name.data(),name.size()) && name[0]) item.name=name.data();
            ImGui::SliderInt("Audition MIDI note",&auditionPitch,24,96);
            if (ImGui::Button("Audition FM")) {
                Tone sound{0,auditionPitch,.8f,.45f,.002f,.08f,.9f,.3f};
                sound.engine=Engine::Ym2612;
                sound.patch=item.patch;
                if (settings.mode==Mode::PlayTogether) stop();
                synth.play(sound);
            }
            ImGui::SameLine();
            if (ImGui::Button("Assign to selected pad")) {
                auto& pad=settings.pads[settings.selected];
                pad.engine=Engine::Ym2612;
                pad.instrument=editedInstrument;
                if (settings.mode!=Mode::Vgm && settings.mode!=Mode::MegaDrive) {
                    stop();
                    settings.mode=Mode::Hybrid;
                }
            }
            auto& patch=item.patch;
            field("Algorithm",patch.algorithmFeedback,0,3);
            field("Feedback",patch.algorithmFeedback,3,3);
            field("Amplitude modulation depth",patch.modulation,4,2);
            field("Pitch modulation sensitivity",patch.modulation,0,3);
            field("LFO enable",patch.lfo,3,1);
            field("LFO rate",patch.lfo,0,3);
            for (int op : {0,2,1,3}) {
                const auto title="Operator "+std::to_string(op==1?3:op==2?2:op+1);
                if (!ImGui::TreeNode(title.c_str())) continue;
                auto& r=patch.operators[op];
                field("Detune",r[0],4,3); field("Frequency multiplier",r[0],0,4);
                field("Total level (attenuation)",r[1],0,7);
                field("Rate scaling",r[2],6,2); field("Attack rate",r[2],0,5);
                field("Amplitude modulation",r[3],7,1); field("First decay rate",r[3],0,5);
                field("Second decay rate",r[4],0,5);
                field("Sustain level (attenuation)",r[5],4,4); field("Release rate",r[5],0,4);
                field("SSG-EG shape",r[6],0,4);
                ImGui::TreePop();
            }
            ImGui::TextWrapped("%s",status.c_str());
        }
        ImGui::End();
    }
    void channelInspector() {
        if (!inspector || !native) return;
        VgmStatus snapshot;
        { const AudioGuard guard(audio); snapshot=vgmAudio.arrangement.status(); }
        ImGui::SetNextWindowSize(ImVec2(795,630),ImGuiCond_FirstUseEver);
        if (ImGui::Begin("VGM channels",&inspector)) {
            auto& mix=settings.vgmMix;
            bool changed=ImGui::Checkbox("Loop original markers",&mix.loop);
            if (native->invalidLoop) ImGui::TextUnformatted("The file has an invalid loop marker.");
            ImGui::TextWrapped("%s",vgmReport.c_str());
            ImGui::Text("YM2612 %u Hz  |  PSG %u Hz  |  %.2f s",native->fmClock,native->psgClock,snapshot.position/44100.0);
            ImGui::Text("DAC replayed %llu  |  disabled %llu  |  dropped %llu",
                static_cast<unsigned long long>(snapshot.dacReplayed),static_cast<unsigned long long>(snapshot.dacDisabled),
                static_cast<unsigned long long>(snapshot.dacDropped));
            if (native->dualFm || native->dualPsg || native->unsupportedHeaders || native->unsupported[0x90])
                ImGui::TextWrapped("The log declares additional chips, variants or stream targets outside this renderer.");
            if (ImGui::TreeNode("Unsupported command breakdown")) {
                for (unsigned i=0;i<native->unsupported.size();++i) if (native->unsupported[i])
                    ImGui::Text("0x%02X  %llu",i,static_cast<unsigned long long>(native->unsupported[i]));
                ImGui::TreePop();
            }
            changed|=ImGui::SliderFloat("FM bus",&mix.fm,0,2);
            changed|=ImGui::SliderFloat("PSG bus",&mix.psg,0,2);
            changed|=ImGui::SliderFloat("DAC bus",&mix.dac,0,2);
            if (ImGui::BeginTable("chips",7,ImGuiTableFlags_RowBg)) {
                for (const auto* label : {"Channel","Activity","Pitch / level","Patch / pan","Gain","Mute / Solo","Preview"})
                    ImGui::TableSetupColumn(label);
                ImGui::TableHeadersRow();
                for (unsigned i=0;i<vgmChannels;++i) {
                    ImGui::PushID(int(i));
                    ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(vgmLabels[i]);
                    const auto& state=snapshot.channels[i];
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(state.active?"Active":"Idle");
                    ImGui::TableNextColumn();
                    if (i==vgmDacChannel) ImGui::Text("PCM %u",state.frequency);
                    else ImGui::Text("%.0f Hz",state.hz);
                    ImGui::TextDisabled("%.0f%%",state.level*100);
                    ImGui::TableNextColumn();
                    if (i<6) {
                        const auto patch=std::find_if(settings.instruments.begin(),settings.instruments.end(),
                            [&](const Instrument& item){return item.patch==state.patch;});
                        if (state.active && patch!=settings.instruments.end()) ImGui::TextUnformatted(patch->name.c_str());
                        else ImGui::Text("Alg %u / FB %u",state.algorithm,state.feedback);
                    }
                    ImGui::TextUnformatted(state.pan==0xc0?"L + R":state.pan&128?"L":state.pan&64?"R":"—");
                    ImGui::TableNextColumn();
                    ImGui::SetNextItemWidth(-1); changed|=ImGui::SliderFloat("##gain",&mix.gain[i],0,2,"%.2f");
                    const unsigned bit=1u<<i;
                    bool mute=(mix.mute&bit)!=0, solo=(mix.solo&bit)!=0;
                    ImGui::TableNextColumn();
                    if (ImGui::Checkbox("M",&mute)) { mix.mute^=bit; changed=true; }
                    ImGui::SameLine();
                    if (ImGui::Checkbox("S",&solo)) { mix.solo^=bit; changed=true; }
                    ImGui::TableNextColumn();
                    if (ImGui::SmallButton("Play")) { activeSolo=int(i); settings.mode=Mode::VgmSolo; playOriginal(true,false); }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::Text("Peaks L %.3f / R %.3f   |   Clipped %llu",leftPeak.load(),rightPeak.load(),
                static_cast<unsigned long long>(clipped.load()));
            if (ImGui::Button("Reset clipping count")) clipped.store(0);
            if (changed) {
                const AudioGuard guard(audio);
                auto currentMix=mix;
                if (settings.mode==Mode::VgmSolo && !mix.solo) currentMix.solo=1u<<activeSolo;
                vgmAudio.arrangement.setMix(currentMix);
            }
        }
        ImGui::End();
    }
    void mappings() {
        if (!mapping) return;
        if (ImGui::Begin("Controls",&mapping)) {
            ImGui::Checkbox("Allow keyboard auto-repeat",&settings.repeat);
            if (ImGui::Button("Load profile")) dialog(3);
            ImGui::SameLine();
            if (ImGui::Button("Save profile")) dialog(4);
            ImGui::SameLine();
            if (ImGui::Button("Cancel learn")) learnKey=learnMidi=-1;
            if (ImGui::BeginTable("mappings",5,ImGuiTableFlags_RowBg|ImGuiTableFlags_BordersInnerH)) {
                for (int i=0;i<actionCount;++i) {
                    ImGui::PushID(i);
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(actions[i]);
                    ImGui::TableNextColumn();
                    const auto* key=SDL_GetScancodeName(SDL_Scancode(settings.keys[i]));
                    ImGui::TextUnformatted(key && *key?key:"Unbound");
                    ImGui::TableNextColumn();
                    if (ImGui::Button(learnKey==i?"Press a key":"Learn key")) { learnKey=i; learnMidi=-1; }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Clear##key")) settings.keys[i]=0;
                    ImGui::TableNextColumn();
                    if (settings.midi[i]>=0) ImGui::Text("Ch %d / %d",settings.midi[i]/128+1,settings.midi[i]%128);
                    else ImGui::TextUnformatted("Unbound");
                    ImGui::TableNextColumn();
                    if (ImGui::Button(learnMidi==i?"Strike a pad":"Learn MIDI")) { learnMidi=i; learnKey=-1; }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Clear##midi")) settings.midi[i]=-1;
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::TextWrapped("%s",status.c_str());
        }
        ImGui::End();
        if (!mapping) learnKey=learnMidi=-1;
    }
    void togetherPanel() {
        BeatTransport position;
        bool finished=false;
        {
            const AudioGuard guard(audio);
            position=together;
            finished=togetherEngaged && !position.active() &&
                (native?!vgmAudio.arrangement.active():position.position()>=togetherLength);
        }
        if (native || !song.empty()) {
            ImGui::TextUnformatted(native && (settings.vgmMix.mute || settings.vgmMix.solo)?"Selected channels":"All parts");
            if (!native) { ImGui::SameLine(); ImGui::TextDisabled("%zu parts",song.size()); }
            ImGui::SameLine();
            if (position.active()) ImGui::Text("Playing beat %llu%s",
                static_cast<unsigned long long>(position.currentBeat()),position.buffered()?" (next queued)":"");
            else if (finished) ImGui::TextUnformatted("End of song");
            else ImGui::Text("Ready for beat %llu",static_cast<unsigned long long>(position.nextBeat()));
            if (ImGui::Button(finished?"Play from start":"Play next beat",ImVec2(240,56))) action(0,110);
        }
        std::string keys;
        for (int pad=0;pad<padCount;++pad) if (settings.keys[pad]) {
            if (!keys.empty()) keys+="  ";
            keys+=SDL_GetScancodeName(SDL_Scancode(settings.keys[pad]));
        }
        if (!keys.empty()) ImGui::TextWrapped("Play with any pad key: %s",keys.c_str());
        if (native) {
            ImGui::SliderInt("Beat tempo",&settings.vgmBpm,40,240,"%d BPM");
            ImGui::SameLine();
            if (ImGui::Button("Tap tempo")) {
                const auto now=SDL_GetTicks();
                const auto interval=now-lastTempoTap;
                if (lastTempoTap && interval>=250 && interval<=1500) settings.vgmBpm=int(std::lround(60000.0/interval));
                lastTempoTap=now;
            }
        }
    }
    void ui() {
        const auto* view=ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(view->WorkPos);
        ImGui::SetNextWindowSize(view->WorkSize);
        ImGui::Begin("DrumDrive",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::TextUnformatted("DrumDrive");
        ImGui::SameLine(); ImGui::TextDisabled("v" DRUMDRIVE_VERSION);
        ImGui::SameLine(); if (ImGui::Button("Controls")) { mapping=true; ImGui::SetWindowFocus("Controls"); }
        ImGui::SameLine(); if (ImGui::Button("Instruments")) { instrumentEditor=true; ImGui::SetWindowFocus("Instruments"); }
        ImGui::SameLine(); if (ImGui::Button("Help")) help=true;
        ImGui::SeparatorText("Song");
        if (ImGui::BeginCombo("Playback mode",modes[int(settings.mode)])) {
            for (const auto mode : {Mode::PlayTogether,Mode::StandardMidi,Mode::SoundFont,Mode::MegaDrive,
                    Mode::Vgm,Mode::Hybrid,Mode::OriginalVgm,Mode::VgmSolo,Mode::VgmAuthentic}) {
                if (ImGui::Selectable(modes[int(mode)],settings.mode==mode) && settings.mode!=mode) {
                    stop();
                    settings.mode=mode;
                }
            }
            ImGui::EndCombo();
        }
        if (ImGui::Button("Import song")) dialog(0);
        ImGui::SameLine(); if (ImGui::Button("Load demo")) {
            try { demo(); } catch (const std::exception& e) { status=e.what(); }
        }
        ImGui::SameLine(); if (ImGui::Button("Open session")) dialog(1);
        ImGui::SameLine(); if (ImGui::Button("Save session")) dialog(2);
        if (ImGui::BeginCombo("Song",source.empty()?"Drop a MIDI, VGM or VGZ file here":utf8Path(fromUtf8(source).filename()).c_str())) {
            for (const auto& path : songs) if (ImGui::Selectable(path.c_str(),source==path)) {
                try { import(path); } catch (const std::exception& e) { status=e.what(); }
            }
            ImGui::EndCombo();
        }
        const bool nativePreview=originalPlaying();
        if (ImGui::Button(previewIndex<preview.size() || nativePreview?"Stop preview":"Preview arrangement")) {
            if (previewIndex<preview.size() || nativePreview) stop();
            else playPreview(-1);
        }
        if (native) {
            ImGui::SameLine(); if (ImGui::Button("Original VGM")) playOriginal(false,false);
            ImGui::SameLine(); if (ImGui::Button("Converted preview")) playPreview(-1,true);
            ImGui::SameLine(); if (ImGui::Button("Channels")) inspector=true;
        }
        ImGui::SameLine(); if (ImGui::Button("Reset")) action(8,0);
        ImGui::SameLine(); if (ImGui::Button("Panic")) stop();
        if (settings.mode!=Mode::PlayTogether) {
            ImGui::SameLine(); if (ImGui::Checkbox("Synchronise pads",&settings.sync)) sequencer.reset();
        }
        ImGui::SliderFloat("Master gain",&settings.master,0,1);
        ImGui::Checkbox("Mono output",&settings.mono);
        ImGui::SameLine(); ImGui::TextDisabled("L %.2f / R %.2f   Clips %llu",leftPeak.load(),rightPeak.load(),
            static_cast<unsigned long long>(clipped.load()));
        devices();
        ImGui::SeparatorText("Performance");
        if (settings.mode==Mode::PlayTogether) togetherPanel();
        else { pads(); editPad(); }
        ImGui::Separator();
        ImGui::TextWrapped("%s",status.c_str());
        ImGui::End();
        mappings();
        instruments();
        channelInspector();
        if (help) {
            if (ImGui::Begin("DrumDrive Help",&help)) {
                ImGui::TextWrapped("In Play Together, any pad key, MIDI pad or click plays the next beat across all parts. Choose another playback mode for individual pad tracks, loops and sounds.");
                ImGui::TextWrapped("Use Controls to learn keys or MIDI inputs. For more information, open docs/USER_GUIDE.md in the distribution folder.");
                ImGui::TextUnformatted("DrumDrive " DRUMDRIVE_VERSION " | MIT licence");
            }
            ImGui::End();
        }
    }
};
}

int main(int argc,char** argv) {
    if (argc==2 && std::string_view(argv[1])=="--version") {
        SDL_Log("DrumDrive " DRUMDRIVE_VERSION);
        return 0;
    }
    const bool engineSmoke=argc==3 && std::string_view(argv[1])=="--engine-smoke";
    const bool smoke=engineSmoke || (argc>=2 && std::string_view(argv[1])=="--smoke");
    if (smoke) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
        SDL_SetHint(SDL_HINT_RENDER_DRIVER,"software");
    }
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS,"1");
    if (!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_AUDIO)) return 1;
    App app;
    const auto* base=SDL_GetBasePath();
    app.root=base?fromUtf8(base):std::filesystem::current_path();
    SDL_Window* window=nullptr;
    SDL_Renderer* renderer=nullptr;
    if (!SDL_CreateWindowAndRenderer("DrumDrive",1100,850,SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY,&window,&renderer)) {
        SDL_Log("%s",SDL_GetError());
        SDL_Quit();
        return 1;
    }
    app.window=window;
    SDL_SetWindowMinimumSize(window,680,520);
    SDL_SetRenderVSync(renderer,1);
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.IniFilename=nullptr;
    auto& style=ImGui::GetStyle();
    ImGui::StyleColorsDark();
    style.FrameRounding=5;
    style.WindowPadding=ImVec2(16,12);
    style.ItemSpacing=ImVec2(9,8);
    style.Colors[ImGuiCol_WindowBg]=ImVec4(.055f,.075f,.10f,1);
    style.Colors[ImGuiCol_Button]=ImVec4(.13f,.24f,.34f,1);
    style.Colors[ImGuiCol_CheckMark]=ImVec4(.24f,.80f,.66f,1);
    style.Colors[ImGuiCol_SliderGrab]=style.Colors[ImGuiCol_CheckMark];
    if (!ImGui_ImplSDL3_InitForSDLRenderer(window,renderer) || !ImGui_ImplSDLRenderer3_Init(renderer)) return 1;
    app.openAudio(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
    try {
        app.input=std::make_unique<RtMidiIn>();
        app.input->setCallback(App::midiCallback,&app);
    } catch (const std::exception&) { app.status="MIDI backend unavailable. Keyboard and mouse are active."; }
    try { app.demo(); } catch (const std::exception& e) { app.status=e.what(); }

    bool running=true;
    int exitCode=0;
    if (engineSmoke) {
        try {
            const auto directory=fromUtf8(argv[2]);
            app.drop(utf8Path(directory/"original.sf2"));
            app.file({0,utf8Path(directory/"expression.mid")});
            if (app.song.size()!=1 || app.song.front().steps.front().notes.front().program!=40) exitCode=1;
            for (const auto* name : {"original.vgm","original.vgz"}) {
                const auto path=utf8Path(directory/name);
                app.file({0,path});
                if (app.source!=path || app.song.size()!=2 || app.settings.mode!=Mode::PlayTogether) exitCode=1;
            }
            if (!app.synth.font()) exitCode=1;
            {
                app.action(0,90);
                app.action(1,90);
                const AudioGuard guard(app.audio);
                std::array<float,512> testAudio{};
                if (!app.togetherEngaged || !app.together.buffered() || app.together.currentBeat()!=1) exitCode=1;
                for (int i=0;i<200 && app.together.active();++i) app.renderBeat(testAudio.data(),256);
                const auto stopped=app.together.position();
                if (app.together.active() || app.together.currentBeat()!=2 || app.renderBeat(testAudio.data(),256)!=0 ||
                    stopped!=app.together.position() || app.sequencer.position(1,false)!=0) exitCode=1;
            }
            app.playPreview(-1);
            if (!app.originalPlaying()) exitCode=1;
            app.stop();
            app.settings.mode=Mode::VgmAuthentic;
            app.action(0,90);
            if (app.sequencer.position(0,false)!=1) exitCode=1;
            app.stop();
            app.settings.mode=Mode::Hybrid;
            app.settings.pads[1].engine=Engine::SoundFont;
            app.playPreview(-1);
            app.update();
            app.action(1,90);
            if (app.sequencer.position(1,false)!=1) exitCode=1;
            app.stop();
            app.settings.mode=Mode::PlayTogether;
            app.demo();
            const auto original=app.song;
            for (int n=0;n<3;++n) app.song.insert(app.song.end(),original.begin(),original.end());
            app.action(0,90);
            {
                const AudioGuard guard(app.audio);
                std::size_t expected=0;
                for (const auto& track : app.song) for (const auto& step : track.steps) expected+=step.notes.size();
                if (app.song.size()<=padCount || app.beatNotes.size()!=expected || app.together.currentBeat()!=1) exitCode=1;
            }
            app.demo();
        } catch (const std::exception& e) { SDL_Log("%s",e.what()); exitCode=1; }
    }
    if (smoke) {
        SDL_Event key{};
        key.type=SDL_EVENT_KEY_DOWN;
        key.key.scancode=SDL_SCANCODE_A;
        if (!SDL_PushEvent(&key)) exitCode=1;
    }
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            try {
                ImGui_ImplSDL3_ProcessEvent(&event);
                if (event.type==SDL_EVENT_QUIT) running=false;
                if (event.type==SDL_EVENT_DROP_FILE && event.drop.data) app.drop(event.drop.data);
                if (event.type==SDL_EVENT_AUDIO_DEVICE_REMOVED && event.adevice.which==app.audioId)
                    app.openAudio(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
                if (event.type==SDL_EVENT_KEY_DOWN && !app.dialogOpen && !io.WantTextInput &&
                    !(event.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT)) && (!event.key.repeat || app.settings.repeat))
                    app.dispatch(app.settings.keys,app.learnKey,int(event.key.scancode),110);
            } catch (const std::exception& e) { app.status=e.what(); }
        }
        if (smoke) {
            running=false;
            const AudioGuard guard(app.audio);
            if (app.song.size()!=3 || !app.audio || app.settings.mode!=Mode::PlayTogether ||
                app.together.currentBeat()!=1 || app.beatNotes.size()<3) exitCode=1;
        }
        try { app.update(); } catch (const std::exception& e) { app.status=e.what(); }
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        try { app.ui(); } catch (const std::exception& e) { app.status=e.what(); }
        ImGui::Render();
        SDL_SetRenderDrawColor(renderer,14,19,26,255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(),renderer);
        if (smoke && !engineSmoke && argc==3) {
            auto* pixels=SDL_RenderReadPixels(renderer,nullptr);
            if (!pixels || !SDL_SaveBMP(pixels,argv[2])) exitCode=1;
            SDL_DestroySurface(pixels);
        }
        SDL_RenderPresent(renderer);
    }
    while (app.dialogOpen) {
        SDL_PumpEvents();
        SDL_Delay(10);
        try { app.update(); } catch (const std::exception& e) { app.status=e.what(); }
    }
    app.input.reset();
    if (app.audio) SDL_DestroyAudioStream(app.audio);
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return exitCode;
}
