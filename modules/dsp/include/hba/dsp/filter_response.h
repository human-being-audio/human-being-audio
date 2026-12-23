// SPDX-License-Identifier: GPL-3.0-or-later
// What each filter model plays, in closed form: the complex response (gain and phase) of hba::dsp::Filter at a
// frequency, from the same coefficients the processor runs. A picture drawn from it is the filter up to
// Nyquist, and because it is complex, two filters' responses add (parallel) and multiply (serial) the way the
// signals do.
//
// The trapezoidal (TPT) circuits are their analogue prototypes read at s = j tan(pi f / fs) / g; the loops
// closed through a sample of delay (Vari, Stagger 5) and the comb are solved in z. Where a model saturates
// (FilterInfo::nonlinear) this is its small-signal response: every saturator here has unit slope at zero.
//
// A setting that sings on its own (a ladder past resonance 0.9, a steep Vari at high resonance) has no
// steady response to draw. Its limiters only ever turn the loop's gain down, never its phase, so it sings where
// the loop's phase comes round to a half turn, and the picture is the response a hair under that edge: a tall
// thin peak on the pitch it sings at (FilterResponse::selfOscillates, singsAtHz). Where a Vari's or Stagger 5's
// loop comes round short of that edge, it rings, as slowly as FilterResponse::loopTau says.
#pragma once

#include <hba/dsp/filter.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>

namespace hba::dsp {

namespace filter_response_detail {

using Complex = std::complex<double>;

inline constexpr double kUnder = 1.0 - 1.0e-6; // how close to self-oscillation a response is drawn

// The prototype's s for a stage whose pre-warped cutoff is g.
inline Complex sFor(double g, double tanHalf) noexcept { return {0.0, tanHalf / g}; }

inline response::SvfPrototype svf(const SvfCoefs& c, double tanHalf) noexcept { return {sFor(c.g, tanHalf), c.k}; }

inline Complex low(const SvfCoefs& c, double tanHalf) noexcept { return svf(c, tanHalf).low(); }
inline Complex high(const SvfCoefs& c, double tanHalf) noexcept { return svf(c, tanHalf).high(); }
inline Complex band(const SvfCoefs& c, double tanHalf) noexcept { return svf(c, tanHalf).band(); }
inline Complex mixed(const SvfCoefs& c, const SvfMix& m, double tanHalf) noexcept {
    const auto f = svf(c, tanHalf);
    return (m.m0 * f.s * f.s + (m.m0 * c.k + m.m1) * f.s + (m.m0 + m.m2)) / f.den;
}

// A frequency as a response reads it.
struct Point {
    double hz, tanHalf;
    Complex z1; // z^-1
};

inline Point point(double hz, double sampleRate) noexcept {
    const double f = std::clamp(hz, 1.0e-3, 0.4999999 * sampleRate);
    const double w = kTwoPi * f / sampleRate;
    return {f, std::tan(0.5 * w), std::polar(1.0, -w)};
}

// A value read quickly, and how far (in magnitude) the same value made with std::complex's arithmetic can lie from
// it. The quick reading divides by the textbook formula, a few ulps from std::complex's scaled division at a
// fraction of its cost. Each doubt allows kSlack for every rounding that takes a few ulps, so a sign the doubt
// cannot reach is the sign the exact value has.
struct Quick {
    Complex value;
    double doubt = 0.0;
};

inline constexpr double kSlack = 64.0 * std::numeric_limits<double>::epsilon();

inline double size(Complex z) noexcept { return std::abs(z.real()) + std::abs(z.imag()); } // never under |z|

inline Quick quickOver(Complex a, Complex b) noexcept {
    const double n = b.real() * b.real() + b.imag() * b.imag();
    const Complex value{(a.real() * b.real() + a.imag() * b.imag()) / n,
                        (a.imag() * b.real() - a.real() * b.imag()) / n};
    return {value, kSlack * size(value)};
}

inline Quick times(const Quick& a, const Quick& b) noexcept {
    const Complex value = a.value * b.value;
    return {value, a.doubt * size(b.value) + size(a.value) * b.doubt + a.doubt * b.doubt + kSlack * size(value)};
}

inline Quick fade(const Quick& from, const Quick& to, double t) noexcept {
    return {from.value + t * (to.value - from.value),
            (1.0 + t) * from.doubt + t * to.doubt + kSlack * (size(from.value) + size(to.value))};
}

enum class Tap { low, band, high };

// An SVF's output at s = j x, x = tanHalf / g, read with g's reciprocal. Its denominator 1 - x^2 + j k x is then
// a few ulps of 1 + x^2 + k x from the exact one, which moves the quotient by that over |den| (no less than its
// 1-norm over sqrt 2).
inline Quick quickStage(const SvfCoefs& c, double overG, double tanHalf, Tap tap) noexcept {
    const double x = tanHalf * overG;
    const double re = 1.0 - x * x, im = c.k * x;
    const double inv = 1.0 / (re * re + im * im);
    const Complex low{re * inv, -im * inv};
    const Complex value = tap == Tap::low    ? low
                          : tap == Tap::band ? Complex{-im * low.imag(), im * low.real()}
                                             : -(x * x) * low;
    const double relative = kSlack * (1.0 + 2.0 * (1.0 + x * x + im) / (std::abs(re) + im));
    return {value, relative * size(value)};
}

} // namespace filter_response_detail

// The frequencies a loop closed through a sample of delay (Vari, Stagger 5) is read at for where it turns over:
// 257 of them, log-spaced from 10 Hz to just under Nyquist. They depend on the rate alone, so reading many settings
// at one rate takes one grid, handed to each FilterResponse.
class LoopGrid {
  public:
    static constexpr std::size_t kSteps = 256;

