// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/user_library.h>
#include <hba/host/preset_files.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;
using namespace hba::host;

namespace {

struct Scratch {
    fs::path root;
    Scratch() {
        std::random_device seed;
        root = fs::temp_directory_path() / ("hba-preset-files-" + std::to_string(seed()));
        fs::create_directories(root);
    }
    ~Scratch() {
        std::error_code ignored;
        fs::permissions(root, fs::perms::owner_all, fs::perm_options::add, ignored);
        fs::remove_all(root, ignored);
    }
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;
};

std::string readText(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void writeText(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string preset(const std::string& name, int version = 0) {
    std::string text = "{\"name\": \"" + name + "\", \"category\": \"Bass\"";
    if (version > 0)
        text += ", \"version\": " + std::to_string(version);
    return text + ", \"params\": {\"drive\": 0.25}}";
}

std::vector<std::string> listed(const fs::path& folder) {
    std::vector<std::string> out;
    for (const auto& item : listUserPresetFiles(folder))
        out.push_back(item.category + "|" + pathText(item.file.filename()));
    return out;
}

// The product's reader, as a product's parseUser is: it plays only presets that carry its "params".
bool ours(std::string_view text) {
    const auto root = hba::core::Json::parse(text, nullptr, false);
    return root.is_object() && root.contains("params") && root["params"].is_object();
}

// A trash that keeps what it is handed in a folder of its own, so a test can see it was kept, not deleted.
struct Bin {
    explicit Bin(fs::path where) : folder(std::move(where)) {}
    fs::path folder;
    std::vector<std::string> taken;
    bool refuse = false;
    TrashFile trash() {
        return [this](const fs::path& file, std::string& reason) {
            if (refuse) {
                reason = "The trash is not available.";
                return false;
            }
            fs::create_directories(folder);
            std::error_code ec;
            fs::rename(file, folder / file.filename(), ec);
            if (ec) {
                reason = ec.message();
                return false;
            }
            taken.push_back(pathText(file.filename()));
            return true;
        };
    }
};

} // namespace

TEST_CASE("The folder's presets are User, and each sub-folder is a category", "[preset-files]") {
    Scratch scratch;
    const auto folder = scratch.root / "Presets";
    writeText(folder / "b.json", preset("B"));
    writeText(folder / "A.JSON", preset("A"));
    writeText(folder / "notes.txt", "not a preset");
    writeText(folder / ".hidden.json", preset("Hidden"));
    writeText(folder / ".Lead.json.1f.saving", "a save in progress");
    writeText(folder / "Reese" / "wide.json", preset("Wide"));
    writeText(folder / "Reese" / "Deep" / "deeper.json", preset("Deeper"));
    writeText(folder / "acid" / "squelch.json", preset("Squelch"));
    writeText(folder / ".git" / "objects.json", "{}");
    writeText(folder / "Reese" / ".cache" / "x.json", "{}");
    CHECK(listed(folder) == std::vector<std::string>{"User|A.JSON", "User|b.json", "acid|squelch.json",
                                                     "Reese|deeper.json", "Reese|wide.json"});
    CHECK(listUserPresetFiles(scratch.root / "absent").empty());
    CHECK(listUserPresetFiles(folder, "Mine").front().category == "Mine");
}

TEST_CASE("A preset is listed under the name it carries, or its file's", "[preset-files]") {
    CHECK(presetNameIn(preset("Glass Pad"), "x.json") == "Glass Pad");
    CHECK(presetNameIn("{\"params\": {}}", "Night Drive.json") == "Night Drive");
    CHECK(presetNameIn("not json", "Broken.json") == "Broken");
}

// Linux and an external drive hold names in any bytes; a favourite's key is JSON, which holds only UTF-8.
#if !defined(_WIN32)
TEST_CASE("A name that is not UTF-8 is listed as one that can be a favourite", "[preset-files]") {
    CHECK(presetNameIn("{}", fs::path("Gr\xf6sse.json")) == "Gr\xef\xbf\xbdsse");
    CHECK(presetNameIn("{}", fs::path("Gr\xc3\xb6sse.json")) == "Gr\xc3\xb6sse");

    Scratch scratch;
    const auto folder = scratch.root / "B\xe4sse";
    std::error_code refused;
    if (!fs::create_directory(folder, refused))
        return; // APFS takes only UTF-8
    writeText(folder / "Deep.json", preset("Deep"));
    const auto files = listUserPresetFiles(scratch.root);
    REQUIRE(files.size() == 1);
    CHECK(files[0].category == "B\xef\xbf\xbdsse");
    CHECK(findUserPresetFile({scratch.root}, files[0].category, "Deep").file == folder / "Deep.json");
    const std::vector<std::string> stars{files[0].category + "/Deep"};
    CHECK(hba::core::parseNameList(hba::core::serialiseNameList(stars)) == stars);
}
#endif

TEST_CASE("A new name is written into the preset, the rest kept in its order", "[preset-files]") {
    const auto renamed = withPresetName(preset("Old"), "New");
    const auto root = hba::core::Json::parse(renamed);
    CHECK(root["name"] == "New");
    CHECK(root.begin().key() == "name");
    CHECK(root["params"]["drive"] == 0.25);
    CHECK(withPresetName(preset("Same"), "Same") == preset("Same"));
}

TEST_CASE("A listed preset is found by its category and name", "[preset-files]") {
    Scratch scratch;
    const auto folder = scratch.root / "Presets";
    const auto earlier = scratch.root / "Earlier";
    writeText(folder / "one.json", preset("One"));
    writeText(folder / "Bass" / "two.json", preset("Two"));
    writeText(earlier / "three.json", preset("Three"));
    writeText(earlier / "one-again.json", preset("One"));

    auto found = findUserPresetFile({folder, earlier}, "User", "One");
    CHECK(found.ok());
    CHECK(found.file == folder / "one.json"); // the studio folder's shadows the earlier folder's
    CHECK(findUserPresetFile({folder, earlier}, "Bass", "Two").file == folder / "Bass" / "two.json");
    CHECK(findUserPresetFile({folder, earlier}, "User", "Three").file == earlier / "three.json");
    CHECK(findUserPresetFile({folder, earlier}, "Bass", "One").status == PresetFileStatus::missing);

    writeText(folder / "Bass" / "two-copy.json", preset("Two"));
    CHECK(findUserPresetFile({folder}, "Bass", "Two").status == PresetFileStatus::ambiguous);
}

TEST_CASE("Renaming saves the preset under its new name in its own folder", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto folder = scratch.root / "Presets" / "Reese";
    writeText(folder / "Old.json", preset("Old"));
    const auto result = renameUserPreset(folder / "Old.json", "  Wide Saw ", false, bin.trash());
    REQUIRE(result.ok());
    CHECK(result.name == "Wide Saw");
    CHECK(result.file == folder / "Wide Saw.json");
    CHECK_FALSE(fs::exists(folder / "Old.json"));
    CHECK(presetNameIn(readText(folder / "Wide Saw.json"), {}) == "Wide Saw");
    CHECK(bin.taken.empty());
}

TEST_CASE("A rename that clashes asks first, and replacing keeps the other in the trash", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto folder = scratch.root / "Presets";
    writeText(folder / "Mine.json", preset("Mine"));
    writeText(folder / "Theirs.json", preset("Theirs"));

    const auto clash = renameUserPreset(folder / "Mine.json", "Theirs", false, bin.trash());
    CHECK(clash.status == PresetSaveStatus::exists);
    CHECK(readText(folder / "Theirs.json") == preset("Theirs"));
    CHECK(fs::exists(folder / "Mine.json"));

    bin.refuse = true;
    const auto kept = renameUserPreset(folder / "Mine.json", "Theirs", true, bin.trash());
    CHECK(kept.status == PresetSaveStatus::writeFailed);
    CHECK(kept.reason.find("trash") != std::string::npos);
    CHECK(readText(folder / "Theirs.json") == preset("Theirs"));
    CHECK(fs::exists(folder / "Mine.json"));

    bin.refuse = false;
    REQUIRE(renameUserPreset(folder / "Mine.json", "Theirs", true, bin.trash()).ok());
    CHECK(bin.taken == std::vector<std::string>{"Theirs.json"});
    CHECK(readText(bin.folder / "Theirs.json") == preset("Theirs"));
    CHECK(presetNameIn(readText(folder / "Theirs.json"), {}) == "Theirs");
    CHECK_FALSE(fs::exists(folder / "Mine.json"));
}

TEST_CASE("A clash asks about the preset already in the file, whatever name was typed", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto folder = scratch.root / "Presets";
    // "Sub/Bass" is saved as SubBass.json, as "SubBass" would be.
    REQUIRE(writeUserPreset(folder, "Sub/Bass", preset("Sub/Bass"), false).ok());
    REQUIRE(fs::exists(folder / "SubBass.json"));
    writeText(folder / "Other.json", preset("Other"));

    const auto save = writeUserPreset(folder, "SubBass", preset("SubBass"), false);
    CHECK(save.status == PresetSaveStatus::exists);
    CHECK(save.existing == "Sub/Bass");
    CHECK(describePresetSave(save) == "A preset named \"Sub/Bass\" already exists.");
    const auto rename = renameUserPreset(folder / "Other.json", "SubBass", false, bin.trash());
    CHECK(rename.status == PresetSaveStatus::exists);
    CHECK(rename.existing == "Sub/Bass");
    const auto import = importUserPreset(folder, preset("SubBass"), "SubBass", false, bin.trash(), ours);
    CHECK(import.status == PresetSaveStatus::exists);
    CHECK(import.existing == "Sub/Bass");

    // The conversation asks about "Sub/Bass", and replacing saves under the name typed.
    std::vector<std::string> asked;
    PresetSaveFlow flow({{}, [&](const std::string& name) { asked.push_back(name); }, {}},
                        [&](const std::string& name, bool replace) {
                            return renameUserPreset(folder / "Other.json", name, replace, bin.trash());
                        });
    flow.startWith("SubBass");
    CHECK(asked == std::vector<std::string>{"Sub/Bass"});
    flow.replace();
    CHECK(bin.taken == std::vector<std::string>{"SubBass.json"});
    CHECK(presetNameIn(readText(folder / "SubBass.json"), {}) == "SubBass");

    // A file that carries no name is asked about by its file name.
    writeText(folder / "Bare.json", "{}");
    CHECK(writeUserPreset(folder, "Bare", preset("Bare"), false).existing == "Bare");
}

TEST_CASE("A rename that only changes spacing or case renames in place", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto folder = scratch.root / "Presets";
    writeText(folder / "Lead.json", preset("Lead"));
    REQUIRE(renameUserPreset(folder / "Lead.json", "Lead ", false, bin.trash()).ok());
    REQUIRE(renameUserPreset(folder / "Lead.json", "LEAD", false, bin.trash()).ok());
    CHECK(bin.taken.empty());
    int files = 0;
    for ([[maybe_unused]] const auto& entry : fs::directory_iterator(folder))
        ++files;
    CHECK(files == 1);
    CHECK(listed(folder).size() == 1);
    CHECK(presetNameIn(readText(listUserPresetFiles(folder).front().file), {}) == "LEAD");
}

TEST_CASE("A rename is refused, and nothing changes, when it cannot be done", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto folder = scratch.root / "Presets";
    writeText(folder / "Pad.json", preset("Pad"));
    CHECK(renameUserPreset(folder / "Pad.json", "   ", false, bin.trash()).status == PresetSaveStatus::emptyName);
    CHECK(renameUserPreset(folder / "Pad.json", "///", false, bin.trash()).status == PresetSaveStatus::unusableName);
    const auto gone = renameUserPreset(folder / "Gone.json", "Back", false, bin.trash());
    CHECK(gone.status == PresetSaveStatus::missing);
    CHECK(describePresetSave(gone).find("no longer") != std::string::npos);
    CHECK_FALSE(fs::exists(folder / "Back.json"));
    CHECK(readText(folder / "Pad.json") == preset("Pad"));
}

TEST_CASE("A rename in a folder that cannot be written leaves the preset as it was", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto folder = scratch.root / "Presets";
    writeText(folder / "Pad.json", preset("Pad"));
    fs::permissions(folder, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                    fs::perm_options::remove);
    if (std::ofstream(folder / "probe.json")) { // a system (or user) that writes anyway
        fs::permissions(folder, fs::perms::owner_write, fs::perm_options::add);
        SKIP("this folder stays writable here");
    }
    const auto result = renameUserPreset(folder / "Pad.json", "Keys", false, bin.trash());
    fs::permissions(folder, fs::perms::owner_write, fs::perm_options::add);
    CHECK(result.status == PresetSaveStatus::writeFailed);
    CHECK_FALSE(result.reason.empty());
    CHECK(readText(folder / "Pad.json") == preset("Pad"));
    CHECK_FALSE(fs::exists(folder / "Keys.json"));
}

TEST_CASE("An import is read and checked before anything is written", "[preset-files]") {
    Scratch scratch;
    writeText(scratch.root / "good.json", preset("Imported", 2));
    writeText(scratch.root / "list.json", "[1, 2, 3]");
    writeText(scratch.root / "notes.json", "these are notes, not JSON");
    writeText(scratch.root / "future.json", preset("Future", 3));
    writeText(scratch.root / "big.json", std::string(kMaxPresetBytes + 1, ' '));

    const auto good = readPresetImport(scratch.root / "good.json", 2, ours);
    REQUIRE(good.result.ok());
    CHECK(good.result.name == "Imported");
    CHECK(good.text == preset("Imported", 2));

    CHECK(readPresetImport(scratch.root / "list.json", 2, ours).result.status == PresetFileStatus::notPreset);
    const auto notes = readPresetImport(scratch.root / "notes.json", 2, ours).result;
    CHECK(notes.status == PresetFileStatus::notPreset);
    CHECK(describePresetFile(notes, "HBA-2X9", "be imported") == "\"notes.json\" isn't a preset for HBA-2X9.");
    const auto future = readPresetImport(scratch.root / "future.json", 2, ours).result;
    CHECK(future.status == PresetFileStatus::newer);
    CHECK(describePresetFile(future, "HBA-2X9", "be imported").find("newer version of HBA-2X9") != std::string::npos);
    CHECK(readPresetImport(scratch.root / "future.json", 0, ours).result.ok()); // a product whose presets carry none
    CHECK(readPresetImport(scratch.root / "big.json", 2, ours).result.status == PresetFileStatus::tooLarge);
    CHECK(readPresetImport(scratch.root / "absent.json", 2, ours).result.status == PresetFileStatus::missing);
}

TEST_CASE("A preset from a newer version is refused whichever field its product writes", "[preset-files]") {
    const auto versionOf = [](std::string_view text) { return presetVersionIn(hba::core::Json::parse(text)); };
    CHECK(versionOf(R"({"version": 4})") == 4);
    CHECK(versionOf(R"({"schemaVersion": 4})") == 4);
    CHECK(versionOf(R"({"format": 4})") == 4);
    CHECK(versionOf(R"({"format": "hba"})") == 0);

    // One Nitride ships, as a later Nitride would write it.
    auto text = readText(fs::path(HBA_PRODUCTS_DIR) / "nitride/presets/00-init.json");
    const int version = versionOf(text);
    REQUIRE(version > 0);
    const std::string field = "\"schemaVersion\": ";
    const auto at = text.find(field + std::to_string(version));
    REQUIRE(at != std::string::npos);
    Scratch scratch;
    writeText(scratch.root / "now.json", text);
    CHECK(readPresetImport(scratch.root / "now.json", version, ours).result.ok());
    writeText(scratch.root / "later.json", text.replace(at, field.size() + 1, field + std::to_string(version + 1)));
    const auto later = readPresetImport(scratch.root / "later.json", version, ours).result;
    CHECK(later.status == PresetFileStatus::newer);
    const auto told = describePresetFile(later, "Nitride", "be imported");
    CHECK(told.find("newer version of Nitride") != std::string::npos);
    CHECK(told.find("pdate") != std::string::npos);
}

TEST_CASE("An import is written under its name, and a clash asks first", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto folder = scratch.root / "Presets";
    const auto text = preset("Glass");
    REQUIRE(importUserPreset(folder, text, "Glass", false, bin.trash(), ours).ok());
    CHECK(readText(folder / "Glass.json") == text); // byte for byte when the name is kept

    const auto clash = importUserPreset(folder, preset("Glass", 1), "Glass", false, bin.trash(), ours);
    CHECK(clash.status == PresetSaveStatus::exists);
    CHECK(readText(folder / "Glass.json") == text);

    REQUIRE(importUserPreset(folder, preset("Glass", 1), "Glass 2", false, bin.trash(), ours).ok());

    // Empty and symbol-only names fail with emptyName/unusableName before calling reads().
    int readsCalls = 0;
    const auto strictReader = [&](std::string_view) {
        ++readsCalls;
        return false;
    };
    CHECK(importUserPreset(folder, text, "   ", false, bin.trash(), strictReader).status ==
          PresetSaveStatus::emptyName);
    CHECK(importUserPreset(folder, text, "///", false, bin.trash(), strictReader).status ==
          PresetSaveStatus::unusableName);
    CHECK(readsCalls == 0);
    CHECK(presetNameIn(readText(folder / "Glass 2.json"), {}) == "Glass 2");

    bin.refuse = true;
    CHECK(importUserPreset(folder, preset("Glass", 1), "Glass", true, bin.trash(), ours).status ==
          PresetSaveStatus::writeFailed);
    CHECK(readText(folder / "Glass.json") == text);
    bin.refuse = false;
    REQUIRE(importUserPreset(folder, preset("Glass", 1), "Glass", true, bin.trash(), ours).ok());
    CHECK(readText(bin.folder / "Glass.json") == text);
    CHECK(readText(folder / "Glass.json") == preset("Glass", 1));

    // Text that is not a preset (nothing, or broken) is never written, nor does it send the one it would replace away.
    for (const std::string_view broken : {std::string_view{}, std::string_view("{\"name\": ")}) {
        const auto refused = importUserPreset(folder, broken, "Glass", true, bin.trash(), ours);
        CHECK(refused.status == PresetSaveStatus::writeFailed);
        CHECK_FALSE(refused.reason.empty());
        CHECK(readText(folder / "Glass.json") == preset("Glass", 1));
    }
    CHECK_FALSE(fs::exists(folder / "Fresh.json"));
    CHECK(importUserPreset(folder, "", "Fresh", false, bin.trash(), ours).status == PresetSaveStatus::writeFailed);
    CHECK_FALSE(fs::exists(folder / "Fresh.json"));
}

TEST_CASE("An import the product cannot read is refused before anything is written or replaced", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto folder = scratch.root / "Presets";
    // Another product's preset, older than this product's newest, and JSON that is no preset at all.
    const std::string foreign = "{\"name\": \"Glass\", \"format\": 2, \"poles\": [0.5, 0.25]}";
    writeText(scratch.root / "serpent.json", foreign);
    writeText(scratch.root / "shopping.json", "{\"title\": \"Shopping\", \"items\": [\"eggs\", \"milk\"]}");
    writeText(scratch.root / "good.json", preset("Glass", 2));

    const auto serpent = readPresetImport(scratch.root / "serpent.json", 3, ours).result;
    CHECK(serpent.status == PresetFileStatus::notPreset);
    CHECK(describePresetFile(serpent, "Livecut Redux", "be imported") ==
          "\"serpent.json\" isn't a preset for Livecut Redux.");
    const auto shopping = readPresetImport(scratch.root / "shopping.json", 3, ours);
    CHECK(shopping.result.status == PresetFileStatus::notPreset);
    CHECK(shopping.text.empty());
    // Without the product's reader nothing is taken.
    CHECK(readPresetImport(scratch.root / "good.json", 3, {}).result.status == PresetFileStatus::notPreset);
    CHECK(readPresetImport(scratch.root / "good.json", 3, ours).result.ok());

    // A clash answered with Replace keeps the preset there, and sends nothing to the trash.
    writeText(folder / "Glass.json", preset("Glass"));
    for (const bool replace : {false, true}) {
        const auto refused = importUserPreset(folder, foreign, "Glass", replace, bin.trash(), ours);
        CHECK(refused.status == PresetSaveStatus::writeFailed);
        CHECK_FALSE(refused.reason.empty());
    }
    CHECK(bin.taken.empty());
    CHECK(readText(folder / "Glass.json") == preset("Glass"));
    // Nor is one offered: the conversation says why, and never asks about replacing.
    std::vector<std::string> asked;
    PresetSaveFlow flow({[&](const std::string& name) { asked.push_back("name:" + name); },
                         [&](const std::string& name) { asked.push_back("replace:" + name); },
                         [&](const std::string&) { asked.emplace_back("error"); }},
                        [&](const std::string& name, bool replace) {
                            return importUserPreset(folder, foreign, name, replace, bin.trash(), ours);
                        });
    flow.startWith("Glass");
    CHECK(asked == std::vector<std::string>{"error"});
    CHECK(bin.taken.empty());
    CHECK(listed(folder) == std::vector<std::string>{"User|Glass.json"});
}

TEST_CASE("The files an import refuses are told at once, a line each", "[preset-files]") {
    const auto refusal = [](const std::string& file) {
        PresetFileResult result;
        result.status = PresetFileStatus::notPreset;
        result.file = fs::path("/Imports") / file;
        return result;
    };
    CHECK(describeRefusedImports({refusal("a.json")}, "Pole Field") == "\"a.json\" isn't a preset for Pole Field.");
    PresetFileResult newer = refusal("b.json");
    newer.status = PresetFileStatus::newer;
    newer.name = "Bloom";
    CHECK(describeRefusedImports({refusal("a.json"), newer}, "Pole Field") ==
          "2 files weren't imported:\n\"a.json\" isn't a preset for Pole Field.\n\"Bloom\" was saved by a newer "
          "version of Pole Field. Update Pole Field to open it.");
    std::vector<PresetFileResult> many;
    for (int i = 0; i < 11; ++i)
        many.push_back(refusal("f" + std::to_string(i) + ".json"));
    const auto told = describeRefusedImports(many, "Pole Field");
    CHECK(told.find("11 files weren't imported:") == 0);
    CHECK(told.find("\"f7.json\"") != std::string::npos);
    CHECK(told.find("\"f8.json\"") == std::string::npos);
    CHECK(told.ends_with("\nAnd 3 more."));
}

TEST_CASE("An import into a folder that cannot be made says why", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    writeText(scratch.root / "Presets", "a file where the folder should be");
    const auto result =
        importUserPreset(scratch.root / "Presets" / "User", preset("Pad"), "Pad", false, bin.trash(), ours);
    CHECK(result.status == PresetSaveStatus::folderUnavailable);
    CHECK_FALSE(result.reason.empty());
}

TEST_CASE("Exporting copies the preset exactly where the player chose", "[preset-files]") {
    Scratch scratch;
    const auto source = scratch.root / "Presets" / "Pad.json";
    writeText(source, preset("Pad"));
    const auto out = scratch.root / "Desktop" / "Pad for Sam.json";
    fs::create_directories(out.parent_path());
    writeText(out, "an older copy");
    const auto result = exportPresetFile(source, out);
    REQUIRE(result.ok());
    CHECK(readText(out) == preset("Pad"));
    CHECK(readText(source) == preset("Pad"));

    CHECK(exportPresetFile(scratch.root / "Presets" / "Gone.json", out).status == PresetFileStatus::missing);
    fs::create_directories(scratch.root / "Desktop" / "Taken.json" / "inside");
    const auto blocked = exportPresetFile(source, scratch.root / "Desktop" / "Taken.json");
    CHECK(blocked.status == PresetFileStatus::failed);
    CHECK_FALSE(blocked.reason.empty());
    CHECK(describePresetFile(blocked, "HBA-2X9", "be exported").find("couldn't be exported") != std::string::npos);

    // A file no one was asked about stays as it was.
    writeText(out, "the player's own file");
    const auto unasked = exportPresetFile(source, out, false);
    CHECK(unasked.status == PresetFileStatus::failed);
    CHECK(unasked.reason.find("already there") != std::string::npos);
    CHECK(readText(out) == "the player's own file");
}

TEST_CASE("Deleting moves the preset to the trash, never deletes it outright", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto file = scratch.root / "Presets" / "Pad.json";
    writeText(file, preset("Pad"));

    bin.refuse = true;
    const auto refused = trashUserPreset(file, bin.trash());
    CHECK(refused.status == PresetFileStatus::failed);
    CHECK(refused.reason == "The trash is not available.");
    CHECK(fs::exists(file));
    CHECK(trashUserPreset(file, {}).status == PresetFileStatus::failed);
    CHECK(fs::exists(file));

    bin.refuse = false;
    REQUIRE(trashUserPreset(file, bin.trash()).ok());
    CHECK_FALSE(fs::exists(file));
    CHECK(readText(bin.folder / "Pad.json") == preset("Pad"));
    CHECK(trashUserPreset(file, bin.trash()).status == PresetFileStatus::missing);
}

TEST_CASE("An import or rename starts by writing, and asks only on a clash", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto folder = scratch.root / "Presets";
    writeText(folder / "Glass.json", preset("Glass"));
    std::vector<std::string> asked;
    PresetSaveFlow flow({[&](const std::string& name) { asked.push_back("name:" + name); },
                         [&](const std::string& name) { asked.push_back("replace:" + name); },
                         [&](const std::string& message) { asked.push_back("error:" + message); }},
                        [&](const std::string& name, bool replace) {
                            return importUserPreset(folder, preset("Glass", 1), name, replace, bin.trash(), ours);
                        });
    flow.startWith("Fresh");
    CHECK(asked.empty());
    CHECK(flow.step() == PresetSaveFlow::Step::idle);
    CHECK(fs::exists(folder / "Fresh.json"));

    flow.startWith("Glass");
    CHECK(asked == std::vector<std::string>{"replace:Glass"});
    flow.rename();
    CHECK(asked.back() == "name:Glass");
    flow.named("Glass Two");
    CHECK(flow.step() == PresetSaveFlow::Step::idle);
    CHECK(readText(folder / "Glass.json") == preset("Glass"));
    CHECK(fs::exists(folder / "Glass Two.json"));
}

TEST_CASE("A renamed preset keeps its star, and only its own", "[preset-files]") {
    const std::vector<std::string> keys{"Bass/Glass", "User/Glass", "Sirens/Wash"};
    CHECK(presetFavouriteKey("Sirens", "Wash") == "Sirens/Wash");

    const auto moved = renamedFavourites(keys, "User", "Glass", "Glass Two");
    REQUIRE(moved);
    CHECK(*moved == std::vector<std::string>{"Bass/Glass", "User/Glass Two", "Sirens/Wash"});

    // Another category's preset of the same name, and a preset without a star, leave the list unwritten.
    CHECK_FALSE(renamedFavourites(keys, "Pads", "Glass", "Glass Two"));
    CHECK_FALSE(renamedFavourites(keys, "User", "Pad", "Pad Two"));
    CHECK_FALSE(renamedFavourites(keys, "User", "Glass", "Glass"));

    // Renamed over a starred preset (replace was answered): one star left, not two.
    const auto merged = renamedFavourites({"User/Glass", "User/Pad"}, "User", "Glass", "Pad");
    REQUIRE(merged);
    CHECK(*merged == std::vector<std::string>{"User/Pad"});
}

TEST_CASE("An outdated Replace answer cannot trash a newer preset", "[preset-files]") {
    Scratch scratch;
    Bin bin(scratch.root / "Trash");
    const auto folder = scratch.root / "Presets";
    const auto source = folder / "Mine.json";
    const auto target = folder / "Theirs.json";
    writeText(source, preset("Mine"));
    writeText(target, preset("Theirs"));
    PresetSaveFlow::Write write;
    SECTION("rename") {
        write = [&](const std::string& name, bool replace) {
            return renameUserPreset(source, name, replace, bin.trash());
        };
    }
    SECTION("import") {
        write = [&](const std::string& name, bool replace) {
            return importUserPreset(folder, preset("Mine"), name, replace, bin.trash(), ours);
        };
    }
    PresetSaveFlow flow({}, write);
    flow.startWith("Theirs");
    REQUIRE(flow.step() == PresetSaveFlow::Step::replacing);
    writeText(target, preset("Theirs", 1));
    flow.replace();
    CHECK(readText(target) == preset("Theirs", 1));
    CHECK(fs::exists(source));
    CHECK_FALSE(fs::exists(bin.folder / "Theirs.json"));
    CHECK(flow.step() == PresetSaveFlow::Step::replacing);
}
