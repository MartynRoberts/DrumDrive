#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

namespace dd {
struct FmPatch {
    // Register order is DT/MUL, TL, RS/AR, AM/D1R, D2R, SL/RR, SSG-EG.
    std::array<std::array<uint8_t,7>,4> operators{{
        {1,42,31,9,4,0x48,0}, {2,29,31,7,3,0x48,0},
        {1,32,31,12,5,0x38,0}, {1,4,31,6,2,0x47,0}
    }};
    uint8_t algorithmFeedback = 0x24;
    uint8_t modulation = 0;
    uint8_t lfo = 0;
    bool operator==(const FmPatch&) const = default;
};
struct Instrument {
    std::string name;
    FmPatch patch;
};
using InstrumentBank = std::vector<Instrument>;
InstrumentBank defaultInstruments();
void writeBank(std::ostream&, const InstrumentBank&);
InstrumentBank readBank(std::istream&);
void saveBank(const std::filesystem::path&, const InstrumentBank&);
InstrumentBank loadBank(const std::filesystem::path&);
enum class Engine { Legacy, Ym2612, Psg, SoundFont };
enum class Mode { StandardMidi, SoundFont, MegaDrive, Vgm, Hybrid, OriginalVgm, VgmSolo, VgmAuthentic, PlayTogether };

struct ExpressionPoint { float time = 0, bend = 0, modulation = 0; };
struct Expression {
    std::array<ExpressionPoint,16> points{};
    uint8_t count = 0;
    void add(ExpressionPoint point) {
        if (count && point.time==points[count-1].time) points[count-1]=point;
        else if (count<points.size()) points[count++]=point;
        else points.back()=point;
    }
};

}