    explicit LoopGrid(double sampleRate) noexcept : sampleRate_(sampleRate) {
        const double lowest = 10.0, highest = 0.4999 * sampleRate;
        points_[0] = filter_response_detail::point(lowest, sampleRate);
        for (std::size_t i = 1; i <= kSteps; ++i)
            points_[i] = filter_response_detail::point(
                lowest * std::pow(highest / lowest, static_cast<double>(i) / static_cast<double>(kSteps)), sampleRate);
    }

    double sampleRate() const noexcept { return sampleRate_; }
    std::size_t size() const noexcept { return points_.size(); }
    const filter_response_detail::Point& operator[](std::size_t i) const noexcept { return points_[i]; }

  private:
    double sampleRate_;
    std::array<filter_response_detail::Point, kSteps + 1> points_{};
};

// A filter's response, ready to be read at many frequencies: what does not depend on the frequency (the comb's
// tuning, where a feedback loop turns unstable and how slowly it rings) is worked out once, in set().
class FilterResponse {
  public:
    using Complex = std::complex<double>;

    FilterResponse() noexcept { set(FilterCoefs{}); }
    explicit FilterResponse(const FilterCoefs& coefs) noexcept { set(coefs); }
    // Reads a loop on `grid`, made at the coefficients' rate, rather than on one of its own.
    FilterResponse(const FilterCoefs& coefs, const LoopGrid& grid) noexcept { set(coefs, grid); }

    void set(const FilterCoefs& coefs) noexcept { prepare(coefs, nullptr); }
    void set(const FilterCoefs& coefs, const LoopGrid& grid) noexcept { prepare(coefs, &grid); }

    const FilterCoefs& coefs() const noexcept { return c_; }
    // Whether the filter sings on its own at this setting, and where. The response is then the edge's.
    bool selfOscillates() const noexcept { return sings_; }
    double singsAtHz() const noexcept { return singsAtHz_; }
    // How near the edge a model with a feedback loop is: the loop's gain where its phase is a half turn (the
    // ladders' k / 4, the Sallen-Key's k / 2). It sings from 1; 0 for the models that cannot.
    double edge() const noexcept { return edge_; }
    // How slowly a Vari's or Stagger 5's loop rings where it turns over short of singing: the time constant, in
    // seconds, of the slowest pole it puts there, to first order. 0 for the other models and for a loop that sings.
    double loopTau() const noexcept { return loopTau_; }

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
        case FilterModel::stagger5:
            return closed(at, openLoop(at));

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

