// SPDX-License-Identifier: GPL-3.0-or-later
// Livecut Redux's clips: factory presets cut by the engine the plug-in plays (the Cutter, with the modulation
// runtime answering each block of cuts at its own place in the phrase, and the output stage) over the showcase's
// synthetic breaks, the host's transport running from a bar before the clip. What moves across a clip is what a
// performer reaches for: a preset's macros, Cut in Play: Held, the next preset.
#include "showcase_common.h"

#include "engine/Cutter.h"
#include "engine/EngineSettings.h"
#include "engine/ModulationRuntime.h"
#include "engine/OnsetDetector.h"
#include "engine/PadGate.h"

#include <hba/dsp/crossover.h>
#include <hba/dsp/limiter.h>
#include <lc/preset.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace hba::showcase {

// ============================================================================
// 1. LIVECUT REDUX (6 clips)
// ============================================================================
namespace {

using livecut::engine::Settings;

// The factory presets, in the repository this file is built from (renderLivecutClips is given no repository root).
fs::path livecutPresetDir() {
    return fs::path(__FILE__).parent_path().parent_path().parent_path() / "products" / "livecut-redux" / "presets";
}

lc::PresetData loadLivecutPreset(const std::string& file) {
    const auto path = livecutPresetDir() / file;
    std::string error;
    auto preset = lc::parsePresetJson(readTextFile(path), &error);
    if (!preset)
        throw std::runtime_error("Bad Livecut Redux preset " + path.string() + ": " + error);
    // Live mode: Studio's look-ahead and the spectral engine run in the processor, not here.
    preset->params.set(lc::ParamId::mode, 0.0f);
    preset->params.set(lc::ParamId::spectral, 0.0f);
    return *preset;
}

void setMacro(lc::Params& params, int macro, double value) {
    params.set(lc::macroParam(macro - 1), static_cast<float>(std::clamp(value, 0.0, 1.0)));
}

struct OpenSource final : livecut::engine::Cutter::SourceContext {
    std::optional<livecut::engine::Cutter::TransportBounds>
    sourceBoundsAt(std::int64_t at) const noexcept HBA_NONBLOCKING override {
        if (at < 0)
            return std::nullopt;
        return livecut::engine::Cutter::TransportBounds{1u, 0, std::nullopt};
    }
};

// A linear ramp to a new target over a fixed time, as the processor smooths its mix and trim.
struct Ramp {
    double value = 0.0, target = 0.0, step = 0.0;
    int left = 0, length = 1;

    void jump(double v) {
        value = target = v;
        left = 0;
    }
    void to(double v) {
        if (std::abs(v - target) < 1.0e-12)
            return;
        target = v;
        left = length;
        step = (target - value) / static_cast<double>(length);
    }
    double next() {
        if (left > 0) {
            --left;
            value = left == 0 ? target : value + step;
        }
        return value;
    }
};

// The processor's output stage (OutputMixer) without JUCE: Sub Anchor (below an LR4 split the dry input's low end
// in mono, the cuts above it), the wet/dry mix and the output trim ramped over 20 ms, and the sample-peak safety
// limiter (the identity to -1.1 dBFS, then a C2-smooth linked shoulder under -0.13 dBFS).
class OutputStage {
  public:
    void prepare(const Settings& s) {
        mix.length = gain.length = static_cast<int>(std::lround(0.02 * kSr));
        anchor.length = static_cast<int>(std::lround(0.01 * kSr));
        mix.jump(s.wet);
        gain.jump(std::pow(10.0, s.outputTrimDb / 20.0));
        anchor.jump(anchorOn(s) ? 1.0 : 0.0);
        setTargets(s);
    }

    void setTargets(const Settings& s) {
        mix.to(s.wet);
        gain.to(std::pow(10.0, s.outputTrimDb / 20.0));
        limiter = s.limiter;
        anchor.to(anchorOn(s) ? 1.0 : 0.0);
        if (anchorOn(s)) {
            const auto hz = std::clamp(static_cast<double>(s.subAnchorHz), livecut::engine::kSubAnchorOnHz,
                                       livecut::engine::kSubAnchorMaxHz);
            if (std::abs(hz - anchorHz) > 0.05) {
                anchorHz = hz;
                split = hba::dsp::butterworth(hz, kSr);
            }
        }
    }

    void process(float dryLeft, float dryRight, float& left, float& right) {
        const auto wet = mix.next();
        const auto trim = gain.next();
        const auto sub = anchor.next();
        double l = left, r = right;
        if (sub > 0.0 && anchorHz > 0.0) {
            double dryLowL = 0.0, dryHighL = 0.0, dryLowR = 0.0, dryHighR = 0.0;
            double wetLowL = 0.0, wetHighL = 0.0, wetLowR = 0.0, wetHighR = 0.0;
            drySplit[0].process(split, dryLeft, dryLowL, dryHighL);
            drySplit[1].process(split, dryRight, dryLowR, dryHighR);
            wetSplit[0].process(split, l, wetLowL, wetHighL);
            wetSplit[1].process(split, r, wetLowR, wetHighR);
            const auto mono = 0.5 * (dryLowL + dryLowR);
            l += sub * (mono + wetHighL - l);
            r += sub * (mono + wetHighR - r);
        }
        l = dryLeft + wet * (l - dryLeft);
        r = dryRight + wet * (r - dryRight);
        l *= trim;
        r *= trim;
        if (limiter)
            hba::dsp::softClipLinked(l, r, livecut::engine::kLimiterKnee, livecut::engine::kLimiterCeiling);
        left = static_cast<float>(l);
        right = static_cast<float>(r);
    }

