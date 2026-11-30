// Prism Vein factory preset -> plug-in state rows: @name, @mask (PrismVeinChordMask), then
// key<TAB>value<TAB>display name.
#include "pv/params.h"
#include "pv/preset.h"
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = pv::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@mask\t" << p->chordMask << "\n";
    for (std::size_t i = 0; i < pv::kParamCount; ++i) {
        const auto& s = pv::kParamSpecs[i];
        std::cout << s.key << "\t" << p->params.values[i] << "\t" << s.name << "\n";
    }
}
