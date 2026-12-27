// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "xd/engine.h"

#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/triangular_shaper.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace xd {
namespace {
constexpr double kSmoothSec = 0.004;
constexpr double kActiveFloor = 1.0e-4;
constexpr double kActiveHoldSec = 0.3;
constexpr auto kFirst = static_cast<std::size_t>(ParamId::lowMid);
constexpr auto kLast = static_cast<std::size_t>(ParamId::ceiling);
constexpr auto kLinksTap = choices::solo.size();
constexpr auto kDeltaTap = kLinksTap + 1;

using DrawCurve = hba::dsp::TriangularShaper<kPoints.size()>;

struct Sweep {
    double x, slope;
    Sweep operator+(Sweep other) const noexcept HBA_NONBLOCKING { return {x + other.x, slope + other.slope}; }
};

struct DrawHistory {
    double last = 0., difference = 0.;
    bool primed = false;
    Sweep advance(double x) noexcept HBA_NONBLOCKING {
        // Backward three-point estimate of the slope at this oversample. Only the
        // input has history. Moving the dots re-evaluates the entire window.
        // A shape switch can start on a held note, far from zero.
        const double d = primed ? x - last : 0.;
        primed = true;
        const double slope = 1.5 * d - .5 * difference;
        last = x;
        difference = d;
        return {x, slope};
    }
};
} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int osFactor = 4;
    double osRate = 192000.0;
    double gainCoef = 0.01;
    bool mono = true;
    std::array<hba::dsp::Oversampler, 2> os{};
    std::array<hba::dsp::ThreeBandSplit, 2> split{};
    std::array<hba::dsp::DcBlocker, 2> dc{};
    hba::dsp::Limiter limiter{};
    std::array<hba::dsp::Smoother, kParamCount> smooth{};
    Shape previous = Shape::classic;
    Shape selected = Shape::classic;
    hba::dsp::Ramp oldWeight{};
    int switchSamples = 1;
    std::array<hba::dsp::Smoother, kDeltaTap + 1> listen{};
    std::size_t tap = 0;
    hba::dsp::Smoother envSensGain{};
    Params current = Params::defaults();
    Circuit circuit{current};
    DrawCurve draw;
    std::array<std::array<DrawHistory, 3>, 2> history{};
    CachedGain inputGain{}, outputGain{}, ceiling{};
    double envState = 0.0;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();

    // Monophonic note stack: the last note held is the Key source.
    hba::dsp::HeldKeys notes;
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
    double notePpq = 0.0;
    std::uint32_t noteSeed = 0;

    // The control tick's results, held until the next.
    ModSourceValues sources{};
    std::array<float, kModSlotCount> sends{};
    Params played = Params::defaults();
    ModConfigs liveMods{};
    hba::dsp::LaneClock tickClock{};
    hba::core::ModPlayback<Motion> modPlayback{};
    double envAtkCoef = 0.01, envRelCoef = 0.001;
    double targetEnvSensGain = 1.0;

    std::uint64_t sampleIndex = 0;
    std::uint64_t activeHold = 0;
    TelemetrySnapshot telemetry{};

    void prepare(double sr, int /*maxBlock*/, int factor) {
        sampleRate = std::max(sr, 22050.0);
        osFactor = (factor == 2 || factor == 4 || factor == 8) ? factor : 4;
        osRate = sampleRate * static_cast<double>(osFactor);
        switchSamples = std::max(1, static_cast<int>(std::lround(sampleRate * kSmoothSec)));
        gainCoef = hba::dsp::onePoleCoef(kSmoothSec, 1.0 / sampleRate);
        for (auto& sampler : os)
            sampler.prepare(osFactor);
        for (auto& blocker : dc)
            blocker.prepare(5.0, sampleRate);
        limiter.prepare(sampleRate);
        reset();
    }

    void clearAudio() noexcept HBA_NONBLOCKING {
        mono = true;
        history = {};
        for (auto& sampler : os)
            sampler.reset();
        for (auto& bank : split)
            bank.reset();
        for (auto& blocker : dc)
            blocker.reset();
        for (auto& fader : smooth)
            fader.reset();
        for (auto& fader : listen)
            fader.reset();
        limiter.reset();
        oldWeight.snap(0);
        envSensGain.reset();
        envState = 0.0;
        sampleIndex = 0;
        activeHold = 0;
        telemetry = {};
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        notes.clear();
        activeNote = -1;
        glideSt = 0.0;
        pitchBendSt = 0.0f;
        modWheel = 0.0;
        slide = 0.0;
        pressure = 0.0;
        freePpq = 0.0;
        freeSamples = 0;
        modPlayback = {};
        noteSamples = 0;
        notePpq = 0.0;
        releaseNotePpq = -1.0;
        noteSeed = 0;
        sources = {};
        sends = {};
    }

    void noteOn(int note, int channel) noexcept HBA_NONBLOCKING {
        if (note < 0 || note > 127)
            return;
        notes.press(note, channel);
        activeNote = note;
        noteSamples = 0;
        notePpq = 0.0;
        releaseNotePpq = -1.0;
        ++noteSeed;
    }

    void noteOff(int note, int channel, double notePpqNow) noexcept HBA_NONBLOCKING {
        if (!notes.release(note, channel))
            return;
        if (!notes.empty())
            activeNote = notes.top();
        else
            releaseNotePpq = notePpqNow;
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
        liveMods = runModulators(params, routes, curves, clock, sources, motionPlayed, modPlayback);
        played = Matrix::apply(params, modSums(routes, sources, sends));
        played[ParamId::motion] = static_cast<float>(motionPlayed);
        tickClock = clock;
        tap = static_cast<std::size_t>(played.choice(ParamId::solo));
        if (tap == 0) {
            const auto monitor = static_cast<Monitor>(played.choice(ParamId::monitor));
            if (monitor == Monitor::links)
                tap = kLinksTap;
            else if (monitor == Monitor::delta)
                tap = kDeltaTap;
        }
        const auto target = static_cast<Shape>(played.choice(ParamId::shape));
        // Finish an active crossfade before switching again. There are at most two curves to evaluate,
        // even under rapid automation. Loading a fresh instance starts on its own curve immediately.
        if (sampleIndex == 0)
            selected = previous = target;
        if (oldWeight.remaining == 0 && target != selected) {
            previous = selected;
            if (target == Shape::draw)
                history = {};
            selected = target;
            oldWeight.snap(1.);
            oldWeight.to(0., switchSamples);
        }
        if (selected != Shape::draw && previous != Shape::draw)
            for (auto id : kPoints) {
                current[id] = played[id];
                smooth[static_cast<std::size_t>(id)].snap(played[id]);
            }

        const double attackSec = static_cast<double>(played[ParamId::envAttack]) * 0.001 / kFollowerTimeConstants;
        const double releaseSec = static_cast<double>(played[ParamId::envRelease]) * 0.001 / kFollowerTimeConstants;
        envAtkCoef = hba::dsp::onePoleCoef(std::max(1.0e-4, attackSec), 1.0 / sampleRate);
        envRelCoef = hba::dsp::onePoleCoef(std::max(1.0e-3, releaseSec), 1.0 / sampleRate);
        targetEnvSensGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::envSens]));
    }

    void step() noexcept HBA_NONBLOCKING {
        oldWeight.next();
        if (oldWeight.remaining == 0)
            previous = selected;
        current[ParamId::shape] = static_cast<float>(selected);
        const auto advance = [&](ParamId id) noexcept HBA_NONBLOCKING {
            current[id] = static_cast<float>(smooth[static_cast<std::size_t>(id)].step(played[id], gainCoef));
        };
        for (auto i = kFirst; i <= kLast; ++i)
            advance(static_cast<ParamId>(i));
        for (auto id : kBandWet)
            advance(id);
        if (selected == Shape::draw || previous == Shape::draw)
            for (auto id : kPoints)
                advance(id);
        for (std::size_t i = 0; i < listen.size(); ++i)
            listen[i].step(i == tap ? 1.0 : 0.0, gainCoef);
    }

    // The dry reference is the sum of these exact splits, including during crossover sweeps.
    // All audition taps, wet and dry go through the same single resampling pair per side.
    template <std::size_t Channels> void render(double& left, double& right, double input) noexcept HBA_NONBLOCKING {
        using P = ParamId;
        circuit.update(current, previous, oldWeight.value);
        const bool drawing = selected == Shape::draw || previous == Shape::draw;
        if (drawing)
            draw.update(circuit.shape.points);
        const auto low = hba::dsp::butterworth(current[P::lowSplit], osRate);
        const auto high = hba::dsp::butterworth(current[P::highSplit], osRate);
        // Delta contributes Mix × (wet − dry), Links only its weighted part of wet.
        // Crossfade all taps together so switching to a solo cannot briefly open the full mix.
        const double wet = (listen[0].value() + listen[kDeltaTap].value()) * current[P::mix];
        const double links = listen[kLinksTap].value() * current[P::mix];
        const double dry = listen[0].value() - wet;
        std::array<std::array<float, hba::dsp::kMaxOversampling>, Channels> buf{};
        os[0].up(static_cast<float>(left), buf[0].data());
        if constexpr (Channels == 2)
            os[1].up(static_cast<float>(right), buf[1].data());
        for (int j = 0; j < osFactor; ++j) {
            const auto idx = static_cast<std::size_t>(j);
            std::array<double, Channels> delta{}, out{};
            for (std::size_t ch = 0; ch < Channels; ++ch) {
                double l, m, h;
                split[ch].process(low, high, buf[ch][idx], l, m, h);
                const auto shape = [&](const CurveShape& curve, double lo, double mid,
                                       double hi) noexcept HBA_NONBLOCKING {
                    if (curve.mode != Shape::draw)
                        return separate(curve, lo, mid, hi);
                    const auto average = [&](Sweep s) noexcept HBA_NONBLOCKING {
                        return draw.average(s.x, std::abs(s.slope));
                    };
                    // Add signed slopes before choosing each link's window. Two
                    // opposite sweeps can cancel exactly on their way into Draw.
                    auto& lane = history[ch];
                    return separateWith(average, lane[0].advance(lo), lane[1].advance(mid), lane[2].advance(hi));
                };
                const auto stems = circuit.processWith(l, m, h, input, shape);
                delta[ch] = circuit.interactions(stems);
                double solo = 0;
                for (std::size_t i = 0; i < stems.size(); ++i) {
                    telemetry.stemPeaks[i] = std::max(telemetry.stemPeaks[i], static_cast<float>(std::abs(stems[i])));
                    solo += listen[i + 1].value() * stems[i];
                }
                solo += links * delta[ch];
                out[ch] = dry * (l + m + h) + circuit.compensate * (solo + wet * (circuit.bands(stems) + delta[ch]));
            }
            if constexpr (Channels == 2) {
                const double side =
                    0.5 * (delta[0] - delta[1]) * current[P::spread] * (wet + links) * circuit.compensate;
                buf[0][idx] = static_cast<float>(out[0] + side);
                buf[1][idx] = static_cast<float>(out[1] - side);
            } else {
                buf[0][idx] = static_cast<float>(out[0]);
            }
        }
        left = dc[0].process(os[0].down(buf[0].data()));
        if constexpr (Channels == 2)
            right = dc[1].process(os[1].down(buf[1].data()));
        else
            right = left;
    }

    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flush;
        if (numSamples <= 0 || left == nullptr || right == nullptr)
            return;

        const double bpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, 20.0, 400.0) : 172.0;
        const double transportPpq = std::isfinite(transport.ppq) ? transport.ppq : freePpq;
        const double quartersPerSample = bpm / (60.0 * sampleRate);

        const auto envSource = static_cast<EnvSource>(params.choice(ParamId::envSource));
        const double glideSec = static_cast<double>(params[ParamId::glide]) * 0.001 / kFollowerTimeConstants;
        const double glideCoef = glideSec > 1.0e-5 ? hba::dsp::onePoleCoef(glideSec, 1.0 / sampleRate) : 1.0;
        const double glideTarget = activeNote >= 0 ? static_cast<double>(activeNote) - kKeyRootMidi : 0.0;

        double minLimGain = 1.0;
        double inPeakL = 0.0, inPeakR = 0.0, outPeakL = 0.0, outPeakR = 0.0;
        const auto holdSamples = static_cast<std::uint64_t>(kActiveHoldSec * sampleRate);
        telemetry.stemPeaks = {};
        for (int n = 0; n < numSamples; ++n) {
            const double ppq = transport.playing ? transportPpq + quartersPerSample * n : freePpq;
            // Keep the next sample's position even while locked to the host.
            freePpq = ppq + quartersPerSample;
            const double freeSec = static_cast<double>(freeSamples) / sampleRate;
            const double noteSec = static_cast<double>(noteSamples) / sampleRate;
            ++freeSamples;
            ++noteSamples;

            // The played note glides (a one-pole in semitones) toward the last note held; the first from middle C.
            glideSt += glideCoef * (glideTarget - glideSt);

            if ((sampleIndex % kControlInterval) == 0) {
                hba::dsp::LaneClock clock{ppq, notePpq, freeSec, noteSec, releaseNotePpq, noteSeed};
                controlTick(params, clock);
            }
            ++sampleIndex;
            notePpq += quartersPerSample;

            // A sample that is not a number would stay in the follower and every filter's state: it plays as silence.
            const auto finite = [](float x) noexcept { return std::isfinite(x) ? static_cast<double>(x) : 0.0; };
            const double rawInL = finite(left[n]);
            const double rawInR = finite(right[n]);
            const double scL = (scLeft != nullptr) ? finite(scLeft[n]) : rawInL;
            const double scR = (scRight != nullptr) ? finite(scRight[n]) : scL;

            step();
            const double sInGain = inputGain.at(current[ParamId::inputGain]);
            const double sEnvSens = envSensGain.step(targetEnvSensGain, gainCoef);

            const bool useSc = envSource == EnvSource::sidechain && scLeft != nullptr;
            const double detL = useSc ? scL : (rawInL * sInGain);
            const double detR = useSc ? scR : (rawInR * sInGain);
            const double detectorPeak = std::max(std::abs(detL), std::abs(detR));
            const double detMag = detectorPeak * sEnvSens;
            const double detSat = detMag / (1.0 + detMag * 0.65); // soft knee into [0..1.5]
            const double envTarget = std::clamp(detSat, 0.0, 1.0);
            envState += (envTarget > envState ? envAtkCoef : envRelCoef) * (envTarget - envState);

            const double inL = rawInL * sInGain;
            const double inR = rawInR * sInGain;
            inPeakL = std::max(inPeakL, std::abs(inL));
            inPeakR = std::max(inPeakR, std::abs(inR));
            if (std::max(std::max(std::abs(rawInL), std::abs(rawInR)), detectorPeak) > kActiveFloor)
                activeHold = holdSamples;
            else if (activeHold > 0)
                --activeHold;

            double outL = rawInL, outR = rawInR;
            // The two histories are identical until the first unequal sample. Once split,
            // stay stereo through any mono passages so neither channel loses its tail.
            if (mono && rawInL != rawInR) {
                os[1] = os[0];
                split[1] = split[0];
                history[1] = history[0];
                dc[1] = dc[0];
                mono = false;
            }
            if (mono)
                render<1>(outL, outR, sInGain);
            else
                render<2>(outL, outR, sInGain);
            const double output = outputGain.at(current[ParamId::outputGain]);
            outL *= output;
            outR *= output;
            const double sLimit = current[ParamId::limit];
            const double sCeiling = ceiling.at(current[ParamId::ceiling]);
            limiter.process(outL, outR, sCeiling, sLimit);
            minLimGain = std::min(minLimGain, limiter.gain());

            const double cap = sLimit * sCeiling + (1.0 - sLimit) * 4.0;
            hba::dsp::softClipLinked(outL, outR, sLimit * sCeiling * 0.995 + (1.0 - sLimit) * 2.0, cap);

            left[n] = static_cast<float>(outL);
            right[n] = static_cast<float>(outR);
            outPeakL = std::max(outPeakL, std::abs(outL));
            outPeakR = std::max(outPeakR, std::abs(outR));
        }
        report();
        telemetry.gainReductionDb = minLimGain < 0.9999 ? static_cast<float>(-hba::dsp::gainToDb(minLimGain)) : 0.0f;
        telemetry.inPeakL = static_cast<float>(inPeakL);
        telemetry.inPeakR = static_cast<float>(inPeakR);
        telemetry.outPeakL = static_cast<float>(outPeakL);
        telemetry.outPeakR = static_cast<float>(outPeakR);
    }

    // What the block played, at its last sample: the targets of the last control tick, with the smoothed value
    // where the engine smooths one.
    void report() noexcept HBA_NONBLOCKING {
        auto& t = telemetry;
        t.sampleRate = static_cast<float>(sampleRate);
        t.oversampling = osFactor;
        t.active = activeHold > 0 || envState > kActiveFloor || !notes.empty();
        t.note = activeNote;
        t.noteHeld = !notes.empty();
        t.envLevel = static_cast<float>(envState);
        for (std::size_t i = 0; i < t.played.size(); ++i) {
            const auto id = static_cast<ParamId>(i);
            const auto dest = modDestFor(id);
            const double value = static_cast<double>(played[id]);
            t.played[i] = static_cast<float>(dest ? hba::core::displayValue(modDestInfo(*dest), value) : value);
        }
        for (auto i = kFirst; i <= kLast; ++i)
            if (kParams[i].kind == ParamKind::continuous)
                t.played[i] = current.values[i];
        for (auto i = static_cast<std::size_t>(ParamId::shape); i <= static_cast<std::size_t>(ParamId::point16); ++i)
            t.played[i] = current.values[i];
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
void Engine::noteOn(int midiNote, int channel) noexcept HBA_NONBLOCKING { impl_->noteOn(midiNote, channel); }
void Engine::noteOff(int midiNote, int channel) noexcept HBA_NONBLOCKING {
    impl_->noteOff(midiNote, channel, impl_->notePpq);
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
    if (!impl_->notes.empty())
        impl_->releaseNotePpq = impl_->notePpq;
    impl_->notes.clear();
    // As when the last key is let go: Key stays on the last note (a host's all-notes-off at stop must not drop a
    // tracking preset's cutoff back to middle C).
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples, scLeft, scRight);
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    // The limiter's look-ahead and the HIIR up/down round trip, which the dry signal takes too.
    return impl_->limiter.latency() + static_cast<int>(std::lround(impl_->os[0].latencyExact()));
}
int Engine::oversamplingFactor() const noexcept HBA_NONBLOCKING { return impl_->osFactor; }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sampleRate; }
const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

} // namespace xd
