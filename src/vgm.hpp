#pragma once
#include "core.hpp"

namespace dd {
struct VgmImport {
    InstrumentBank instruments;
    Song song;
    unsigned fmChannels = 0, psgChannels = 0, dacWrites = 0, ignoredCommands = 0;
};
VgmImport readVgm(const std::filesystem::path&);
}
