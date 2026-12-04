// SPDX-License-Identifier: GPL-3.0-or-later
// What each filter model plays, in closed form: the complex response (gain and phase) of hba::dsp::Filter at a
// frequency, from the same coefficients the processor runs. A picture drawn from it is the filter up to
// Nyquist, and because it is complex, two filters' responses add (parallel) and multiply (serial) the way the
// signals do. FilterTests.cpp holds every model to it by measurement.
//
// The trapezoidal (TPT) circuits are their analogue prototypes read at s = j tan(pi f / fs) / g; the loops
// closed through a sample of delay (Vari, Stagger 5) and the comb are solved in z. Where a model saturates
// (FilterInfo::nonlinear) this is its small-signal response: every saturator here has unit slope at zero.
//
// A setting that sings on its own (a ladder past resonance 0.9, a steep Vari at high resonance) has no
// steady response to draw. Its limiters only ever turn the loop's gain down, never its phase, so it sings where
// the loop's phase comes round to a half turn, and the picture is the response a hair under that edge: a tall
// thin peak on the pitch it sings at (FilterResponse::selfOscillates, singsAtHz).
#pragma once

#include <hba/dsp/filter.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>

namespace hba::dsp {

namespace filter_response_detail {

using Complex = std::complex<double>;

inline constexpr double kUnder = 1.0 - 1.0e-6; // how close to self-oscillation a response is drawn

// The prototype's s for a stage whose pre-warped cutoff is g.
inline Complex sFor(double g, double tanHalf) noexcept { return {0.0, tanHalf / g}; }

struct Svf {
    Complex s, den;
    Svf(const SvfCoefs& c, double tanHalf) noexcept : s(sFor(c.g, tanHalf)), den(s * s + c.k * s + 1.0) {}
    Complex low() const noexcept { return 1.0 / den; }
    Complex high() const noexcept { return s * s / den; }
};

inline Complex low(const SvfCoefs& c, double tanHalf) noexcept { return Svf(c, tanHalf).low(); }
inline Complex high(const SvfCoefs& c, double tanHalf) noexcept { return Svf(c, tanHalf).high(); }
inline Complex band(const SvfCoefs& c, double tanHalf) noexcept {
    const Svf f(c, tanHalf);
    return c.k * f.s / f.den;
}
inline Complex mixed(const SvfCoefs& c, const SvfMix& m, double tanHalf) noexcept {
    const Svf f(c, tanHalf);
    return (m.m0 * f.s * f.s + (m.m0 * c.k + m.m1) * f.s + (m.m0 + m.m2)) / f.den;
}

} // namespace filter_response_detail

// A filter's response, ready to be read at many frequencies: what does not depend on the frequency (the comb's
// tuning, where a feedback loop turns unstable) is worked out once, in set().
class FilterResponse {
  public:
    using Complex = std::complex<double>;

    FilterResponse() noexcept { set(FilterCoefs{}); }
    explicit FilterResponse(const FilterCoefs& coefs) noexcept { set(coefs); }

    void set(const FilterCoefs& coefs) noexcept {
        namespace d = filter_response_detail;
        c_ = coefs;
        sings_ = false;
        singsAtHz_ = 0.0;
        loopFeedback_ = 0.0;
        edge_ = 0.0;
        const double cutoffHz = filter_law::cutoff(c_.spec().cutoffHz, c_.sampleRate);
        switch (c_.model) {
        case FilterModel::ladder6:
        case FilterModel::ladder12:
        case FilterModel::ladder18:
        case FilterModel::ladder24: {
            const double r = std::clamp(c_.feedback, 0.0, 1.0);
            const double k = TptPostPole1Ladder::feedbackFor(r);
            edge_ = k / TptLadder::kSelfOscillation;
            sings_ = edge_ >= 1.0;
            loopFeedback_ = std::min(k, TptLadder::kSelfOscillation * d::kUnder);
            singsAtHz_ = sings_ ? cutoffHz : 0.0; // (1 + s)^4 = -4 at s = j
            break;
        }
        case FilterModel::ms20:
            edge_ = c_.feedback / TptKorg35::kSelfOscillation;
            sings_ = edge_ >= 1.0;
            loopFeedback_ = std::min(c_.feedback, TptKorg35::kSelfOscillation * d::kUnder);
            singsAtHz_ = sings_ ? cutoffHz : 0.0; // s^2 + (2 - k) s + 1 = 0 at s = j
            break;
        case FilterModel::variLp:
        case FilterModel::variHp:
        case FilterModel::variBp:
            findLoopEdge(c_.vari.fb);
            break;
        case FilterModel::stagger5:
            findLoopEdge(c_.stagger.fb);
            break;
        case FilterModel::combPos:
        case FilterModel::combNeg:
            comb_ = CombTuning::make(c_.sampleRate);
            break;
        default:
            break;
        }
    }

