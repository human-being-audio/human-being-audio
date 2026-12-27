// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBA-2X9 bass-focused polyphonic synthesizer engine.
// Built on shared hba::dsp primitives:
//   - Expanding-spread 1/sqrt(N) stereo HyperSaw & HyperPulse, Sub-Sample PolyBLEP Hard Sync
//   - Shared Radix-2 IFFT 16-bank Cubic Hermite Wavetables, WavePWM, Formant, Grain Complex & Through-Zero FM
//   - Dual ZDF filters (TptPostPole1Ladder 6/12/18/24 dB, SvfCascade24 S1-limited LP24, StaggeredFilter5, Vowel,
//   Hermite Comb)
//   - Inter-filter ADAA2 saturation bank (2:1 / 7.6:1 / 4.0:1 dual-ceiling asymmetric, C^1 parabolic, true ModuloWrap,
//   sine fold)
//   - LFOs on the studio's lane time (shapes, Sync/Retrig/Envelope/Free modes, note lengths, feel, speed, swing),
//     drawable LFO curves, Audio-Rate Filter FM, Character Engine & LR4 Mono Sub
// Strictly zero-allocation and [[clang::nonblocking]] on all audio paths.
#include "vl/mix_law.h"
#include "vl/engine.h"
#include "vl/envelope.h"
#include "vl/filters.h"

#include "adsr.h"
#include "fx.h"
#include "shapers.h"
#include "wavetables.h"

#include <hba/dsp/character.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/freq_shift.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/random.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/unison.h>
#include <hba/dsp/va_filter.h>
#include <hba/dsp/voice_allocator.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <tuple>

namespace vl {

namespace {

constexpr ParamId macroParam(int k) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + std::clamp(k, 0, kMacroCount - 1));
}

constexpr bool isMacro(ModSource s) noexcept { return s >= ModSource::macro1 && s <= ModSource::macro8; }

// 0..7 for a macro source.
constexpr int macroIndex(ModSource s) noexcept {
    return std::clamp(static_cast<int>(s) - static_cast<int>(ModSource::macro1), 0, kMacroCount - 1);
}

inline double polyBlep(double t, double dt) noexcept HBA_NONBLOCKING {
    if (dt <= 0.0)
        return 0.0;
    if (t < dt) {
        const double x = t / dt;
        return x + x - x * x - 1.0;
    }
    if (t > 1.0 - dt) {
        const double x = (t - 1.0) / dt;
        return x * x + x + x + 1.0;
    }
    return 0.0;
}

inline double cyclePart(double phase) noexcept HBA_NONBLOCKING { return phase - std::floor(phase); }

// What band-limiting adds to the sample `ago` samples after a step up of 1 (negative: before it).
inline double stepResidue(double ago) noexcept HBA_NONBLOCKING {
    const double m = std::max(0.0, 1.0 - std::abs(ago));
    return (ago < 0.0 ? 0.5 : -0.5) * m * m;
}

// Hard sync near this sample: `ago` samples since it restarted the cycle (negative: it is about to, as polyBlep sees
// a wrap coming), and the phase the cycle had reached by then.
struct Restart {
    static constexpr double kNone = 2.0;
    double ago = kNone;
    double reached = 0.0;

    bool nearby() const noexcept HBA_NONBLOCKING { return std::abs(ago) < 1.0; }
};

// What band-limiting adds to a saw at `phase`, `offset` on from the phase that hard sync restarts. By a restart that is
// the saw's step there, and only those of its own wraps that the restart leaves it.
inline double sawResidue(double phase, double dt, double offset, const Restart& restart) noexcept HBA_NONBLOCKING {
    if (!restart.nearby())
        return -polyBlep(phase, dt);
    const double from = cyclePart(restart.reached + offset), to = cyclePart(offset);
    return 2.0 * ((to - from) * stepResidue(restart.ago) - stepResidue(restart.ago + from / dt) -
                  stepResidue(restart.ago - (1.0 - to) / dt));
}

// What band-limiting adds to the sample `ago` samples after a slope grows by 1 a sample (negative: before it).
inline double bendResidue(double ago) noexcept HBA_NONBLOCKING {
    const double m = std::max(0.0, 1.0 - std::abs(ago));
    return m * m * m / 6.0;
}

struct Sides {
    double left = 0.0, right = 0.0;
};

// What band-limiting adds by a restart to any wave, in the step and the bend it takes there: the wave a sample before
// the restart, as it leaves, as it arrives and a sample after, each as if it ran on.
inline Sides restartResidue(const Sides& before, const Sides& leaves, const Sides& arrives, const Sides& after,
                            double ago) noexcept HBA_NONBLOCKING {
    const auto side = [ago](double b, double l, double a, double n) noexcept HBA_NONBLOCKING {
        return (a - l) * stepResidue(ago) + ((n - a) - (l - b)) * bendResidue(ago);
    };
    return {side(before.left, leaves.left, arrives.left, after.left),
            side(before.right, leaves.right, arrives.right, after.right)};
}

struct Smoother {
    double value = 0.0;
    double coef = 1.0;

    void prepare(double sampleRate, double tauSeconds, double initial) noexcept HBA_NONBLOCKING {
        coef = hba::dsp::onePoleCoef(tauSeconds, 1.0 / std::max(sampleRate, 1000.0));
        value = initial;
    }

    void snap(double v) noexcept HBA_NONBLOCKING { value = v; }

    double next(double target) noexcept HBA_NONBLOCKING {
        value += coef * (target - value);
        return value;
    }
};

// One of the two LFOs: shared by every voice, following the newest note. Its time each sample is vl::lfoTime's
// (the controls, moved by the matrix), and where it reads its shape is the studio's lane arithmetic
// (hba/dsp/lane_math.h), so the editor that draws it from the same two can show exactly what it plays.
class Lfo {
  public:
    using LaneTime = hba::dsp::LaneTime;

    void reset() noexcept HBA_NONBLOCKING { *this = Lfo{}; }

    // A new note: the note clocks start again (Retrig, Envelope, Free R) and Drift picks a new walk.
    void noteOn(std::uint32_t seed) noexcept HBA_NONBLOCKING {
        note_ = 0.0;
        noteSec_ = 0.0;
        noteCycles_ = 0.0;
        noteWhole_ = 0.0;
        release_ = -1.0;
        seed_ = seed;
    }

    // The newest note let go: an Envelope plays on from its sustain to its end.
    void release() noexcept HBA_NONBLOCKING {
        if (release_ < 0.0)
            release_ = note_;
    }

    // One sample at host sample period `dt`: the song's position in quarter notes while the host plays
    // (`songPpq`), else the song clock runs on from where it was at `quartersPerSample`, the host tempo.
    // Returns the shape's value at the position `t` reads.
    double process(const LaneTime& t, LfoShape shape, const hba::dsp::Curve& curve, int lane, bool playing,
                   double songPpq, double quartersPerSample, double dt) noexcept HBA_NONBLOCKING {
        song_ = playing ? songPpq : song_ + quartersPerSample;
        // The note clocks read the time of this sample, then move on: a note's first sample is its start.
        const double note = note_, noteSec = noteSec_, noteCycles = noteCycles_, noteWhole = noteWhole_;
        note_ += quartersPerSample;
        noteSec_ += dt;
        advance(noteCycles_, noteWhole_, t.hz, dt);
        // The free clock moves on, then reads (as HBA-2X9's free LFOs always have).
        freeSec_ += dt;
        advance(freeCycles_, freeWhole_, t.hz, dt);

        const bool drift = shape == LfoShape::drift;
        const double offset = t.phaseDeg / 360.0;
        switch (t.mode) {
        case LfoMode::sync:
        case LfoMode::retrig:
            clock_ = t.mode == LfoMode::sync ? song_ : note;
            position_ = hba::dsp::laneSwingWarp(clock_, t.swing) / t.quarters + offset;
            break;
        case LfoMode::oneShot: {
            clock_ = note;
            hba::dsp::LaneConfig cfg;
            cfg.phaseDeg = t.phaseDeg;
            cfg.sustain = t.sustain;
            cfg.loop = t.loop;
            hba::dsp::LaneClock at;
            at.notePpq = note;
            at.releasePpq = release_;
            position_ = hba::dsp::laneOneShotPhase(cfg, t.quarters, at);
            break;
        }
        case LfoMode::freeRun:
            clock_ = freeSec_;
            // The whole cycles only for Drift: the rest read the fraction as it is, bit for bit.
            position_ = (drift ? freeWhole_ + freeCycles_ : freeCycles_) + offset;
            break;
        case LfoMode::freeRetrig:
            clock_ = noteSec;
            position_ = (drift ? noteWhole + noteCycles : noteCycles) + offset;
            break;
        }
        played_ = hba::dsp::laneModeRetriggers(t.mode) ? seed_ : 0U;
        const auto target = hba::dsp::laneShapeValue(shape, curve, position_, lane, played_);
        return transition_.play(t, freeSec_, target, t.restarts() && noteSec == 0.0);
    }

    // The value at `cycles` further on from where it last read: the Uni 4x LFO spread.
    double valueAt(double cycles, LfoShape shape, const hba::dsp::Curve& curve, int lane, double previous,
                   bool fresh) const noexcept HBA_NONBLOCKING {
        const auto target = hba::dsp::laneShapeValue(shape, curve, position_ + cycles, lane, played_);
        return fresh ? target : transition_.blend(previous, target);
    }

    LaneTime playedTime(LaneTime time) const noexcept HBA_NONBLOCKING {
        if (!time.tempo())
            time.origin = {clock_, position_ - time.phaseDeg / 360.0};
        return time;
    }

    double phase() const noexcept HBA_NONBLOCKING { return position_ - std::floor(position_); }
    double clock() const noexcept HBA_NONBLOCKING { return clock_; }

  private:
    static void advance(double& fraction, double& whole, double hz, double dt) noexcept HBA_NONBLOCKING {
        fraction += hz * dt;
        if (fraction >= 1.0) {
            const double wrap = std::floor(fraction);
            whole += wrap;
            fraction -= wrap;
        }
    }

    double song_ = 0.0;                         // quarter notes
    double note_ = 0.0, noteSec_ = 0.0;         // since the newest note, at the next sample
    double release_ = -1.0;                     // note quarters at its release; negative while held
    double noteCycles_ = 0.0, noteWhole_ = 0.0; // Free R's cycles since the note, at the next sample
    double freeSec_ = 0.0;                      // since the engine started
    double freeCycles_ = 0.0, freeWhole_ = 0.0; // Free's cycles
    std::uint32_t seed_ = 0, played_ = 0;
    double clock_ = 0.0, position_ = 0.0;
    hba::dsp::LaneTransition transition_{};
};

inline double sampleWave(const detail::WavetableBank& wtBank, const detail::UserWavetable* userWt, int bank,
                         double phase, double morph01, double dt) noexcept HBA_NONBLOCKING {
    if (bank == 16 && userWt != nullptr && userWt->valid)
        return userWt->sample(phase, morph01, dt);
    const std::size_t safeBank = (bank == 16) ? std::size_t{8} : static_cast<std::size_t>(std::clamp(bank, 0, 15));
    return wtBank.sample(safeBank, phase, morph01, dt);
}

// Classic VA's and TZ-FM's laws, which the oscillator plays and its picture draws.
inline double vaPulseWidth(double shape01) noexcept HBA_NONBLOCKING {
    return std::clamp(0.08 + 0.84 * shape01, 0.08, 0.92);
}
inline constexpr double kVaPulseLevel = 0.62; // of the difference of two saws a pulse width apart

inline double tzfmRatio(double morph01) noexcept HBA_NONBLOCKING {
    constexpr std::array<double, 7> kRatios{1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 7.0};
    const double rPos = std::clamp(morph01, 0.0, 1.0) * static_cast<double>(kRatios.size() - 1u);
    const auto r0 = static_cast<std::size_t>(std::floor(rPos));
    const std::size_t r1 = std::min(r0 + 1u, kRatios.size() - 1u);
    const double rf = rPos - static_cast<double>(r0);
    return kRatios[r0] + rf * (kRatios[r1] - kRatios[r0]);
}
inline double tzfmIndex(double shape01) noexcept HBA_NONBLOCKING { return 0.25 + 7.5 * shape01 * shape01; }

// One point of an oscillator's single-cycle shape for display (no band-limiting, no unison sum).
// `voicePos` is a swarm voice's position in [-1, 1]; it only matters to the Hyper modes.
inline double oscPreviewSample(const detail::WavetableBank& wtBank, const detail::UserWavetable* userWt, OscMode mode,
                               int bank, double ph, double morph01, double shape01, double detune01,
                               double voicePos) noexcept HBA_NONBLOCKING {
    double v = 0.0;
    switch (mode) {
    case OscMode::classicVa: {
        const double saw = 2.0 * ph - 1.0;
        const double p2 = ph + vaPulseWidth(shape01);
        const double pulse = (saw - (2.0 * (p2 - std::floor(p2)) - 1.0)) * kVaPulseLevel;
        const double tri = 1.0 - 4.0 * std::abs(ph - 0.5);
        const double sine = std::sin(hba::dsp::kTwoPi * ph);
        const int b = bank & 3;
        if (b == 0)
            v = saw * (1.0 - morph01) + pulse * morph01;
        else if (b == 1)
            v = pulse * (1.0 - morph01) + tri * morph01;
        else if (b == 2)
            v = tri * (1.0 - morph01) + sine * morph01;
        else
            v = sine * (1.0 - morph01) + saw * morph01;
        break;
    }
    case OscMode::wavetable:
        v = sampleWave(wtBank, userWt, bank, ph, morph01, 0.002);
        break;
    case OscMode::wavePwm: {
        const double pw = std::clamp(0.06 + 0.88 * shape01, 0.06, 0.94);
        v = 0.78 * (sampleWave(wtBank, userWt, bank, ph, morph01, 0.002) -
                    sampleWave(wtBank, userWt, bank, ph + pw, morph01, 0.002));
        break;
    }
    case OscMode::formant:
    case OscMode::grainComplex: {
        const bool isGrain = (mode == OscMode::grainComplex);
        const double ratio = isGrain ? std::exp2(3.8 * (shape01 - 0.18)) : std::exp2(3.4 * (shape01 - 0.22));
        const double duty = isGrain ? std::clamp(0.95 - 0.62 * detune01, 0.25, 0.95) : 0.85;
        const double phB = (ph + 0.5) - std::floor(ph + 0.5);
        const double wA = ph < duty ? (0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * ph / duty)) : 0.0;
        const double wB = phB < duty ? (0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * phB / duty)) : 0.0;
        v = 0.85 * (wA * sampleWave(wtBank, userWt, bank, (ph / duty) * ratio, morph01, 0.004) +
                    wB * sampleWave(wtBank, userWt, bank, (phB / duty) * ratio, morph01, 0.004));
        break;
    }
    case OscMode::tzfm: {
        const double ratio = tzfmRatio(morph01);
        const double tzPh =
            ph + (tzfmIndex(shape01) / (hba::dsp::kTwoPi * ratio)) * (1.0 - std::cos(hba::dsp::kTwoPi * ratio * ph));
        v = sampleWave(wtBank, userWt, bank, tzPh, 0.35 * morph01, 0.003);
        break;
    }
    case OscMode::hyperSaw:
    case OscMode::hyperPulse: {
        // One voice of the swarm, as VoiceOscillator shapes it (without the band-limiting steps).
        const double pv = ph - std::floor(ph);
        const auto second = [pv](double pw) noexcept HBA_NONBLOCKING {
            double pv2 = pv + pw;
            if (pv2 >= 1.0)
                pv2 -= 1.0;
            return 2.0 * pv2 - 1.0;
        };
        v = 2.0 * pv - 1.0;
        if (mode == OscMode::hyperPulse) {
            const double basePw = std::clamp(0.08 + 0.84 * shape01, 0.08, 0.92);
            v = (v - second(std::clamp(basePw + voicePos * 0.22 * morph01, 0.07, 0.93))) * 0.72;
        } else {
            const double pwMix = std::clamp((shape01 - 0.5) * 2.0, -1.0, 1.0);
            if (std::abs(pwMix) > 0.02) {
                const double pulse = (v - second(std::clamp(0.5 + 0.38 * pwMix, 0.12, 0.88))) * 0.65;
                const double blend = std::abs(pwMix) * 0.75;
                v = v * (1.0 - blend) + pulse * blend;
            }
        }
        break;
    }
    }
    return v;
}

// Multi-mode stereo oscillator: HyperSaw, Classic VA, IFFT Wavetable, WavePWM, Formant, HyperPulse, Grain Complex, TZFM
class VoiceOscillator {
  public:
    static constexpr int kMaxHyperSaws = 9;
    // Classic VA's triangle integrates a band-limited square through a leak (so it cannot drift): a one-pole
    // whose corner is here at every rate, where it sat at the default engine rate (48 kHz at 2x).
    static constexpr double kTriangleLeakHz = 61.238;

    void reset(std::uint32_t seed) noexcept HBA_NONBLOCKING {
        rng_.seed(seed);
        mainPhase_ = 0.0;
        triState_ = 0.0;
        tzPhaseL_ = 0.0;
        tzPhaseR_ = 0.25;
        tzModPhase_ = 0.0;
        for (double& ph : hyperPhase_)
            ph = rng_.nextUnit();
    }

    void retrigger(bool freeHyperPhases) noexcept HBA_NONBLOCKING {
        mainPhase_ = 0.0;
        triState_ = 0.0;
        tzPhaseL_ = 0.0;
        tzPhaseR_ = freeHyperPhases ? rng_.nextUnit() : 0.0;
        tzModPhase_ = 0.0;
        if (freeHyperPhases) {
            for (double& ph : hyperPhase_)
                ph = rng_.nextUnit();
        }
    }

