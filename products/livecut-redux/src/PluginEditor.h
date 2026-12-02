// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "PluginModel.h"
#include "PluginProcessor.h"
#include "lc/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace livecut {

// What the About page shows: the logotype, the mark and a few lines on the effect as it is now.
hba::host::StudioAboutConfig aboutConfig();

class PluginEditor final : public hba::host::StudioPluginEditor<LivecutAudioProcessor, PluginModel, lc::ui::Editor> {
  public:
    explicit PluginEditor(LivecutAudioProcessor& processor);
};

} // namespace livecut
