// Pole Field (2.x, studio kit) factory preset -> plug-in state rows: @name, @modMatrix (every matrix slot, as the
// session stores it), @macroNames (JSON array), @lane<N>Curve (the Motion modulators' drawn curves, stored under the
// PoleFieldModCurves child as lane1Curve..lane4Curve), then key<TAB>value<TAB>display name.
#include "pf/params.h"
#include "pf/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = pf::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n";
    std::cout << "@modMatrix\t" << pf::serialiseRoutes(p->routes) << "\n";
    std::cout << "@macroNames\t" << pf::serialiseMacroNames(p->macroNames) << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (int i = 0; i < pf::kParamCount; ++i) {
        const auto id = static_cast<pf::ParamId>(i);
        std::cout << pf::spec(id).key << "\t" << p->params[id] << "\t" << pf::spec(id).name << "\n";
    }
}