  private:
    static bool anchorOn(const Settings& s) {
        return static_cast<double>(s.subAnchorHz) >= livecut::engine::kSubAnchorOnHz;
    }

    Ramp mix, gain, anchor;
    bool limiter = false;
    double anchorHz = 0.0;
    hba::dsp::SvfCoefs split{};
    hba::dsp::Lr4Split drySplit[2]{}, wetSplit[2]{};
};

struct LivecutClip {
    std::string id, title, tag, key, note;
    BreakPattern pattern;
    std::string preset;
    // Before each processing block: the playing preset's parameters (`next`: nextPreset's), moved. `bars` is the
    // block's start in bars from the clip's first (negative in the bar before it).
    std::function<void(lc::Params&, double bars, bool next)> automate;
    // Loaded in the processing block that holds `handoffBar`'s line, so its procedure and grid land on that line.
    std::string nextPreset = {};
    double handoffBar = 0.0;
};

constexpr int kClipBars = 4;
constexpr int kPreRollBars = 1; // the transport runs a bar before the clip, so the first cuts have a bar to replay

std::vector<float> renderLivecutClip(const LivecutClip& clip) {
    using namespace livecut::engine;
    const auto first = loadLivecutPreset(clip.preset);
    const auto next = clip.nextPreset.empty() ? first : loadLivecutPreset(clip.nextPreset);
    const auto stem = renderBreakStem(clip.pattern, kClipBars + kPreRollBars);
    const auto bpm = clip.pattern.bpm;
    const Timing timing{bpm, 4.0};
    const auto beatsPerFrame = bpm / 60.0 / kSr;
    const auto framesPerBar = 4.0 / beatsPerFrame;
    const auto preRoll = static_cast<std::int64_t>(std::llround(kPreRollBars * framesPerBar));
    const auto total = static_cast<std::int64_t>(stem.size() / 2u);
    const auto handoff = preRoll + static_cast<std::int64_t>(std::llround(clip.handoffBar * framesPerBar));

    auto cutter = std::make_unique<Cutter>();
    cutter->prepare(kSr);
    auto detector = std::make_unique<OnsetDetector>();
    detector->prepare(kSr, 8192, 3.0);
    OpenSource source;
    cutter->setTransformSource(*detector, source);
    auto runtime = std::make_unique<ModulationRuntime>();
    runtime->prepare(kSr);
    cutter->setBlockSettingsSource(runtime.get());
    PadGate gate;
    gate.prepare(kSr);
    OutputStage output;

    const lc::PresetData* playing = nullptr;
    auto gateGain = 1.0f;
    std::vector<float> out;
    out.reserve(static_cast<std::size_t>(total - preRoll) * 2u);
    for (std::int64_t at = 0; at < total; at += kBlock) {
        const auto count = static_cast<int>(std::min<std::int64_t>(kBlock, total - at));
        const auto ppq = static_cast<double>(at) * beatsPerFrame;
        const auto bar = static_cast<std::int64_t>(std::floor(ppq / timing.beatsPerBar));
        const Position position{bar, ppq - static_cast<double>(bar) * timing.beatsPerBar};
        const auto clipBars = static_cast<double>(at - preRoll) / framesPerBar;

        const auto handedOff = !clip.nextPreset.empty() && at + count > handoff;
        const auto& preset = handedOff ? next : first;
        auto params = preset.params;
        if (clip.automate)
            clip.automate(params, clipBars, handedOff);
        if (&preset != playing) {
            runtime->setRoutes(preset.routes);
            runtime->setCurves(preset.curves);
        }
        runtime->setParams(params);
        runtime->beginBlock({ppq, position, timing, at}, *cutter);
        const auto& settings = runtime->settings();
        apply(*cutter, settings);
        const auto held = settings.play == lc::Play::held;
        if (playing == nullptr) {
            output.prepare(settings);
            // Held starts closed: the input plays until Cut is held.
            gate.reset();
            gateGain = held ? 0.0f : 1.0f;
            cutter->setIdle(held);
        } else
            output.setTargets(settings);
        playing = &preset;
        if (!held) {
            cutter->setIdle(false);
            gateGain = 1.0f;
        }

        cutter->beginRenderContext(timing, position, at, 0, nullptr);
        for (int i = 0; i < count; ++i) {
            const auto frame = at + i;
            const auto n = static_cast<std::size_t>(frame) * 2u;
            const auto dryLeft = stem[n], dryRight = stem[n + 1u];
            detector->process(frame, dryLeft, dryRight);
            cutter->ingestInputFrame(frame, {dryLeft, dryRight});
            if (held) {
                // Cut held (the stage, a MIDI note or the host parameter): cuts from the next unit, and a release
                // lets the cuts run on to the next beat or bar, then fades to the input.
                const auto step =
                    gate.process({false, settings.held, settings.latch, PadProgram::cut, settings.quantize},
                                 cutter->renderPosition().beatsIntoBar, beatsPerFrame);
                cutter->setIdle(step.idle);
                gateGain = step.gain;
            }
            auto left = dryLeft, right = dryRight;
            cutter->renderOne(frame, left, right, i, nullptr);
            left = dryLeft + gateGain * (left - dryLeft);
            right = dryRight + gateGain * (right - dryRight);
            output.process(dryLeft, dryRight, left, right);
            if (frame >= preRoll) {
                out.push_back(left);
                out.push_back(right);
            }
        }
        cutter->endRenderContext(count, nullptr);
        if (cutter->error() != Cutter::Error::none)
            throw std::runtime_error("Livecut Redux clip " + clip.id + ": the Cutter stopped with an error");
    }
    return out;
}

} // namespace

