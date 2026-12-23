// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Deterministic multi-genre stereo test signals for offline rendering, macro audits, and listening checks.
#pragma once

#include "co/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

namespace co::tools {

enum class Source : std::uint8_t { mix, bass, drums, synth, stab, impulse };

inline bool parseSource(std::string_view name, Source& out) noexcept {
    if (name == "mix") {
        out = Source::mix;
        return true;
    }
    if (name == "bass") {
        out = Source::bass;
        return true;
    }
    if (name == "drums") {
        out = Source::drums;
        return true;
    }
    if (name == "synth") {
        out = Source::synth;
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

inline std::vector<float> testSignal(Source source, int frames, double sr, double bpm) {
    std::vector<float> out(static_cast<std::size_t>(std::max(0, frames)) * 2u, 0.0f);
    if (frames <= 0)
        return out;

    if (source == Source::impulse) {
        out[0] = 0.85f;
        out[1] = 0.85f;
        return out;
    }

    const double beatSec = 60.0 / std::max(bpm, kMinBpm);
    hba::dsp::XorShift32 rng(0x9e3779b9u);
    const auto nextNoise = [&rng]() noexcept -> double {
        return (static_cast<double>(rng.nextU32() & 0xffffu) / 32768.0) - 1.0;
    };

    double lp = 0.0;
    double ph1 = 0.0, ph2 = 0.0, phSub = 0.0;
    std::array<double, 4> chordPh{};
    const std::array<double, 4> chordHz{220.0, 261.63, 329.63, 392.0}; // Am7

    for (int i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / sr;
        const double beatPos = std::fmod(t / beatSec, 4.0);
        const double stepPos = std::fmod(t / (0.5 * beatSec), 1.0);
        const double subBeat = std::fmod(beatPos, 1.0);

        double l = 0.0;
        double r = 0.0;

        // Reese bass with stereo detune + solid mono sub anchor at F1 (43.65 Hz) / A1 (55 Hz).
        const double bassHz = (beatPos < 2.0) ? 55.0 : ((beatPos < 3.0) ? 49.0 : 65.41);
        phSub = hba::dsp::frac(phSub + bassHz / sr);
        ph1 = hba::dsp::frac(ph1 + (bassHz * 1.993) / sr);
        ph2 = hba::dsp::frac(ph2 + (bassHz * 2.008) / sr);
        const double sub = 0.36 * std::sin(hba::dsp::kTwoPi * phSub);
        const double saw1 = (2.0 * ph1 - 1.0) + 0.45 * (2.0 * hba::dsp::frac(ph1 * 2.0) - 1.0);
        const double saw2 = (2.0 * ph2 - 1.0) + 0.45 * (2.0 * hba::dsp::frac(ph2 * 2.0) - 1.0);
        const double reeseL = sub + 0.22 * saw1 + 0.14 * saw2;
        const double reeseR = sub + 0.14 * saw1 + 0.22 * saw2;

        // Crisp percussive drum loop (kick on 0 & 2.5, snare on 1 & 3, crisp hats every 1/8).
        const double n = nextNoise();
        lp += 0.24 * (n - lp);
        const double kickT = (beatPos < 2.5) ? beatPos : (beatPos - 2.5);
        double kick = 0.0;
        if (kickT >= 0.0 && kickT < 0.22) {
            const double env = std::exp(-kickT * 22.0);
            const double pitch = 48.0 + 135.0 * std::exp(-kickT * 38.0);
            kick = 0.55 * env * std::sin(hba::dsp::kTwoPi * pitch * kickT);
        }
        const double snareT =
            (beatPos >= 1.0 && beatPos < 2.0) ? (beatPos - 1.0) : (beatPos >= 3.0 ? (beatPos - 3.0) : 1.0);
        double snareL = 0.0, snareR = 0.0;
        if (snareT >= 0.0 && snareT < 0.18) {
            const double env = std::exp(-snareT * 26.0);
            const double body = std::sin(hba::dsp::kTwoPi * 195.0 * snareT) * std::exp(-snareT * 42.0);
            snareL = env * (0.35 * body + 0.32 * (n - lp));
            snareR = env * (0.35 * body + 0.32 * (nextNoise() - lp));
        }
        const double hatEnv = std::exp(-stepPos * 42.0);
        const double hat = 0.14 * hatEnv * (n - lp);
        const double drumL = kick + snareL + hat;
        const double drumR = kick + snareR - 0.85 * hat;

        // Lush poly synth / dreamwave chord pad.
        double chL = 0.0, chR = 0.0;
        const double chordGate = std::exp(-subBeat * 2.2) * 0.65 + 0.35;
        for (std::size_t k = 0; k < 4u; ++k) {
            const double det = 1.0 + (static_cast<double>(k) - 1.5) * 0.0025;
            chordPh[k] = hba::dsp::frac(chordPh[k] + (chordHz[k] * det) / sr);
            const double s = std::sin(hba::dsp::kTwoPi * chordPh[k]) + 0.35 * (2.0 * chordPh[k] - 1.0);
            if ((k & 1u) == 0u) {
                chL += 0.13 * s * chordGate;
                chR += 0.09 * s * chordGate;
            } else {
                chL += 0.09 * s * chordGate;
                chR += 0.13 * s * chordGate;
            }
        }

        // Sharp rhythmic stab / metallic phonk cowbell.
        const double stabEnv = (subBeat < 0.30) ? std::exp(-subBeat * 14.0) : 0.0;
        const double stabTone =
            (std::sin(hba::dsp::kTwoPi * 540.0 * t) + 0.72 * std::sin(hba::dsp::kTwoPi * 800.0 * t)) * stabEnv * 0.34;

        switch (source) {
        case Source::bass:
            l = reeseL;
            r = reeseR;
            break;
        case Source::drums:
            l = drumL;
            r = drumR;
            break;
        case Source::synth:
            l = chL;
            r = chR;
            break;
        case Source::stab:
            l = stabTone;
            r = stabTone * 0.92;
            break;
        case Source::mix:
            l = 0.50 * reeseL + 0.50 * drumL + 0.42 * chL;
            r = 0.50 * reeseR + 0.50 * drumR + 0.42 * chR;
            break;
        case Source::impulse:
            break;
        }

        out[static_cast<std::size_t>(i) * 2u] = static_cast<float>(std::clamp(l, -1.0, 1.0));
        out[static_cast<std::size_t>(i) * 2u + 1u] = static_cast<float>(std::clamp(r, -1.0, 1.0));
    }
    return out;
}

} // namespace co::tools
