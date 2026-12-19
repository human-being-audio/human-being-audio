// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Deterministic multi-genre stereo test stimuli for rc-render and macro_audit.py.
#pragma once

#include <hba/dsp/biquad.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <vector>

namespace rc::tools {

inline void renderTestStimulus(std::string_view phrase, double bpm, double sampleRate, int totalFrames,
                               std::vector<float>& left, std::vector<float>& right) {
    left.assign(static_cast<std::size_t>(totalFrames), 0.0f);
    right.assign(static_cast<std::size_t>(totalFrames), 0.0f);

    if (phrase == "silent")
        return;

    constexpr double kTwoPi = 6.28318530717958647692;
    const double beatsPerSample = bpm / 60.0 / sampleRate;
    hba::dsp::XorShift32 rngL(0x1234ABCDu);
    hba::dsp::XorShift32 rngR(0x5678EF01u);

    hba::dsp::BiquadState snBpL{}, snBpR{}, hatHpL{}, hatHpR{};
    const auto snCoefs = hba::dsp::BiquadCoefs::bandpass(2500.0, 0.9, sampleRate);
    const auto hatCoefs = hba::dsp::BiquadCoefs::highpass(6500.0, 0.8, sampleRate);

    double kickT = 10.0, snareT = 10.0, hatT = 10.0, chordT = 10.0;
    double kickPh = 0.0, snPh = 0.0;
    std::array<double, 4> chordPh{};
    int lastStep = -1;

    for (int i = 0; i < totalFrames; ++i) {
        const double beat = static_cast<double>(i) * beatsPerSample;
        const int step = static_cast<int>(std::floor(beat * 4.0)); // 16th-note grid
        if (step != lastStep) {
            lastStep = step;
            const int s16 = step & 15;
            if (phrase == "house") {
                if ((s16 & 3) == 0) {
                    kickT = 0.0;
                    kickPh = 0.0;
                }
                if (s16 == 4 || s16 == 12 || s16 == 14) {
                    snareT = 0.0;
                    snPh = 0.0;
                }
                if ((s16 & 3) == 2)
                    hatT = 0.0;
                if (s16 == 0 || s16 == 6 || s16 == 10)
                    chordT = 0.0;
            } else if (phrase == "dream") {
                if (s16 == 0 || s16 == 8) {
                    kickT = 0.0;
                    kickPh = 0.0;
                }
                if (s16 == 4 || s16 == 12) {
                    snareT = 0.0;
                    snPh = 0.0;
                }
                if (s16 == 0 || s16 == 8)
                    chordT = 0.0;
            } else if (phrase == "phonk") {
                if (s16 == 0 || s16 == 6 || s16 == 10) {
                    kickT = 0.0;
                    kickPh = 0.0;
                }
                if (s16 == 4 || s16 == 12) {
                    snareT = 0.0;
                    snPh = 0.0;
                }
                if ((s16 & 1) == 0)
                    hatT = 0.0;
                if (s16 == 0 || s16 == 3 || s16 == 6 || s16 == 10 || s16 == 13)
                    chordT = 0.0;
            } else {
                // Default "break": tight 2-step neuro/jungle breakbeat
                if (s16 == 0 || s16 == 10) {
                    kickT = 0.0;
                    kickPh = 0.0;
                }
                if (s16 == 4 || s16 == 12 || s16 == 7 || s16 == 9 || s16 == 15) {
                    snareT = 0.0;
                    snPh = 0.0;
                }
                if ((s16 & 1) == 0)
                    hatT = 0.0;
            }
        }

        const double dt = 1.0 / sampleRate;
        double l = 0.0;
        double r = 0.0;

        if (kickT < 0.25) {
            const double f = 48.0 + 130.0 * std::exp(-kickT * 42.0);
            kickPh += kTwoPi * f * dt;
            const double k = std::sin(kickPh) * std::exp(-kickT * 11.5) * 0.45;
            l += k;
            r += k;
            kickT += dt;
        }
        if (snareT < 0.22) {
            const double f = 175.0 + 90.0 * std::exp(-snareT * 50.0);
            snPh += kTwoPi * f * dt;
            const double body = std::sin(snPh) * std::exp(-snareT * 20.0) * 0.32;
            const double nL = snBpL.process(snCoefs, rngL.nextBipolar()) * std::exp(-snareT * 17.0) * 0.36;
            const double nR = snBpR.process(snCoefs, rngR.nextBipolar()) * std::exp(-snareT * 17.0) * 0.36;
            l += body + nL;
            r += body + nR;
            snareT += dt;
        }
        if (hatT < 0.08) {
            const double hL = hatHpL.process(hatCoefs, rngL.nextBipolar()) * std::exp(-hatT * 46.0) * 0.16;
            const double hR = hatHpR.process(hatCoefs, rngR.nextBipolar()) * std::exp(-hatT * 46.0) * 0.16;
            l += hL;
            r += hR;
            hatT += dt;
        }
        if (chordT < 0.45 && (phrase == "house" || phrase == "dream" || phrase == "phonk")) {
            // F minor 9 chord stab or Memphis cowbell chime
            constexpr std::array<double, 4> kFm9{174.61, 207.65, 261.63, 329.63};
            const double env = std::min(1.0, chordT / 0.004) * std::exp(-chordT * (phrase == "dream" ? 3.5 : 8.5));
            double cL = 0.0, cR = 0.0;
            for (std::size_t n = 0; n < 4; ++n) {
                chordPh[n] += kTwoPi * kFm9[n] * dt;
                const double s = std::sin(chordPh[n]) * 0.12 * env;
                cL += s * ((n & 1u) == 0u ? 1.1 : 0.8);
                cR += s * ((n & 1u) == 0u ? 0.8 : 1.1);
            }
            l += cL;
            r += cR;
            chordT += dt;
        }

        left[static_cast<std::size_t>(i)] = static_cast<float>(std::clamp(l, -0.95, 0.95));
        right[static_cast<std::size_t>(i)] = static_cast<float>(std::clamp(r, -0.95, 0.95));
    }
}

} // namespace rc::tools
