// SPDX-License-Identifier: GPL-3.0-or-later
// The shared filter primitive: its catalogue, that every model plays the response filter_response.h says it
// does (measured, at stated tolerances), that it stays bounded when pushed, and what it costs.
#include <hba/dsp/filter.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/random.h>

#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace hba::dsp;
using Catch::Matchers::WithinAbs;

namespace hba::dsp {

// Inside FilterResponse's loop scan: a quick reading and its doubt beside the exact values they stand for.
struct FilterResponseProbe {
    struct Reading {
        std::complex<double> quickOpen, open, quick, edge, tau;
        double openDoubt, edgeDoubt, tauDoubt;
    };

    static double loopFeedback(const FilterResponse& r) noexcept {
        return r.c_.model == FilterModel::stagger5 ? r.c_.stagger.fb : r.c_.vari.fb;
    }

    static Reading read(const FilterResponse& r, double hz) {
        const auto at = filter_response_detail::point(hz, r.c_.sampleRate);
        const auto open = r.quickOpenLoop(at);
        FilterResponse::LoopReading reading(r, loopFeedback(r), at);
        return {open.value,    r.openLoop(at), reading.quick(),     reading.edge(),
                reading.tau(), open.doubt,     reading.edgeDoubt(), reading.tauDoubt()};
    }

    // The scan read with exact values alone: what loopTau must be, decision for decision.
    static double exactLoopTau(const FilterResponse& r, const LoopGrid& grid) {
        using Complex = std::complex<double>;
        const double fb = loopFeedback(r);
        if (!(fb > 0.0) || r.selfOscillates())
            return 0.0;
        const auto loop = [&r, fb](double hz) {
            FilterResponse::LoopReading reading(r, fb, filter_response_detail::point(hz, r.c_.sampleRate));
            return reading.tau();
        };
        double tau = 0.0;
        Complex prev = loop(grid[0].hz);
        for (std::size_t i = 1; i < grid.size(); ++i) {
            const Complex now = loop(grid[i].hz);
            if ((prev.imag() < 0.0) != (now.imag() < 0.0) && (prev.real() < 0.0 || now.real() < 0.0)) {
                double below = grid[i - 1].hz, above = grid[i].hz;
                const bool belowNegative = prev.imag() < 0.0;
                for (int step = 0; step < 40; ++step) {
                    const double mid = 0.5 * (below + above);
                    ((loop(mid).imag() < 0.0) == belowNegative ? below : above) = mid;
                }
                const double crossing = 0.5 * (below + above);
                const double gain = -loop(crossing).real();
                if (gain > 0.0 && gain < 1.0) {
                    const double d = 1.0e-4 * crossing;
                    const Complex slope =
                        std::log(loop(crossing + d) / loop(crossing - d)) / (Complex{0.0, 1.0} * (2.0 * kTwoPi * d));
                    const double sigma = (-std::log(gain) / slope).real();
                    if (sigma < 0.0)
                        tau = std::max(tau, -1.0 / sigma);
                }
            }
            prev = now;
        }
        return tau;
    }
};

} // namespace hba::dsp

