// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Resampler.h"

#include <hba/host/preset_bank.h>

#include <vector>

namespace dt {

juce::File Resampler::directory() { return hba::host::studioUserDirectory("Kick Stencil", "Bounces"); }

Resampler::Resampler()
    : worker_("Kick Stencil WAV Bounce", [](const ExportRequest& req, const hba::host::RenderCancel& cancel) {
          std::vector<float> left, right;
          Engine::renderOffline(
              req.params, req.patch, req.click.valid() ? &req.click : nullptr, req.sampleRate, req.bpm,
              req.renderPatternLoop, req.slotIndex, left, right, [&cancel] { return cancel.requested(); }, 0.0,
              kFullVelocity, req.wheel);
          std::vector<float> interleaved(left.size() * 2u);
          for (std::size_t i = 0; i < left.size(); ++i) {
              interleaved[i * 2u] = left[i];
              interleaved[i * 2u + 1u] = right[i];
          }
          return interleaved;
      }) {}

bool Resampler::start(const ExportRequest& request, const juce::String& presetName, std::uint64_t renderKey) {
    const auto safe = juce::File::createLegalFileName(presetName.isEmpty() ? juce::String("Kick Stencil") : presetName);
    const auto key = juce::String(noteNameForHz(request.params[ParamId::tuneHz])).replace("#", "s");
    const auto tag = request.renderPatternLoop
                         ? (juce::String(juce::roundToInt(request.bpm)) + "bpm_loop")
                         : (juce::String(juce::roundToInt(request.params[ParamId::tuneHz])) + "Hz_" + key);
    const auto name = safe + "_" + tag + "_" + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".wav";
    if (!worker_.start(request, directory_.getChildFile(name), juce::roundToInt(request.sampleRate)))
        return false;
    kind_ = request.renderPatternLoop ? ui::ExportKind::loop : ui::ExportKind::hit;
    key_ = renderKey;
    return true;
}

} // namespace dt
