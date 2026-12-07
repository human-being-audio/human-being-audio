// SPDX-License-Identifier: AGPL-3.0-or-later
// Deterministic synthetic mastering, drum-bus, neuro-bass, and vocal test signals for cr-render,
// macro_audit.py, and empirical audio spot-checks.
#pragma once

#include <hba/dsp/control.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

namespace cr::tools {

struct StereoBuffer {
    std::vector<float> left;
    std::vector<float> right;
    double sampleRate = 48000.0;
};

// Deterministic 32-bit xorshift PRNG in [-1, 1].
struct FastRng {
    std::uint32_t state = 0x13579bdfu;
    double nextBipolar() noexcept {
        state ^= state << 13u;
        state ^= state >> 17u;
        state ^= state << 5u;
        return (static_cast<double>(state & 0x00ffffffu) / static_cast<double>(0x00800000u)) - 1.0;
    }
};

// Generates realistic stereo musical test signals at `bpm` (default 172 BPM DnB / electronic):
//   - "mix"   : full electronic master (55 Hz neuro bass + punchy kick/snare + mid chord + 2.2 kHz lead + hats)
//   - "drums" : high-crest transient drum bus (sub kick, snappy snare, ghost hits, stereo overhead hats)
//   - "bass"  : 24-harmonic 55 Hz phase-aligned neuro reese & sub with filter movement
//   - "vocal" : formant-rich melodic stereo vocal-like lead over gentle air
inline StereoBuffer makeTestSignal(std::string_view kind, double seconds, double sampleRate, double bpm = 172.0) {
    const int n = std::max(1, static_cast<int>(std::lround(seconds * sampleRate)));
    StereoBuffer buf;
    buf.sampleRate = sampleRate;
    buf.left.assign(static_cast<std::size_t>(n), 0.0f);
    buf.right.assign(static_cast<std::size_t>(n), 0.0f);

    const double beatSec = 60.0 / std::max(bpm, 40.0);
    const double barSec = 4.0 * beatSec;
    FastRng rngL{0x2468ace1u};
    FastRng rngR{0x97531fdbu};
    double hpL = 0.0;
    double hpR = 0.0;
    double lpNoiseL = 0.0;
    double lpNoiseR = 0.0;

    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / sampleRate;
        const double barPos = std::fmod(t, barSec);
        const double beatPos = std::fmod(t, beatSec);
        const double eighthPos = std::fmod(t, 0.5 * beatSec);

        // High-passed crisp stereo noise for snare wire & hi-hats.
        const double rawNL = rngL.nextBipolar();
        const double rawNR = rngR.nextBipolar();
        const double hiNL = rawNL - hpL;
        const double hiNR = rawNR - hpR;
        hpL = 0.72 * rawNL + 0.28 * hpL;
        hpR = 0.72 * rawNR + 0.28 * hpR;
        lpNoiseL = 0.85 * lpNoiseL + 0.15 * rawNL;
        lpNoiseR = 0.85 * lpNoiseR + 0.15 * rawNR;

        double l = 0.0;
        double r = 0.0;

        if (kind == "drums") {
            // Two-step DnB drum break: kick on beat 0 & 2.5, snare on beat 1 & 3, 16th hats.
            const double k1 = barPos;
            const double k2 = barPos >= 2.5 * beatSec ? (barPos - 2.5 * beatSec) : 10.0;
            const auto kickAt = [](double dt) {
                if (dt < 0.0 || dt > 0.22)
                    return 0.0;
                const double env = std::exp(-dt * 26.0);
                const double pitch = 48.0 + 175.0 * std::exp(-dt * 62.0);
                const double click = std::exp(-dt * 420.0) * std::sin(hba::dsp::kTwoPi * 2400.0 * dt);
                return 0.85 * env * std::sin(hba::dsp::kTwoPi * pitch * dt) + 0.28 * click;
            };
            const double kick = kickAt(k1) + 0.88 * kickAt(k2);

            const double s1 = barPos >= 1.0 * beatSec ? (barPos - 1.0 * beatSec) : 10.0;
            const double s2 = barPos >= 3.0 * beatSec ? (barPos - 3.0 * beatSec) : 10.0;
            const auto snareAt = [&](double dt, double nSig) {
                if (dt < 0.0 || dt > 0.20)
                    return 0.0;
                const double body =
                    std::exp(-dt * 34.0) * std::sin(hba::dsp::kTwoPi * (198.0 + 60.0 * std::exp(-dt * 90.0)) * dt);
                const double wire = std::exp(-dt * 22.0) * nSig;
                return 0.62 * body + 0.42 * wire;
            };
            const double snL = snareAt(s1, hiNL) + snareAt(s2, hiNL);
            const double snR = snareAt(s1, hiNR) + snareAt(s2, hiNR);

            const double hatEnv = std::exp(-eighthPos * 68.0) * (0.55 + 0.45 * std::sin(hba::dsp::kTwoPi * t * 0.5));
            const double hatL = 0.24 * hatEnv * hiNL;
            const double hatR = 0.24 * hatEnv * hiNR;

            l = kick + snL + hatL;
            r = kick + snR + hatR;
        } else if (kind == "bass") {
            // 24-harmonic phase-aligned neuro bass with stereo detuned mid chorus over mono sub.
            const double f0 = (barPos < 2.0 * beatSec) ? 55.0 : (barPos < 3.0 * beatSec ? 65.406 : 48.999);
            const double lfo = 0.5 + 0.5 * std::sin(hba::dsp::kTwoPi * t * 0.85);
            double sub = 0.48 * std::sin(hba::dsp::kTwoPi * f0 * t);
            double midL = 0.0;
            double midR = 0.0;
            for (int h = 2; h <= 24; ++h) {
                const double roll = 1.0 / std::pow(static_cast<double>(h), 0.72 + 0.35 * (1.0 - lfo));
                const double det = 1.0 + 0.0022 * ((h & 1) ? 1.0 : -1.0);
                midL += roll * std::cos(hba::dsp::kTwoPi * f0 * static_cast<double>(h) * det * t);
                midR += roll * std::cos(hba::dsp::kTwoPi * f0 * static_cast<double>(h) / det * t + 0.18 * h);
            }
            const double gate = 0.35 + 0.65 * std::exp(-beatPos * 2.5);
            l = (sub + 0.22 * midL) * gate;
            r = (sub + 0.22 * midR) * gate;
        } else if (kind == "vocal") {
            // Expressive formant-shaped vocal melody with constant-depth phase vibrato and quiet breaths.
            const double f0 = (barPos < 2.0 * beatSec) ? 261.63 : 329.63;
            const double vibPhase = 0.22 * std::sin(hba::dsp::kTwoPi * 5.2 * t);
            const double phraseEnv =
                0.20 + 0.80 * std::pow(0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * barPos / barSec), 0.75);
            double voiceL = 0.0;
            double voiceR = 0.0;
            for (int h = 1; h <= 12; ++h) {
                const double fh = f0 * static_cast<double>(h);
                const double f1 = std::exp(-0.5 * std::pow((fh - 680.0) / 240.0, 2.0));
                const double f2 = 0.55 * std::exp(-0.5 * std::pow((fh - 2500.0) / 520.0, 2.0));
                const double amp = ((0.26 / h) + 0.36 * f1 + 0.24 * f2) * std::exp(-0.14 * (h - 1));
                const double ph = hba::dsp::kTwoPi * fh * t + static_cast<double>(h) * vibPhase;
                voiceL += amp * std::sin(ph);
                voiceR += amp * std::sin(ph + 0.0012 * hba::dsp::kTwoPi * fh * t + 0.25);
            }
            const double breath = 0.018 * (1.0 - phraseEnv) * hiNL;
            l = 0.28 * phraseEnv * voiceL + breath;
            r = 0.28 * phraseEnv * voiceR + 0.018 * (1.0 - phraseEnv) * hiNR;
        } else {
            // Default "mix": full-range electronic master combining bass, drums, chords, and lead.
            const double f0 = (barPos < 2.0 * beatSec) ? 55.0 : 48.999;
            double bass =
                0.36 * std::sin(hba::dsp::kTwoPi * f0 * t) + 0.16 * std::sin(hba::dsp::kTwoPi * 2.0 * f0 * t + 0.4);
            for (int h = 3; h <= 10; ++h)
                bass += (0.06 / std::pow(static_cast<double>(h), 0.8)) * std::cos(hba::dsp::kTwoPi * f0 * h * t);

            // Stereo pad chord (A minor 9).
            const double chordL = 0.09 * std::sin(hba::dsp::kTwoPi * 220.0 * t) +
                                  0.08 * std::sin(hba::dsp::kTwoPi * 261.63 * t + 0.6) +
                                  0.07 * std::sin(hba::dsp::kTwoPi * 329.63 * t + 1.2) +
                                  0.05 * std::sin(hba::dsp::kTwoPi * 493.88 * t + 1.8);
            const double chordR = 0.09 * std::sin(hba::dsp::kTwoPi * 220.8 * t + 0.2) +
                                  0.08 * std::sin(hba::dsp::kTwoPi * 262.4 * t + 0.9) +
                                  0.07 * std::sin(hba::dsp::kTwoPi * 330.7 * t + 1.5) +
                                  0.05 * std::sin(hba::dsp::kTwoPi * 495.1 * t + 2.1);

            // Exposed 2.2 kHz melodic pluck (sensitive to intermodulation distortion).
            const double leadEnv = std::exp(-beatPos * 6.5);
            const double leadL = 0.07 * leadEnv * std::sin(hba::dsp::kTwoPi * 2200.0 * t + 0.5);
            const double leadR = 0.07 * leadEnv * std::sin(hba::dsp::kTwoPi * 2206.0 * t + 1.1);

            // Punchy kick + snare + stereo hats.
            const double k1 = barPos;
            const double k2 = barPos >= 2.5 * beatSec ? (barPos - 2.5 * beatSec) : 10.0;
            const auto kickAt = [](double dt) {
                if (dt < 0.0 || dt > 0.22)
                    return 0.0;
                const double env = std::exp(-dt * 28.0);
                return 0.72 * env * std::sin(hba::dsp::kTwoPi * (50.0 + 160.0 * std::exp(-dt * 58.0)) * dt);
            };
            const double kick = kickAt(k1) + 0.85 * kickAt(k2);

            const double s1 = barPos >= 1.0 * beatSec ? (barPos - 1.0 * beatSec) : 10.0;
            const double s2 = barPos >= 3.0 * beatSec ? (barPos - 3.0 * beatSec) : 10.0;
            const auto snareAt = [&](double dt, double nSig) {
                if (dt < 0.0 || dt > 0.18)
                    return 0.0;
                return 0.44 * std::exp(-dt * 36.0) * std::sin(hba::dsp::kTwoPi * 205.0 * dt) +
                       0.28 * std::exp(-dt * 24.0) * nSig;
            };
            const double snL = snareAt(s1, hiNL) + snareAt(s2, hiNL);
            const double snR = snareAt(s1, hiNR) + snareAt(s2, hiNR);
            const double hatEnv = std::exp(-eighthPos * 70.0);

            l = bass + chordL + leadL + kick + snL + 0.12 * hatEnv * hiNL + 0.015 * lpNoiseL;
            r = bass + chordR + leadR + kick + snR + 0.12 * hatEnv * hiNR + 0.015 * lpNoiseR;
        }

        buf.left[static_cast<std::size_t>(i)] = static_cast<float>(l);
        buf.right[static_cast<std::size_t>(i)] = static_cast<float>(r);
    }

    // Normalize input peak cleanly to -2.0 dBFS (~0.794) so presets have realistic mixing headroom.
    float peak = 0.0f;
    for (int i = 0; i < n; ++i) {
        const auto ui = static_cast<std::size_t>(i);
        peak = std::max(peak, std::max(std::abs(buf.left[ui]), std::abs(buf.right[ui])));
    }
    if (peak > 1.0e-6f) {
        const float scale = 0.794328f / peak;
        for (int i = 0; i < n; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            buf.left[ui] *= scale;
            buf.right[ui] *= scale;
        }
    }
    return buf;
}

} // namespace cr::tools
