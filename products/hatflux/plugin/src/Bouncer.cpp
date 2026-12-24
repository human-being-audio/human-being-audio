// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <hba/host/stereo_bounce.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ss {

Bouncer::Bouncer() : worker_("HatfluxWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto target = hba::host::exportFile("Hatflux", presetName, ".wav");
    if (target == juce::File{})
        return false;
    return worker_.start(req, target, hba::host::StereoBounce::rate(req.sampleRate));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    return renderBounce(req, [&cancel] { return cancel.requested(); });
}

std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled) {
    const hba::host::StereoBounce wav(req.sampleRate, req.bpm);
    const auto gm = static_cast<GrooveMode>(req.params.choice(ParamId::grooveMode));

    Engine engine;
    engine.prepare(wav.sampleRate, wav.blockSize);
    engine.setModRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setGroove(req.groove);
    engine.setOversamplingOverride(req.oversampling);
    Expression expression;
    expression.modWheel = req.wheel;
    engine.syncParams(req.params);
    engine.setModWheel(req.wheel);

    const bool isLoop = (gm != GrooveMode::off);
    constexpr double kLoopBeats = 8.0;
    const int totalFrames =
        isLoop ? wav.framesForBeats(kLoopBeats)
               : static_cast<int>(std::llround(
                     std::min(engine.tailSeconds(req.params, req.routes), kBounceMaxTailSeconds) * wav.sampleRate));

    if (isLoop) {
        engine.noteOn(42, 0.90f, 1);
    } else {
        const float clutch = req.params[ParamId::clutchOpen];
        const int hitNote = (clutch >= kGrooveOpenHat) ? 46 : 42;
        engine.noteOn(hitNote, 0.94f, 1);
    }

    auto audio = wav.render(totalFrames, cancelled, [&](const hba::host::BounceBlock& block) {
        Transport tr{wav.bpm, block.ppq, true};
        if (isLoop)
            tr.loopStart = tr.loopEnd = kLoopBeats; // the file ends there, so nothing after it plays early
        engine.process(req.params, tr, expression, block.left, block.right, block.frames);
    });
    wav.fadeOut(audio, kBounceEndFadeSeconds);
    return audio;
}

} // namespace ss
