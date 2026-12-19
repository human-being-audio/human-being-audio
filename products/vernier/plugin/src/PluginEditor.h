// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginModel.h"
#include "PluginProcessor.h"
#include "vn/ui/editor.h"

#include <hba/host/plugin_editor.h>

namespace vn {

hba::host::StudioAboutConfig aboutConfig();

class PluginEditor final : public hba::host::StudioPluginEditor<PluginProcessor, PluginModel, ui::Editor>,
                           public juce::FileDragAndDropTarget {
  public:
    explicit PluginEditor(PluginProcessor& processor);

    // An audio file dropped anywhere on the editor loads as the player's own sample.
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
};

} // namespace vn
