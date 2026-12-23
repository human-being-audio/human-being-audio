// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/preset_save.h>

#include <catch2/catch_test_macros.hpp>

#include <barrier>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using hba::host::PresetSaveFlow;
using hba::host::PresetSaveResult;
using hba::host::PresetSaveStatus;
using hba::host::writeUserPreset;

namespace {

// A fresh folder under the system's temporary one, removed when the test ends.
struct Scratch {
    fs::path root;
    Scratch() {
        std::random_device seed;
        root = fs::temp_directory_path() / ("hba-preset-save-" + std::to_string(seed()));
        fs::create_directories(root);
    }
    ~Scratch() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;
};

std::string readText(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<std::string> namesIn(const fs::path& directory) {
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator(directory))
        names.push_back(hba::host::pathText(entry.path().filename()));
    return names;
}

// Records every prompt the flow raises and answers none of them by itself.
struct Screen {
    std::vector<std::string> asked; // "name:X", "replace:X" or "error:message"
    PresetSaveFlow::Prompts prompts() {
        return {[this](const std::string& name) { asked.push_back("name:" + name); },
                [this](const std::string& name) { asked.push_back("replace:" + name); },
                [this](const std::string& message) { asked.push_back("error:" + message); }};
    }
};

} // namespace

TEST_CASE("A preset is written into the folder under its name", "[preset-save]") {
    Scratch scratch;
    const auto folder = scratch.root / "Human Being Audio" / "Product" / "Presets";
    const auto result = writeUserPreset(folder, "  Night Bass ", "{\"a\":1}", false);
    REQUIRE(result.ok());
    CHECK(result.name == "Night Bass");
    CHECK(result.file == folder / "Night Bass.json");
    CHECK(readText(result.file) == "{\"a\":1}");
    CHECK(namesIn(folder) == std::vector<std::string>{"Night Bass.json"}); // no temporary left behind
}

TEST_CASE("A name a file cannot hold is refused before anything is written", "[preset-save]") {
    Scratch scratch;
    CHECK(writeUserPreset(scratch.root, "   ", "{}", false).status == PresetSaveStatus::emptyName);
    CHECK(writeUserPreset(scratch.root, "////", "{}", false).status == PresetSaveStatus::unusableName);
    CHECK(writeUserPreset(scratch.root, " ..?.. ", "{}", false).status == PresetSaveStatus::unusableName);
    CHECK(fs::is_empty(scratch.root));
}

TEST_CASE("A preset's file name keeps what every system allows", "[preset-save]") {
    using hba::host::presetFileStem;
    CHECK(presetFileStem("Sub: Low/High?") == "Sub LowHigh");
    CHECK(presetFileStem(".hidden.") == "hidden");
    CHECK(presetFileStem("con") == "con_");
    CHECK(presetFileStem("Console") == "Console");
    const std::string longName(200, 'a');
    CHECK(presetFileStem(longName).size() == 128);
    std::string wide;
    for (int i = 0; i < 100; ++i)
        wide += "\xC3\xA9"; // é, two bytes each
    const auto stem = presetFileStem(wide);
    CHECK(stem.size() == 128);
    CHECK((static_cast<unsigned char>(stem.back()) & 0xc0) == 0x80); // ends on a whole character
}

TEST_CASE("An existing preset is replaced only when asked", "[preset-save]") {
    Scratch scratch;
    REQUIRE(writeUserPreset(scratch.root, "Lead", "first", false).ok());
    const auto clash = writeUserPreset(scratch.root, "Lead", "second", false);
    CHECK(clash.status == PresetSaveStatus::exists);
    CHECK(readText(scratch.root / "Lead.json") == "first");
    REQUIRE(writeUserPreset(scratch.root, "Lead", "second", true).ok());
    CHECK(readText(scratch.root / "Lead.json") == "second");
    CHECK(namesIn(scratch.root) == std::vector<std::string>{"Lead.json"});
}

TEST_CASE("Two simultaneous saves to a new name have one winner and one clash", "[preset-save]") {
    Scratch scratch;
    std::barrier start(2);
    PresetSaveResult first;
    std::thread writer([&] {
        start.arrive_and_wait();
        first = writeUserPreset(scratch.root, "Lead", "first", false);
    });
    start.arrive_and_wait();
    const auto second = writeUserPreset(scratch.root, "Lead", "second", false);
    writer.join();

    REQUIRE(first.ok() != second.ok());
    const auto& clash = first.ok() ? second : first;
    CHECK(clash.status == PresetSaveStatus::exists);
    CHECK(clash.existing == "Lead");
    CHECK(readText(clash.file) == (first.ok() ? "first" : "second"));
    CHECK(namesIn(scratch.root) == std::vector<std::string>{"Lead.json"});
}

