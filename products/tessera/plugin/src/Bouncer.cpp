// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Bouncer.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ts {

Bouncer::Bouncer() : worker_("TesseraWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("HumanBeingAudio")
                         .getChildFile("Tessera");
    if (dir.createDirectory().failed())
        return false;
    juce::String safeName(presetName.empty() ? "Tessera" : presetName);
    safeName = juce::File::createLegalFileName(safeName).trim();
    if (safeName.isEmpty())
        safeName = "Tessera";
    const auto target = dir.getChildFile(safeName + ".wav");
    return worker_.start(req, target, static_cast<int>(std::lround(std::clamp(req.sampleRate, 8000.0, 192000.0))));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    const double sr = std::clamp(req.sampleRate, 8000.0, 192000.0);
    const double bpm = std::clamp(req.bpm, 60.0, 200.0);
    const double holdSec = std::clamp(4.0 * 60.0 / bpm, 1.5, 3.0);
    const double tailSec =
        std::clamp(req.params[ParamId::ampRelease] * 0.001 + req.params[ParamId::haloDecay] * 0.0007, 0.6, 2.5);
    const int totalFrames = static_cast<int>(std::llround((holdSec + tailSec) * sr));
    const int releaseFrame = static_cast<int>(std::llround(holdSec * sr));

    Engine engine;
    engine.prepare(sr, 256);
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setOversamplingOverride(req.oversampling);
    if (req.hasUserTerrain && req.userTerrain.valid()) {
        engine.writableUserTerrain() = req.userTerrain;
        engine.publishUserTerrain();
    }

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
    bool released = false;
    const double beatsPerSample = (bpm / 60.0) / sr;

    for (int pos = 0; pos < totalFrames; pos += 256) {
        if (cancel.requested())
            return {};
        const int n = std::min(256, totalFrames - pos);
        if (!released && pos >= releaseFrame) {
            released = true;
            engine.allNotesOff();
        }
        Transport tr{bpm, static_cast<double>(pos) * beatsPerSample, true};
        engine.process(req.params, tr, expr, bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; ++i) {
            interleaved[static_cast<std::size_t>(pos + i) * 2u] = bufL[static_cast<std::size_t>(i)];
            interleaved[static_cast<std::size_t>(pos + i) * 2u + 1u] = bufR[static_cast<std::size_t>(i)];
        }
    }
    return interleaved;
}

} // namespace ts