    // Returns how many samples ago the cycle began, negative where it begins within the next, or Restart::kNone.
    // `syncAgo` is that of the oscillator this one is synced to, or kNone.
    double process(const detail::WavetableBank& wtBank, const detail::UserWavetable* userWt, OscMode mode, int waveBank,
                   double freqHz, double sampleRate, double density, double detune01, double spread01, double morph01,
                   double shape01, double phaseMod, double syncAgo, double& outL,
                   double& outR) noexcept HBA_NONBLOCKING {
        const double dt = std::clamp(freqHz / sampleRate, 1.0e-6, 0.45);
        const bool restarts = syncAgo >= 0.0 && syncAgo < 1.0;
        double cycleAgo = Restart::kNone;

        const Restart restart{syncAgo, mainPhase_ + (1.0 - syncAgo) * dt};
        if (restarts) {
            mainPhase_ = std::clamp(syncAgo * dt, 0.0, 0.9999);
        } else {
            mainPhase_ += dt;
            if (mainPhase_ >= 1.0) {
                mainPhase_ -= std::floor(mainPhase_);
                cycleAgo = std::clamp(mainPhase_ / dt, 0.0, 0.9999);
            } else if (mainPhase_ + dt >= 1.0) {
                cycleAgo = (mainPhase_ - 1.0) / dt;
            }
        }

        const double phMod = mainPhase_ + phaseMod;
        const double phWrapped = phMod - std::floor(phMod);
        // Plays a wave that `at` reads at any phase, its restart by hard sync band-limited.
        const auto play = [&](const auto& at) noexcept HBA_NONBLOCKING {
            Sides s = at(phWrapped);
            if (restart.nearby()) {
                const double from = restart.reached + phaseMod;
                const Sides edge =
                    restartResidue(at(from - dt), at(from), at(phaseMod), at(phaseMod + dt), restart.ago);
                s.left += edge.left;
                s.right += edge.right;
            }
            outL = s.left;
            outR = s.right;
        };

        switch (mode) {
        case OscMode::hyperSaw:
        case OscMode::hyperPulse: {
            const bool isPulseSwarm = (mode == OscMode::hyperPulse);
            const double dens = std::clamp(density, 1.0, 9.0);
            const double spread = std::clamp(spread01, 0.0, 1.0);
            const double pwMix = std::clamp((shape01 - 0.5) * 2.0, -1.0, 1.0);

            if (dens != hyperDens_ || detune01 != hyperDetune_ || spread != hyperSpread_) {
                hyperDens_ = dens;
                hyperDetune_ = detune01;
                hyperSpread_ = spread;
                const double span = hba::dsp::hyperSpreadSpan(dens);
                const double detCurve = hba::dsp::hyperDetuneCurve(detune01);
                constexpr double kMaxSemi = 0.56;
                const int nFull = static_cast<int>(std::floor(dens));
                const double frac = dens - static_cast<double>(nFull);
                hyperActive_ = std::min(kMaxHyperSaws, frac > 1.0e-4 ? (nFull + 1) : nFull);
                constexpr std::array<double, kMaxHyperSaws> kRingSign{0.0, 1.0, -1.0, 2.0, -2.0, 3.0, -3.0, 4.0, -4.0};
                const double denom = std::max(1.0, (dens - 1.0) * 0.5);
                for (int i = 0; i < hyperActive_; ++i) {
                    const auto idx = static_cast<std::size_t>(i);
                    const double wVoice = (i == nFull && frac > 1.0e-4) ? frac : 1.0;
                    const double normPos = (hyperActive_ > 1) ? (kRingSign[idx] / denom) : 0.0;
                    const double semi = normPos * 0.5 * span * detCurve * kMaxSemi;
                    hyperNormPos_[idx] = normPos;
                    hyperDetuneRatio_[idx] = std::exp2(semi / 12.0);
                    const double pan = (i == 0) ? 0.0 : (std::clamp(normPos, -1.0, 1.0) * spread);
                    const double angle = (pan + 1.0) * (0.25 * hba::dsp::kPi);
                    hyperGainL_[idx] = wVoice * std::cos(angle) * 1.41421356;
                    hyperGainR_[idx] = wVoice * std::sin(angle) * 1.41421356;
                }
                hyperNormGain_ = 0.72 * hba::dsp::hyperRmsGain(dens);
            }

            double sumL = 0.0;
            double sumR = 0.0;

            for (int i = 0; i < hyperActive_; ++i) {
                const auto idx = static_cast<std::size_t>(i);
                const double normPos = hyperNormPos_[idx];
                const double vDt = std::clamp(dt * hyperDetuneRatio_[idx], 1.0e-6, 0.45);

                double& p = hyperPhase_[idx];
                const Restart sawRestart{syncAgo, p + (1.0 - syncAgo) * vDt};
                if (restarts) {
                    p = std::clamp(syncAgo * vDt, 0.0, 0.9999);
                } else {
                    p += vDt;
                    if (p >= 1.0)
                        p -= std::floor(p);
                }

                const double pv = (p + phaseMod) - std::floor(p + phaseMod);
                double saw = (2.0 * pv - 1.0) + sawResidue(pv, vDt, phaseMod, sawRestart);

                if (isPulseSwarm) {
                    // True 9-voice Hyper-Pulse (@05D435): per-voice modulated PWM with morph-driven PW spread!
                    const double basePw = std::clamp(0.08 + 0.84 * shape01, 0.08, 0.92);
                    const double pwOff = normPos * 0.22 * morph01;
                    const double pw = std::clamp(basePw + pwOff, 0.07, 0.93);
                    double pv2 = pv + pw;
                    if (pv2 >= 1.0)
                        pv2 -= 1.0;
                    const double saw2 = (2.0 * pv2 - 1.0) + sawResidue(pv2, vDt, phaseMod + pw, sawRestart);
                    saw = (saw - saw2) * 0.72;
                } else if (std::abs(pwMix) > 0.02) {
                    const double pw = std::clamp(0.5 + 0.38 * pwMix, 0.12, 0.88);
                    double pv2 = pv + pw;
                    if (pv2 >= 1.0)
                        pv2 -= 1.0;
                    const double saw2 = (2.0 * pv2 - 1.0) + sawResidue(pv2, vDt, phaseMod + pw, sawRestart);
                    const double pulse = (saw - saw2) * 0.65;
                    const double blend = std::abs(pwMix);
                    saw = saw * (1.0 - blend * 0.75) + pulse * (blend * 0.75);
                }

                sumL += saw * hyperGainL_[idx];
                sumR += saw * hyperGainR_[idx];
            }

            outL = sumL * hyperNormGain_;
            outR = sumR * hyperNormGain_;
            return cycleAgo;
        }

        case OscMode::classicVa: {
            const double pw = vaPulseWidth(shape01);
            const double sawEdge = sawResidue(phWrapped, dt, phaseMod, restart);
            const double saw = (2.0 * phWrapped - 1.0) + sawEdge;
            double p2 = phWrapped + pw;
            if (p2 >= 1.0)
                p2 -= 1.0;
            const double pulse =
                (saw - ((2.0 * p2 - 1.0) + sawResidue(p2, dt, phaseMod + pw, restart))) * kVaPulseLevel;
            double sine = std::sin(hba::dsp::kTwoPi * phWrapped);
            if (restart.nearby())
                sine += (std::sin(hba::dsp::kTwoPi * phaseMod) -
                         std::sin(hba::dsp::kTwoPi * (restart.reached + phaseMod))) *
                        stepResidue(restart.ago);
            const double sq = (phWrapped < 0.5 ? 1.0 : -1.0) - sawEdge +
                              sawResidue(cyclePart(phWrapped + 0.5), dt, phaseMod + 0.5, restart);
            if (sampleRate != leakRate_) {
                leakRate_ = sampleRate;
                triLeak_ = std::exp(-hba::dsp::kTwoPi * kTriangleLeakHz / sampleRate);
            }
            triState_ = triLeak_ * triState_ + (4.0 * dt) * sq;
            const double tri = std::clamp(triState_, -1.2, 1.2);

            double s = saw;
            const int bank = waveBank & 3;
            if (bank == 0)
                s = saw * (1.0 - morph01) + pulse * morph01;
            else if (bank == 1)
                s = pulse * (1.0 - morph01) + tri * morph01;
            else if (bank == 2)
                s = tri * (1.0 - morph01) + sine * morph01;
            else
                s = sine * (1.0 - morph01) + saw * morph01;

            outL = outR = s * 0.82;
            return cycleAgo;
        }

        case OscMode::wavetable: {
            const auto at = [&](double phase) noexcept HBA_NONBLOCKING {
                const double s = sampleWave(wtBank, userWt, waveBank, phase, morph01, dt) * 1.05;
                return Sides{s, s};
            };
            play(at);
            return cycleAgo;
        }

        case OscMode::wavePwm: {
            const double pw = std::clamp(0.06 + 0.88 * shape01, 0.06, 0.94);
            const auto at = [&](double phase) noexcept HBA_NONBLOCKING {
                const double a = sampleWave(wtBank, userWt, waveBank, phase, morph01, dt);
                const double b = sampleWave(wtBank, userWt, waveBank, phase + pw, morph01, dt);
                const double s = (a - b) * 0.78;
                return Sides{s, s};
            };
            play(at);
            return cycleAgo;
        }

        case OscMode::formant: {
            // Decoupled morph01 (wavetable frame) + shape01 (formant frequency ratio 0.6x..6.3x)
            const double formantRatio = std::exp2(3.4 * (shape01 - 0.22));
            const double duty = 0.85;
            const double fDt = std::clamp(dt * formantRatio, 1.0e-6, 0.45);

            const double sp = std::clamp(spread01, 0.0, 1.0) * 0.35;

            const auto at = [&](double phase) noexcept HBA_NONBLOCKING {
                const double phA = cyclePart(phase);
                const double phB = cyclePart(phase + 0.5);
                const double gPhaseA = (phA / duty) * formantRatio;
                const double gPhaseB = (phB / duty) * formantRatio;

                const double winA = phA < duty ? (0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * phA / duty)) : 0.0;
                const double winB = phB < duty ? (0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * phB / duty)) : 0.0;

                const double sA = winA * sampleWave(wtBank, userWt, waveBank, gPhaseA, morph01, fDt);
                const double sB = winB * sampleWave(wtBank, userWt, waveBank, gPhaseB, morph01, fDt);
                return Sides{(sA * (1.0 + sp) + sB * (1.0 - sp)) * 0.92, (sA * (1.0 - sp) + sB * (1.0 + sp)) * 0.92};
            };
            play(at);
            return cycleAgo;
        }

        case OscMode::grainComplex: {
            // Grain Complex: dual 180-deg staggered Hann-windowed pulsar grains with
            // decoupled morph (table frame), shape (formant ratio 0.6x..9x), detune (grain compression/duty), spread!
            const double formantRatio = std::exp2(3.8 * (shape01 - 0.18));
            const double duty = std::clamp(0.95 - 0.62 * detune01, 0.25, 0.95);
            const double fDt = std::clamp(dt * formantRatio / duty, 1.0e-6, 0.45);
            const double stereoShift = 0.18 * std::clamp(spread01, 0.0, 1.0);

            const auto at = [&](double phase) noexcept HBA_NONBLOCKING {
                const double phA = cyclePart(phase);
                const double phB = cyclePart(phase + 0.5);
                const double winA = phA < duty ? (0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * phA / duty)) : 0.0;
                const double winB = phB < duty ? (0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * phB / duty)) : 0.0;

                const double gPhaseA = (phA / duty) * formantRatio;
                const double gPhaseB = (phB / duty) * formantRatio;

                const double sAL = winA * sampleWave(wtBank, userWt, waveBank, gPhaseA, morph01, fDt);
                const double sBL = winB * sampleWave(wtBank, userWt, waveBank, gPhaseB, morph01, fDt);
                const double sAR = winA * sampleWave(wtBank, userWt, waveBank, gPhaseA + stereoShift, morph01, fDt);
                const double sBR = winB * sampleWave(wtBank, userWt, waveBank, gPhaseB - stereoShift, morph01, fDt);
                return Sides{(sAL + sBL) * 0.95, (sAR + sBR) * 0.95};
            };
            play(at);
            return cycleAgo;
        }

        case OscMode::tzfm: {
            // True Linear Through-Zero FM (zero pitch drift under extreme modulation!)
            const double ratio = tzfmRatio(morph01);
            const double modIndex = tzfmIndex(shape01);
            const double detRatio = std::exp2(0.08 * hba::dsp::hyperDetuneCurve(detune01) / 12.0);
            const double w = std::clamp(spread01, 0.0, 1.0);

            // Moves the carriers `samples` on and returns how far each goes in one.
            const auto advance = [&](double samples) noexcept HBA_NONBLOCKING {
                tzModPhase_ = cyclePart(tzModPhase_ + samples * dt * ratio);
                const double sway = 1.0 + modIndex * std::sin(hba::dsp::kTwoPi * tzModPhase_);
                const Sides move{std::clamp(dt * sway, -0.42, 0.42), std::clamp(dt * detRatio * sway, -0.42, 0.42)};
                tzPhaseL_ = cyclePart(tzPhaseL_ + samples * move.left);
                tzPhaseR_ = cyclePart(tzPhaseR_ + samples * move.right);
                return move;
            };
            // Lookup through selected wavetable bank (including User WAV!) so TZFM morphs across all 17 banks!
            const auto at = [&](double phaseL, double phaseR) noexcept HBA_NONBLOCKING {
                const double carL = sampleWave(wtBank, userWt, waveBank, phaseL + phaseMod, 0.35 * morph01, dt);
                const double carR = sampleWave(wtBank, userWt, waveBank, phaseR + phaseMod, 0.35 * morph01, dt);
                const double mid = 0.5 * (carL + carR);
                const double side = 0.5 * (carL - carR) * w;
                return Sides{(mid + side) * 1.05, (mid - side) * 1.05};
            };
            Sides edge;
            if (restart.nearby()) {
                const double mod = tzModPhase_, left = tzPhaseL_, right = tzPhaseR_;
                const Sides move = advance(1.0 - syncAgo);
                edge = restartResidue(at(tzPhaseL_ - move.left, tzPhaseR_ - move.right), at(tzPhaseL_, tzPhaseR_),
                                      at(0.0, 0.0), at(dt, dt * detRatio), syncAgo);
                tzModPhase_ = mod;
                tzPhaseL_ = left;
                tzPhaseR_ = right;
            }
            if (restarts) {
                tzModPhase_ = tzPhaseL_ = tzPhaseR_ = 0.0;
                advance(syncAgo);
            } else {
                advance(1.0);
            }
            const Sides s = at(tzPhaseL_, tzPhaseR_);
            outL = s.left + edge.left;
            outR = s.right + edge.right;
            return cycleAgo;
        }
        }
        outL = outR = 0.0;
        return cycleAgo;
    }

  private:
    double mainPhase_ = 0.0;
    double triState_ = 0.0;
    double triLeak_ = 0.996, leakRate_ = 0.0;
    double tzPhaseL_ = 0.0;
    double tzPhaseR_ = 0.25;
    double tzModPhase_ = 0.0;
    std::array<double, kMaxHyperSaws> hyperPhase_{};
    double hyperDens_ = -1.0;
    double hyperDetune_ = -1.0;
    double hyperSpread_ = -1.0;
    int hyperActive_ = 1;
    double hyperNormGain_ = 0.72;
    std::array<double, kMaxHyperSaws> hyperNormPos_{};
    std::array<double, kMaxHyperSaws> hyperDetuneRatio_{};
    std::array<double, kMaxHyperSaws> hyperGainL_{};
    std::array<double, kMaxHyperSaws> hyperGainR_{};
    hba::dsp::XorShift32 rng_{0x13579BDFu};
};

struct Voice {
    bool active = false;
    bool gate = false;
    bool sustained = false;
    int note = 60;
    int unisonSlot = 0;
    float velocity = 1.0f;
    double playedVelocity = 1.0; // a fresh note's own; one that carries the voice on is eased to
    std::uint64_t age = 0;

    double currentPitchMidi = 60.0;
    double targetPitchMidi = 60.0;
    // The glide under way: where it set out from and how far along it is, as a share of the glide time
    // (vl::glideProgressAt). Advanced as a share, so a glide time that moves mid-glide bends it smoothly.
    double glideFromMidi = 60.0;
    double glidePhase = 1.0;
    double unisonDetuneFactor = 0.0;
    double unisonPan = 0.0;
    double unisonLfoOffset = 0.0;
    std::array<double, 2> spreadValues{};
    bool freshSpread = true;
    double unisonGain = 1.0;
    bool monoPunchMode = false;
    double subPhase = 0.0;
    double punchEnv = 0.0;
    double lastEnvFilt = 0.0;

    // MPE: the member channel (2..16) the note came on, or 0 for none. A member note follows its channel's bend
    // (semitones), pressure and slide (0..1, centred at 0.5) while its key is held, each smoothed per voice; let go,
    // it keeps the last it had, so a channel the controller hands to a new note does not move its release.
    struct Expression {
        double bend = 0.0, pressure = 0.0, slide = 0.5;
    };
    int channel = 0;
    Expression expressionTarget{};
    Expression expression{};
    // What moved the voice last sample: its pressure, slide (-1..1), bend on top of the channel-wide bend (semitones)
    // and Bend source. A voice handed from one channel to another while it sounds (Mono, Legato) eases from these to
    // what it now follows, by `ease`, rather than stepping.
    struct Felt {
        double pressure = 0.0, slide = 0.0, bend = 0.0, wheel = 0.0;
    };
    Felt felt{};
    Felt ease{};
    bool handed = false; // `ease` is taken from `felt` on the voice's next sample
    bool easing = false;

    // Matrix modulation of what a voice reads before its matrix runs (its envelopes and glide):
    // taken from the previous sample, and cleared when the voice starts a new note.
    struct HeldMods {
        double ampA = 0.0, ampD = 0.0, ampS = 0.0, ampR = 0.0; // octaves of time; sustain in level
        double fltA = 0.0, fltD = 0.0, fltS = 0.0, fltR = 0.0;
        double glide = 0.0; // seconds
    } held{};

