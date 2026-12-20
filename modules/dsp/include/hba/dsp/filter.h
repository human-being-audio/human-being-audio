// SPDX-License-Identifier: GPL-3.0-or-later
// The studio's filters as one primitive: a catalogue of models, the voicing of each (how a cutoff, a resonance
// and a shape become coefficients), and one processor that plays any of them. filter_response.h has the exact
// response each plays, so an editor's picture of a filter is the filter.
//
//   const FilterRate rate = FilterRate::make(sampleRate);   // once per rate
//   Filter left, right;                                      // one per channel
//   left.prepare(sampleRate);                                // allocates (the comb's delay): off the audio thread
//   right.prepare(sampleRate);
//   FilterCoefs coefs;                                       // one per filter, shared by its channels
//   coefs.set({FilterModel::ladder24, cutoffHz, res}, rate); // per sample or per block; free when nothing moved
//   yL = left.process(coefs, xL, -1.0);
//   yR = right.process(coefs, xR, +1.0);
//
// Coefficients are a pure function of the spec and the rate, so two channels (or sixteen voices at one
// setting) share one set, and setting the same spec again costs four compares.
#pragma once

#include <hba/dsp/comb.h>
#include <hba/dsp/control.h>
#include <hba/dsp/freq_shift.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/va_filter.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace hba::dsp {

// Every model, in the order a menu shows them (by family). Saved by name, never by number: see filterModelNamed.
enum class FilterModel : std::uint8_t {
    // Clean: the trapezoidal state-variable filter, one or two stages.
    lp12,
    lp24,
    hp12,
    hp24,
    bp12,
    bp24,
    notch,
    peak,
    allpass,
    morph,
    // Analog: nonlinear zero-delay-feedback circuits that saturate inside the loop and self-oscillate.
    ladder6,
    ladder12,
    ladder18,
    ladder24,
    ms20,
    // Slope: 6 to 36 dB/oct, continuously.
    variLp,
    variHp,
    variBp,
    // Formant: banks of resonances the cutoff moves together.
    vowel,
    stagger5,
    // Comb: a tuned feedback delay.
    combPos,
    combNeg,
    // Shift: a single-sideband frequency shifter in the filter's place.
    freqShift,
    // The signal, untouched.
    thru,
};
inline constexpr int kFilterModelCount = static_cast<int>(FilterModel::thru) + 1;

enum class FilterFamily : std::uint8_t { clean, analog, slope, formant, comb, shift, thru };
inline constexpr int kFilterFamilyCount = static_cast<int>(FilterFamily::thru) + 1;
inline constexpr std::array<std::string_view, kFilterFamilyCount> kFilterFamilyNames{
    "Clean", "Analog", "Slope", "Formant", "Comb", "Shift", "",
};

// What a model is to whoever shows it: its name, what its three controls mean, and whether it has a picture.
struct FilterInfo {
    FilterModel model = FilterModel::thru;
    std::string_view name;
    FilterFamily family = FilterFamily::thru;
    std::string_view cutoff = "Cutoff"; // what the cutoff does here
    std::string_view res = "Resonance"; // what the resonance does here
    std::string_view shape = "";        // what the shape does here; empty when the model has none
    bool response = true;               // has a gain over frequency (the shifter and thru do not)
    bool nonlinear = false;             // saturates: the response is the small-signal one
};