void renderLivecutClips(const fs::path& outDir) {
    const std::vector<LivecutClip> clips = {
        {
            "01-jungle-amen-chop",
            "Jungle Amen Chopper",
            "Breakbeat",
            "F min",
            "Amen 172 Chopper: CutProc11 re-edits an Amen break live, the Chop macro rising over four bars as plain "
            "slices give way to repeats and a stutter roll",
            amenBreak(172.0),
            "jungle-amen-chopper.json",
            [](lc::Params& p, double bars, bool) { setMacro(p, 1, bars / 4.0); },
        },
        {
            "02-rush-drop-roll",
            "Rush Drop Fill",
            "DnB Fill",
            "F min",
            "Rush Drop, Play: Held: the groove plays clean until Cut is held on bars 2 and 4, and Rush rolls into "
            "each bar line; Push rises, so the second roll rushes and climbs further",
            stepperBreak(172.0),
            "pad-rush-drop.json",
            [](lc::Params& p, double bars, bool) {
                const auto cut = (bars >= 0.98 && bars < 1.9) || (bars >= 2.98 && bars < 3.9);
                p.set(lc::ParamId::play, static_cast<float>(lc::Play::held));
                p.set(lc::ParamId::held, cut ? 1.0f : 0.0f);
                setMacro(p, 1, 0.25 + 0.75 * bars / 4.0);
            },
        },
        {
            "03-triplet-bounce",
            "Triplet Bounce",
            "Halftime",
            "F min",
            "Bounce Climb: triplet bounces against the beat, each phrase closing on a ratchet that climbs in "
            "semitones; the Ratchet macro shortens the phrases and lifts the climb to an octave",
            halftimeBreak(140.0),
            "pad-bounce-climb.json",
            [](lc::Params& p, double bars, bool) { setMacro(p, 2, bars / 4.0); },
        },
        {
            "04-tape-brake-dub",
            "Tape Brake & Catch-Up",
            "Tape FX",
            "F min",
            "Tape Stop: the Tape reader brakes a dub breakbeat to a halt on the grid and spins it back up into the "
            "next hit, the Stops macro bringing the stops closer bar by bar",
            stepperBreak(168.0),
            "pad-tape-stop.json",
            [](lc::Params& p, double bars, bool) { setMacro(p, 2, std::floor(std::max(bars, 0.0)) / 3.0); },
        },
        {
            "05-filter-sing-roll",
            "Tuned Filter Sing",
            "Resonant",
            "F min",
            "Filter Sing: the slice filter's Sweep rings each roll out on a tuned tail, the Open macro sweeping the "
            "cutoff up over four bars while Ring raises resonance and tail",
            amenBreak(172.0),
            "pad-filter-sing.json",
            [](lc::Params& p, double bars, bool) {
                setMacro(p, 1, 0.75 * bars / 4.0);
                setMacro(p, 2, (bars - 1.0) / 3.0);
            },
        },
        {
            "06-loop-fold-glitch",
            "Loop Fold & Glitch",
            "IDM / Glitch",
            "F min",
            "Loop Fold repeats half a bar of the break and folds it into ever shorter loops of its first hit, twice; "
            "then Glitch Stutter, Rate up, takes the last bar: SQPusher on 32nds through the crusher",
            halftimeBreak(156.0),
            "pad-loop-fold.json",
            [](lc::Params& p, double bars, bool glitch) {
                if (glitch)
                    setMacro(p, 1, 0.5 + 0.5 * (bars - 3.0));
            },
            "pad-glitch-stutter.json",
            3.0,
        },
    };

    for (const auto& clip : clips)
        emitClip(outDir, "livecut-redux", clip.id, clip.title, clip.tag, clip.pattern.bpm, clip.key, clip.note,
                 renderLivecutClip(clip), -12.8);
}

} // namespace hba::showcase