    VoiceOscillator osc1{};
    VoiceOscillator osc2{};
    // The two filter slots (hba/dsp/filter.h): a channel each, and each slot's coefficients shared by both.
    hba::dsp::Filter filt1L{};
    hba::dsp::Filter filt1R{};
    hba::dsp::Filter filt2L{};
    hba::dsp::Filter filt2R{};
    hba::dsp::FilterCoefs filt1Coefs{};
    hba::dsp::FilterCoefs filt2Coefs{};
    hba::dsp::SvfState ser6L{};
    hba::dsp::SvfState ser6R{};
    hba::dsp::SvfCoefs ser6Coefs{};
    double ser6Hz = -1.0;
    double ser6Q = -1.0;
    double ser6Rate = -1.0;
    detail::ChannelSaturator satL{};
    detail::ChannelSaturator satR{};
    detail::AdsrEnvelope ampEnv{};
    detail::AdsrEnvelope filtEnv{};
    hba::dsp::XorShift32 noiseRng{0xCAFEBABEu};

    // What the pitch, cutoff and detune laws gave last, kept while nothing moves them.
    hba::dsp::LastExp2 osc1Ratio{}, osc2Ratio{}, subRatio{}, cutoff1Ratio{}, cutoff2Ratio{};
    hba::dsp::LastValue<> detuneCurve{};

    void prepare(double osRate, std::uint32_t seed) {
        satL.prepare(osRate);
        satR.prepare(osRate);
        filt1L.prepare(osRate);
        filt1R.prepare(osRate);
        filt2L.prepare(osRate);
        filt2R.prepare(osRate);
        reset(seed);
    }

    // Sets out for a new pitch from wherever the voice is now (set currentPitchMidi first for a voice that
    // starts somewhere else).
    void glideTo(double targetMidi) noexcept HBA_NONBLOCKING {
        targetPitchMidi = targetMidi;
        glideFromMidi = currentPitchMidi;
        glidePhase = 0.0;
    }

    // One step of the glide, `dt` seconds on, over a glide time of `seconds`.
    void advanceGlide(double dt, double seconds) noexcept HBA_NONBLOCKING {
        glidePhase = seconds > kGlideMinSeconds ? std::min(1.0, glidePhase + dt / seconds) : 1.0;
        const double p = glideProgressAt(glidePhase, 1.0);
        currentPitchMidi = p >= 1.0 ? targetPitchMidi : glideFromMidi + (targetPitchMidi - glideFromMidi) * p;
    }

