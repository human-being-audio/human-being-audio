// SPDX-License-Identifier: GPL-3.0-or-later
// What a picture of a filter draws, against the response itself read far more finely.
#include <hba/dsp/dual_response.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/picture_grid.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace hba::dsp::dual;
using Catch::Matchers::WithinAbs;
using hba::dsp::kPicturePoints;
using hba::dsp::pictureStep;

namespace {

constexpr double kLow = 20.0, kHigh = 20000.0;

// The highest and the lowest the response stands within half a tooth's spacing of hz, and where it is highest.
struct Tooth {
    double hz = 0.0, crest = -1000.0, trough = 1000.0;
};
template <class Response> Tooth toothAt(const Response& db, double hz, double spacing) {
    Tooth tooth;
    for (const double width : {spacing, spacing / 100.0}) {
        const double middle = width == spacing ? hz : tooth.hz;
        for (int i = 0; i <= 400; ++i) {
            const double at = middle + width * (i / 400.0 - 0.5), read = db(at);
            tooth.trough = std::min(tooth.trough, read);
            if (read > tooth.crest)
                tooth.hz = at, tooth.crest = read;
        }
    }
    return tooth;
}

// Where the teeth stand closer than two points, any few points of the picture reach their crests and their troughs.
template <class Response>
void checkCloseTeeth(const std::vector<double>& picture, const Response& db, double spacing, double rate) {
    const double step = pictureStep(kLow, kHigh);
    for (int i = 4; i + 4 < kPicturePoints; i += 9) {
        const double hz = kLow * std::pow(step, i);
        if (spacing > 1.9 * hz * (step - 1.0) || hz > 0.4 * rate)
            continue;
        const auto [low, high] = std::minmax_element(picture.begin() + i - 4, picture.begin() + i + 5);
        const auto tooth = toothAt(db, hz, spacing);
        CAPTURE(hz, tooth.crest, tooth.trough);
        CHECK(*high > tooth.crest - 0.3);
        CHECK(*low < tooth.trough + 0.3);
    }
}

// The height a picture shows at hz: the highest of the points around it.
double drawnAt(const std::vector<double>& picture, double hz) {
    const auto i = std::lround(std::log(hz / kLow) / std::log(pictureStep(kLow, kHigh)));
    double highest = -1000.0;
    for (auto at = std::max(0L, i - 1); at <= std::min<long>(kPicturePoints - 1, i + 1); ++at)
        highest = std::max(highest, picture[static_cast<std::size_t>(at)]);
    return highest;
}

} // namespace

TEST_CASE("A picture of a comb draws every tooth it has room for at its height", "[dsp][filter]") {
    const auto model = GENERATE(FilterModel::combPos, FilterModel::combNeg);
    const double cutoff = GENERATE(80.0, 640.0, 2400.0);
    const double resonance = GENERATE(0.3, 1.0);
    const double shape = GENERATE(0.0, 0.35, 1.0);
    const double rate = GENERATE(44100.0, 48000.0, 192000.0);
    CAPTURE(static_cast<int>(model), cutoff, resonance, shape, rate);
    const FilterSpec comb{model, cutoff, resonance, shape};
    const FilterSpec lowpass{FilterModel::sineLp24, 6000.0, 0.2, 0.35};
    const auto routing = FilterRouting::series;
    const double step = pictureStep(kLow, kHigh);

    std::vector<double> alone, both;
    for (int i = 0; i < kPicturePoints; ++i) {
        const double hz = kLow * std::pow(step, i);
        alone.push_back(pictureDb(comb, hz, step, rate));
        both.push_back(dualPictureDb(lowpass, comb, routing, 0.0, hz, step, rate));
    }
    const double spacing = rate / combDelaySamples(cutoff, rate);
    int teeth = 0;
    for (double hz = spacing * (model == FilterModel::combNeg ? 0.5 : 1.0); hz < 0.9 * kHigh; hz += spacing) {
        if (hz < 1.1 * kLow || spacing < 2.0 * hz * (step - 1.0))
            continue;
        const auto tooth = toothAt([&](double f) { return filterMagnitudeDb(comb, f, rate); }, hz, spacing);
        CAPTURE(hz, tooth.hz);
        CHECK_THAT(drawnAt(alone, tooth.hz), WithinAbs(tooth.crest, 0.1));
        CHECK(drawnAt(both, tooth.hz) > dualFilterMagnitudeDb(lowpass, comb, routing, 0.0, tooth.hz, rate) - 0.1);
        ++teeth;
    }
    CHECK(teeth >= 7);
    checkCloseTeeth(alone, [&](double f) { return filterMagnitudeDb(comb, f, rate); }, spacing, rate);
}

TEST_CASE("A picture of the studio's own comb draws every tooth it has room for at its height", "[dsp][filter]") {
    const auto model = GENERATE(hba::dsp::FilterModel::combPos, hba::dsp::FilterModel::combNeg);
    const double cutoff = GENERATE(80.0, 640.0, 2400.0);
    const double resonance = GENERATE(0.0, 0.5, 1.0);
    const double rate = GENERATE(44100.0, 48000.0, 192000.0);
    CAPTURE(static_cast<int>(model), cutoff, resonance, rate);
    const auto filterRate = hba::dsp::FilterRate::make(rate);
    hba::dsp::FilterCoefs coefs;
    coefs.set({model, cutoff, resonance, 0.0}, filterRate);
    const hba::dsp::FilterResponse comb(coefs);
    const double step = pictureStep(kLow, kHigh);
    std::vector<double> picture;
    for (int i = 0; i < kPicturePoints; ++i)
        picture.push_back(comb.db(comb.pictureRead(kLow * std::pow(step, i), step).hz));

    // Comb-'s lowest tooth is at the cutoff and the others at its odd multiples.
    const double spacing = cutoff * (model == hba::dsp::FilterModel::combNeg ? 2.0 : 1.0);
    int teeth = 0;
    for (double hz = cutoff; hz < 0.9 * kHigh; hz += spacing) {
        if (spacing < 2.0 * hz * (step - 1.0))
            continue;
        const auto tooth = toothAt([&](double f) { return comb.db(f); }, hz, spacing);
        CAPTURE(hz, tooth.hz);
        CHECK_THAT(drawnAt(picture, tooth.hz), WithinAbs(tooth.crest, 0.1));
        ++teeth;
    }
    CHECK(teeth >= 4);
    checkCloseTeeth(picture, [&](double f) { return comb.db(f); }, spacing, rate);
}

TEST_CASE("A picture reads every other model at the frequency it asks for", "[dsp][filter]") {
    const auto filterRate = hba::dsp::FilterRate::make(48000.0);
    for (const auto& info : hba::dsp::kFilterInfo) {
        hba::dsp::FilterCoefs coefs;
        coefs.set({info.model, 900.0, 0.7, 0.3}, filterRate);
        if (info.model != hba::dsp::FilterModel::combPos && info.model != hba::dsp::FilterModel::combNeg)
            CHECK(hba::dsp::FilterResponse(coefs).pictureRead(1234.0, pictureStep(kLow, kHigh)).hz == 1234.0);
    }
    for (int m = 0; m < static_cast<int>(FilterModel::count); ++m) {
        const FilterSpec spec{static_cast<FilterModel>(m)};
        if (spec.model != FilterModel::combPos && spec.model != FilterModel::combNeg)
            CHECK(pictureRead(spec, 1234.0, pictureStep(kLow, kHigh), 48000.0).hz == 1234.0);
    }
}