#if !defined(_WIN32)
TEST_CASE("A disk whose moves can't refuse a taken name still never loses the preset there", "[preset-save]") {
    using hba::host::detail::claimAndMove;
    Scratch scratch;
    const auto source = scratch.root / "source", target = scratch.root / "Lead.json";
    std::ofstream(source) << "new";
    CHECK_FALSE(claimAndMove(source, target));
    CHECK(readText(target) == "new");
    CHECK_FALSE(fs::exists(source));

    std::ofstream(source) << "newer";
    CHECK(claimAndMove(source, target) == std::errc::file_exists);
    CHECK(readText(target) == "new");
    CHECK(readText(source) == "newer");

    // A move that fails gives the name back.
    CHECK(claimAndMove(scratch.root / "gone", scratch.root / "Pad.json"));
    CHECK_FALSE(fs::exists(scratch.root / "Pad.json"));
}
#endif

TEST_CASE("Every save writes through its own temporary file", "[preset-save]") {
    Scratch scratch;
    // What a save in another instance would have left mid-write under the same name.
    std::ofstream(scratch.root / ".Lead.json.saving") << "another instance's half-written preset";
    REQUIRE(writeUserPreset(scratch.root, "Lead", "mine", false).ok());
    CHECK(readText(scratch.root / "Lead.json") == "mine");
    CHECK(readText(scratch.root / ".Lead.json.saving") == "another instance's half-written preset");
    CHECK(hba::host::detail::saveTag() != hba::host::detail::saveTag());
}

TEST_CASE("Two names that make the same file name clash", "[preset-save]") {
    Scratch scratch;
    REQUIRE(writeUserPreset(scratch.root, "A/B", "first", false).ok());
    CHECK(writeUserPreset(scratch.root, "AB", "second", false).status == PresetSaveStatus::exists);
}

TEST_CASE("A folder that cannot be made is reported with the system's reason", "[preset-save]") {
    Scratch scratch;
    const auto blocker = scratch.root / "Presets";
    std::ofstream(blocker) << "a file where the folder should be";
    const auto result = writeUserPreset(blocker / "User", "Pad", "{}", false);
    CHECK(result.status == PresetSaveStatus::folderUnavailable);
    CHECK(result.file == blocker / "User");
    CHECK_FALSE(result.reason.empty());
    const auto message = hba::host::describePresetSave(result);
    CHECK(message.find("preset folder") != std::string::npos);
    CHECK(message.find(result.reason) != std::string::npos);
}

TEST_CASE("A failed write is reported and leaves nothing half-written", "[preset-save]") {
    Scratch scratch;
    // A folder holding a file stands where the preset must go: it cannot be replaced by a file.
    fs::create_directories(scratch.root / "Pad.json");
    std::ofstream(scratch.root / "Pad.json" / "keep") << "x";
    const auto result = writeUserPreset(scratch.root, "Pad", "{}", true);
    CHECK(result.status == PresetSaveStatus::writeFailed);
    CHECK_FALSE(result.reason.empty());
    CHECK(hba::host::describePresetSave(result).find("\"Pad\" couldn't be written") != std::string::npos);
    CHECK(namesIn(scratch.root) == std::vector<std::string>{"Pad.json"}); // the temporary is gone
    CHECK(fs::is_directory(scratch.root / "Pad.json"));
}

TEST_CASE("Saving asks for a name and writes it", "[preset-save]") {
    Scratch scratch;
    Screen screen;
    PresetSaveFlow flow(screen.prompts(), [&](const std::string& name, bool replace) {
        return writeUserPreset(scratch.root, name, "{}", replace);
    });
    flow.start("Init");
    CHECK(screen.asked == std::vector<std::string>{"name:Init"});
    CHECK(flow.step() == PresetSaveFlow::Step::naming);
    flow.named("Glass");
    CHECK(flow.step() == PresetSaveFlow::Step::idle);
    REQUIRE(flow.last().has_value());
    CHECK(flow.last()->ok());
    CHECK(fs::exists(scratch.root / "Glass.json"));
    CHECK(screen.asked.size() == 1);
}

