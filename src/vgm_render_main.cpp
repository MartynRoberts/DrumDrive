#include "vgm_playback.hpp"
#include <array>
#include <charconv>
#include <iostream>
#include <stdexcept>
#include <string_view>

int main(int argc,char** argv) {
    if (argc<3 || argc>5) {
        std::cerr<<"Usage: drumdrive-vgm-render input.vgm output.wav [extra-loops] [solo-channel 1-11]\n";
        return 2;
    }
    try {
        auto unsignedArg=[](std::string_view value) {
            unsigned result=0;
            const auto parsed=std::from_chars(value.data(),value.data()+value.size(),result);
            if (parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size()) throw std::runtime_error("Invalid numeric argument");
            return result;
        };
        auto path=[](std::string_view s){ return std::filesystem::path(std::u8string(s.begin(),s.end())); };
        const auto input=path(argv[1]), output=path(argv[2]);
        if (std::filesystem::exists(output) && std::filesystem::equivalent(input,output))
            throw std::runtime_error("WAV output must be a different file from the VGM input");
        const auto program=dd::decodeVgm(dd::readVgmBytes(input),false);
        dd::VgmMix mix;
        const auto loops=argc>3?unsignedArg(argv[3]):0;
        if (argc>4) {
            const auto channel=unsignedArg(argv[4]);
            if (channel<1 || channel>dd::vgmChannels) throw std::runtime_error("Solo channel must be between 1 and 11");
            mix.solo=1u<<(channel-1);
        }
        const auto report=dd::renderVgmWav(program,output,loops,mix);
        const auto& playback=report.playback;
        std::cout<<"Frames "<<report.frames<<" | Peak L "<<report.leftPeak<<" R "<<report.rightPeak
                 <<" | Clipped frames "<<report.clipped<<" | DAC replayed "<<playback.dacReplayed
                 <<" disabled "<<playback.dacDisabled<<" dropped "<<playback.dacDropped
                 <<" | Loops "<<playback.loops<<"\n";
        for (unsigned i=0;i<program.unsupported.size();++i)
            if (program.unsupported[i]) std::cout<<"Unsupported 0x"<<std::hex<<i<<std::dec<<": "<<program.unsupported[i]<<'\n';
        if (program.unsupportedHeaders || program.dualFm || program.dualPsg)
            std::cout<<"Header indicates additional chips or variants; inspect compatibility before comparing.\n";
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
