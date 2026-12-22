// Subprint 2.x (studio kit) factory preset -> plug-in state rows: @name, @autoPrint, @printRoot, @printStacks,
// @modMatrix (every route), @macroNames (the eight names joined by a literal "\n"), @lane1Curve..@lane6Curve (the six
// Motion modulators' drawn curves, kept under the SubprintCurves child), then key<TAB>value<TAB>display name for
// every parameter.
#include "ln/params.h"
#include "ln/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = ln::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@autoPrint\t" << (p->autoPrint ? 1 : 0) << "\n@printRoot\t" << p->printRoot
              << "\n@printStacks\t" << p->printStacks << "\n@modMatrix\t" << ln::serialiseRoutes(p->routes)
              << "\n@macroNames\t";
    for (std::size_t k = 0; k < p->macroNames.size(); ++k)
        std::cout << (k ? "\\n" : "") << p->macroNames[k];
    std::cout << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (int i = 0; i < ln::kParamCount; ++i) {
        const auto& s = ln::spec(static_cast<ln::ParamId>(i));
        std::cout << s.key << "\t" << p->params[static_cast<ln::ParamId>(i)] << "\t" << s.name << "\n";
    }
}
