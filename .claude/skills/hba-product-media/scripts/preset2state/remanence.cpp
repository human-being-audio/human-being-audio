// Remanence factory preset -> plug-in state rows: @name, @hostProgram (the preset's line in presets/programs.txt beside
// it, counted from 0; none for a preset not listed there), @modMatrix (every route slot, as the session stores it),
// @macroNames (a JSON array, as the session stores it), @lane1Curve..@lane4Curve (the four Motion modulators' drawn
// curves, kept under the RemanenceModCurves child), then key<TAB>value<TAB>display name for every parameter (real
// units; a choice is its index and a toggle 0 or 1, as the plug-in stores them).
// A session without hostProgram is put on its program after Live has read program 0, and Live then shows every
// automated parameter as overridden (HBA-209).
#include "rm/params.h"
#include "rm/preset.h"
#include <hba/core/preset_json.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = rm::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n";
    const std::filesystem::path file(argv[1]);
    std::ifstream programs(file.parent_path() / "programs.txt");
    int line = 0;
    for (std::string entry; std::getline(programs, entry); ++line)
        if (entry == file.filename().string()) {
            std::cout << "@hostProgram\t" << line << "\n";
            break;
        }
    std::cout << "@modMatrix\t" << rm::serialiseRoutes(p->routes) << "\n@macroNames\t"
              << rm::serialiseMacroNames(p->macroNames) << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (const auto& s : rm::kParams)
        std::cout << s.key << "\t" << p->params[s.id] << "\t" << s.name << "\n";
}
