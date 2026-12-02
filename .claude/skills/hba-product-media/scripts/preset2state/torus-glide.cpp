// Torus Glide factory preset -> plug-in state rows: @name, @matrix (the chord scenes), @lane1Curve..@lane4Curve (the
// Motion modulators' drawn curves), @modMatrix (the routes), @macroNames, then key<TAB>value<TAB>display name.
#include "tg/params.h"
#include "tg/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = tg::parsePresetJson(ss.str(), &err);
    if (!p) { std::cerr << "bad preset: " << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@matrix\t" << tg::serialiseMatrixJson(p->matrix) << "\n";
    for (int mod = 0; mod < tg::kModCount; ++mod)
        std::cout << "@" << hba::core::curveKey(mod) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[static_cast<std::size_t>(mod)]) << "\n";
    std::cout << "@modMatrix\t" << tg::serialiseRoutes(p->routes) << "\n@macroNames\t"
              << tg::serialiseMacroNames(p->macroNames) << "\n";
    for (const auto& s : tg::kParamSpecs)
        std::cout << s.key << "\t" << p->params[s.id] << "\t" << s.name << "\n";
}
