// SPDX-License-Identifier: AGPL-3.0-or-later
// Deterministic stereo audition material for ap-render, preset macro auditing, and library prints:
//   - snare: dry acoustic-neuro snare & rimshot groove at host BPM (reveals DVN contour, suction & choke)
//   - stab : dark minor-9th synth chord stabs with generous space between hits (reveals FDN shimmer & tail)
//   - mix  : club-style neuro kick + crisp snare + chord stab over a locked sub (tests Sub Shield & Transient Shield)
//   - impulse: single broadband burst followed by silence (measures RT60 & DVN shape directly)
#pragma once

#include <hba/dsp/control.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace ap::tools {

enum class Source { mix, snare, stab, impulse };

inline bool parseSource(std::string_view name, Source& out) noexcept {
    if (name == "mix") {
        out = Source::mix;
        return true;
    }
    if (name == "snare") {
        out = Source::snare;
        return true;
    }
    if (name == "stab") {
        out = Source::stab;
        return true;
    }
    if (name == "impulse") {
        out = Source::impulse;
        return true;
    }
    return false;
}

inline std::vector<float> testSignal(Source source, int frames, double sampleRate, double bpm) {
    std::vector<float> out(static_cast<std::size_t>(std::max(0, frames)) * 2u, 0.0f);
    if (frames <= 0)
        return out;
    const double sr = std::max(sampleRate, 8000.0);
    const double beatSec = 60.0 / std::clamp(bpm, 40.0, 260.0);
    std::uint32_t rng = 0x243f6a88u;
    const auto noise = [&rng]() noexcept -> double {
        rng ^= rng << 13u;
        rng ^= rng >> 17u;
        rng ^= rng << 5u;
        return (static_cast<double>(rng & 0x00ffffffu) / static_cast<double>(0x00800000u)) - 1.0;
    };

    constexpr std::array<double, 5> kMin9Hz{174.614, 207.652, 261.626, 311.127, 391.995}; // F min9

    for (int i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / sr;
        const double beat = t / beatSec;
        const double barBeat = std::fmod(beat, 4.0);
        double l = 0.0, r = 0.0;

        if (source == Source::impulse) {
            if (i < static_cast<int>(0.015 * sr)) {
                const double env = std::exp(-t / 0.004);
                const double click = std::sin(hba::dsp::kTwoPi * 220.0 * t) * 0.55 + noise() * 0.45;
                l = r = 0.55 * env * click;
            }
        } else {
            // Snare on beat 2 (and light ghost rim on 3.5) for snare & mix
            if (source == Source::snare || source == Source::mix) {
                const double sinceSnare = (barBeat >= 1.0 ? barBeat - 1.0 : barBeat + 3.0) * beatSec;
                if (sinceSnare < 0.22 && beat >= 0.99) {
                    const double bodyEnv = std::exp(-sinceSnare / 0.032);
                    const double bodyHz = 185.0 + 170.0 * std::exp(-sinceSnare / 0.009);
                    const double wireEnv = std::exp(-sinceSnare / 0.045);
                    const double nL = noise(), nR = noise();
                    const double body = std::sin(hba::dsp::kTwoPi * bodyHz * sinceSnare) * bodyEnv * 0.55;
                    l += body + nL * wireEnv * 0.34;
                    r += body + nR * wireEnv * 0.34;
                }
                const double sinceRim = (barBeat >= 3.5 ? barBeat - 3.5 : barBeat + 0.5) * beatSec;
                if (sinceRim < 0.08 && beat >= 3.49) {
                    const double env = std::exp(-sinceRim / 0.012);
                    const double rim = (std::sin(hba::dsp::kTwoPi * 740.0 * sinceRim) +
                                        0.6 * std::sin(hba::dsp::kTwoPi * 1680.0 * sinceRim)) *
                                       env * 0.26;
                    l += rim * 0.85;
                    r += rim * 1.15;
                }
            }
            // Kick + locked mono sub on beat 0 & 2.5 for mix
            if (source == Source::mix) {
                const double sinceKick = (barBeat < 2.5 ? barBeat : (barBeat - 2.5)) * beatSec;
                if (sinceKick < 0.24) {
                    const double kEnv = std::exp(-sinceKick / 0.055);
                    const double kHz = 46.25 + 115.0 * std::exp(-sinceKick / 0.012);
                    const double kick = std::sin(hba::dsp::kTwoPi * kHz * sinceKick) * kEnv * 0.42;
                    l += kick;
                    r += kick;
                }
            }
            // Dark minor-9th stab on beat 0 (every 4 beats) for stab & mix
            if (source == Source::stab || source == Source::mix) {
                const double sinceStab = barBeat * beatSec;
                if (sinceStab < 0.34) {
                    const double env = (1.0 - std::exp(-sinceStab / 0.004)) * std::exp(-sinceStab / 0.085);
                    double sL = 0.0, sR = 0.0;
                    for (std::size_t v = 0; v < kMin9Hz.size(); ++v) {
                        const double f = kMin9Hz[v];
                        const double phL = hba::dsp::kTwoPi * f * (1.0 + 0.002 * static_cast<double>(v)) * sinceStab;
                        const double phR = hba::dsp::kTwoPi * f * (1.0 - 0.002 * static_cast<double>(v)) * sinceStab;
                        // Band-limited warm 4-harmonic chord voice
                        double wL = 0.0, wR = 0.0;
                        for (int h = 1; h <= 4; ++h) {
                            const double amp = 1.0 / static_cast<double>(h * h);
                            wL += amp * std::sin(phL * static_cast<double>(h));
                            wR += amp * std::sin(phR * static_cast<double>(h));
                        }
                        sL += wL;
                        sR += wR;
                    }
                    const double scale = source == Source::stab ? 0.14 : 0.095;
                    l += sL * env * scale;
                    r += sR * env * scale;
                }
            }
        }
        out[static_cast<std::size_t>(i) * 2u] = static_cast<float>(std::clamp(l, -0.95, 0.95));
        out[static_cast<std::size_t>(i) * 2u + 1u] = static_cast<float>(std::clamp(r, -0.95, 0.95));
    }
    return out;
}

} // namespace ap::tools
