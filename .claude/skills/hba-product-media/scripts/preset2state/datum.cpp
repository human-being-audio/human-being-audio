// Datum factory preset -> plug-in state rows: @name, @bundle (the serialised preset Datum keeps in
// DatumStateJson), then key<TAB>value<TAB>display name.
#include "dt/params.h"
#include "dt/preset.h"
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = dt::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::string bundle = dt::serializePreset(*p);
    for (auto& c : bundle)
        if (c == '\n' || c == '\t') c = ' ';  // keep the bundle on one row
    std::cout << "@name\t" << p->name << "\n@bundle\t" << bundle << "\n";
    for (std::size_t i = 0; i < dt::kParamCount; ++i) {
        const auto& s = dt::kParamSpecs[i];
        std::cout << s.key << "\t" << p->params.values[i] << "\t" << s.name << "\n";
    }
}
