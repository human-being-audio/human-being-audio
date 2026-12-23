// Peak Mantle factory preset -> plug-in state rows: @name, @modMatrix (every route slot, as the session stores it),
// @macroNames (a JSON array, as the session stores it), @lane1Curve..@lane4Curve (the four Motion modulators' drawn
// curves, kept under the PeakMantleModCurves child), then key<TAB>value<TAB>display name for every parameter (real
// units; a choice is its index, as the plug-in stores it). Latency, Oversample, Lock Mix and Delta are the session's
// (presetCarries), so they print their defaults: Precision, 8x, off and off.
#include "cr/params.h"
#include "cr/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = cr::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@modMatrix\t" << cr::serialiseRoutes(p->routes) << "\n@macroNames\t"
              << cr::serialiseMacroNames(p->macroNames) << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (const auto& s : cr::kParams)
        std::cout << s.key << "\t" << (cr::presetCarries(s.id) ? p->params[s.id] : s.def) << "\t" << s.name << "\n";
}