namespace {

template <class Rate>
concept CanSetFilterRate =
    requires(FilterCoefs coefs, FilterSpec spec, Rate&& rate) { coefs.set(spec, std::forward<Rate>(rate)); };

static_assert(CanSetFilterRate<FilterRate&> && CanSetFilterRate<const FilterRate&>);
static_assert(!CanSetFilterRate<FilterRate> && !CanSetFilterRate<const FilterRate>,
              "FilterCoefs borrows the rate. Keep a named FilterRate alive through processing.");

constexpr std::array<double, 3> kCutoffs{110.0, 1000.0, 6000.0};
constexpr std::array<double, 3> kResonances{0.0, 0.5, 0.8};

// The shapes a model is measured at: all of its travel where it has a shape, one value where it does not.
std::vector<double> shapesFor(FilterModel model) {
    if (filterInfo(model).shape.empty())
        return {0.5};
    return {0.0, 0.2, 0.5, 0.7, 1.0};
}

// What the truth test allows between a measured response and the closed form: 0.05 dB of gain (which also
// holds the phase to a third of a degree), over a floor at -94 dB where the measurement's own residue sits.
bool agrees(std::complex<double> measured, std::complex<double> exact) {
    return std::abs(measured - exact) <= 0.00577 * std::abs(exact) + 2.0e-5;
}

struct Worst {
    double db = 0.0, hz = 0.0, cutoff = 0.0, res = 0.0, shape = 0.0;
};

// How long a setting is listened to: long enough for the slowest thing it rings at to die away. 120 periods of
// the cutoff does for the circuits, longer the nearer a feedback loop is to its edge; a comb also has the DC
// blocker in its loop, which positive feedback slows.
double windowSeconds(const FilterSpec& spec, const FilterResponse& response) {
    if (filterInfo(spec.model).family == FilterFamily::comb)
        return 2.0;
    return std::clamp(120.0 / spec.cutoffHz / std::max(0.02, 1.0 - response.edge()), 0.1, 6.0);
}

// Measures one spec at one rate against its closed form at a spread of frequencies; returns the worst gain
// error in dB among the points above -60 dB, and counts the points that disagree. A setting that sings on its
// own has no response to measure: it is counted in `singing` and left to the test that listens for it.
int measure(const FilterSpec& spec, double sampleRate, Worst& worst, int* singing = nullptr) {
    const FilterRate rate = FilterRate::make(sampleRate);
    FilterCoefs coefs;
    coefs.set(spec, rate);
    const FilterResponse exactAt(coefs);
    if (exactAt.selfOscillates()) {
        if (singing != nullptr)
            ++*singing;
        return 0;
    }

    std::vector<double> impulse(static_cast<std::size_t>(windowSeconds(spec, exactAt) * sampleRate));
    measureFilterImpulse(spec, sampleRate, impulse.data(), static_cast<int>(impulse.size()), 0.002);

    std::vector<double> points{spec.cutoffHz};
    const double top = 0.45 * sampleRate;
    for (int i = 0; i < 10; ++i)
        points.push_back(30.0 * std::pow(top / 30.0, static_cast<double>(i) / 9.0));

    int failures = 0;
    for (const double hz : points) {
        const auto measured = probe::spectrumAt(impulse.data(), impulse.size(), hz, sampleRate);
        const auto exact = exactAt(hz);
        if (!agrees(measured, exact))
            ++failures;
        if (std::abs(exact) > 1.0e-3) {
            const double db = std::abs(probe::toDb(std::abs(measured)) - probe::toDb(std::abs(exact)));
            if (db > worst.db)
                worst = {db, hz, spec.cutoffHz, spec.res, spec.shape};
        }
    }
    return failures;
}

std::vector<FilterModel> modelsWithResponse() {
    std::vector<FilterModel> out;
    for (const FilterInfo& info : kFilterInfo)
        if (info.response)
            out.push_back(info.model);
    return out;
}

// The audio path, as an engine calls it: this compiles only if set() and process() are real-time safe.
double renderOne(Filter& filter, FilterCoefs& coefs, const FilterSpec& spec, const FilterRate& rate,
                 double x) noexcept HBA_NONBLOCKING {
    coefs.set(spec, rate);
    return filter.process(coefs, x, 1.0);
}

} // namespace

TEST_CASE("filter catalogue: every model is described once, in order, and found by name", "[dsp][filter]") {
    std::set<std::string> names;
    for (int i = 0; i < kFilterModelCount; ++i) {
        const auto model = static_cast<FilterModel>(i);
        const FilterInfo& info = filterInfo(model);
        CHECK(info.model == model);
        CHECK_FALSE(info.name.empty());
        CHECK(names.insert(std::string(info.name)).second);
        CHECK(filterModelNamed(info.name, FilterModel::thru) == model);
        CHECK(static_cast<std::size_t>(info.family) < kFilterFamilyNames.size());
    }
    CHECK(filterModelNamed("No such filter", FilterModel::lp24) == FilterModel::lp24);
    // A name a model had before still finds it, and no model has it now.
    for (const FormerFilterName& former : kFormerFilterNames) {
        INFO(former.name);
        CHECK(filterModelNamed(former.name, FilterModel::thru) == former.model);
        CHECK(names.count(std::string(former.name)) == 0);
    }
    // Families arrive together, so a menu can group them without sorting.
    for (int i = 1; i < kFilterModelCount; ++i)
        CHECK(static_cast<int>(kFilterInfo[static_cast<std::size_t>(i)].family) >=
              static_cast<int>(kFilterInfo[static_cast<std::size_t>(i - 1)].family));
}

