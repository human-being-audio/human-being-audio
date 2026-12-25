// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Shared analytical laws read by BOTH Orbit Tension's DSP engine and its UI pictures ("one table, two readers").
// Every response curve, orbital trajectory, tap geometry, and contextual control label lives here so
// the editor picture matches the sound to probe precision.
#pragma once

#include "co/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/nonlinear_mod.h>
#include <hba/dsp/scattering.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <span>
#include <string_view>

namespace co {

struct NodeControlLabels {
    std::string_view rate;
    std::string_view depth;
    std::string_view spread;
    std::string_view feedback;
    std::string_view summary;
};

inline constexpr std::array<NodeControlLabels, kNodeEngineCount> kNodeControlLabels{{
    {"Sweep", "Depth", "Stages", "Feedback", "12-stage asymmetric TPT phaser with re-entrant 3:2 stereo delay"},
    {"Orbit", "Radius", "Width", "Rotor/S&H", "Binaural 3D orbital Doppler with Horn+Rotor & S/H 3D step"},
    {"Tune", "Excite", "Damp", "Couple", "Envelope-tracked Van der Pol nonlinear formant resonator"},
    {"Scale", "Peak", "Tone", "Reflect", "3-band resonant cavity (264 / 736 / 6332 Hz) + 3-wall box"},
    {"Rate", "Depth", "Spread", "Regen", "8-voice jet-flange to SPX90 symphonic quadrature chorus"},
    {"Time", "Swirl", "Pattern", "Rev/Regen", "6-tap echo-to-resonator morphing vortex + reverse slices"},
    {"Shift", "Interval", "Window", "Spiral", "Harmonic dual micro-pitch detune, 5th & octave spiral"},
    {"Size", "Bloom", "Density", "Contour", "Non-exponential reverse-suction & Kronecker cloud halo"},
}};

constexpr const NodeControlLabels& nodeControlLabels(NodeEngine engine) noexcept {
    const auto idx = std::min(static_cast<std::size_t>(engine), kNodeControlLabels.size() - 1);
    return kNodeControlLabels[idx];
}

// Musical tempo-synced subdivision table in beats (quarter notes).
inline double syncedBeatsFromNorm(double u01, std::span<const double> table) noexcept HBA_NONBLOCKING {
    if (table.empty())
        return 1.0;
    const double clamped = std::clamp(u01, 0.0, 1.0);
    const auto idx = static_cast<std::size_t>(
        std::clamp<int>(static_cast<int>(std::lround(clamped * static_cast<double>(table.size() - 1u))), 0,
                        static_cast<int>(table.size() - 1u)));
    return table[idx];
}

inline constexpr std::array<double, 9> kSyncedCyclesBeats{16.0, 8.0, 4.0, 3.0, 2.0, 1.5, 1.0, 0.5, 0.25};
inline constexpr std::array<double, 8> kSyncedDelayBeats{0.125, 0.1875, 0.25, 0.375, 0.5, 0.75, 1.0, 1.5};

inline double syncedRateHz(double u01, double bpm, double swirl01) noexcept HBA_NONBLOCKING {
    const double effU = std::clamp(u01 * 0.78 + swirl01 * 0.22, 0.0, 1.0);
    const double beats = syncedBeatsFromNorm(effU, kSyncedCyclesBeats);
    return std::clamp(bpm, kMinBpm, kMaxBpm) / 60.0 / beats;
}

// The longest synced time: the longest divisions stop here at slow tempos.
inline constexpr double kMaxSyncedDelayMs = 920.0;

inline double syncedDelayMs(double u01, double bpm) noexcept HBA_NONBLOCKING {
    const double beats = syncedBeatsFromNorm(u01, kSyncedDelayBeats);
    const double beatMs = 60000.0 / std::clamp(bpm, kMinBpm, kMaxBpm);
    return std::clamp(beats * beatMs, 18.0, kMaxSyncedDelayMs);
}

// Phaser-DDL shared voicing (DP/4 algo 0x18: 4/6/8/12 asymmetric stages + re-entrant 3:2 stereo DDL).
struct PhaserDdlLaw {
    int stages = 12;
    double lfoHz = 0.5;
    double centerHz = 600.0;
    double sweepOct = 1.8;
    double stageSpread = 0.5;
    double feedback = -0.4;
    double delayLeftMs = 240.0;
    double delayRightMs = 160.0;
    double delayWet = 0.55;
    double reinject = 0.25;
    double stereoPhaseRad = 1.57;

