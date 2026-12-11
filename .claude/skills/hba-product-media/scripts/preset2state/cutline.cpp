// Cutline factory preset -> plug-in state rows: @name, @bank (serialised groove bank), @matrix (every matrix slot),
// @macroNames (the eight names joined by a literal "\n", which make_live_set.py turns into line breaks),
// @lane<N>Curve (the Motion modulators' drawn curves), then key<TAB>value<TAB>display name for every parameter,
// the eight lanes' drum voices and the kit bus included.
#include "cl/groove_json.h"
#include "cl/params.h"
#include "cl/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = cl::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@bank\t" << cl::serialiseGrooveBank(p->bank) << "\n";
    std::cout << "@matrix\t" << cl::serialiseRoutes(p->routes) << "\n@macroNames\t";
    for (std::size_t k = 0; k < p->macroNames.size(); ++k)
        std::cout << (k ? "\\n" : "") << p->macroNames[k];
    std::cout << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (int i = 0; i < cl::kParamCount; ++i) {
        const auto id = static_cast<cl::ParamId>(i);
        std::cout << cl::spec(id).key << "\t" << p->params[id] << "\t" << cl::spec(id).name << "\n";
    }
}
