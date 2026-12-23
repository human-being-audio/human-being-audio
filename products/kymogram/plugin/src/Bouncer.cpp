// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace vn {

Bouncer::Bouncer() : worker_("KymogramWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto target = hba::host::exportFile("Kymogram", juce::String(presetName), ".wav");
    if (target == juce::File{})
        return false;
    return worker_.start(req, target, static_cast<int>(std::lround(std::clamp(req.sampleRate, 8000.0, 192000.0))));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    return renderBounce(req, [&cancel] { return cancel.requested(); });
}

std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled) {
    const double sr = std::clamp(req.sampleRate, 8000.0, 192000.0);
    // The tempos the engine plays, so a synced delay or Motion lane runs in the file as it does in the song.
    const double bpm = std::clamp(req.bpm, 20.0, 400.0);
    const double holdSec = std::clamp(4.0 * 60.0 / bpm, 1.5, 3.0);
    const int releaseFrame = static_cast<int>(std::llround(holdSec * sr));
    // Until the keys lift the file is sized for the longest tail; the engine then says how long this one is.
    int totalFrames = releaseFrame + static_cast<int>(std::llround(kBounceMaxTailSeconds * sr));
    double fadeSec = kBounceEndFadeSeconds;

    Engine engine;
    engine.prepare(sr, 256);
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setTuning(req.tuning);
    engine.setOversamplingOverride(req.oversampling);
    engine.setUserSample(req.userSample, 1);

    const auto vMode = static_cast<VoiceMode>(req.params.choice(ParamId::voiceMode));
    engine.setNonRealtime(true);
    engine.setNoteParams(req.params);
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
    const double beatsPerSample = (bpm / 60.0) / sr;

    for (int pos = 0, n = 0; pos < totalFrames; pos += n) {
        if (cancelled())
            return {};
        const bool held = pos < releaseFrame;
        if (pos == releaseFrame) {
            engine.allNotesOff();
            // Asked here, once the engine has played at this tempo: a synced delay's tail is as long as its beats.
            const double tailSec = engine.tailSeconds(req.params, req.routes);
            if (tailSec > kBounceMaxTailSeconds)
                fadeSec = kBounceCutFadeSeconds;
            totalFrames = pos + static_cast<int>(std::llround(std::min(tailSec, kBounceMaxTailSeconds) * sr));
        }
        n = std::min(256, (held ? releaseFrame : totalFrames) - pos);
        if (slicing && held && nextSlice * eighth > pos)
            n = std::min(n, nextSlice * eighth - pos); // each slice starts on its sample
        if (slicing && held && pos >= nextSlice * eighth) {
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

} // namespace vn
