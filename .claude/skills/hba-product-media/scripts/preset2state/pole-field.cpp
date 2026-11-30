// Pole Field factory preset -> plug-in state rows: @name, then key<TAB>value<TAB>display name.
#include "pf/params.h"
#include "pf/preset.h"
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    const auto p = pf::parsePreset(ss.str());
    if (!p) { std::cerr << "bad preset\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n";
    for (int i = 0; i < pf::kParamCount; ++i) {
        const auto id = static_cast<pf::ParamId>(i);
        std::cout << pf::spec(id).key << "\t" << p->params[id] << "\t" << pf::spec(id).name << "\n";
    }
}