    void reset(std::uint32_t seed) noexcept HBA_NONBLOCKING {
        active = false;
        gate = false;
        sustained = false;
        subPhase = 0.0;
        punchEnv = 0.0;
        lastEnvFilt = 0.0;
        channel = 0;
        expressionTarget = {};
        expression = {};
        felt = {};
        ease = {};
        handed = false;
        easing = false;
        osc1.reset(seed ^ 0x11111111u);
        osc2.reset(seed ^ 0x22222222u);
        filt1L.reset(seed ^ 0x33333333u);
        filt1R.reset(seed ^ 0x44444444u);
        filt2L.reset(seed ^ 0x55555555u);
        filt2R.reset(seed ^ 0x66666666u);
        ser6L.reset();
        ser6R.reset();
        satL.reset();
        satR.reset();
        ampEnv.reset();
        filtEnv.reset();
        noiseRng.seed(seed ^ 0x77777777u);
    }
};

} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int osFactor = 2;
    double osRate = 96000.0;
    bool firstBlock = true;

    const detail::WavetableBank& wtBank = detail::sharedWavetableBank();
    std::array<detail::UserWavetable, 3> userWtSlots_{};
    std::atomic<int> activeUserWt_{-1};
    int nextUserWtWrite_ = 0;
    hba::dsp::FilterRate filterRate{}; // what the filters need of the oversampled rate
    std::array<Voice, kMaxVoices> voices{};
    std::uint64_t noteCounter = 0;

    // Lock-free bit-packed Touch Play payload: [active:1 | chord:2 | midi:7]
    static std::uint64_t packTouch(bool active, int midiNote, int chordMode) noexcept HBA_NONBLOCKING {
        const auto a = static_cast<std::uint64_t>(active ? 1u : 0u);
        const auto c = static_cast<std::uint64_t>(std::clamp(chordMode, 0, 3));
        const auto n = static_cast<std::uint64_t>(std::clamp(midiNote, 24, 96));
        return a | (c << 1) | (n << 3);
    }
    std::atomic<std::uint64_t> touchPacked{packTouch(false, 48, 0)};
    bool touchWasActive = false;
    bool lastTouchMono = false;
    int lastTouchChordMode = -1;
    int lastTouchMidiNote = -1;
    std::array<int, 4> touchNotes{-1, -1, -1, -1};
    int touchNoteCount = 0;

    const detail::UserWavetable* currentUserWt() const noexcept HBA_NONBLOCKING {
        const int idx = activeUserWt_.load(std::memory_order_acquire);
        if (idx < 0 || idx >= static_cast<int>(userWtSlots_.size()))
            return nullptr;
        return &userWtSlots_[static_cast<std::size_t>(idx)];
    }

    double pitchBendSt = 0.0;
    double pitchBendRangeSt = 2.0;
    double modWheel = 0.0;
    double aftertouch = 0.0;
    double timbre = 0.5;

    // MPE: each member channel's latest bend, pressure and slide (index 2..16), which a note on it starts from.
    std::array<Voice::Expression, 17> channelExpression{};
    double memberBendRangeSt = 48.0;
    // Per oversampled sample: a member note's bend and pressure smooth as the channel-wide ones do; its slide too.
    double bendCoef = 1.0, pressureCoef = 1.0, slideCoef = 1.0, velocityCoef = 1.0;
    // The same per engine sample, for what the shared destinations follow.
    double sharedBendCoef = 1.0, sharedPressureCoef = 1.0;

    // The newest voice's per-voice sources and the LFOs' last values, a sample old: what the
    // shared destinations (LFO rate and depth, the effects, the mono crossover) follow. The newest held key
    // brings its own pressure, slide and bend if it is on a member channel (`member`, `age` naming the note);
    // otherwise they follow the channel-wide ones.
    struct LeadSources {
        double velocity = 0.0, key = 0.0, ampEnv = 0.0, filtEnv = 0.0;
        bool member = false;
        std::uint64_t age = 0;
        double pressure = 0.0, slide = 0.0, bend = 0.0;
    } lead{};
    // The pressure, slide and Bend the shared destinations were last moved by (in `felt`'s pressure, slide and
    // wheel), the note they follow (its age; 0 for the channel-wide controls), and the easing from what they
    // followed before, so a held member note taking over or letting go moves them without a step.
    Voice::Felt sharedFelt{}, sharedEase{};
    std::uint64_t sharedFollows = 0;
    bool sharedEasing = false;
    double prevL1 = 0.0, prevL2 = 0.0;
    bool sustainDown = false;
    // MPE: each member channel's own pedal (index 2..16), which holds only that channel's notes.
    std::array<bool, 17> channelSustain{};
    int lastNote = 60;
    int monoHeldCount = 0;
    std::array<int, 16> monoStack{};
    std::array<int, 16> monoChannel{}; // each held note's member channel, 0 for none

    Lfo lfo1{};
    Lfo lfo2{};
    // The note the LFOs follow, the newest, while its key (or the pedal) holds it; -1 once it is let go.
    int lfoNote = -1;
    int lfoChannel = 0;
    bool lfoReleaseOnPedal = false;
    LfoCurves customCurves = defaultLfoCurves();
    ModMatrix modMatrix = defaultModMatrix();
    // Each slot's response map, rebuilt only when the slot's map or its source's polarity changes: the matrix
    // is read every sample, and MapTable plays exactly what the editor draws at a table's cost. Straight (the
    // source as it is) while empty.
    std::array<hba::dsp::MapTable, kModSlotCount> modMaps{};
    // White noise is drawn per sample at the engine rate; this keeps its level per hertz the same at every
    // rate (what it is at 48 kHz at 2x), so the oversampling factor does not change how loud it is.
    double noiseGain = 0.55;

    // Single summed stereo decimator + separate direct mono sub decimator
    hba::dsp::Decimator decimatorL{};
    hba::dsp::Decimator decimatorR{};
    hba::dsp::Decimator decimatorDirectSub{};
    // Editor stage taps: decimated like the audio so the display shows no aliases the output lacks.
    std::array<hba::dsp::Decimator, kStageTapCount - 1> tapDecimators{};
    std::uint64_t tapReads = 0;
    int tapIdleSamples = 0;
    bool tapsOn = false;

    hba::dsp::CharacterStage character{};
    detail::StereoPhaser6 phaser{};
    detail::StereoChorus chorus{};
    detail::StereoDelay delay{};
    detail::ModFdnReverb4 reverb{};
    hba::dsp::Lr4Split monoSplitL{};
    hba::dsp::Lr4Split monoSplitR{};
    hba::dsp::SvfCoefs monoSplitCoefs{};
    double monoSplitHz = -1.0;
    double monoSplitRate = -1.0;
    hba::dsp::Limiter limiter{};

    Smoother smCutoff1{}, smCutoff2{}, smRes1{}, smRes2{}, smDrive{}, smFilterBal{};
    Smoother smHyperDetune{}, smHyperDensity{}, smHyperSpread{}, smWtMorph{}, smOsc1Shape{};
    Smoother smOscBalance{}, smSubLevel{}, smNoiseLevel{}, smSync{}, smFm{}, smRing{}, smOutputGain{}, smMonoSubHz{};
    std::array<Smoother, kMacroCount> smMacro{};
    Smoother smPitchBend{}, smModWheel{}, smAftertouch{};

    TelemetrySnapshot snap{};
    StageScope stageScope{};
    float meterPeakL = 0.0f;
    float meterPeakR = 0.0f;

    PlayMode cachedPlayMode = PlayMode::poly16;
    hba::dsp::TuningTable tuning = hba::dsp::TuningTable::equal12();

    void snapSmoothers(const Params& params) noexcept HBA_NONBLOCKING {
        smCutoff1.snap(static_cast<double>(params[ParamId::cutoff1]));
        smCutoff2.snap(static_cast<double>(params[ParamId::cutoff2]));
        smRes1.snap(static_cast<double>(params[ParamId::res1]));
        smRes2.snap(static_cast<double>(params[ParamId::res2]));
        smDrive.snap(static_cast<double>(params[ParamId::drive]));
        smFilterBal.snap(static_cast<double>(params[ParamId::filterBalance]));
        smHyperDetune.snap(static_cast<double>(params[ParamId::hyperDetune]));
        smHyperDensity.snap(static_cast<double>(params[ParamId::hyperDensity]));
        smHyperSpread.snap(static_cast<double>(params[ParamId::hyperSpread]));
        smWtMorph.snap(static_cast<double>(params[ParamId::wtMorph]));
        smOsc1Shape.snap(static_cast<double>(params[ParamId::osc1Shape]));
        smOscBalance.snap(static_cast<double>(params[ParamId::oscBalance]));
        smSubLevel.snap(static_cast<double>(params[ParamId::subLevel]));
        smNoiseLevel.snap(static_cast<double>(params[ParamId::noiseLevel]));
        for (int k = 0; k < kMacroCount; ++k)
            smMacro[static_cast<std::size_t>(k)].snap(static_cast<double>(params[macroParam(k)]));
        smSync.snap(static_cast<double>(params[ParamId::syncAmount]));
        smFm.snap(static_cast<double>(params[ParamId::fmAmount]));
        smRing.snap(static_cast<double>(params[ParamId::ringMod]));
        smOutputGain.snap(hba::dsp::dbToGain(static_cast<double>(params[ParamId::outputGain])));
        smMonoSubHz.snap(static_cast<double>(params[ParamId::monoSubHz]));
        smPitchBend.snap(pitchBendSt);
        smModWheel.snap(modWheel);
        smAftertouch.snap(aftertouch);
    }

    void prepare(double sr, int oversamplingFactor) {
        sampleRate = std::clamp(std::isfinite(sr) ? sr : 48000.0, 8000.0, 384000.0);
        osFactor =
            (oversamplingFactor == 1 || oversamplingFactor == 2 || oversamplingFactor == 4) ? oversamplingFactor : 2;
        osRate = sampleRate * static_cast<double>(osFactor);
        filterRate = hba::dsp::FilterRate::make(osRate);
        noiseGain = 0.55 * std::sqrt(osRate / detail::kReferenceEngineRate);

        decimatorL.prepare(osFactor);
        decimatorR.prepare(osFactor);
        decimatorDirectSub.prepare(osFactor);
        for (auto& dec : tapDecimators)
            dec.prepare(osFactor);

        for (std::size_t i = 0; i < voices.size(); ++i)
            voices[i].prepare(osRate, 0x9E3779B9u + static_cast<std::uint32_t>(i * 7919u));

        character.prepare(sampleRate);
        phaser.prepare(sampleRate);
        chorus.prepare(sampleRate);
        delay.prepare(sampleRate);
        reverb.prepare(sampleRate);
        limiter.prepare(sampleRate, 0.08);

        lfo1.reset();
        lfo2.reset();

        const Params def{};
        smCutoff1.prepare(sampleRate, 0.012, def[ParamId::cutoff1]);
        smCutoff2.prepare(sampleRate, 0.012, def[ParamId::cutoff2]);
        smRes1.prepare(sampleRate, 0.012, def[ParamId::res1]);
        smRes2.prepare(sampleRate, 0.012, def[ParamId::res2]);
        smDrive.prepare(sampleRate, 0.014, def[ParamId::drive]);
        smFilterBal.prepare(sampleRate, 0.014, def[ParamId::filterBalance]);
        smHyperDetune.prepare(sampleRate, 0.015, def[ParamId::hyperDetune]);
        smHyperDensity.prepare(sampleRate, 0.018, def[ParamId::hyperDensity]);
        smHyperSpread.prepare(sampleRate, 0.015, def[ParamId::hyperSpread]);
        smWtMorph.prepare(sampleRate, 0.015, def[ParamId::wtMorph]);
        smOsc1Shape.prepare(sampleRate, 0.015, def[ParamId::osc1Shape]);
        smOscBalance.prepare(sampleRate, 0.015, def[ParamId::oscBalance]);
        smSubLevel.prepare(sampleRate, 0.015, def[ParamId::subLevel]);
        smNoiseLevel.prepare(sampleRate, 0.015, def[ParamId::noiseLevel]);
        for (int k = 0; k < kMacroCount; ++k)
            smMacro[static_cast<std::size_t>(k)].prepare(sampleRate, 0.015, def[macroParam(k)]);
        smSync.prepare(sampleRate, 0.015, def[ParamId::syncAmount]);
        smFm.prepare(sampleRate, 0.015, def[ParamId::fmAmount]);
        smRing.prepare(sampleRate, 0.015, def[ParamId::ringMod]);
        smOutputGain.prepare(sampleRate, 0.015, hba::dsp::dbToGain(def[ParamId::outputGain]));
        smMonoSubHz.prepare(sampleRate, 0.020, def[ParamId::monoSubHz]);
        smPitchBend.prepare(sampleRate, 0.008, 0.0);
        smModWheel.prepare(sampleRate, 0.012, 0.0);
        smAftertouch.prepare(sampleRate, 0.015, 0.0);
        bendCoef = hba::dsp::onePoleCoef(0.008, 1.0 / osRate);
        pressureCoef = hba::dsp::onePoleCoef(0.015, 1.0 / osRate);
        slideCoef = hba::dsp::onePoleCoef(0.015, 1.0 / osRate);
        velocityCoef = hba::dsp::onePoleCoef(0.003, 1.0 / osRate);
        sharedBendCoef = hba::dsp::onePoleCoef(0.008, 1.0 / sampleRate);
        sharedPressureCoef = hba::dsp::onePoleCoef(0.015, 1.0 / sampleRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < voices.size(); ++i)
            voices[i].reset(0x9E3779B9u + static_cast<std::uint32_t>(i * 7919u));
        decimatorL.reset();
        decimatorR.reset();
        decimatorDirectSub.reset();
        for (auto& dec : tapDecimators)
            dec.reset();
        character.reset();
        phaser.reset();
        chorus.reset();
        delay.reset();
        reverb.reset();
        monoSplitL.reset();
        monoSplitR.reset();
        limiter.reset();
        monoHeldCount = 0;
        channelExpression = {};
        lead.member = false;
        sharedFelt = {};
        sharedEase = {};
        sharedFollows = 0;
        sharedEasing = false;
        sustainDown = false;
        channelSustain = {};
        // What the editor holds is its own to let go of, so touchPacked stays and the chord starts again.
        touchWasActive = false;
        lastTouchMono = false;
        lastTouchChordMode = -1;
        lastTouchMidiNote = -1;
        touchNoteCount = 0;
        for (auto& x : touchNotes)
            x = -1;
        noteCounter = 0;
        lfoNote = -1;
        lfoChannel = 0;
        lfoReleaseOnPedal = false;
        meterPeakL = meterPeakR = 0.0f;
        snap = TelemetrySnapshot{};
        firstBlock = true;
    }

    Voice& allocatePolyVoice(int midiNote, int uSlot, int channel) noexcept HBA_NONBLOCKING {
        return voices[hba::dsp::chooseVoice(
            voices,
            [&](const Voice& v) {
                return v.active && v.note == midiNote && v.unisonSlot == uSlot && v.channel == channel;
            },
            [](const Voice& v) { return !v.active; },
            // Releasing voices first, the quietest of them; else the oldest.
            [](const Voice& v) {
                const bool releasing = v.ampEnv.releasing();
                return std::tuple{!releasing, releasing ? v.ampEnv.level() : 0.0, releasing ? std::uint64_t{0} : v.age};
            })];
    }

    static bool isMonoPlayMode(PlayMode m) noexcept HBA_NONBLOCKING {
        return m == PlayMode::mono || m == PlayMode::legato || m == PlayMode::monoPunch;
    }

    static int unisonVoiceCount(PlayMode m) noexcept HBA_NONBLOCKING {
        if (m == PlayMode::unison2)
            return 2;
        if (m == PlayMode::unison4 || m == PlayMode::unison4Spread)
            return 4;
        return 1;
    }

    // A note the LFOs follow: their note clocks start again, and Drift takes a new walk for it.
    void lfoNoteOn(int note, int channel) noexcept HBA_NONBLOCKING {
        const std::uint32_t seed = hba::dsp::laneHash(static_cast<std::uint32_t>(noteCounter));
        lfo1.noteOn(seed);
        lfo2.noteOn(seed);
        lfoNote = note;
        lfoChannel = channel;
        lfoReleaseOnPedal = false;
    }

    static constexpr int kTouchChannel = -1; // internal owner tag for stage Touch Play, distinct from MIDI (0, 2..16)

    // Whether a pedal holds a note on `channel` let go: the channel-wide pedal, or the member channel's own.
    // Stage Touch Play voices are never held by a MIDI sustain pedal.
    bool pedalHolds(int channel) const noexcept HBA_NONBLOCKING {
        return (channel != kTouchChannel && sustainDown) ||
               (channel > 0 && channelSustain[static_cast<std::size_t>(channel)]);
    }

    // A key let go: if it is the note the LFOs follow, an Envelope LFO plays on past its sustain (once the
    // pedal lets go too).
    void lfoNoteOff(int note, int channel) noexcept HBA_NONBLOCKING {
        if (note != lfoNote || channel != lfoChannel)
            return;
        if (pedalHolds(channel))
            lfoReleaseOnPedal = true;
        else
            lfoRelease();
    }

    void lfoRelease() noexcept HBA_NONBLOCKING {
        lfo1.release();
        lfo2.release();
        lfoNote = -1;
        lfoChannel = 0;
        lfoReleaseOnPedal = false;
    }

    // A pedal let go: what it held lets go too, unless the other pedal that reaches it is down.
    void pedalUp() noexcept HBA_NONBLOCKING {
        if (lfoReleaseOnPedal && !pedalHolds(lfoChannel))
            lfoRelease();
        for (auto& v : voices) {
            if (v.active && v.sustained && !pedalHolds(v.channel)) {
                v.sustained = false;
                v.ampEnv.release();
                v.filtEnv.release();
            }
        }
    }

    static int memberChannel(int channel) noexcept HBA_NONBLOCKING {
        return channel >= 2 && channel <= 16 ? channel : 0;
    }

    // A voice starts following `channel` (0: none), from the channel's latest expression. `startThere` is a new
    // note's attack; otherwise the sounding voice is handed on (Legato, or Mono going back to a held key), and if
    // a member channel is either side of the hand-over, what it plays eases from what it played to what the new
    // channel says rather than stepping.
    void followChannel(Voice& v, int channel, bool startThere) noexcept HBA_NONBLOCKING {
        const bool handOver = !startThere && (channel > 0 || v.channel > 0);
        v.channel = channel;
        v.expressionTarget = channel > 0 ? channelExpression[static_cast<std::size_t>(channel)] : Voice::Expression{};
        v.expression = v.expressionTarget;
        if (handOver) {
            v.handed = true;
        } else if (startThere) {
            v.handed = false;
            v.easing = false;
            v.ease = {};
        }
    }

    // Mono and Legato: the newest key still held sounds again once the key above it lets go.
    void returnToHeld(PlayMode playMode) noexcept HBA_NONBLOCKING {
        Voice& v = voices[0];
        const auto top = static_cast<std::size_t>(monoHeldCount - 1);
        const int prev = monoStack[top];
        const int prevChannel = monoChannel[top];
        v.note = prev;
        followChannel(v, prevChannel, false);
        v.glideTo(tuning.keyMidi(prev));
        lastNote = prev;
        if (playMode == PlayMode::mono || playMode == PlayMode::monoPunch) {
            v.punchEnv = 1.0;
            v.ampEnv.trigger();
            v.filtEnv.trigger();
            lfoNoteOn(prev, prevChannel);
        } else {
            lfoNote = prev;
            lfoChannel = prevChannel;
        }
    }

    void triggerNote(int midiNote, float velocity, PlayMode playMode, int channel,
                     bool isTouch = false) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        if (!tuning.isMapped(note))
            return;
        const float vel = std::clamp(velocity, 0.01f, 1.0f);
        const int ch = isTouch ? kTouchChannel : memberChannel(channel);
        // Capture previous note BEFORE overwriting lastNote so Poly 16 glide slides from prev -> new!
        const int prevNote = (noteCounter > 0) ? lastNote : note;
        lastNote = note;
        ++noteCounter;

        if (isMonoPlayMode(playMode)) {
            int foundAt = -1;
            for (int i = 0; i < monoHeldCount; ++i) {
                if (monoStack[static_cast<std::size_t>(i)] == note && monoChannel[static_cast<std::size_t>(i)] == ch) {
                    foundAt = i;
                    break;
                }
            }
            if (foundAt >= 0) {
                for (int j = foundAt; j + 1 < monoHeldCount; ++j) {
                    monoStack[static_cast<std::size_t>(j)] = monoStack[static_cast<std::size_t>(j + 1)];
                    monoChannel[static_cast<std::size_t>(j)] = monoChannel[static_cast<std::size_t>(j + 1)];
                }
                monoStack[static_cast<std::size_t>(monoHeldCount - 1)] = note;
                monoChannel[static_cast<std::size_t>(monoHeldCount - 1)] = ch;
            } else {
                if (monoHeldCount == static_cast<int>(monoStack.size())) {
                    for (int j = 0; j + 1 < monoHeldCount; ++j) {
                        monoStack[static_cast<std::size_t>(j)] = monoStack[static_cast<std::size_t>(j + 1)];
                        monoChannel[static_cast<std::size_t>(j)] = monoChannel[static_cast<std::size_t>(j + 1)];
                    }
                    --monoHeldCount;
                }
                monoStack[static_cast<std::size_t>(monoHeldCount)] = note;
                monoChannel[static_cast<std::size_t>(monoHeldCount++)] = ch;
            }

            for (std::size_t i = 1; i < voices.size(); ++i) {
                if (voices[i].active) {
                    voices[i].gate = false;
                    voices[i].sustained = false;
                    voices[i].ampEnv.release();
                    voices[i].filtEnv.release();
                }
            }

            Voice& v = voices[0];
            const bool alreadyLegato = (playMode == PlayMode::legato) && v.active && v.gate;
            if (!v.active) {
                v.currentPitchMidi = tuning.keyMidi(prevNote);
                v.playedVelocity = static_cast<double>(vel);
            }
            v.glideTo(tuning.keyMidi(note));
            v.note = note;
            v.unisonSlot = 0;
            v.unisonDetuneFactor = 0.0;
            v.unisonPan = 0.0;
            v.unisonLfoOffset = 0.0;
            v.unisonGain = 1.0;
            v.monoPunchMode = (playMode == PlayMode::monoPunch);
            v.velocity = vel;
            followChannel(v, ch, !alreadyLegato);
            v.active = true;
            v.gate = true;
            v.sustained = false;
            v.age = noteCounter;
            if (alreadyLegato) {
                lfoNote = note; // the LFOs follow the envelopes: a legato note carries on where they were
                lfoChannel = ch;
            } else {
                lfoNoteOn(note, ch);
                v.held = {};
                v.osc1.retrigger(true);
                v.osc2.retrigger(true);
                v.subPhase = 0.0;
                v.punchEnv = 1.0;
                v.ampEnv.trigger();
                v.filtEnv.trigger();
            }
            return;
        }

        lfoNoteOn(note, ch);
        const int stackN = unisonVoiceCount(playMode);
        const bool spreadLfo = (playMode == PlayMode::unison4Spread);
        const double stackGain = 1.0 / std::sqrt(static_cast<double>(stackN));
        for (int u = 0; u < stackN; ++u) {
            Voice& v = allocatePolyVoice(note, u, ch);
            const bool wasActive = v.active;
            followChannel(v, ch, true);
            v.note = note;
            v.unisonSlot = u;
            v.freshSpread = true;
            v.velocity = vel;
            v.monoPunchMode = false;
            v.unisonGain = stackGain;
            if (stackN == 1) {
                v.unisonDetuneFactor = 0.0;
                v.unisonPan = 0.0;
                v.unisonLfoOffset = 0.0;
            } else {
                const double norm = (static_cast<double>(u) / static_cast<double>(stackN - 1)) * 2.0 - 1.0;
                v.unisonDetuneFactor = norm;
                v.unisonPan = (u % 2 == 0 ? -1.0 : 1.0) * (0.45 + 0.55 * std::abs(norm));
                v.unisonLfoOffset = spreadLfo ? (static_cast<double>(u) / static_cast<double>(stackN)) : 0.0;
            }
            v.currentPitchMidi = tuning.keyMidi(prevNote);
            if (!wasActive) {
                v.playedVelocity = static_cast<double>(vel);
                v.osc1.retrigger(true);
                v.osc2.retrigger(true);
                v.subPhase = 0.0;
                const auto seedBase = static_cast<std::uint32_t>((noteCounter * 17u + static_cast<std::uint64_t>(u)));
                v.filt1L.reset(seedBase * 2654435761u);
                v.filt1R.reset(seedBase * 2246822519u);
                v.filt2L.reset(seedBase * 3266489917u);
                v.filt2R.reset(seedBase * 668265263u);
                v.ser6L.reset();
                v.ser6R.reset();
                v.satL.reset();
                v.satR.reset();
            }
            v.glideTo(tuning.keyMidi(note));
            v.punchEnv = 1.0;
            v.active = true;
            v.gate = true;
            v.sustained = false;
            v.age = noteCounter;
            v.held = {};
            v.ampEnv.trigger();
            v.filtEnv.trigger();
        }
    }

    void releaseNote(int midiNote, PlayMode playMode, int channel, bool isTouch = false) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = isTouch ? kTouchChannel : memberChannel(channel);

        if (isMonoPlayMode(playMode)) {
            bool wasTop = false;
            for (int i = 0; i < monoHeldCount; ++i) {
                if (monoStack[static_cast<std::size_t>(i)] == note && monoChannel[static_cast<std::size_t>(i)] == ch) {
                    wasTop = (i == monoHeldCount - 1);
                    for (int j = i; j + 1 < monoHeldCount; ++j) {
                        monoStack[static_cast<std::size_t>(j)] = monoStack[static_cast<std::size_t>(j + 1)];
                        monoChannel[static_cast<std::size_t>(j)] = monoChannel[static_cast<std::size_t>(j + 1)];
                    }
                    --monoHeldCount;
                    break;
                }
            }
            Voice& v = voices[0];
            const bool wasSounding = wasTop || (v.active && v.gate && v.note == note && v.channel == ch);
            if (!wasSounding)
                return;
            if (monoHeldCount > 0) {
                returnToHeld(playMode);
                return;
            }
            lfoNoteOff(note, ch);
            if (pedalHolds(v.channel)) {
                v.sustained = true;
                v.gate = false;
            } else {
                v.gate = false;
                v.ampEnv.release();
                v.filtEnv.release();
            }
            return;
        }

        for (auto& v : voices) {
            if (v.active && v.note == note && v.gate && v.channel == ch) {
                v.gate = false;
                if (pedalHolds(ch)) {
                    v.sustained = true;
                } else {
                    v.ampEnv.release();
                    v.filtEnv.release();
                }
            }
        }
        if (!lfoCarriesOn(note, ch))
            lfoNoteOff(note, ch);
    }

    // Keys still held when the note the LFOs follow lets go: the LFOs carry on with one of them, an Envelope LFO
    // held at its sustain until the last key is let go.
    bool lfoCarriesOn(int note, int channel) noexcept HBA_NONBLOCKING {
        if (note != lfoNote || channel != lfoChannel)
            return false;
        for (const auto& v : voices) {
            if (v.active && v.gate) {
                lfoNote = v.note;
                lfoChannel = v.channel;
                return true;
            }
        }
        return false;
    }

    // Lets go at once, whatever the pedals say, of every key on a channel `letGo` names. Mono and Legato go back to
    // the newest key left.
    template <class LetGo> void releaseKeys(PlayMode playMode, const LetGo& letGo) noexcept HBA_NONBLOCKING {
        const auto release = [](Voice& v) noexcept HBA_NONBLOCKING {
            v.gate = false;
            v.sustained = false;
            v.ampEnv.release();
            v.filtEnv.release();
        };
        if (isMonoPlayMode(playMode)) {
            int kept = 0;
            for (int i = 0; i < monoHeldCount; ++i) {
                const auto from = static_cast<std::size_t>(i);
                if (letGo(monoChannel[from]))
                    continue;
                monoStack[static_cast<std::size_t>(kept)] = monoStack[from];
                monoChannel[static_cast<std::size_t>(kept++)] = monoChannel[from];
            }
            monoHeldCount = kept;
            Voice& v = voices[0];
            if (v.active && letGo(v.channel)) {
                if (v.gate && monoHeldCount > 0) {
                    returnToHeld(playMode);
                    return;
                }
                release(v);
            }
        } else {
            for (auto& v : voices)
                if (v.active && letGo(v.channel))
                    release(v);
        }
        if (letGo(lfoChannel) && !lfoCarriesOn(lfoNote, lfoChannel))
            lfoRelease();
    }

    // A member channel's All Notes Off.
    void releaseChannel(int channel, PlayMode playMode) noexcept HBA_NONBLOCKING {
        const int ch = memberChannel(channel);
        if (ch == 0)
            return;
        channelSustain[static_cast<std::size_t>(ch)] = false;
        releaseKeys(playMode, [ch](int held) noexcept HBA_NONBLOCKING { return held == ch; });
    }

    // The instrument's All Notes Off. The Touch Play chord is the editor's, and plays on.
    void releaseMidi(PlayMode playMode) noexcept HBA_NONBLOCKING {
        sustainDown = false;
        channelSustain = {};
        releaseKeys(playMode, [](int held) noexcept HBA_NONBLOCKING { return held != kTouchChannel; });
    }

    void releaseAll() noexcept HBA_NONBLOCKING {
        lfoRelease();
        monoHeldCount = 0;
        for (auto& v : voices) {
            if (v.active) {
                v.gate = false;
                v.sustained = false;
                v.ampEnv.release();
                v.filtEnv.release();
            }
        }
    }

    // Poly keeps a held key on its own voice and the mono modes keep it in a stack, so a key pressed in one is never
    // lifted in the other: crossing between them lets every note go.
    void setPlayMode(PlayMode mode) noexcept HBA_NONBLOCKING {
        if (isMonoPlayMode(mode) != isMonoPlayMode(cachedPlayMode))
            releaseAll();
        cachedPlayMode = mode;
    }

    void syncTouchPlay(PlayMode playMode) noexcept HBA_NONBLOCKING {
        const std::uint64_t packed = touchPacked.load(std::memory_order_acquire);
        const bool touchActive = (packed & 1u) != 0u;
        const int touchChordMode = static_cast<int>((packed >> 1) & 3u);
        const int touchMidiNote = static_cast<int>((packed >> 3) & 0x7fu);
        const bool mono = isMonoPlayMode(playMode);

        auto releaseTouch = [&]() noexcept {
            if (lastTouchMono && isMonoPlayMode(playMode)) {
                for (int i = 0; i < touchNoteCount; ++i) {
                    if (touchNotes[static_cast<std::size_t>(i)] >= 0)
                        releaseNote(touchNotes[static_cast<std::size_t>(i)], playMode, 0, true);
                }
            } else {
                // Remove any touch-owned mono-stack entries and release all touch-owned voices directly so
                // switching between Mono and Poly while auditioning never strands a stack entry or voice.
                int kept = 0;
                for (int i = 0; i < monoHeldCount; ++i) {
                    const auto from = static_cast<std::size_t>(i);
                    if (monoChannel[from] == kTouchChannel)
                        continue;
                    monoStack[static_cast<std::size_t>(kept)] = monoStack[from];
                    monoChannel[static_cast<std::size_t>(kept++)] = monoChannel[from];
                }
                monoHeldCount = kept;
                for (auto& v : voices) {
                    if (v.active && v.channel == kTouchChannel) {
                        v.gate = false;
                        v.sustained = false;
                        v.ampEnv.release();
                        v.filtEnv.release();
                    }
                }
                if (lfoNote >= 0 && lfoChannel == kTouchChannel && !lfoCarriesOn(lfoNote, kTouchChannel))
                    lfoRelease();
            }
            touchNoteCount = 0;
            for (auto& x : touchNotes)
                x = -1;
        };

        if (touchActive && (!touchWasActive || touchChordMode != lastTouchChordMode ||
                            touchMidiNote != lastTouchMidiNote || mono != lastTouchMono)) {
            if (touchWasActive)
                releaseTouch();
            constexpr std::array<std::array<int, 4>, 4> kChords{{
                {0, -1, -1, -1}, // Single note
                {0, 3, 7, 10},   // Minor 7th
                {0, 4, 7, 11},   // Major 7th
                {0, 7, 12, 14},  // Open 5th + 9th
            }};
            touchNoteCount = 0;
            if (mono) {
                const int n = std::clamp(touchMidiNote, 0, 127);
                touchNotes[0] = n;
                touchNoteCount = 1;
                triggerNote(n, 0.85f, playMode, 0, true);
            } else {
                const auto& intervals = kChords[static_cast<std::size_t>(std::clamp(touchChordMode, 0, 3))];
                for (int iv : intervals) {
                    if (iv < 0)
                        continue;
                    const int n = std::clamp(touchMidiNote + iv, 0, 127);
                    touchNotes[static_cast<std::size_t>(touchNoteCount++)] = n;
                    triggerNote(n, 0.85f, playMode, 0, true);
                }
            }
            touchWasActive = true;
            lastTouchMono = mono;
            lastTouchChordMode = touchChordMode;
            lastTouchMidiNote = touchMidiNote;
        } else if (!touchActive && touchWasActive) {
            releaseTouch();
            touchWasActive = false;
            lastTouchChordMode = -1;
            lastTouchMidiNote = -1;
        }
    }

    void updateOsc1Preview(OscMode mode, int bank, double morph01, double shape01,
                           double detune01) noexcept HBA_NONBLOCKING {
        constexpr std::size_t N = TelemetrySnapshot::kOscWavePoints;
        const double invN = 1.0 / static_cast<double>(N);
        const detail::UserWavetable* userWt = currentUserWt();
        for (std::size_t k = 0; k < N; ++k) {
            const double ph = static_cast<double>(k) * invN;
            const double v = oscPreviewSample(wtBank, userWt, mode, bank, ph, morph01, shape01, detune01, 0.0);
            snap.oscWave[k] = static_cast<float>(std::clamp(v, -1.25, 1.25));
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int /*maxBlockSize*/, int oversamplingFactor) {
    impl_->prepare(sampleRate, oversamplingFactor);
}

void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    return impl_->decimatorL.latencySamples() + impl_->limiter.latency();
}

