// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginModel.h"
#include "PluginProcessor.h"
#include "sb/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace sb {

// What the About page shows: the logotype (the mark beside the name, as the top bar draws it) and a few lines on
// the instrument as it is now.
hba::host::StudioAboutConfig aboutConfig();

class PluginEditor final : public hba::host::StudioPluginEditor<PluginProcessor, PluginModel, ui::Editor> {
  public:
    explicit PluginEditor(PluginProcessor& processor);

  private:
    // Strike Body's preset-level actions in the preset menu, as Kick Stencil's: the starting points (each one undo step,
    // struck so it is heard). Mutate, after them, is the kit's.
    void addPresetActions(juce::PopupMenu& menu, int firstId) override;
    void presetAction(int index) override;
};

} // namespace sb
