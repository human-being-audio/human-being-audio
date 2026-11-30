// Cutline factory preset -> plug-in state rows: @name, @bank (serialised groove bank), then
// key<TAB>value<TAB>display name.
#include "cl/groove_json.h"
#include "cl/params.h"
#include "cl/preset.h"
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = cl::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n@bank\t" << cl::serialiseGrooveBank(p->bank) << "\n";
    for (int i = 0; i < cl::kParamCount; ++i) {
        const auto id = static_cast<cl::ParamId>(i);
        std::cout << cl::spec(id).key << "\t" << p->params[id] << "\t" << cl::spec(id).name << "\n";
    }
}