    static PhaserDdlLaw make(double rate01, double depth01, double spread01, double fbBipolar, double morph01,
                             double swirl01, bool tempoSync = false, double bpm = 135.0) noexcept HBA_NONBLOCKING {
        const double r = std::clamp(rate01, 0.0, 1.0);
        const double d = std::clamp(depth01, 0.0, 1.0);
        const double sp = std::clamp(spread01, 0.0, 1.0);
        const double fb = std::clamp(fbBipolar, -1.0, 1.0);
        const double m = std::clamp(morph01, 0.0, 1.0);
        const double sw = std::clamp(swirl01, 0.0, 1.0);

        PhaserDdlLaw out{};
        if (sp < 0.25)
            out.stages = 4;
        else if (sp < 0.50)
            out.stages = 6;
        else if (sp < 0.75)
            out.stages = 8;
        else
            out.stages = 12;

        out.lfoHz = tempoSync ? syncedRateHz(r, bpm, sw) : (0.05 * std::exp2((r * 4.8) + sw * 1.1));
        out.centerHz = 140.0 * std::exp2(0.8 + 2.8 * m + 0.8 * r);
        out.sweepOct = 0.35 + 2.35 * d;
        out.stageSpread = 0.22 + 0.76 * sp;
        out.feedback = std::clamp(fb * 0.86, -0.86, 0.86);

        // Exact DP/4 3:2 stereo delay ratio (750 ms : 500 ms scaled into musical or BPM-synced range).
        const double baseMs = tempoSync ? (syncedDelayMs(0.35 + 0.65 * sp, bpm) * (1.0 - 0.32 * m))
                                        : (36.0 + 300.0 * (0.28 + 0.72 * sp) * (1.08 - 0.42 * m));
        out.delayLeftMs = std::clamp(baseMs * 1.5, 8.0, 950.0);
        out.delayRightMs = std::clamp(baseMs, 6.0, 640.0);
        out.delayWet = 0.08 + 0.44 * std::abs(fb) * (0.35 + 0.65 * d);
        // Re-entrant delay-to-phaser cross-injection (DP/4 Blazing Phaser / Laser Flange magic).
        out.reinject = std::clamp((0.08 + 0.30 * m) * std::abs(fb), 0.0, 0.38);
        out.stereoPhaseRad = hba::dsp::kPi * (0.35 + 0.65 * m);
        return out;
    }

    hba::dsp::PhaserBank12::Coefs phaserCoefs(double lfoValBipolar, double sampleRate) const noexcept HBA_NONBLOCKING {
        const double hz = centerHz * std::exp2(lfoValBipolar * sweepOct);
        return hba::dsp::PhaserBank12::Coefs::make(hz, stageSpread, stages, feedback, 1.0, sampleRate);
    }
};

// Doppler Orbit shared voicing (Sony DPS-M7 physical 3D orbit + Horn/Rotor + S/H 3D Step).
struct DopplerLaw {
    double orbitHz = 0.6;
    double fmHz = 1.8;
    double fmDepth = 0.2;
    double minDistM = 0.55;
    double maxDistM = 12.0;
    double stereoWidth = 0.85;
    double airDamp = 0.5;
    double fbGain = 0.18;
    bool stepHold = false;

    static DopplerLaw make(double rate01, double depth01, double spread01, double fbBipolar, double morph01,
                           double swirl01, bool tempoSync = false, double bpm = 135.0) noexcept HBA_NONBLOCKING {
        const double r = std::clamp(rate01, 0.0, 1.0);
        const double d = std::clamp(depth01, 0.0, 1.0);
        const double sp = std::clamp(spread01, 0.0, 1.0);
        const double fb = std::clamp(fbBipolar, -1.0, 1.0);
        const double m = std::clamp(morph01, 0.0, 1.0);
        const double sw = std::clamp(swirl01, 0.0, 1.0);

        DopplerLaw out{};
        out.orbitHz = tempoSync ? syncedRateHz(r, bpm, sw) : (0.06 * std::exp2(r * 4.2 + sw * 1.1 + m * 0.4));
        out.fmHz = out.orbitHz * (1.618 + 0.85 * m);
        out.fmDepth = std::abs(fb) * (0.20 + 0.35 * sw);
        out.minDistM = 0.45 + 0.65 * (1.0 - d) + 0.20 * (1.0 - m);
        // Physically velocity-bounded 3D orbit: gentle Leslie/spatial sway (+/- 0.22 st) to dramatic flyby (+/- 1.85
        // st).
        const double rawSpan = 1.2 + 24.0 * d * (0.45 + 0.55 * m);
        const double maxVelMps = 4.5 + 34.0 * d;
        const double velBoundSpan = (2.0 * maxVelMps) / std::max(hba::dsp::kTwoPi * out.orbitHz, 0.35);
        out.maxDistM = std::clamp(out.minDistM + std::min(rawSpan, velBoundSpan), out.minDistM + 0.35, 32.0);
        out.stereoWidth = std::clamp(0.20 + 0.80 * sp, 0.0, 1.0);
        out.airDamp = 0.25 + 0.58 * (0.35 + 0.65 * std::abs(fb));
        out.fbGain = std::clamp(fb * 0.36, -0.36, 0.36);
        // Negative Feedback engages Sony DPS-M7/V77 Sample-and-Hold 3D coordinate teleportation!
        out.stepHold = (fb < -0.18);
        return out;
    }
};

// Van der Pol shared voicing (DP/4 algo 0x1c nonlinear relaxation oscillator-filter + envelope formant bark).
struct VanDerPolLaw {
    double freqHzL = 280.0;
    double freqHzR = 290.0;
    double mu = 1.4;
    double gamma = 0.28;
    double beta = 1.4;
    double inputDrive = 2.0;
    double crossCouple = 0.0;
    double envPitchOct = 0.8;

