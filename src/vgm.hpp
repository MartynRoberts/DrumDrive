#pragma once
#include "core.hpp"
#include "vgm_playback.hpp"

namespace dd {
struct VgmImport {
    InstrumentBank instruments;
    Song song;
    std::shared_ptr<VgmProgram> native;
    bool clipLimitReached=false;
    unsigned fmChannels = 0, psgChannels = 0, dacWrites = 0, ignoredCommands = 0;
};
VgmImport readVgm(const std::filesystem::path&);
}
