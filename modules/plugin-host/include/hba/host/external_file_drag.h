// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/host/offline_export.h>
#include <studio/Product.h>

#include <juce_gui_basics/juce_gui_basics.h>

namespace hba::host {

inline juce::String externalDragPath(const juce::File& file) {
#if JUCE_LINUX
    // JUCE puts an existing file URI directly into its text/uri-list selection.
    return juce::URL(file).toString(false);
#else
    return file.getFullPathName();
#endif
}

inline bool dragExternalFile(const juce::File& file, juce::Component* source) {
    const auto given = keepForHost(file, studioUserDirectory(product::name, "Bounces"));
    return juce::DragAndDropContainer::performExternalDragDropOfFiles({externalDragPath(given)}, false, source);
}

} // namespace hba::host
