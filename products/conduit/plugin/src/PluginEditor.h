// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginModel.h"
#include "PluginProcessor.h"
#include "cd/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace cd {

inline constexpr float kLogotypeWidth = 1878.38f;
inline constexpr float kLogotypeHeight = 334.0f;

class PluginEditor final : public hba::host::StudioPluginEditor<PluginProcessor, PluginModel, ui::Editor> {
  public:
    explicit PluginEditor(PluginProcessor& processor);
    ~PluginEditor() override = default;

  private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};

} // namespace cd
