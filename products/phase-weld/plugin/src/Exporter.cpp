// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Exporter.h"

#include <hba/host/preset_bank.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace cd {

juce::File Exporter::directory() { return hba::host::studioUserDirectory("Phase Weld", "Exports"); }

Exporter::Exporter()
    : worker_("Phase Weld WAV Export", [](const ExportRequest& req, const hba::host::RenderCancel& cancel) {
          if (cancel.requested())
              return std::vector<float>{};
          const auto sceneChoice = static_cast<AuditionScene>(req.params.choice(ParamId::auditionScene));
          const AuditionScene scene = sceneChoice != AuditionScene::off ? sceneChoice : AuditionScene::kickSub;
          const bool mon = req.params.on(ParamId::monitorTrigger);
          const auto rendered = renderAudition(req.params, req.routes, req.curves, scene, req.sampleRate, req.bpm,
                                               req.bars, -1, mon, [&cancel] { return cancel.requested(); });
          if (cancel.requested())
              return std::vector<float>{};
          std::vector<float> interleaved(rendered.left.size() * 2u);
          for (std::size_t i = 0; i < rendered.left.size(); ++i) {
              interleaved[i * 2u] = rendered.left[i];
              interleaved[i * 2u + 1u] = rendered.right[i];
          }
          return interleaved;
      }) {}

void Exporter::start(const ExportRequest& request, const juce::String& presetName) {
    ExportRequest safeReq = request;
    safeReq.sampleRate =
        std::isfinite(safeReq.sampleRate) ? std::clamp(safeReq.sampleRate, 22050.0, 384000.0) : 48000.0;
    safeReq.bpm = std::isfinite(safeReq.bpm) ? std::clamp(safeReq.bpm, kMinBpm, kMaxBpm) : 128.0;

    auto safe = juce::File::createLegalFileName(presetName.trim()).trim();
    if (safe.isEmpty())
        safe = "Phase Weld";
    const auto name = safe + " " + juce::String(juce::roundToInt(safeReq.bpm)) + "bpm " +
                      juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".wav";
    if (worker_.start(safeReq, directory().getChildFile(name), juce::roundToInt(safeReq.sampleRate)))
        request_ = request;
}

} // namespace cd
