// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Bouncer.h"

#include <hba/core/note_name.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace so {

Bouncer::Bouncer() : worker_("SolitonWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("HumanBeingAudio")
                         .getChildFile("Soliton");
    if (dir.createDirectory().failed())
        return false;
    juce::String safeName(presetName.empty() ? "Soliton" : presetName);
    safeName = juce::File::createLegalFileName(safeName).trim();
    if (safeName.isEmpty())
        safeName = "Soliton";
    const auto target =
        dir.getChildFile(safeName + " " + juce::String(hba::core::midiNoteName(req.audition.note)) + " " +
                         juce::String(req.audition.bars) + (req.audition.bars == 1 ? " bar.wav" : " bars.wav"));
    return worker_.start(req, target, static_cast<int>(std::lround(std::clamp(req.sampleRate, 8000.0, 192000.0))));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    const double sr = std::clamp(req.sampleRate, 8000.0, 192000.0);
    const double bpm = std::clamp(req.bpm, 20.0, 400.0);
    const double holdSec = req.audition.bars * req.barQuarters * 60.0 / bpm;
    // Bound the temporary stereo buffer even for pathological host meters.
    if (!(holdSec > 0. && holdSec <= 120.))
        return {};
    const int releaseFrame = std::max(1, static_cast<int>(std::llround(holdSec * sr)));

    Engine engine;
    engine.prepare(sr, 256);
    engine.setImage(req.image.get());
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setOversamplingOverride(req.oversampling);

    const auto vMode = static_cast<VoiceMode>(req.params.choice(ParamId::voiceMode));
    const auto gMode = static_cast<GlideMode>(req.params.choice(ParamId::glideMode));
    engine.setVoicing(vMode, gMode);
    engine.setTouchPlayState(true, req.audition.note, req.audition.chord);
    std::vector<float> interleaved;
    interleaved.reserve(static_cast<std::size_t>(releaseFrame) * 2u);
    int totalFrames = releaseFrame;
    std::array<float, 256> bufL{}, bufR{};
    const Expression expr{};
    bool released = false;
    const double beatsPerSample = (bpm / 60.0) / sr;

    for (int pos = 0; !released || pos < totalFrames;) {
        if (cancel.requested())
            return {};
        if (!released && pos >= releaseFrame) {
            released = true;
            engine.setTouchPlayState(false, req.audition.note, req.audition.chord);
            // The first bar establishes tempo. Bound memory for long feedback and fade the file edge.
            const double tail = std::clamp(engine.tailSeconds(req.params, req.routes) + .10, .30, 30.);
            totalFrames += static_cast<int>(std::ceil(tail * sr));
            interleaved.reserve(static_cast<std::size_t>(totalFrames) * 2u);
        }
        const int n = std::min(256, (released ? totalFrames : releaseFrame) - pos);
        Transport tr{bpm, static_cast<double>(pos) * beatsPerSample, true, req.barQuarters};
        engine.process(req.params, tr, expr, bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; ++i) {
            const int left = totalFrames - pos - i - 1;
            const float fade =
                released ? std::clamp(static_cast<float>(left) / static_cast<float>(.025 * sr), 0.f, 1.f) : 1.f;
            interleaved.push_back(bufL[static_cast<std::size_t>(i)] * fade);
            interleaved.push_back(bufR[static_cast<std::size_t>(i)] * fade);
        }
        pos += n;
    }
    return interleaved;
}

} // namespace so
