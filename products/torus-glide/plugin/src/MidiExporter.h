// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tg/chord_matrix.h"
#include "tg/modulation.h"
#include "tg/modulators.h"
#include "tg/params.h"

#include <juce_core/juce_core.h>

namespace tg {

class MidiExporter {
  public:
    static juce::File writeTempFile(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                    const SceneMatrix& matrix, int rootNote, double bpm, double sampleRate,
                                    const juce::String& presetName);
};

} // namespace tg
