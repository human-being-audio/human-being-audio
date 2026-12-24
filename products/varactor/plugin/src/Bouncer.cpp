// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <hba/host/stereo_bounce.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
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

std::vector<std::uint8_t> sequenceMidi(const BounceRequest& req, const std::function<bool()>& cancelled) {
    // Nobody hears this pass: at its lowest rate the engine is six times as quick, and still moves every millisecond.
    constexpr int kBlock = 8;
    constexpr double kSampleRate = 8000.0;
    Params p = req.params;
    const int pitchLen = std::clamp(static_cast<int>(std::lround(p[ParamId::seqPitchLen])), 1, kSeqMaxSteps);
    const int lockLen = std::clamp(static_cast<int>(std::lround(p[ParamId::seqLockLen])), 1, kSeqMaxSteps);
    const int transpose = std::clamp(static_cast<int>(std::lround(p[ParamId::seqTranspose])), -24, 24);
    const int rate = p.choice(ParamId::seqRate);
    const double bpm = std::clamp(req.bpm, kMinBpm, kMaxBpm);
    const double blockBeats = kBlock / kSampleRate * bpm / 60.0;

    const auto timingOf = [](const Params& played) {
        return SeqTiming{static_cast<double>(played[ParamId::seqGate]), static_cast<double>(played[ParamId::seqSwing])};
    };
    std::vector<SeqTiming> timing{timingOf(p)};
    const bool moved = std::ranges::any_of(req.routes, [](const ModRoute& route) {
        return route.active() &&
               (route.dest == *Matrix::destFor(ParamId::seqGate) || route.dest == *Matrix::destFor(ParamId::seqSwing));
    });
    if (moved) {
        // A Motion lane, a step's locks or the vactrol can move them, so the engine plays the pattern once.
        p[ParamId::seqMode] = static_cast<float>(SeqMode::seq);
        Engine engine;
        engine.prepare(kSampleRate, kBlock);
        engine.setRoutes(req.routes);
        engine.setModCurves(req.curves);
        engine.setSequence(req.sequence);
        engine.setOversamplingOverride(1);
        Expression expression;
        expression.modWheel = req.wheel;
        engine.syncParams(p);
        engine.noteOn(48, 0.92f);
        const double beats =
            seqMidiSteps(pitchLen, lockLen) * kSeqRateQuarters[static_cast<std::size_t>(std::clamp(rate, 0, 7))];
        std::array<float, kBlock> left{}, right{};
        timing.clear();
        for (double ppq = 0.0; ppq < beats; ppq = static_cast<double>(timing.size() - 1) * blockBeats) {
            if (cancelled())
                return {};
            engine.process(p, {bpm, ppq, true}, expression, left.data(), right.data(), kBlock);
            // The sequencer reads each control step's modulation in the next one.
            const auto next = timingOf(engine.telemetry().modulated);
            if (timing.empty())
                timing.push_back(next);
            timing.push_back(next);
        }
    }
    return buildSeqMidiBytes(req.sequence, pitchLen, transpose, rate, timing, blockBeats, bpm, lockLen);
}

} // namespace vr