    const FilterCoefs& coefs() const noexcept { return c_; }
    // Whether the filter sings on its own at this setting, and where. The response is then the edge's.
    bool selfOscillates() const noexcept { return sings_; }
    double singsAtHz() const noexcept { return singsAtHz_; }
    // How near the edge a model with a feedback loop is: the loop's gain where its phase is a half turn (the
    // ladders' k / 4, the MS-20's k / 2). It sings from 1; 0 for the models that cannot.
    double edge() const noexcept { return edge_; }

    // The complex response at `hz`. Unity for the models that have none (FilterInfo::response).
    Complex operator()(double hz) const noexcept {
        namespace d = filter_response_detail;
        const Point at = point(hz);
        switch (c_.model) {
        case FilterModel::lp12:
            return d::low(c_.svf, at.tanHalf);
        case FilterModel::lp24: {
            const Complex h = d::low(c_.svf, at.tanHalf);
            return h * h;
        }
        case FilterModel::hp12:
            return d::high(c_.svf, at.tanHalf);
        case FilterModel::hp24: {
            const Complex h = d::high(c_.svf, at.tanHalf);
            return h * h;
        }
        case FilterModel::bp12:
            return d::band(c_.svf, at.tanHalf);
        case FilterModel::bp24: {
            const Complex h = d::band(c_.svf, at.tanHalf);
            return h * h;
        }
        case FilterModel::notch:
            return d::mixed(c_.svf, SvfMix::notch(c_.svf.k), at.tanHalf);
        case FilterModel::allpass:
            return d::mixed(c_.svf, SvfMix::allpass(c_.svf.k), at.tanHalf);
        case FilterModel::peak:
        case FilterModel::morph:
            return d::mixed(c_.svf, c_.mix, at.tanHalf);

        case FilterModel::ladder6:
        case FilterModel::ladder12:
        case FilterModel::ladder18:
        case FilterModel::ladder24: {
            // Four one-poles 1 / (1 + s) under feedback k: tap n is in (1 + s)^(4 - n) / ((1 + s)^4 + k).
            const Complex p = 1.0 + d::sFor(TptPostPole1Ladder::safeG(c_.g), at.tanHalf);
            const Complex p2 = p * p;
            Complex num = TptPostPole1Ladder::inputGainFor(std::clamp(c_.feedback, 0.0, 1.0));
            for (int i = filter_law::ladderPoles(c_.model); i < 4; ++i)
                num *= p;
            return num / (p2 * p2 + loopFeedback_);
        }
        case FilterModel::ms20: {
            // Two one-poles with the output fed back through a high-pass: 1 / (s^2 + (2 - k) s + 1).
            const Complex s = d::sFor(c_.g, at.tanHalf);
            return 1.0 / (s * s + (2.0 - loopFeedback_) * s + 1.0);
        }

        case FilterModel::variLp:
        case FilterModel::variHp:
        case FilterModel::variBp:
        case FilterModel::stagger5: {
            // The open path inside a feedback loop one sample long.
            const Complex open = openLoop(at);
            return open / (1.0 + loopFeedback_ * at.z1 * open);
        }

        case FilterModel::vowel: {
            Complex sum{};
            for (std::size_t i = 0; i < 3u; ++i)
                sum += VowelFilter::kGains[i] * d::band(c_.vowel.formants[i], at.tanHalf);
            return VowelFilter::kOutputGain * sum;
        }

        case FilterModel::combPos:
        case FilterModel::combNeg: {
            const bool negative = c_.model == FilterModel::combNeg;
            const Complex loop = combLoop(comb_, at.hz, c_.hz, negative);
            return CombTuning::kOutputGain / (1.0 - CombTuning::feedback(c_.feedback, negative) * loop);
        }

        case FilterModel::freqShift:
        case FilterModel::thru:
            break;
        }
        return {1.0, 0.0};
    }

    // The gain at `hz` in dB, floored at -240.
    double db(double hz) const noexcept { return 20.0 * std::log10(std::max(std::abs((*this)(hz)), 1.0e-12)); }

  private:
    struct Point {
        double hz, tanHalf;
        Complex z1; // z^-1
    };

    Point point(double hz) const noexcept {
        const double f = std::clamp(hz, 1.0e-3, 0.4999999 * c_.sampleRate);
        const double w = kTwoPi * f / c_.sampleRate;
        return {f, std::tan(0.5 * w), std::polar(1.0, -w)};
    }

