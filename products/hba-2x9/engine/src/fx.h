// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBA-2X9 master stereo FX rack, in processing order (it follows hba::dsp::CharacterStage, which holds
// Vintage Air and the other Character modes):
//   1. 6-Stage Stereo Allpass Phaser (quadrature LFO + warm feedback)
//   2. Stereo Ensemble Chorus (dual modulated fractional delay lines)
//   3. Stereo Ping-Pong Delay (warm filtered analog feedback)
//   4. 4-Line Modulated Hadamard FDN Reverb (smooth lush tail, zero metallic ring)
// Zero audio-thread allocations, strictly [[clang::nonblocking]].
#pragma once

#include <hba/dsp/biquad.h>
#include <hba/dsp/character.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace vl::detail {

// 12-pole (6 x 2nd-order) stereo allpass phaser honoring DSP56300 @050AA6 topology
class StereoPhaser6 {
  public:
    static constexpr std::size_t kStages = 6;

    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sr_ = std::max(sampleRate, 8000.0);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& ch : state1_)
            for (auto& x : ch)
                x = 0.0;
        for (auto& ch : state2_)
            for (auto& x : ch)
                x = 0.0;
        fbL_ = fbR_ = 0.0;
        phase_ = 0.0;
    }

    void process(double& left, double& right, double mix, double rateHz, double modOffset) noexcept HBA_NONBLOCKING {
        phase_ += std::clamp(rateHz, 0.02, 12.0) / sr_;
        if (phase_ >= 1.0)
            phase_ -= std::floor(phase_);

        if (mix <= 0.001)
            return;

        const double sL = 0.5 + 0.5 * std::sin(hba::dsp::kTwoPi * phase_);
        const double sR = 0.5 + 0.5 * std::cos(hba::dsp::kTwoPi * phase_);
        const double fL = 200.0 * std::pow(18.0, std::clamp(sL + modOffset * 0.35, 0.0, 1.0));
        const double fR = 200.0 * std::pow(18.0, std::clamp(sR + modOffset * 0.35, 0.0, 1.0));

        const auto calcCoef = [this](double hz) noexcept HBA_NONBLOCKING {
            const double t = std::tan(hba::dsp::kPi * std::clamp(hz, 40.0, 0.42 * sr_) / sr_);
            return std::clamp((1.0 - t) / (1.0 + t), -0.98, 0.98);
        };
        const double cL = calcCoef(fL);
        const double cR = calcCoef(fR);

        constexpr double kFb = 0.56;
        double yL = left + kFb * fbL_;
        double yR = right + kFb * fbR_;

        // Two cascaded 1st-order allpasses per stage => exact 2nd-order allpass pair (12 poles total!)
        for (std::size_t i = 0; i < kStages; ++i) {
            const double midL = -cL * yL + state1_[0][i];
            state1_[0][i] = yL + cL * midL;
            const double outL = -cL * midL + state2_[0][i];
            state2_[0][i] = midL + cL * outL;
            yL = outL;

            const double midR = -cR * yR + state1_[1][i];
            state1_[1][i] = yR + cR * midR;
            const double outR = -cR * midR + state2_[1][i];
            state2_[1][i] = midR + cR * outR;
            yR = outR;
        }

        fbL_ = std::tanh(yL * 0.85) * 1.1;
        fbR_ = std::tanh(yR * 0.85) * 1.1;

        const double m = std::clamp(mix, 0.0, 1.0) * 0.5;
        left = left * (1.0 - m) + yL * m;
        right = right * (1.0 - m) + yR * m;
    }

  private:
    double sr_ = 48000.0;
    std::array<std::array<double, kStages>, 2> state1_{};
    std::array<std::array<double, kStages>, 2> state2_{};
    double fbL_ = 0.0;
    double fbR_ = 0.0;
    double phase_ = 0.0;
};

