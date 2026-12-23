// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ts {

Bouncer::Bouncer() : worker_("HBAG96WavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto target = hba::host::exportFile("HBA-G96", juce::String(presetName), ".wav");
    if (target == juce::File{})
        return false;
    return worker_.start(req, target, static_cast<int>(std::lround(std::clamp(req.sampleRate, 8000.0, 192000.0))));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    return renderBounce(req, [&cancel] { return cancel.requested(); });
}

std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled) {
    const double sr = std::clamp(req.sampleRate, 8000.0, 192000.0);
    // The tempos the engine plays, so a synced Orbit or Motion lane runs in the file as it does in the song.
    const double bpm = std::clamp(req.bpm, kMinBpm, kMaxBpm);
    const double holdSec = std::clamp(4.0 * 60.0 / bpm, 1.5, 3.0);
    const int releaseFrame = static_cast<int>(std::llround(holdSec * sr));

    Engine engine;
    engine.prepare(sr, 256);
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setTuning(req.tuning);
    engine.setOversamplingOverride(req.oversampling);
    if (req.userTerrain != nullptr && req.userTerrain->valid()) {
        engine.writableUserTerrain() = *req.userTerrain;
        engine.publishUserTerrain();
    }
    const double tailSec = engine.tailSeconds(req.params, req.routes);
    const int totalFrames =
        releaseFrame + static_cast<int>(std::llround(std::min(tailSec, kBounceMaxTailSeconds) * sr));
    const double fadeSec = tailSec > kBounceMaxTailSeconds ? kBounceCutFadeSeconds : kBounceEndFadeSeconds;

    const auto vMode = static_cast<VoiceMode>(req.params.choice(ParamId::voiceMode));
    if (vMode == VoiceMode::poly) {
        // Lush 4-voice root + 5th + 7th + 9th chord bounce for immediate resampling!
        const int root = std::clamp(req.rootMidi, 36, 60);
        engine.noteOn(root, 0.86f);
        engine.noteOn(root + 7, 0.78f);
        engine.noteOn(root + 10, 0.76f);
        engine.noteOn(root + 14, 0.78f);
    } else {
        engine.noteOn(std::clamp(req.rootMidi, 36, 52), 0.90f);
    }

    std::vector<float> interleaved(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::array<float, 256> bufL{}, bufR{};
    const Expression expr{};
    const double beatsPerSample = (bpm / 60.0) / sr;

    for (int pos = 0; pos < totalFrames;) {
        if (cancelled())
            return {};
        if (pos == releaseFrame)
            engine.allNotesOff();
        const int n = std::min(256, (pos < releaseFrame ? releaseFrame : totalFrames) - pos);
        Transport tr{bpm, static_cast<double>(pos) * beatsPerSample, true};
        engine.process(req.params, tr, expr, bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; ++i) {
            interleaved[static_cast<std::size_t>(pos + i) * 2u] = bufL[static_cast<std::size_t>(i)];
            interleaved[static_cast<std::size_t>(pos + i) * 2u + 1u] = bufR[static_cast<std::size_t>(i)];
        }
        pos += n;
    }

    const int fadeFrames = std::min(totalFrames, static_cast<int>(std::llround(fadeSec * sr)));
    for (int i = 0; i < fadeFrames; ++i) {
        const double gain = 0.5 * (1.0 + std::cos(3.14159265358979323846 * (i + 1) / static_cast<double>(fadeFrames)));
        const auto frame = static_cast<std::size_t>(totalFrames - fadeFrames + i);
        interleaved[frame * 2u] = static_cast<float>(interleaved[frame * 2u] * gain);
        interleaved[frame * 2u + 1u] = static_cast<float>(interleaved[frame * 2u + 1u] * gain);
    }
    return interleaved;
}

} // namespace ts
