// Kymogram factory preset -> plug-in state rows: @name, @modMatrix (every route slot, as the session stores it),
// @macroNames (a JSON array, as the session stores it), @lane1Curve..@lane6Curve (LFO 1-4 and Func 1-2's drawn
// curves, kept under the KymogramCurves child), then key<TAB>value<TAB>display name for every parameter (real units;
// a choice is its index and a toggle 0 or 1, as the plug-in stores them). Factory presets play a built-in source
// chosen by `source`; only a player's own sample rides in the session (a UserSample child), so no sample is printed.
// Quality and Touch Play are session settings a preset never carries: parsePreset leaves them at their defaults.
#include "vn/params.h"
#include "vn/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = vn::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@modMatrix\t" << vn::serialiseRoutes(p->routes) << "\n@macroNames\t"
              << vn::serialiseMacroNames(p->macroNames) << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (const auto& s : vn::kParams)
        std::cout << s.key << "\t" << p->params[s.id] << "\t" << s.name << "\n";
}
