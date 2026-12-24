// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <hba/host/stereo_bounce.h>

#include <algorithm>
#include <vector>

namespace vr {

Bouncer::Bouncer() : worker_("VaractorWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto target = hba::host::exportFile("Varactor", juce::String(presetName), ".wav");
    if (target == juce::File{})
        return false;
    return worker_.start(req, target, hba::host::StereoBounce::rate(req.sampleRate));
}

std::vector<float> Bouncer::renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel) {
    return renderBounce(req, [&cancel] { return cancel.requested(); });
}

std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled) {
    const hba::host::StereoBounce wav(req.sampleRate, req.bpm);
    const auto sm = static_cast<SeqMode>(req.params.choice(ParamId::seqMode));
    const int releaseFrame = sm == SeqMode::off ? wav.chordFrames() : wav.framesForBeats(8.);

    Engine engine;
    engine.prepare(wav.sampleRate, wav.blockSize);
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setSequence(req.sequence);
    engine.setOversamplingOverride(req.oversampling);
    Expression expression;
    expression.modWheel = req.wheel;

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

    Params playParams = req.params;
    return wav.renderHeld(
        releaseFrame, {kBounceMaxTailSeconds, kBounceEndFadeSeconds, kBounceEndFadeSeconds}, cancelled,
        [&](const hba::host::BounceBlock& block) {
            const Transport tr{wav.bpm, block.ppq, block.start < releaseFrame};
            engine.process(playParams, tr, expression, block.left, block.right, block.frames);
        },
        [&] {
            playParams[ParamId::seqLatch] = 0.0f;
            engine.allNotesOff();
            return engine.tailSeconds(playParams, req.routes);
        });
}

} // namespace vr
