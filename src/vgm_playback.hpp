#pragma once
#include "instruments.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace dd {
struct Stereo {
    float left=0, right=0;
    Stereo& operator+=(Stereo value) { left+=value.left; right+=value.right; return *this; }
    Stereo operator*(float gain) const { return {left*gain,right*gain}; }
};
constexpr unsigned vgmSampleRate=44100, vgmChannels=11, vgmDacChannel=10;
inline constexpr std::array vgmLabels{"FM 1","FM 2","FM 3","FM 4","FM 5","FM 6",
    "PSG tone 1","PSG tone 2","PSG tone 3","PSG noise","DAC percussion"};
enum class VgmOp:uint8_t { Fm, Psg, StereoMask, Bank, Seek, Dac, Setup, Data, Rate, Start, Stop, Fast };
struct VgmEvent {
    uint32_t sample=0;
    VgmOp op{};
    uint8_t a=0,b=0,c=0;
    uint32_t x=0,y=0;
};
struct VgmBlock { uint32_t offset=0, size=0; };
struct VgmBank {
    std::vector<uint8_t> bytes;
    std::vector<VgmBlock> blocks;
};
struct VgmSample {
    std::vector<uint8_t> bytes;
    unsigned rate=0;
    uint8_t pan=0xc0;
};
struct VgmVoiceState {
    std::array<std::array<uint8_t,256>,2> fm{};
    std::array<uint8_t,6> keys{};
    std::array<uint16_t,3> period{};
    std::array<uint8_t,4> attenuation{15,15,15,15};
    uint8_t noise=0, psgPan=255, psgLatch=0, dac=128;
};
struct VgmClip {
    VgmVoiceState initial;
    uint32_t begin=0, end=0, firstEvent=0;
    uint8_t channel=0;
};
struct VgmProgram {
    uint32_t fmClock=0, psgClock=0, length=0, loopSample=0, loopEvent=0;
    uint16_t psgFeedback=9;
    uint8_t psgWidth=16, psgFlags=0;
    bool loop=false, invalidLoop=false, dualFm=false, dualPsg=false;
    std::vector<VgmEvent> events;
    std::array<VgmBank,64> banks;
    std::array<uint64_t,256> unsupported{};
    uint64_t supported=0;
    uint32_t unsupportedHeaders=0;
    std::vector<VgmClip> clips;
    std::vector<VgmSample> samples;
};
using VgmBytes=std::vector<uint8_t>;
VgmBytes readVgmBytes(const std::filesystem::path&);
VgmProgram decodeVgm(const VgmBytes&, bool extract=true);

struct VgmMix {
    std::array<float,vgmChannels> gain{1,1,1,1,1,1,1,1,1,1,1};
    unsigned mute=0, solo=0;
    float fm=1, psg=1, dac=1;
    bool loop=false;
};
struct VgmChannelState {
    float hz=0, level=0;
    uint16_t frequency=0;
    uint8_t keyMask=0, algorithm=0, feedback=0, pan=0;
    bool active=false;
    FmPatch patch;
};
struct VgmStatus {
    uint64_t dacReplayed=0, dacDropped=0, dacDisabled=0;
    uint32_t position=0, loops=0;
    std::array<VgmChannelState,vgmChannels> channels;
};
class VgmPlayer {
    struct State;
    std::unique_ptr<State> state;
public:
    VgmPlayer();
    ~VgmPlayer();
    void start(const VgmProgram&,const VgmMix& mix={});
    void startClip(const VgmProgram&,const VgmClip&,float durationScale=1);
    void stop();
    void setMix(const VgmMix&);
    bool active() const;
    VgmStatus status() const;
    Stereo tick(); // one frame at the VGM timebase
    Stereo tick48k();
};

struct AudioReport { uint64_t frames=0, clipped=0; float leftPeak=0,rightPeak=0; VgmStatus playback; };
AudioReport renderVgmWav(const VgmProgram&,const std::filesystem::path&,unsigned loops=0,const VgmMix& mix={});
}
