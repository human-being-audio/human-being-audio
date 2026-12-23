// Nitride factory preset -> plug-in state rows: @name, @modMatrix (the routes as the session keeps them), @macroNames
// (a JSON array, as the session keeps it), @lane1Curve..@lane4Curve (the four Motion modulators' drawn curves, kept
// under the NitrideCurves child), then key<TAB>value<TAB>display name for every parameter (real units; a choice is its
// index and a toggle 0 or 1, as the plug-in stores them). Quality and Touch Play are session settings a preset never
// carries: they print at their defaults.
#include "hl/params.h"
#include "hl/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = hl::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << "bad preset: " << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@modMatrix\t" << hl::serialiseRoutes(p->routes) << "\n@macroNames\t"
              << hl::serialiseMacroNames(p->macroNames) << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (const auto& s : hl::kParams)
        std::cout << s.key << "\t" << (hl::presetCarries(s.id) ? p->params[s.id] : s.def) << "\t" << s.name << "\n";
}
