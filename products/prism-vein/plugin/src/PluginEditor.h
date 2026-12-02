// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginModel.h"
#include "PluginProcessor.h"
#include "pv/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace pv {

// What the About page shows: the logotype, the tile and a few lines on the effect as it is now.
hba::host::StudioAboutConfig aboutConfig();

class PluginEditor final : public hba::host::StudioPluginEditor<PluginProcessor, PluginModel, ui::Editor> {
  public:
    explicit PluginEditor(PluginProcessor& processor);
};

} // namespace pv
