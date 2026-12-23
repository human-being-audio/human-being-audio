// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The z-plane filter: what each of the sixteen models is and what it plays, shared by the engine (which runs the
// sections) and the editor (which draws their response, poles and zeros). Every model is up to six second-order
// sections, each given at two morph frames; Frequency slides the whole model up and down; Transform narrows or
// widens the poles. Between frames a section moves in log-frequency and log-bandwidth, and a pole's radius is
// exp(-pi * bandwidth / fs) with a positive bandwidth, so every morph, every frequency and every sample rate keeps
// |p| < 1: the filter cannot go unstable, whatever modulation does.
#pragma once

#include "vn/biquad.h"
#include "vn/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace vn::zplane {

inline constexpr int kMaxSections = 6;

enum class Kind : std::uint8_t {
    pair,   // a zero at the pole's own angle: a peak (gain above 0 dB) or a dip and notch (below)
    circle, // a zero on the unit circle at a ratio of the pole's frequency: low-pass above, high-pass below
    allpass // a zero mirrored outside the circle: flat, only the phase moves
};

// One section at the two morph frames: frequency (Hz) and bandwidth (Hz) of its pole, and its zero: the peak's
// gain in dB for a pair, the zero's frequency over the pole's for a circle.
struct SectionSpec {
    Kind kind = Kind::pair;
    float f0 = 1000.0f, bw0 = 1000.0f, z0 = 0.0f;
    float f1 = 1000.0f, bw1 = 1000.0f, z1 = 0.0f;
};

struct ModelSpec {
    std::string_view name;
    float spanOct = 6.0f; // how far Frequency moves the model, end to end
    float trimDb = 0.0f;  // fixed gain, so the models sit near one level
    std::array<SectionSpec, kMaxSections> sections{};
};

namespace detail {
constexpr SectionSpec P(float f0, float bw0, float db0, float f1, float bw1, float db1) {
    return {Kind::pair, f0, bw0, db0, f1, bw1, db1};
}
constexpr SectionSpec Z(float f0, float bw0, float r0, float f1, float bw1, float r1) {
    return {Kind::circle, f0, bw0, r0, f1, bw1, r1};
}
constexpr SectionSpec A(float f0, float bw0, float f1, float bw1) { return {Kind::allpass, f0, bw0, 0, f1, bw1, 0}; }
} // namespace detail