TEST_CASE("filter truth: every model plays its closed-form response", "[dsp][filter][truth]") {
    for (const FilterModel model : modelsWithResponse()) {
        Worst worst;
        int failures = 0, settings = 0, singing = 0;
        for (const double cutoff : kCutoffs)
            for (const double res : kResonances)
                for (const double shape : shapesFor(model)) {
                    failures += measure({model, cutoff, res, shape}, 48000.0, worst, &singing);
                    ++settings;
                }
        // The formulas hold at any rate: the middle setting again at 44.1 and 96 kHz.
        for (const double rate : {44100.0, 96000.0})
            failures += measure({model, 1000.0, 0.5, 0.5}, rate, worst, &singing);
        INFO(filterInfo(model).name << ": worst " << worst.db << " dB at " << worst.hz << " Hz (cutoff " << worst.cutoff
                                    << ", res " << worst.res << ", shape " << worst.shape << "), " << settings
                                    << " settings, " << singing << " singing");
        CHECK(failures == 0);
        CHECK(worst.db < 0.05);
        // Only steep Vari settings at high resonance sing in this grid; everything else is measured.
        CHECK(singing <= (filterInfo(model).family == FilterFamily::slope ? settings / 4 : 0));
    }
}

// The pitch of a record's last stretch, from its rising zero crossings.
double pitchOf(const std::vector<double>& y, std::size_t from, double sampleRate) {
    double first = -1.0, last = -1.0;
    int crossings = 0;
    for (std::size_t i = std::max<std::size_t>(from, 1u); i < y.size(); ++i)
        if (y[i - 1] < 0.0 && y[i] >= 0.0) {
            const double at = static_cast<double>(i - 1) + y[i - 1] / (y[i - 1] - y[i]);
            if (first < 0.0)
                first = at;
            last = at;
            ++crossings;
        }
    return crossings > 1 ? sampleRate * static_cast<double>(crossings - 1) / (last - first) : 0.0;
}

TEST_CASE("filter truth: a setting drawn as singing sings, on the pitch drawn", "[dsp][filter][truth]") {
    const double sampleRate = 48000.0;
    const FilterRate rate = FilterRate::make(sampleRate);
    const std::array<FilterSpec, 6> specs{{
        {FilterModel::ladder24, 440.0, 1.0},
        {FilterModel::ladder24, 2500.0, 0.95},
        {FilterModel::ms20, 440.0, 1.0},
        {FilterModel::variLp, 300.0, 1.0, 1.0},
        {FilterModel::variLp, 1500.0, 0.9, 0.8},
        {FilterModel::variHp, 800.0, 1.0, 1.0},
    }};
    for (const FilterSpec& spec : specs) {
        FilterCoefs coefs;
        coefs.set(spec, rate);
        const FilterResponse response(coefs);
        INFO(filterInfo(spec.model).name << " at " << spec.cutoffHz << " Hz, res " << spec.res);
        REQUIRE(response.selfOscillates());
        // The picture is a thin peak there, far above everything an octave away.
        CHECK(response.db(response.singsAtHz()) > response.db(0.5 * response.singsAtHz()) + 40.0);

        Filter filter;
        filter.prepare(sampleRate);
        filter.reset(5u);
        std::vector<double> y(static_cast<std::size_t>(2.0 * sampleRate));
        for (std::size_t i = 0; i < y.size(); ++i)
            y[i] = filter.process(coefs, i == 0 ? 0.25 : 0.0);
        const std::size_t late = y.size() * 3u / 4u;
        double peak = 0.0;
        for (std::size_t i = late; i < y.size(); ++i)
            peak = std::max(peak, std::abs(y[i]));
        CHECK(peak > 0.05);
        // Within 4%: two thirds of a semitone. The limiters inside the stages bend the pitch that much.
        const double pitch = pitchOf(y, late, sampleRate);
        CHECK(std::abs(pitch / response.singsAtHz() - 1.0) < 0.04);
    }
}