namespace {
// The most the matrix's routes can add to `dest`, in its own units: each route to it at the far end of its map
// (or of its source's range), times its amount and the destination's reach.
double routesHigh(const ModMatrix& matrix, ModDest dest) noexcept {
    double high = 0.0;
    for (const auto& slot : matrix) {
        if (slot.source == ModSource::off || slot.source == ModSource::count || slot.dest != dest ||
            std::abs(slot.amount) < 1.0e-4f)
            continue;
        double lo = modSourceBipolar(slot.source) ? -1.0 : 0.0;
        double hi = 1.0;
        const int n = std::clamp(slot.map.count, 0, hba::dsp::kMaxMapPoints);
        if (n > 0) {
            lo = hi = static_cast<double>(slot.map.points[0].y);
            for (int i = 1; i < n; ++i) {
                const double y = static_cast<double>(slot.map.points[static_cast<std::size_t>(i)].y);
                lo = std::min(lo, y);
                hi = std::max(hi, y);
            }
        }
        const double amount = static_cast<double>(slot.amount);
        high += std::max(lo * amount, hi * amount);
    }
    return high * modDestInfo(dest).reach;
}

// The phaser's feedback through twelve allpasses at their lowest (200 Hz, ~19 ms round the loop at 0.52) rings
// for well under this; the chorus, the Character filters and the mono crossover for far less.
constexpr double kFxRingSeconds = 1.0;
} // namespace

double Engine::tailSeconds(const Params& params, const ModMatrix& matrix) const noexcept {
    const auto& d = *impl_;
    // Everything before the output gain falls this far for the output to reach the floor.
    const double floorDb = kTailFloorDb - static_cast<double>(params[ParamId::outputGain]);
    const double releaseSec =
        static_cast<double>(params[ParamId::ampRelease]) * std::exp2(routesHigh(matrix, ModDest::ampRelease));
    double seconds =
        envTimeConstant(EnvStage::release, releaseSec) * -std::log(detail::kVoiceFreeLevel) + kFxRingSeconds;
    if (static_cast<double>(params[ParamId::delayMix]) + routesHigh(matrix, ModDest::delayMix) > 0.0005) {
        const double delaySec = std::min(
            static_cast<double>(params[ParamId::delayTime]) * std::exp2(routesHigh(matrix, ModDest::delayTime)), 1.0);
        seconds += detail::StereoDelay::tailSeconds(delaySec, floorDb);
    }
    if (static_cast<double>(params[ParamId::reverbMix]) + routesHigh(matrix, ModDest::reverbMix) > 0.0005) {
        const double sizeSec = std::clamp(static_cast<double>(params[ParamId::reverbDecay]) *
                                              std::exp2(routesHigh(matrix, ModDest::reverbDecay)),
                                          0.2, 8.0);
        seconds += d.reverb.tailSeconds(sizeSec, floorDb);
    }
    return seconds + static_cast<double>(latencySamples()) / d.sampleRate;
}

void Engine::setCustomLfoCurves(const LfoCurves& curves) noexcept HBA_NONBLOCKING { impl_->customCurves = curves; }

void Engine::setModMatrix(const ModMatrix& matrix) noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    for (std::size_t i = 0; i < matrix.size(); ++i) {
        const ModSlot& next = matrix[i];
        const ModSlot& prev = d.modMatrix[i];
        if (!(next.map == prev.map) || modSourceBipolar(next.source) != modSourceBipolar(prev.source))
            d.modMaps[i].build(next.map, modSourceBipolar(next.source));
    }
    d.modMatrix = matrix;
}

void Engine::loadUserWavetable(const float* monoSamples, std::size_t count, bool cycles) {
    const int slot = impl_->nextUserWtWrite_;
    impl_->nextUserWtWrite_ = (impl_->nextUserWtWrite_ + 1) % static_cast<int>(impl_->userWtSlots_.size());
    impl_->userWtSlots_[static_cast<std::size_t>(slot)].buildFromPcm(monoSamples, count, cycles);
    if (impl_->userWtSlots_[static_cast<std::size_t>(slot)].valid)
        impl_->activeUserWt_.store(slot, std::memory_order_release);
}

void Engine::clearUserWavetable() noexcept { impl_->activeUserWt_.store(-1, std::memory_order_release); }

bool Engine::hasUserWavetable() const noexcept {
    const auto* wt = impl_->currentUserWt();
    return wt != nullptr && wt->valid;
}

void Engine::setPlayMode(PlayMode mode) noexcept HBA_NONBLOCKING { impl_->setPlayMode(mode); }

void Engine::setTuning(const hba::dsp::TuningTable& table) noexcept HBA_NONBLOCKING { impl_->tuning = table; }

const hba::dsp::TuningTable& Engine::tuning() const noexcept HBA_NONBLOCKING { return impl_->tuning; }

void Engine::noteOn(int midiNote, float velocity) noexcept HBA_NONBLOCKING { noteOn(midiNote, velocity, 0); }

void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING { noteOff(midiNote, 0); }

void Engine::noteOn(int midiNote, float velocity, int channel) noexcept HBA_NONBLOCKING {
    impl_->triggerNote(midiNote, velocity, impl_->cachedPlayMode, channel);
}

void Engine::noteOff(int midiNote, int channel, float releaseVelocity) noexcept HBA_NONBLOCKING {
    if (channel >= 2) {
        for (auto& v : impl_->voices)
            if (v.gate && v.note == midiNote && v.channel == channel)
                v.ampEnv.setReleaseVelocity(releaseVelocity);
    }
    impl_->releaseNote(midiNote, impl_->cachedPlayMode, channel);
}

void Engine::setChannelBend(int channel, float semitones) noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    const int ch = Impl::memberChannel(channel);
    if (ch == 0)
        return;
    const double bend = std::isfinite(semitones) ? std::clamp(static_cast<double>(semitones), -96.0, 96.0) : 0.0;
    d.channelExpression[static_cast<std::size_t>(ch)].bend = bend;
    for (auto& v : d.voices) {
        if (v.active && v.gate && v.channel == ch)
            v.expressionTarget.bend = bend;
    }
}

void Engine::setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    const int ch = Impl::memberChannel(channel);
    if (ch == 0)
        return;
    const double pressure = std::clamp(std::isfinite(norm01) ? static_cast<double>(norm01) : 0.0, 0.0, 1.0);
    d.channelExpression[static_cast<std::size_t>(ch)].pressure = pressure;
    for (auto& v : d.voices) {
        if (v.active && v.gate && v.channel == ch)
            v.expressionTarget.pressure = pressure;
    }
}

void Engine::setChannelSlide(int channel, float norm01) noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    const int ch = Impl::memberChannel(channel);
    if (ch == 0)
        return;
    const double slide = std::clamp(std::isfinite(norm01) ? static_cast<double>(norm01) : 0.5, 0.0, 1.0);
    d.channelExpression[static_cast<std::size_t>(ch)].slide = slide;
    for (auto& v : d.voices) {
        if (v.active && v.gate && v.channel == ch)
            v.expressionTarget.slide = slide;
    }
}

void Engine::setChannelSustain(int channel, bool down) noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    const int ch = Impl::memberChannel(channel);
    if (ch == 0)
        return;
    d.channelSustain[static_cast<std::size_t>(ch)] = down;
    if (!down)
        d.pedalUp();
}

void Engine::releaseChannel(int channel) noexcept HBA_NONBLOCKING {
    impl_->releaseChannel(channel, impl_->cachedPlayMode);
}

void Engine::setNotePressure(int channel, int midiNote, float norm01) noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    const int ch = Impl::memberChannel(channel);
    if (ch == 0)
        return;
    const double pressure = std::clamp(std::isfinite(norm01) ? static_cast<double>(norm01) : 0.0, 0.0, 1.0);
    d.channelExpression[static_cast<std::size_t>(ch)].pressure = pressure;
    for (auto& v : d.voices) {
        if (v.active && v.gate && v.channel == ch && v.note == midiNote)
            v.expressionTarget.pressure = pressure;
    }
}

void Engine::setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING {
    impl_->memberBendRangeSt = std::clamp(std::isfinite(semitones) ? static_cast<double>(semitones) : 48.0, 1.0, 48.0);
}

void Engine::resetChannels() noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    d.channelExpression = {};
    d.channelSustain = {};
    d.lead.member = false;
    for (auto& v : d.voices) {
        if (v.active && v.channel > 0)
            d.followChannel(v, 0, false);
    }
    for (int i = 0; i < d.monoHeldCount; ++i)
        if (d.monoChannel[static_cast<std::size_t>(i)] > 0)
            d.monoChannel[static_cast<std::size_t>(i)] = 0;
    if (d.lfoChannel > 0)
        d.lfoChannel = 0;
    d.pedalUp();
}

void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING {
    impl_->pitchBendSt = std::isfinite(semitones) ? static_cast<double>(semitones) : 0.0;
}

void Engine::setPitchBendRange(float semitones) noexcept HBA_NONBLOCKING {
    impl_->pitchBendRangeSt = std::clamp(std::isfinite(semitones) ? static_cast<double>(semitones) : 2.0, 1.0, 48.0);
}

void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->modWheel = std::clamp(std::isfinite(norm01) ? static_cast<double>(norm01) : 0.0, 0.0, 1.0);
}

void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->aftertouch = std::clamp(std::isfinite(norm01) ? static_cast<double>(norm01) : 0.0, 0.0, 1.0);
}

void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    impl_->timbre = std::clamp(std::isfinite(norm01) ? static_cast<double>(norm01) : 0.5, 0.0, 1.0);
}

void Engine::sustain(bool down) noexcept HBA_NONBLOCKING {
    impl_->sustainDown = down;
    if (!down)
        impl_->pedalUp();
}

void Engine::allNotesOff() noexcept HBA_NONBLOCKING { impl_->releaseMidi(impl_->cachedPlayMode); }

