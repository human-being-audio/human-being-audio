// Prism Vein factory preset -> plug-in state rows: @name, @chords, @modMatrix, @macroNames, @lane1Curve..@lane4Curve
// (the four Motion modulators' drawn curves), then key<TAB>value<TAB>display name.
#include "pv/params.h"
#include "pv/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = pv::parsePresetJson(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@chords\t" << pv::serialiseChordsJson(p->chords) << "\n@modMatrix\t"
              << pv::serialiseRoutes(p->routes) << "\n@macroNames\t" << pv::serialiseMacroNames(p->macroNames) << "\n";
    for (int mod = 0; mod < pv::kModCount; ++mod)
        std::cout << "@" << hba::core::curveKey(mod) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[static_cast<std::size_t>(mod)]) << "\n";
    for (std::size_t i = 0; i < pv::kParamCount; ++i) {
        const auto& s = pv::kParamSpecs[i];
        std::cout << s.key << "\t" << p->params.values[i] << "\t" << s.name << "\n";
    }
}