    // Where a picture whose points are `step` apart (picture_grid.h) reads the filter at `hz`: the crest of a comb's
    // tooth where the point covers one, as the loop comes round in phase there. Every other model is read at `hz`.
    double pictureHz(double hz, double step) const noexcept {
        if (c_.model != FilterModel::combPos && c_.model != FilterModel::combNeg)
            return hz;
        const bool negative = c_.model == FilterModel::combNeg;
        const auto round = [&](double at) {
            return CombTuning::feedback(c_.feedback, negative) * combLoop(comb_, at, c_.hz, negative);
        };
        const Complex here = round(hz);
        const double turn = std::arg(round(hz * 1.0001) * std::conj(here)) / (hz * 0.0001);
        const double crest = hz - std::arg(here) / turn;
        const double reach = std::sqrt(step);
        return crest > hz / reach && crest < hz * reach && crest < 0.499 * c_.sampleRate ? crest : hz;
    }

  private:
    friend struct FilterResponseProbe; // the modules suite's check that a quick reading's doubt holds

    using Point = filter_response_detail::Point;

    void prepare(const FilterCoefs& coefs, const LoopGrid* grid) noexcept {
        namespace d = filter_response_detail;
        c_ = coefs;
        sings_ = false;
        singsAtHz_ = 0.0;
        loopFeedback_ = 0.0;
        edge_ = 0.0;
        loopTau_ = 0.0;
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
        case FilterModel::stagger5: {
            const double fb = c_.model == FilterModel::stagger5 ? c_.stagger.fb : c_.vari.fb;
            if (grid != nullptr && grid->sampleRate() == c_.sampleRate)
                readLoop(fb, *grid);
            else if (fb > 0.0)
                readLoop(fb, LoopGrid(c_.sampleRate));
            else
                loopFeedback_ = fb;
            break;
        }
        case FilterModel::combPos:
        case FilterModel::combNeg:
            comb_ = CombTuning::make(c_.sampleRate);
            break;
        default:
            break;
        }
    }

    Point point(double hz) const noexcept { return filter_response_detail::point(hz, c_.sampleRate); }

    // Vari and Stagger 5 inside their feedback loop one sample long.
    Complex closed(const Point& at, Complex open) const noexcept { return open / (1.0 + loopFeedback_ * at.z1 * open); }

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

    // openLoop, read quickly.
    filter_response_detail::Quick quickOpenLoop(const Point& at) const noexcept {
        namespace d = filter_response_detail;
        using d::kSlack;
        using d::size;
        if (c_.model == FilterModel::stagger5) {
            Complex sum{};
            double doubt = 0.0, mass = StaggeredFilter5::kBodyDry;
            for (std::size_t i = 0; i < 5u; ++i) {
                const auto band = d::quickStage(c_.stagger.stages[i], overG_[i], at.tanHalf, d::Tap::band);
                const double weight = StaggeredFilter5::kSumGain * std::abs(StaggeredFilter5::kWeights[i]);
                sum += StaggeredFilter5::kWeights[i] * band.value;
                doubt += weight * band.doubt;
                mass += weight * size(band.value);
            }
            // A quotient's relative error is its dividend's: the 2 is for the sqrt 2 between |z| and size(z), twice.
            const auto low = d::quickStage(c_.stagger.stages[0], overG_[0], at.tanHalf, d::Tap::low);
            const auto body = d::quickOver(StaggeredFilter5::kBodyLow * 2.0 * low.value, 1.0 + at.z1);
            doubt += body.doubt + 2.0 * size(body.value) * low.doubt / size(low.value);
            mass += size(body.value);
            return {StaggeredFilter5::kSumGain * sum + body.value + StaggeredFilter5::kBodyDry, doubt + kSlack * mass};
        }
        const int mode = filter_law::variMode(c_.model);
        const auto tap = mode == 1 ? d::Tap::high : mode == 2 ? d::Tap::band : d::Tap::low;
        const double x = at.tanHalf * overG_[0];
        const auto p2 = d::quickStage(c_.vari.c1, overG_[0], at.tanHalf, tap);
        const double seg = 3.0 * std::clamp(c_.slope, 0.0, 1.0);
        if (seg < 1.0)
            return d::fade(d::quickOver(mode == 1 ? Complex{0.0, x} : Complex{1.0, 0.0}, {1.0, x}), p2, seg);
        const auto p4 = d::times(p2, d::quickStage(c_.vari.c2, overG_[1], at.tanHalf, tap));
        if (seg < 2.0)
            return d::fade(p2, p4, seg - 1.0);
        return d::fade(p4, d::times(p4, d::quickStage(c_.vari.c3, overG_[2], at.tanHalf, tap)), seg - 2.0);
    }