// The frames are given with Frequency at its middle (50%).
inline constexpr std::array<ModelSpec, kZModelCount> kModels{{
    {"Peak Morph",
     6.0f,
     -6.0f,
     {{detail::P(500, 120, 15, 900, 200, -15), detail::P(1400, 300, 9, 2200, 400, 12),
       detail::P(3200, 800, -6, 2800, 600, 9), detail::P(250, 80, 6, 180, 60, -9),
       detail::P(5200, 1500, 4, 6400, 1800, -6), detail::P(8000, 3000, -3, 9500, 3000, 5)}}},
    {"Vocal Ah-Ee",
     3.0f,
     -10.0f,
     {{detail::P(730, 90, 16, 270, 60, 16), detail::P(1090, 100, 13, 2290, 110, 13),
       detail::P(2440, 130, 10, 3010, 140, 11), detail::P(3400, 250, 6, 3700, 260, 8),
       detail::Z(90, 80, 0.02f, 90, 80, 0.02f), detail::P(5200, 2000, -6, 5200, 2000, -6)}}},
    {"Phase Shift",
     5.0f,
     -2.0f,
     {{detail::P(300, 120, -40, 500, 160, -40), detail::P(900, 250, -40, 1700, 320, -40),
       detail::P(2100, 500, -36, 4300, 700, -36), detail::P(600, 150, 8, 1100, 250, 8),
       detail::P(5000, 900, -30, 9000, 1200, -30), detail::P(3000, 600, 6, 6000, 900, 6)}}},
    {"Wing Phaser",
     6.0f,
     -4.0f,
     {{detail::P(200, 60, -40, 350, 70, -40), detail::P(400, 80, 12, 500, 70, 14),
       detail::P(800, 150, -40, 700, 120, -40), detail::P(1600, 200, 12, 1000, 140, 14),
       detail::P(3200, 400, -36, 1400, 200, -36), detail::P(6400, 800, 9, 2000, 260, 12)}}},
    {"Swept Formant",
     6.0f,
     -9.0f,
     {{detail::P(400, 60, 18, 700, 90, 18), detail::P(1200, 150, 12, 1700, 200, 14),
       detail::P(2600, 300, 9, 3800, 400, 10), detail::P(4800, 600, 6, 6000, 700, 8),
       detail::Z(100, 90, 0.02f, 100, 90, 0.02f), detail::P(8000, 3000, -6, 8000, 3000, -6)}}},
    {"Acid 24-Notch",
     7.0f,
     -8.0f,
     {{detail::Z(1000, 320, 64, 1000, 320, 1), detail::Z(1000, 320, 64, 1000, 380, 1),
       detail::P(1000, 400, 3, 1000, 400, -6), detail::Z(1000, 420, 64, 1000, 420, 1.2f),
       detail::Z(2000, 800, 64, 2000, 800, 2), detail::P(120, 100, 3, 120, 100, 0)}}},
    {"Sub Scoop",
     4.0f,
     -3.0f,
     {{detail::P(60, 40, 8, 45, 30, 12), detail::P(350, 250, -12, 500, 400, -18),
       detail::P(2500, 1500, 3, 5000, 2500, 6), detail::Z(9000, 5000, 64, 14000, 7000, 64),
       detail::P(120, 80, -3, 110, 80, 2), detail::P(1200, 600, -4, 900, 500, -8)}}},
    {"Dual Resonator",
     6.0f,
     -18.0f,
     {{detail::P(500, 15, 24, 800, 15, 24), detail::P(1500, 25, 20, 1100, 20, 20),
       detail::Z(5000, 3000, 64, 3000, 2000, 64), detail::P(2400, 40, 16, 3600, 40, 16),
       detail::P(250, 30, 12, 180, 30, 12), detail::P(6000, 2000, -6, 6000, 2000, -6)}}},
    {"Flange Comb",
     4.0f,
     -8.0f,
     {{detail::P(700, 60, 10, 350, 60, -30), detail::P(1400, 70, 10, 1050, 70, -30),
       detail::P(2100, 80, 10, 1750, 80, -30), detail::P(2800, 90, 10, 2450, 90, -30),
       detail::P(3500, 100, 10, 3150, 100, -30), detail::P(4200, 110, 10, 3850, 110, -30)}}},
    {"Liquid LP-HP",
     7.0f,
     0.0f,
     {{detail::Z(1200, 600, 64, 1200, 600, 0.002f), detail::Z(1200, 800, 64, 1200, 800, 0.002f),
       detail::Z(1200, 1100, 64, 1200, 1100, 0.002f), detail::Z(1200, 700, 64, 1200, 700, 0.002f),
       detail::Z(1200, 900, 64, 1200, 900, 0.002f), detail::Z(1200, 1300, 64, 1200, 1300, 0.002f)}}},
    {"Metal Cavity",
     5.0f,
     -16.0f,
     {{detail::P(600, 20, 18, 900, 25, 18), detail::P(1656, 30, 16, 2100, 30, 16),
       detail::P(3240, 40, 14, 2900, 35, 14), detail::P(5358, 60, 12, 4400, 60, 12),
       detail::P(8000, 100, 10, 6800, 100, 10), detail::Z(150, 100, 0.02f, 150, 100, 0.02f)}}},
    {"Hollow Tube",
     5.0f,
     -10.0f,
     {{detail::P(300, 40, 12, 450, 40, 14), detail::P(900, 80, 10, 1350, 90, 12),
       detail::P(1500, 120, 8, 2250, 150, 10), detail::P(2100, 200, 6, 3150, 220, 8),
       detail::P(600, 60, -30, 900, 80, -30), detail::Z(6000, 4000, 64, 7000, 4000, 64)}}},
    {"Talkbox",
     3.0f,
     -11.0f,
     {{detail::P(300, 50, 18, 450, 60, 18), detail::P(870, 80, 14, 800, 80, 15),
       detail::P(2240, 120, 12, 2830, 130, 12), detail::P(3300, 200, 8, 3500, 220, 8),
       detail::Z(150, 120, 0.02f, 150, 120, 0.02f), detail::P(1500, 200, -12, 1800, 200, -6)}}},
    {"Neuro Snarl",
     6.0f,
     -14.0f,
     {{detail::Z(800, 60, 4, 1400, 50, 2.5f), detail::P(1600, 40, 18, 2600, 40, 20),
       detail::P(400, 100, -12, 700, 100, -18), detail::P(3500, 150, 10, 5200, 150, 12),
       detail::P(2200, 300, -24, 3500, 300, -24), detail::P(120, 80, 6, 120, 80, 3)}}},
    {"Warm Tape LP",
     7.0f,
     -1.0f,
     {{detail::Z(2000, 2400, 64, 2000, 1200, 64), detail::P(100, 80, 2, 100, 80, 4),
       detail::P(8000, 6000, -3, 6000, 4000, -6), detail::Z(2000, 3000, 64, 2000, 1800, 64),
       detail::P(400, 300, 1.5f, 400, 300, 1.5f), detail::P(12000, 8000, -4, 12000, 8000, -4)}}},
    {"Allpass Warp",
     6.0f,
     -2.0f,
     {{detail::A(300, 200, 500, 100), detail::P(1000, 500, 3, 2000, 600, 6), detail::A(2000, 1200, 3000, 400),
       detail::A(800, 500, 1200, 200), detail::A(5000, 3000, 6000, 800), detail::Z(40, 30, 0.02f, 40, 30, 0.02f)}}},
}};

