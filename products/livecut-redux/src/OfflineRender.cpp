// SPDX-License-Identifier: GPL-3.0-or-later
#include "OfflineRender.h"

#include "OutputMixer.h"
#include "engine/Cutter.h"
#include "engine/EngineSettings.h"
#include "engine/ModulationRuntime.h"
#include "engine/OnsetDetector.h"
#include "engine/PhrasePads.h"

#include <hba/core/hash.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>

namespace livecut {

namespace {
struct OpenSource final : engine::Cutter::SourceContext {
    std::optional<engine::Cutter::TransportBounds>
    sourceBoundsAt(std::int64_t at) const noexcept HBA_NONBLOCKING override {
        if (at < 0)
            return std::nullopt;
        return engine::Cutter::TransportBounds{1, 0, std::nullopt};
    }
};

// The pads in the cutter's place, as LivecutAudioProcessor's beforeEffects and processOutput put them there.
struct PadsOutput final : engine::Cutter::Observer {
    explicit PadsOutput(engine::PhrasePads& source) : pads(source) {}
    void discontinuity(int) noexcept HBA_NONBLOCKING override {}
    void phraseCompleted(int) noexcept HBA_NONBLOCKING override {}
    void phraseStarted(int, bool) noexcept HBA_NONBLOCKING override {}
    void beforeEffects(float& left, float& right) noexcept HBA_NONBLOCKING override {
        if (pads.enabled()) {
            left = pads.wet.left;
            right = pads.wet.right;
        }
    }
    void processOutput(int, float dryLeft, float dryRight, float& left,
                       float& right) noexcept HBA_NONBLOCKING override {
        if (pads.enabled()) {
            left = dryLeft + pads.mix * (left - dryLeft);
            right = dryRight + pads.mix * (right - dryRight);
        }
        pads.joinOutput(left, right);
    }
    engine::PhrasePads& pads;
};
} // namespace

OfflineAudio syntheticBreak(double sampleRate, double bpm, int bars) {
    constexpr double pi = std::numbers::pi;
    const auto beatFrames = 60.0 / bpm * sampleRate;
    const auto frames = static_cast<std::size_t>(std::llround(4.0 * bars * beatFrames));
    OfflineAudio out;
    out.left.assign(frames, 0.0f);
    out.right.assign(frames, 0.0f);
    std::uint32_t state = 0x51a7c3d1u;
    const auto noise = [&state] {
        state = state * 1664525u + 1013904223u;
        return static_cast<double>(static_cast<std::int32_t>(state)) / 2147483648.0;
    };
    const auto add = [&](double beat, double seconds, double pan, auto voice) {
        const auto start = static_cast<std::size_t>(std::llround(beat * beatFrames));
        const auto length = static_cast<std::size_t>(seconds * sampleRate);
        for (std::size_t i = 0; i < length && start + i < frames; ++i) {
            const auto v = voice(static_cast<double>(i) / sampleRate);
            out.left[start + i] += static_cast<float>(v * (1.0 - pan));
            out.right[start + i] += static_cast<float>(v * (1.0 + pan));
        }
    };
    for (int bar = 0; bar < bars; ++bar) {
        const auto b = 4.0 * bar;
        for (const auto beat : {0.0, 1.5, 2.25})
            add(b + beat, 0.5, 0.0, [](double t) {
                return 0.8 * std::exp(-t / 0.16) * std::sin(2 * pi * (48.0 * t + 3.0 * (1 - std::exp(-t / 0.03))));
            });
        for (const auto beat : {1.0, 3.0, 3.75})
            add(b + beat, 0.35, 0.1, [&noise, beat](double t) {
                const auto level = beat > 3.5 ? 0.45 : 1.0; // the last a ghost
                return level *
                       (0.4 * std::exp(-t / 0.09) * noise() + 0.3 * std::exp(-t / 0.05) * std::sin(2 * pi * 190 * t));
            });
        for (int k = 0; k < 8; ++k)
            add(b + 0.5 * k, 0.08, -0.3, [&noise](double t) { return 0.16 * std::exp(-t / 0.02) * noise(); });
    }
    return out;
}

OfflineAudio renderPresetOffline(const lc::PresetData& preset, double sampleRate, double bpm, int bars) {
    auto input = syntheticBreak(sampleRate, bpm, bars);
    auto params = preset.params;
    params.set(lc::ParamId::play, static_cast<float>(lc::Play::always));
    params.set(lc::ParamId::mode, 0.0f); // Live: no look-ahead
    params.set(lc::ParamId::spectral, 0.0f);

    auto cutter = std::make_unique<engine::Cutter>();
    cutter->prepare(sampleRate);
    auto detector = std::make_unique<engine::OnsetDetector>();
    detector->prepare(sampleRate, 8192, 3.0);
    OpenSource source;
    cutter->setTransformSource(*detector, source);
    auto runtime = std::make_unique<engine::ModulationRuntime>();
    runtime->prepare(sampleRate);
    runtime->setParams(params);
    runtime->setRoutes(preset.routes);
    runtime->setCurves(preset.curves);
    cutter->setBlockSettingsSource(runtime.get());
    const auto pads = std::make_unique<engine::PhrasePads>();
    pads->prepare(sampleRate);
    PadsOutput padsOutput{*pads};
    const auto initial = engine::settingsFrom(params);
    OutputMixer mixer;
    mixer.prepare(sampleRate, initial.wet, initial.outputTrimDb, initial.subAnchorHz, initial.limiter);

    constexpr int kBlock = 512;
    const auto frames = static_cast<std::int64_t>(input.left.size());
    const engine::Timing timing{bpm, 4.0};
    const auto beatsPerFrame = bpm / 60.0 / sampleRate;
    OfflineAudio out;
    out.left.resize(input.left.size());
    out.right.resize(input.right.size());
    for (std::int64_t at = 0; at < frames; at += kBlock) {
        const auto count = static_cast<int>(std::min<std::int64_t>(kBlock, frames - at));
        const auto ppq = static_cast<double>(at) * beatsPerFrame;
        const auto bar = static_cast<std::int64_t>(std::floor(ppq / 4.0));
        const engine::Position position{bar, ppq - 4.0 * static_cast<double>(bar)};
        runtime->beginBlock({ppq, position, timing, at}, *cutter);
        pads->configure(runtime->played());
        const auto& settings = runtime->settings();
        engine::apply(*cutter, settings);
        mixer.setTargets(settings.wet, settings.outputTrimDb, settings.subAnchorHz, settings.limiter);
        cutter->beginRenderContext(timing, position, at, 0, &padsOutput);
        for (int i = 0; i < count; ++i) {
            const auto frame = at + i;
            const auto n = static_cast<std::size_t>(frame);
            const auto dryLeft = input.left[n], dryRight = input.right[n];
            detector->process(frame, dryLeft, dryRight);
            cutter->ingestInputFrame(frame, {dryLeft, dryRight});
            auto left = dryLeft, right = dryRight;
            pads->render(*cutter, {dryLeft, dryRight}, frame, cutter->renderPosition().beatsIntoBar, beatsPerFrame,
                         timing.beatsPerBar, {});
            cutter->renderOne(frame, left, right, i, &padsOutput);
            mixer.process(dryLeft, dryRight, left, right);
            out.left[n] = left;
            out.right[n] = right;
        }
        cutter->endRenderContext(count, &padsOutput);
    }
    return out;
}

std::uint64_t presetKey(const lc::PresetData& preset) {
    hba::core::Fnv1a h;
    const auto mix = [&h](const void* data, std::size_t size) { h.bytes(data, size); };
    mix(preset.params.values.data(), sizeof(float) * preset.params.values.size());
    const auto mixPoint = [&mix](const auto& pt) {
        const auto segment = static_cast<int>(pt.segment);
        mix(&pt.x, sizeof pt.x);
        mix(&pt.y, sizeof pt.y);
        mix(&pt.tension, sizeof pt.tension);
        mix(&segment, sizeof segment);
    };
    for (const auto& r : preset.routes) {
        const auto src = static_cast<int>(r.source), dest = static_cast<int>(r.dest), via = static_cast<int>(r.via);
        mix(&src, sizeof src);
        mix(&dest, sizeof dest);
        mix(&via, sizeof via);
        mix(&r.amount, sizeof r.amount);
        mix(&r.map.count, sizeof r.map.count);
        for (int i = 0; i < std::clamp(r.map.count, 0, hba::dsp::kMaxMapPoints); ++i)
            mixPoint(r.map.points[static_cast<std::size_t>(i)]);
    }
    for (const auto& c : preset.curves) {
        mix(&c.count, sizeof c.count);
        for (int i = 0; i < std::clamp(c.count, 0, hba::dsp::kMaxCurvePoints); ++i)
            mixPoint(c.points[static_cast<std::size_t>(i)]);
    }
    return h.value();
}

} // namespace livecut
