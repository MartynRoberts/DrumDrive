#pragma once
#include "beat_transport.hpp"
#include "instruments.hpp"
#include "vgm_playback.hpp"
#include <algorithm>
#include <memory>
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace dd {
struct Note { double start, duration; int pitch, velocity; int program=0, bank=0; Expression expression; int instrument=-1, psgNoise=-1, vgmClip=-1; };
struct Step { double time; std::vector<Note> notes; };
struct Track { std::string name; int channel; std::vector<Step> steps; Engine engine=Engine::Legacy; int instrument=-1; };
using Song = std::vector<Track>;
Song readMidi(const std::filesystem::path& file,MidiTiming* timing=nullptr);
bool midiHit(unsigned status, unsigned pitch, unsigned velocity);
int boundAction(const auto& bindings, int code) {
    const auto it=std::find(bindings.begin(),bindings.end(),code);
    return it==bindings.end() ? -1 : int(it-bindings.begin());
}

constexpr int padCount = 8;
constexpr int actionCount = 14;
struct Pad {
    int track = -1, voice = 0, transpose = 0, first = 0, last = 0, drum = 0;
    float gain = 0.7f, duration = 1, attack = 0.004f, decay = 0.12f, sustain = 0.55f, release = 0.09f;
    bool mute = false, loop = true;
    Engine engine=Engine::Legacy;
    int instrument=-1, fontPreset=-1, sample=-1;
    bool authenticVelocity=false, authenticDuration=false;
};
struct Settings {
    std::array<Pad, padCount> pads;
    std::array<int, actionCount> keys{4,22,7,9,13,14,15,51,21,44,19,43,17,16};
    std::array<int, actionCount> midi;
    bool sync = false, repeat = false;
    Mode mode=Mode::PlayTogether;
    int vgmBpm=120;
    InstrumentBank instruments=defaultInstruments();
    std::string soundFont;
    int selected = 0, columns = 4;
    float master = 0.65f;
    bool mono=false;
    VgmMix vgmMix;
    Settings() { midi.fill(-1); }
};
void save(const std::filesystem::path&, const Settings&, const std::string& song, bool profile);
void load(const std::filesystem::path&, Settings&, std::string& song, bool profile);

class Sequencer {
    std::array<std::size_t,padCount> cursors{};
    std::size_t shared = 0;
public:
    void reset();
    std::size_t position(int pad, bool sync) const;
    void advance(int pad, const Song& song, const Settings& settings, const auto& play) {
        if (settings.sync) {
            const auto step = shared++;
            for (int i=0; i<padCount; ++i) emit(i, step, song, settings, play);
        } else {
            emit(pad, cursors.at(pad)++, song, settings, play);
        }
    }
private:
    static void emit(int i, std::size_t cursor, const Song& song, const Settings& settings, const auto& play) {
        const auto& pad = settings.pads[i];
        if (pad.mute || pad.track < 0 || std::size_t(pad.track) >= song.size()) return;
        const auto& steps = song[pad.track].steps;
        const auto first = std::min(std::size_t(pad.first), steps.size());
        const auto last = pad.last ? std::min(std::size_t(pad.last), steps.size()) : steps.size();
        if (last <= first || (!pad.loop && cursor >= last-first)) return;
        for (const auto& note : steps[first + cursor % (last-first)].notes) play(pad, note);
    }
};

struct Tone {
    int voice = 0, pitch = 60;
    float gain = 0.5f, duration = 0.2f, attack = 0.004f, decay = 0.12f, sustain = 0.55f, release = 0.09f;
    Engine engine=Engine::Legacy;
    FmPatch patch;
    Expression expression;
    int preset=-1, psgNoise=-1;
    float velocity=1;
    uint8_t pan=0xc0;
};
class SoundFont {
    struct Data;
    std::unique_ptr<Data> data;
    friend class Synth;
public:
    explicit SoundFont(const std::filesystem::path&);
    ~SoundFont();
    int presetCount() const;
    const char* presetName(int) const;
    int presetIndex(int bank,int program) const;
};
class Synth {
    struct Retro;
    std::unique_ptr<Retro> retro;
    struct Voice {
        Tone tone;
        double age=0, phase=0, frequency=0;
        float modulation=0;
        unsigned expressionIndex=0, pitchFrames=0, noise=0;
        bool active=false, released=false;
    };
    std::array<Voice,64> voices{};
    struct Request { Tone tone; unsigned generation; };
    std::array<Request,512> queue{};
    std::atomic<unsigned> head{0}, tail{0}, generation{0};
    void renderOutput(float* output,int frames,bool stereo);
    unsigned seenGeneration = 0, nextVoice = 0, nextFm = 0, noise = 6251;
public:
    Synth();
    ~Synth();
    const SoundFont* font() const;
    // Suspend external rendering while replacing a bank.
    void replaceFont(std::unique_ptr<SoundFont>);
    std::atomic<float> master{0.65f};
    void play(Tone tone);
    void panic();
    void render(float* output, int frames);
    void renderStereo(float* interleaved,int frames);
    // Audio-thread entry point for notes whose start has already been scheduled.
    void startTone(const Tone&);
};
}
