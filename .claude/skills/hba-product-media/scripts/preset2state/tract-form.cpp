// Factory preset to the same state fields as the Tract Form processor.
#include "tf/params.h"
#include "tf/preset.h"
#include <hba/core/preset_json.h>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = tf::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout.precision(std::numeric_limits<float>::max_digits10);
    std::cout << "@name\t" << p->name << "\n@modMatrix\t" << tf::serialiseRoutes(p->routes)
              << "\n@macroNames\t" << tf::serialiseMacroNames(p->macroNames) << "\n";
    for (std::size_t lane = 0; lane < p->sequence.size(); ++lane)
        std::cout << "@fseq" << lane + 1 << "\t" << hba::core::serialiseCurveJson(p->sequence[lane]) << "\n";
    for (std::size_t lane = 0; lane < p->curves.size(); ++lane)
        std::cout << "@" << hba::core::curveKey(static_cast<int>(lane)) << "\t"
                  << hba::core::serialiseCurveJson(p->curves[lane]) << "\n";
    for (int i = 0; i < tf::kParamCount; ++i) {
        const auto id = static_cast<tf::ParamId>(i);
        std::cout << tf::spec(id).key << "\t" << p->params[id] << "\t" << tf::spec(id).name << "\n";
    }
}
