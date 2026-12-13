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
struct RawExpression { uint64_t tick; float bend, modulation; };
struct RawNote {
    uint64_t start, end;
    int pitch, velocity, program, bank;
    std::array<RawExpression,16> expression;
    std::size_t count=0;
    void add(RawExpression point) {
        if (count && expression[count-1].tick==point.tick) expression[count-1]=point;
        else if (count<expression.size()) expression[count++]=point;
        else expression.back()=point;
    }
};
struct ChannelState {
    int bankMsb=0, bankLsb=0, program=0, wheel=8192, modulation=0, rpnMsb=127, rpnLsb=127, semitones=2, cents=0;
    RawExpression point(uint64_t tick) const {
        return {tick,(wheel-8192)/8192.f*(semitones+cents/100.f),modulation/127.f};
    }
};
struct RawTrack { std::string name; std::map<int,std::vector<RawNote>> channels; };
}
bool midiHit(unsigned status, unsigned pitch, unsigned velocity) {
    return status <= 255 && (status & 240) == 144 && pitch < 128 && velocity > 0 && velocity < 128;
}
Song readMidi(const std::filesystem::path& file,MidiTiming* timing) {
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
    unsigned notesRead=0;
    for (unsigned index=0; index<count; ++index) {
        if (input.read(4) != 0x4d54726b) throw std::runtime_error("Expected MIDI track chunk");
        auto track = input.chunk(input.read(4));
        RawTrack raw{"Track "+std::to_string(index+1), {}};
        std::map<std::pair<int,int>,std::vector<RawNote>> active;
        std::array<ChannelState,16> channels{};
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
                auto& state=channels[channel];
                bool expressionChanged=false;
                if (kind==12) state.program=pitch;
                if (kind==14) { state.wheel=pitch+velocity*128; expressionChanged=true; }
                if (kind==11) switch (pitch) {
                    case 0: state.bankMsb=velocity; break;
                    case 32: state.bankLsb=velocity; break;
                    case 1: state.modulation=velocity; expressionChanged=true; break;
                    case 101: state.rpnMsb=velocity; break;
                    case 100: state.rpnLsb=velocity; break;
                    case 6: case 38:
                        if (!state.rpnMsb && !state.rpnLsb) {
                            if (pitch==6) state.semitones=std::min(velocity,24);
                            else state.cents=std::min(velocity,99);
                            expressionChanged=true;
                        }
                        break;
                }
                if (expressionChanged) {
                    for (auto it=active.lower_bound({channel,0});it!=active.end() && it->first.first==channel;++it)
                        for (auto& note : it->second) note.add(state.point(tick));
                }
                if (midiHit(status,pitch,velocity)) {
                    if (++notesRead>250000) throw std::runtime_error("MIDI exceeds 250,000 notes");
                    const auto bank=channel==9?128:state.bankMsb*128+state.bankLsb;
                    auto& note=active[{channel,pitch}].emplace_back(RawNote{tick,tick,pitch,velocity,state.program,bank,{}});
                    if (state.wheel!=8192 || state.modulation) note.add(state.point(tick));
                } else if (kind == 8 || kind == 9) {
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
            auto& converted=track.steps.back().notes.emplace_back(Note{start,std::max(0.01,seconds(note.end)-start),
                note.pitch,note.velocity,note.program,note.bank,{}});
            for (std::size_t i=0;i<note.count;++i) {
                const auto& point=note.expression[i];
                converted.expression.add({float(seconds(point.tick)-start),point.bend,point.modulation});
            }
        }
    }
    if (result.empty()) throw std::runtime_error("MIDI file contains no playable notes");
    if (timing) {
        MidiTiming next;
        next.division=division;
        for (const auto& [tick,tempo] : timeline) next.tempos.push_back({tick,tempo.time,tempo.secondsPerTick});
        *timing=std::move(next);
    }
    return result;
}
void Sequencer::reset() { cursors.fill(0); shared = 0; }
std::size_t Sequencer::position(int pad, bool sync) const { return sync ? shared : cursors.at(pad); }

