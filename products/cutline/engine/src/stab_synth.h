// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The MIDI Slicer's own sound: an 8-voice, strictly in-tune warm stab synth that plays the slicer's notes when
// Cutline's kit is on (the drums are cl/drum_kit.h). Pure C++20, zero heap allocations, [[clang::nonblocking]].
#pragma once

#include "cl/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oscillator.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace cl {

class StabSynth {
  public:
    static constexpr int kNumVoices = 8;
    // A voice whose envelope falls below this stops sounding.
    static constexpr double kSilentEnv = 1.0e-5;
    static constexpr double kStabReleaseSeconds = 0.028;

    // From the last note-off until every voice is silent: an envelope decaying exponentially from at most unity
    // reaches kSilentEnv after -log(kSilentEnv) time constants.
    static double tailSeconds() noexcept { return kStabReleaseSeconds * -std::log(kSilentEnv); }

    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        fs_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
        cutoffCoef_ = hba::dsp::onePoleCoef(0.006, 1.0 / fs_);
        gainCoef_ = hba::dsp::onePoleCoef(0.010, 1.0 / fs_);
        qCoef_ = hba::dsp::onePoleCoef(0.010, 1.0 / fs_);
        atkStab_ = hba::dsp::onePoleCoef(0.0018, 1.0 / fs_);
        relStab_ = hba::dsp::onePoleCoef(kStabReleaseSeconds, 1.0 / fs_);
        stabEnvDecay_ = std::exp(-1.0 / (0.140 * fs_));

        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& v : voices_)
            v.reset();
        slide_ = 0.56;
        slideCutoff_ = slideToCutoff(slide_);
        drive_ = 1.35;
        pressure_ = 0.22;
        pressureQ_ = pressureToQ(pressure_);
        pitchScoopSt_ = 0.0;
        gainSmooth_.snap(0.0);
        ageCounter_ = 0;
    }

    void noteOn(int note, int velocity) noexcept HBA_NONBLOCKING {
        const int clampedNote = std::clamp(note, 12, 120);
        const double v = static_cast<double>(std::clamp(velocity, 1, 127)) / 127.0;

        int slot = -1;
        for (int i = 0; i < kNumVoices; ++i) {
            if (voices_[static_cast<std::size_t>(i)].gate && voices_[static_cast<std::size_t>(i)].note == clampedNote) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            for (int i = 0; i < kNumVoices; ++i) {
                if (!voices_[static_cast<std::size_t>(i)].gate && voices_[static_cast<std::size_t>(i)].env < 1e-4) {
                    slot = i;
                    break;
                }
            }
        }
        if (slot < 0) {
            slot = 0;
            for (int i = 1; i < kNumVoices; ++i) {
                if (voices_[static_cast<std::size_t>(i)].age < voices_[static_cast<std::size_t>(slot)].age)
                    slot = i;
            }
        }

        auto& voice = voices_[static_cast<std::size_t>(slot)];
        voice.note = clampedNote;
        voice.vel = v;
        voice.gate = true;
        voice.stabEnv = 1.0;
        voice.age = ++ageCounter_;
        voice.inc = stabIncrement(clampedNote);
        voice.cutoffSmooth.snap(slideCutoff_);
        voice.qSmooth.snap(pressureQ_);
    }

    void noteOff(int note) noexcept HBA_NONBLOCKING {
        const int clampedNote = std::clamp(note, 12, 120);
        for (auto& v : voices_) {
            if (v.gate && v.note == clampedNote)
                v.gate = false;
        }
    }

    void allNotesOff() noexcept HBA_NONBLOCKING {
        for (auto& v : voices_)
            v.gate = false;
    }

    void setBrightness(double norm01) noexcept HBA_NONBLOCKING {
        slide_ = std::clamp(norm01, 0.0, 1.0);
        slideCutoff_ = slideToCutoff(slide_);
    }
    void setDrive(double norm01) noexcept HBA_NONBLOCKING { drive_ = 1.0 + 1.8 * std::clamp(norm01, 0.0, 1.0); }
    void setPressure(double norm01) noexcept HBA_NONBLOCKING {
        pressure_ = std::clamp(norm01, 0.0, 1.0);
        pressureQ_ = pressureToQ(pressure_);
    }
    void setPitchScoop(double semitones) noexcept HBA_NONBLOCKING {
        const double st = std::clamp(semitones, -12.0, 12.0);
        if (st == pitchScoopSt_)
            return;
        pitchScoopSt_ = st;
        for (auto& v : voices_)
            v.inc = stabIncrement(v.note);
    }

    void silenceVoices() noexcept HBA_NONBLOCKING {
        for (auto& v : voices_)
            v.reset();
    }

    bool isSilent() const noexcept HBA_NONBLOCKING {
        if (gainSmooth_.value() >= 1.0e-5)
            return false;
        for (const auto& v : voices_)
            if (v.gate || v.env > kSilentEnv)
                return false;
        return true;
    }

    void renderSampleLinear(double targetGain, float& outL, float& outR) noexcept HBA_NONBLOCKING {
        const double g = gainSmooth_.step(targetGain, gainCoef_);

        bool anyVoice = false;
        for (const auto& v : voices_)
            anyVoice = anyVoice || v.gate || v.env > kSilentEnv;

        if (targetGain == 0.0 && g < 1.0e-5) {
            if (anyVoice)
                silenceVoices();
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        if (g < 1.0e-5 && !anyVoice) {
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        double sumL = 0.0;
        double sumR = 0.0;

        // Clean, strictly in-tune polyphonic warm chord/bass stab preview
        constexpr std::array<double, kNumVoices> kPan{-0.22, 0.22, -0.34, 0.34, -0.14, 0.14, -0.40, 0.40};
        for (int vi = 0; vi < kNumVoices; ++vi) {
            auto& v = voices_[static_cast<std::size_t>(vi)];
            if (!v.gate && v.env < kSilentEnv)
                continue;

            v.env += ((v.gate ? 1.0 : 0.0) - v.env) * (v.gate ? atkStab_ : relStab_);
            v.stabEnv *= stabEnvDecay_;

            // Subtle ±3.5 cent warm chorus detune — ALWAYS dead-center in tune!
            const double inc = v.inc;
            const double incUp = std::clamp(inc * 1.0020, 1.0e-5, 0.44);
            const double incDn = std::clamp(inc * 0.9980, 1.0e-5, 0.44);

            v.phase += inc;
            if (v.phase >= 1.0)
                v.phase -= 1.0;
            v.detPhase += incUp;
            if (v.detPhase >= 1.0)
                v.detPhase -= 1.0;
            v.detPhase2 += incDn;
            if (v.detPhase2 >= 1.0)
                v.detPhase2 -= 1.0;

            const double sawL = hba::dsp::polyBlepSaw(v.detPhase, incUp);
            const double sawR = hba::dsp::polyBlepSaw(v.detPhase2, incDn);
            const double tri = 1.0 - 4.0 * std::abs(v.phase - 0.5);
            const double osc = 0.38 * (sawL + sawR) + 0.34 * tri;

            const double baseCut = v.cutoffSmooth.step(slideCutoff_, cutoffCoef_);
            const double envCut = std::clamp(baseCut * (0.42 + (1.1 + 1.2 * v.vel) * v.stabEnv), 160.0, 0.40 * fs_);
            const double q = v.qSmooth.step(pressureQ_, qCoef_);
            const auto coefs = hba::dsp::SvfCoefs::make(envCut, q, fs_);
            const double body = v.filter.lowpass(coefs, v.shaper.process(osc * drive_));

            const double amp = v.env * (0.35 + 0.65 * v.stabEnv) * v.vel * 0.46;
            const double pan = kPan[static_cast<std::size_t>(vi)];
            sumL += body * amp * (1.0 - pan * 0.45);
            sumR += body * amp * (1.0 + pan * 0.45);
        }

        outL = static_cast<float>(std::tanh(sumL * g * 0.92));
        outR = static_cast<float>(std::tanh(sumR * g * 0.92));
    }

  private:
    static double slideToCutoff(double norm01) noexcept HBA_NONBLOCKING {
        return 320.0 * std::pow(18.0, std::clamp(norm01, 0.0, 1.0));
    }

    static double pressureToQ(double norm01) noexcept HBA_NONBLOCKING {
        return 0.85 + 2.2 * std::clamp(norm01, 0.0, 1.0);
    }

    // Phase increment of a stab voice at the current Pitch Scoop.
    double stabIncrement(int note) const noexcept HBA_NONBLOCKING {
        return std::clamp(hba::dsp::midiToHz(static_cast<double>(note) + pitchScoopSt_) / fs_, 1.0e-5, 0.44);
    }

    struct Voice {
        double phase = 0.0;
        double detPhase = 0.0;
        double detPhase2 = 0.0;
        double env = 0.0;
        double stabEnv = 0.0;
        double vel = 0.8;
        double inc = 0.0; // phase increment, kept current by noteOn and setPitchScoop
        int note = 60;
        bool gate = false;
        std::uint64_t age = 0;
        hba::dsp::Smoother cutoffSmooth{};
        hba::dsp::Smoother qSmooth{};
        hba::dsp::SvfState filter{};
        hba::dsp::Adaa1<hba::dsp::TanhShaper> shaper{};

        void reset() noexcept HBA_NONBLOCKING {
            phase = detPhase = detPhase2 = 0.0;
            env = stabEnv = 0.0;
            gate = false;
            age = 0;
            cutoffSmooth.snap(1400.0);
            qSmooth.snap(1.1);
            filter.reset();
            shaper.reset();
        }
    };

    double fs_ = 48000.0;
    double cutoffCoef_ = 0.004;
    double gainCoef_ = 0.002;
    double qCoef_ = 0.003;
    double atkStab_ = 0.012;
    double relStab_ = 0.0008;
    double stabEnvDecay_ = 0.9998;

    double slide_ = 0.56;
    double slideCutoff_ = 320.0 * std::pow(18.0, 0.56);
    double drive_ = 1.35;
    double pressure_ = 0.22;
    double pressureQ_ = 0.85 + 2.2 * 0.22;
    double pitchScoopSt_ = 0.0;

    std::array<Voice, kNumVoices> voices_{};
    hba::dsp::Smoother gainSmooth_{};
    std::uint64_t ageCounter_ = 0;
};

} // namespace cl
