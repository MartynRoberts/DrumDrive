#pragma once
#include "vgm_playback.hpp"
#include <atomic>
#include <algorithm>

namespace dd {
class VgmAudio {
    struct Hit { int index; float gain, duration; bool sample; };
    struct Voice {
        VgmPlayer player;
        const VgmSample* sample=nullptr;
        float gain=0;
        double position=0;
    };
    std::array<Voice,12> voices;
    std::array<Hit,256> queue{};
    std::atomic<unsigned> head{0},tail{0};
    unsigned next=0;
    const VgmProgram* program=nullptr;
public:
    VgmPlayer arrangement;

    // Call setProgram and stop with rendering suspended and on the producer thread.
    void setProgram(const VgmProgram* nextProgram) {
        stop();
        program=nextProgram;
    }
    void stop() {
        arrangement.stop();
        for (auto& voice : voices) { voice.player.stop(); voice.sample=nullptr; }
        tail.store(head.load(std::memory_order_relaxed),std::memory_order_relaxed);
    }
    void trigger(int index,float gain,float duration=1,bool sample=false) {
        const auto write=head.load(std::memory_order_relaxed);
        if (index<0 || write-tail.load(std::memory_order_acquire)>=queue.size()) return;
        queue[write%queue.size()]={index,gain,duration,sample};
        head.store(write+1,std::memory_order_release);
    }
    void acceptHits() {
        auto read=tail.load(std::memory_order_relaxed);
        const auto write=head.load(std::memory_order_acquire);
        while (read!=write) {
            const auto hit=queue[read++%queue.size()];
            if (!program) continue;
            auto& voice=voices[next++%voices.size()];
            voice.player.stop();
            voice.sample=nullptr;
            voice.gain=hit.gain;
            voice.position=0;
            if (hit.sample && std::size_t(hit.index)<program->samples.size()) {
                voice.sample=&program->samples[hit.index];
            } else if (!hit.sample && std::size_t(hit.index)<program->clips.size()) {
                voice.player.startClip(*program,program->clips[hit.index],hit.duration);
            }
        }
        tail.store(read,std::memory_order_release);
    }
    Stereo tick() {
        auto out=arrangement.active()?arrangement.tick48k():Stereo{};
        for (auto& voice : voices) {
            if (voice.player.active()) out+=voice.player.tick48k()*voice.gain;
            if (!voice.sample) continue;
            const auto& sample=*voice.sample;
            const auto index=std::size_t(voice.position);
            const auto following=std::min(index+1,sample.bytes.size()-1);
            const auto value=(sample.bytes[index]+(sample.bytes[following]-sample.bytes[index])*
                (voice.position-index)-128)*voice.gain/768;
            if (sample.pan&128) out.left+=float(value);
            if (sample.pan&64) out.right+=float(value);
            voice.position+=sample.rate/48000.0;
            if (voice.position>=sample.bytes.size()) voice.sample=nullptr;
        }
        return out;
    }
};
}
