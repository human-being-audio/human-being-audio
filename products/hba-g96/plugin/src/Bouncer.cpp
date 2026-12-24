// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <hba/host/stereo_bounce.h>

#include <algorithm>
#include <vector>

namespace ts {

Bouncer::Bouncer() : worker_("HBAG96WavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto target = hba::host::exportFile("HBA-G96", juce::String(presetName), ".wav");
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
    engine.setTuning(req.tuning);
    engine.setOversamplingOverride(req.oversampling);
    Expression expression;
    expression.modWheel = req.wheel;
    if (req.userTerrain != nullptr && req.userTerrain->valid()) {
        engine.writableUserTerrain() = *req.userTerrain;
        engine.publishUserTerrain();
    }
    const double tailSec = engine.tailSeconds(req.params, req.routes);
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

    return wav.renderHeld(
        releaseFrame, {kBounceMaxTailSeconds, kBounceEndFadeSeconds, kBounceCutFadeSeconds}, cancelled,
        [&](const hba::host::BounceBlock& block) {
            const Transport tr{wav.bpm, block.ppq, true};
            engine.process(req.params, tr, expression, block.left, block.right, block.frames);
        },
        [&] {
            engine.allNotesOff();
            return tailSec;
        });
}

} // namespace ts
