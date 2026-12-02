// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Exporter.h"

#include <hba/host/preset_bank.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace cn {

juce::File Exporter::directory() { return hba::host::studioUserDirectory("Continuum", "Exports"); }

Exporter::Exporter()
    : worker_("Continuum WAV Export", [](const ExportRequest& req, const hba::host::RenderCancel& cancel) {
          // If a Giant-FFT Sculpt buffer is ready and we are in Sculpt mode, export it directly bit-exact!
          if (req.sculpt && req.sculpt->valid() &&
              req.params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::sculpt)) {
              const auto& s = *req.sculpt;
              std::vector<float> interleaved(static_cast<std::size_t>(s.length) * 2u);
              for (int i = 0; i < s.length; ++i) {
                  interleaved[static_cast<std::size_t>(i) * 2u] = s.left[static_cast<std::size_t>(i)];
                  interleaved[static_cast<std::size_t>(i) * 2u + 1u] = s.right[static_cast<std::size_t>(i)];
              }
              return interleaved;
          }
          std::vector<float> left, right;
          const SculptBuffer* sPtr = (req.sculpt && req.sculpt->valid()) ? req.sculpt.get() : nullptr;
          const CorpusBank* cPtr = (req.userCorpus && req.userCorpus->valid()) ? req.userCorpus.get() : nullptr;
          if (!Engine::renderOffline(req.params, req.routes, req.curves, req.sampleRate, req.bpm, req.bars, nullptr,
                                     nullptr, 0, nullptr, nullptr, 0, sPtr, cPtr, left, right, AuditionLoop::neuroBass,
                                     [&cancel] { return cancel.requested(); }))
              return std::vector<float>{};
          std::vector<float> interleaved(left.size() * 2u);
          for (std::size_t i = 0; i < left.size(); ++i) {
              interleaved[i * 2u] = left[i];
              interleaved[i * 2u + 1u] = right[i];
          }
          return interleaved;
      }) {}

void Exporter::start(const ExportRequest& request, const juce::String& presetName) {
    ExportRequest safeReq = request;
    safeReq.sampleRate =
        std::isfinite(safeReq.sampleRate) ? std::clamp(safeReq.sampleRate, 22050.0, 384000.0) : 48000.0;
    safeReq.bpm = std::isfinite(safeReq.bpm) ? std::clamp(safeReq.bpm, 40.0, 260.0) : 172.0;

    auto safe = juce::File::createLegalFileName(presetName.trim()).trim();
    if (safe.isEmpty())
        safe = "Continuum";
    const bool directSculpt = safeReq.sculpt && safeReq.sculpt->valid() &&
                              safeReq.params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::sculpt);
    const double exportSr = directSculpt && std::isfinite(safeReq.sculpt->sampleRate)
                                ? std::clamp(safeReq.sculpt->sampleRate, 22050.0, 384000.0)
                                : safeReq.sampleRate;
    const auto name = safe + " " + juce::String(juce::roundToInt(safeReq.bpm)) + "bpm " +
                      juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".wav";
    worker_.start(safeReq, directory().getChildFile(name), juce::roundToInt(exportSr));
}

} // namespace cn