    static VanDerPolLaw make(double rate01, double depth01, double spread01, double fbBipolar, double morph01,
                             double swirl01) noexcept HBA_NONBLOCKING {
        const double r = std::clamp(rate01, 0.0, 1.0);
        const double d = std::clamp(depth01, 0.0, 1.0);
        const double sp = std::clamp(spread01, 0.0, 1.0);
        const double fb = std::clamp(fbBipolar, -1.0, 1.0);
        const double m = std::clamp(morph01, 0.0, 1.0);
        const double sw = std::clamp(swirl01, 0.0, 1.0);

        VanDerPolLaw out{};
        const double baseHz = 52.0 * std::exp2(r * 5.2 + m * 2.0);
        const double detuneRatio = std::exp2(0.28 * (sp - 0.12) * (0.55 + 0.55 * sw));
        out.freqHzL = std::clamp(baseHz / detuneRatio, 28.0, 8500.0);
        out.freqHzR = std::clamp(baseHz * detuneRatio, 28.0, 8500.0);
        out.mu = 0.12 + 1.55 * d * (0.55 + 0.45 * m);
        out.gamma = 0.18 + 0.72 * (1.0 - 0.65 * d) * (0.35 + 0.65 * sp);
        out.beta = 1.10 + 1.50 * (1.0 - 0.50 * d);
        out.inputDrive = 0.90 + 2.10 * d;
        out.crossCouple = std::clamp(fb * 0.48, -0.48, 0.48);
        out.envPitchOct = (0.25 + 1.25 * m) * d;
        return out;
    }
};

// Tunable Cavity shared voicing (DP/4 algo 0x2d: 264 Hz / 736 Hz / 6332 Hz enclosure + 3-wall metallic box).
struct CavityLaw {
    double scaleL = 1.0;
    double scaleR = 1.0;
    double resonance = 0.5;
    double tone = 0.5;
    double reflectMs = 12.0;
    double reflectFb = 0.25;
    double envBend = 0.25;

    static CavityLaw make(double rate01, double depth01, double spread01, double fbBipolar, double morph01,
                          double swirl01) noexcept HBA_NONBLOCKING {
        const double r = std::clamp(rate01, 0.0, 1.0);
        const double d = std::clamp(depth01, 0.0, 1.0);
        const double sp = std::clamp(spread01, 0.0, 1.0);
        const double fb = std::clamp(fbBipolar, -1.0, 1.0);
        const double m = std::clamp(morph01, 0.0, 1.0);
        const double sw = std::clamp(swirl01, 0.0, 1.0);

        CavityLaw out{};
        // Rate + Morph sweep dramatically from deep dub sound-system horn to tight metallic cowbell resonator.
        const double baseScale = std::clamp(0.30 * std::exp2(r * 2.8 + (m - 0.35) * 1.4), 0.25, 3.0);
        const double spreadRatio = std::exp2(0.16 * (sp - 0.45) * (0.5 + 0.6 * sw));
        out.scaleL = std::clamp(baseScale / spreadRatio, 0.25, 3.0);
        out.scaleR = std::clamp(baseScale * spreadRatio, 0.25, 3.0);
        out.resonance = d;
        out.tone = sp;
        out.reflectMs = 2.8 + 25.0 * (1.0 - 0.55 * r) * (1.15 - 0.65 * m);
        out.reflectFb = std::clamp(fb * 0.82, -0.82, 0.82);
        out.envBend = 0.15 + 0.55 * d * m;
        return out;
    }

