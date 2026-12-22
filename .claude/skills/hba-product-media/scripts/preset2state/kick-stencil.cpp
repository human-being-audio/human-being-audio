// Kick Stencil (studio kit) factory preset -> plug-in state rows: @name, @bundle (the kick's curves and the pattern Kick Stencil
// keeps in KickStencilStateJson), @routes / @modCurves / @macroNames (what KickStencilRoutesJson, KickStencilModCurvesJson and
// KickStencilMacroNamesJson hold: without KickStencilRoutesJson the plug-in takes the session for a Kick Stencil 1.x one and migrates
// it, and without the others it loads the default curves and macro names), then key<TAB>value<TAB>display name.
#include "dt/params.h"
#include "dt/preset.h"
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = dt::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    const auto oneRow = [](std::string text) {
        for (auto& c : text)
            if (c == '\n' || c == '\t') c = ' ';
        return text;
    };
    std::cout << "@name\t" << p->name << "\n@bundle\t" << oneRow(dt::serializeEnvelopesAndPattern(p->patch())) << "\n@routes\t"
              << oneRow(dt::serializeRoutes(p->routes)) << "\n@modCurves\t" << oneRow(dt::serializeModCurves(p->curves))
              << "\n@macroNames\t" << oneRow(dt::serializeMacroNames(p->macroNames)) << "\n";
    for (std::size_t i = 0; i < dt::kParamCount; ++i) {
        const auto& s = dt::kParamSpecs[i];
        std::cout << s.key << "\t" << p->params.values[i] << "\t" << s.name << "\n";
    }
}