inline constexpr std::array<FilterInfo, kFilterModelCount> kFilterInfo{{
    {FilterModel::lp12, "LP 12", FilterFamily::clean},
    {FilterModel::lp24, "LP 24", FilterFamily::clean, "Cutoff", "Resonance", "", true, true},
    {FilterModel::hp12, "HP 12", FilterFamily::clean},
    {FilterModel::hp24, "HP 24", FilterFamily::clean, "Cutoff", "Resonance", "", true, true},
    {FilterModel::bp12, "BP 12", FilterFamily::clean},
    {FilterModel::bp24, "BP 24", FilterFamily::clean, "Cutoff", "Resonance", "", true, true},
    {FilterModel::notch, "Notch", FilterFamily::clean},
    {FilterModel::peak, "Peak", FilterFamily::clean},
    {FilterModel::allpass, "Allpass", FilterFamily::clean},
    {FilterModel::morph, "Morph", FilterFamily::clean, "Cutoff", "Resonance", "Morph"},
    {FilterModel::ladder6, "Ladder 6", FilterFamily::analog, "Cutoff", "Resonance", "", true, true},
    {FilterModel::ladder12, "Ladder 12", FilterFamily::analog, "Cutoff", "Resonance", "", true, true},
    {FilterModel::ladder18, "Ladder 18", FilterFamily::analog, "Cutoff", "Resonance", "", true, true},
    {FilterModel::ladder24, "Ladder 24", FilterFamily::analog, "Cutoff", "Resonance", "", true, true},
    {FilterModel::ms20, "Sallen-Key", FilterFamily::analog, "Cutoff", "Resonance", "", true, true},
    {FilterModel::variLp, "Vari LP", FilterFamily::slope, "Cutoff", "Resonance", "Slope", true, true},
    {FilterModel::variHp, "Vari HP", FilterFamily::slope, "Cutoff", "Resonance", "Slope", true, true},
    {FilterModel::variBp, "Vari BP", FilterFamily::slope, "Cutoff", "Resonance", "Slope", true, true},
    {FilterModel::vowel, "Vowel", FilterFamily::formant, "Vowel", "Focus"},
    {FilterModel::stagger5, "Stagger 5", FilterFamily::formant, "Cutoff", "Resonance", "", true, true},
    {FilterModel::combPos, "Comb+", FilterFamily::comb, "Tune", "Feedback", "", true, true},
    {FilterModel::combNeg, "Comb-", FilterFamily::comb, "Tune", "Feedback", "", true, true},
    {FilterModel::freqShift, "FreqShift", FilterFamily::shift, "Shift", "Feedback", "", false, true},
    {FilterModel::thru, "Thru", FilterFamily::thru, "", "", "", false, false},
}};

constexpr const FilterInfo& filterInfo(FilterModel model) noexcept {
    return kFilterInfo[static_cast<std::size_t>(model) < kFilterInfo.size() ? static_cast<std::size_t>(model)
                                                                            : kFilterInfo.size() - 1u];
}

// A name a model had in an earlier release, which what was saved then still names.
struct FormerFilterName {
    std::string_view name;
    FilterModel model;
};
inline constexpr std::array<FormerFilterName, 1> kFormerFilterNames{{{"MS-20", FilterModel::ms20}}};

// The model a name stands for, now or in an earlier release, or `fallback` when there is none: how a preset's
// filter survives the catalogue growing, reordering or renaming. The caller says what an unknown name plays.
constexpr FilterModel filterModelNamed(std::string_view name, FilterModel fallback) noexcept {
    for (const FilterInfo& info : kFilterInfo)
        if (info.name == name)
            return info.model;
    for (const FormerFilterName& former : kFormerFilterNames)
        if (former.name == name)
            return former.model;
    return fallback;
}

// A filter's setting. `res` is 0..1 for every model. `shape` is the model's own third control, where it has
// one (FilterInfo::shape): Morph's place between low-pass (0), band-pass (0.5) and high-pass (1), the Vari
// models' slope from 6 dB/oct (0) through 12 (1/3) and 24 (2/3) to 36 (1).
struct FilterSpec {
    FilterModel model = FilterModel::lp24;
    double cutoffHz = 1000.0;
    double res = 0.0;
    double shape = 0.5;
    // The ladders' saturation: after the first pole (which keeps the top of the input out of it) or before.
    bool postPole1Sat = true;

    friend bool operator==(const FilterSpec&, const FilterSpec&) = default;
};

