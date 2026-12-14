// SPDX-License-Identifier: AGPL-3.0-or-later
#include "dp/engine.h"
#include "instrument_filter.h"

#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <optional>

namespace dp {

namespace {
constexpr double kGainSmoothSec = 0.004;   // gains, the balance and the mix
constexpr double kFilterSmoothSec = 0.002; // a cutoff (in octaves), a resonance, a shape, a spread
constexpr double kOnFadeSec = 0.004;       // a filter coming into the circuit or going out of it
constexpr double kSwitchSec = 0.010;       // a new model or routing fades in over the old one
constexpr double kAsleep = 1.0e-5;         // -100 dB: a filter that is off and has faded this far stops running
constexpr int kMaxHeldNotes = 16;
constexpr double kActiveFloor = 1.0e-4; // -80 dBFS: below it the input is silence
constexpr double kActiveHoldSec = 0.3;

// The circuit's moving values at one sample, smoothed.
struct Frame {
    std::array<double, kFilterCount> cutoffHz{1000.0, 1000.0};
    std::array<double, kFilterCount> res{};
    std::array<double, kFilterCount> shape{0.5, 0.5};
    std::array<double, kFilterCount> spread{};
    std::array<double, kFilterCount> pre{1.0, 1.0};
    std::array<double, kFilterCount> post{1.0, 1.0};
    std::array<double, kFilterCount> on{1.0, 1.0};
    Lean lean{};
};

// What cannot be smoothed: a change of any of these fades a fresh path in over the old one.
struct Wiring {
    Routing routing = Routing::serial;
    std::array<FilterChoice, kFilterCount> model{};
    bool operator==(const Wiring&) const = default;
};

// One whole circuit at the oversampled rate: both filters in both channels, wired one way.
struct Path {
    Wiring wiring{};
    std::array<std::array<hba::dsp::Filter, 2>, kFilterCount> filter{};
    std::array<std::array<hba::dsp::FilterCoefs, 2>, kFilterCount> coefs{};
    std::array<std::array<InstrumentFilter, 2>, kFilterCount> instrument{};
    std::array<bool, kFilterCount> awake{true, true};

    void prepare(double rate) {
        for (auto& pair : filter)
            for (auto& f : pair)
                f.prepare(rate);
    }

    void resetFilter(std::size_t f) noexcept HBA_NONBLOCKING {
        for (auto& voice : instrument[f])
            voice.reset();
        // Different seeds: the ladders' noise floors are not the same in the two channels or the two filters.
        filter[f][0].reset(0x23456789u + static_cast<std::uint32_t>(f) * 0x9e3779b9u);
        filter[f][1].reset(0x6c8e9cf5u + static_cast<std::uint32_t>(f) * 0x85ebca6bu);
    }
    void reset() noexcept HBA_NONBLOCKING {
        for (std::size_t f = 0; f < kFilterCount; ++f)
            resetFilter(f);
        awake = {true, true};
    }

    // A filter that is off and faded out stops running; it starts again from rest.
    void wake(const Frame& k, const std::array<double, kFilterCount>& onTarget) noexcept HBA_NONBLOCKING {
        for (std::size_t f = 0; f < kFilterCount; ++f) {
            const bool wanted = onTarget[f] > 0.5 || k.on[f] > kAsleep;
            if (wanted && !awake[f])
                resetFilter(f);
            awake[f] = wanted;
        }
    }

    void setCoefs(const Frame& k, const hba::dsp::FilterRate& rate) noexcept HBA_NONBLOCKING {
        const bool shared = sharesChannels(wiring.routing);
        for (std::size_t f = 0; f < kFilterCount; ++f) {
            if (!awake[f])
                continue;
            if (const int id = wiring.model[f].instrument()) {
                for (std::size_t ch = 0; ch < 2; ++ch) {
                    if (!shared && ch != f)
                        continue;
                    const double hz = channelCutoff(k.cutoffHz[f], k.spread[f], wiring.routing, static_cast<int>(ch));
                    instrument[f][ch].set({id, hz, k.res[f], k.shape[f]}, rate.sampleRate);
                }
                continue;
            }
            const auto specFor = [&k, f, this](int channel) noexcept HBA_NONBLOCKING {
                return hba::dsp::FilterSpec{wiring.model[f].studio(),
                                            channelCutoff(k.cutoffHz[f], k.spread[f], wiring.routing, channel),
                                            k.res[f], k.shape[f], true};
            };
            if (!shared) { // each filter has one channel: Filter 1 the first, Filter 2 the second
                coefs[f][f].set(specFor(static_cast<int>(f)), rate);
                continue;
            }
            const hba::dsp::FilterSpec left = specFor(0), right = specFor(1);
            coefs[f][0].set(left, rate);
            if (right == left) {
                if (!(coefs[f][1].spec() == right) || coefs[f][1].hilbert != &rate.hilbert ||
                    coefs[f][1].sampleRate != rate.sampleRate)
                    coefs[f][1] = coefs[f][0];
            } else {
                coefs[f][1].set(right, rate);
            }
        }
    }

    double stage(std::size_t f, std::size_t channel, double x, const Frame& k, double side) noexcept HBA_NONBLOCKING {
        if (!awake[f])
            return x;
        const double input = driveShape(k.pre[f] * x);
        const double wet = wiring.model[f].instrument() ? instrument[f][channel].process(input)
                                                        : filter[f][channel].process(coefs[f][channel], input, side);
        return wet * k.post[f];
    }

