// Backplane (studio kit) factory preset -> plug-in state rows: @name, @modMatrix (every route, as the session stores it),
// @macroNames (the eight names joined by a literal "\n", which make_live_set.py turns into line breaks), @lutCurve
// (the LUT Lab's drawn shaper), @lane1Curve..@lane6Curve (Mod 1..6's drawn curves, root attributes), then
// key<TAB>value<TAB>display name for every parameter (real units; a choice is its index, as the plug-in stores it).
// Quality and Audition print their defaults: Presets::applyPreset skips them, so a preset clicked in a fresh instance
// leaves them there (and a non-zero Audition would play the built-in loop instead of the track).
#include "bn/params.h"
#include "bn/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = bn::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@modMatrix\t" << bn::serialiseRoutes(p->routes) << "\n@macroNames\t";
    for (std::size_t k = 0; k < p->macroNames.size(); ++k)
        std::cout << (k ? "\\n" : "") << p->macroNames[k];
    std::cout << "\n@lutCurve\t" << bn::serialiseLutCurve(p->lutCurve) << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (std::size_t i = 0; i < bn::kParamCount; ++i) {
        const auto id = static_cast<bn::ParamId>(i);
        const bool keep = id == bn::ParamId::quality || id == bn::ParamId::auditionLoop;
        std::cout << bn::spec(id).key << "\t" << (keep ? bn::spec(id).def : p->params[id]) << "\t" << bn::spec(id).name
                  << "\n";
    }
}
