// SPDX-License-Identifier: AGPL-3.0-or-later
#include "MidiExporter.h"

#include "cl/smf.h"

#include <hba/core/wav.h>
#include <hba/host/offline_export.h>

#include <algorithm>

namespace cl {

namespace {
juce::String fileStem(const RenderRequest& request, int sceneIdx, const juce::String& presetName) {
    const auto sceneChar = static_cast<juce::juce_wchar>('A' + std::clamp(sceneIdx, 0, kSceneCount - 1));
    const auto safeName = juce::File::createLegalFileName(presetName.isEmpty() ? juce::String("Cutline") : presetName);
    return safeName + " " + juce::String(juce::roundToInt(request.bpm)) + "bpm Scene-" +
           juce::String::charToString(sceneChar) + " " + juce::Time::getCurrentTime().formatted("%H%M%S");
}
} // namespace

juce::File MidiExporter::writeTempFile(const RenderRequest& request, int sceneIdx, const juce::String& presetName) {
    const auto bytes =
        exportSmf(request.params, request.routes, request.curves, request.held, request.bpm, sceneIdx, request.bank);
    return hba::host::writeTempMidiFile("Cutline", fileStem(request, sceneIdx, presetName) + ".mid", bytes);
}

juce::File MidiExporter::writeTempWav(const RenderRequest& request, int sceneIdx, const juce::String& presetName) {
    RenderRequest scene = request;
    scene.params[ParamId::scene] = static_cast<float>(std::clamp(sceneIdx, 0, kSceneCount - 1));
    const std::vector<float> audio = renderLoop(scene);
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Cutline");
    if (!folder.createDirectory())
        return {};
    const auto file = folder.getChildFile(fileStem(request, sceneIdx, presetName) + ".wav");
    if (!hba::core::writeWavFloat(file.getFullPathName().toStdString(), audio, 2,
                                  static_cast<int>(scene.sampleRate)))
        return {};
    return file;
}

} // namespace cl
