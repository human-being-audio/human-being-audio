// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The clip as a file for the drag-out corner: the scene's pattern as MIDI, or the audition kit playing it as a loop.
#pragma once

#include "cl/render.h"

#include <juce_core/juce_core.h>

namespace cl {

class MidiExporter {
  public:
    juce::File writeTempFile(const RenderRequest& request, int sceneIdx, const juce::String& presetName);
    juce::File writeTempWav(const RenderRequest& request, int sceneIdx, const juce::String& presetName);
};

} // namespace cl
