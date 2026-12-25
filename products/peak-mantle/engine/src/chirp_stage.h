// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Stage 1: Ultra-Short Dispersive Allpass Chirp Pre-Conditioner.
// Cascade of up to 16 2nd-order TPT bilinear SVF allpass sections driven directly by
// cr::law::makeChirpPlan so Engine audio and UI group-delay/phase graphs share exact math.
// Magnitude response is mathematically unity (|H(e^jw)| == 1.000000) across 20 Hz..20 kHz.
#pragma once

#include "cr/crest.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace cr {

class ChirpStage {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        smoothCoef_ = hba::dsp::onePoleCoef(0.010, 1.0 / sampleRate_);
        nyquistHz_ = 0.495 * sampleRate_;
        nyquistLogHz_ = std::log(nyquistHz_);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < law::kMaxChirpSections; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            left_[ui].reset();
            right_[ui].reset();
            logHzSmooth_[ui].snap(nyquistLogHz_);
            kSmooth_[ui].snap(law::kButterworthDamping);
            targetLogHz_[ui] = nyquistLogHz_;
            targetK_[ui] = law::kButterworthDamping;
            cachedLogHz_[ui] = -1.0;
            cachedK_[ui] = -1.0;
            active_[ui] = false;
        }
        activeCount_ = 0;
        anyActive_ = false;
        primed_ = false;
    }

    void updatePlan(const law::ChirpPlan& plan, bool snap = false) noexcept HBA_NONBLOCKING {
        const bool shouldSnap = snap || !primed_;
        primed_ = true;
        activeCount_ = std::clamp(plan.count, 0, law::kMaxChirpSections);
        bool any = false;
        for (int i = 0; i < law::kMaxChirpSections; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const bool act = (i < activeCount_) && plan.sections[ui].active;
            active_[ui] = act;
            if (act) {
                any = true;
                targetLogHz_[ui] = std::log(std::clamp(plan.sections[ui].freqHz, 40.0, nyquistHz_));
                targetK_[ui] = 1.0 / std::max(plan.sections[ui].q, 0.2);
            } else {
                targetLogHz_[ui] = nyquistLogHz_;
                targetK_[ui] = law::kButterworthDamping;
            }
            if (shouldSnap) {
                logHzSmooth_[ui].snap(targetLogHz_[ui]);
                kSmooth_[ui].snap(targetK_[ui]);
            }
        }
        anyActive_ = any;
    }

    void process(double& left, double& right) noexcept HBA_NONBLOCKING {
        // Fast exact identity bypass when fully dispersed-off and settled near Nyquist.
        if (!anyActive_) {
            bool settled = true;
            for (int i = 0; i < law::kMaxChirpSections; ++i) {
                const auto ui = static_cast<std::size_t>(i);
                if (std::abs(logHzSmooth_[ui].value() - nyquistLogHz_) > 1.0e-3) {
                    settled = false;
                    break;
                }
            }
            if (settled) {
                for (int i = 0; i < law::kMaxChirpSections; ++i)
                    rest(static_cast<std::size_t>(i), left, right);
                return;
            }
        }

        double l = left;
        double r = right;
        for (int i = 0; i < law::kMaxChirpSections; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const double logHz = logHzSmooth_[ui].step(targetLogHz_[ui], smoothCoef_);
            const double k = kSmooth_[ui].step(targetK_[ui], smoothCoef_);
            if (!active_[ui] && std::abs(logHz - nyquistLogHz_) < 1.0e-3) {
                rest(ui, l, r);
                continue;
            }
            if (std::abs(logHz - cachedLogHz_[ui]) > 1.0e-7 || std::abs(k - cachedK_[ui]) > 1.0e-7) {
                cachedLogHz_[ui] = logHz;
                cachedK_[ui] = k;
                const double g = hba::dsp::SvfCoefs::prewarp(std::exp(logHz), sampleRate_);
                cachedCoefs_[ui] = hba::dsp::SvfCoefs::fromGK(g, k);
            }
            l = left_[ui].allpass(cachedCoefs_[ui], l);
            r = right_[ui].allpass(cachedCoefs_[ui], r);
        }
        left = l;
        right = r;
    }

  private:
    // A section at Nyquist passes what it is given with its low state following it. One left out follows it too, so
    // that it comes in from where the sound is and not from silence.
    void rest(std::size_t i, double l, double r) noexcept HBA_NONBLOCKING {
        left_[i] = {0.0, l};
        right_[i] = {0.0, r};
    }

    double sampleRate_ = 48000.0;
    double smoothCoef_ = 0.002;
    double nyquistHz_ = 23760.0;
    double nyquistLogHz_ = 10.075;
    int activeCount_ = 0;
    bool anyActive_ = false;
    bool primed_ = false;

    std::array<hba::dsp::SvfState, law::kMaxChirpSections> left_{};
    std::array<hba::dsp::SvfState, law::kMaxChirpSections> right_{};
    std::array<hba::dsp::Smoother, law::kMaxChirpSections> logHzSmooth_{};
    std::array<hba::dsp::Smoother, law::kMaxChirpSections> kSmooth_{};
    std::array<double, law::kMaxChirpSections> targetLogHz_{};
    std::array<double, law::kMaxChirpSections> targetK_{};
    std::array<double, law::kMaxChirpSections> cachedLogHz_{};
    std::array<double, law::kMaxChirpSections> cachedK_{};
    std::array<hba::dsp::SvfCoefs, law::kMaxChirpSections> cachedCoefs_{};
    std::array<bool, law::kMaxChirpSections> active_{};
};

} // namespace cr
