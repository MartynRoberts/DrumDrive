#include "core.hpp"
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <map>
#include <numbers>
#include <stdexcept>

namespace dd {
namespace {
struct Reader {
    const std::vector<unsigned char>& data;
    std::size_t at, end;
    unsigned byte() {
        if (at >= end) throw std::runtime_error("Unexpected end of MIDI data");
        return data[at++];
    }
    unsigned read(unsigned count) {
        unsigned result = 0;
        while (count--) result = (result << 8) | byte();
        return result;
    }
    unsigned variable() {
        unsigned result = 0;
        for (int i=0; i<4; ++i) {
            const auto value = byte();
            result = (result << 7) | (value & 127);
            if (value < 128) return result;
        }
        throw std::runtime_error("Invalid MIDI variable-length number");
    }
    Reader chunk(unsigned size) {
        if (size > end-at) throw std::runtime_error("Truncated MIDI chunk");
        Reader result{data, at, at+size};
        at += size;
        return result;
    }
};
struct RawNote { uint64_t start, end; int pitch, velocity; };
struct RawTrack { std::string name; std::map<int,std::vector<RawNote>> channels; };
}
bool midiHit(unsigned status, unsigned pitch, unsigned velocity) {
    return status <= 255 && (status & 240) == 144 && pitch < 128 && velocity > 0 && velocity < 128;
}
Song readMidi(const std::filesystem::path& file) {
    if (std::filesystem::file_size(file) > 64*1024*1024) throw std::runtime_error("MIDI file exceeds 64 MiB");
    std::ifstream stream(file, std::ios::binary);
    if (!stream) throw std::runtime_error("Cannot open MIDI file");
    std::vector<unsigned char> data{std::istreambuf_iterator<char>(stream), {}};
    Reader input{data,0,data.size()};
    if (input.read(4) != 0x4d546864) throw std::runtime_error("Expected a Standard MIDI File");
    auto header = input.chunk(input.read(4));
    const auto format = header.read(2), count = header.read(2), division = header.read(2);
    if (format > 1 || !count || count > 1024 || (format == 0 && count != 1) || !division || division >= 32768)
        throw std::runtime_error("Use MIDI format 0 or 1 with pulses-per-quarter-note timing");
    std::vector<RawTrack> tracks;
    std::map<uint64_t,unsigned> tempos{{0,500000}};
    for (unsigned index=0; index<count; ++index) {
        if (input.read(4) != 0x4d54726b) throw std::runtime_error("Expected MIDI track chunk");
        auto track = input.chunk(input.read(4));
        RawTrack raw{"Track "+std::to_string(index+1), {}};
        std::map<std::pair<int,int>,std::vector<RawNote>> active;
        uint64_t tick = 0;
        unsigned running = 0;
        while (track.at < track.end) {
            tick += track.variable();
            auto status = track.byte();
            if (status < 128) {
                if (!running) throw std::runtime_error("Missing MIDI running status");
                --track.at;
                status = running;
            }
            if (status == 255) {
                const auto type = track.byte();
                auto meta = track.chunk(track.variable());
                if (type == 47) break;
                if (type == 3) raw.name.assign(data.begin()+meta.at, data.begin()+meta.end);
                if (type == 81 && meta.end-meta.at == 3) {
                    const auto tempo = meta.read(3);
                    if (tempo) tempos[tick] = tempo;
                }
            } else if (status == 240 || status == 247) {
                track.chunk(track.variable());
                running = 0;
            } else if (status < 240) {
                running = status;
                const int kind = status>>4, channel = status&15, pitch = track.byte();
                const int velocity = kind == 12 || kind == 13 ? 0 : track.byte();
                if (pitch >= 128 || velocity >= 128) throw std::runtime_error("Invalid MIDI channel data");
                if (midiHit(status,pitch,velocity)) active[{channel,pitch}].push_back({tick,tick,pitch,velocity});
                else if (kind == 8 || kind == 9) {
                    auto match = active.find({channel,pitch});
                    if (match == active.end()) continue;
                    auto note = match->second.back();
                    match->second.pop_back();
                    if (match->second.empty()) active.erase(match);
                    note.end = tick;
                    raw.channels[channel].push_back(note);
                }
            } else throw std::runtime_error("Unsupported MIDI event");
        }
        for (const auto& [key, notes] : active)
            for (auto note : notes) {
                note.end = std::max(tick, note.start+division/4);
                raw.channels[key.first].push_back(note);
            }
        tracks.push_back(std::move(raw));
    }
    struct Tempo { double time, secondsPerTick; };
    std::map<uint64_t,Tempo> timeline;
    uint64_t previous = 0;
    double elapsed = 0, rate = 0;
    for (const auto& [tick, micros] : tempos) {
        elapsed += (tick-previous)*rate;
        rate = micros / (division*1000000.0);
        timeline[tick] = {elapsed,rate};
        previous = tick;
    }
    auto seconds = [&](uint64_t tick) {
        const auto& [origin, tempo] = *std::prev(timeline.upper_bound(tick));
        return tempo.time + (tick-origin)*tempo.secondsPerTick;
    };
    Song result;
    for (auto& raw : tracks) for (auto& [channel, notes] : raw.channels) {
        std::stable_sort(notes.begin(), notes.end(), [](const auto& a,const auto& b){return a.start < b.start;});
        auto& track = result.emplace_back(Track{raw.name,channel,{}});
        for (const auto& note : notes) {
            const auto start = seconds(note.start);
            if (track.steps.empty() || track.steps.back().time != start) track.steps.push_back({start,{}});
            track.steps.back().notes.push_back({start, std::max(0.01,seconds(note.end)-start),note.pitch,note.velocity});
        }
    }
    if (result.empty()) throw std::runtime_error("MIDI file contains no playable notes");
    return result;
}
void Sequencer::reset() { cursors.fill(0); shared = 0; }
std::size_t Sequencer::position(int pad, bool sync) const { return sync ? shared : cursors.at(pad); }

void save(const std::filesystem::path& path, const Settings& settings, const std::string& song, bool profile) {
    std::ofstream out(path);
    out.imbue(std::locale::classic());
    out << (profile ? "DRUMDRIVE-PROFILE" : "DRUMDRIVE-SESSION") << " 1\n";
    for (std::size_t i=0;i<settings.keys.size();++i) out << settings.keys[i] << ' ' << settings.midi[i] << '\n';
    out << settings.repeat << '\n';
    if (!profile) {
        out << std::quoted(song) << '\n' << settings.sync << ' ' << settings.master << ' ' << settings.columns << '\n';
        for (const auto& p : settings.pads)
            out << p.track << ' ' << p.voice << ' ' << p.transpose << ' ' << p.first << ' ' << p.last << ' ' << p.drum << ' '
                << p.gain << ' ' << p.duration << ' ' << p.attack << ' ' << p.decay << ' ' << p.sustain << ' '
                << p.release << ' ' << p.mute << ' ' << p.loop << '\n';
    }
    out.close();
    if (!out) throw std::runtime_error("Could not save configuration");
}
void load(const std::filesystem::path& path, Settings& settings, std::string& song, bool profile) {
    std::ifstream in(path);
    in.imbue(std::locale::classic());
    auto next = settings;
    auto nextSong = song;
    std::string magic;
    int version = 0;
    in >> magic >> version;
    if (version != 1 || magic != (profile ? "DRUMDRIVE-PROFILE" : "DRUMDRIVE-SESSION"))
        throw std::runtime_error("Unsupported configuration format");
    for (std::size_t i=0;i<next.keys.size();++i) {
        in >> next.keys[i] >> next.midi[i];
        if (next.keys[i]<0 || next.keys[i]>=512 || next.midi[i]<-1 || next.midi[i]>=2048)
            throw std::runtime_error("Invalid mapping");
        for (std::size_t j=0;j<i;++j)
            if ((next.keys[i] && next.keys[i]==next.keys[j]) || (next.midi[i]>=0 && next.midi[i]==next.midi[j]))
                throw std::runtime_error("Conflicting mapping");
    }
    in >> next.repeat;
    if (!profile) {
        in >> std::quoted(nextSong) >> next.sync >> next.master >> next.columns;
        if (!(next.master>=0 && next.master<=1) || next.columns<2 || next.columns>8) throw std::runtime_error("Invalid mixer settings");
        for (auto& p : next.pads) {
            in >> p.track >> p.voice >> p.transpose >> p.first >> p.last >> p.drum
                >> p.gain >> p.duration >> p.attack >> p.decay >> p.sustain >> p.release >> p.mute >> p.loop;
            auto valid = [](float n, float low, float high){return n>=low && n<=high;};
            if (p.track < -1 || p.voice<0 || p.voice>4 || p.transpose<-48 || p.transpose>48 || p.first<0 || p.last<0 ||
                p.drum<0 || p.drum>3 || !valid(p.gain,0,1) || !valid(p.duration,0.1f,4) || !valid(p.attack,0,2) ||
                !valid(p.decay,0,2) || !valid(p.sustain,0,1) || !valid(p.release,0,4))
                throw std::runtime_error("Invalid pad settings");
        }
    }
    if (!in) throw std::runtime_error("Incomplete configuration");
    settings = next;
    song = std::move(nextSong);
}
void Synth::play(Tone tone) {
    const auto at = head.load(std::memory_order_relaxed);
    if (at-tail.load(std::memory_order_acquire) == queue.size()) return;
    queue[at%queue.size()] = {tone,generation.load(std::memory_order_relaxed)};
    head.store(at+1,std::memory_order_release);
}
void Synth::panic() {
    generation.fetch_add(1,std::memory_order_release);
}
void Synth::render(float* output, int frames) {
    constexpr double sampleTime = 1.0/48000;
    constexpr double tau = 2*std::numbers::pi;
    const auto end = head.load(std::memory_order_acquire);
    const auto current = generation.load(std::memory_order_acquire);
    auto at = tail.load(std::memory_order_relaxed);
    if (seenGeneration != current) {
        for (auto& v : voices) v.active = false;
        seenGeneration = current;
    }
    while (at != end) {
        const auto request = queue[at++%queue.size()];
        if (request.generation != current) continue;
        const auto& tone = request.tone;
        voices[nextVoice++%voices.size()] = {tone,0,0,440*std::exp2((tone.pitch-69)/12.0),true};
    }
    tail.store(at,std::memory_order_release);
    const float level = master.load(std::memory_order_relaxed);
    for (int i=0;i<frames;++i) {
        double sum = 0;
        for (auto& v : voices) {
            if (!v.active) continue;
            const auto& t = v.tone;
            if (v.age >= t.duration+t.release) { v.active=false; continue; }
            auto envelope = [&](double age) {
                if (age<t.attack) return age/t.attack;
                if (age<t.attack+t.decay) return 1-(1-t.sustain)*(age-t.attack)/t.decay;
                return double(t.sustain);
            };
            const double gain = v.age<t.duration ? envelope(v.age) : envelope(t.duration)*(1-(v.age-t.duration)/t.release);
            double signal = 0, frequency = v.frequency;
            switch (t.voice) {
                case 0: signal=std::sin(tau*v.phase+2.3*std::exp(-v.age*4)*std::sin(tau*2*v.phase)); break;
                case 1: signal=v.phase<0.5 ? 0.6 : -0.6; break;
                case 2: signal=1-4*std::abs(v.phase-0.5); break;
                case 3: signal=v.phase<0.22 ? 0.7 : -0.35; break;
                case 4: signal=2*v.phase-1; break;
                case 5: frequency=46+120*std::exp(-v.age*38); signal=std::sin(tau*v.phase)*std::exp(-v.age*13); break;
                default:
                    noise ^= noise<<13; noise ^= noise>>17; noise ^= noise<<5;
                    signal=(double(noise)/2147483648.0-1)*std::exp(-v.age*(t.voice==6?20:55));
            }
            sum += signal*gain*t.gain*0.3;
            v.phase += frequency*sampleTime;
            v.phase -= std::floor(v.phase);
            v.age += sampleTime;
        }
        output[i]=float(std::tanh(sum*level));
    }
}
}