void Engine::setTouchPlayState(bool active, int midiNote, int chordMode) noexcept HBA_NONBLOCKING {
    impl_->touchPacked.store(Impl::packTouch(active, midiNote, chordMode), std::memory_order_release);
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right,
                     int numSamples) noexcept HBA_NONBLOCKING {
    if (numSamples <= 0 || left == nullptr || right == nullptr)
        return;

    const hba::dsp::ScopedFlushDenormals flushDenormals;
    auto& d = *impl_;
    if (d.firstBlock) {
        d.snapSmoothers(params);
        d.firstBlock = false;
    }

    const double baseDt = 1.0 / d.sampleRate;
    const double osDt = 1.0 / d.osRate;
    const int osN = d.osFactor;

    // Feed the editor's stage taps only while something is reading them.
    if (const std::uint64_t reads = d.stageScope.reads(); reads != d.tapReads) {
        d.tapReads = reads;
        d.tapIdleSamples = 0;
        d.tapsOn = true;
    } else if (d.tapsOn) {
        d.tapIdleSamples += numSamples;
        if (static_cast<double>(d.tapIdleSamples) > d.sampleRate * 0.5)
            d.tapsOn = false;
    }
    const double punchDecay = std::exp(-osDt / 0.022);

    const auto osc1Mode = static_cast<OscMode>(params.choice(ParamId::osc1Mode));
    const int osc1Wave = params.choice(ParamId::osc1Wave);
    const auto osc2Mode = static_cast<OscMode>(params.choice(ParamId::osc2Mode));
    const int osc2Wave = params.choice(ParamId::osc2Wave);
    const auto subShape = static_cast<SubShape>(params.choice(ParamId::subShape));
    const bool subIsDirect = static_cast<int>(subShape) >= 3;
    const auto filt1Type = static_cast<Filt1Type>(params.choice(ParamId::filt1Type));
    const auto filt2Type = static_cast<Filt2Type>(params.choice(ParamId::filt2Type));
    const hba::dsp::FilterModel filt1Model = filterModel(filt1Type);
    const hba::dsp::FilterModel filt2Model = filterModel(filt2Type);
    const auto routing = static_cast<FilterRouting>(params.choice(ParamId::filterRouting));
    const auto satType = static_cast<SatType>(params.choice(ParamId::satType));
    const bool satPost = params.flag(ParamId::satPost);
    const bool cutoffLink = params.flag(ParamId::cutoffLink);
    const bool postPole1Sat = params.flag(ParamId::ladderPreSat);
    const auto charMode = static_cast<hba::dsp::CharacterMode>(params.choice(ParamId::vintageAir));
    const auto lfo1Shape = static_cast<LfoShape>(params.choice(ParamId::lfo1Shape));
    const auto lfo1Dest = static_cast<Lfo1Dest>(params.choice(ParamId::lfo1Dest));
    const auto lfo2Shape = static_cast<LfoShape>(params.choice(ParamId::lfo2Shape));
    const auto lfo2Dest = static_cast<Lfo2Dest>(params.choice(ParamId::lfo2Dest));
    d.setPlayMode(static_cast<PlayMode>(params.choice(ParamId::playMode)));
    d.syncTouchPlay(d.cachedPlayMode);

    const double octaveSemi =
        static_cast<double>(kOctaveOffsets[static_cast<std::size_t>(params.choice(ParamId::octave))]);
    const double osc2Semi = static_cast<double>(std::round(params[ParamId::osc2Semi]));
    const double osc2Fine = static_cast<double>(params[ParamId::osc2Fine]);
    const double keyTrack = static_cast<double>(params[ParamId::keyTrack]);
    const double filtEnvAmt = static_cast<double>(params[ParamId::filtEnvAmt]);
    const double glideSec = static_cast<double>(params[ParamId::glide]);

    const double ampA = static_cast<double>(params[ParamId::ampAttack]);
    const double ampD = static_cast<double>(params[ParamId::ampDecay]);
    const double ampS = static_cast<double>(params[ParamId::ampSustain]);
    const double ampR = static_cast<double>(params[ParamId::ampRelease]);
    const double fltA = static_cast<double>(params[ParamId::filtAttack]);
    const double fltD = static_cast<double>(params[ParamId::filtDecay]);
    const double fltS = static_cast<double>(params[ParamId::filtSustain]);
    const double fltR = static_cast<double>(params[ParamId::filtRelease]);

    const double lfo1Amt = static_cast<double>(params[ParamId::lfo1Amt]);
    const double lfo2Amt = static_cast<double>(params[ParamId::lfo2Amt]);
    // The LFOs' time as the controls set it; a sample that a route moves reads its own.
    const hba::dsp::LaneTime lfo1Set = lfoTime(params, 0);
    const hba::dsp::LaneTime lfo2Set = lfoTime(params, 1);

    const double phaserMix = static_cast<double>(params[ParamId::phaserMix]);
    const double phaserRate = static_cast<double>(params[ParamId::phaserRate]);
    const double chorusMix = static_cast<double>(params[ParamId::chorusMix]);
    const double delayMix = static_cast<double>(params[ParamId::delayMix]);
    const double delayTime = static_cast<double>(params[ParamId::delayTime]);
    const double reverbMix = static_cast<double>(params[ParamId::reverbMix]);
    const double reverbDecay = static_cast<double>(params[ParamId::reverbDecay]);
    const double targetOutGain = hba::dsp::dbToGain(static_cast<double>(params[ParamId::outputGain]));
    const double targetMonoSubHz = static_cast<double>(params[ParamId::monoSubHz]);

    const double bpm = std::clamp(std::isfinite(transport.bpm) ? transport.bpm : 128.0, kMinBpm, kMaxBpm);
    const double beatsPerSample = (bpm / 60.0) * baseDt;
    const double limiterCeil = hba::dsp::dbToGain(-0.3);

    float blockPeakL = 0.0f;
    float blockPeakR = 0.0f;
    double lastEffCut1 = static_cast<double>(params[ParamId::cutoff1]);
    double lastEffCut2 = static_cast<double>(params[ParamId::cutoff2]);
    double lastEffDrive = static_cast<double>(params[ParamId::drive]);
    double lastEffMorph = static_cast<double>(params[ParamId::wtMorph]);
    double lastEffDetune = static_cast<double>(params[ParamId::hyperDetune]);
    double lastEffShape = static_cast<double>(params[ParamId::osc1Shape]);
    double lastEffBal = static_cast<double>(params[ParamId::filterBalance]);
    double lastEffDensity = static_cast<double>(params[ParamId::hyperDensity]);
    double lastEffRes1 = std::min(static_cast<double>(params[ParamId::res1]), 0.99);
    double lastEffRes2 = std::min(static_cast<double>(params[ParamId::res2]), 0.99);
    double lastLfo1 = 0.0;
    double lastLfo2 = 0.0;
    std::array<double, kLfoLaneCount> lastLfoSend{};
    std::array<double, kLfoLaneCount> lastLfoDepth{};
    std::array<hba::dsp::LaneTime, kLfoLaneCount> lastLfoTime{lfo1Set, lfo2Set};

    d.tuning.setRefPitch(static_cast<double>(params[ParamId::refPitch]));

    // The matrix's routes to what each voice has of its own, in slot order. One whose source every voice shares is
    // worked out once a sample (`value`); the rest are, on every oversampled sample of every voice.
    struct VoiceRoute {
        std::size_t slot = 0;
        ModSource source = ModSource::off;
        ModDest dest{};
        double amount = 0.0, reach = 0.0, value = 0.0;
        bool shared = false;
    };
    std::array<VoiceRoute, std::tuple_size_v<decltype(d.modMatrix)>> voiceRoutes{};
    std::size_t voiceRouteCount = 0;
    for (std::size_t slotIdx = 0; slotIdx < d.modMatrix.size(); ++slotIdx) {
        const auto& slot = d.modMatrix[slotIdx];
        if (slot.source == ModSource::off || slot.source == ModSource::count || std::abs(slot.amount) < 1.0e-4f ||
            !modDestInfo(slot.dest).perVoice)
            continue;
        voiceRoutes[voiceRouteCount++] = {.slot = slotIdx,
                                          .source = slot.source,
                                          .dest = slot.dest,
                                          .amount = static_cast<double>(slot.amount),
                                          .reach = modDestInfo(slot.dest).reach,
                                          .shared = slot.source == ModSource::modWheel || isMacro(slot.source)};
    }

    for (int i = 0; i < numSamples; ++i) {
        const double cut1Base = d.smCutoff1.next(static_cast<double>(params[ParamId::cutoff1]));
        const double cut2Base = d.smCutoff2.next(static_cast<double>(params[ParamId::cutoff2]));
        const double res1Base = d.smRes1.next(static_cast<double>(params[ParamId::res1]));
        const double res2Base = d.smRes2.next(static_cast<double>(params[ParamId::res2]));
        const double driveBase = d.smDrive.next(static_cast<double>(params[ParamId::drive]));
        const double fBalBase = d.smFilterBal.next(static_cast<double>(params[ParamId::filterBalance]));
        const double detBase = d.smHyperDetune.next(static_cast<double>(params[ParamId::hyperDetune]));
        const double densBase = d.smHyperDensity.next(static_cast<double>(params[ParamId::hyperDensity]));
        const double spreadBase = d.smHyperSpread.next(static_cast<double>(params[ParamId::hyperSpread]));
        const double morphBase = d.smWtMorph.next(static_cast<double>(params[ParamId::wtMorph]));
        const double shapeBase = d.smOsc1Shape.next(static_cast<double>(params[ParamId::osc1Shape]));
        const double oscBal = d.smOscBalance.next(static_cast<double>(params[ParamId::oscBalance]));
        const double subLvl = d.smSubLevel.next(static_cast<double>(params[ParamId::subLevel]));
        const double noiseLvl = d.smNoiseLevel.next(static_cast<double>(params[ParamId::noiseLevel]));
        std::array<double, kMacroCount> macros{};
        for (int k = 0; k < kMacroCount; ++k)
            macros[static_cast<std::size_t>(k)] =
                d.smMacro[static_cast<std::size_t>(k)].next(static_cast<double>(params[macroParam(k)]));
        const double syncBase = d.smSync.next(static_cast<double>(params[ParamId::syncAmount]));
        const double fmBase = d.smFm.next(static_cast<double>(params[ParamId::fmAmount]));
        const double ringBase = d.smRing.next(static_cast<double>(params[ParamId::ringMod]));
        const double outGain = d.smOutputGain.next(targetOutGain);
        const double monoSubHz = d.smMonoSubHz.next(targetMonoSubHz);

        const double bend = d.smPitchBend.next(d.pitchBendSt);
        const double mw = d.smModWheel.next(d.modWheel);
        const double at = d.smAftertouch.next(d.aftertouch);
        // The channel-wide wheel, -1..1 of its range: the Bend of every note on no member channel.
        const double wheel = std::clamp(bend / d.pitchBendRangeSt, -1.0, 1.0);

        // What the shared destinations are pressed, slid and bent by: the newest held key's own on a member channel,
        // otherwise the channel-wide ones; easing from one to the other when that changes.
        double sharedPressure = at, sharedSlide = (d.timbre - 0.5) * 2.0, sharedWheel = wheel;
        if (d.lead.member) {
            sharedPressure = d.lead.pressure;
            sharedSlide = d.lead.slide;
            sharedWheel = d.lead.bend;
        }
        if (const std::uint64_t follows = d.lead.member ? d.lead.age : 0; follows != d.sharedFollows) {
            d.sharedFollows = follows;
            d.sharedEase = {d.sharedFelt.pressure - sharedPressure, d.sharedFelt.slide - sharedSlide, 0.0,
                            d.sharedFelt.wheel - sharedWheel};
            d.sharedEasing = true;
        }
        if (d.sharedEasing) {
            auto& e = d.sharedEase;
            sharedPressure = std::clamp(sharedPressure + e.pressure, 0.0, 1.0);
            sharedSlide = std::clamp(sharedSlide + e.slide, -1.0, 1.0);
            sharedWheel = std::clamp(sharedWheel + e.wheel, -1.0, 1.0);
            e.pressure -= d.sharedPressureCoef * e.pressure;
            e.slide -= d.sharedPressureCoef * e.slide;
            e.wheel -= d.sharedBendCoef * e.wheel;
            if (std::abs(e.pressure) + std::abs(e.slide) + std::abs(e.wheel) < 1.0e-9) {
                e = {};
                d.sharedEasing = false;
            }
        }
        d.sharedFelt = {sharedPressure, sharedSlide, 0.0, sharedWheel};

        // Matrix routes to what every voice shares, once per sample.
        double gLfo1Rate = 0.0, gLfo1Amt = 0.0, gLfo2Rate = 0.0, gLfo2Amt = 0.0;
        LfoTimeMods gLfo1Time{}, gLfo2Time{};
        double gPhaserMix = 0.0, gPhaserRate = 0.0, gPhaserSweep = 0.0, gChorus = 0.0, gDelay = 0.0, gDelayTime = 0.0;
        double gReverb = 0.0, gReverbSize = 0.0, gMonoSub = 0.0;
        for (std::size_t slotIdx = 0; slotIdx < d.modMatrix.size(); ++slotIdx) {
            const auto& slot = d.modMatrix[slotIdx];
            if (slot.source == ModSource::off || std::abs(slot.amount) < 1.0e-4f || modDestInfo(slot.dest).perVoice)
                continue;
            double src = 0.0;
            switch (slot.source) {
            case ModSource::off:
            case ModSource::count:
                continue;
            case ModSource::velocity:
                src = d.lead.velocity;
                break;
            case ModSource::modWheel:
                src = mw;
                break;
            case ModSource::aftertouch:
                src = sharedPressure;
                break;
            case ModSource::timbre:
                src = sharedSlide;
                break;
            case ModSource::bend:
                src = sharedWheel;
                break;
            case ModSource::keyTrack:
                src = d.lead.key;
                break;
            case ModSource::envAmp:
                src = d.lead.ampEnv;
                break;
            case ModSource::envFilt:
                src = d.lead.filtEnv;
                break;
            case ModSource::lfo1:
                src = d.prevL1;
                break;
            case ModSource::lfo2:
                src = d.prevL2;
                break;
            default: // the macros
                src = macros[static_cast<std::size_t>(macroIndex(slot.source))];
                break;
            }
            // The route's map bends its source before the amount (straight through while it is empty).
            const double val =
                d.modMaps[slotIdx](src) * static_cast<double>(slot.amount) * modDestInfo(slot.dest).reach;
            switch (slot.dest) {
            case ModDest::lfo1Rate:
                gLfo1Rate += val;
                break;
            case ModDest::lfo1Amt:
                gLfo1Amt += val;
                break;
            case ModDest::lfo2Rate:
                gLfo2Rate += val;
                break;
            case ModDest::lfo2Amt:
                gLfo2Amt += val;
                break;
            case ModDest::lfo1Speed:
                gLfo1Time.speedOctaves += val;
                break;
            case ModDest::lfo1Phase:
                gLfo1Time.phaseDeg += val;
                break;
            case ModDest::lfo1Swing:
                gLfo1Time.swing += val;
                break;
            case ModDest::lfo2Speed:
                gLfo2Time.speedOctaves += val;
                break;
            case ModDest::lfo2Phase:
                gLfo2Time.phaseDeg += val;
                break;
            case ModDest::lfo2Swing:
                gLfo2Time.swing += val;
                break;
            case ModDest::phaserMix:
                gPhaserMix += val;
                break;
            case ModDest::phaserRate:
                gPhaserRate += val;
                break;
            case ModDest::phaserFreq:
                gPhaserSweep += val;
                break;
            case ModDest::chorusMix:
                gChorus += val;
                break;
            case ModDest::delayMix:
                gDelay += val;
                break;
            case ModDest::delayTime:
                gDelayTime += val;
                break;
            case ModDest::reverbMix:
                gReverb += val;
                break;
            case ModDest::reverbDecay:
                gReverbSize += val;
                break;
            case ModDest::monoSubHz:
                gMonoSub += val;
                break;
            default:
                break;
            }
        }
        const double l1Amt = std::clamp(lfo1Amt + gLfo1Amt, -1.0, 1.0);
        const double l2Amt = std::clamp(lfo2Amt + gLfo2Amt, -1.0, 1.0);
        // Each LFO's time as the matrix moves it: its rate in octaves (heard in Free and Free R), its speed in
        // octaves to the step it lands nearest, its phase and its swing.
        gLfo1Time.rateOctaves = gLfo1Rate;
        gLfo2Time.rateOctaves = gLfo2Rate;
        const auto moved = [](const LfoTimeMods& m) {
            return m.rateOctaves != 0.0 || m.speedOctaves != 0.0 || m.phaseDeg != 0.0 || m.swing != 0.0;
        };
        const hba::dsp::LaneTime t1 = moved(gLfo1Time) ? lfoTime(params, 0, gLfo1Time) : lfo1Set;
        const hba::dsp::LaneTime t2 = moved(gLfo2Time) ? lfoTime(params, 1, gLfo2Time) : lfo2Set;

        const double curPpq = transport.ppq + static_cast<double>(i) * beatsPerSample;
        const double l1 =
            d.lfo1.process(t1, lfo1Shape, d.customCurves[0], 0, transport.playing, curPpq, beatsPerSample, baseDt);
        const double l2 =
            d.lfo2.process(t2, lfo2Shape, d.customCurves[1], 1, transport.playing, curPpq, beatsPerSample, baseDt);
        lastLfo1 = l1;
        lastLfo2 = l2;
        lastLfoSend = {l1 * l1Amt, l2 * l2Amt};
        lastLfoDepth = {l1Amt, l2Amt};
        lastLfoTime = {t1, t2};
        d.prevL1 = l1;
        d.prevL2 = l2;

        const double l1Mod = l1 * l1Amt;
        const double l2Mod = l2 * l2Amt;

        double cut1OctMod = 0.0;
        double cut2OctMod = 0.0;
        double morphMod = 0.0;
        double pitchModSemi = 0.0;
        double osc2PitchModSemi = 0.0;
        double detuneMod = 0.0;
        double shapeMod = 0.0;
        double fBalMod = 0.0;
        double driveMod = 0.0;
        double fmMod = 0.0;
        double res1Mod = 0.0;
        double phaserMod = 0.0;
        double panMod = 0.0;

        double filterFmDepth = 0.0;
        double envToMorph = 0.0;
        double envToDrive = 0.0;
        double envToFm = 0.0;
        double envToSync = 0.0;
        double envToPitchSt = 0.0;

        switch (lfo1Dest) {
        case Lfo1Dest::cutoff1:
            cut1OctMod += l1Mod * 3.0;
            break;
        case Lfo1Dest::cutoffBoth:
            cut1OctMod += l1Mod * 3.0;
            cut2OctMod += l1Mod * 3.0;
            break;
        case Lfo1Dest::wtMorph:
            morphMod += l1Mod * 0.5;
            break;
        case Lfo1Dest::pitch:
            pitchModSemi += l1Mod * 1.5;
            break;
        case Lfo1Dest::hyperDetune:
            detuneMod += l1Mod * 0.45;
            break;
        case Lfo1Dest::shapePw:
            shapeMod += l1Mod * 0.45;
            break;
        case Lfo1Dest::filterBalance:
            fBalMod += l1Mod * 0.8;
            break;
        case Lfo1Dest::drive:
            driveMod += l1Mod * 0.5;
            break;
        case Lfo1Dest::filterFm:
            filterFmDepth += std::max(0.0, l1Amt) * (0.5 + 0.5 * l1);
            break;
        case Lfo1Dest::envMorph:
            envToMorph += l1Amt;
            break;
        case Lfo1Dest::envDrive:
            envToDrive += l1Amt;
            break;
        }

        switch (lfo2Dest) {
        case Lfo2Dest::wtMorph:
            morphMod += l2Mod * 0.5;
            break;
        case Lfo2Dest::cutoff2:
            cut2OctMod += l2Mod * 3.0;
            break;
        case Lfo2Dest::osc2Pitch:
            osc2PitchModSemi += l2Mod * 2.0;
            break;
        case Lfo2Dest::shapePw:
            shapeMod += l2Mod * 0.45;
            break;
        case Lfo2Dest::phaserFreq:
            phaserMod += l2Mod;
            break;
        case Lfo2Dest::fmAmount:
            fmMod += l2Mod * 0.5;
            break;
        case Lfo2Dest::res1:
            res1Mod += l2Mod * 0.4;
            break;
        case Lfo2Dest::pan:
            panMod += l2Mod * 0.75;
            break;
        case Lfo2Dest::filterFm:
            filterFmDepth += std::abs(l2Amt);
            break;
        case Lfo2Dest::envFm:
            envToFm += l2Amt;
            break;
        case Lfo2Dest::envSync:
            envToSync += l2Amt;
            break;
        case Lfo2Dest::envPitch:
            envToPitchSt += l2Amt * 24.0;
            break;
        }

        const double effMorphBase = std::clamp(morphBase + morphMod, 0.0, 1.0);
        const double effDetune = std::clamp(detBase + detuneMod, 0.0, 1.0);
        const double effShape = std::clamp(shapeBase + shapeMod, 0.0, 1.0);
        const double effDriveBase = std::clamp(driveBase + driveMod, 0.0, 1.0);
        const double effFBal = std::clamp(fBalBase + fBalMod, -1.0, 1.0);
        const double effRes1 = std::clamp(res1Base + res1Mod, 0.0, 1.0);
        const double effFmBase = std::clamp(fmBase + fmMod, 0.0, 1.0);

        // The mix law the editor draws (vl::oscMixGains): Osc 2's share of an equal-power crossfade.
        const auto mixGains = oscMixGains(oscBal);
        const double o1Gain = mixGains.osc1 * kOscMixLevel;
        const double o2Gain = mixGains.osc2 * kOscMixLevel;

        for (std::size_t r = 0; r < voiceRouteCount; ++r) {
            auto& route = voiceRoutes[r];
            if (!route.shared)
                continue;
            const double src =
                route.source == ModSource::modWheel ? mw : macros[static_cast<std::size_t>(macroIndex(route.source))];
            route.value = d.modMaps[route.slot](src) * route.amount * route.reach;
        }

        std::array<float, 4> osBufL{};
        std::array<float, 4> osBufR{};
        std::array<float, 4> osDirectSub{};

        const detail::UserWavetable* activeUserWt = d.currentUserWt();
        Impl::LeadSources lead{};
        std::uint64_t leadAge = 0;
        bool leadFound = false;
        bool heldFound = false;
        bool liveSeen = false;

        std::array<double, kStageTapCount> stageAcc{};
        std::array<std::array<float, 4>, kStageTapCount - 1> stageOs{};
        for (int s = 0; s < osN; ++s) {
            for (auto& x : stageAcc)
                x = 0.0;
            double busL = 0.0;
            double busR = 0.0;
            double busDirectSub = 0.0;

            for (auto& v : d.voices) {
                if (!v.active)
                    continue;

                const auto& hm = v.held;
                const auto stageSec = [](double sec, double octaves) noexcept HBA_NONBLOCKING {
                    return octaves == 0.0 ? sec : sec * std::exp2(octaves);
                };
                const double ampEnvVal = v.ampEnv.process(osDt, stageSec(ampA, hm.ampA), stageSec(ampD, hm.ampD),
                                                          ampS + hm.ampS, stageSec(ampR, hm.ampR));
                if (!v.ampEnv.active()) {
                    v.active = false;
                    v.lastEnvFilt = 0.0;
                    continue;
                }
                const double filtEnvVal = v.filtEnv.process(osDt, stageSec(fltA, hm.fltA), stageSec(fltD, hm.fltD),
                                                            fltS + hm.fltS, stageSec(fltR, hm.fltR));
                v.lastEnvFilt = filtEnvVal;
                v.punchEnv *= punchDecay;
                v.playedVelocity += d.velocityCoef * (static_cast<double>(v.velocity) - v.playedVelocity);

                // What this voice is bent, pressed and slid by: the channel-wide ones, or its own on top of the
                // channel-wide bend for a note on an MPE member channel.
                double vBend = bend, vPressure = at, vSlide = (d.timbre - 0.5) * 2.0, vWheel = wheel;
                if (v.channel > 0) {
                    auto& e = v.expression;
                    const auto& target = v.expressionTarget;
                    e.bend += d.bendCoef * (target.bend - e.bend);
                    e.pressure += d.pressureCoef * (target.pressure - e.pressure);
                    e.slide += d.slideCoef * (target.slide - e.slide);
                    vBend = bend + e.bend;
                    vPressure = e.pressure;
                    vSlide = (e.slide - 0.5) * 2.0;
                    vWheel = std::clamp(wheel + e.bend / d.memberBendRangeSt, -1.0, 1.0);
                }
                if (v.handed) {
                    v.ease = {v.felt.pressure - vPressure, v.felt.slide - vSlide, v.felt.bend - (vBend - bend),
                              v.felt.wheel - vWheel};
                    v.handed = false;
                    v.easing = true;
                }
                if (v.easing) {
                    auto& e = v.ease;
                    vPressure = std::clamp(vPressure + e.pressure, 0.0, 1.0);
                    vSlide = std::clamp(vSlide + e.slide, -1.0, 1.0);
                    vBend += e.bend;
                    vWheel = std::clamp(vWheel + e.wheel, -1.0, 1.0);
                    e.pressure -= d.pressureCoef * e.pressure;
                    e.slide -= d.slideCoef * e.slide;
                    e.bend -= d.bendCoef * e.bend;
                    e.wheel -= d.bendCoef * e.wheel;
                    if (std::abs(e.pressure) + std::abs(e.slide) + std::abs(e.bend) + std::abs(e.wheel) < 1.0e-9) {
                        e = {};
                        v.easing = false;
                    }
                }
                v.felt = {vPressure, vSlide, vBend - bend, vWheel};

                // Evaluate per-voice Modulation Matrix (and Unison LFO Phase Spread!)
                double mCut1 = 0.0, mCut2 = 0.0, mRes1 = 0.0, mRes2 = 0.0;
                double mDrive = 0.0, mMorph = 0.0, mShape = 0.0, mOsc2Semi = 0.0;
                double mFm = 0.0, mSync = 0.0, mRing = 0.0, mFBal = 0.0, mPan = 0.0;
                double mDetune = 0.0, mDensity = 0.0, mSpread = 0.0, mBal = 0.0, mSub = 0.0, mNoise = 0.0;
                double mFine = 0.0, mKeyTrack = 0.0, mEnvAmt = 0.0, mLevelDb = 0.0;
                Voice::HeldMods nextHeld{};

                const double vL1 = (v.unisonLfoOffset > 1.0e-5)
                                       ? d.lfo1.valueAt(v.unisonLfoOffset, lfo1Shape, d.customCurves[0], 0,
                                                        v.spreadValues[0], v.freshSpread)
                                       : l1;
                const double vL2 = (v.unisonLfoOffset > 1.0e-5)
                                       ? d.lfo2.valueAt(v.unisonLfoOffset, lfo2Shape, d.customCurves[1], 1,
                                                        v.spreadValues[1], v.freshSpread)
                                       : l2;

                // In Uni 4x LFO mode, apply each voice's quadrature LFO phase spread even to primary LFO1/LFO2!
                if (v.unisonLfoOffset > 1.0e-5) {
                    v.spreadValues = {vL1, vL2};
                    v.freshSpread = false;
                    const double dl1 = (vL1 - l1) * l1Amt;
                    const double dl2 = (vL2 - l2) * l2Amt;
                    if (lfo1Dest == Lfo1Dest::cutoff1 || lfo1Dest == Lfo1Dest::cutoffBoth)
                        mCut1 += dl1 * 3.0;
                    if (lfo1Dest == Lfo1Dest::cutoffBoth)
                        mCut2 += dl1 * 3.0;
                    if (lfo1Dest == Lfo1Dest::wtMorph)
                        mMorph += dl1 * 0.5;
                    if (lfo2Dest == Lfo2Dest::cutoff2)
                        mCut2 += dl2 * 3.0;
                    if (lfo2Dest == Lfo2Dest::wtMorph)
                        mMorph += dl2 * 0.5;
                }

                const double vKeyNorm = std::clamp((v.currentPitchMidi - 60.0) / 36.0, -1.0, 1.0);

                for (std::size_t r = 0; r < voiceRouteCount; ++r) {
                    const auto& route = voiceRoutes[r];
                    double src = 0.0;
                    switch (route.source) {
                    case ModSource::velocity:
                        src = v.playedVelocity;
                        break;
                    case ModSource::aftertouch:
                        src = vPressure;
                        break;
                    case ModSource::timbre:
                        src = vSlide;
                        break;
                    case ModSource::keyTrack:
                        src = vKeyNorm;
                        break;
                    case ModSource::envAmp:
                        src = ampEnvVal;
                        break;
                    case ModSource::envFilt:
                        src = filtEnvVal;
                        break;
                    case ModSource::lfo1:
                        src = vL1;
                        break;
                    case ModSource::lfo2:
                        src = vL2;
                        break;
                    case ModSource::bend:
                        src = vWheel;
                        break;
                    default: // one every voice shares: `route.value` has it
                        break;
                    }
                    // The route's map bends its source first (straight through while it is empty). How far
                    // a full-depth route moves each destination comes from one table, which the editor
                    // draws from too.
                    const double val =
                        route.shared ? route.value : d.modMaps[route.slot](src) * route.amount * route.reach;
                    switch (route.dest) {
                    case ModDest::cutoff1:
                        mCut1 += val;
                        break;
                    case ModDest::cutoff2:
                        mCut2 += val;
                        break;
                    case ModDest::res1:
                        mRes1 += val;
                        break;
                    case ModDest::res2:
                        mRes2 += val;
                        break;
                    case ModDest::drive:
                        mDrive += val;
                        break;
                    case ModDest::wtMorph:
                        mMorph += val;
                        break;
                    case ModDest::osc1Shape:
                        mShape += val;
                        break;
                    case ModDest::osc2Pitch:
                        mOsc2Semi += val;
                        break;
                    case ModDest::fmAmount:
                        mFm += val;
                        break;
                    case ModDest::syncAmount:
                        mSync += val;
                        break;
                    case ModDest::ringMod:
                        mRing += val;
                        break;
                    case ModDest::filterBalance:
                        mFBal += val;
                        break;
                    case ModDest::pan:
                        mPan += val;
                        break;
                    case ModDest::hyperDetune:
                        mDetune += val;
                        break;
                    case ModDest::hyperDensity:
                        mDensity += val;
                        break;
                    case ModDest::hyperSpread:
                        mSpread += val;
                        break;
                    case ModDest::oscBalance:
                        mBal += val;
                        break;
                    case ModDest::subLevel:
                        mSub += val;
                        break;
                    case ModDest::noiseLevel:
                        mNoise += val;
                        break;
                    case ModDest::osc2Fine:
                        mFine += val;
                        break;
                    case ModDest::keyTrack:
                        mKeyTrack += val;
                        break;
                    case ModDest::filtEnvAmt:
                        mEnvAmt += val;
                        break;
                    case ModDest::ampAttack:
                        nextHeld.ampA += val;
                        break;
                    case ModDest::ampDecay:
                        nextHeld.ampD += val;
                        break;
                    case ModDest::ampSustain:
                        nextHeld.ampS += val;
                        break;
                    case ModDest::ampRelease:
                        nextHeld.ampR += val;
                        break;
                    case ModDest::filtAttack:
                        nextHeld.fltA += val;
                        break;
                    case ModDest::filtDecay:
                        nextHeld.fltD += val;
                        break;
                    case ModDest::filtSustain:
                        nextHeld.fltS += val;
                        break;
                    case ModDest::filtRelease:
                        nextHeld.fltR += val;
                        break;
                    case ModDest::glide:
                        nextHeld.glide += val;
                        break;
                    case ModDest::level:
                        mLevelDb += val;
                        break;
                    default: // shared destinations are applied once per sample, above
                        break;
                    }
                }
                v.held = nextHeld;

                // Glide runs after the matrix, so a route to it acts from a note's first sample (the
                // matrix's key source reads the pitch a sample old, which no one can hear). It arrives at
                // the glide time (vl::glideProgressAt).
                const double vGlideSec =
                    nextHeld.glide != 0.0 ? std::clamp(glideSec + nextHeld.glide, 0.0, 1.5) : glideSec;
                v.targetPitchMidi = d.tuning.keyMidi(v.note);
                v.advanceGlide(osDt, vGlideSec);

                // This voice's own versions of what the matrix moves.
                const double vDetune = std::clamp(effDetune + mDetune, 0.0, 1.0);
                const double vDensity = std::clamp(densBase + mDensity, 1.0, 9.0);
                const double vSpread = std::clamp(spreadBase + mSpread, 0.0, 1.0);
                const double vSubLvl = std::clamp(subLvl + mSub, 0.0, 1.0);
                const double vNoiseLvl = std::clamp(noiseLvl + mNoise, 0.0, 1.0);
                const double vKeyTrack = std::clamp(keyTrack + mKeyTrack, 0.0, 1.0);
                const double vEnvAmt = std::clamp(filtEnvAmt + mEnvAmt, -1.0, 1.0);
                double vO1Gain = o1Gain, vO2Gain = o2Gain;
                if (mBal != 0.0) {
                    const auto voiceGains = oscMixGains(oscBal + mBal);
                    vO1Gain = voiceGains.osc1 * kOscMixLevel;
                    vO2Gain = voiceGains.osc2 * kOscMixLevel;
                }

                if (s == 0 && v.unisonSlot == 0) {
                    if (!leadFound || v.age > leadAge) {
                        leadFound = true;
                        leadAge = v.age;
                        lead.velocity = v.playedVelocity;
                        lead.key = vKeyNorm;
                        lead.ampEnv = ampEnvVal;
                        lead.filtEnv = filtEnvVal;
                    }
                    if (v.gate && (!heldFound || v.age > lead.age)) {
                        heldFound = true;
                        lead.member = v.channel > 0;
                        lead.age = v.age;
                        lead.pressure = vPressure;
                        lead.slide = vSlide;
                        lead.bend = vWheel;
                    }
                }

                const double punchSemi = (subShape == SubShape::directPunch) ? (18.0 * v.punchEnv) : 0.0;
                const double unisonDetuneSemi =
                    v.unisonDetuneFactor * v.detuneCurve(hba::dsp::hyperDetuneCurve, vDetune) * 0.42;
                const double voiceMidi = v.currentPitchMidi + octaveSemi + vBend + pitchModSemi +
                                         envToPitchSt * filtEnvVal + punchSemi + unisonDetuneSemi;
                const double glideDelta = v.currentPitchMidi - v.targetPitchMidi;
                const double freq1Offset = glideDelta + octaveSemi + vBend + pitchModSemi + envToPitchSt * filtEnvVal +
                                           punchSemi + unisonDetuneSemi;
                const double freq1 = std::clamp(d.tuning.noteToHz(v.note, freq1Offset, v.osc1Ratio),
                                                hba::dsp::midiToHz(8.0), hba::dsp::midiToHz(127.0));

                const double vSync = std::clamp(syncBase + envToSync * filtEnvVal + mSync, 0.0, 1.0);
                const double vFm = std::clamp(effFmBase + envToFm * filtEnvVal + mFm, 0.0, 1.0);
                const double vMorph = std::clamp(effMorphBase + envToMorph * filtEnvVal + mMorph, 0.0, 1.0);
                const double vDrive = std::clamp(effDriveBase + envToDrive * filtEnvVal + mDrive, 0.0, 1.0);
                const double vShape = std::clamp(effShape + mShape, 0.0, 1.0);
                const double vRing = std::clamp(ringBase + mRing, 0.0, 1.0);
                const double vRes1 = std::clamp(effRes1 + mRes1, 0.0, 0.99);
                const double vRes2 = std::clamp(res2Base + mRes2, 0.0, 0.99);
                const double vFBal = std::clamp(effFBal + mFBal, -1.0, 1.0);

                const double syncSweepSemi = vSync * 24.0;
                const double freq2Offset =
                    freq1Offset + osc2Semi + (osc2Fine + mFine) * 0.01 + syncSweepSemi + osc2PitchModSemi + mOsc2Semi;
                const double freq2 = std::clamp(d.tuning.noteToHz(v.note, freq2Offset, v.osc2Ratio),
                                                hba::dsp::midiToHz(8.0), hba::dsp::midiToHz(132.0));

                double o1L = 0.0, o1R = 0.0;
                const double o1Ago =
                    v.osc1.process(d.wtBank, activeUserWt, osc1Mode, osc1Wave, freq1, d.osRate, vDensity, vDetune,
                                   vSpread, vMorph, vShape, 0.0, Restart::kNone, o1L, o1R);
                const double o1Mono = 0.5 * (o1L + o1R);

                const double fmPhase = vFm * 1.85 * o1Mono;
                double o2L = 0.0, o2R = 0.0;
                v.osc2.process(d.wtBank, activeUserWt, osc2Mode, osc2Wave, freq2, d.osRate, std::min(vDensity, 5.0),
                               vDetune, vSpread, vMorph, vShape, fmPhase, vSync > 0.005 ? o1Ago : Restart::kNone, o2L,
                               o2R);

                // Phase-coherent Sub Oscillator (-1 octave, or Direct Mono Sub Bypass!)
                const double subFreq =
                    subShape == SubShape::directPunch
                        ? std::clamp(
                              d.tuning.noteToHz(v.note, glideDelta + octaveSemi + vBend + punchSemi - 12.0, v.subRatio),
                              hba::dsp::midiToHz(8.0), hba::dsp::midiToHz(110.0))
                        : (std::clamp(d.tuning.noteToHz(v.note,
                                                        glideDelta + octaveSemi + vBend + pitchModSemi +
                                                            envToPitchSt * filtEnvVal + punchSemi,
                                                        v.subRatio),
                                      hba::dsp::midiToHz(8.0), hba::dsp::midiToHz(127.0)) *
                           0.5);
                const double subDt = std::clamp(subFreq / d.osRate, 1.0e-6, 0.45);
                v.subPhase += subDt;
                if (v.subPhase >= 1.0)
                    v.subPhase -= std::floor(v.subPhase);
                double subSig = 0.0;
                if (vSubLvl > 0.001) {
                    if (subShape == SubShape::sine || subShape == SubShape::directSine ||
                        subShape == SubShape::directPunch)
                        subSig = std::sin(hba::dsp::kTwoPi * v.subPhase);
                    else if (subShape == SubShape::triangle || subShape == SubShape::directTri)
                        subSig = 1.0 - 4.0 * std::abs(v.subPhase - 0.5);
                    else
                        subSig = (v.subPhase < 0.5 ? 1.0 : -1.0) + polyBlep(v.subPhase, subDt) -
                                 polyBlep(v.subPhase + 0.5 - std::floor(v.subPhase + 0.5), subDt);
                }

                double nL = 0.0, nR = 0.0;
                if (vNoiseLvl > 0.0005) {
                    nL = v.noiseRng.nextBipolar() * vNoiseLvl * d.noiseGain;
                    nR = v.noiseRng.nextBipolar() * vNoiseLvl * d.noiseGain;
                }

                const double ringL = o1L * o2L * 1.4 * vRing;
                const double ringR = o1R * o2R * 1.4 * vRing;

                const double filteredSub = subIsDirect ? 0.0 : (subSig * vSubLvl * 0.72);
                const double mixL = o1L * vO1Gain + o2L * vO2Gain + filteredSub + nL + ringL;
                const double mixR = o1R * vO1Gain + o2R * vO2Gain + filteredSub + nR + ringR;

                const double ktOct = vKeyTrack * ((voiceMidi - 60.0) / 12.0);
                const double envOct = vEnvAmt * (0.45 + 0.55 * v.playedVelocity) * filtEnvVal * 5.2;
                const double punchFiltOct = v.monoPunchMode ? (1.8 * v.punchEnv) : 0.0;
                const double audioFmOct = filterFmDepth * 2.2 * o1Mono;
                const double fc1 = std::clamp(
                    cut1Base * v.cutoff1Ratio(ktOct + envOct + cut1OctMod + mCut1 + punchFiltOct + audioFmOct), 22.0,
                    19500.0);
                double fc2 = cut2Base;
                if (cutoffLink) {
                    const double offsetRatio = cut2Base / 2400.0;
                    fc2 = std::clamp(fc1 * offsetRatio * v.cutoff2Ratio(mCut2), 22.0, 19500.0);
                } else {
                    fc2 = std::clamp(cut2Base * v.cutoff2Ratio(ktOct + envOct * 0.75 + cut2OctMod + mCut2), 22.0,
                                     19500.0);
                }

                double sigL = mixL;
                double sigR = mixR;

                // Editor stage taps (see StageTap); the routing cases below fill in what they produce.
                double tapSrcA = 0.5 * (mixL + mixR);
                double tapSrcB = tapSrcA;
                double tapF1 = 0.0;
                double tapSat = 0.0;
                double tapF2 = 0.0;

                // One set of coefficients per slot, for both channels; free while nothing moves.
                v.filt1Coefs.set(filterSpec(filt1Model, fc1, vRes1, postPole1Sat), d.filterRate);
                v.filt2Coefs.set(filterSpec(filt2Model, fc2, vRes2, postPole1Sat), d.filterRate);

                switch (routing) {
                case FilterRouting::serial4: {
                    double f1L = v.filt1L.process(v.filt1Coefs, sigL, -1.0);
                    double f1R = v.filt1R.process(v.filt1Coefs, sigR, 1.0);
                    tapF1 = 0.5 * (f1L + f1R);
                    if (!satPost) {
                        f1L = v.satL.process(f1L, satType, vDrive, freq1);
                        f1R = v.satR.process(f1R, satType, vDrive, freq1);
                        tapSat = 0.5 * (f1L + f1R);
                    }
                    double f2L = v.filt2L.process(v.filt2Coefs, f1L, -1.0);
                    double f2R = v.filt2R.process(v.filt2Coefs, f1R, 1.0);
                    tapF2 = 0.5 * (f2L + f2R);
                    if (satPost) {
                        f2L = v.satL.process(f2L, satType, vDrive, freq1);
                        f2R = v.satR.process(f2R, satType, vDrive, freq1);
                        tapSat = 0.5 * (f2L + f2R);
                    }
                    // Balance crossfades the chain's two taps, after Filter 1 and after Filter 2, across its
                    // whole travel (vl::filterBalanceShare): Centre is half of each.
                    const double blend2 = filterBalanceShare(vFBal);
                    sigL = f1L * (1.0 - blend2) + f2L * blend2;
                    sigR = f1R * (1.0 - blend2) + f2R * blend2;
                    break;
                }

                case FilterRouting::serial6: {
                    // True resonant 6-pole (36 dB/oct) cascade with S1 inter-stage limiting!
                    double f1L = v.filt1L.process(v.filt1Coefs, sigL, -1.0);
                    double f1R = v.filt1R.process(v.filt1Coefs, sigR, 1.0);
                    tapF1 = 0.5 * (f1L + f1R);
                    if (!satPost) {
                        f1L = v.satL.process(f1L, satType, vDrive, freq1);
                        f1R = v.satR.process(f1R, satType, vDrive, freq1);
                        tapSat = 0.5 * (f1L + f1R);
                    }
                    const double ser6Hz = std::min(fc1 * 1.08, 19000.0);
                    const double qSer6 = 0.78 + 4.8 * vRes1 * vRes1;
                    if (ser6Hz != v.ser6Hz || qSer6 != v.ser6Q || d.osRate != v.ser6Rate) {
                        v.ser6Hz = ser6Hz;
                        v.ser6Q = qSer6;
                        v.ser6Rate = d.osRate;
                        v.ser6Coefs = hba::dsp::SvfCoefs::make(ser6Hz, qSer6, d.osRate);
                    }
                    f1L = hba::dsp::softS1Limit(v.ser6L.lowpass(v.ser6Coefs, f1L), 1.45);
                    f1R = hba::dsp::softS1Limit(v.ser6R.lowpass(v.ser6Coefs, f1R), 1.45);
                    double f2L = v.filt2L.process(v.filt2Coefs, f1L, -1.0);
                    double f2R = v.filt2R.process(v.filt2Coefs, f1R, 1.0);
                    tapF2 = 0.5 * (f2L + f2R);
                    if (satPost) {
                        f2L = v.satL.process(f2L, satType, vDrive, freq1);
                        f2R = v.satR.process(f2R, satType, vDrive, freq1);
                        tapSat = 0.5 * (f2L + f2R);
                    }
                    sigL = f2L;
                    sigR = f2R;
                    break;
                }

                case FilterRouting::parallel: {
                    double f1L = v.filt1L.process(v.filt1Coefs, sigL, -1.0);
                    double f1R = v.filt1R.process(v.filt1Coefs, sigR, 1.0);
                    tapF1 = 0.5 * (f1L + f1R);
                    if (!satPost) {
                        f1L = v.satL.process(f1L, satType, vDrive, freq1);
                        f1R = v.satR.process(f1R, satType, vDrive, freq1);
                        tapSat = 0.5 * (f1L + f1R);
                    }
                    const double f2L = v.filt2L.process(v.filt2Coefs, sigL, -1.0);
                    const double f2R = v.filt2R.process(v.filt2Coefs, sigR, 1.0);
                    const double w2 = filterBalanceShare(vFBal);
                    const double w1 = 1.0 - w2;
                    sigL = f1L * w1 + f2L * w2;
                    sigR = f1R * w1 + f2R * w2;
                    tapF2 = 0.5 * (f2L + f2R);
                    if (satPost) {
                        sigL = v.satL.process(sigL, satType, vDrive, freq1);
                        sigR = v.satR.process(sigR, satType, vDrive, freq1);
                        tapSat = 0.5 * (sigL + sigR);
                    }
                    break;
                }

                case FilterRouting::split: {
                    double src1L = o1L * vO1Gain + filteredSub + nL * 0.5;
                    double src1R = o1R * vO1Gain + filteredSub + nR * 0.5;
                    double src2L = o2L * vO2Gain + ringL + nL * 0.5;
                    double src2R = o2R * vO2Gain + ringR + nR * 0.5;
                    tapSrcA = 0.5 * (src1L + src1R);
                    tapSrcB = 0.5 * (src2L + src2R);

                    double f1L = v.filt1L.process(v.filt1Coefs, src1L, -1.0);
                    double f1R = v.filt1R.process(v.filt1Coefs, src1R, 1.0);
                    tapF1 = 0.5 * (f1L + f1R);
                    if (!satPost) {
                        f1L = v.satL.process(f1L, satType, vDrive, freq1);
                        f1R = v.satR.process(f1R, satType, vDrive, freq1);
                        tapSat = 0.5 * (f1L + f1R);
                    }
                    const double f2L = v.filt2L.process(v.filt2Coefs, src2L, -1.0);
                    const double f2R = v.filt2R.process(v.filt2Coefs, src2R, 1.0);
                    const double w2 = filterBalanceShare(vFBal);
                    const double w1 = 1.0 - w2;
                    sigL = (f1L * w1 + f2L * w2) * 1.45;
                    sigR = (f1R * w1 + f2R * w2) * 1.45;
                    tapF2 = 0.5 * (f2L + f2R);
                    if (satPost) {
                        sigL = v.satL.process(sigL, satType, vDrive, freq1);
                        sigR = v.satR.process(sigR, satType, vDrive, freq1);
                        tapSat = 0.5 * (sigL + sigR);
                    }
                    break;
                }
                }

                const double velGain = 0.25 + 0.75 * v.playedVelocity;
                const double punchAmpBoost = v.monoPunchMode ? (1.0 + 0.55 * v.punchEnv) : 1.0;
                const double levelGain = mLevelDb != 0.0 ? hba::dsp::dbToGain(std::min(mLevelDb, 12.0)) : 1.0;
                const double vGain = ampEnvVal * velGain * punchAmpBoost * v.unisonGain * 0.42 * levelGain;
                const double totalPan = std::clamp(panMod + mPan + v.unisonPan * vSpread * 0.85, -1.0, 1.0);
                const double panL = std::clamp(1.0 - totalPan * 0.5, 0.15, 1.45);
                const double panR = std::clamp(1.0 + totalPan * 0.5, 0.15, 1.45);
                busL += sigL * vGain * panL;
                busR += sigR * vGain * panR;
                if (d.tapsOn) {
                    stageAcc[static_cast<std::size_t>(StageTap::sourceA)] += tapSrcA * vGain;
                    stageAcc[static_cast<std::size_t>(StageTap::sourceB)] += tapSrcB * vGain;
                    stageAcc[static_cast<std::size_t>(StageTap::filter1)] += tapF1 * vGain;
                    stageAcc[static_cast<std::size_t>(StageTap::saturator)] += tapSat * vGain;
                    stageAcc[static_cast<std::size_t>(StageTap::filter2)] += tapF2 * vGain;
                    stageAcc[static_cast<std::size_t>(StageTap::voices)] += 0.5 * (sigL + sigR) * vGain;
                }
                // Only primary unison voice (slot 0) feeds Direct Sub so sub stays 100% phase-locked under 4x Unison!
                if (subIsDirect && vSubLvl > 0.001 && v.unisonSlot == 0)
                    busDirectSub += subSig * vSubLvl * ampEnvVal * velGain * punchAmpBoost * levelGain * 0.46;

                if (s == 0 && v.note == d.lastNote && v.unisonSlot == 0) {
                    // The live values the editor draws: this voice's, with its own routes.
                    liveSeen = true;
                    lastEffCut1 = fc1;
                    lastEffCut2 = fc2;
                    lastEffDrive = vDrive;
                    lastEffMorph = vMorph;
                    lastEffDetune = vDetune;
                    lastEffShape = vShape;
                    lastEffBal = vFBal;
                    lastEffDensity = vDensity;
                    lastEffRes1 = vRes1;
                    lastEffRes2 = vRes2;
                }
            }

            if (d.tapsOn) {
                for (std::size_t t = 0; t < stageOs.size(); ++t)
                    stageOs[t][static_cast<std::size_t>(s)] = static_cast<float>(stageAcc[t]);
            }
            osBufL[static_cast<std::size_t>(s)] = static_cast<float>(busL);
            osBufR[static_cast<std::size_t>(s)] = static_cast<float>(busR);
            osDirectSub[static_cast<std::size_t>(s)] = static_cast<float>(busDirectSub);
        }

        // With every voice gone the envelopes are at rest, but the last velocity and key stand: an
        // effect they set must not snap back and cut its own tail.
        if (leadFound) {
            d.lead = lead;
        } else {
            d.lead.ampEnv = d.lead.filtEnv = 0.0;
            d.lead.member = false;
        }

        double outL = static_cast<double>(d.decimatorL.process(osBufL.data()));
        double outR = static_cast<double>(d.decimatorR.process(osBufR.data()));
        const double directSub = static_cast<double>(d.decimatorDirectSub.process(osDirectSub.data()));

        d.character.process(outL, outR, charMode);
        const auto unit = [](double v) { return std::clamp(v, 0.0, 1.0); };
        const double fxPhaserRate = gPhaserRate != 0.0 ? phaserRate * std::exp2(gPhaserRate) : phaserRate;
        const double fxDelayTime =
            gDelayTime != 0.0 ? std::clamp(delayTime * std::exp2(gDelayTime), 0.04, 1.0) : delayTime;
        const double fxReverbSize =
            gReverbSize != 0.0 ? std::clamp(reverbDecay * std::exp2(gReverbSize), 0.2, 8.0) : reverbDecay;
        d.phaser.process(outL, outR, unit(phaserMix + gPhaserMix), fxPhaserRate, phaserMod + gPhaserSweep);
        d.chorus.process(outL, outR, unit(chorusMix + gChorus));
        d.delay.process(outL, outR, unit(delayMix + gDelay), fxDelayTime);
        d.reverb.process(outL, outR, unit(reverbMix + gReverb), fxReverbSize);

        // LR4 Linkwitz-Riley Mono Sub Crossover
        const double crossHz = gMonoSub != 0.0 ? std::clamp(monoSubHz * std::exp2(gMonoSub), 20.0, 180.0) : monoSubHz;
        if (crossHz > 22.0) {
            if (crossHz != d.monoSplitHz || d.sampleRate != d.monoSplitRate) {
                d.monoSplitHz = crossHz;
                d.monoSplitRate = d.sampleRate;
                d.monoSplitCoefs = hba::dsp::butterworth(crossHz, d.sampleRate);
            }
            double lowL = 0.0, hiL = 0.0, lowR = 0.0, hiR = 0.0;
            d.monoSplitL.process(d.monoSplitCoefs, outL, lowL, hiL);
            d.monoSplitR.process(d.monoSplitCoefs, outR, lowR, hiR);
            const double lowMono = 0.5 * (lowL + lowR);
            outL = lowMono + hiL;
            outR = lowMono + hiR;
        }

        outL += directSub;
        outR += directSub;

        outL *= outGain;
        outR *= outGain;
        d.limiter.process(outL, outR, limiterCeil, 1.0);

        const float fL = (std::isfinite(outL) && std::abs(outL) > 1.0e-30) ? static_cast<float>(outL) : 0.0f;
        const float fR = (std::isfinite(outR) && std::abs(outR) > 1.0e-30) ? static_cast<float>(outR) : 0.0f;
        left[i] = fL;
        right[i] = fR;

        blockPeakL = std::max(blockPeakL, std::abs(fL));
        blockPeakR = std::max(blockPeakR, std::abs(fR));

        if (d.tapsOn) {
            StageScope::Frame stageFrame{};
            for (std::size_t t = 0; t < stageOs.size(); ++t) {
                const float tap = d.tapDecimators[t].process(stageOs[t].data());
                stageFrame[t] = std::isfinite(tap) ? tap : 0.0f; // one bad sample must not poison the display
            }
            stageFrame[static_cast<std::size_t>(StageTap::output)] = 0.5f * (fL + fR);
            d.stageScope.push(stageFrame);
        }

        if (!liveSeen) {
            // No note of its own: what every voice shares (the controls with the LFOs on them).
            lastEffDetune = effDetune;
            lastEffShape = effShape;
            lastEffBal = effFBal;
            lastEffDensity = densBase;
            lastEffRes1 = std::min(effRes1, 0.99);
            lastEffRes2 = std::min(res2Base, 0.99);
        }
    }

    d.meterPeakL = std::max(blockPeakL, d.meterPeakL * 0.90f);
    d.meterPeakR = std::max(blockPeakR, d.meterPeakR * 0.90f);
    d.snap.peakDbLeft =
        d.meterPeakL > 1.0e-5f ? static_cast<float>(20.0 * std::log10(static_cast<double>(d.meterPeakL))) : -96.0f;
    d.snap.peakDbRight =
        d.meterPeakR > 1.0e-5f ? static_cast<float>(20.0 * std::log10(static_cast<double>(d.meterPeakR))) : -96.0f;
    const double limG = std::max(d.limiter.gain(), 1.0e-6);
    d.snap.gainReductionDb = static_cast<float>(std::max(0.0, -20.0 * std::log10(limG)));

    int activeCount = 0;
    double maxAmp = 0.0;
    double maxFilt = 0.0;
    for (const auto& v : d.voices) {
        if (v.active) {
            ++activeCount;
            maxAmp = std::max(maxAmp, v.ampEnv.level());
            maxFilt = std::max(maxFilt, v.lastEnvFilt);
        }
    }
    d.snap.activeVoices = activeCount;
    d.snap.activeNote = activeCount > 0 ? d.lastNote : -1;
    d.snap.sounding = activeCount > 0 || blockPeakL > 1.0e-4f || blockPeakR > 1.0e-4f;
    d.snap.effCutoff1 = static_cast<float>(lastEffCut1);
    d.snap.effCutoff2 = static_cast<float>(lastEffCut2);
    d.snap.effDrive = static_cast<float>(lastEffDrive);
    d.snap.effMorph = static_cast<float>(lastEffMorph);
    d.snap.effDetune = static_cast<float>(lastEffDetune);
    d.snap.effFilterBal = static_cast<float>(lastEffBal);
    d.snap.effDensity = static_cast<float>(lastEffDensity);
    d.snap.effRes1 = static_cast<float>(lastEffRes1);
    d.snap.effRes2 = static_cast<float>(lastEffRes2);
    d.snap.lfo1Value = static_cast<float>(lastLfo1);
    d.snap.lfo2Value = static_cast<float>(lastLfo2);
    d.snap.lfo1Phase = static_cast<float>(d.lfo1.phase());
    d.snap.lfo2Phase = static_cast<float>(d.lfo2.phase());
    d.snap.lfoSend = {static_cast<float>(lastLfoSend[0]), static_cast<float>(lastLfoSend[1])};
    d.snap.lfoDepth = {static_cast<float>(lastLfoDepth[0]), static_cast<float>(lastLfoDepth[1])};
    d.snap.lfoTime = {d.lfo1.playedTime(lastLfoTime[0]), d.lfo2.playedTime(lastLfoTime[1])};
    d.snap.lfoClock = {d.lfo1.clock(), d.lfo2.clock()};
    d.snap.envAmpValue = static_cast<float>(maxAmp);
    d.snap.envFiltValue = static_cast<float>(maxFilt);
    d.updateOsc1Preview(osc1Mode, osc1Wave, lastEffMorph, lastEffShape, lastEffDetune);
}

