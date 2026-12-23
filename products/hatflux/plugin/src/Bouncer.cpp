// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <hba/host/directory.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ss {

Bouncer::Bouncer() : worker_("HatfluxWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("HumanBeingAudio")
                         .getChildFile("Hatflux");
    if (hba::host::ensureDirectory(dir).failed())
        return false;
    juce::String safeName(presetName.empty() ? "Hatflux" : presetName);
    safeName = juce::File::createLegalFileName(safeName).trim();
    if (safeName.isEmpty())
        safeName = "Hatflux";
    const auto target = dir.getChildFile(safeName + ".wav");
    return worker_.start(req, target, static_cast<int>(std::lround(std::clamp(req.sampleRate, 8000.0, 192000.0))));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    return renderBounce(req, [&cancel] { return cancel.requested(); });
}

std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled) {
    const double sr = std::clamp(req.sampleRate, 8000.0, 192000.0);
    const double bpm = std::clamp(req.bpm, kMinBpm, kMaxBpm);
    const auto gm = static_cast<GrooveMode>(req.params.choice(ParamId::grooveMode));

    Engine engine;
    engine.prepare(sr, 256);
    engine.setModRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setGroove(req.groove);
    engine.setOversamplingOverride(req.oversampling);
    engine.syncParams(req.params);

    const bool isLoop = (gm != GrooveMode::off);
    constexpr double kLoopBeats = 8.0;
    const double renderSec =
        isLoop ? kLoopBeats * 60.0 / bpm : std::min(engine.tailSeconds(req.params, req.routes), kBounceMaxTailSeconds);
    const int totalFrames = static_cast<int>(std::llround(renderSec * sr));

    if (isLoop) {
        engine.noteOn(42, 0.90f, 1);
    } else {
        const float clutch = req.params[ParamId::clutchOpen];
        const int hitNote = (clutch >= kGrooveOpenHat) ? 46 : 42;
        engine.noteOn(hitNote, 0.94f, 1);
    }

    std::vector<float> interleaved(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::array<float, 256> bufL{}, bufR{};
    const Expression expr{};
    const double beatsPerSample = (bpm / 60.0) / sr;

    for (int pos = 0; pos < totalFrames; pos += 256) {
        if (cancelled())
            return {};
        const int n = std::min(256, totalFrames - pos);
        Transport tr{bpm, static_cast<double>(pos) * beatsPerSample, true};
        if (isLoop)
            tr.loopStart = tr.loopEnd = kLoopBeats; // the file ends there, so nothing after it plays early
        engine.process(req.params, tr, expr, bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; ++i) {
            interleaved[static_cast<std::size_t>(pos + i) * 2u] = bufL[static_cast<std::size_t>(i)];
            interleaved[static_cast<std::size_t>(pos + i) * 2u + 1u] = bufR[static_cast<std::size_t>(i)];
        }
    }

    const int fadeFrames = std::min(totalFrames, static_cast<int>(std::llround(kBounceEndFadeSeconds * sr)));
    for (int i = 0; i < fadeFrames; ++i) {
        const double gain = 0.5 * (1.0 + std::cos(3.14159265358979323846 * (i + 1) / static_cast<double>(fadeFrames)));
        const auto frame = static_cast<std::size_t>(totalFrames - fadeFrames + i);
        interleaved[frame * 2u] = static_cast<float>(interleaved[frame * 2u] * gain);
        interleaved[frame * 2u + 1u] = static_cast<float>(interleaved[frame * 2u + 1u] * gain);
    }
    return interleaved;
}

} // namespace ss
