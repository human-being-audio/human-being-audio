// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <vector>

namespace {
namespace fs = std::filesystem;

// A name the editor no longer uses, and the one it uses now. "Track" and "voice" are not here: a DAW track and a
// part's voice keep those names, and only a reader can tell which is meant. The website's Afterbar text is held to
// this table too, by web/tests/afterbar-words.test.ts.
struct Retired {
    const char* pattern;
    const char* instead;
};
const Retired retired[] = {
    {R"(\blanes?\b)", "part"},
    {R"(\bplay (context|clip|mix|song)\b)", "Play with its scope: Clip, Chain, Mix or Song"},
    {R"(\bedit part\b)", "the part's name in the grid, which opens its settings"},
    {R"(\bOUT\b)", "the part's Channel"},
    {R"(\bexport buttons?\b)", "Drag MIDI"},
    {R"(\bestimat)", "price, for what a request costs"},
    {R"(\banother from\b)", "Another after, with the clip's name"},
    {R"(\bextend\b)", "Continue from, with the take's name"},
    {R"(\barpeggiate from\b)", "Follow, with the part's name, in the part's arpeggio menu"},
    {R"(\bkit map\b)", "the kit in the part's voice menu, and Custom keys"},
    {R"(\bload wav\b)", "Load audio"},
    {R"(\bmidi xn\b)", "Record MIDI, for every part"},
};

// Literals that name a component, not text a player reads: tests find controls by them and a screen reader reads
// the title instead.
const std::pair<const char*, const char*> identifiers[] = {{"Arrangement.h", "lane"}};

struct Text {
    std::string file;
    int line;
    std::string text;
};

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream all;
    all << in.rdbuf();
    return all.str();
}

// Every string literal in a C++ source between two offsets, adjacent literals joined as the compiler joins them.
// Comments, character literals and #include lines are skipped.
void literals(const std::string& file, const std::string& src, size_t from, size_t to, std::vector<Text>& out) {
    int line = 1;
    for (size_t i = 0; i < from && i < src.size(); ++i)
        line += src[i] == '\n';
    auto quoted = [&](size_t& i) {
        std::string text;
        if (src[i] == 'R') {
            const size_t open = src.find('(', i + 2);
            const std::string end = ")" + src.substr(i + 2, open - i - 2) + "\"";
            const size_t close = src.find(end, open);
            text = src.substr(open + 1, close - open - 1);
            for (size_t k = i; k < close + end.size(); ++k)
                line += src[k] == '\n';
            i = close + end.size();
            return text;
        }
        for (++i; i < src.size() && src[i] != '"'; ++i) {
            if (src[i] == '\\' && i + 1 < src.size())
                text += src[++i] == 'n' ? '\n' : src[i];
            else
                text += src[i];
        }
        ++i;
        return text;
    };
    auto startsLiteral = [&](size_t i) {
        if (src[i] == '"')
            return true;
        return src[i] == 'R' && i + 1 < src.size() && src[i + 1] == '"' &&
               (i == 0 || !(std::isalnum(static_cast<unsigned char>(src[i - 1])) || src[i - 1] == '_'));
    };
    for (size_t i = from; i < to && i < src.size();) {
        const char c = src[i];
        if (c == '\n') {
            ++line;
            ++i;
        } else if (src.compare(i, 2, "//") == 0) {
            i = src.find('\n', i);
        } else if (src.compare(i, 2, "/*") == 0) {
            const size_t end = src.find("*/", i) + 2;
            for (; i < end; ++i)
                line += src[i] == '\n';
        } else if (c == '#' && src.compare(i, 8, "#include") == 0) {
            i = src.find('\n', i);
        } else if (c == '\'' && !(i > 0 && std::isalnum(static_cast<unsigned char>(src[i - 1])))) {
            i = src.find('\'', i + (src[i + 1] == '\\' ? 3 : 2)) + 1;
        } else if (startsLiteral(i)) {
            const int at = line;
            std::string text = quoted(i);
            for (;;) {
                size_t k = i;
                int lines = 0;
                for (; k < src.size() && std::isspace(static_cast<unsigned char>(src[k])); ++k)
                    lines += src[k] == '\n';
                if (k >= src.size() || !startsLiteral(k))
                    break;
                line += lines;
                i = k;
                text += quoted(i);
            }
            out.push_back({file, at, text});
        } else
            ++i;
    }
}

std::vector<Text> playerText() {
    const fs::path root = AB_SOURCE_DIR;
    std::vector<Text> all;
    for (const auto& entry : fs::directory_iterator(root)) {
        const auto ext = entry.path().extension().string();
        if (!entry.is_regular_file() || (ext != ".h" && ext != ".cpp" && ext != ".mm"))
            continue;
        const auto name = entry.path().filename().string();
        const auto src = read(entry.path());
        size_t from = 0, to = src.size();
        // Compose.cpp is mostly what the model is sent. Only route()'s reasons and button captions are the editor's.
        if (name == "Compose.cpp") {
            from = src.find("Route route(");
            to = src.find("double forecast(");
            REQUIRE(from != std::string::npos);
            REQUIRE(to != std::string::npos);
        }
        literals(name, src, from, to, all);
    }
    std::istringstream manual(read(AB_README));
    int line = 0;
    for (std::string text; std::getline(manual, text);)
        all.push_back({"README.md", ++line, text});
    return all;
}
} // namespace

TEST_CASE("No text a player reads uses a retired name, and each failure names the word to use instead", "[words]") {
    const auto all = playerText();
    REQUIRE(all.size() > 1000);
    for (const auto& r : retired) {
        const bool exact = std::string(r.pattern) == R"(\bOUT\b)";
        const std::regex word(r.pattern, exact ? std::regex::ECMAScript : std::regex::ECMAScript | std::regex::icase);
        for (const auto& t : all) {
            if (!std::regex_search(t.text, word))
                continue;
            const bool identifier = std::any_of(std::begin(identifiers), std::end(identifiers),
                                                [&](auto& id) { return t.file == id.first && t.text == id.second; });
            if (identifier)
                continue;
            FAIL_CHECK(t.file << ":" << t.line << " says \"" << t.text << "\". Say " << r.instead << " instead.");
        }
    }
}

TEST_CASE("The retired-name reader finds literals the way the compiler joins them", "[words]") {
    std::vector<Text> found;
    const std::string src =
        "// \"commented\"\n#include \"Skip.h\"\nf('\"', \"one \"\n  \"two\", R\"x(raw \"q\")x\");\n";
    literals("t.h", src, 0, src.size(), found);
    REQUIRE(found.size() == 2);
    CHECK(found[0].text == "one two");
    CHECK(found[0].line == 3);
    CHECK(found[1].text == "raw \"q\"");
    CHECK(found[1].line == 4);
}
