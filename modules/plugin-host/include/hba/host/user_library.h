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
};

} // namespace hba::host
