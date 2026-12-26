// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Resampler.h"

#include <hba/core/note_name.h>
#include <hba/host/preset_bank.h>
#include <hba/host/stereo_bounce.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ln {

namespace {
// The rate and tempo a file is made at when the host runs at these.
double fileRate(double sampleRate) noexcept {
    return std::isfinite(sampleRate) ? std::clamp(sampleRate, 22050.0, 384000.0) : 48000.0;
}
double fileTempo(double bpm) noexcept { return std::isfinite(bpm) ? std::clamp(bpm, kMinBpm, kMaxBpm) : 172.0; }
} // namespace

juce::File Resampler::directory() { return hba::host::studioUserDirectory("Subprint", "Resamples"); }

std::vector<float> renderResample(const ExportRequest& req, const RenderCancelFn& cancelled) {
    std::vector<float> left, right;
    const PrintBuffer* printPtr = req.printBuf && req.printBuf->valid() ? req.printBuf.get() : nullptr;
    if (!Engine::renderOffline(req.params, req.routes, req.curves, req.sampleRate, req.bpm, req.note, req.bars,
                               printPtr, left, right, 8, 0.95f, cancelled, req.wheel))
        return {};
    std::vector<float> interleaved(left.size() * 2u);
    for (std::size_t i = 0; i < left.size(); ++i) {
        interleaved[i * 2u] = left[i];
        interleaved[i * 2u + 1u] = right[i];
    }
    hba::host::StereoBounce(req.sampleRate, req.bpm).fadeOut(interleaved, kResampleEndFadeSeconds);
    return interleaved;
}

Resampler::Resampler()
    : worker_("Subprint WAV Bounce", [](const ExportRequest& req, const hba::host::RenderCancel& cancel) {
          return renderResample(req, [&cancel] { return cancel.requested(); });
      }) {}

void Resampler::start(const ExportRequest& request, const juce::String& presetName) {
    ExportRequest safeReq = request;
    safeReq.sampleRate = fileRate(safeReq.sampleRate);
    safeReq.bpm = fileTempo(safeReq.bpm);

    auto safe = juce::File::createLegalFileName(presetName.trim()).trim();
    if (safe.isEmpty())
        safe = "Subprint";
    const int soundingNote = soundingMidiFor(safeReq.note, safeReq.params);
    const auto name = safe + " " + juce::String(hba::core::midiNoteName(soundingNote, true)) + " " +
                      juce::String(juce::roundToInt(safeReq.bpm)) + "bpm " +
                      juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".wav";
    if (!worker_.start(safeReq, directory().getChildFile(name), juce::roundToInt(safeReq.sampleRate)))
        return;
    note_ = safeReq.note;
    macro1_ = safeReq.params[ParamId::macro1];
    wheel_ = safeReq.wheel;
    routes_ = safeReq.routes;
    sampleRate_ = safeReq.sampleRate;
    bpm_ = safeReq.bpm;
}

bool Resampler::playsAt(int note, float macro1, float wheel, const ModRoutes& routes, double sampleRate,
                        double bpm) const noexcept {
    return note == note_ && macro1 == macro1_ && wheel == wheel_ && routes == routes_ &&
           fileRate(sampleRate) == sampleRate_ && fileTempo(bpm) == bpm_;
}

} // namespace ln
