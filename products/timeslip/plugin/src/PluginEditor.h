// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginModel.h"
#include "tl/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace tl {

hba::host::StudioAboutConfig aboutConfig();

class PluginEditor final : public hba::host::StudioPluginEditor<PluginProcessor, PluginModel, ui::Editor> {
  public:
    explicit PluginEditor(PluginProcessor& processor);
};

} // namespace tl
