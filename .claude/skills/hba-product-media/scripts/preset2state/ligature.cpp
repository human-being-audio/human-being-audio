// Ligature factory song -> plug-in state rows: @name, @song (the song JSON on one line; the session keeps it in the
// root's `song` attribute next to format="2"), then key<TAB>value<TAB>display name for every host parameter (the
// APVTS PARAMs, real units: a choice's index, a toggle's 0/1). Loading a song sets only the macros, to the song's own
// values; the rest of the host parameters keep their defaults. Everything else (parts, Play values, routes, Motion,
// macro names) is inside the song.
#include "lg/params.h"
#include "lg/song.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: preset2state-ligature <song.json>\n"; return 2; }
    std::ifstream in(argv[1]); std::stringstream ss; ss << in.rdbuf();
    const auto song = lg::parseSong(ss.str());
    if (!song) { std::cerr << "bad song: " << argv[1] << "\n"; return 1; }
    const auto json = nlohmann::json::parse(lg::serialiseSong(*song)).dump();
    if (const auto back = lg::parseSong(json); !back || !(*back == *song)) {
        std::cerr << "the one-line song does not parse back to the same song\n"; return 1;
    }
    std::cout << "@name\t" << song->name << "\n@song\t" << json << "\n";
    for (int i = 0; i < lg::kHostParamCount; ++i) {
        const auto id = static_cast<lg::ParamId>(i);
        const auto& s = lg::spec(id);
        const float v = i < lg::kMacroCount ? song->macros[static_cast<std::size_t>(i)] : s.def;
        std::cout << s.key << "\t" << v << "\t" << s.name << "\n";
    }
}