// The voicing every model shares, and the clean models' Q.
namespace filter_law {

inline constexpr double kLowestHz = 20.0;     // every model's cutoff floor
inline constexpr double kHighestRatio = 0.45; // ... and its ceiling, of the sample rate
inline constexpr double kMaxSvfRes = 0.99;    // the state-variable models stop short of self-oscillation
inline constexpr double kStageCeiling = 1.35; // the soft limit between the two stages of a 24 dB cascade
inline constexpr double kMs20Feedback = 2.1;  // Sallen-Key: feedback at full resonance (it self-oscillates from 2)
inline constexpr double kShiftRangeHz = 1600.0;
inline constexpr double kShiftCentreHz = 1000.0;
inline constexpr double kShiftOctaves = 4.3;

inline double cutoff(double cutoffHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return std::clamp(cutoffHz, kLowestHz, kHighestRatio * sampleRate);
}

// A clean model's Q at a resonance (0 .. kMaxSvfRes).
constexpr double q(FilterModel model, double r) noexcept {
    switch (model) {
    case FilterModel::lp24:
    case FilterModel::hp24:
    case FilterModel::peak:
        return 0.707 + 9.5 * r * r;
    case FilterModel::bp12:
        return 0.85 + 14.0 * r * r;
    case FilterModel::bp24:
        return 0.6 + 9.5 * r * r;
    case FilterModel::notch:
        return 0.8 + 10.0 * r * r;
    case FilterModel::allpass:
        return 0.5 + 9.5 * r * r;
    default:
        return 0.707 + 13.0 * r * r;
    }
}

// The shifter's shift for a cutoff: nothing at 1 kHz, exponential out to 1600 Hz either way (20 Hz and
// 19.7 kHz are both past the ends).
inline double shiftHz(double cutoffHz) noexcept HBA_NONBLOCKING {
    return std::clamp(std::log2(cutoffHz / kShiftCentreHz) / kShiftOctaves, -1.0, 1.0) * kShiftRangeHz;
}
// What resonance adds to the shift on each side of a stereo pair (Filter::process's stereoSign), in Hz.
constexpr double shiftSpreadHz(double r) noexcept { return 1.2 + 5.0 * r; }
constexpr double shiftFeedback(double r) noexcept { return r * 0.78; }

// The ladders' pole count, or 0 for any other model.
constexpr int ladderPoles(FilterModel model) noexcept {
    switch (model) {
    case FilterModel::ladder6:
        return 1;
    case FilterModel::ladder12:
        return 2;
    case FilterModel::ladder18:
        return 3;
    case FilterModel::ladder24:
        return 4;
    default:
        return 0;
    }
}

// VariSlopeFilter's mode for a Vari model: 0 low-pass, 1 high-pass, 2 band-pass.
constexpr int variMode(FilterModel model) noexcept {
    return model == FilterModel::variHp ? 1 : model == FilterModel::variBp ? 2 : 0;
}

} // namespace filter_law

// What does not depend on a filter's setting, only on the rate it runs at.
struct FilterRate {
    double sampleRate = 48000.0;
    HilbertCoefs hilbert{};

    static FilterRate make(double sampleRateHz) noexcept HBA_NONBLOCKING {
        FilterRate rate;
        const double sr = std::isfinite(sampleRateHz) ? std::max(sampleRateHz, 8000.0) : 48000.0;
        rate.sampleRate = sr;
        rate.hilbert = HilbertCoefs::make(sr);
        return rate;
    }
};

// A spec at a rate, as the numbers the processor and the response read. Keeps a pointer into the FilterRate
// it was set from, which must outlive it.
struct FilterCoefs {
    FilterModel model = FilterModel::thru;
    double sampleRate = 48000.0;
    const HilbertCoefs* hilbert = nullptr;

    SvfCoefs svf{};        // the clean models
    SvfMix mix{};          // peak, morph
    double g = 0.0;        // ladders, Sallen-Key: the pre-warped cutoff
    double feedback = 0.0; // ladders: resonance 0..1; Sallen-Key: k; combs: resonance 0..1; shifter: feedback
    double hz = 0.0;       // combs: the lowest tooth; shifter: the shift
    double spread = 0.0;   // shifter: what each side of a stereo pair adds to the shift
    double slope = 0.0;    // Vari
    bool postPole1Sat = true;
    VowelFilter::Coefs vowel{};
    StaggeredFilter5::Coefs stagger{};
    VariSlopeFilter::Coefs vari{};