    void process(const Frame& k, double xL, double xR, double& outL, double& outR) noexcept HBA_NONBLOCKING {
        const double in1 = k.on[0] * k.lean.first, in2 = k.on[1] * k.lean.second;
        switch (wiring.routing) {
        case Routing::serial: {
            const double feedL = serialFeed(xL, stage(0, 0, xL, k, -1.0), in1);
            const double feedR = serialFeed(xR, stage(0, 1, xR, k, 1.0), in1);
            outL = serialOut(feedL, stage(1, 0, feedL, k, -1.0), in2);
            outR = serialOut(feedR, stage(1, 1, feedR, k, 1.0), in2);
            return;
        }
        case Routing::parallel:
            outL = parallelOut(xL, stage(0, 0, xL, k, -1.0), stage(1, 0, xL, k, -1.0), in1, in2, k.on[0], k.on[1]);
            outR = parallelOut(xR, stage(0, 1, xR, k, 1.0), stage(1, 1, xR, k, 1.0), in1, in2, k.on[0], k.on[1]);
            return;
        case Routing::leftRight:
            outL = sideOut(xL, stage(0, 0, xL, k, -1.0), k.on[0], k.lean.first);
            outR = sideOut(xR, stage(1, 1, xR, k, 1.0), k.on[1], k.lean.second);
            return;
        case Routing::midSide:
            break;
        }
        const double mid = 0.5 * (xL + xR), side = 0.5 * (xL - xR);
        const double midOut = sideOut(mid, stage(0, 0, mid, k, 0.0), k.on[0], k.lean.first);
        const double sideOut_ = sideOut(side, stage(1, 1, side, k, 0.0), k.on[1], k.lean.second);
        outL = midOut + sideOut_;
        outR = midOut - sideOut_;
    }
};
} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int osFactor = 4;
    double osRate = 192000.0;
    double gainCoef = 0.01;
    double filterCoef = 0.02;
    double onCoef = 0.01;
    double switchStep = 0.002;
    hba::dsp::FilterRate filterRate = hba::dsp::FilterRate::make(osRate);

    // Matched HIIR up- and downsamplers for the circuit and for the dry signal, which takes the same trip so the
    // two stay in phase at any Mix.
    std::array<hba::dsp::Oversampler, 2> wetOs{};
    std::array<hba::dsp::Oversampler, 2> dryOs{};

    // The path that plays, and the one it replaced while that fades out.
    std::array<Path, 2> path{};
    std::size_t live = 0;
    double switchMix = 1.0;
    bool wired = false;

    hba::dsp::Limiter limiter{};

    struct FilterSmoothers {
        hba::dsp::Smoother octave{}, res{}, shape{}, spread{}, pre{}, post{}, on{};
        void reset() noexcept HBA_NONBLOCKING {
            for (auto* s : {&octave, &res, &shape, &spread, &pre, &post, &on})
                s->reset();
        }
    };
    std::array<FilterSmoothers, kFilterCount> smooth{};
    hba::dsp::Smoother leanFirst{}, leanSecond{}, mix{}, inputGain{}, outputGain{}, limitAmt{}, ceiling{},
        envSensGain{};

    double envState = 0.0;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();

    // Monophonic note stack: the last note held is the Key source.
    std::array<int, kMaxHeldNotes> noteStack{};
    int noteCount = 0;
    int activeNote = -1;
    double glideSt = 0.0; // the played note, glided, in semitones from middle C (0 before any note)
    float pitchBendSt = 0.0f;
    double modWheel = 0.0;
    double slide = 0.0;
    double pressure = 0.0;
    double freePpq = 0.0;
    std::uint64_t freeSamples = 0;
    std::uint64_t noteSamples = 0;
    double releaseNotePpq = -1.0; // the note time at which the last key was let go (-1 while held)
    double quartersPerSample = 172.0 / 60.0 / 48000.0;
    std::uint32_t noteSeed = 0;

    // The control tick's results, held until the next.
    ModSourceValues sources{};
    std::array<float, kModSlotCount> sends{};
    Params played = Params::defaults();
    Circuit target{};
    std::array<double, kFilterCount> targetOctave{};
    ModConfigs liveMods{};
    hba::dsp::LaneClock tickClock{};
    double envAtkCoef = 0.01, envRelCoef = 0.001;
    double targetEnvSensGain = 1.0, targetCeilingGain = 1.0;

    std::uint64_t sampleIndex = 0;
    std::uint64_t activeHold = 0;
    TelemetrySnapshot telemetry{};

    void prepare(double sr, int /*maxBlock*/, int factor) {
        sampleRate = std::max(sr, 22050.0);
        osFactor = (factor == 2 || factor == 4 || factor == 8) ? factor : 4;
        osRate = sampleRate * static_cast<double>(osFactor);
        gainCoef = hba::dsp::onePoleCoef(kGainSmoothSec, 1.0 / sampleRate);
        filterCoef = hba::dsp::onePoleCoef(kFilterSmoothSec, 1.0 / sampleRate);
        onCoef = hba::dsp::onePoleCoef(kOnFadeSec, 1.0 / sampleRate);
        switchStep = 1.0 / std::max(1.0, kSwitchSec * osRate);
        filterRate = hba::dsp::FilterRate::make(osRate);

        for (auto& os : wetOs)
            os.prepare(osFactor);
        for (auto& os : dryOs)
            os.prepare(osFactor);
        for (auto& p : path) {
            p.prepare(osRate);
            p.coefs = {};
        }
        limiter.prepare(sampleRate);
        reset();
    }