// Where the filter is set: the model, Morph and Frequency (0..1), Transform (0..1, 50% as designed), a further
// frequency scale (keytrack, envelope, velocity: a ratio), and 6 or 12 poles.
struct Setting {
    int model = 0;
    double morph = 0.0;
    double freq = 0.5;
    double transform = 0.5;
    double scale = 1.0;
    bool twelve = false;
};

// A section's geometry as set: pole frequency and bandwidth, and its zero (a pair's zero bandwidth, or a circle's
// zero frequency), in Hz.
struct Geometry {
    Kind kind = Kind::pair;
    double f = 1000.0;
    double bw = 1000.0;
    double zeroBw = 1000.0; // pair: the zero's bandwidth (wider than the pole's: a peak)
    double zeroF = 1000.0;  // circle: where on the circle the zero sits
    double zeroRatio = 1.0; // circle: the zero's place over the pole as designed, before either meets a band edge
};

struct Design {
    std::array<Biquad, kMaxSections> sections{};
    int count = 3;
};

inline constexpr double kMinHz = 8.0;
inline constexpr double kMaxNyquistFraction = 0.46;
inline constexpr double kMinBwHz = 1.5;

inline int sectionCount(bool twelve) noexcept HBA_NONBLOCKING { return twelve ? 6 : 3; }

// Transform's bandwidth factor: 50% leaves the poles as designed, 100% narrows them 2.4 times (sharper and
// higher peaks), 0% widens them as much.
inline double transformFactor(double transform) noexcept HBA_NONBLOCKING {
    return std::exp2(2.5 * (0.5 - std::clamp(transform, 0.0, 1.0)));
}

// Frequency's ratio: the model at 50% is as designed; 0% and 100% move it half its span down and up.
inline double frequencyRatio(const ModelSpec& m, double freq) noexcept HBA_NONBLOCKING {
    return std::exp2(static_cast<double>(m.spanOct) * (std::clamp(freq, 0.0, 1.0) - 0.5));
}

inline const ModelSpec& model(int index) noexcept HBA_NONBLOCKING {
    return kModels[static_cast<std::size_t>(std::clamp(index, 0, kZModelCount - 1))];
}

inline Geometry geometry(const SectionSpec& s, const Setting& set, double fs) noexcept HBA_NONBLOCKING {
    const auto lerpLog = [](double a, double b, double t) noexcept {
        return std::exp(std::log(a) + (std::log(b) - std::log(a)) * t);
    };
    const double u = std::clamp(set.morph, 0.0, 1.0);
    const double ratio = frequencyRatio(model(set.model), set.freq) * std::max(1.0e-3, set.scale);
    const double sr = std::max(fs, 1000.0);
    Geometry g;
    g.kind = s.kind;
    g.f = std::clamp(lerpLog(s.f0, s.f1, u) * ratio, kMinHz, kMaxNyquistFraction * sr);
    const double designedBw = lerpLog(s.bw0, s.bw1, u) * ratio;
    g.bw = std::clamp(designedBw * transformFactor(set.transform), kMinBwHz, 0.5 * sr);
    if (s.kind == Kind::pair) {
        const double db = static_cast<double>(s.z0) + static_cast<double>(s.z1 - s.z0) * u;
        g.zeroBw = std::max(kMinBwHz, designedBw) * std::pow(10.0, db / 20.0);
        g.zeroF = g.f;
    } else if (s.kind == Kind::circle) {
        // Held inside the band the poles keep to: a zero on DC or Nyquist would leave nothing there to normalise by.
        g.zeroRatio = lerpLog(s.z0, s.z1, u);
        g.zeroF = std::clamp(g.f * g.zeroRatio, kMinHz, kMaxNyquistFraction * sr);
        g.zeroBw = 0.0;
    } else {
        g.zeroF = g.f;
        g.zeroBw = -g.bw;
    }
    return g;
}

inline double poleRadius(double bwHz, double fs) noexcept HBA_NONBLOCKING {
    return std::exp(-hba::dsp::kPi * bwHz / std::max(fs, 1000.0));
}

inline double sectionMagnitude(const Biquad& q, double w) noexcept HBA_NONBLOCKING { return biquadMagnitude(q, w); }

