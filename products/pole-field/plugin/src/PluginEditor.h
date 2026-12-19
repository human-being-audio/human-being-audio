// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginModel.h"
#include "pf/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace pf {

// What the About page shows: the logotype, the icon's tile and a few lines on the effect as it is now.
hba::host::StudioAboutConfig aboutConfig();

class PluginEditor final : public hba::host::StudioPluginEditor<PluginProcessor, PluginModel, ui::Editor>,
                           public juce::FileDragAndDropTarget {
  public:
    explicit PluginEditor(PluginProcessor& processor);

    // An audio file dropped on the editor imprints a corner of the Imprint Cube: the one under the pointer on the
    // Imprint page, else corner A.
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
};

} // namespace pf
