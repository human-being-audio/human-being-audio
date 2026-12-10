// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"
#include "rc/preset.h"
#include "rc/ui/editor.h"

#include <hba/host/preset_files.h>
#include <hba/kit/snapshot_main.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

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

class UserFolder {
  public:
    UserFolder(rc::ui::FakeModel& model, const fs::path& root, const std::string& seedPreset)
        : model_(model), presets_(root / "Presets"), trash_(root / "Trash"), exported_(root / "Exported"),
          incoming_(root / "Incoming" / "Imported Drop.json") {
        std::error_code ec;
        fs::remove_all(root, ec);
        const auto seed = readText(seedPreset);
        writeText(presets_ / "My Bounce.json", hba::host::withPresetName(seed, "My Bounce"));
        writeText(presets_ / "Drops" / "Neuro Slam.json", hba::host::withPresetName(seed, "Neuro Slam"));
        writeText(presets_ / "Drops" / "Phonk Bell.json", hba::host::withPresetName(seed, "Phonk Bell"));
        writeText(incoming_, hba::host::withPresetName(seed, "Imported Drop"));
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
            const hba::host::PresetReader reads = [](std::string_view json) {
                return rc::parsePreset(json).has_value();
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
        std::vector<rc::Preset> user;
        for (const auto& item : hba::host::listUserPresetFiles(presets_)) {
            const auto text = readText(item.file);
            if (auto preset = rc::parsePreset(text)) {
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

    rc::ui::FakeModel& model_;
    fs::path presets_, trash_, exported_, incoming_;
    int shown_ = 0;
};

} // namespace

int main(int argc, char** argv) {
    // --user-presets DIR is this harness's own; the rest is the kit's command line.
    fs::path userRoot;
    std::vector<char*> args;
    for (int i = 0; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--user-presets" && i + 1 < argc)
            userRoot = argv[++i];
        else
            args.push_back(argv[i]);
    }
    rc::ui::FakeModel model;
    std::unique_ptr<UserFolder> userFolder;
    return hba::kit::runSnapshotMain<rc::ui::Editor>(
        static_cast<int>(args.size()), args.data(), model,
        {.name = "rc-ui-snapshot",
         .note = [&model](bool on) { model.play(on); },
         .value = [&userFolder](const std::string& key) { return userFolder ? userFolder->value(key) : std::nullopt; },
         .loaded =
             [&](const std::string& preset) {
                 if (!userRoot.empty())
                     userFolder = std::make_unique<UserFolder>(model, userRoot, preset);
             }});
}
