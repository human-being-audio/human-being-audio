// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <hba/host/stereo_bounce.h>

#include <vector>

namespace hl {

Bouncer::Bouncer() : worker_("NitrideWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto target = hba::host::exportFile("Nitride", juce::String(presetName), ".wav");
    if (target == juce::File{})
        return false;
    return worker_.start(req, target, hba::host::StereoBounce::rate(req.sampleRate));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    return renderBounce(req, [&cancel] { return cancel.requested(); });
}

std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled) {
    const hba::host::StereoBounce wav(req.sampleRate, req.bpm);
    const int releaseFrame = wav.chordFrames();

    Engine engine;
    engine.prepare(wav.sampleRate, wav.blockSize);
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setOversamplingOverride(req.oversampling);
    Expression expression;
    expression.modWheel = req.wheel;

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

    return wav.renderHeld(
        releaseFrame, {kBounceMaxTailSeconds, kBounceEndFadeSeconds, kBounceCutFadeSeconds}, cancelled,
        [&](const hba::host::BounceBlock& block) {
            const Transport tr{wav.bpm, block.ppq, true};
            engine.process(req.params, tr, expression, block.left, block.right, block.frames);
        },
        [&] {
            engine.allNotesOff();
            return engine.tailSeconds(req.params, req.routes);
        });
}

} // namespace hl
