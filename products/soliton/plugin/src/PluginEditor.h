// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginModel.h"
#include "PluginProcessor.h"
#include "so/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace so {

hba::host::StudioAboutConfig aboutConfig();

class PluginEditor final : public hba::host::StudioPluginEditor<PluginProcessor, PluginModel, ui::Editor>,
                           public juce::FileDragAndDropTarget {
  public:
    explicit PluginEditor(PluginProcessor& processor);
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { model_.dropHover = true; }
    void fileDragExit(const juce::StringArray&) override { model_.dropHover = false; }
    void filesDropped(const juce::StringArray& files, int, int) override;
};

} // namespace so
