// SPDX-License-Identifier: AGPL-3.0-or-later
// The material pf-render plays through Pole Field when no input file is given: deterministic, so a render is the
// same on every machine and before and after a change (the preset audit and the migration checks compare them).
//
//   bass   a detuned saw pair on a one-bar F minor line (F1 F1 Ab1 C2), slightly wide, -9 dBFS peaks
//   drums  a kick on the beats, a noise snare on 2 and 4, closed noise hats on the eighths
//   mix    both, as a filter usually meets them on a bus
//   noise  steady white noise at -18 dBFS RMS (for measuring a preset's response)
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string_view>
#include <vector>

namespace pf::tools {

enum class Source { bass, drums, mix, noise };

inline bool parseSource(std::string_view name, Source& out) {
    if (name == "bass")
        out = Source::bass;
    else if (name == "drums")
        out = Source::drums;
    else if (name == "mix")
        out = Source::mix;
    else if (name == "noise")
        out = Source::noise;
    else
        return false;
    return true;
}

// Interleaved stereo, `frames` long, at `sampleRate`, the bar at `bpm`.
inline std::vector<float> testSignal(Source source, int frames, double sampleRate, double bpm) {
    std::vector<float> out(static_cast<std::size_t>(std::max(frames, 0)) * 2u, 0.0f);
    std::uint32_t seed = 0x2545f491u;
    const auto white = [&seed] {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return static_cast<double>(seed) / 2147483648.0 - 1.0;
    };
    const double beat = 60.0 / bpm;
    constexpr std::array<double, 4> kLine{43.653528929125486, 43.653528929125486, 51.913087197493142,
                                          65.406391325149658}; // F1 F1 Ab1 C2
    double phaseA = 0.0, phaseB = 0.0, phaseC = 0.0, kickPhase = 0.0;
    double lp = 0.0;
    constexpr double kTwoPi = 2.0 * std::numbers::pi;
    for (int i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / sampleRate;
        const double beats = t / beat;
        const auto step = static_cast<int>(std::floor(beats)) % 4;
        const double inBeat = beats - std::floor(beats);
        double l = 0.0, r = 0.0;
        if (source == Source::bass || source == Source::mix) {
            const double hz = kLine[static_cast<std::size_t>(step)];
            phaseA += hz * 1.0029 / sampleRate;
            phaseB += hz * 0.9971 / sampleRate;
            phaseC += hz * 2.0 / sampleRate;
            phaseA -= std::floor(phaseA);
            phaseB -= std::floor(phaseB);
            phaseC -= std::floor(phaseC);
            const double a = 2.0 * phaseA - 1.0, b = 2.0 * phaseB - 1.0, c = 2.0 * phaseC - 1.0;
            // A short release at the end of each beat so the line breathes.
            const double gate = std::clamp((0.94 - inBeat) / 0.04, 0.0, 1.0) * std::clamp(inBeat / 0.004, 0.0, 1.0);
            const double level = (source == Source::mix ? 0.22 : 0.30) * gate;
            l += level * (0.55 * a + 0.35 * b + 0.10 * c);
            r += level * (0.35 * a + 0.55 * b + 0.10 * c);
        }
        if (source == Source::drums || source == Source::mix) {
            const double kickT = inBeat * beat;
            const double kickHz = 48.0 + 110.0 * std::exp(-kickT / 0.03);
            kickPhase += kickHz / sampleRate;
            kickPhase -= std::floor(kickPhase);
            const double kick = 0.42 * std::sin(kTwoPi * kickPhase) * std::exp(-kickT / 0.18);
            const double eighth = beats * 2.0 - std::floor(beats * 2.0);
            const double n = white();
            lp += 0.35 * (n - lp);
            const double hat = 0.10 * (n - lp) * std::exp(-eighth * beat * 0.5 / 0.025);
            const double snare = (step == 1 || step == 3) ? 0.30 * n * std::exp(-kickT / 0.09) : 0.0;
            const double drums = (source == Source::mix ? 0.8 : 1.0) * (kick + snare);
            l += drums + hat;
            r += drums + 0.85 * hat;
        }
        if (source == Source::noise) {
            const double n = white() * 0.2165; // -18 dBFS RMS
            l = n;
            r = n;
        }
        out[static_cast<std::size_t>(i) * 2u] = static_cast<float>(l);
        out[static_cast<std::size_t>(i) * 2u + 1u] = static_cast<float>(r);
    }
    return out;
}

} // namespace pf::tools
