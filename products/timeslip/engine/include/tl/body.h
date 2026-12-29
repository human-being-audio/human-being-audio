// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/spectral_envelope.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tl {

// Follow the grains that are sounding. The live input may already be a different syllable.
// A shared envelope and one gain for both channels keep the stereo image in place.
class Body {
    using Envelope = hba::dsp::SpectralEnvelope;
    static constexpr auto hz = hba::dsp::kBarkCentersHz;
    struct Band {
        hba::dsp::SvfCoefs detector{};
        std::array<hba::dsp::SvfState, 2> first{}, second{}, bell{};
        hba::dsp::Ramp gain{};
        double power = 0.0;

        double measure(std::size_t channel, double x) noexcept HBA_NONBLOCKING {
            return second[channel].bandpass(detector, first[channel].bandpass(detector, x));
        }
    };

  public:
    void prepare(double rate) noexcept HBA_NONBLOCKING {
        hop_ = static_cast<int>(std::round(rate * 0.004));
        const double step = 1.0 / rate;
        follow_ = hba::dsp::onePoleCoef(0.014, step);
        smooth_ = hba::dsp::onePoleCoef(0.005, step);
        peakRise_ = hba::dsp::onePoleCoef(0.000025, step);
        peakFall_ = hba::dsp::onePoleCoef(0.008, step);
        levelRise_ = hba::dsp::onePoleCoef(0.004, step);
        levelFall_ = hba::dsp::onePoleCoef(0.046, step);
        count_ = 0;
        const auto& edges = hba::dsp::kBarkEdgesHz;
        while (count_ < bands_.size() && hz[count_] < 0.42 * rate) {
            const double centre = hz[count_];
            const double width = (edges[count_ + 1] - edges[count_]) / centre;
            bands_[count_].detector = hba::dsp::SvfCoefs::fromGK(hba::dsp::SvfCoefs::prewarp(centre, rate), width);
            ++count_;
        }
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& band : bands_) {
            for (auto& state : band.first)
                state.reset();
            for (auto& state : band.second)
                state.reset();
            for (auto& state : band.bell)
                state.reset();
            band.gain.snap(1.0);
            band.power = 0.0;
        }
        before_ = after_ = 0.0;
        inputPeak_ = outputPeak_ = recentPeak_ = 0.0;
        trim_ = 1.0;
        step_ = idle_ = 0;
    }

    void process(double& l, double& r, double ratio) noexcept HBA_NONBLOCKING {
        if (ratio != 1.0)
            idle_ = hop_ * 10;
        if (idle_ == 0)
            return;
        const double inL = l, inR = r;
        for (std::size_t i = 0; i < count_; ++i) {
            auto& band = bands_[i];
            const double x = band.measure(0, inL);
            const double y = band.measure(1, inR);
            band.power += follow_ * (x * x + y * y - band.power);

            // Keep the sub and the separate Air Return range out of the bell bank.
            if (i < 2 || i >= 21)
                continue;
            const double a = band.gain.next();
            const auto c = hba::dsp::SvfCoefs::fromGK(band.detector.g, band.detector.k / a);
            l += (a * a - 1.0) * band.bell[0].bandpass(c, l);
            r += (a * a - 1.0) * band.bell[1].bandpass(c, r);
        }
        const double input = inL * inL + inR * inR;
        const double output = l * l + r * r;
        before_ += follow_ * (input - before_);
        after_ += follow_ * (output - after_);
        const double match =
            ratio == 1.0 ? 1.0 : std::sqrt(std::clamp((before_ + 1.e-10) / (after_ + 1.e-10), 0.05, 1.4));
        // Bells fitted to one syllable can still be boosting a gap when a new note
        // arrives there. Only catch fresh peaks, leaving a held vowel's crest alone.
        inputPeak_ += (input > inputPeak_ ? peakRise_ : peakFall_) * (input - inputPeak_);
        outputPeak_ += (output > outputPeak_ ? peakRise_ : peakFall_) * (output - outputPeak_);
        recentPeak_ += (outputPeak_ > recentPeak_ ? levelRise_ : levelFall_) * (outputPeak_ - recentPeak_);
        double target = match;
        if (outputPeak_ > 1.82 * recentPeak_)
            target = std::min(match, 1.18 * std::sqrt((inputPeak_ + 1.e-8) / (outputPeak_ + 1.e-8)));
        trim_ += (target < match && target < trim_ ? peakRise_ : smooth_) * (target - trim_);
        l *= trim_;
        r *= trim_;
        if (++step_ == hop_) {
            update(ratio);
            step_ = 0;
        }
        if (--idle_ == 0)
            reset();
    }

  private:
    void update(double ratio) noexcept HBA_NONBLOCKING {
        Envelope envelope;
        double power = 0.0;
        for (std::size_t i = 0; i < count_; ++i) {
            envelope.add(hz[i], bands_[i].power);
            power += bands_[i].power;
        }
        envelope.finish();
        std::array<double, Envelope::kBands> shift;
        double mean = 0.0;
        for (std::size_t i = 0; i < count_; ++i) {
            shift[i] = power > 1.e-10 ? std::log(envelope.formantGain(hz[i], ratio)) : 0.0;
            mean += bands_[i].power * shift[i];
        }
        mean /= power + 1.e-12;
        // Leave the mean level alone. Adjacent bells overlap and a quiet gap
        // between two harmonics must never ask for the full envelope difference.
        for (std::size_t i = 2; i < std::min<std::size_t>(count_, 21); ++i) {
            const double gain = 0.82 * std::clamp(shift[i] - mean, -1.5, 1.5);
            bands_[i].gain.to(std::exp(0.5 * gain), hop_);
        }
    }

    std::array<Band, Envelope::kBands> bands_{};
    std::size_t count_ = 0;
    int hop_ = 0, step_ = 0, idle_ = 0;
    double follow_ = 0.0, smooth_ = 0.0;
    double peakRise_ = 0.0, peakFall_ = 0.0, levelRise_ = 0.0, levelFall_ = 0.0;
    double inputPeak_ = 0.0, outputPeak_ = 0.0, recentPeak_ = 0.0;
    double before_ = 0.0, after_ = 0.0, trim_ = 1.0;
};

} // namespace tl
