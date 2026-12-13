// SPDX-License-Identifier: GPL-3.0-or-later
// The player's favourites and saved shapes for one product, as files in
// ~/Music/Human Being Audio/<Product>. Display reads salvage valid entries. Edits require a
// complete read under the writer lock, so no stale list or damaged file replaces a player's work.
#pragma once

#include <hba/core/user_library.h>
#include <hba/host/directory.h>
#include <hba/host/preset_bank.h>

#include <filesystem>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace hba::host {

class UserLibrary {
  public:
    explicit UserLibrary(juce::String product) : product_(std::move(product)) {}

    std::vector<std::string> favourites() const {
        const juce::File file = favouritesFile();
        return file.existsAsFile() ? hba::core::parseNameList(file.loadFileAsString().toStdString())
                                   : std::vector<std::string>{};
    }

    // The favourites as `bank` names them now: a key ("Category/Name") a factory preset had before a rename
    // (`renamed`) is its new one, unless one of the player's presets in `bank` has that key
    // (hba::core::favouritesNow).
    template <typename Bank>
    std::vector<std::string> favourites(std::span<const hba::core::Renamed> renamed, const Bank& bank) const {
        return hba::core::favouritesNow(favourites(), renamed, bank);
    }

    template <class Edit> bool editFavourites(Edit edit) const {
        return update(
            favouritesFile(),
            [&](const hba::core::Json& root, std::string& text) {
                auto keys = hba::core::readNameList(root);
                if (!root.is_array() || keys.size() != root.size())
                    return false;
                const auto before = keys;
                edit(keys);
                if (keys != before)
                    text = hba::core::serialiseNameList(keys);
                return true;
            },
            hba::core::Json::array());
    }

    std::vector<hba::core::NamedCurve> shapes() const { return shapeLibrary().shapes; }

    // The saved shapes and the favourite shapes (factory ones too), from the same file.
    hba::core::ShapeLibrary shapeLibrary() const {
        const juce::File file = shapesFile();
        return file.existsAsFile() ? hba::core::parseShapeLibrary(file.loadFileAsString().toStdString())
                                   : hba::core::ShapeLibrary{};
    }

    template <class Edit> bool editShapeLibrary(Edit edit) const {
        return update(
            shapesFile(),
            [&](const hba::core::Json& root, std::string& text) {
                auto lib = hba::core::readShapeLibrary(root);
                if (!root.contains("shapes") || !root["shapes"].is_array() ||
                    root["shapes"].size() != lib.shapes.size())
                    return false;
                if (root.contains("favourites") &&
                    (!root["favourites"].is_array() || root["favourites"].size() != lib.favourites.size()))
                    return false;
                if (!edit(lib))
                    return false;
                text = hba::core::serialiseShapeLibrary(lib);
                return true;
            },
            hba::core::Json{{"shapes", hba::core::Json::array()}});
    }

    juce::File favouritesFile() const {
        return studioUserDirectory(product_, "Library").getChildFile("Favourites.json");
    }
    juce::File shapesFile() const { return studioUserDirectory(product_, "Curves").getChildFile("Shapes.json"); }

  private:
    template <class Apply> static bool update(const juce::File& file, Apply apply, hba::core::Json root) {
        // POSIX record locks are per process, so also serialize instances in the same host.
        const std::scoped_lock local(writer_);
        juce::InterProcessLock lock("HBA-library-" + juce::String::toHexString(file.getFullPathName().hashCode64()));
        if (!lock.enter(0) || ensureDirectory(file.getParentDirectory()).failed())
            return false;

        const auto path = utf8Path(file.getFullPathName().toStdString());
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(path, ec);
        const bool exists = status.type() != std::filesystem::file_type::not_found;
        if (exists) {
            juce::MemoryBlock bytes;
            if (ec || !std::filesystem::is_regular_file(status) || !file.loadFileAsData(bytes) || bytes.getSize() == 0)
                return false;
            const auto* data = static_cast<const char*>(bytes.getData());
            root = hba::core::Json::parse(data, data + bytes.getSize(), nullptr, false);
            if (root.is_discarded())
                return false;
        }
        std::string text;
        if (!apply(root, text))
            return false;
        return text.empty() || detail::placeFile(path, text, exists).status == PresetSaveStatus::saved;
    }

    inline static std::mutex writer_;
    juce::String product_;
};

} // namespace hba::host
