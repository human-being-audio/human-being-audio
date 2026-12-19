// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "MidiExporter.h"

#include "tg/export.h"

#include <hba/host/offline_export.h>

namespace tg {

juce::File MidiExporter::writeTempFile(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                       const SceneMatrix& matrix, int rootNote, double bpm, double sampleRate,
                                       const juce::String& presetName) {
    const double sr = sampleRate > 8000.0 ? sampleRate : 48000.0;
    const auto bytes = exportMpeSmf(params, routes, curves, matrix, rootNote, bpm, sr);
    const auto safe = juce::File::createLegalFileName(presetName.isEmpty() ? juce::String("Torus Glide") : presetName);
    const auto filename = safe + " " + juce::String(juce::roundToInt(bpm)) + "bpm " +
                          juce::Time::getCurrentTime().formatted("%H%M%S") + ".mid";
    return hba::host::writeTempMidiFile("TorusGlide", filename, bytes);
}

} // namespace tg