class StereoChorus {
  public:
    void prepare(double sampleRate) {
        sr_ = std::max(sampleRate, 8000.0);
        const std::size_t need = static_cast<std::size_t>(std::ceil(sr_ * 0.05)) + 16u;
        size_ = 1u;
        while (size_ < need)
            size_ <<= 1u;
        mask_ = size_ - 1u;
        bufL_.assign(size_, 0.0f);
        bufR_.assign(size_, 0.0f);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : bufL_)
            x = 0.0f;
        for (auto& x : bufR_)
            x = 0.0f;
        write_ = 0;
        phase_ = 0.0;
    }

    void process(double& left, double& right, double mix) noexcept HBA_NONBLOCKING {
        if (bufL_.empty())
            return;

        bufL_[write_] = static_cast<float>(left);
        bufR_[write_] = static_cast<float>(right);

        phase_ += 0.58 / sr_;
        if (phase_ >= 1.0)
            phase_ -= 1.0;

        if (mix > 0.001) {
            const double mod1 = std::sin(hba::dsp::kTwoPi * phase_);
            const double mod2 = std::cos(hba::dsp::kTwoPi * phase_);
            const double dL1 = (0.0095 + 0.0032 * mod1) * sr_;
            const double dR1 = (0.0112 - 0.0032 * mod2) * sr_;
            const double dL2 = (0.0155 + 0.0024 * mod2) * sr_;
            const double dR2 = (0.0142 - 0.0024 * mod1) * sr_;

            const double wetL = 0.55 * read(bufL_, dL1) + 0.45 * read(bufR_, dL2);
            const double wetR = 0.55 * read(bufR_, dR1) + 0.45 * read(bufL_, dR2);

            const double m = std::clamp(mix, 0.0, 1.0) * 0.55;
            left = left * (1.0 - 0.35 * m) + wetL * m;
            right = right * (1.0 - 0.35 * m) + wetR * m;
        }

        write_ = (write_ + 1u) & mask_;
    }

  private:
    double read(const std::vector<float>& buf, double delaySamples) const noexcept HBA_NONBLOCKING {
        const double clamped = std::clamp(delaySamples, 1.0, static_cast<double>(size_ - 2u));
        const auto d0 = static_cast<std::size_t>(clamped);
        const double frac = clamped - static_cast<double>(d0);
        const std::size_t i0 = (write_ - d0) & mask_;
        const std::size_t i1 = (write_ - d0 - 1u) & mask_;
        return static_cast<double>(buf[i0]) + frac * static_cast<double>(buf[i1] - buf[i0]);
    }

    double sr_ = 48000.0;
    std::vector<float> bufL_;
    std::vector<float> bufR_;
    std::size_t size_ = 0;
    std::size_t mask_ = 0;
    std::size_t write_ = 0;
    double phase_ = 0.0;
};

class StereoDelay {
  public:
    static constexpr double kFeedback = 0.42;
    static constexpr double kLoopDrive = 0.92;
    static constexpr double kLoopMakeup = 1.05;
    static constexpr double kWetGain = 0.65;
    static constexpr double kWowSec = 0.00055;
    static constexpr double kFlutterSec = 0.00018;

    // Seconds from when its input stops until its output stays below `floorDb` (dB re full scale), at a time of
    // `delaySec`. The clipper holds an echo below kLoopMakeup and the damping filters pass no more than unity, so
    // each trip round the loop keeps at most kFeedback * kLoopDrive * kLoopMakeup of it; every trip is counted
    // at the longer side's length.
    static double tailSeconds(double delaySec, double floorDb) noexcept {
        const double trip = std::clamp(delaySec, 0.03, 1.15) + kWowSec + kFlutterSec;
        const double loudestDb = 20.0 * std::log10(kLoopMakeup * kWetGain);
        const double perTripDb = -20.0 * std::log10(kFeedback * kLoopDrive * kLoopMakeup);
        const double trips = std::ceil(std::max(0.0, loudestDb - floorDb) / perTripDb);
        return (trips + 1.0) * trip;
    }