void save(const std::filesystem::path& path, const Settings& settings, const std::string& song, bool profile) {
    std::ofstream out(path);
    out.imbue(std::locale::classic());
    out << (profile ? "DRUMDRIVE-PROFILE" : "DRUMDRIVE-SESSION") << (profile ? " 1\n" : " 4\n");
    for (std::size_t i=0;i<settings.keys.size();++i) out << settings.keys[i] << ' ' << settings.midi[i] << '\n';
    out << settings.repeat << '\n';
    if (!profile) {
        out << std::quoted(song) << '\n' << settings.sync << ' ' << settings.master << ' ' << settings.columns << '\n';
        for (const auto& p : settings.pads)
            out << p.track << ' ' << p.voice << ' ' << p.transpose << ' ' << p.first << ' ' << p.last << ' ' << p.drum << ' '
                << p.gain << ' ' << p.duration << ' ' << p.attack << ' ' << p.decay << ' ' << p.sustain << ' '
                << p.release << ' ' << p.mute << ' ' << p.loop << '\n';
        out << int(settings.mode) << ' ' << std::quoted(settings.soundFont) << '\n';
        for (const auto& p : settings.pads) out << int(p.engine) << ' ' << p.instrument << ' ' << p.fontPreset << '\n';
        writeBank(out,settings.instruments);
        out << settings.mono << ' ' << settings.vgmMix.loop << ' ' << settings.vgmMix.mute << ' ' << settings.vgmMix.solo
            << ' ' << settings.vgmMix.fm << ' ' << settings.vgmMix.psg << ' ' << settings.vgmMix.dac << '\n';
        for (float gain : settings.vgmMix.gain) out << gain << ' ' ;
        out << '\n';
        for (const auto& p : settings.pads) out << p.sample << ' ' << p.authenticVelocity << ' ' << p.authenticDuration << '\n';
        out << settings.vgmBpm << '\n';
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
    if ((version != 1 && (profile || (version < 2 || version > 4))) || magic != (profile ? "DRUMDRIVE-PROFILE" : "DRUMDRIVE-SESSION"))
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
        next.mode=Mode::StandardMidi;
        next.vgmBpm=120;
        next.soundFont.clear();
        next.instruments=defaultInstruments();
        for (auto& pad : next.pads) { pad.engine=Engine::Legacy; pad.instrument=0; pad.fontPreset=-1; }
        next.mono=false;
        next.vgmMix={};
        for (auto& p : next.pads) { p.sample=-1; p.authenticVelocity=false; p.authenticDuration=false; }
        if (version>=2) {
            int mode=-1;
            in >> mode >> std::quoted(next.soundFont);
            if (mode<0 || mode>int(version>=4?Mode::PlayTogether:Mode::VgmAuthentic)) throw std::runtime_error("Invalid playback mode");
            next.mode=Mode(mode);
            for (auto& pad : next.pads) {
                int engine=-1;
                in >> engine >> pad.instrument >> pad.fontPreset;
                if (engine<0 || engine>3 || pad.instrument < -1 || pad.instrument>=256 || pad.fontPreset < -1 || pad.fontPreset>65535)
                    throw std::runtime_error("Invalid sound assignment");
                pad.engine=Engine(engine);
            }
            next.instruments=readBank(in);
            for (const auto& pad : next.pads) if (pad.instrument>=int(next.instruments.size()))
                throw std::runtime_error("FM instrument missing from session");
        }
    }
    if (!profile && version>=3) {
        auto& mix=next.vgmMix;
        in >> next.mono >> mix.loop >> mix.mute >> mix.solo >> mix.fm >> mix.psg >> mix.dac;
        auto valid=[](float gain){return gain>=0 && gain<=2;};
        if (mix.mute>=(1u<<vgmChannels) || mix.solo>=(1u<<vgmChannels) || !valid(mix.fm) || !valid(mix.psg) || !valid(mix.dac))
            throw std::runtime_error("Invalid VGM mixer");
        for (float& gain : mix.gain) {
            in >> gain;
            if (!valid(gain)) throw std::runtime_error("Invalid VGM channel gain");
        }
        for (auto& p : next.pads) {
            in >> p.sample >> p.authenticVelocity >> p.authenticDuration;
            if (p.sample < -1 || p.sample>=128) throw std::runtime_error("Invalid sample assignment");
        }
    }
    if (!profile && version>=4) {
        in >> next.vgmBpm;
        if (next.vgmBpm<40 || next.vgmBpm>240) throw std::runtime_error("Invalid VGM beat tempo");
    }
    if (!in) throw std::runtime_error("Incomplete configuration");
    settings = next;
    song = std::move(nextSong);
}
}