TEST_CASE("filter truth: a setting drawn as stable dies away", "[dsp][filter][truth]") {
    // The other side of the edge: every setting of every model that is not drawn as singing is silent a few
    // seconds after a click.
    const double sampleRate = 48000.0;
    const FilterRate rate = FilterRate::make(sampleRate);
    for (const FilterModel model : modelsWithResponse())
        for (const double res : {0.6, 0.85, 1.0})
            for (const double shape : shapesFor(model)) {
                const FilterSpec spec{model, 700.0, res, shape};
                FilterCoefs coefs;
                coefs.set(spec, rate);
                if (FilterResponse(coefs).selfOscillates())
                    continue;
                std::vector<double> impulse(static_cast<std::size_t>(4.0 * sampleRate));
                measureFilterImpulse(spec, sampleRate, impulse.data(), static_cast<int>(impulse.size()), 0.002);
                double tail = 0.0;
                for (std::size_t i = impulse.size() * 7u / 8u; i < impulse.size(); ++i)
                    tail = std::max(tail, std::abs(impulse[i]));
                INFO(filterInfo(model).name << " res " << res << " shape " << shape);
                CHECK(tail < 1.0e-4);
            }
}

TEST_CASE("filter truth: both ladder saturations share one small-signal response", "[dsp][filter][truth]") {
    for (const bool postPole1Sat : {true, false}) {
        Worst worst;
        FilterSpec spec{FilterModel::ladder24, 800.0, 0.7};
        spec.postPole1Sat = postPole1Sat;
        CHECK(measure(spec, 48000.0, worst) == 0);
    }
}

TEST_CASE("filter truth: the sine bench agrees with the closed form", "[dsp][filter][truth]") {
    // The studio's other bench (hba::dsp::probe::responseAt: a sine, settled, measured over whole cycles), on
    // one model of each kind. The pair of filters cancels the ladder's noise floor as the impulse test does.
    const double sampleRate = 48000.0;
    const FilterRate rate = FilterRate::make(sampleRate);
    const std::array<FilterSpec, 7> specs{{
        {FilterModel::lp24, 700.0, 0.6},
        {FilterModel::morph, 1200.0, 0.7, 0.25},
        {FilterModel::ladder18, 500.0, 0.75},
        {FilterModel::ms20, 900.0, 0.7},
        {FilterModel::variHp, 1500.0, 0.6, 0.8},
        {FilterModel::stagger5, 800.0, 0.7},
        {FilterModel::combNeg, 440.0, 0.6},
    }};
    for (const FilterSpec& spec : specs) {
        FilterCoefs coefs;
        coefs.set(spec, rate);
        for (const double hz : {spec.cutoffHz * 0.5, spec.cutoffHz, spec.cutoffHz * 2.7}) {
            Filter up, down;
            up.prepare(sampleRate);
            down.prepare(sampleRate);
            up.reset(1u);
            down.reset(1u);
            constexpr double kLevel = 0.002;
            const auto measured = probe::responseAt(
                [&](double x) {
                    return (up.process(coefs, kLevel * x) - down.process(coefs, -kLevel * x)) / (2.0 * kLevel);
                },
                hz, sampleRate);
            INFO(filterInfo(spec.model).name << " at " << hz << " Hz");
            CHECK_THAT(probe::toDb(std::abs(measured)), WithinAbs(filterGainDb(coefs, hz), 0.05));
        }
    }
}