    const FilterSpec& spec() const noexcept HBA_NONBLOCKING { return spec_; }

    void set(const FilterSpec&, const FilterRate&&) = delete;

    // Computes the coefficients for `spec` at `rate`, or nothing when both are what was set last.
    void set(const FilterSpec& spec, const FilterRate& rate) noexcept HBA_NONBLOCKING {
        if (hilbert == &rate.hilbert && sampleRate == rate.sampleRate && spec == spec_)
            return;
        spec_ = spec;
        model = spec.model;
        sampleRate = rate.sampleRate;
        hilbert = &rate.hilbert;

        const double fc = filter_law::cutoff(spec.cutoffHz, sampleRate);
        const double r = std::clamp(spec.res, 0.0, filter_law::kMaxSvfRes);
        switch (spec.model) {
        case FilterModel::lp12:
        case FilterModel::lp24:
        case FilterModel::hp12:
        case FilterModel::hp24:
        case FilterModel::bp12:
        case FilterModel::bp24:
        case FilterModel::notch:
        case FilterModel::allpass:
            svf = SvfCoefs::make(fc, filter_law::q(spec.model, r), sampleRate);
            break;
        case FilterModel::peak:
            svf = SvfCoefs::make(fc, filter_law::q(spec.model, r), sampleRate);
            mix = SvfMix::peak(svf.k);
            break;
        case FilterModel::morph:
            svf = SvfCoefs::make(fc, filter_law::q(spec.model, r), sampleRate);
            mix = SvfMix::morph(spec.shape, svf.k);
            break;
        case FilterModel::ladder6:
        case FilterModel::ladder12:
        case FilterModel::ladder18:
        case FilterModel::ladder24:
            g = SvfCoefs::prewarp(fc, sampleRate);
            feedback = spec.res;
            postPole1Sat = spec.postPole1Sat;
            break;
        case FilterModel::ms20:
            g = SvfCoefs::prewarp(fc, sampleRate);
            feedback = filter_law::kMs20Feedback * std::clamp(spec.res, 0.0, 1.0);
            break;
        case FilterModel::variLp:
        case FilterModel::variHp:
        case FilterModel::variBp:
            vari = VariSlopeFilter::Coefs::make(fc, spec.res, sampleRate, filter_law::variMode(spec.model));
            slope = spec.shape;
            break;
        case FilterModel::vowel:
            vowel = VowelFilter::Coefs::make(fc, spec.res, sampleRate);
            break;
        case FilterModel::stagger5:
            stagger = StaggeredFilter5::Coefs::make(fc, spec.res, sampleRate);
            break;
        case FilterModel::combPos:
        case FilterModel::combNeg:
            hz = fc;
            feedback = spec.res;
            break;
        case FilterModel::freqShift:
            hz = filter_law::shiftHz(fc);
            spread = filter_law::shiftSpreadHz(r);
            feedback = filter_law::shiftFeedback(r);
            break;
        case FilterModel::thru:
            break;
        }
    }

  private:
    FilterSpec spec_{};
};

// One channel of any model. Each model keeps its own state, so changing model mid-note starts the new one
// from where it last stopped (silence, after a reset) and never from another circuit's numbers.
class Filter {
  public:
    // Sizes what depends on the rate (the comb's delay line). Allocates: off the audio thread.
    void prepare(double sampleRate) { comb_.prepare(sampleRate); }

    // `seed` starts the ladders' noise floor: give two channels different seeds and they decorrelate.
    void reset(std::uint32_t seed = 0x23456789u) noexcept HBA_NONBLOCKING {
        svf_.reset();
        ladder_.reset(seed);
        korg_.reset();
        stagger5_.reset();
        vowel_.reset();
        comb_.reset();
        freqShift_.reset();
        variSlope_.reset();
    }