    // A Vari's or Stagger 5's loop at one frequency, read two ways: the edge's E = fb z^-1 open, and the decay's
    // L = u / (1 - u) with u = fb z^-1 H, the loop read back from the closed response H. They are one function
    // rounded two ways, so both start from the quick E; the exact values are worked out only for a sign its doubt
    // reaches and for a value asked for.
    class LoopReading {
      public:
        LoopReading(const FilterResponse& response, double fb, const Point& at) noexcept
            : response_(&response), fb_(fb), at_(at) {
            namespace d = filter_response_detail;
            const auto open = response.quickOpenLoop(at);
            loop_ = fb * at.z1 * open.value;
            const double size = d::size(loop_);
            edgeDoubt_ = fb * ((1.0 + d::kSlack) * open.doubt + d::kSlack * d::size(open.value)) + kFloor;
            // Reading L back costs E's roundings once more over (1 + E), which cancels; a near pole there could
            // overflow it.
            tauDoubt_ = d::size(1.0 + loop_) > 1.0e-3 && size < 1.0e6
                            ? edgeDoubt_ + d::kSlack * size * (2.0 + 2.0 * size)
                            : std::numeric_limits<double>::infinity();
        }

        double hz() const noexcept { return at_.hz; }
        Complex quick() const noexcept { return loop_; }
        double edgeDoubt() const noexcept { return edgeDoubt_; }
        double tauDoubt() const noexcept { return tauDoubt_; }
        bool edgeBelow(bool imag) noexcept {
            return inDoubt(imag, edgeDoubt_) ? sign(imag, edge()) : sign(imag, loop_);
        }
        bool tauBelow(bool imag) noexcept { return inDoubt(imag, tauDoubt_) ? sign(imag, tau()) : sign(imag, loop_); }
        Complex edge() noexcept {
            readExactly();
            return edge_;
        }
        Complex tau() noexcept {
            readExactly();
            return tau_;
        }

      private:
        static constexpr double kFloor = 1.0e-280; // what an underflow can lose
        static bool sign(bool imag, Complex z) noexcept { return (imag ? z.imag() : z.real()) < 0.0; }
        // A NaN on either side is in doubt.
        bool inDoubt(bool imag, double doubt) const noexcept {
            return !(std::abs(imag ? loop_.imag() : loop_.real()) > doubt);
        }

        void readExactly() noexcept {
            if (exact_)
                return;
            const Complex open = response_->openLoop(at_);
            edge_ = fb_ * at_.z1 * open;
            const Complex u = fb_ * at_.z1 * response_->closed(at_, open);
            tau_ = u / (1.0 - u);
            exact_ = true;
        }

        const FilterResponse* response_;
        double fb_;
        Point at_;
        Complex loop_{};
        double edgeDoubt_ = 0.0, tauDoubt_ = 0.0;
        bool exact_ = false;
        Complex edge_{}, tau_{};
    };

