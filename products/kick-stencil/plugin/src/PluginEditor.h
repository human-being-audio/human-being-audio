// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginModel.h"
#include "PluginProcessor.h"
#include "dt/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace dt {

// What the About page shows: the logotype (the mark beside the name, as the top bar draws it), the icon's tile,
// and a few lines on the instrument as it is now.
hba::host::StudioAboutConfig aboutConfig();

class PluginEditor final : public hba::host::StudioPluginEditor<PluginProcessor, PluginModel, ui::Editor>,
                           public juce::FileDragAndDropTarget {
  public:
    explicit PluginEditor(PluginProcessor& processor);

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

  private:
    // Kick Stencil's preset-level actions in the preset menu: the starting points (each one undo step, auditioned so it
    // is heard). Mutate, after them, is the kit's.
    void addPresetActions(juce::PopupMenu& menu, int firstId) override;
    void presetAction(int index) override;
};

} // namespace dt
