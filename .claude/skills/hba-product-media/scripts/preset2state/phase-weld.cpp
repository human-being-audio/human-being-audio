// Phase Weld (studio kit) factory preset -> plug-in state rows: @name, @modMatrix (every route, as the session stores
// it), @macroNames (the eight names joined by a literal "\n", which make_live_set.py turns into line breaks),
// @lane1Curve..@lane6Curve (Mod 1..6's drawn curves, stored as root attributes), then key<TAB>value<TAB>display name
// for every parameter (real units; a choice is its index, as the plug-in stores it: triggerSource 0 Sidechain,
// 2..5 Peer 1..4; peerSendBus 0 Off, 1..4 Peer 1..4).
#include "cd/params.h"
#include "cd/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = cd::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@modMatrix\t" << cd::serialiseRoutes(p->routes) << "\n@macroNames\t";
    for (std::size_t k = 0; k < p->macroNames.size(); ++k)
        std::cout << (k ? "\\n" : "") << p->macroNames[k];
    std::cout << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (std::size_t i = 0; i < cd::kParamCount; ++i) {
        const auto id = static_cast<cd::ParamId>(i);
        std::cout << cd::spec(id).key << "\t" << p->params[id] << "\t" << cd::spec(id).name << "\n";
    }
}
