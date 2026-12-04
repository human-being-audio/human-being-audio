// SPDX-License-Identifier: AGPL-3.0-or-later
#include "dp/engine.h"

#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>

#include <algorithm>
#include <array>
#include <cmath>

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
    std::array<hba::dsp::FilterModel, kFilterCount> model{hba::dsp::FilterModel::lp24, hba::dsp::FilterModel::lp24};
    bool operator==(const Wiring&) const = default;
};

// One whole circuit at the oversampled rate: both filters in both channels, wired one way.
struct Path {
    Wiring wiring{};
    std::array<std::array<hba::dsp::Filter, 2>, kFilterCount> filter{};
    std::array<std::array<hba::dsp::FilterCoefs, 2>, kFilterCount> coefs{};
    std::array<bool, kFilterCount> awake{true, true};

    void prepare(double rate) {
        for (auto& pair : filter)
            for (auto& f : pair)
                f.prepare(rate);
    }

    void resetFilter(std::size_t f) noexcept DP_NONBLOCKING {
        // Different seeds: the ladders' noise floors are not the same in the two channels or the two filters.
        filter[f][0].reset(0x23456789u + static_cast<std::uint32_t>(f) * 0x9e3779b9u);
        filter[f][1].reset(0x6c8e9cf5u + static_cast<std::uint32_t>(f) * 0x85ebca6bu);
    }
    void reset() noexcept DP_NONBLOCKING {
        for (std::size_t f = 0; f < kFilterCount; ++f)
            resetFilter(f);
        awake = {true, true};
    }

    // A filter that is off and faded out stops running; it starts again from rest.
    void wake(const Frame& k, const std::array<double, kFilterCount>& onTarget) noexcept DP_NONBLOCKING {
        for (std::size_t f = 0; f < kFilterCount; ++f) {
            const bool wanted = onTarget[f] > 0.5 || k.on[f] > kAsleep;
            if (wanted && !awake[f])
                resetFilter(f);
            awake[f] = wanted;
        }
    }

