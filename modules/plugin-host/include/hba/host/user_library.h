// SPDX-License-Identifier: GPL-3.0-or-later
// The player's favourites and saved shapes for one product, as files in
// ~/Music/Human Being Audio/<Product>/Library/Favourites.json and .../Curves/Shapes.json. Every read
// goes to the file, so two instances (or two sessions) never overwrite each other's additions; a
// write that fails returns false so the editor can say so.
#pragma once

#include <hba/core/user_library.h>
#include <hba/host/preset_bank.h>

#include <span>
#include <string>
#include <vector>

namespace hba::host {

class UserLibrary {
  public:
    // `renamed`: the favourites' keys ("Category/Name") the product's factory presets had before a rename.
    explicit UserLibrary(juce::String product, std::span<const hba::core::Renamed> renamed = {})
        : product_(std::move(product)), renamed_(renamed) {}

    std::vector<std::string> favourites() const {
        const juce::File file = favouritesFile();
        auto keys = file.existsAsFile() ? hba::core::parseNameList(file.loadFileAsString().toStdString())
                                        : std::vector<std::string>{};
        for (auto& key : keys)
            key = std::string(hba::core::renamedTo(key, renamed_));
        return keys;
    }

    bool setFavourites(const std::vector<std::string>& keys) const {
        return write(favouritesFile(), hba::core::serialiseNameList(keys));
    }

    std::vector<hba::core::NamedCurve> shapes() const { return shapeLibrary().shapes; }

    // Keeps the favourite shapes as they are in the file.
    bool setShapes(const std::vector<hba::core::NamedCurve>& shapes) const {
        auto library = shapeLibrary();
        library.shapes = shapes;
        return setShapeLibrary(library);
    }

    // The saved shapes and the favourite shapes (factory ones too), from the same file.
    hba::core::ShapeLibrary shapeLibrary() const {
        const juce::File file = shapesFile();
        return file.existsAsFile() ? hba::core::parseShapeLibrary(file.loadFileAsString().toStdString())
                                   : hba::core::ShapeLibrary{};
    }

    bool setShapeLibrary(const hba::core::ShapeLibrary& library) const {
        return write(shapesFile(), hba::core::serialiseShapeLibrary(library));
    }

    juce::File favouritesFile() const {
        return studioUserDirectory(product_, "Library").getChildFile("Favourites.json");
    }
    juce::File shapesFile() const { return studioUserDirectory(product_, "Curves").getChildFile("Shapes.json"); }

  private:
    static bool write(const juce::File& file, const std::string& text) {
        return file.getParentDirectory().createDirectory() &&
               file.replaceWithText(juce::String::fromUTF8(text.c_str()));
    }

    juce::String product_;
    std::span<const hba::core::Renamed> renamed_;
};

} // namespace hba::host