    // Where the loop out = open (in - fb z^-1 out) turns over: where fb z^-1 open is real and negative (a half turn
    // round the loop), found on the grid and bisected. If it is 1 or more at any, the loop sings there, and the
    // response is drawn with the feedback a hair under what would make it exactly 1. Where L turns over at a gain
    // e < 1 a pole sits at s = j w - ln e / (d ln L / ds), to first order: loopTau is the slowest of them.
    void readLoop(double fb, const LoopGrid& grid) noexcept {
        namespace d = filter_response_detail;
        if (c_.model == FilterModel::stagger5)
            for (std::size_t i = 0; i < 5u; ++i)
                overG_[i] = 1.0 / c_.stagger.stages[i].g;
        else
            overG_ = {1.0 / c_.vari.c1.g, 1.0 / c_.vari.c2.g, 1.0 / c_.vari.c3.g, 0.0, 0.0};
        loopFeedback_ = fb;
        if (!(fb > 0.0))
            return;
        constexpr bool kImag = true, kReal = false;
        struct Bracket {
            double lo, hi;
            bool loBelow;
            double middle() const noexcept { return 0.5 * (lo + hi); }
            void halve(bool middleBelow) noexcept { (middleBelow == loBelow ? lo : hi) = middle(); }
        };
        double worst = 0.0, worstHz = 0.0, tau = 0.0;
        LoopReading prev(*this, fb, grid[0]);
        for (std::size_t i = 1; i < grid.size(); ++i) {
            LoopReading now(*this, fb, grid[i]);
            const bool edgeTurns =
                prev.edgeBelow(kImag) != now.edgeBelow(kImag) && (prev.edgeBelow(kReal) || now.edgeBelow(kReal));
            const bool tauTurns =
                prev.tauBelow(kImag) != now.tauBelow(kImag) && (prev.tauBelow(kReal) || now.tauBelow(kReal));
            if (edgeTurns || tauTurns) {
                // The two bisections take the same steps until a sign they read differs, so they share readings.
                Bracket e{prev.hz(), now.hz(), edgeTurns && prev.edgeBelow(kImag)};
                Bracket t{prev.hz(), now.hz(), tauTurns && prev.tauBelow(kImag)};
                for (int step = 0; step < 40; ++step) {
                    if (edgeTurns && tauTurns && e.middle() == t.middle()) {
                        LoopReading middle(*this, fb, point(e.middle()));
                        e.halve(middle.edgeBelow(kImag));
                        t.halve(middle.tauBelow(kImag));
                        continue;
                    }
                    if (edgeTurns)
                        e.halve(LoopReading(*this, fb, point(e.middle())).edgeBelow(kImag));
                    if (tauTurns)
                        t.halve(LoopReading(*this, fb, point(t.middle())).tauBelow(kImag));
                }
                const double edgeHz = e.middle(), tauHz = t.middle();
                LoopReading crossing(*this, fb, point(edgeTurns ? edgeHz : tauHz));
                if (edgeTurns) {
                    const double gain = -crossing.edge().real();
                    if (gain > worst) {
                        worst = gain;
                        worstHz = edgeHz;
                    }
                }
                if (tauTurns) {
                    if (edgeTurns && edgeHz != tauHz)
                        crossing = LoopReading(*this, fb, point(tauHz));
                    const double gain = -crossing.tau().real();
                    if (gain > 0.0 && gain < 1.0) {
                        const double delta = 1.0e-4 * tauHz;
                        const Complex slope = std::log(LoopReading(*this, fb, point(tauHz + delta)).tau() /
                                                       LoopReading(*this, fb, point(tauHz - delta)).tau()) /
                                              (Complex{0.0, 1.0} * (2.0 * kTwoPi * delta));
                        const double sigma = (-std::log(gain) / slope).real();
                        if (sigma < 0.0)
                            tau = std::max(tau, -1.0 / sigma);
                    }
                }
            }
            prev = now;
        }
        edge_ = worst;
        if (worst >= 1.0) {
            sings_ = true;
            singsAtHz_ = worstHz;
            loopFeedback_ = fb * d::kUnder / worst;
        } else {
            loopTau_ = tau;
        }
    }

    FilterCoefs c_{};
    CombTuning comb_{};
    double loopFeedback_ = 0.0; // ladders, Sallen-Key: k; Vari, Stagger 5: the loop's feedback; as drawn
    bool sings_ = false;
    double singsAtHz_ = 0.0;
    double edge_ = 0.0;
    double loopTau_ = 0.0;
    std::array<double, 5> overG_{}; // Vari, Stagger 5: each stage's 1 / g, for the quick readings
};

// One point of a filter's response. For a curve, keep a FilterResponse: it prepares once what this prepares
// for every point.
inline std::complex<double> filterResponse(const FilterCoefs& c, double hz) noexcept { return FilterResponse(c)(hz); }
inline double filterGainDb(const FilterCoefs& c, double hz) noexcept { return FilterResponse(c).db(hz); }

} // namespace hba::dsp
