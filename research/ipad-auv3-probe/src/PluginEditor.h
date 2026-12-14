// SPDX-License-Identifier: AGPL-3.0-or-later
// The probe's stand-in for Diptych's editor: JUCE's generic parameter list under a line that reads the size the host
// gave the view, in points. It takes any size, so a host's every view configuration is one it supports.
#pragma once

#include "PluginProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace dp {

class PluginEditor final : public juce::AudioProcessorEditor {
  public:
    explicit PluginEditor(PluginProcessor& processor) : AudioProcessorEditor(processor), parameters_(processor) {
        size_.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(size_);
        addAndMakeVisible(parameters_);
        setResizable(true, false);
        setResizeLimits(200, 120, 4096, 4096);
        setSize(800, 500);
    }

    void paint(juce::Graphics& g) override { g.fillAll(juce::Colour(0xff101114)); }

    void resized() override {
        auto area = getLocalBounds();
        size_.setBounds(area.removeFromTop(32).reduced(12, 0));
        parameters_.setBounds(area);
        size_.setText("Diptych probe: placeholder view, " + juce::String(getWidth()) + " x " +
                          juce::String(getHeight()) + " pt",
                      juce::dontSendNotification);
    }

  private:
    juce::Label size_;
    juce::GenericAudioProcessorEditor parameters_;
};

} // namespace dp
