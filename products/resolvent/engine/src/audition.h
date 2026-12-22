// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The material Resolvent plays on its own when Audition is on: a bass, a break, a pad and an arp, two bars each,
// locked to the host's beat, so a preset can be heard without anything on the track. Zero-allocation.
#pragma once

#include "cn/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace cn::detail {

// Deterministic built-in audition stems, so presets play standalone or on a stopped DAW track. Zero-allocation.
struct AuditionSynth {
    double sampleRate = 48000.0;
    double phase1 = 0.0;
    double phase2 = 0.0;
    double phase3 = 0.0;
    double subPhase = 0.0;
    std::array<double, 4> chordPhases{};
    std::uint32_t rng = 0x13579bdfu;
    hba::dsp::SvfState lpL{}, lpR{};
    hba::dsp::SvfState hatHp{};

    void prepare(double sr) noexcept HBA_NONBLOCKING {
        sampleRate = std::max(sr, 8000.0);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        phase1 = phase2 = phase3 = subPhase = 0.0;
        for (auto& x : chordPhases)
            x = 0.0;
        rng = 0x13579bdfu;
        lpL.reset();
        lpR.reset();
        hatHp.reset();
    }

    double nextNoise() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<double>(static_cast<std::int32_t>(rng)) * (1.0 / 2147483648.0);
    }

    void processSample(AuditionLoop loop, double barBeat, double bpm, float& outL,
                       float& outR) noexcept HBA_NONBLOCKING {
        outL = outR = 0.0f;
        if (loop == AuditionLoop::off)
            return;

        const double dt = 1.0 / sampleRate;
        const double beatIn2Bars = std::fmod(std::max(0.0, barBeat), 8.0);
        const double beatInBar = std::fmod(beatIn2Bars, 4.0);
        const double secPerBeat = 60.0 / std::clamp(bpm, 40.0, 260.0);

        switch (loop) {
        case AuditionLoop::bass: {
            // Gritty dark Reese bass progression (F1 -> G#1 -> G1 -> C1) with rich stereo detune & sub anchor
            constexpr std::array<double, 4> kNotes{29.0, 32.0, 31.0, 24.0};
            const int step = std::clamp(static_cast<int>(beatIn2Bars * 0.5), 0, 3);
            const double f0 = hba::dsp::midiToHz(kNotes[static_cast<std::size_t>(step)]);
            phase1 += f0 * 0.994 * dt;
            phase2 += f0 * 1.006 * dt;
            phase3 += f0 * 2.003 * dt;
            subPhase += f0 * dt;
            phase1 -= std::floor(phase1);
            phase2 -= std::floor(phase2);
            phase3 -= std::floor(phase3);
            subPhase -= std::floor(subPhase);

            const double saw1 = 2.0 * phase1 - 1.0;
            const double saw2 = 2.0 * phase2 - 1.0;
            const double saw3 = 2.0 * phase3 - 1.0;
            const double sub = std::sin(hba::dsp::kTwoPi * subPhase);
            const double lfo = 0.5 + 0.5 * std::sin(hba::dsp::kTwoPi * beatIn2Bars * 0.25);
            const double cut = 260.0 + 1850.0 * lfo * lfo;
            const auto c = hba::dsp::SvfCoefs::make(cut, 2.1, sampleRate);
            const double rawL = std::tanh(1.6 * (0.55 * saw1 + 0.45 * saw2 + 0.35 * saw3));
            const double rawR = std::tanh(1.6 * (0.45 * saw1 + 0.55 * saw2 - 0.35 * saw3));
            const double fltL = lpL.lowpass(c, rawL);
            const double fltR = lpR.lowpass(c, rawR);
            outL = static_cast<float>(0.34 * sub + 0.38 * fltL);
            outR = static_cast<float>(0.34 * sub + 0.38 * fltR);
            break;
        }
        case AuditionLoop::breakbeat: {
            // Punchy 16th-note two-step breakbeat (Kick 0, 10; Snare 4, 12; Ghost 7, 9, 15; Hats every 8th/16th)
            const double stepF = beatInBar * 4.0;
            const int step = std::clamp(static_cast<int>(std::floor(stepF)), 0, 15);
            const double stepAge = (stepF - static_cast<double>(step)) * (secPerBeat * 0.25);
            double sigL = 0.0;
            double sigR = 0.0;

            if (step == 0 || step == 10) {
                const double env = std::exp(-stepAge / 0.095);
                const double fKick = 52.0 + 190.0 * std::exp(-stepAge / 0.014);
                subPhase += fKick * dt;
                subPhase -= std::floor(subPhase);
                const double kSig = std::tanh(1.8 * env * std::sin(hba::dsp::kTwoPi * subPhase));
                sigL += 0.62 * kSig;
                sigR += 0.62 * kSig;
            }
            const bool mainSnare = (step == 4 || step == 12);
            const bool ghostSnare = (step == 7 || step == 9 || step == 15);
            if (mainSnare || ghostSnare) {
                const double gain = mainSnare ? 0.52 : 0.20;
                const double bodyEnv = std::exp(-stepAge / (mainSnare ? 0.065 : 0.032));
                const double wireEnv = std::exp(-stepAge / (mainSnare ? 0.110 : 0.045));
                phase1 += (185.0 + 110.0 * std::exp(-stepAge / 0.009)) * dt;
                phase1 -= std::floor(phase1);
                const double body = bodyEnv * std::sin(hba::dsp::kTwoPi * phase1);
                const double nL = nextNoise();
                const double nR = nextNoise();
                const auto c = hba::dsp::SvfCoefs::make(mainSnare ? 2600.0 : 3400.0, 0.9, sampleRate);
                const double wireL = wireEnv * lpL.highpass(c, nL);
                const double wireR = wireEnv * lpR.highpass(c, nR);
                sigL += gain * (0.65 * body + 0.72 * wireL);
                sigR += gain * (0.65 * body + 0.72 * wireR);
            }
            // Crisp stereo hi-hats on every 16th with accents on 8ths
            {
                const double hatGain = (step % 2 == 0) ? 0.20 : 0.10;
                const double hatEnv = std::exp(-stepAge / ((step == 2 || step == 14) ? 0.060 : 0.022));
                const double n = nextNoise();
                const auto hc = hba::dsp::SvfCoefs::make(7800.0, 1.1, sampleRate);
                const double h = hatGain * hatEnv * hatHp.highpass(hc, n);
                const double pan = (step & 1) ? 0.22 : -0.22;
                sigL += h * (1.0 - pan);
                sigR += h * (1.0 + pan);
            }
            outL = static_cast<float>(sigL);
            outR = static_cast<float>(sigR);
            break;
        }
        case AuditionLoop::pad: {
            // Lush minor-9th chord pad (F minor 9 -> Db maj9)
            constexpr std::array<std::array<double, 4>, 2> kChords{{
                {53.0, 60.0, 63.0, 67.0},
                {49.0, 56.0, 60.0, 63.0},
            }};
            const int chordIdx = beatIn2Bars < 4.0 ? 0 : 1;
            const auto& notes = kChords[static_cast<std::size_t>(chordIdx)];
            double sL = 0.0;
            double sR = 0.0;
            for (int v = 0; v < 4; ++v) {
                const double f = hba::dsp::midiToHz(notes[static_cast<std::size_t>(v)]);
                const double vib = 1.0 + 0.0025 * std::sin(hba::dsp::kTwoPi * (beatIn2Bars * 0.5 + 0.21 * v));
                chordPhases[static_cast<std::size_t>(v)] += f * vib * dt;
                chordPhases[static_cast<std::size_t>(v)] -= std::floor(chordPhases[static_cast<std::size_t>(v)]);
                const double p = chordPhases[static_cast<std::size_t>(v)];
                const double voice = 0.55 * std::sin(hba::dsp::kTwoPi * p) +
                                     0.30 * std::sin(2.0 * hba::dsp::kTwoPi * p) +
                                     0.15 * std::sin(3.0 * hba::dsp::kTwoPi * p);
                const double pan = -0.55 + 0.36 * static_cast<double>(v);
                sL += voice * (0.5 - 0.35 * pan);
                sR += voice * (0.5 + 0.35 * pan);
            }
            const auto c = hba::dsp::SvfCoefs::make(2400.0 + 1200.0 * std::sin(hba::dsp::kTwoPi * beatIn2Bars * 0.125),
                                                    0.9, sampleRate);
            outL = static_cast<float>(0.38 * lpL.lowpass(c, sL));
            outR = static_cast<float>(0.38 * lpR.lowpass(c, sR));
            break;
        }
        case AuditionLoop::arp: {
            // Crisp resonant 16th-note melodic arp (F minor pentatonic / 9th)
            constexpr std::array<double, 8> kArp{53.0, 60.0, 63.0, 67.0, 70.0, 67.0, 63.0, 56.0};
            const double stepF = beatInBar * 4.0;
            const int step = std::clamp(static_cast<int>(std::floor(stepF)), 0, 15);
            const double age = (stepF - static_cast<double>(step)) * (secPerBeat * 0.25);
            const double f = hba::dsp::midiToHz(kArp[static_cast<std::size_t>(step % 8)]);
            phase1 += f * dt;
            phase2 += f * 1.004 * dt;
            phase1 -= std::floor(phase1);
            phase2 -= std::floor(phase2);
            const double ampEnv = std::exp(-age / 0.085);
            const double filtEnv = std::exp(-age / 0.040);
            const double cut = 480.0 + 5200.0 * filtEnv;
            const auto c = hba::dsp::SvfCoefs::make(cut, 2.4, sampleRate);
            const double s1 = (2.0 * phase1 - 1.0) * ampEnv;
            const double s2 = (2.0 * phase2 - 1.0) * ampEnv;
            const double pan = ((step % 4) - 1.5) * 0.22;
            outL = static_cast<float>(0.42 * lpL.lowpass(c, s1) * (1.0 - pan));
            outR = static_cast<float>(0.42 * lpR.lowpass(c, s2) * (1.0 + pan));
            break;
        }
        case AuditionLoop::off:
            break;
        }
    }
};

} // namespace cn::detail
