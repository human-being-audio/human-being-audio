// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Bouncer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace vn {

Bouncer::Bouncer() : worker_("VernierWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("HumanBeingAudio")
                         .getChildFile("Vernier");
    if (dir.createDirectory().failed())
        return false;
    juce::String safeName(presetName.empty() ? "Vernier" : presetName);
    safeName = juce::File::createLegalFileName(safeName).trim();
    if (safeName.isEmpty())
        safeName = "Vernier";
    const auto target = dir.getChildFile(safeName + ".wav");
    return worker_.start(req, target, static_cast<int>(std::lround(std::clamp(req.sampleRate, 8000.0, 192000.0))));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    const double sr = std::clamp(req.sampleRate, 8000.0, 192000.0);
    const double bpm = std::clamp(req.bpm, 60.0, 200.0);
    const double holdSec = std::clamp(4.0 * 60.0 / bpm, 1.5, 3.0);
    const double tailSec =
        std::clamp(req.params[ParamId::ampRelease] * 0.001 +
                       (req.params[ParamId::delayMix] > 0.05f || req.params[ParamId::roomMix] > 0.05f ? 1.6 : 0.4),
                   0.5, 2.5);
    const int totalFrames = static_cast<int>(std::llround((holdSec + tailSec) * sr));
    const int releaseFrame = static_cast<int>(std::llround(holdSec * sr));

    Engine engine;
    engine.prepare(sr, 256);
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setOversamplingOverride(req.oversampling);
    engine.setUserSample(req.userSample.get(), 1);

    const auto vMode = static_cast<VoiceMode>(req.params.choice(ParamId::voiceMode));
    const auto gMode = static_cast<GlideMode>(req.params.choice(ParamId::glideMode));
    engine.setVoicing(vMode, gMode);
    // Slice mode plays its slices in turn, an eighth apart; otherwise a chord (or one note in mono).
    const bool slicing = static_cast<PlayMode>(req.params.choice(ParamId::playMode)) == PlayMode::slice;
    const int eighth = std::max(1, static_cast<int>(std::lround(0.5 * 60.0 / bpm * sr)));
    int nextSlice = 0;
    if (!slicing && vMode == VoiceMode::poly) {
        const int root = std::clamp(req.rootMidi, 36, 60);
        engine.noteOn(root, 0.86f);
        engine.noteOn(root + 7, 0.78f);
        engine.noteOn(root + 10, 0.76f);
        engine.noteOn(root + 14, 0.78f);
    } else if (!slicing) {
        engine.noteOn(std::clamp(req.rootMidi, 36, 52), 0.90f);
    }

    std::vector<float> interleaved(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::array<float, 256> bufL{}, bufR{};
    const Expression expr{};
    bool released = false;
    const double beatsPerSample = (bpm / 60.0) / sr;

    for (int pos = 0, n = 0; pos < totalFrames; pos += n) {
        if (cancel.requested())
            return {};
        n = std::min(256, totalFrames - pos);
        if (slicing && !released && nextSlice * eighth > pos)
            n = std::min(n, nextSlice * eighth - pos); // each slice starts on its sample
        if (!released && pos >= releaseFrame) {
            released = true;
            engine.allNotesOff();
        }
        if (slicing && !released && pos >= nextSlice * eighth) {
            const int key = kSliceBaseNote + nextSlice;
            if (nextSlice > 0)
                engine.noteOff(key - 1);
            engine.noteOn(key, 0.88f);
            ++nextSlice;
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

} // namespace vn
