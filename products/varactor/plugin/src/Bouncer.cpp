// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Bouncer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace vr {

Bouncer::Bouncer() : worker_("VaractorWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("HumanBeingAudio")
                         .getChildFile("Varactor");
    if (dir.createDirectory().failed())
        return false;
    juce::String safeName(presetName.empty() ? "Varactor" : presetName);
    safeName = juce::File::createLegalFileName(safeName).trim();
    if (safeName.isEmpty())
        safeName = "Varactor";
    const auto target = dir.getChildFile(safeName + ".wav");
    return worker_.start(req, target, static_cast<int>(std::lround(std::clamp(req.sampleRate, 8000.0, 192000.0))));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    const double sr = std::clamp(req.sampleRate, 8000.0, 192000.0);
    const double bpm = std::clamp(req.bpm, 60.0, 200.0);
    const auto sm = static_cast<SeqMode>(req.params.choice(ParamId::seqMode));
    const double holdSec = (sm != SeqMode::off) ? (8.0 * 60.0 / bpm) : std::clamp(4.0 * 60.0 / bpm, 1.5, 3.0);
    const double tailSec = std::clamp(
        req.params[ParamId::ampRelease] * 0.001 + (req.params[ParamId::spaceMix] > 0.05f ? 1.2 : 0.4), 0.5, 2.2);
    const int totalFrames = static_cast<int>(std::llround((holdSec + tailSec) * sr));
    const int releaseFrame = static_cast<int>(std::llround(holdSec * sr));

    Engine engine;
    engine.prepare(sr, 256);
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setSequence(req.sequence);
    engine.setOversamplingOverride(req.oversampling);

    engine.syncParams(req.params);

    const auto vMode = static_cast<VoiceMode>(req.params.choice(ParamId::voiceMode));
    const int root = std::clamp(req.rootMidi, 36, 60);
    if (sm != SeqMode::seq &&
        (sm == SeqMode::arp || sm == SeqMode::arpLock || vMode == VoiceMode::poly || vMode == VoiceMode::para)) {
        engine.noteOn(root, 0.88f);
        engine.noteOn(root + 3, 0.80f);
        engine.noteOn(root + 7, 0.82f);
        engine.noteOn(root + 10, 0.78f);
    } else {
        engine.noteOn(root, 0.92f);
    }

    std::vector<float> interleaved(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::array<float, 256> bufL{}, bufR{};
    const Expression expr{};
    bool released = false;
    Params playParams = req.params;
    const double beatsPerSample = (bpm / 60.0) / sr;

    for (int pos = 0; pos < totalFrames; pos += 256) {
        if (cancel.requested())
            return {};
        const int n = std::min(256, totalFrames - pos);
        if (!released && pos >= releaseFrame) {
            released = true;
            playParams[ParamId::seqLatch] = 0.0f;
            engine.allNotesOff();
        }
        Transport tr{bpm, static_cast<double>(pos) * beatsPerSample, !released};
        engine.process(playParams, tr, expr, bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; ++i) {
            interleaved[static_cast<std::size_t>(pos + i) * 2u] = bufL[static_cast<std::size_t>(i)];
            interleaved[static_cast<std::size_t>(pos + i) * 2u + 1u] = bufR[static_cast<std::size_t>(i)];
        }
    }
    return interleaved;
}

} // namespace vr