TEST_CASE("A clash asks whether to replace, rename or cancel", "[preset-save]") {
    Scratch scratch;
    REQUIRE(writeUserPreset(scratch.root, "Glass", "old", false).ok());
    Screen screen;
    std::string text = "new";
    PresetSaveFlow flow(screen.prompts(), [&](const std::string& name, bool replace) {
        return writeUserPreset(scratch.root, name, text, replace);
    });

    SECTION("replace") {
        flow.start("Glass");
        flow.named("Glass");
        CHECK(screen.asked.back() == "replace:Glass");
        CHECK(flow.step() == PresetSaveFlow::Step::replacing);
        CHECK(readText(scratch.root / "Glass.json") == "old");
        flow.replace();
        CHECK(flow.step() == PresetSaveFlow::Step::idle);
        CHECK(readText(scratch.root / "Glass.json") == "new");
    }
    SECTION("rename") {
        flow.start("Glass");
        flow.named("Glass");
        flow.rename();
        CHECK(screen.asked.back() == "name:Glass");
        CHECK(flow.step() == PresetSaveFlow::Step::naming);
        flow.named("Glass 2");
        CHECK(flow.step() == PresetSaveFlow::Step::idle);
        CHECK(readText(scratch.root / "Glass.json") == "old");
        CHECK(readText(scratch.root / "Glass 2.json") == "new");
    }
    SECTION("cancel") {
        flow.start("Glass");
        flow.named("Glass");
        flow.cancel();
        CHECK(flow.step() == PresetSaveFlow::Step::idle);
        flow.replace(); // a late answer to a closed question does nothing
        CHECK(readText(scratch.root / "Glass.json") == "old");
    }
}

TEST_CASE("A bad name is explained, then asked for again", "[preset-save]") {
    Scratch scratch;
    Screen screen;
    PresetSaveFlow flow(screen.prompts(), [&](const std::string& name, bool replace) {
        return writeUserPreset(scratch.root, name, "{}", replace);
    });
    flow.start("Init");
    flow.named("???");
    CHECK(flow.step() == PresetSaveFlow::Step::failed);
    CHECK(screen.asked.back().rfind("error:", 0) == 0);
    flow.dismissError();
    CHECK(flow.step() == PresetSaveFlow::Step::naming);
    CHECK(screen.asked.back() == "name:???");
}

TEST_CASE("A failed write is shown, never silent", "[preset-save]") {
    Scratch scratch;
    const auto blocker = scratch.root / "Presets";
    std::ofstream(blocker) << "x";
    Screen screen;
    PresetSaveFlow flow(screen.prompts(), [&](const std::string& name, bool replace) {
        return writeUserPreset(blocker, name, "{}", replace);
    });
    flow.start("Init");
    flow.named("Glass");
    CHECK(flow.step() == PresetSaveFlow::Step::failed);
    REQUIRE(flow.last().has_value());
    CHECK(flow.last()->status == PresetSaveStatus::folderUnavailable);
    CHECK(screen.asked.back() == "error:" + hba::host::describePresetSave(*flow.last()));
    flow.dismissError(); // nothing a new name would fix: the conversation ends
    CHECK(flow.step() == PresetSaveFlow::Step::idle);
}

TEST_CASE("Replace requires approval of the current preset bytes", "[preset-save]") {
    Scratch scratch;
    const auto file = scratch.root / "Glass.json";
    REQUIRE(writeUserPreset(scratch.root, "Glass", "one", false));
    Screen first, second;
    PresetSaveFlow a(first.prompts(), [&](const std::string& name, auto replace) {
        return writeUserPreset(scratch.root, name, "two", replace);
    });
    PresetSaveFlow b(second.prompts(), [&](const std::string& name, auto replace) {
        return writeUserPreset(scratch.root, name, "new", replace);
    });
    a.startWith("Glass");
    b.startWith("Glass");
    REQUIRE(a.step() == PresetSaveFlow::Step::replacing);
    REQUIRE(b.step() == PresetSaveFlow::Step::replacing);
    b.replace();
    REQUIRE(readText(file) == "new");
    a.replace();
    CHECK(readText(file) == "new");
    CHECK(a.step() == PresetSaveFlow::Step::replacing);
    CHECK(first.asked.size() == 2);
    SECTION("approve the new version") {
        a.replace();
        CHECK(readText(file) == "two");
    }
    SECTION("decline") {
        a.cancel();
        CHECK(readText(file) == "new");
    }
}

TEST_CASE("Two approved replacements cannot both publish against one version", "[preset-save]") {
    Scratch scratch;
    REQUIRE(writeUserPreset(scratch.root, "Glass", "one", false));
    PresetSaveFlow second({}, [&](const std::string& name, bool replace) {
        return writeUserPreset(scratch.root, name, "three", replace);
    });
    PresetSaveFlow first({}, [&](const std::string& name, bool replace) {
        if (replace)
            second.replace();
        return writeUserPreset(scratch.root, name, "two", replace);
    });
    first.startWith("Glass");
    second.startWith("Glass");
    first.replace();
    CHECK(first.step() == PresetSaveFlow::Step::idle);
    CHECK(second.step() == PresetSaveFlow::Step::failed);
    CHECK(readText(scratch.root / "Glass.json") == "two");
}