inline Biquad sectionBiquad(const Geometry& g, double fs) noexcept HBA_NONBLOCKING {
    const double sr = std::max(fs, 1000.0);
    const double rp = poleRadius(g.bw, sr);
    const double wp = hba::dsp::kTwoPi * g.f / sr;
    Biquad q;
    q.a1 = -2.0 * rp * std::cos(wp);
    q.a2 = rp * rp;
    if (g.kind == Kind::allpass) {
        q.b0 = rp * rp;
        q.b1 = -2.0 * rp * std::cos(wp);
        q.b2 = 1.0;
        return q;
    }
    if (g.kind == Kind::pair) {
        const double rz = std::exp(-hba::dsp::kPi * g.zeroBw / sr);
        q.b0 = 1.0;
        q.b1 = -2.0 * rz * std::cos(wp);
        q.b2 = rz * rz;
        // Unity between the two ends: the geometric mean of the gains at DC and at Nyquist.
        const double dc = sectionMagnitude(q, 0.0), ny = sectionMagnitude(q, hba::dsp::kPi);
        const double norm = std::sqrt(std::max(dc * ny, 1.0e-24));
        const double k = 1.0 / norm;
        q.b0 *= k;
        q.b1 *= k;
        q.b2 *= k;
        return q;
    }
    const double wz = hba::dsp::kTwoPi * g.zeroF / sr;
    q.b0 = 1.0;
    q.b1 = -2.0 * std::cos(wz);
    q.b2 = 1.0;
    // A zero above the pole leaves a low-pass, unity at DC; below it a high-pass, unity at Nyquist; in between the
    // reference slides across in log-frequency so a morph through the notch never jumps. The side is the design's,
    // so a low-pass pushed against Nyquist stays a low-pass at unity.
    const double zr = g.zeroRatio;
    const double w = std::clamp((std::log2(std::max(zr, 1.0e-9)) + 1.0) * 0.5, 0.0, 1.0);
    const double dc = sectionMagnitude(q, 0.0), ny = sectionMagnitude(q, hba::dsp::kPi);
    double logNorm = 0.0;
    if (w > 0.0)
        logNorm += w * std::log(std::max(dc, 1.0e-12));
    if (w < 1.0)
        logNorm += (1.0 - w) * std::log(std::max(ny, 1.0e-12));
    const double k = std::exp(-logNorm);
    q.b0 *= k;
    q.b1 *= k;
    q.b2 *= k;
    return q;
}

inline Design design(const Setting& set, double fs) noexcept HBA_NONBLOCKING {
    const auto& m = model(set.model);
    Design d;
    d.count = sectionCount(set.twelve);
    for (int i = 0; i < d.count; ++i)
        d.sections[static_cast<std::size_t>(i)] =
            sectionBiquad(geometry(m.sections[static_cast<std::size_t>(i)], set, fs), fs);
    const double trim = std::pow(10.0, static_cast<double>(m.trimDb) / 20.0);
    d.sections[0].b0 *= trim;
    d.sections[0].b1 *= trim;
    d.sections[0].b2 *= trim;
    return d;
}

// What the model plays at `hz`, as a gain (small signals: the drive and the sections' soft guard stay linear).
inline double magnitude(const Design& d, double hz, double fs) noexcept HBA_NONBLOCKING {
    const double w = hba::dsp::kTwoPi * std::clamp(hz, 0.0, 0.5 * fs) / std::max(fs, 1000.0);
    double g = 1.0;
    for (int i = 0; i < d.count; ++i)
        g *= sectionMagnitude(d.sections[static_cast<std::size_t>(i)], w);
    return g;
}

inline double magnitudeDb(const Design& d, double hz, double fs) noexcept HBA_NONBLOCKING {
    return 20.0 * std::log10(std::max(magnitude(d, hz, fs), 1.0e-9));
}

// The largest pole radius in a design: below 1 means stable.
inline double maxPoleRadius(const Design& d) noexcept HBA_NONBLOCKING {
    double r = 0.0;
    for (int i = 0; i < d.count; ++i)
        r = std::max(r, std::sqrt(std::max(0.0, d.sections[static_cast<std::size_t>(i)].a2)));
    return r;
}

// The sections between which the engine soft-limits: a resonance that piles up is held near this level.
inline constexpr double kStageCeiling = 6.0;

// The pre-drive: a gain into a tanh before the sections, with the small-signal gain taken back out after them,
// so turning it up adds bite, not level.
inline double driveGain(double drive) noexcept HBA_NONBLOCKING { return std::exp2(4.0 * std::clamp(drive, 0.0, 1.0)); }

} // namespace vn::zplane