    // What the filters hold of their input: their paths, oversamplers, limiter and follower.
    void clearAudio() noexcept HBA_NONBLOCKING {
        for (auto& os : wetOs)
            os.reset();
        for (auto& os : dryOs)
            os.reset();
        for (auto& p : path)
            p.reset();
        live = 0;
        switchMix = 1.0;
        wired = false;
        limiter.reset();
        envState = 0.0;
        activeHold = 0;
        sampleIndex = 0;
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        for (auto& s : smooth)
            s.reset();
        for (auto* s : {&leanFirst, &leanSecond, &mix, &inputGain, &outputGain, &limitAmt, &ceiling, &envSensGain})
            s->reset();
        noteCount = 0;
        activeNote = -1;
        glideSt = 0.0;
        pitchBendSt = 0.0f;
        modWheel = 0.0;
        slide = 0.0;
        pressure = 0.0;
        freePpq = 0.0;
        freeSamples = 0;
        noteSamples = 0;
        releaseNotePpq = -1.0;
        noteSeed = 0;
        sources = {};
        sends = {};
        telemetry = {};
    }

    void noteOn(int note) noexcept HBA_NONBLOCKING {
        removeNote(note);
        if (noteCount < kMaxHeldNotes)
            noteStack[static_cast<std::size_t>(noteCount++)] = note;
        else
            noteStack[kMaxHeldNotes - 1] = note;
        activeNote = note;
        noteSamples = 0;
        releaseNotePpq = -1.0;
        ++noteSeed;
    }