    // One sample. `stereoSign` is this channel's side of a stereo pair (-1 left, +1 right, 0 mono): the
    // shifter moves each side a few Hz apart; no other model reads it.
    double process(const FilterCoefs& c, double x, double stereoSign = 0.0) noexcept HBA_NONBLOCKING {
        switch (c.model) {
        case FilterModel::lp12:
            return svf_.s1.lowpass(c.svf, x);
        case FilterModel::lp24:
            return svf_.lowpass(c.svf, x, filter_law::kStageCeiling);
        case FilterModel::hp12:
            return svf_.s1.highpass(c.svf, x);
        case FilterModel::hp24:
            return svf_.highpass(c.svf, x, filter_law::kStageCeiling);
        case FilterModel::bp12:
            return svf_.s1.bandpass(c.svf, x);
        case FilterModel::bp24:
            return svf_.bandpass(c.svf, x, filter_law::kStageCeiling);
        case FilterModel::notch:
            return svf_.s1.notch(c.svf, x);
        case FilterModel::allpass:
            return svf_.s1.allpass(c.svf, x);
        case FilterModel::peak:
        case FilterModel::morph:
            return svf_.s1.mixed(c.svf, x, c.mix);
        case FilterModel::ladder6:
            return ladder_.process(x, c.g, c.feedback, 1, c.postPole1Sat);
        case FilterModel::ladder12:
            return ladder_.process(x, c.g, c.feedback, 2, c.postPole1Sat);
        case FilterModel::ladder18:
            return ladder_.process(x, c.g, c.feedback, 3, c.postPole1Sat);
        case FilterModel::ladder24:
            return ladder_.process(x, c.g, c.feedback, 4, c.postPole1Sat);
        case FilterModel::ms20:
            return korg_.process(x, c.g, c.feedback, 1.0);
        case FilterModel::variLp:
            return variSlope_.process(x, c.vari, c.slope, 0);
        case FilterModel::variHp:
            return variSlope_.process(x, c.vari, c.slope, 1);
        case FilterModel::variBp:
            return variSlope_.process(x, c.vari, c.slope, 2);
        case FilterModel::vowel:
            return vowel_.process(x, c.vowel);
        case FilterModel::stagger5:
            return stagger5_.process(x, c.stagger);
        case FilterModel::combPos:
            return comb_.process(x, c.hz, c.feedback, false);
        case FilterModel::combNeg:
            return comb_.process(x, c.hz, c.feedback, true);
        case FilterModel::freqShift: {
            const double shiftHz = c.hz + stereoSign * c.spread;
            return freqShift_.process(x, shiftHz, c.feedback, *c.hilbert, 1.0);
        }
        case FilterModel::thru:
            break;
        }
        return x;
    }

    const FeedbackComb& comb() const noexcept HBA_NONBLOCKING { return comb_; }

  private:
    SvfCascade24 svf_{};
    TptPostPole1Ladder ladder_{};
    TptKorg35 korg_{};
    StaggeredFilter5 stagger5_{};
    VowelFilter vowel_{};
    FeedbackComb comb_{};
    FreqShifterVoice freqShift_{};
    VariSlopeFilter variSlope_{};
};

// A filter's impulse response as it plays (count samples at `sampleRate`, unit impulse in), measured: two
// filters hear opposite impulses at a low level and the difference is kept, so whatever a model adds of its own
// (the ladders' noise floor, even-order colour) cancels and what is left is its linear part. For pictures and
// tests; filter_response.h has the same thing in closed form. Allocates: not for the audio thread.
template <class Sample>
void measureFilterImpulse(const FilterSpec& spec, double sampleRate, Sample* response, int count, double level = 0.02) {
    if (response == nullptr || count <= 0)
        return;
    Filter up, down;
    up.prepare(sampleRate);
    down.prepare(sampleRate);
    up.reset(1u);
    down.reset(1u);
    const FilterRate rate = FilterRate::make(sampleRate);
    FilterCoefs coefs;
    coefs.set(spec, rate);
    for (int i = 0; i < count; ++i) {
        const double x = i == 0 ? level : 0.0;
        response[i] = static_cast<Sample>((up.process(coefs, x) - down.process(coefs, -x)) / (2.0 * level));
    }
}

} // namespace hba::dsp
