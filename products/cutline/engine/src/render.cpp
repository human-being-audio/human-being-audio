// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cl/render.h"

#include "cl/engine.h"
#include "cl/groove_state.h"
#include "cl/hits.h"
#include "cl/phrase.h"
#include "cl/smf.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numeric>

namespace cl {

int clipBars(const Params& params, const GrooveBank& bank) {
    const auto scene = static_cast<std::size_t>(std::clamp(params.choice(ParamId::scene), 0, kSceneCount - 1));
    const int bars = patternBars(bank.scenes[scene]);
    const bool drum = params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::drum);
    const int every = kFillEveryBars[static_cast<std::size_t>(std::clamp(params.choice(ParamId::fillEvery), 0, 4))];
    return drum && every > 0 ? std::lcm(bars, every) : bars;
}

double clipBeats(const Params& params, const GrooveBank& bank) {
    const double rate =
        kSeqRateMultipliers[static_cast<std::size_t>(std::clamp(params.choice(ParamId::seqRate), 0, 2))];
    return static_cast<double>(clipBars(params, bank)) * 4.0 / rate;
}

RenderRequest clipOf(const RenderRequest& request) {
    RenderRequest clip = request;
    clip.params[ParamId::keysMode] = static_cast<float>(KeysMode::off);
    if (request.params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::slicer) &&
        request.params.choice(ParamId::slicerStyle) == static_cast<int>(SlicerStyle::clipSlice))
        clip.held = {};
    return clip;
}

namespace {
// `frames` frames from the start of the timeline.
std::vector<float> renderFrames(const RenderRequest& request, std::int64_t frames) {
    constexpr int kBlock = 64;
    const double bpm = std::clamp(request.bpm, 20.0, 400.0);
    const double sr = request.sampleRate > 1000.0 ? request.sampleRate : 48000.0;
    auto engine = std::make_unique<Engine>();
    engine->prepare(sr, kBlock);
    engine->setMotionCurves(request.curves);
    engine->setRoutes(request.routes);
    engine->setGroove(GrooveState(request.bank));
    engine->inputControls(request.controls);
    for (int i = 0; i < request.held.count; ++i)
        engine->inputNoteOn(request.held.notes[static_cast<std::size_t>(i)],
                            request.held.velocities[static_cast<std::size_t>(i)]);
    Params params = request.params;
    params[ParamId::audition] = 1.0f;
    // An export plays the pattern: the notes held in are the slicer's chord, never the Keys.
    params[ParamId::keysMode] = static_cast<float>(KeysMode::off);
    std::vector<float> left(kBlock), right(kBlock);
    std::vector<float> out;
    out.reserve(static_cast<std::size_t>(std::max<std::int64_t>(0, frames)) * 2u);
    auto midi = std::make_unique<MidiEventBuffer>();
    const double beatsPerSample = bpm / 60.0 / sr;
    for (std::int64_t done = 0; done < frames; done += kBlock) {
        const int n = static_cast<int>(std::min<std::int64_t>(kBlock, frames - done));
        engine->process(params, Transport{bpm, static_cast<double>(done) * beatsPerSample, true}, *midi, left.data(),
                        right.data(), n);
        for (int i = 0; i < n; ++i) {
            out.push_back(left[static_cast<std::size_t>(i)]);
            out.push_back(right[static_cast<std::size_t>(i)]);
        }
    }
    return out;
}

std::int64_t framesOf(const RenderRequest& request, double beats) {
    const double bpm = std::clamp(request.bpm, 20.0, 400.0);
    const double sr = request.sampleRate > 1000.0 ? request.sampleRate : 48000.0;
    return std::llround(std::max(0.0, beats) * 60.0 / bpm * sr);
}
} // namespace

std::vector<float> renderAudio(const RenderRequest& request, double beats) {
    return renderFrames(request, framesOf(request, beats));
}

std::vector<float> renderLoop(const RenderRequest& request) {
    if (clipIsEmpty(request, ClipFile::wav))
        return {};
    const std::int64_t frames = framesOf(request, clipBeats(request.params, request.bank));
    std::vector<float> twice = renderFrames(clipOf(request), frames * 2);
    return {twice.end() - static_cast<std::ptrdiff_t>(frames * 2), twice.end()};
}

} // namespace cl