TEST_CASE("filter response: a loop's quick readings stay well inside their doubts", "[dsp][filter]") {
    // Each sign the scan takes from a quick reading is the exact value's because the doubt bounds how far the two
    // can lie apart. Measured, they lie under 2% of it; an eighth leaves the bound room to be wrong by 8 before
    // a decision could move.
    XorShift32 random(459u);
    double worst = 0.0;
    int read = 0;
    for (const FilterModel model :
         {FilterModel::variLp, FilterModel::variHp, FilterModel::variBp, FilterModel::stagger5})
        for (const double sampleRate : {44100.0, 192000.0, 768000.0}) {
            const FilterRate rate = FilterRate::make(sampleRate);
            for (int setting = 0; setting < 60; ++setting) {
                const FilterSpec spec{model, 20.0 * std::pow(1000.0, random.nextUnit()),
                                      setting % 5 == 0 ? 1.0 : random.nextUnit(),
                                      setting % 7 == 0 ? std::round(3.0 * random.nextUnit()) / 3.0 : random.nextUnit()};
                FilterCoefs coefs;
                coefs.set(spec, rate);
                const FilterResponse response(coefs);
                for (int i = 0; i < 24; ++i) {
                    const double hz = 10.0 * std::pow(0.4999 * sampleRate / 10.0, random.nextUnit());
                    const auto r = FilterResponseProbe::read(response, hz);
                    INFO(filterInfo(model).name << " at " << sampleRate << ": " << spec.cutoffHz << " Hz, res "
                                                << spec.res << ", shape " << spec.shape << ", read at " << hz << " Hz");
                    REQUIRE(std::abs(r.quickOpen - r.open) <= r.openDoubt / 8.0);
                    REQUIRE(std::abs(r.quick - r.edge) <= r.edgeDoubt / 8.0);
                    // A loop that sings is drawn with its feedback under the edge, so its L is no longer its E.
                    if (!response.selfOscillates() && std::isfinite(r.tauDoubt))
                        REQUIRE(std::abs(r.quick - r.tau) <= r.tauDoubt / 8.0);
                    worst = std::max(worst, std::abs(r.quick - r.edge) / r.edgeDoubt);
                    ++read;
                }
            }
        }
    CHECK(read == 4 * 3 * 60 * 24);
    CHECK(worst < 0.125);
}

TEST_CASE("filter response: a loop's decay is the exact scan's, decision for decision", "[dsp][filter]") {
    XorShift32 random(4590u);
    int rings = 0;
    for (const FilterModel model :
         {FilterModel::variLp, FilterModel::variHp, FilterModel::variBp, FilterModel::stagger5})
        for (const double sampleRate : {48000.0, 384000.0}) {
            const FilterRate rate = FilterRate::make(sampleRate);
            const LoopGrid grid(rate.sampleRate);
            for (int setting = 0; setting < 40; ++setting) {
                const FilterSpec spec{model, 20.0 * std::pow(1000.0, random.nextUnit()), random.nextUnit(),
                                      random.nextUnit()};
                FilterCoefs coefs;
                coefs.set(spec, rate);
                const FilterResponse response(coefs, grid);
                INFO(filterInfo(model).name << " at " << sampleRate << ": " << spec.cutoffHz << " Hz, res " << spec.res
                                            << ", shape " << spec.shape);
                CHECK(response.loopTau() == FilterResponseProbe::exactLoopTau(response, grid));
                if (response.loopTau() > 0.0)
                    ++rings;
            }
        }
    CHECK(rings > 100);
}