    hba::dsp::TunableCavity3Band::Coefs coefsL(double sampleRate) const noexcept HBA_NONBLOCKING {
        return hba::dsp::TunableCavity3Band::Coefs::make(scaleL, resonance, tone, 1.0, sampleRate);
    }
    hba::dsp::TunableCavity3Band::Coefs coefsR(double sampleRate) const noexcept HBA_NONBLOCKING {
        return hba::dsp::TunableCavity3Band::Coefs::make(scaleR, resonance, tone, 1.0, sampleRate);
    }
};

// Vortex 6-tap constellation ratios (Cycloid -> Orbits -> Centrifuge -> Aerosol).
inline constexpr std::array<std::array<double, 6>, 4> kVortexConstellations{{
    {0.19, 0.34, 0.51, 0.68, 0.84, 1.00}, // Cycloid (tight rhythmic ladder)
    {0.13, 0.29, 0.47, 0.61, 0.79, 0.97}, // Orbits (prime ratios)
    {0.09, 0.21, 0.38, 0.59, 0.81, 1.00}, // Centrifuge (accelerating golden spiral)
    {0.23, 0.31, 0.43, 0.58, 0.73, 0.91}, // Aerosol (dense cloud)
}};

inline std::array<double, 6> vortexTapRatios(double pattern01, double morph01) noexcept HBA_NONBLOCKING {
    const double u = std::clamp(pattern01 * 0.65 + morph01 * 0.35, 0.0, 1.0) * 3.0;
    const auto idx0 = static_cast<std::size_t>(std::min(2.0, std::floor(u)));
    const std::size_t idx1 = std::min<std::size_t>(idx0 + 1u, 3u);
    const double frac = u - static_cast<double>(idx0);
    std::array<double, 6> out{};
    for (std::size_t i = 0; i < 6u; ++i)
        out[i] =
            kVortexConstellations[idx0][i] + frac * (kVortexConstellations[idx1][i] - kVortexConstellations[idx0][i]);
    return out;
}

// Lexicon Vortex signature Echo-to-Resonator morph: pitch-stable rhythmic echoes across Morph 0..55%
// (constellation & scatter morph cleanly without pitch-warble), gliding smoothly down into pitched
// metallic resonators above Morph 55%..100% when dragging the Morph Orb live.
inline double vortexBaseMs(double rate01, double morph01, bool tempoSync, double bpm) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(rate01, 0.0, 1.0);
    const double m = std::clamp(morph01, 0.0, 1.0);
    const double echoMs = tempoSync ? syncedDelayMs(r, bpm) : (60.0 + 480.0 * (0.18 + 0.82 * r));
    const double resonatorMs = 8.0 + 32.0 * (0.20 + 0.80 * r);
    const double morphZone = std::clamp((m - 0.55) / 0.45, 0.0, 1.0);
    const double morphExp = morphZone * morphZone;
    return echoMs * std::pow(resonatorMs / std::max(echoMs, 1.0), morphExp);
}

// Micro-Pitch shift interval in semitones shared between engine and UI display.
inline double microPitchSemitones(double rate01, double morph01) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(rate01, 0.0, 1.0);
    const double m = std::clamp(morph01, 0.0, 1.0);
    if (r <= 0.35) {
        // Pure SPX90 / Eventide H3000 Micro-Detune zone (0 to +/-35 cents) — stays 100% in tune.
        return (r / 0.35) * 0.28 * (0.75 + 0.50 * m);
    }
    // Harmonic Shimmer zone: smoothly opens through +5th (7 st) to crystal +Octave (12 st).
    const double u = std::clamp((r - 0.35) / 0.65, 0.0, 1.0);
    const double harmonic = (u < 0.5) ? (0.35 + (u / 0.5) * 6.65) : (7.0 + ((u - 0.5) / 0.5) * 5.0);
    return std::clamp(harmonic + m * 2.5 * u, 0.0, 12.0);
}

