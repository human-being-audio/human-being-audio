// Orbit Tension factory preset -> plug-in state rows: @name, @modMatrix (every route slot, as the session stores it),
// @macroNames (a JSON array, as the session stores it), @lane1Curve..@lane4Curve (the four Motion modulators' drawn
// curves, kept under the OrbitTensionModCurves child; presets name them mod1Curve..mod4Curve), then
// key<TAB>value<TAB>display name for every parameter (real units; a choice is its index and a toggle 0 or 1, as the
// plug-in stores them).
#include "co/params.h"
#include "co/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = co::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@modMatrix\t" << co::serialiseRoutes(p->routes) << "\n@macroNames\t"
              << co::serialiseMacroNames(p->macroNames) << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (const auto& s : co::kParams)
        std::cout << s.key << "\t" << p->params[s.id] << "\t" << s.name << "\n";
}
