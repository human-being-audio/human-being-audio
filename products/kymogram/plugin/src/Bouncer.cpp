// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <hba/host/stereo_bounce.h>

#include <algorithm>
#include <vector>

namespace vn {

Bouncer::Bouncer() : worker_("KymogramWavBounce", &Bouncer::renderAudio) {}

bool Bouncer::start(const BounceRequest& req, const std::string& presetName) {
    const auto target = hba::host::exportFile("Kymogram", juce::String(presetName), ".wav");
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
    engine.setUserSample(req.userSample, 1);

    const auto vMode = static_cast<VoiceMode>(req.params.choice(ParamId::voiceMode));
    engine.setNonRealtime(true);
    engine.setNoteParams(req.params);
    // Slice mode plays its slices in turn, an eighth apart; otherwise a chord (or one note in mono).
    const bool slicing = static_cast<PlayMode>(req.params.choice(ParamId::playMode)) == PlayMode::slice;
    const bool oneShot =
        slicing && static_cast<SliceTrigger>(req.params.choice(ParamId::sliceTrigger)) == SliceTrigger::oneShot;
    const int eighth = wav.framesForBeats(.5);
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

    return wav.renderHeld(
        releaseFrame, kBounceMaxHitSeconds, {kBounceMaxTailSeconds, kBounceEndFadeSeconds, kBounceCutFadeSeconds},
        cancelled,
        [&](hba::host::BounceBlock& block) {
            if (slicing && block.start < releaseFrame) {
                if (block.start == nextSlice * eighth) {
                    const int key = kSliceBaseNote + nextSlice;
                    if (nextSlice > 0)
                        engine.noteOff(key - 1);
                    engine.noteOn(key, 0.88f);
                    ++nextSlice;
                }
                block.frames = std::min(block.frames, nextSlice * eighth - block.start);
            }
            const Transport tr{wav.bpm, block.ppq, true};
            engine.process(req.params, tr, expression, block.left, block.right, block.frames);
        },
        [&] {
            // All Notes Off would stop a One Shot slice, which its own key does not.
            if (slicing)
                engine.noteOff(kSliceBaseNote + nextSlice - 1);
            else
                engine.allNotesOff();
            // The file waits for the slices themselves, so its tail leaves out how long they might last.
            auto afterSlices = req.params;
            afterSlices[ParamId::sliceTrigger] = static_cast<float>(SliceTrigger::gate);
            return engine.tailSeconds(afterSlices, req.routes);
        },
        [&] { return oneShot && engine.telemetry().activeVoices > 0; });
}

} // namespace vn
