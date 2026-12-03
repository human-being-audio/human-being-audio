// Livecut Redux (3.x, studio kit) factory preset -> plug-in state rows: @name, @modMatrix (every matrix slot, as the
// session stores it), @macroNames (JSON array), @lane<N>Curve (the two Motion modulators' drawn curves, stored under
// the LivecutModCurves child as lane1Curve..lane2Curve), then key<TAB>value<TAB>display name for every parameter
// (the performance ones, Cut and Latch, at their defaults: a preset does not carry them).
#include "lc/params.h"
#include "lc/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = lc::parsePresetJson(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n";
    std::cout << "@modMatrix\t" << lc::serialiseRoutes(p->routes) << "\n";
    std::cout << "@macroNames\t" << lc::serialiseMacroNames(p->macroNames) << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (std::size_t i = 0; i < lc::kParamCount; ++i) {
        const auto id = static_cast<lc::ParamId>(i);
        std::cout << lc::spec(id).key << "\t" << p->params[id] << "\t" << lc::spec(id).name << "\n";
    }
}