TEST_CASE("filter response: a loop read on a shared grid is the loop read on its own", "[dsp][filter]") {
    const FilterRate rate = FilterRate::make(96000.0);
    const LoopGrid grid(rate.sampleRate), elsewhere(44100.0);
    for (const FilterModel model : modelsWithResponse())
        for (const double res : {0.0, 0.5, 0.9, 1.0})
            for (const double shape : shapesFor(model)) {
                FilterCoefs coefs;
                coefs.set({model, 900.0, res, shape}, rate);
                const FilterResponse own(coefs), shared(coefs, grid), wrongRate(coefs, elsewhere);
                INFO(filterInfo(model).name << " res " << res << " shape " << shape);
                for (const FilterResponse* other : {&shared, &wrongRate}) {
                    CHECK(other->edge() == own.edge());
                    CHECK(other->selfOscillates() == own.selfOscillates());
                    CHECK(other->singsAtHz() == own.singsAtHz());
                    CHECK(other->loopTau() == own.loopTau());
                    CHECK((*other)(own.selfOscillates() ? own.singsAtHz() : 900.0) ==
                          own(own.selfOscillates() ? own.singsAtHz() : 900.0));
                }
            }
}

TEST_CASE("filter voicing: the morph keeps its peak, and its ends are the low-pass and the high-pass",
          "[dsp][filter]") {
    const FilterRate rate = FilterRate::make(48000.0);
    FilterCoefs morph, reference;
    for (const double res : {0.0, 0.5, 0.9}) {
        const double q = filter_law::q(FilterModel::morph, res);
        for (double position = 0.0; position <= 1.0; position += 0.125) {
            morph.set({FilterModel::morph, 1000.0, res, position}, rate);
            CHECK_THAT(std::abs(filterResponse(morph, 1000.0)), WithinAbs(q, 1.0e-9 * q));
        }
        for (const double hz : {100.0, 1000.0, 9000.0}) {
            morph.set({FilterModel::morph, 1000.0, res, 0.0}, rate);
            reference.set({FilterModel::lp12, 1000.0, res}, rate);
            CHECK(std::abs(filterResponse(morph, hz) - filterResponse(reference, hz)) < 1.0e-12);
            morph.set({FilterModel::morph, 1000.0, res, 1.0}, rate);
            reference.set({FilterModel::hp12, 1000.0, res}, rate);
            CHECK(std::abs(filterResponse(morph, hz) - filterResponse(reference, hz)) < 1.0e-9);
        }
    }
}

TEST_CASE("filter voicing: landmarks of the catalogue", "[dsp][filter]") {
    const FilterRate rate = FilterRate::make(48000.0);
    FilterCoefs c;
    // Butterworth at no resonance: -3 dB at the cutoff, 12 dB/oct beyond.
    c.set({FilterModel::lp12, 1000.0, 0.0}, rate);
    CHECK_THAT(filterGainDb(c, 1000.0), WithinAbs(-3.01, 0.02));
    c.set({FilterModel::lp24, 1000.0, 0.0}, rate);
    CHECK_THAT(filterGainDb(c, 1000.0), WithinAbs(-6.02, 0.04));
    // The band-passes are unity at the centre, the notch silent there, the all-pass flat everywhere.
    c.set({FilterModel::bp12, 1000.0, 0.6}, rate);
    CHECK_THAT(filterGainDb(c, 1000.0), WithinAbs(0.0, 1.0e-6));
    c.set({FilterModel::bp24, 1000.0, 0.6}, rate);
    CHECK_THAT(filterGainDb(c, 1000.0), WithinAbs(0.0, 1.0e-6));
    c.set({FilterModel::notch, 1000.0, 0.3}, rate);
    CHECK(filterGainDb(c, 1000.0) < -120.0);
    c.set({FilterModel::allpass, 1000.0, 0.4}, rate);
    for (const double hz : {50.0, 1000.0, 15000.0})
        CHECK_THAT(filterGainDb(c, hz), WithinAbs(0.0, 1.0e-9));
    // The peak is unity either side and 2 Q at the cutoff.
    c.set({FilterModel::peak, 1000.0, 0.5}, rate);
    CHECK_THAT(std::abs(filterResponse(c, 1000.0)), WithinAbs(2.0 * filter_law::q(FilterModel::peak, 0.5), 1.0e-9));
    CHECK_THAT(filterGainDb(c, 20.0), WithinAbs(0.0, 0.01));
    // The ladders' slopes: an octave above a low cutoff each pole takes about 6 dB more.
    for (const auto model :
         {FilterModel::ladder6, FilterModel::ladder12, FilterModel::ladder18, FilterModel::ladder24}) {
        c.set({model, 100.0, 0.0}, rate);
        const double perOctave = filterGainDb(c, 1000.0) - filterGainDb(c, 2000.0);
        CHECK_THAT(perOctave, WithinAbs(6.0 * filter_law::ladderPoles(model), 0.2));
    }
    // A comb's lowest tooth sits on its tuning; Comb-'s next is three times up, Comb+'s twice.
    c.set({FilterModel::combPos, 440.0, 0.8}, rate);
    CHECK(filterGainDb(c, 440.0) > filterGainDb(c, 430.0));
    CHECK(filterGainDb(c, 440.0) > filterGainDb(c, 450.0));
    CHECK(filterGainDb(c, 880.0) > filterGainDb(c, 660.0) + 12.0);
    c.set({FilterModel::combNeg, 440.0, 0.8}, rate);
    CHECK(filterGainDb(c, 1320.0) > filterGainDb(c, 880.0) + 12.0);
    // The shifter stands still at 1 kHz and reaches 1600 Hz either way.
    CHECK(filter_law::shiftHz(1000.0) == 0.0);
    CHECK(filter_law::shiftHz(20.0) == -1600.0);
    CHECK(filter_law::shiftHz(19999.0) == 1600.0);
}