    void removeNote(int note) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < noteCount; ++i) {
            if (noteStack[static_cast<std::size_t>(i)] == note) {
                for (int j = i; j < noteCount - 1; ++j)
                    noteStack[static_cast<std::size_t>(j)] = noteStack[static_cast<std::size_t>(j + 1)];
                --noteCount;
                break;
            }
        }
    }

    void noteOff(int note, double notePpqNow) noexcept HBA_NONBLOCKING {
        const int before = noteCount;
        removeNote(note);
        if (noteCount > 0)
            activeNote = noteStack[static_cast<std::size_t>(noteCount - 1)];
        else if (before > 0)
            releaseNotePpq = notePpqNow; // the last key let go: an Envelope modulator releases from here
    }

    // The control tick: every source's value now, the modulators run, the routes summed, every destination as it
    // plays and the circuit that makes. The engine's targets until the next tick.
    void controlTick(const Params& params, const hba::dsp::LaneClock& clock) noexcept HBA_NONBLOCKING {
        auto at = [this](ModSource s) noexcept HBA_NONBLOCKING -> double& {
            return sources[static_cast<std::size_t>(s)];
        };
        at(ModSource::env) = std::clamp(envState, 0.0, 1.0);
        at(ModSource::key) = keySourceValue(kKeyRootMidi + glideSt);
        at(ModSource::bend) = bendSourceValue(static_cast<double>(pitchBendSt));
        at(ModSource::wheel) = modWheel;
        at(ModSource::slide) = slide;
        at(ModSource::pressure) = pressure;
        for (int k = 0; k < kMacroCount; ++k)
            at(macroSource(k)) = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
        double motionPlayed = 0.0;
        liveMods = runModulators(params, routes, curves, clock, sources, motionPlayed);
        played = playedParams(params, modSums(routes, sources, sends));
        played[ParamId::motion] = static_cast<float>(motionPlayed);
        tickClock = clock;

        target = Circuit::of(played);
        for (std::size_t f = 0; f < kFilterCount; ++f)
            targetOctave[f] = std::log2(std::max(target.filter[f].cutoffHz, 1.0));

        const double attackSec = static_cast<double>(played[ParamId::envAttack]) * 0.001 / kFollowerTimeConstants;
        const double releaseSec = static_cast<double>(played[ParamId::envRelease]) * 0.001 / kFollowerTimeConstants;
        envAtkCoef = hba::dsp::onePoleCoef(std::max(1.0e-4, attackSec), 1.0 / sampleRate);
        envRelCoef = hba::dsp::onePoleCoef(std::max(1.0e-3, releaseSec), 1.0 / sampleRate);
        targetEnvSensGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::envSens]));
        targetCeilingGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::ceiling]));
    }

    // A new model or routing: the path that was fading out (silent by now) starts from rest as the new one, and
    // the path that played fades out under it. One switch at a time: a second waits for the first to finish.
    void rewire(const Wiring& wanted) noexcept HBA_NONBLOCKING {
        if (!wired) {
            path[live].wiring = wanted;
            wired = true;
            return;
        }
        if (wanted == path[live].wiring || switchMix < 1.0)
            return;
        const std::size_t next = 1u - live;
        path[next].reset();
        path[next].wiring = wanted;
        live = next;
        switchMix = 0.0;
    }

    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flush;
        if (numSamples <= 0 || left == nullptr || right == nullptr)
            return;

        const double bpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, 20.0, 400.0) : 172.0;
        const double transportPpq = std::isfinite(transport.ppq) ? transport.ppq : freePpq;
        quartersPerSample = bpm / (60.0 * sampleRate);

        const auto envSource = static_cast<EnvSource>(params.choice(ParamId::envSource));
        const double glideSec = static_cast<double>(params[ParamId::glide]) * 0.001 / kFollowerTimeConstants;
        const double glideCoef = glideSec > 1.0e-5 ? hba::dsp::onePoleCoef(glideSec, 1.0 / sampleRate) : 1.0;
        const double targetLimit = params.on(ParamId::limit) ? 1.0 : 0.0;
        const double glideTarget = activeNote >= 0 ? static_cast<double>(activeNote) - kKeyRootMidi : 0.0;

        double minLimGain = 1.0;
        double inPeakL = 0.0, inPeakR = 0.0, outPeakL = 0.0, outPeakR = 0.0;
        const auto holdSamples = static_cast<std::uint64_t>(kActiveHoldSec * sampleRate);
        Frame k{};
        double sMix = 1.0;

        for (int n = 0; n < numSamples; ++n) {
            const double ppq = transport.playing ? transportPpq + quartersPerSample * n : freePpq;
            if (!transport.playing)
                freePpq += quartersPerSample;
            else
                freePpq = ppq;
            const double freeSec = static_cast<double>(freeSamples) / sampleRate;
            const double noteSec = static_cast<double>(noteSamples) / sampleRate;
            const double notePpq = static_cast<double>(noteSamples) * quartersPerSample;
            ++freeSamples;
            ++noteSamples;

            // The played note glides (a one-pole in semitones) toward the last note held; the first from middle C.
            glideSt += glideCoef * (glideTarget - glideSt);

            if ((sampleIndex % kControlInterval) == 0) {
                hba::dsp::LaneClock clock{ppq, notePpq, freeSec, noteSec, releaseNotePpq, noteSeed};
                controlTick(params, clock);
                rewire({target.routing, {target.filter[0].model, target.filter[1].model}});
            }
            ++sampleIndex;

            // A sample that is not a number would stay in the follower and every filter's state: it plays as silence.
            const auto finite = [](float x) noexcept { return std::isfinite(x) ? static_cast<double>(x) : 0.0; };
            const double rawInL = finite(left[n]);
            const double rawInR = finite(right[n]);
            const double scL = (scLeft != nullptr) ? finite(scLeft[n]) : rawInL;
            const double scR = (scRight != nullptr) ? finite(scRight[n]) : scL;

            const double sInGain = inputGain.step(target.inputGain, gainCoef);
            const double sEnvSens = envSensGain.step(targetEnvSensGain, gainCoef);

            const bool useSc = envSource == EnvSource::sidechain && scLeft != nullptr;
            const double detL = useSc ? scL : (rawInL * sInGain);
            const double detR = useSc ? scR : (rawInR * sInGain);
            const double detMag = std::max(std::abs(detL), std::abs(detR)) * sEnvSens;
            const double detSat = detMag / (1.0 + detMag * 0.65); // soft knee into [0..1.5]
            const double envTarget = std::clamp(detSat, 0.0, 1.0);
            envState += (envTarget > envState ? envAtkCoef : envRelCoef) * (envTarget - envState);

            std::array<double, kFilterCount> onTarget{};
            for (std::size_t f = 0; f < kFilterCount; ++f) {
                const FilterSetting& to = target.filter[f];
                FilterSmoothers& s = smooth[f];
                k.cutoffHz[f] = std::exp2(s.octave.step(targetOctave[f], filterCoef));
                k.res[f] = s.res.step(to.res, filterCoef);
                k.shape[f] = s.shape.step(to.shape, filterCoef);
                k.spread[f] = s.spread.step(to.spread, filterCoef);
                k.pre[f] = s.pre.step(to.pre, gainCoef);
                k.post[f] = s.post.step(to.post, gainCoef);
                k.on[f] = s.on.step(to.on, onCoef);
                onTarget[f] = to.on;
            }
            k.lean.first = leanFirst.step(target.lean.first, gainCoef);
            k.lean.second = leanSecond.step(target.lean.second, gainCoef);
            sMix = mix.step(target.mix, gainCoef);
            const double sOutGain = outputGain.step(target.outputGain, gainCoef);
            const double sLimit = limitAmt.step(targetLimit, gainCoef);
            const double sCeiling = ceiling.step(targetCeilingGain, gainCoef);

            const bool switching = switchMix < 1.0;
            Path& now = path[live];
            Path& old = path[1u - live];
            now.wake(k, onTarget);
            now.setCoefs(k, filterRate);
            if (switching) {
                old.wake(k, onTarget);
                old.setCoefs(k, filterRate);
            }

            const double inL = rawInL * sInGain;
            const double inR = rawInR * sInGain;
            inPeakL = std::max(inPeakL, std::abs(inL));
            inPeakR = std::max(inPeakR, std::abs(inR));
            if (std::max(std::abs(rawInL), std::abs(rawInR)) > kActiveFloor)
                activeHold = holdSamples;
            else if (activeHold > 0)
                --activeHold;

            std::array<float, hba::dsp::kMaxOversampling> bufWL{}, bufWR{}, bufDL{}, bufDR{};
            wetOs[0].up(static_cast<float>(inL), bufWL.data());
            wetOs[1].up(static_cast<float>(inR), bufWR.data());
            dryOs[0].up(static_cast<float>(rawInL), bufDL.data());
            dryOs[1].up(static_cast<float>(rawInR), bufDR.data());

            for (int j = 0; j < osFactor; ++j) {
                const auto idx = static_cast<std::size_t>(j);
                const double xL = static_cast<double>(bufWL[idx]);
                const double xR = static_cast<double>(bufWR[idx]);
                double wL = 0.0, wR = 0.0;
                now.process(k, xL, xR, wL, wR);
                if (switchMix < 1.0) {
                    double oldL = 0.0, oldR = 0.0;
                    old.process(k, xL, xR, oldL, oldR);
                    // A raised cosine whose two sides sum to one: nothing moves if the two paths agree.
                    const double in = 0.5 - 0.5 * std::cos(hba::dsp::kPi * switchMix);
                    wL = in * wL + (1.0 - in) * oldL;
                    wR = in * wR + (1.0 - in) * oldR;
                    switchMix = std::min(1.0, switchMix + switchStep);
                }
                bufWL[idx] = static_cast<float>(wL);
                bufWR[idx] = static_cast<float>(wR);
            }

            const double wetL = static_cast<double>(wetOs[0].down(bufWL.data()));
            const double wetR = static_cast<double>(wetOs[1].down(bufWR.data()));
            const double dryL = static_cast<double>(dryOs[0].down(bufDL.data()));
            const double dryR = static_cast<double>(dryOs[1].down(bufDR.data()));

            // Output is the level of what leaves, dry and wet alike, so a preset trimmed with it keeps its level
            // as Mix goes dry.
            double outL = sOutGain * (wetL * sMix + dryL * (1.0 - sMix));
            double outR = sOutGain * (wetR * sMix + dryR * (1.0 - sMix));

            limiter.process(outL, outR, sCeiling, sLimit);
            minLimGain = std::min(minLimGain, limiter.gain());

            // The safety clipper: holds the ceiling when Limit is on, and leaves +6 dBFS of straight headroom (a
            // hard cap at +12 dBFS) when it is off.
            const double clipKnee = sLimit * std::min(sCeiling, 0.98) + (1.0 - sLimit) * 2.0;
            const double clipCeil = sLimit * std::min(std::max(sCeiling * 1.02, 0.99), 1.0) + (1.0 - sLimit) * 4.0;
            hba::dsp::softClipLinked(outL, outR, clipKnee, clipCeil);

            left[n] = static_cast<float>(outL);
            right[n] = static_cast<float>(outR);
            outPeakL = std::max(outPeakL, std::abs(outL));
            outPeakR = std::max(outPeakR, std::abs(outR));
        }
        report(k, sMix);
        telemetry.gainReductionDb = minLimGain < 0.9999 ? static_cast<float>(-hba::dsp::gainToDb(minLimGain)) : 0.0f;
        telemetry.inPeakL = static_cast<float>(inPeakL);
        telemetry.inPeakR = static_cast<float>(inPeakR);
        telemetry.outPeakL = static_cast<float>(outPeakL);
        telemetry.outPeakR = static_cast<float>(outPeakR);
    }

    // What the block played, at its last sample: the targets of the last control tick, with the smoothed value
    // where the engine smooths one.
    void report(const Frame& k, double sMix) noexcept HBA_NONBLOCKING {
        auto& t = telemetry;
        t.sampleRate = static_cast<float>(sampleRate);
        t.oversampling = osFactor;
        t.active = activeHold > 0 || noteCount > 0;
        t.note = activeNote;
        t.noteHeld = noteCount > 0;
        t.envLevel = static_cast<float>(envState);
        for (std::size_t i = 0; i < t.played.size(); ++i) {
            const auto id = static_cast<ParamId>(i);
            const auto dest = modDestFor(id);
            const double value = static_cast<double>(played[id]);
            t.played[i] = static_cast<float>(dest ? hba::core::displayValue(modDestInfo(*dest), value) : value);
        }
        const auto put = [&t](ParamId id, double v) noexcept HBA_NONBLOCKING {
            t.played[static_cast<std::size_t>(id)] = static_cast<float>(v);
        };
        for (int f = 0; f < kFilterCount; ++f) {
            const auto fi = static_cast<std::size_t>(f);
            put(filterParam(f, FilterField::cutoff), k.cutoffHz[fi]);
            put(filterParam(f, FilterField::res), k.res[fi]);
            put(filterParam(f, FilterField::shape), k.shape[fi]);
            put(filterParam(f, FilterField::spread), k.spread[fi]);
        }
        put(ParamId::mix, sMix);
        put(ParamId::inputGain, hba::dsp::gainToDb(std::max(inputGain.value(), 1.0e-6)));
        put(ParamId::outputGain, hba::dsp::gainToDb(std::max(outputGain.value(), 1.0e-6)));
        for (std::size_t s = 0; s < t.source.size(); ++s)
            t.source[s] = static_cast<float>(sources[s]);
        t.route = sends;
        for (int m = 0; m < kModCount; ++m) {
            const auto mi = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(liveMods, m);
            t.modTime[mi] = time;
            t.modPhase[mi] = static_cast<float>(hba::dsp::resolveLanePhase(liveMods, m, tickClock));
            t.modValue[mi] = static_cast<float>(sources[static_cast<std::size_t>(modulatorSource(m))]);
            t.modClock[mi] = time.mode == ModMode::freeRun      ? tickClock.freeSec
                             : time.mode == ModMode::freeRetrig ? tickClock.noteSec
                             : time.mode == ModMode::sync       ? tickClock.hostPpq
                                                                : tickClock.notePpq;
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize, int oversamplingFactor) {
    impl_->prepare(sampleRate, maxBlockSize, oversamplingFactor);
}

void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }
void Engine::noteOn(int midiNote) noexcept HBA_NONBLOCKING { impl_->noteOn(midiNote); }
void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING {
    impl_->noteOff(midiNote, static_cast<double>(impl_->noteSamples) * impl_->quartersPerSample);
}
void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING { impl_->pitchBendSt = semitones; }
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->modWheel = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    impl_->slide = std::clamp(2.0 * static_cast<double>(norm01) - 1.0, -1.0, 1.0);
}
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->pressure = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    if (impl_->noteCount > 0)
        impl_->releaseNotePpq = static_cast<double>(impl_->noteSamples) * impl_->quartersPerSample;
    impl_->noteCount = 0;
    // As when the last key is let go: Key stays on the last note (a host's all-notes-off at stop must not drop a
    // tracking preset's cutoff back to middle C).
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples, scLeft, scRight);
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    // The limiter's look-ahead and the HIIR up/down round trip, which the dry signal takes too.
    return impl_->limiter.latency() + static_cast<int>(std::lround(impl_->wetOs[0].latencyExact()));
}
int Engine::oversamplingFactor() const noexcept HBA_NONBLOCKING { return impl_->osFactor; }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sampleRate; }
const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