    void setCoefs(const Frame& k, const hba::dsp::FilterRate& rate) noexcept DP_NONBLOCKING {
        const bool shared = sharesChannels(wiring.routing);
        for (std::size_t f = 0; f < kFilterCount; ++f) {
            if (!awake[f])
                continue;
            const auto specFor = [&k, f, this](int channel) noexcept DP_NONBLOCKING {
                return hba::dsp::FilterSpec{wiring.model[f],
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

    double stage(std::size_t f, std::size_t channel, double x, const Frame& k, double side) noexcept DP_NONBLOCKING {
        if (!awake[f])
            return x;
        return filter[f][channel].process(coefs[f][channel], driveShape(k.pre[f] * x), side) * k.post[f];
    }

    void process(const Frame& k, double xL, double xR, double& outL, double& outR) noexcept DP_NONBLOCKING {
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
    hba::dsp::FilterRate filterRate{};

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
        void reset() noexcept DP_NONBLOCKING {
            for (auto* s : {&octave, &res, &shape, &spread, &pre, &post, &on})
                s->reset();
        }
    };
    std::array<FilterSmoothers, kFilterCount> smooth{};
    hba::dsp::Smoother leanFirst{}, leanSecond{}, mix{}, inputGain{}, outputGain{}, limitAmt{}, ceiling{},
        envSensGain{};

    // The envelope follower (the Env source).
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

    void reset() noexcept DP_NONBLOCKING {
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

        for (auto& s : smooth)
            s.reset();
        for (auto* s : {&leanFirst, &leanSecond, &mix, &inputGain, &outputGain, &limitAmt, &ceiling, &envSensGain})
            s->reset();

        envState = 0.0;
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
        sampleIndex = 0;
        activeHold = 0;
        telemetry = {};
    }

    void noteOn(int note) noexcept DP_NONBLOCKING {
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

    void removeNote(int note) noexcept DP_NONBLOCKING {
        for (int i = 0; i < noteCount; ++i) {
            if (noteStack[static_cast<std::size_t>(i)] == note) {
                for (int j = i; j < noteCount - 1; ++j)
                    noteStack[static_cast<std::size_t>(j)] = noteStack[static_cast<std::size_t>(j + 1)];
                --noteCount;
                break;
            }
        }
    }

    void noteOff(int note, double notePpqNow) noexcept DP_NONBLOCKING {
        const int before = noteCount;
        removeNote(note);
        if (noteCount > 0)
            activeNote = noteStack[static_cast<std::size_t>(noteCount - 1)];
        else if (before > 0)
            releaseNotePpq = notePpqNow; // the last key let go: an Envelope modulator releases from here
    }

    // The control tick: every source's value now, the modulators run, the routes summed, every destination as it
    // plays and the circuit that makes. The engine's targets until the next tick.
    void controlTick(const Params& params, const hba::dsp::LaneClock& clock) noexcept DP_NONBLOCKING {
        auto at = [this](ModSource s) noexcept DP_NONBLOCKING -> double& {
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
    }

    // A new model or routing: the path that was fading out (silent by now) starts from rest as the new one, and
    // the path that played fades out under it. One switch at a time: a second waits for the first to finish.
    void rewire(const Wiring& wanted) noexcept DP_NONBLOCKING {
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
                 const float* scLeft, const float* scRight) noexcept DP_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flush;
        if (numSamples <= 0 || left == nullptr || right == nullptr)
            return;

        const double bpm = std::clamp(transport.bpm, 20.0, 400.0);
        quartersPerSample = bpm / (60.0 * sampleRate);

        const auto envSource = static_cast<EnvSource>(params.choice(ParamId::envSource));
        const double glideSec = static_cast<double>(params[ParamId::glide]) * 0.001 / kFollowerTimeConstants;
        const double glideCoef = glideSec > 1.0e-5 ? hba::dsp::onePoleCoef(glideSec, 1.0 / sampleRate) : 1.0;
        const double targetLimit = params.on(ParamId::limit) ? 1.0 : 0.0;
        const double glideTarget = activeNote >= 0 ? static_cast<double>(activeNote) - kKeyRootMidi : 0.0;

        double maxGrDb = 0.0;
        double inPeakL = 0.0, inPeakR = 0.0, outPeakL = 0.0, outPeakR = 0.0;
        const auto holdSamples = static_cast<std::uint64_t>(kActiveHoldSec * sampleRate);
        Frame k{};
        double sMix = 1.0;

        for (int n = 0; n < numSamples; ++n) {
            const double ppq = transport.playing ? transport.ppq + quartersPerSample * n : freePpq;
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
            const double scR = (scRight != nullptr) ? finite(scRight[n]) : rawInR;

            const double sInGain = inputGain.step(target.inputGain, gainCoef);
            const double sEnvSens =
                envSensGain.step(hba::dsp::dbToGain(static_cast<double>(played[ParamId::envSens])), gainCoef);

            // The envelope follower's detector (the input or the sidechain): the Env source.
            const double detL = (envSource == EnvSource::sidechain && scLeft != nullptr) ? scL : (rawInL * sInGain);
            const double detR = (envSource == EnvSource::sidechain && scRight != nullptr) ? scR : (rawInR * sInGain);
            const double detMag = std::max(std::abs(detL), std::abs(detR)) * sEnvSens;
            const double detSat = detMag / (1.0 + detMag * 0.65); // soft knee into [0..1.5]
            const double envTarget = std::clamp(detSat, 0.0, 1.0);
            envState += (envTarget > envState ? envAtkCoef : envRelCoef) * (envTarget - envState);

            // The circuit's values at this sample.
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
            const double sCeiling =
                ceiling.step(hba::dsp::dbToGain(static_cast<double>(played[ParamId::ceiling])), gainCoef);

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
            maxGrDb = std::max(maxGrDb, -hba::dsp::gainToDb(limiter.gain()));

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
        telemetry.gainReductionDb = static_cast<float>(maxGrDb);
        telemetry.inPeakL = static_cast<float>(inPeakL);
        telemetry.inPeakR = static_cast<float>(inPeakR);
        telemetry.outPeakL = static_cast<float>(outPeakL);
        telemetry.outPeakR = static_cast<float>(outPeakR);
        telemetry.bpm = static_cast<float>(bpm);
    }

    // What the block played, at its last sample: the targets of the last control tick, with the smoothed value
    // where the engine smooths one.
    void report(const Frame& k, double sMix) noexcept DP_NONBLOCKING {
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
        const auto put = [&t](ParamId id, double v) noexcept DP_NONBLOCKING {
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

void Engine::reset() noexcept DP_NONBLOCKING { impl_->reset(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept DP_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept DP_NONBLOCKING { impl_->curves = curves; }
void Engine::noteOn(int midiNote) noexcept DP_NONBLOCKING { impl_->noteOn(midiNote); }
void Engine::noteOff(int midiNote) noexcept DP_NONBLOCKING {
    impl_->noteOff(midiNote, static_cast<double>(impl_->noteSamples) * impl_->quartersPerSample);
}
void Engine::pitchBend(float semitones) noexcept DP_NONBLOCKING { impl_->pitchBendSt = semitones; }
void Engine::setModWheel(float norm01) noexcept DP_NONBLOCKING {
    impl_->modWheel = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::setTimbre(float norm01) noexcept DP_NONBLOCKING {
    impl_->slide = std::clamp(2.0 * static_cast<double>(norm01) - 1.0, -1.0, 1.0);
}
void Engine::setAftertouch(float norm01) noexcept DP_NONBLOCKING {
    impl_->pressure = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::allNotesOff() noexcept DP_NONBLOCKING {
    if (impl_->noteCount > 0)
        impl_->releaseNotePpq = static_cast<double>(impl_->noteSamples) * impl_->quartersPerSample;
    impl_->noteCount = 0;
    // As when the last key is let go: Key stays on the last note (a host's all-notes-off at stop must not drop a
    // tracking preset's cutoff back to middle C).
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept DP_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples, scLeft, scRight);
}

int Engine::latencySamples() const noexcept DP_NONBLOCKING {
    // The limiter's look-ahead and the HIIR up/down round trip, which the dry signal takes too.
    return impl_->limiter.latency() + static_cast<int>(std::lround(impl_->wetOs[0].latencyExact()));
}
int Engine::oversamplingFactor() const noexcept DP_NONBLOCKING { return impl_->osFactor; }
double Engine::sampleRate() const noexcept DP_NONBLOCKING { return impl_->sampleRate; }
const TelemetrySnapshot& Engine::telemetry() const noexcept DP_NONBLOCKING { return impl_->telemetry; }

} // namespace dp