    void prepare(double sampleRate) {
        sr_ = std::max(sampleRate, 8000.0);
        const std::size_t need = static_cast<std::size_t>(std::ceil(sr_ * 1.25)) + 16u;
        size_ = 1u;
        while (size_ < need)
            size_ <<= 1u;
        mask_ = size_ - 1u;
        bufL_.assign(size_, 0.0f);
        bufR_.assign(size_, 0.0f);
        lpCoef_ = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 4600.0), 1.0 / sr_);
        hpCoef_ = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 120.0), 1.0 / sr_);
        timeSmoothCoef_ = hba::dsp::onePoleCoef(0.06, 1.0 / sr_);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : bufL_)
            x = 0.0f;
        for (auto& x : bufR_)
            x = 0.0f;
        write_ = 0;
        smoothTime_ = 0.375;
        lpL_ = lpR_ = hpL_ = hpR_ = 0.0;
        tailEnergy_ = 0.0;
        sleeping_ = true;
    }

    void process(double& left, double& right, double mix, double delaySec) noexcept HBA_NONBLOCKING {
        if (bufL_.empty())
            return;

        const bool mixOn = mix > 0.0005;
        if (!mixOn && tailEnergy_ < 1.0e-10) {
            sleeping_ = true;
            return;
        }
        if (sleeping_ && mixOn) {
            for (auto& x : bufL_)
                x = 0.0f;
            for (auto& x : bufR_)
                x = 0.0f;
            lpL_ = lpR_ = hpL_ = hpR_ = 0.0;
            sleeping_ = false;
        }

        const double target = std::clamp(delaySec, 0.03, 1.15);
        // Tape Doppler read-head slew + dual-rate analog tape wow/flutter
        smoothTime_ += timeSmoothCoef_ * (target - smoothTime_);
        wowPhase_ += 0.41 / sr_;
        if (wowPhase_ >= 1.0)
            wowPhase_ -= 1.0;
        flutterPhase_ += 1.83 / sr_;
        if (flutterPhase_ >= 1.0)
            flutterPhase_ -= 1.0;
        const double tapeModSec =
            kWowSec * std::sin(hba::dsp::kTwoPi * wowPhase_) + kFlutterSec * std::sin(hba::dsp::kTwoPi * flutterPhase_);

        const double tapL = read(bufL_, (smoothTime_ + tapeModSec) * sr_);
        const double tapR = read(bufR_, (smoothTime_ * 0.75 - tapeModSec * 0.85) * sr_);

        // Warm analog tape damping + parabolic saturation in feedback loop
        lpL_ += lpCoef_ * (tapL - lpL_);
        lpR_ += lpCoef_ * (tapR - lpR_);
        hpL_ += hpCoef_ * (lpL_ - hpL_);
        hpR_ += hpCoef_ * (lpR_ - hpR_);
        const double filtL = hba::dsp::ParabolicClipShaper::eval((lpL_ - hpL_) * kLoopDrive) * kLoopMakeup;
        const double filtR = hba::dsp::ParabolicClipShaper::eval((lpR_ - hpR_) * kLoopDrive) * kLoopMakeup;

        const double fb = kFeedback;
        const double inScale = mixOn ? 1.0 : 0.0;
        const double inMono = 0.5 * (left + right);
        const double wrL = std::clamp((left * 0.7 + inMono * 0.3) * inScale + filtR * fb, -4.0, 4.0);
        const double wrR = std::clamp((right * 0.7 + inMono * 0.3) * inScale + filtL * fb, -4.0, 4.0);
        bufL_[write_] = static_cast<float>(wrL);
        bufR_[write_] = static_cast<float>(wrR);
        write_ = (write_ + 1u) & mask_;

        const double e = wrL * wrL + wrR * wrR + filtL * filtL + filtR * filtR;
        tailEnergy_ = tailEnergy_ * 0.9992 + e * 0.0008;

        if (mixOn) {
            const double m = std::clamp(mix, 0.0, 1.0) * kWetGain;
            left += filtL * m;
            right += filtR * m;
        }
    }

  private:
    double read(const std::vector<float>& buf, double delaySamples) const noexcept HBA_NONBLOCKING {
        const double clamped = std::clamp(delaySamples, 1.0, static_cast<double>(size_ - 2u));
        const auto d0 = static_cast<std::size_t>(clamped);
        const double frac = clamped - static_cast<double>(d0);
        const std::size_t i0 = (write_ - d0) & mask_;
        const std::size_t i1 = (write_ - d0 - 1u) & mask_;
        return static_cast<double>(buf[i0]) + frac * static_cast<double>(buf[i1] - buf[i0]);
    }

    double sr_ = 48000.0;
    std::vector<float> bufL_;
    std::vector<float> bufR_;
    std::size_t size_ = 0;
    std::size_t mask_ = 0;
    std::size_t write_ = 0;
    double smoothTime_ = 0.375;
    double timeSmoothCoef_ = 0.001;
    double lpCoef_ = 0.5;
    double hpCoef_ = 0.01;
    double lpL_ = 0.0, lpR_ = 0.0, hpL_ = 0.0, hpR_ = 0.0;
    double wowPhase_ = 0.0;
    double flutterPhase_ = 0.27;
    double tailEnergy_ = 0.0;
    bool sleeping_ = true;
};

