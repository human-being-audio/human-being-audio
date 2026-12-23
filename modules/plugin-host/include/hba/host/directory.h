// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

namespace hba::host {

// juce::File::createDirectory() makes each missing folder of a path after finding it missing, so it fails when another
// thread or process makes that folder in between, though the folder is there. Every product's tests run four at a time
// in one temp folder, and a host runs many instances. Each failed try leaves one more folder of the path made, so a
// path that can be made is made within one try per folder; a real failure fails every try.
inline juce::Result ensureDirectory(const juce::File& dir) {
    auto made = dir.createDirectory();
    for (auto folder = dir; made.failed() && folder != folder.getParentDirectory();
         folder = folder.getParentDirectory())
        made = dir.createDirectory();
    return made;
}

// Every product keeps its user files (presets, bounces, captures) in
// ~/Music/Human Being Audio/<productFolder>/<leafFolder>.
inline juce::File studioUserDirectory(const juce::String& productFolder, const juce::String& leafFolder) {
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory)
        .getChildFile("Human Being Audio")
        .getChildFile(productFolder)
        .getChildFile(leafFolder);
}

} // namespace hba::host
