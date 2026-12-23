// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace hl {

Bouncer::Bouncer() : worker_("NitrideWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto target = hba::host::exportFile("Nitride", juce::String(presetName), ".wav");
    if (target == juce::File{})
        return false;
    return worker_.start(req, target, static_cast<int>(std::lround(std::clamp(req.sampleRate, 8000.0, 192000.0))));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    return renderBounce(req, [&cancel] { return cancel.requested(); });
}

std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled) {
    const double sr = std::clamp(req.sampleRate, 8000.0, 192000.0);
    const double bpm = std::clamp(req.bpm, 60.0, 200.0);
    const double holdSec = std::clamp(4.0 * 60.0 / bpm, 1.5, 3.0);
    const int releaseFrame = static_cast<int>(std::llround(holdSec * sr));
    // Until the keys lift the file is sized for the longest tail; the engine then says how long this one is.
    int totalFrames = releaseFrame + static_cast<int>(std::llround(kBounceMaxTailSeconds * sr));
    double fadeSec = kBounceEndFadeSeconds;

    Engine engine;
    engine.prepare(sr, 256);
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setOversamplingOverride(req.oversampling);

    const auto vMode = static_cast<VoiceMode>(req.params.choice(ParamId::voiceMode));
    const auto gMode = static_cast<GlideMode>(req.params.choice(ParamId::glideMode));
    engine.setVoicing(vMode, gMode);
    engine.setTuning(req.tuning);
    constexpr int kRoot = 48;
    if (vMode == VoiceMode::poly) {
        engine.noteOn(kRoot, 0.86f);
        engine.noteOn(kRoot + 7, 0.78f);
        engine.noteOn(kRoot + 10, 0.76f);
        engine.noteOn(kRoot + 14, 0.78f);
    } else {
        engine.noteOn(kRoot, 0.90f);
    }

    std::vector<float> interleaved(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::array<float, 256> bufL{}, bufR{};
    const Expression expr{};
    const double beatsPerSample = (bpm / 60.0) / sr;

    for (int pos = 0; pos < totalFrames;) {
        if (cancelled())
            return {};
        if (pos == releaseFrame) {
            engine.allNotesOff();
            // Asked here, once the engine has played at this tempo: a synced echo's tail is as long as its beats.
            // A route can lengthen the release or turn on echo even after the keys lift.
            const double tailSec = engine.tailSeconds(Matrix::ends(req.params, req.routes).second);
            if (tailSec > kBounceMaxTailSeconds)
                fadeSec = kBounceCutFadeSeconds;
            totalFrames = pos + static_cast<int>(std::llround(std::min(tailSec, kBounceMaxTailSeconds) * sr));
        }
        const int n = std::min(256, (pos < releaseFrame ? releaseFrame : totalFrames) - pos);
        Transport tr{bpm, static_cast<double>(pos) * beatsPerSample, true};
        engine.process(req.params, tr, expr, bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; ++i) {
            interleaved[static_cast<std::size_t>(pos + i) * 2u] = bufL[static_cast<std::size_t>(i)];
            interleaved[static_cast<std::size_t>(pos + i) * 2u + 1u] = bufR[static_cast<std::size_t>(i)];
        }
        pos += n;
    }
    interleaved.resize(static_cast<std::size_t>(totalFrames) * 2u);

    const int fadeFrames = std::min(totalFrames, static_cast<int>(std::llround(fadeSec * sr)));
    for (int i = 0; i < fadeFrames; ++i) {
        const double gain = 0.5 * (1.0 + std::cos(3.14159265358979323846 * (i + 1) / static_cast<double>(fadeFrames)));
        const auto frame = static_cast<std::size_t>(totalFrames - fadeFrames + i);
        interleaved[frame * 2u] = static_cast<float>(interleaved[frame * 2u] * gain);
        interleaved[frame * 2u + 1u] = static_cast<float>(interleaved[frame * 2u + 1u] * gain);
    }
    return interleaved;
}

} // namespace hl
