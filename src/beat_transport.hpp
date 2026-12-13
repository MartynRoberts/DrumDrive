#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dd {
constexpr unsigned performanceRate=48000;
inline uint64_t performanceFrame(double seconds) {
    return uint64_t(std::llround(std::clamp(seconds*performanceRate,0.0,9007199254740991.0)));
}

struct MidiTiming {
    struct Tempo { uint64_t tick; double seconds, secondsPerTick; };
    unsigned division=480;
    std::vector<Tempo> tempos;
    uint64_t beatEnd(uint64_t beat) const {
        if (tempos.empty()) return performanceFrame(beat*0.5);
        const auto tick=beat*division;
        const auto end=std::upper_bound(tempos.begin(),tempos.end(),tick,
            [](uint64_t value,const Tempo& tempo){return value<tempo.tick;});
        const auto& tempo=*(end-1);
        return performanceFrame(tempo.seconds+(tick-tempo.tick)*tempo.secondsPerTick);
    }
};

// One active beat and one early hit. Only rendered frames advance the playhead.
class BeatTransport {
    uint64_t frame=0, end=0, queued=0, beat=0, resumeFrame=0;
public:
    uint64_t position() const { return frame; }
    uint64_t currentBeat() const { return beat; }
    uint64_t nextBeat() const { return beat+1; }
    uint64_t boundary() const { return end; }
    uint64_t lastResume() const { return resumeFrame; }
    bool active() const { return frame<end; }
    bool buffered() const { return queued!=0; }

    bool hit(uint64_t nextEnd) {
        if (buffered() || nextEnd<=end) return false;
        if (active()) queued=nextEnd;
        else { end=nextEnd; resumeFrame=frame; ++beat; }
        return true;
    }
    unsigned frames(unsigned requested) const {
        return unsigned(std::min<uint64_t>(requested,end-frame));
    }
    void advance(unsigned rendered) {
        frame+=frames(rendered);
        if (frame==end && queued) { end=queued; queued=0; ++beat; }
    }
};
}
