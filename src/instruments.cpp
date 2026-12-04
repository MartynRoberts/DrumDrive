#include "instruments.hpp"
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace dd {
InstrumentBank defaultInstruments() {
    FmPatch brass;
    FmPatch bass=brass;
    bass.algorithmFeedback=0x30;
    bass.operators[0][1]=25;
    bass.operators[3][3]=13;
    FmPatch keys=brass;
    keys.algorithmFeedback=0x15;
    keys.operators[0][0]=3;
    keys.operators[2][1]=12;
    keys.operators[3][2]=25;
    return {{"Circuit brass",brass},{"Low orbit bass",bass},{"Glass keys",keys}};
}
void writeBank(std::ostream& out, const InstrumentBank& bank) {
    out<<"DRUMDRIVE-FM 1\n"<<bank.size()<<'\n';
    for (const auto& i : bank) {
        out<<std::quoted(i.name)<<' '<<int(i.patch.algorithmFeedback)<<' '<<int(i.patch.modulation)<<' '<<int(i.patch.lfo);
        for (const auto& op : i.patch.operators) for (auto value : op) out<<' '<<int(value);
        out<<'\n';
    }
}
void saveBank(const std::filesystem::path& path, const InstrumentBank& bank) {
    std::ofstream out(path);
    writeBank(out,bank);
    out.close();
    if (!out) throw std::runtime_error("Could not save FM instrument bank");
}
InstrumentBank readBank(std::istream& in) {
    std::string magic;
    int version=0, count=0;
    in>>magic>>version>>count;
    if (magic!="DRUMDRIVE-FM" || version!=1 || count<1 || count>256)
        throw std::runtime_error("Invalid FM instrument bank");
    InstrumentBank bank(count);
    auto byte=[&](int maximum) {
        int value=0;
        if (!(in>>value) || value<0 || value>maximum) throw std::runtime_error("Invalid FM register");
        return uint8_t(value);
    };
    for (auto& i : bank) {
        if (!(in>>std::quoted(i.name)) || i.name.empty() || i.name.size()>127)
            throw std::runtime_error("Invalid FM instrument name");
        i.patch.algorithmFeedback=byte(63);
        i.patch.modulation=byte(55);
        i.patch.lfo=byte(15);
        for (auto& op : i.patch.operators) for (auto& value : op) value=byte(255);
    }
    return bank;
}
InstrumentBank loadBank(const std::filesystem::path& path) {
    if (std::filesystem::file_size(path)>1024*1024) throw std::runtime_error("FM bank exceeds 1 MiB");
    std::ifstream in(path);
    return readBank(in);
}
}
