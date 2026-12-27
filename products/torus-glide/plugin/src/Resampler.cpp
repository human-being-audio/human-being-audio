// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Resampler.h"

#include <hba/core/note_name.h>
#include <hba/host/preset_bank.h>

namespace tg {

juce::File Resampler::directory() { return hba::host::studioUserDirectory("Torus Glide", "Resamples"); }

Resampler::Resampler()
    : worker_("Torus Glide resample", [](const RenderRequest& req, const hba::host::RenderCancel& cancel) {
          return renderOfflineLoop(req, [&cancel] { return cancel.requested(); });
      }) {}

bool Resampler::start(const RenderRequest& request, const juce::String& presetName, std::uint64_t key) {
    const auto safe = juce::File::createLegalFileName(presetName.isEmpty() ? juce::String("Torus Glide") : presetName);
    const auto name = safe + " " + juce::String(hba::core::midiNoteName(request.note, true)) + " " +
                      juce::String(juce::roundToInt(request.bpm)) + "bpm " +
                      juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".wav";
    RenderRequest req = request;
    req.oversampling = 8;
    if (!worker_.start(req, directory_.getChildFile(name), juce::roundToInt(req.sampleRate)))
        return false;
    key_ = key;
    note_ = request.note;
    return true;
}

} // namespace tg
