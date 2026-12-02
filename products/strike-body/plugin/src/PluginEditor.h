// SPDX-License-Identifier: AGPL-3.0-or-later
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
    // The preset menu with Strike Body's preset-level actions, as Datum's: starting points and Mutate (each one
    // undo step, each struck so it is heard).
    void openStrikePresetMenu(visage::Frame& anchor);
};

} // namespace sb
