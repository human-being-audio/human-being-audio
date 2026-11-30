// Strike Body factory preset -> plug-in state rows: @name, then key<TAB>value<TAB>display name.
#include "sb/params.h"
#include "sb/preset.h"
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    const auto p = sb::parsePresetJson(ss.str());
    if (!p) { std::cerr << "bad preset\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n";
    const auto& specs = sb::paramSpecs();
    for (std::size_t i = 0; i < sb::kParamCount; ++i)
        std::cout << specs[i].key << "\t" << p->params.values[i] << "\t" << specs[i].name << "\n";
}