    // Vari and Stagger 5 before their feedback.
    Complex openLoop(const Point& at) const noexcept {
        namespace d = filter_response_detail;
        if (c_.model == FilterModel::stagger5) {
            // Five band-passes summed with alternating sign over a body: the lowest stage's low-pass state
            // (its low output through 2 / (1 + z^-1)) and the input.
            Complex sum{};
            for (std::size_t i = 0; i < 5u; ++i)
                sum += StaggeredFilter5::kWeights[i] * d::band(c_.stagger.stages[i], at.tanHalf);
            const Complex body =
                StaggeredFilter5::kBodyLow * 2.0 * d::low(c_.stagger.stages[0], at.tanHalf) / (1.0 + at.z1) +
                StaggeredFilter5::kBodyDry;
            return StaggeredFilter5::kSumGain * sum + body;
        }
        // A one-pole and three two-pole stages in a row, the output a crossfade along them.
        const int mode = filter_law::variMode(c_.model);
        const double tanHalf = at.tanHalf;
        const auto stage = [mode, tanHalf](const SvfCoefs& k) noexcept {
            return mode == 1 ? d::high(k, tanHalf) : mode == 2 ? d::band(k, tanHalf) : d::low(k, tanHalf);
        };
        const Complex s = d::sFor(c_.vari.c1.g, tanHalf);
        const Complex p1 = (mode == 1 ? s : Complex{1.0, 0.0}) / (1.0 + s);
        const Complex p2 = stage(c_.vari.c1);
        const Complex p4 = p2 * stage(c_.vari.c2);
        const Complex p6 = p4 * stage(c_.vari.c3);
        const double seg = 3.0 * std::clamp(c_.slope, 0.0, 1.0);
        if (seg < 1.0)
            return p1 + seg * (p2 - p1);
        if (seg < 2.0)
            return p2 + (seg - 1.0) * (p4 - p2);
        return p4 + (seg - 2.0) * (p6 - p4);
    }

    // Where a loop out = open (in - fb z^-1 out) turns unstable: the frequencies at which fb z^-1 open is real
    // and negative (a half turn round the loop). If it is 1 or more at any, the loop sings there, and the
    // feedback the response uses is held a hair under what would make it exactly 1.
    void findLoopEdge(double fb) noexcept {
        namespace d = filter_response_detail;
        loopFeedback_ = fb;
        if (!(fb > 0.0))
            return;
        const auto loop = [this, fb](double hz) noexcept {
            const Point at = point(hz);
            return fb * at.z1 * openLoop(at);
        };
        constexpr int kSteps = 256;
        const double lowest = 10.0, highest = 0.4999 * c_.sampleRate;
        double worst = 0.0, worstHz = 0.0;
        double prevHz = lowest;
        Complex prev = loop(prevHz);
        for (int i = 1; i <= kSteps; ++i) {
            const double hz = lowest * std::pow(highest / lowest, static_cast<double>(i) / kSteps);
            const Complex now = loop(hz);
            if ((prev.imag() < 0.0) != (now.imag() < 0.0) && (prev.real() < 0.0 || now.real() < 0.0)) {
                double a = prevHz, b = hz;
                bool aNegative = prev.imag() < 0.0;
                for (int step = 0; step < 40; ++step) {
                    const double mid = 0.5 * (a + b);
                    if ((loop(mid).imag() < 0.0) == aNegative)
                        a = mid;
                    else
                        b = mid;
                }
                const double crossHz = 0.5 * (a + b);
                const double gain = -loop(crossHz).real();
                if (gain > worst) {
                    worst = gain;
                    worstHz = crossHz;
                }
            }
            prevHz = hz;
            prev = now;
        }
        edge_ = worst;
        if (worst >= 1.0) {
            sings_ = true;
            singsAtHz_ = worstHz;
            loopFeedback_ = fb * d::kUnder / worst;
        }
    }

    FilterCoefs c_{};
    CombTuning comb_{};
    double loopFeedback_ = 0.0; // ladders, MS-20: k; Vari, Stagger 5: the loop's feedback; as drawn
    bool sings_ = false;
    double singsAtHz_ = 0.0;
    double edge_ = 0.0;
};

// One point of a filter's response. For a curve, keep a FilterResponse: it prepares once what this prepares
// for every point.
inline std::complex<double> filterResponse(const FilterCoefs& c, double hz) noexcept { return FilterResponse(c)(hz); }
inline double filterGainDb(const FilterCoefs& c, double hz) noexcept { return FilterResponse(c).db(hz); }

} // namespace hba::dsp