TEST_CASE("filter coefficients: unchanged settings are free, and a new rate is a new setting", "[dsp][filter]") {
    const FilterRate rate = FilterRate::make(48000.0);
    const FilterRate other = FilterRate::make(96000.0);
    FilterCoefs c;
    c.set({FilterModel::lp24, 1000.0, 0.5}, rate);
    const double g = c.svf.g;
    c.svf.g = -1.0; // a mark: setting the same spec again must not touch it
    c.set({FilterModel::lp24, 1000.0, 0.5}, rate);
    CHECK(c.svf.g == -1.0);
    c.set({FilterModel::lp24, 1000.5, 0.5}, rate);
    CHECK(c.svf.g > g);
    c.set({FilterModel::lp24, 1000.0, 0.5}, other);
    CHECK(c.svf.g < g);
    CHECK(c.sampleRate == 96000.0);
    CHECK(c.spec() == FilterSpec{FilterModel::lp24, 1000.0, 0.5});
}

TEST_CASE("filter robustness: every model stays finite and bounded when pushed", "[dsp][filter][engine]") {
    const double sampleRate = 48000.0;
    const FilterRate rate = FilterRate::make(sampleRate);
    for (int m = 0; m < kFilterModelCount; ++m) {
        const auto model = static_cast<FilterModel>(m);
        Filter filter;
        filter.prepare(sampleRate);
        filter.reset(7u);
        FilterCoefs coefs;
        XorShift32 rng(0x1234567u);
        double peak = 0.0;
        bool finite = true;
        // Hot noise (+12 dB over full scale) at full resonance while the cutoff and the shape sweep their whole
        // travel a few times a second: nothing here is gentle.
        for (int i = 0; i < 96000; ++i) {
            const double t = static_cast<double>(i) / sampleRate;
            const double cutoff = 20.0 * std::pow(1000.0, 0.5 + 0.5 * std::sin(kTwoPi * 3.1 * t));
            const double shape = 0.5 + 0.5 * std::sin(kTwoPi * 1.7 * t);
            const double y = renderOne(filter, coefs, {model, cutoff, 1.0, shape}, rate, 4.0 * rng.nextBipolar());
            finite = finite && std::isfinite(y);
            peak = std::max(peak, std::abs(y));
        }
        INFO(filterInfo(model).name << " peaked at " << peak);
        CHECK(finite);
        CHECK(peak < 64.0);
    }
}