TelemetrySnapshot Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->snap; }

const StageScope& Engine::stageScope() const noexcept { return impl_->stageScope; }

double Engine::sampleRate() const noexcept { return impl_->sampleRate; }

void Engine::oscillatorCycle(OscMode mode, int wave, float morph01, float shape01, float detune01, float voicePos,
                             float* cycle, int count) {
    if (cycle == nullptr || count <= 0)
        return;
    const auto& bank = detail::sharedWavetableBank();
    for (int i = 0; i < count; ++i) {
        const double ph = static_cast<double>(i) / static_cast<double>(count);
        const double v =
            oscPreviewSample(bank, nullptr, mode, wave, ph, static_cast<double>(morph01), static_cast<double>(shape01),
                             static_cast<double>(detune01), static_cast<double>(voicePos));
        cycle[i] = static_cast<float>(std::clamp(v, -1.25, 1.25));
    }
}

void Engine::saturatorCycle(SatType type, float drive01, float* shaped, int count) {
    if (shaped == nullptr || count <= 0)
        return;
    // A 187.5 Hz sine at 48 kHz: far above the DC blocker, slow enough that the anti-aliased
    // shapers behave as their static curves. Three cycles settle the state; the fourth is kept.
    constexpr double kRate = 48000.0;
    constexpr int kSettleCycles = 3;
    detail::ChannelSaturator sat;
    sat.prepare(kRate);
    const double step = hba::dsp::kTwoPi / static_cast<double>(count);
    for (int c = 0; c <= kSettleCycles; ++c) {
        for (int i = 0; i < count; ++i) {
            const double y = sat.process(std::sin(step * static_cast<double>(i)), type, static_cast<double>(drive01),
                                         kRate / static_cast<double>(count));
            if (c == kSettleCycles)
                shaped[i] = static_cast<float>(y);
        }
    }
}

