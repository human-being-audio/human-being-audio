// Strike Body (studio kit) factory preset -> plug-in state rows: @name, @modMatrix (every route, as the session
// stores it), @macroNames (the eight names joined by a literal "\n", which make_live_set.py turns into line
// breaks), @lane<N>Curve (Env 1, Env 2 and the LFO's drawn curves, stored as root attributes lane1Curve..lane3Curve),
// then key<TAB>value<TAB>display name for every parameter (real units, as the plug-in stores them).
#include "sb/params.h"
#include "sb/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = sb::parsePresetJson(ss.str(), &err);
    if (!p) { std::cerr << "bad preset: " << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n";
    std::cout << "@modMatrix\t" << sb::serialiseRoutes(p->routes) << "\n@macroNames\t";
    for (std::size_t k = 0; k < p->macroNames.size(); ++k)
        std::cout << (k ? "\\n" : "") << p->macroNames[k];
    std::cout << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    const auto& specs = sb::paramSpecs();
    for (std::size_t i = 0; i < sb::kParamCount; ++i)
        std::cout << specs[i].key << "\t" << p->params.values[i] << "\t" << specs[i].name << "\n";
}
