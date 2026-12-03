// Valence (studio kit) factory preset -> plug-in state rows: @name, @matrix (the routes as the session keeps them,
// "source,dest,amount;" for all 16 slots), @maps (each route's response map), @macroNames (the eight names joined by a
// literal "\n"), @lane1Curve / @lane2Curve (the two LFOs' drawn curves, kept under the ValenceCurves child), then
// key<TAB>value<TAB>display name for every parameter (real units, as the plug-in stores them).
#include "vl/params.h"
#include "vl/preset.h"
#include <hba/core/preset_json.h>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = vl::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << "bad preset: " << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@matrix\t";
    for (int i = 0; i < vl::kModSlotCount; ++i) {
        const auto& s = p->modMatrix[static_cast<std::size_t>(i)];
        char amount[32];
        std::snprintf(amount, sizeof amount, "%.4f", static_cast<double>(s.amount));
        std::cout << (i ? ";" : "") << static_cast<int>(s.source) << "," << static_cast<int>(s.dest) << "," << amount;
    }
    std::cout << "\n@maps\t" << vl::serialiseMatrixMaps(p->modMatrix) << "\n@macroNames\t";
    for (std::size_t k = 0; k < p->macroNames.size(); ++k)
        std::cout << (k ? "\\n" : "") << p->macroNames[k];
    std::cout << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (std::size_t i = 0; i < vl::kParamCount; ++i)
        std::cout << vl::kParams[i].key << "\t" << p->params.values[i] << "\t" << vl::kParams[i].name << "\n";
}