// 4-Line Modulated Hadamard FDN Reverb (clean-room realization of lush hardware-style synth hall)
class ModFdnReverb4 {
  public:
    static constexpr std::size_t kLines = 4;

    void prepare(double sampleRate) {
        sr_ = std::max(sampleRate, 8000.0);
        const double ratio = sr_ / 48000.0;
        // Mutually prime lengths @ 48 kHz: ~31 ms, 40 ms, 52 ms, 65 ms
        static constexpr std::array<int, kLines> kBaseLen{1499, 1931, 2503, 3119};

        for (std::size_t i = 0; i < kLines; ++i) {
            baseDelay_[i] = std::max(64.0, std::round(static_cast<double>(kBaseLen[i]) * ratio));
            const std::size_t need = static_cast<std::size_t>(baseDelay_[i]) + 64u;
            std::size_t sz = 1u;
            while (sz < need)
                sz <<= 1u;
            size_[i] = sz;
            mask_[i] = sz - 1u;
            lines_[i].assign(sz, 0.0f);
        }
        dampCoef_ = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 5800.0), 1.0 / sr_);
        hpCoef_ = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 110.0), 1.0 / sr_);
        // Each line's damping low-pass, sub high-pass and fractional read lose a little on every trip round the
        // loop; the decay gains make that loss up at kRt60Hz, so the tail falls 60 dB in the Size's time
        // there (and sooner above, through the damping). The loop's gain peaks a fraction of a dB above its
        // value at kRt60Hz, so it stays below unity at every Size.
        loopFilterGain_ = loopFilterGainAt(kRt60Hz);
        // The band where the damping and the sub high-pass leave the most falls slowest.
        double peak = loopFilterGain_;
        for (int i = 0; i <= 480; ++i) {
            const double hz = 20.0 * std::pow(10.0, static_cast<double>(i) / 160.0);
            if (hz < 0.5 * sr_)
                peak = std::max(peak, loopFilterGainAt(hz));
        }
        peakExcessDb_ = 20.0 * std::log10(peak / loopFilterGain_);
        gainsForRt60_ = -1.0;
        reset();
    }

    // Where Size is the reverb's RT60: the mid band.
    static constexpr double kRt60Hz = 1000.0;
    static constexpr double kLineLimit = 4.0;
    static constexpr double kWetNear = 0.55;
    static constexpr double kWetFar = 0.25;
    static constexpr double kWetGain = 0.72;

    // Seconds from when its input stops until its output stays below `floorDb` (dB re full scale) at a Size of
    // `decaySec`. The loudest it can be is every line at its limit summed into one side (the decay gains can
    // lift a line a little past it); it then falls slowest in the band where the loop's gain peaks, through
    // the shortest line.
    double tailSeconds(double decaySec, double floorDb) const noexcept {
        const double rt60 = std::clamp(decaySec, 0.2, 9.0);
        const double loudestDb = 20.0 * std::log10(kWetGain * 2.0 * (kWetNear + kWetFar) * kLineLimit * 1.1);
        const double fallDb = std::max(0.0, loudestDb - floorDb);
        if (baseDelay_[0] <= 0.0)
            return fallDb / 60.0 * rt60;
        const double trip = baseDelay_[0] / sr_;
        const double perTripDb = 60.0 * trip / rt60 - peakExcessDb_;
        return perTripDb > 0.0 ? fallDb / perTripDb * trip : std::numeric_limits<double>::infinity();
    }

    // The gain one trip round a line has at `hz`, apart from its decay gain: the damping and sub high-pass
    // (one-poles) and the modulated read's linear interpolation, averaged over its fraction (the modulation
    // sweeps the fraction many times a second).
    double loopFilterGainAt(double hz) const noexcept HBA_NONBLOCKING {
        const double w = hba::dsp::kTwoPi * hz / sr_;
        // |(1 - f) + f z^-1|^2 = 1 - 2 f (1 - f)(1 - cos w); its mean over f in [0, 1) is 1 - (1 - cos w) / 3.
        const double interpolation = std::sqrt(1.0 - (1.0 - std::cos(w)) / 3.0);
        const auto onePoleLow = [w](double a) {
            const double p = 1.0 - a; // y += a (x - y): a / (1 - p z^-1)
            return a / std::sqrt(1.0 - 2.0 * p * std::cos(w) + p * p);
        };
        // The high-pass is the input less a one-pole low-pass of it: (1 - z^-1)(1 - a) / (1 - (1 - a) z^-1).
        const double hp = 1.0 - hpCoef_;
        const double high = hp * std::sqrt(2.0 - 2.0 * std::cos(w)) / std::sqrt(1.0 - 2.0 * hp * std::cos(w) + hp * hp);
        return onePoleLow(dampCoef_) * high * interpolation;
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < kLines; ++i) {
            for (auto& x : lines_[i])
                x = 0.0f;
            write_[i] = 0;
            damp_[i] = 0.0;
            hp_[i] = 0.0;
            modPhase_[i] = 0.25 * static_cast<double>(i);
        }
        tailEnergy_ = 0.0;
        sleeping_ = true;
    }

    void process(double& left, double& right, double mix, double decaySec) noexcept HBA_NONBLOCKING {
        if (lines_[0].empty())
            return;

        const bool mixOn = mix > 0.0005;
        if (!mixOn && tailEnergy_ < 1.0e-10) {
            sleeping_ = true;
            return;
        }
        if (sleeping_ && mixOn) {
            for (std::size_t i = 0; i < kLines; ++i) {
                for (auto& x : lines_[i])
                    x = 0.0f;
                damp_[i] = 0.0;
                hp_[i] = 0.0;
            }
            sleeping_ = false;
        }

        constexpr std::array<double, kLines> kModRates{0.23, 0.31, 0.37, 0.43};
        const double rt60 = std::clamp(decaySec, 0.2, 9.0);
        const double modDepth = 5.5 * (sr_ / 48000.0);
        if (rt60 != gainsForRt60_) {
            // A line L samples long must lose 60 dB in rt60 seconds: 10^(-3 L / (rt60 sr)) a trip, of which
            // its filters already take loopFilterGain_ at kRt60Hz.
            gainsForRt60_ = rt60;
            for (std::size_t i = 0; i < kLines; ++i)
                decayGain_[i] = std::pow(10.0, -3.0 * baseDelay_[i] / (rt60 * sr_)) / loopFilterGain_;
        }

        std::array<double, kLines> d{};
        double e = 0.0;
        for (std::size_t i = 0; i < kLines; ++i) {
            modPhase_[i] += kModRates[i] / sr_;
            if (modPhase_[i] >= 1.0)
                modPhase_[i] -= 1.0;

            const double mod = modDepth * std::sin(hba::dsp::kTwoPi * modPhase_[i]);
            const double delaySamples = std::clamp(baseDelay_[i] + mod, 16.0, static_cast<double>(size_[i] - 4u));
            const auto d0 = static_cast<std::size_t>(delaySamples);
            const double frac = delaySamples - static_cast<double>(d0);
            const std::size_t i0 = (write_[i] - d0) & mask_[i];
            const std::size_t i1 = (write_[i] - d0 - 1u) & mask_[i];
            double tap = static_cast<double>(lines_[i][i0]) + frac * static_cast<double>(lines_[i][i1] - lines_[i][i0]);

            // Per-line HF damping + gentle sub cleanup
            damp_[i] += dampCoef_ * (tap - damp_[i]);
            hp_[i] += hpCoef_ * (damp_[i] - hp_[i]);
            const double shaped = damp_[i] - hp_[i];

            d[i] = shaped * decayGain_[i];
            e += d[i] * d[i];
        }

        // Unitary 4x4 Hadamard mixing matrix (exact energy preservation!)
        const double h0 = 0.5 * (d[0] + d[1] + d[2] + d[3]);
        const double h1 = 0.5 * (d[0] - d[1] + d[2] - d[3]);
        const double h2 = 0.5 * (d[0] + d[1] - d[2] - d[3]);
        const double h3 = 0.5 * (d[0] - d[1] - d[2] + d[3]);

        const double inScale = mixOn ? 0.35 : 0.0;
        const double inL = left * inScale;
        const double inR = right * inScale;
        const std::array<double, kLines> next{h0 + inL, h1 + inR, h2 + inL, h3 - inR};

        for (std::size_t i = 0; i < kLines; ++i) {
            lines_[i][write_[i]] = static_cast<float>(std::clamp(next[i], -kLineLimit, kLineLimit));
            write_[i] = (write_[i] + 1u) & mask_[i];
        }
        tailEnergy_ = tailEnergy_ * 0.9992 + (e + inL * inL + inR * inR) * 0.0008;

        if (mixOn) {
            const double wetL = kWetNear * (d[0] + d[2]) + kWetFar * (d[1] - d[3]);
            const double wetR = kWetNear * (d[1] + d[3]) + kWetFar * (d[2] - d[0]);
            const double m = std::clamp(mix, 0.0, 1.0) * kWetGain;
            left = left * (1.0 - 0.25 * m) + wetL * m;
            right = right * (1.0 - 0.25 * m) + wetR * m;
        }
    }

  private:
    double sr_ = 48000.0;
    std::array<std::vector<float>, kLines> lines_{};
    std::array<double, kLines> baseDelay_{};
    std::array<std::size_t, kLines> size_{};
    std::array<std::size_t, kLines> mask_{};
    std::array<std::size_t, kLines> write_{};
    std::array<double, kLines> damp_{};
    std::array<double, kLines> hp_{};
    std::array<double, kLines> modPhase_{};
    double dampCoef_ = 0.5;
    double hpCoef_ = 0.01;
    double loopFilterGain_ = 1.0;
    double peakExcessDb_ = 0.0;
    double gainsForRt60_ = -1.0;
    std::array<double, kLines> decayGain_{};
    double tailEnergy_ = 0.0;
    bool sleeping_ = true;
};

} // namespace vl::detail
