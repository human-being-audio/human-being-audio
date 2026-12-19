// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginModel.h"
#include "Processor.h"
#include "kd/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace kd {

hba::host::StudioAboutConfig aboutConfig();

class PluginEditor final : public hba::host::StudioPluginEditor<Processor, PluginModel, ui::Editor> {
  public:
    explicit PluginEditor(Processor& processor);
};

} // namespace kd
