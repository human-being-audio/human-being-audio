// Torus Glide factory preset -> plug-in state rows: @name, @matrix, @lane1Curve, @lane2Curve, then
// key<TAB>value<TAB>display name.
#include "tg/params.h"
#include "tg/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    const auto p = tg::parsePresetJson(ss.str());
    if (!p) { std::cerr << "bad preset\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@matrix\t" << tg::serialiseMatrixJson(p->matrix) << "\n";
    for (int lane = 0; lane < 2; ++lane)
        std::cout << "@" << hba::core::curveKey(lane) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[static_cast<std::size_t>(lane)]) << "\n";
    const auto& specs = tg::paramSpecs();
    for (std::size_t i = 0; i < tg::kParamCount; ++i)
        std::cout << specs[i].key << "\t" << p->params.values[i] << "\t" << specs[i].name << "\n";
}
