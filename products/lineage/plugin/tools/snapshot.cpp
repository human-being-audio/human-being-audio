// SPDX-License-Identifier: AGPL-3.0-or-later
// Headless full-stack snapshot: real PluginProcessor, real Analysis, real Strata PrintStore, real Editor.
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "ln/ui/editor.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: ln-plugin-snapshot <out.png> [presetIndex] [focus] [tab] [width height]\n");
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI juceInit;
    ln::PluginProcessor processor;
    processor.prepareToPlay(48000.0, 512);
    if (argc > 2)
        processor.presets.load(std::atoi(argv[2]));
    processor.printStore.waitForIdle(8000);

    // Feed a note so the live FFT spectrum, goniometer, scope, and meters are genuinely populated!
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 29, 0.94f), 0);
    for (int blk = 0; blk < 28; ++blk) {
        buf.clear();
        processor.processBlock(buf, midi);
        midi.clear();
    }

    ln::PluginModel model(processor);
    model.refreshVisuals();
    ln::ui::Editor editor(model);
    if (argc > 3)
        editor.setFocus(std::atoi(argv[3]), argc > 4 ? std::atoi(argv[4]) : 0);
    const int width = std::max(128, argc > 6 ? std::atoi(argv[5]) : ln::ui::kDefaultWidth);
    const int height = std::max(128, argc > 6 ? std::atoi(argv[6]) : ln::ui::kDefaultHeight);
    editor.renderToPng(argv[1], width, height);
    std::printf("%s %dx%d\n", argv[1], width, height);
    return 0;
}