namespace {

constexpr double kTailFloor = 3.1622776601683795e-5; // -90 dBFS
// Each ring below is read from its slowest pole alone, and a loop's pole to first order: this covers the rest.
constexpr double kTailMargin = 1.25;
constexpr double kTailGuardSeconds = 0.25;
// Vari and Stagger 5 hold what enters their loops under this, and the Sallen-Key's loop saturates under this.
constexpr double kLoopBound = 2.4;
constexpr double kAnalogBound = 4.0;

// How a filter rings once its input stops.
struct Ring {
    double tau = 0.0;       // the slowest decay's time constant, in seconds
    double amplitude = 0.0; // the most it gives for an input at the drive's bound
    int stages = 1;         // decays like it in a row
    bool forever = false;   // it sounds on its own
};

Ring widest(const Ring& a, const Ring& b) noexcept {
    return {std::max(a.tau, b.tau), std::max(a.amplitude, b.amplitude), std::max(a.stages, b.stages),
            a.forever || b.forever};
}

// From the ring's amplitude times `gain` down to -90 dBFS. Through n equal decays in a row the envelope is
// t^(n-1) e^(-t / tau), which is under the floor by tau (L + (n - 1) ln 2L), L the depth in nepers (over 10 here).
double ringSeconds(const Ring& ring, double gain) noexcept {
    if (!(ring.tau > 0.0))
        return 0.0;
    const double depth = std::log(std::max(ring.amplitude * gain, 1.0) / kTailFloor);
    return ring.tau * (depth + static_cast<double>(ring.stages - 1) * std::log(2.0 * depth));
}

// A resonance's time constant, 2Q / w, with w as the bilinear transform plays it: slower than the analogue's
// toward Nyquist.
double resonanceTau(double q, double hz, double rate) noexcept {
    return 2.0 * q / (rate * std::sin(hba::dsp::kTwoPi * std::clamp(hz, 1.0, 0.45 * rate) / rate));
}
double stageHz(const hba::dsp::SvfCoefs& stage, double rate) noexcept {
    return std::atan(stage.g) * rate / hba::dsp::kPi;
}

// The Hilbert pair's group delay at `hz`, in samples: the slower of its two chains of first-order allpasses in
// z^-2 (hba/dsp/freq_shift.h), the second a sample late.
double hilbertDelaySamples(const hba::dsp::HilbertCoefs& hilbert, double hz, double rate) noexcept {
    const double c = std::cos(2.0 * hba::dsp::kTwoPi * hz / rate);
    std::array<double, 2> chain{0.0, 1.0};
    for (std::size_t i = 0; i < hba::dsp::HilbertCoefs::kSectionCount; ++i) {
        const double a = hilbert.a[i];
        chain[i & 1u] += 2.0 * (1.0 - a * a) / (1.0 - 2.0 * a * c + a * a);
    }
    return std::max(chain[0], chain[1]);
}

// The frequencies loopTau steps through, log-spaced from 10 Hz to just under Nyquist, and a sample's delay at each:
// the same for every setting at a rate, so a tail works them out once.
struct LoopGrid {
    static constexpr int kSteps = 256;
    std::array<double, kSteps + 1> hz{};
    std::array<std::complex<double>, kSteps + 1> delay{};

