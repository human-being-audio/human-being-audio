// Hitglide factory preset -> plug-in state rows: @name, @modMatrix (every route slot, as the session stores it),
// @macroNames (a JSON array, as the session stores it), @lane1Curve..@lane4Curve (the four Motion modulators' drawn
// curves, kept under the HitglideModCurves child), then key<TAB>value<TAB>display name for every parameter (real units;
// a choice is its index, as the plug-in stores it). Fire, Touch Play and Mix Lock are session-only (presetCarries), so
// they print their defaults, off.
#include "rc/params.h"
#include "rc/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = rc::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@modMatrix\t" << rc::serialiseRoutes(p->routes) << "\n@macroNames\t"
              << rc::serialiseMacroNames(p->macroNames) << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (const auto& s : rc::kParams)
        std::cout << s.key << "\t" << (rc::presetCarries(s.id) ? p->params[s.id] : s.def) << "\t" << s.name << "\n";
}