TEST_CASE("filter robustness: the analog models sing on their own and stay bounded", "[dsp][filter][engine]") {
    const double sampleRate = 48000.0;
    const FilterRate rate = FilterRate::make(sampleRate);
    for (const auto model : {FilterModel::ladder24, FilterModel::ms20}) {
        Filter filter;
        filter.prepare(sampleRate);
        filter.reset(3u);
        FilterCoefs coefs;
        coefs.set({model, 440.0, 1.0}, rate);
        double late = 0.0, peak = 0.0;
        for (int i = 0; i < 96000; ++i) {
            // A click to start the Sallen-Key (the ladder starts itself from its noise floor).
            const double y = filter.process(coefs, i == 0 ? 0.1 : 0.0);
            peak = std::max(peak, std::abs(y));
            if (i > 72000)
                late = std::max(late, std::abs(y));
        }
        INFO(filterInfo(model).name);
        CHECK(late > 0.05);
        CHECK(peak < 4.0);
    }
}

TEST_CASE("filter state: a reset filter repeats itself, and thru is the signal", "[dsp][filter]") {
    const double sampleRate = 48000.0;
    const FilterRate rate = FilterRate::make(sampleRate);
    for (int m = 0; m < kFilterModelCount; ++m) {
        const auto model = static_cast<FilterModel>(m);
        Filter filter;
        filter.prepare(sampleRate);
        FilterCoefs coefs;
        coefs.set({model, 900.0, 0.7, 0.3}, rate);
        std::array<std::vector<double>, 2> runs;
        for (auto& run : runs) {
            filter.reset(11u);
            XorShift32 rng(99u);
            for (int i = 0; i < 4096; ++i)
                run.push_back(filter.process(coefs, 0.5 * rng.nextBipolar(), -1.0));
        }
        INFO(filterInfo(model).name);
        CHECK(runs[0] == runs[1]);
    }
    Filter filter;
    filter.prepare(sampleRate);
    FilterCoefs coefs;
    coefs.set({FilterModel::thru, 900.0, 0.7}, rate);
    CHECK(filter.process(coefs, 0.321) == 0.321);
}

// Prints the truth test's worst error for each model: run with "[.filter-report]".
TEST_CASE("filter truth: report", "[.filter-report]") {
    std::printf("%-10s  %-9s  %s\n", "model", "worst dB", "at");
    for (const FilterModel model : modelsWithResponse()) {
        Worst worst;
        int failures = 0, singing = 0;
        for (const double cutoff : kCutoffs)
            for (const double res : kResonances)
                for (const double shape : shapesFor(model))
                    failures += measure({model, cutoff, res, shape}, 48000.0, worst, &singing);
        for (const double rate : {44100.0, 96000.0})
            failures += measure({model, 1000.0, 0.5, 0.5}, rate, worst, &singing);
        std::printf("%-10s  %9.5f  %.0f Hz (cutoff %.0f, res %.1f, shape %.1f)  %d singing%s\n",
                    std::string(filterInfo(model).name).c_str(), worst.db, worst.hz, worst.cutoff, worst.res,
                    worst.shape, singing, failures == 0 ? "" : "  FAILED");
    }
}

// What a sample costs: run with "[!benchmark]". Each case is one second of mono audio at 48 kHz with the
// cutoff moving every sample (the coefficients are computed 48 000 times) or standing still (once).
TEST_CASE("filter cost", "[!benchmark]") {
    const double sampleRate = 48000.0;
    const FilterRate rate = FilterRate::make(sampleRate);
    std::vector<double> noise(48000);
    XorShift32 rng(5u);
    for (double& x : noise)
        x = 0.5 * rng.nextBipolar();
    for (const FilterInfo& info : kFilterInfo) {
        Filter filter;
        filter.prepare(sampleRate);
        const auto run = [&](bool moving) {
            filter.reset();
            FilterCoefs coefs;
            double sum = 0.0;
            for (std::size_t i = 0; i < noise.size(); ++i) {
                const double cutoff = moving ? 400.0 + 0.05 * static_cast<double>(i) : 1000.0;
                sum += renderOne(filter, coefs, {info.model, cutoff, 0.6, 0.4}, rate, noise[i]);
            }
            return sum;
        };
        BENCHMARK(std::string(info.name) + " moving") { return run(true); };
        BENCHMARK(std::string(info.name) + " still") { return run(false); };
    }
}
