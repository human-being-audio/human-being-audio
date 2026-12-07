// SPDX-License-Identifier: AGPL-3.0-or-later
// rm-ui-snapshot <out.png> [preset.json] [focus] [tab] [--play]
// rm-ui-snapshot --script FILE [--no-shots] [--user-presets DIR] [preset.json]
#include "fake_model.h"
#include "rm/preset.h"
#include "rm/ui/editor.h"

#include <hba/host/preset_files.h>
#include <hba/kit/script.h>
#include <hba/kit/shell.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace {

namespace fs = std::filesystem;

std::string readText(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeText(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

// With --user-presets naming a scratch folder, the library's file actions act on a player's folder made there afresh (a
// preset at the top, two in a "Sirens" sub-folder, one waiting to be imported) through hba/host/preset_files.h, as the
// plug-in's do. The harness answers what the plug-in's dialogs would ask: a rename adds " Renamed", the trash is a
// folder beside it, an export lands in "Exported".
class UserFolder {
  public:
    UserFolder(rm::ui::FakeModel& model, const fs::path& root, const std::string& seedPreset)
        : model_(model), presets_(root / "Presets"), trash_(root / "Trash"), exported_(root / "Exported"),
          incoming_(root / "Incoming" / "Imported Echo.json") {
        std::error_code ec;
        fs::remove_all(root, ec);
        const auto seed = readText(seedPreset);
        writeText(presets_ / "Tape Mine.json", hba::host::withPresetName(seed, "Tape Mine"));
        writeText(presets_ / "Sirens" / "Siren Wash.json", hba::host::withPresetName(seed, "Siren Wash"));
        writeText(presets_ / "Sirens" / "Spring Siren.json", hba::host::withPresetName(seed, "Spring Siren"));
        writeText(incoming_, hba::host::withPresetName(seed, "Imported Echo"));
        fs::create_directories(trash_);
        fs::create_directories(exported_);
        read();

        auto& files = model_.presetFiles;
        files.owned = [this](int index) {
            return index >= model_.factoryCount() && index < static_cast<int>(model_.presets().size());
        };
        files.rename = [this](int index) {
            if (const auto file = find(index))
                hba::host::renameUserPreset(*file, model_.presets()[static_cast<std::size_t>(index)].name + " Renamed",
                                            false, trash());
            read();
        };
        files.trash = [this](int index) {
            if (const auto file = find(index))
                hba::host::trashUserPreset(*file, trash());
            read();
        };
        files.exportFile = [this](int index) {
            if (const auto file = find(index))
                hba::host::exportPresetFile(*file, exported_ / file->filename());
        };
        files.import = [this] {
            // The parser the plug-in's Presets::parseUser reads the player's presets with.
            const hba::host::PresetReader reads = [](std::string_view json) {
                return rm::parsePreset(json).has_value();
            };
            const auto incoming = hba::host::readPresetImport(incoming_, 0, reads);
            if (incoming.result)
                hba::host::importUserPreset(presets_, incoming.text, incoming.result.name, false, trash(), reads);
            read();
        };
        files.showFolder = [this] { ++shown_; };
    }

    std::optional<float> value(const std::string& key) const {
        const auto count = [](const fs::path& folder) {
            std::error_code ec;
            return static_cast<float>(std::distance(fs::directory_iterator(folder, ec), fs::directory_iterator{}));
        };
        if (key == "files.trashed")
            return count(trash_);
        if (key == "files.exported")
            return count(exported_);
        if (key == "folder.shown")
            return static_cast<float>(shown_);
        return std::nullopt;
    }

  private:
    void read() {
        std::vector<rm::Preset> user;
        for (const auto& item : hba::host::listUserPresetFiles(presets_)) {
            const auto text = readText(item.file);
            if (auto preset = rm::parsePreset(text)) {
                preset->name = hba::host::presetNameIn(text, item.file);
                preset->category = item.category;
                user.push_back(std::move(*preset));
            }
        }
        model_.setUserPresets(user);
        ++model_.presetFilesChanged;
    }

    std::optional<fs::path> find(int index) const {
        const auto info = model_.presets()[static_cast<std::size_t>(index)];
        const auto found = hba::host::findUserPresetFile({presets_}, info.category, info.name);
        return found ? std::optional<fs::path>(found.file) : std::nullopt;
    }

    hba::host::TrashFile trash() const {
        return [bin = trash_](const fs::path& file, std::string& reason) {
            std::error_code ec;
            fs::rename(file, bin / file.filename(), ec);
            reason = ec.message();
            return !ec;
        };
    }

    rm::ui::FakeModel& model_;
    fs::path presets_, trash_, exported_, incoming_;
    int shown_ = 0;
};

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: rm-ui-snapshot <out.png> [preset.json] [focus] [tab] [--play]\n"
                             "       rm-ui-snapshot --script FILE [--no-shots] [--user-presets DIR] [preset.json]\n");
        return 2;
    }
    rm::ui::FakeModel model;
    const std::string first = argv[1];
    if (first == "--script" && argc > 2) {
        int at = 3;
        bool saveShots = true;
        fs::path userRoot;
        for (; at < argc; ++at) {
            const std::string option = argv[at];
            if (option == "--no-shots")
                saveShots = false;
            else if (option == "--user-presets" && at + 1 < argc)
                userRoot = argv[++at];
            else
                break;
        }
        if (argc > at) {
            if (!model.loadFile(argv[at])) {
                std::fprintf(stderr, "rm-ui-snapshot: failed to load preset '%s'\n", argv[at]);
                return 2;
            }
            model.loadBank(argv[at]);
        }
        std::unique_ptr<UserFolder> userFolder;
        if (!userRoot.empty() && argc > at)
            userFolder = std::make_unique<UserFolder>(model, userRoot, argv[at]);
        std::ifstream in(argv[2]);
        if (!in) {
            std::fprintf(stderr, "rm-ui-snapshot: failed to open script '%s'\n", argv[2]);
            return 2;
        }
        rm::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.openOffscreen(rm::ui::kDefaultWidth, rm::ui::kDefaultHeight);
        shell.advance(30);
        hba::kit::ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = [&model](bool on) { model.play(on); };
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<rm::ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        hooks.value = [&model, &editor, &userFolder](const std::string& key) -> std::optional<float> {
            if (userFolder)
                if (auto v = userFolder->value(key))
                    return v;
            if (key.rfind("rest.", 0) == 0) {
                const std::string_view name = std::string_view(key).substr(5);
                for (int id = 0; id < model.paramCount(); ++id)
                    if (model.param(id).key == name)
                        return model.restParams()[static_cast<rm::ParamId>(id)];
                return std::nullopt;
            }
            if (key == "sounding")
                return model.sounding() ? 1.0f : 0.0f;
            if (key == "focus")
                return static_cast<float>(editor.currentFocus());
            return std::nullopt;
        };
        hooks.saveShots = saveShots;
        return hba::kit::runScript(in, shell, model, hooks);
    }
    bool play = false;
    int positional = 0;
    std::string preset;
    int focus = -1, tab = 0;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--play") {
            play = true;
            continue;
        }
        if (positional == 0)
            preset = a;
        else if (positional == 1)
            focus = std::atoi(a.c_str());
        else if (positional == 2)
            tab = std::atoi(a.c_str());
        ++positional;
    }
    if (!preset.empty() && preset != "-") {
        if (!model.loadFile(preset)) {
            std::fprintf(stderr, "rm-ui-snapshot: failed to load preset '%s'\n", preset.c_str());
            return 2;
        }
        model.loadBank(preset);
    }
    rm::ui::Editor editor(model);
    if (focus >= 0)
        editor.setFocus(focus, tab);
    auto& shell = editor.shell();
    shell.openOffscreen(rm::ui::kDefaultWidth, rm::ui::kDefaultHeight);
    model.play(play);
    shell.advance(play ? 45 : 30);
    shell.capture(first);
    std::printf("%s\n", first.c_str());
    return 0;
}
