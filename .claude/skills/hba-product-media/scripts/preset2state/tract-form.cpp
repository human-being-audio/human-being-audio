// Tract Form factory preset -> plug-in state rows: @name, then key<TAB>value<TAB>display name.
#include "tf/params.h"
#include "tf/preset.h"
#include <fstream>
#include <iostream>
#include <sstream>
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    std::string err; const auto p = tf::parsePreset(ss.str(), &err);
    if (!p) { std::cerr << err << "\n"; return 1; }
    std::cout << "@name\t" << p->name << "\n";
    for (int i = 0; i < tf::kParamCount; ++i) {
        const auto id = static_cast<tf::ParamId>(i);
        std::cout << tf::spec(id).key << "\t" << p->params[id] << "\t" << tf::spec(id).name << "\n";
    }
}
