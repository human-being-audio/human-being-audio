#pragma once

#include "PluginModel.h"
#include "tf/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace tf {

// What the About page shows: the logotype (the mark beside the name, as the top bar draws it) and a few lines on
// the instrument as it is now.
hba::host::StudioAboutConfig aboutConfig();

// The native instrument and studio About page occupy the same editor bounds.
class PluginEditor final : public hba::host::StudioPluginEditor<PluginProcessor, PluginModel, ui::Editor> {
  public:
    explicit PluginEditor(PluginProcessor& processor);
};

} // namespace tf