// L/R signed shift intervals (semitones) for Micro-Pitch: symmetrical SPX90 detune at <= 0.45 st,
// smoothly opening into consonant chordal shimmer (+12/+7 st or -12/-5 st) in the harmonic zone.
inline std::array<double, 2> microPitchStereoSemitones(double rate01, double depth01, double fbBipolar,
                                                       double morph01) noexcept HBA_NONBLOCKING {
    const double semis = microPitchSemitones(rate01, morph01);
    const double d = std::clamp(depth01, 0.0, 1.0);
    const double sign = (fbBipolar < 0.0) ? -1.0 : 1.0;
    const double chordBlend = std::clamp((semis - 0.45) / 1.2, 0.0, 1.0);
    const double semiL = sign * semis;
    const double detuneR = -sign * semis * (0.88 + 0.24 * d);
    const double chordRatio = (sign > 0.0) ? (0.5833333 + 0.4166667 * (1.0 - d)) : (0.4166667 + 0.5833333 * (1.0 - d));
    const double chordR = sign * semis * chordRatio;
    return {semiL, detuneR + chordBlend * (chordR - detuneR)};
}

// Non-Lin Halo temporal envelope shared between engine DSP and UI display:
// contour < 0 = punchy gated room slam; 0 = velvet cloud; contour > 0 = steep t^3.5 reverse suction swell.
inline double haloContourEnvelope(double u01, double contour) noexcept HBA_NONBLOCKING {
    const double t = std::clamp(u01, 0.0, 1.0);
    const double c = std::clamp(contour, -1.0, 1.0);
    const double baseEnv = hba::dsp::nonExponentialContour(t, c);
    if (c <= 0.0)
        return baseEnv;
    double revEnv = std::pow(t, 1.6 + 1.9 * c);
    if (t > 0.965) {
        const double rem = (1.0 - t) / 0.035;
        revEnv *= 0.5 - 0.5 * std::cos(hba::dsp::kPi * std::clamp(rem, 0.0, 1.0));
    }
    return std::clamp(baseEnv + c * 0.72 * (revEnv - baseEnv), 0.0, 1.0);
}

// ESP wet bus asymmetric saturation law shared between engine DSP and UI display.
struct EspWetDriveLaw {
    double pre = 1.0;
    double comp = 1.0;
    double asym = 0.10;
    double blend = 0.0; // how much of the saturator is heard: all of it from 5 % of Drive, none at 0

    static EspWetDriveLaw make(double drive01) noexcept HBA_NONBLOCKING {
        const double d = std::clamp(drive01, 0.0, 1.0);
        EspWetDriveLaw out{};
        if (d <= 1.0e-4) {
            out.asym = 0.0;
            return out;
        }
        out.pre = 1.0 + 7.5 * d * d;
        out.comp = std::tanh(0.18) / std::max(1.0e-6, std::tanh(0.18 * out.pre));
        out.asym = 0.04 + 0.20 * d;
        const double rise = std::min(1.0, d / 0.05);
        out.blend = rise * rise * (3.0 - 2.0 * rise);
        return out;
    }

    double blended(double dry, double saturated) const noexcept HBA_NONBLOCKING {
        return dry + blend * (saturated - dry);
    }

    double transfer(double x) const noexcept HBA_NONBLOCKING {
        return blended(x, hba::dsp::EspBusSaturator::transfer(x * pre, 1.0, asym) * comp);
    }
};

// Post Tone & Space composite frequency response (Post Filter + 1 kHz Tilt).
class PostToneResponse {
  public:
    PostToneResponse(hba::dsp::FilterModel model, double cutoffHz, double res01, double shape01, double tiltDb,
                     double sampleRate) noexcept
        : plays_(model != hba::dsp::FilterModel::thru && hba::dsp::filterInfo(model).response), tiltDb_(tiltDb),
          sampleRate_(std::max(sampleRate, 8000.0)), filter_(coefs(model, cutoffHz, res01, shape01, sampleRate_)) {}

    double db(double hz) const noexcept {
        const std::complex<double> tilt = hba::dsp::response::tiltResponse(hz, tiltDb_, sampleRate_);
        return 20.0 * std::log10(std::max(std::abs(plays_ ? filter_(hz) * tilt : tilt), 1.0e-6));
    }

    // What a picture whose points are `step` apart (hba/dsp/picture_grid.h) shows at `hz`.
    double pictureDb(double hz, double step) const noexcept {
        return db(plays_ ? filter_.pictureRead(hz, step).hz : hz);
    }

  private:
    static hba::dsp::FilterCoefs coefs(hba::dsp::FilterModel model, double cutoffHz, double res01, double shape01,
                                       double sampleRate) noexcept {
        const auto rate = hba::dsp::FilterRate::make(sampleRate);
        hba::dsp::FilterCoefs made{};
        made.set({model, cutoffHz, res01, shape01}, rate);
        return made;
    }

    bool plays_;
    double tiltDb_, sampleRate_;
    hba::dsp::FilterResponse filter_;
};

} // namespace co