void Engine::filterImpulse(bool second, int type, float cutoffHz, float res01, bool postPole1Sat, double sampleRate,
                           float* response, int count) {
    if (response == nullptr || count <= 0)
        return;
    const hba::dsp::FilterModel model =
        second ? filterModel(static_cast<Filt2Type>(type)) : filterModel(static_cast<Filt1Type>(type));
    hba::dsp::measureFilterImpulse(
        filterSpec(model, static_cast<double>(cutoffHz), static_cast<double>(res01), postPole1Sat), sampleRate,
        response, count);
}

void Engine::renderChord(const Params& params, double sampleRate, const std::vector<int>& notes, double holdSeconds,
                         double tailSeconds, int oversamplingFactor, std::vector<float>& outL, std::vector<float>& outR,
                         const ModMatrix& matrix, const LfoCurves& curves) {
    Engine eng;
    eng.prepare(sampleRate, 256, oversamplingFactor);
    eng.setCustomLfoCurves(curves);
    eng.setModMatrix(matrix);
    eng.setPlayMode(static_cast<PlayMode>(params.choice(ParamId::playMode)));

    const int holdFrames = std::max(1, static_cast<int>(std::lround(holdSeconds * sampleRate)));
    const int tailFrames = std::max(1, static_cast<int>(std::lround(tailSeconds * sampleRate)));
    const int totalFrames = holdFrames + tailFrames;

    outL.assign(static_cast<std::size_t>(totalFrames), 0.0f);
    outR.assign(static_cast<std::size_t>(totalFrames), 0.0f);

    for (int n : notes)
        eng.noteOn(n, 0.88f);

    Transport tr{};
    tr.bpm = 128.0;
    tr.playing = true;

    constexpr int kBlock = 256;
    bool released = false;
    for (int offset = 0; offset < totalFrames; offset += kBlock) {
        if (!released && offset >= holdFrames) {
            for (int n : notes)
                eng.noteOff(n);
            released = true;
        }
        const int count = std::min(kBlock, totalFrames - offset);
        eng.process(params, tr, outL.data() + offset, outR.data() + offset, count);
        tr.ppq += (tr.bpm / 60.0 / sampleRate) * static_cast<double>(count);
    }
}

} // namespace vl