    explicit LoopGrid(double rate) noexcept {
        const double lowest = 10.0, highest = 0.4999 * rate;
        hz[0] = lowest;
        for (int i = 1; i <= kSteps; ++i)
            hz[static_cast<std::size_t>(i)] = lowest * std::pow(highest / lowest, static_cast<double>(i) / kSteps);
        for (std::size_t i = 0; i < hz.size(); ++i)
            delay[i] = std::polar(1.0, -hba::dsp::kTwoPi * hz[i] / rate);
    }
};

// The slowest decay of a loop closed through a sample of delay (Vari, Stagger 5) near where it turns over: where
// the loop L's phase is a half turn at a gain e < 1, a pole sits at s = j w - ln e / (d ln L / ds), to first order.
// L is read back from the closed response H = open / (1 + fb z^-1 open): L = u / (1 - u), u = fb z^-1 H.
double loopTau(const hba::dsp::FilterResponse& response, double fb, double rate, const LoopGrid& grid) noexcept {
    using Complex = std::complex<double>;
    if (!(fb > 0.0))
        return 0.0;
    const auto closed = [fb](Complex delay, Complex h) noexcept {
        const Complex u = fb * delay * h;
        return u / (1.0 - u);
    };
    const auto loop = [&response, &closed, rate](double hz) noexcept {
        return closed(std::polar(1.0, -hba::dsp::kTwoPi * hz / rate), response(hz));
    };
    double tau = 0.0;
    Complex prev = closed(grid.delay[0], response(grid.hz[0]));
    for (std::size_t i = 1; i < grid.hz.size(); ++i) {
        const Complex now = closed(grid.delay[i], response(grid.hz[i]));
        if ((prev.imag() < 0.0) != (now.imag() < 0.0) && (prev.real() < 0.0 || now.real() < 0.0)) {
            double below = grid.hz[i - 1], above = grid.hz[i];
            const bool belowNegative = prev.imag() < 0.0;
            for (int step = 0; step < 40; ++step) {
                const double mid = 0.5 * (below + above);
                if ((loop(mid).imag() < 0.0) == belowNegative)
                    below = mid;
                else
                    above = mid;
            }
            const double crossing = 0.5 * (below + above);
            const double gain = -loop(crossing).real();
            if (gain > 0.0 && gain < 1.0) {
                const double d = 1.0e-4 * crossing;
                const Complex slope = std::log(loop(crossing + d) / loop(crossing - d)) /
                                      (Complex{0.0, 1.0} * (2.0 * hba::dsp::kTwoPi * d));
                const double sigma = (-std::log(gain) / slope).real();
                if (sigma < 0.0)
                    tau = std::max(tau, -1.0 / sigma);
            }
        }
        prev = now;
    }
    return tau;
}

// The slowest pole at the oversampled rate. Vernier's bandwidth is exponential in both
// Morph and Frequency, so the narrowest section lies at one of the travel endpoints.
Ring instrumentRing(InstrumentSpec spec, double rate) noexcept {
    if (spec.instrument >= kFirstVernier) {
        const auto design = vn::zplane::design(spec.vernier(), rate);
        const double radius = vn::zplane::maxPoleRadius(design);
        return {-1.0 / (rate * std::log(radius)), vn::zplane::kStageCeiling, design.count, false};
    }
    using M = dual::FilterModel;
    const auto h = spec.halide();
    const double g = dual::filterTptG(h.cutoffHz, rate);
    const auto pole = [g](std::complex<double> s) { return std::abs((1.0 + g * s) / (1.0 - g * s)); };
    if (h.model == M::morph12) {
        // s² + 2Rs + 1. At low resonance the two poles are real and decay at different rates.
        const double r = dual::svfDampingR(h.resonance);
        const auto d = std::sqrt(std::complex<double>{r * r - 1.0, 0.0});
        const double slowest = std::max(pole(-r + d), pole(-r - d));
        return {-1.0 / (rate * std::log(slowest)), kAnalogBound, 2, false};
    }
    // Solve (1+s)^n + feedback = 0 for the ladders. For Phase Warp the feedback
    // goes through six allpasses, so (1+s)/(1-s) is the sixth root instead.
    const bool warp = h.model == M::phaseWarp, diode = h.model == M::diode18;
    const int n = warp ? 6 : (diode ? 3 : 4);
    const double feedback =
        warp ? 0.84 * h.resonance
             : (diode ? dual::diode18FeedbackK(h.resonance) : dual::ladderFeedbackK(h.model, h.resonance));
    const double radius = std::pow(feedback, 1.0 / n);
    double slowest = 0.0;
    for (int i = 0; i < (n + 1) / 2; ++i) {
        const auto root = std::polar(radius, hba::dsp::kPi * (2 * i + 1) / n);
        const auto s = warp ? (root - 1.0) / (root + 1.0) : root - 1.0;
        slowest = std::max(slowest, pole(s));
    }
    return {-1.0 / (rate * std::log(slowest)), kAnalogBound, n, false};
}

// How one channel of a model rings at a setting, at the rate the filters run at. `grid` is made at that rate the
// first time a loop is scanned.
Ring filterRing(const hba::dsp::FilterSpec& spec, const hba::dsp::FilterRate& rate,
                std::optional<LoopGrid>& grid) noexcept {
    using hba::dsp::FilterModel;
    const double sr = rate.sampleRate;
    hba::dsp::FilterCoefs c;
    c.set(spec, rate);
    const auto resonance = [sr](const hba::dsp::SvfCoefs& stage, double fedAt, int stages) noexcept {
        const double q = 1.0 / stage.k;
        return Ring{resonanceTau(q, stageHz(stage, sr), sr), fedAt * (2.0 * q + 1.0), stages, false};
    };
    constexpr Ring sings{0.0, 0.0, 1, true};
    switch (spec.model) {
    case FilterModel::lp12:
    case FilterModel::hp12:
    case FilterModel::bp12:
    case FilterModel::notch:
    case FilterModel::allpass:
    case FilterModel::peak:
    case FilterModel::morph:
        return resonance(c.svf, kDriveBound, 1);
    case FilterModel::lp24:
    case FilterModel::hp24:
    case FilterModel::bp24:
        return resonance(c.svf, hba::dsp::filter_law::kStageCeiling, 2);
    case FilterModel::ladder6:
    case FilterModel::ladder12:
    case FilterModel::ladder18:
    case FilterModel::ladder24:
        return sings;
    case FilterModel::ms20: {
        // 1 / (s^2 + (2 - k) s + 1): Q = 1 / (2 - k).
        const double damping = hba::dsp::TptKorg35::kSelfOscillation - c.feedback;
        if (!(damping > 0.0))
            return sings;
        return {resonanceTau(1.0 / damping, std::atan(c.g) * sr / hba::dsp::kPi, sr), kAnalogBound, 1, false};
    }
    case FilterModel::variLp:
    case FilterModel::variHp:
    case FilterModel::variBp: {
        const hba::dsp::FilterResponse response(c);
        if (response.selfOscillates())
            return sings;
        // Three stages at one cutoff, the first the most resonant.
        Ring ring = resonance(c.vari.c1, kLoopBound, 3);
        ring.tau += loopTau(response, c.vari.fb, sr, grid ? *grid : grid.emplace(sr));
        return ring;
    }
    case FilterModel::stagger5: {
        const hba::dsp::FilterResponse response(c);
        if (response.selfOscillates())
            return sings;
        // Five band-passes of one Q, the first the lowest.
        Ring ring = resonance(c.stagger.stages[0], kLoopBound, 1);
        ring.tau += loopTau(response, c.stagger.fb, sr, grid ? *grid : grid.emplace(sr));
        return ring;
    }
    case FilterModel::vowel: {
        Ring ring;
        for (const auto& formant : c.vowel.formants)
            ring = widest(ring, resonance(formant, kDriveBound, 1));
        return ring;
    }
    case FilterModel::combPos:
    case FilterModel::combNeg: {
        const bool negative = spec.model == FilterModel::combNeg;
        const double fb = std::abs(hba::dsp::CombTuning::feedback(c.feedback, negative));
        const double trip = hba::dsp::CombTuning::make(sr).delayFor(c.hz, negative) / sr;
        // The loop's guard holds it within 3.2, of which the comb gives 0.62.
        return {trip / -std::log(fb), hba::dsp::CombTuning::kOutputGain * 3.2, 1, false};
    }
    case FilterModel::freqShift: {
        // Under the Hilbert pair's band (40 Hz) its two paths leave quadrature and a turn can give up to sqrt 2 of
        // the feedback, of which the loop's 28 Hz DC guard takes back at least a fifth.
        const double loop = 1.16 * c.feedback;
        if (loop >= 1.0)
            return sings;
        const double trip = hilbertDelaySamples(rate.hilbert, 20.0, sr) / sr;
        return {loop > 0.0 ? trip - trip / std::log(loop) : trip, 2.0 * kDriveBound, 1, false};
    }
    case FilterModel::thru:
        break;
    }
    return {};
}

} // namespace

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    Matrix::Sums lowest{}, highest{};
    for (std::size_t d = 0; d < lowest.size(); ++d) {
        const auto [lo, hi] = Matrix::bounds(routes, static_cast<ModDest>(d));
        lowest[d] = lo;
        highest[d] = hi;
    }
    const Params low = playedParams(params, lowest), high = playedParams(params, highest);
    const double latency = static_cast<double>(latencySamples()) / impl_->sampleRate;
    if (!(static_cast<double>(high[ParamId::mix]) > 0.0))
        return latency + kTailGuardSeconds;

    const auto routing = static_cast<Routing>(params.choice(ParamId::routing));
    std::array<Ring, kFilterCount> ring{};
    std::array<double, kFilterCount> post{};
    std::array<bool, kFilterCount> in{};
    std::optional<LoopGrid> grid;
    for (int f = 0; f < kFilterCount; ++f) {
        const auto at = [f](FilterField field) noexcept { return filterParam(f, field); };
        const auto fi = static_cast<std::size_t>(f);
        in[fi] = params.on(at(FilterField::on));
        if (!in[fi])
            continue;
        const auto choice = FilterChoice::of(params, f);
        const auto model = choice.studio();
        const double spread = std::min(1.0, std::max(std::abs(static_cast<double>(low[at(FilterField::spread)])),
                                                     std::abs(static_cast<double>(high[at(FilterField::spread)]))));
        const double spreadOctaves = sharesChannels(routing) ? 0.5 * kSpreadOctaves * spread : 0.0;
        const double hzLow = std::max(static_cast<double>(kCutoffMinHz),
                                      static_cast<double>(low[at(FilterField::cutoff)]) * std::exp2(-spreadOctaves));
        const double hzHigh =
            std::max(hzLow, std::min(static_cast<double>(kCutoffMaxHz),
                                     static_cast<double>(high[at(FilterField::cutoff)]) * std::exp2(spreadOctaves)));
        const double res = std::clamp(static_cast<double>(high[at(FilterField::res)]), 0.0, 1.0);
        const double shapeLow = static_cast<double>(low[at(FilterField::shape)]);
        const double shapeHigh = static_cast<double>(high[at(FilterField::shape)]);
        // Resonance rings longer the higher it is, everywhere; where along the cutoff's travel (and a Vari's slope) a
        // ring is longest depends on the model, so the travel is sampled.
        const bool sloped = model == hba::dsp::FilterModel::variLp || model == hba::dsp::FilterModel::variHp ||
                            model == hba::dsp::FilterModel::variBp;
        const int cutoffs = hzHigh > hzLow ? 17 : 1;
        const int shapes = shapeHigh <= shapeLow ? 1 : (choice.instrument() >= kFirstVernier ? 2 : (sloped ? 5 : 1));
        for (int i = 0; i < cutoffs; ++i) {
            const double hz =
                cutoffs > 1 ? hzLow * std::pow(hzHigh / hzLow, static_cast<double>(i) / (cutoffs - 1)) : hzLow;
            for (int j = 0; j < shapes; ++j) {
                const double shape =
                    shapes > 1 ? shapeLow + (shapeHigh - shapeLow) * static_cast<double>(j) / (shapes - 1) : shapeLow;
                const auto current = choice.instrument()
                                         ? instrumentRing({choice.instrument(), hz, res, shape}, impl_->osRate)
                                         : filterRing({model, hz, res, shape, true}, impl_->filterRate, grid);
                if (current.forever)
                    return std::numeric_limits<double>::infinity();
                ring[fi] = widest(ring[fi], current);
            }
        }
        post[fi] = driveMakeup(static_cast<double>(low[at(FilterField::drive)])) *
                   hba::dsp::dbToGain(static_cast<double>(high[at(FilterField::level)]));
    }

    const double output = hba::dsp::dbToGain(static_cast<double>(high[ParamId::outputGain]));
    double rings = 0.0;
    if (routing == Routing::serial) {
        // Filter 1's ring passes through Filter 2, which can lift it by as much as it lifts anything.
        const double second = in[1] ? std::max(1.0, std::max(1.0, ring[1].amplitude / kDriveBound) * post[1]) : 1.0;
        rings = ringSeconds(ring[0], post[0] * second * output) + ringSeconds(ring[1], post[1] * output);
    } else {
        rings = std::max(ringSeconds(ring[0], post[0] * output), ringSeconds(ring[1], post[1] * output));
    }
    return latency + kTailMargin * rings + kTailGuardSeconds;
}

} // namespace dp
