// SPDX-License-Identifier: GPL-3.0-or-later
// The sample engines' pictures (hba/kit/sample_engine.h): their handles sit where the parameters and the engine's laws
// put them, Sift and the band leave what Spectral's laws say, and the inverse of a tap law finds the spacing that put
// the taps there.
#include <hba/dsp/grain_law.h>
#include <hba/dsp/spectral_law.h>
#include <hba/kit/sample_engine.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <limits>

namespace {

using hba::kit::Kind;
using hba::kit::ParamInfo;
namespace engines = hba::kit::engines;
namespace grid = hba::dsp::hit;

enum Id : int { size, spacing, taps, partials, shift, low, high, sift, count };

class FakeModel final : public hba::kit::Model {
  public:
    FakeModel() {
        info_[size] = {.key = "size", .name = "Size", .min = 2.0f, .max = 250.0f, .def = 40.0f, .skew = 0.0f};
        info_[spacing] = {.key = "spacing", .name = "Spacing", .min = 0.0f, .max = 1.0f};
        info_[taps] = {.key = "taps", .name = "Taps", .kind = Kind::choice, .max = 7.0f};
        info_[partials] = {.key = "partials", .name = "Partials", .min = 1.0f, .max = 128.0f, .def = 64.0f};
        info_[shift] = {.key = "shift", .name = "Shift", .min = -1000.0f, .max = 1000.0f};
        info_[low] = {.key = "low", .name = "Low", .min = 20.0f, .max = 20000.0f, .def = 20.0f, .skew = 0.0f};
        info_[high] = {.key = "high", .name = "High", .min = 20.0f, .max = 20000.0f, .def = 20000.0f, .skew = 0.0f};
        info_[sift] = {.key = "sift", .name = "Sift", .min = 0.0f, .max = 1.0f};
        for (int i = 0; i < count; ++i)
            values[static_cast<std::size_t>(i)] = info_[static_cast<std::size_t>(i)].def;
    }
    int paramCount() const override { return count; }
    const ParamInfo& param(int id) const override { return info_[static_cast<std::size_t>(id)]; }
    float get(int id) const override { return values[static_cast<std::size_t>(id)]; }
    void begin(int) override {}
    void set(int id, float real) override { values[static_cast<std::size_t>(id)] = real; }
    void end(int) override {}
    std::string format(int, float real) const override { return std::to_string(real); }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    std::array<float, count> values{};

  private:
    std::array<ParamInfo, count> info_{};
};

// A stand-in law: taps a quarter second apart at full spacing, whatever the size.
double quarterSecond(double s, double) { return 0.25 * s; }

} // namespace

TEST_CASE("Sift leaves each frame's bins as Spectral's law does, by how far under the frame's loudest they are",
          "[kit][engines]") {
    grid::Cells db{};
    for (int c = 0; c < grid::kColumns; ++c)
        for (int r = 0; r < grid::kRows; ++r)
            db[static_cast<std::size_t>(c * grid::kRows + r)] =
                -0.9f * static_cast<float>(r) - static_cast<float>(c % 3);
    grid::Cells kept{};
    engines::siftCells(db, nullptr, kept);
    CHECK(kept == db);
    for (const double sift : {0.0, 0.5, 0.95, 1.0}) {
        CAPTURE(sift);
        engines::siftCells(db, [sift](double under) { return hba::dsp::spectralSiftGain(under, sift); }, kept);
        int whole = 0, faded = 0, gone = 0;
        for (int c = 0; c < grid::kColumns; ++c)
            for (int r = 0; r < grid::kRows; ++r) {
                const auto i = static_cast<std::size_t>(c * grid::kRows + r);
                const double under = 0.9 * r; // under its column's loudest, row 0
                const double g = hba::dsp::spectralSiftGain(-under, sift);
                if (g <= 0.0) {
                    CHECK(kept[i] == grid::kFloorDb);
                    ++gone;
                } else {
                    CHECK(kept[i] == Catch::Approx(std::max(static_cast<double>(grid::kFloorDb),
                                                            static_cast<double>(db[i]) + 20.0 * std::log10(g)))
                                         .margin(1.0e-4));
                    ++(g >= 1.0 ? whole : faded);
                }
            }
        // Sift 0 keeps everything; past it, the knee fades the cells just under the threshold and drops the rest.
        CHECK(whole > 0);
        CHECK((sift > 0.0) == (gone > 0));
        CHECK((sift > 0.0) == (faded > 0));
    }
}

TEST_CASE("The band's shade is what Low and High leave by Spectral's law, at the frequencies the axis puts them",
          "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    const auto freq = hba::kit::hit::frequencyAxis();
    model.values[low] = 120.0f;
    model.values[high] = 8000.0f;
    engines::SpectralSetup spectral;
    spectral.low = low;
    spectral.high = high;
    spectral.sound = [] { return engines::Sound{.seconds = 1.0}; };
    spectral.bandGain = hba::dsp::spectralBandGain;
    engines::SpectralPicture picture(ctx, spectral);
    picture.refresh();
    const double edge = std::exp2(hba::dsp::kSpectralEdgeOctaves);
    for (const double hz : {40.0, 120.0, 120.0 * std::sqrt(edge), 120.0 * edge, 1000.0, 8000.0 / std::sqrt(edge),
                            8000.0 / edge, 8000.0, 15000.0}) {
        CAPTURE(hz);
        const double shade = 1.0 - hba::dsp::spectralBandGain(hz, 120.0, 8000.0);
        CHECK(picture.shadeAt(freq.unit(static_cast<float>(hz))) == Catch::Approx(shade).margin(1.0e-3));
    }
    // Halfway up each edge, half the shade; a sixth of an octave inside, none.
    CHECK(picture.shadeAt(freq.unit(static_cast<float>(120.0 * std::sqrt(edge)))) == Catch::Approx(0.5).margin(1.0e-3));
    CHECK(picture.shadeAt(freq.unit(static_cast<float>(8000.0 / std::sqrt(edge)))) ==
          Catch::Approx(0.5).margin(1.0e-3));
    // At Low's and High's ends the band is the whole spectrum.
    model.values[low] = 20.0f;
    model.values[high] = 20000.0f;
    CHECK(picture.shadeAt(0.0f) == 0.0f);
    CHECK(picture.shadeAt(1.0f) == 0.0f);
}

TEST_CASE("A tap law's inverse finds the spacing that put the taps there, held to the range", "[kit][engines]") {
    for (const double s : {0.0, 0.1, 0.37, 0.9, 1.0})
        CHECK(engines::spacingFor(quarterSecond, quarterSecond(s, 0.04), 0.04, 0.0, 1.0) == Catch::Approx(s));
    CHECK(engines::spacingFor(quarterSecond, -1.0, 0.04, 0.0, 1.0) == 0.0);
    CHECK(engines::spacingFor(quarterSecond, 10.0, 0.04, 0.0, 1.0) == 1.0);
    CHECK(engines::spacingFor({}, 0.1, 0.04, 0.0, 1.0) == 0.0);
}

TEST_CASE("A partial's loudest frame skips the frames it is silent in", "[kit][engines]") {
    const engines::Partial p{{0.0f, 200.0f, 210.0f, 0.0f}, {0.9f, 0.4f, 0.6f, 1.0f}};
    const auto peak = engines::loudest(p);
    CHECK(peak.frame == 2);
    CHECK(peak.hz == 210.0f);
    CHECK(engines::loudest(engines::Partial{}).frame == -1);
}

TEST_CASE("Size and Spacing measure from Start, to the scale of the sound", "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    model.values[size] = 100.0f;  // 0.1 s
    model.values[spacing] = 0.8f; // 0.2 s by the law
    engines::GranularSetup setup;
    setup.size = size;
    setup.spacing = spacing;
    setup.taps = taps;
    setup.sound = [] { return engines::Sound{.seconds = 2.0, .start = 0.25f, .end = 0.9f}; };
    setup.tapSeconds = quarterSecond;
    engines::GranularPicture picture(ctx, setup);
    picture.refresh();
    auto& g = picture.graph();
    CHECK(g.unitOf(0).x == Catch::Approx(0.25f + 0.1f / 2.0f));
    CHECK(g.unitOf(1).x == Catch::Approx(0.25f + 0.2f / 2.0f));
}

TEST_CASE("The taps read behind the head at the Granular engine's offsets and gains, none before Start",
          "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    model.values[spacing] = 0.8f;
    engines::GranularSetup setup;
    setup.size = size;
    setup.spacing = spacing;
    setup.taps = taps;
    setup.sound = [] { return engines::Sound{.seconds = 2.0, .start = 0.25f, .end = 0.9f}; };
    setup.tapSeconds = [](double s, double) { return hba::dsp::grainTapOffset(1, s, 1.0); };
    setup.tapGain = hba::dsp::grainTapGain;
    engines::GranularPicture picture(ctx, setup);
    picture.refresh();
    const auto behind = [](int k, double s) { return hba::dsp::grainTapOffset(k, s, 1.0) / 2.0; };
    for (const int n : {1, 2, 4, 8}) {
        CAPTURE(n);
        model.values[taps] = static_cast<float>(n - 1);
        const auto reads = picture.tapReads(true);
        const double head = std::min(0.9, 0.25 + behind(n - 1, 0.8));
        int expected = 0;
        while (expected < n && head - behind(expected, 0.8) >= 0.25 - 1.0e-9)
            ++expected;
        REQUIRE(static_cast<int>(reads.size()) == expected);
        for (const auto& read : reads) {
            CHECK(read.at == Catch::Approx(head - behind(read.tap, 0.8)));
            CHECK(read.level == Catch::Approx(hba::dsp::grainTapGain(read.tap)));
        }
        // The Spacing handle is on the head, as many spacings past Start as there are taps behind it.
        CHECK(picture.graph().unitOf(1).x == Catch::Approx(std::min(1.0, 0.25 + behind(1, 0.8) * std::max(1, n - 1))));
    }
    // Eight taps a quarter second apart cannot all begin before the head stops at End.
    model.values[spacing] = 1.0f;
    model.values[taps] = 7.0f;
    const auto reads = picture.tapReads(true);
    REQUIRE(reads.size() == 6);
    CHECK(reads.front().at == Catch::Approx(0.9));
    CHECK(reads.back().at == Catch::Approx(0.9 - behind(5, 1.0)));
}

TEST_CASE("Low and High sit at their frequencies; Shift on the strongest partial where it is loudest",
          "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    const auto freq = hba::kit::hit::frequencyAxis();
    model.values[low] = 120.0f;
    model.values[high] = 8000.0f;
    engines::SpectralSetup spectral;
    spectral.low = low;
    spectral.high = high;
    spectral.sift = sift;
    spectral.sound = [] { return engines::Sound{.seconds = 1.0}; };
    engines::SpectralPicture sp(ctx, spectral);
    sp.refresh();
    CHECK(sp.graph().unitOf(0).y == Catch::Approx(freq.unit(120.0f)));
    CHECK(sp.graph().unitOf(1).y == Catch::Approx(freq.unit(8000.0f)));
    model.values[low] = 20.0f; // under the picture's floor: on its edge, not off it
    CHECK(sp.graph().unitOf(0).y == 0.0f);

    model.values[shift] = 150.0f;
    engines::AdditiveSetup additive;
    additive.partials = partials;
    additive.shift = shift;
    additive.sound = [] { return engines::Sound{.seconds = 1.0}; };
    additive.model = [] {
        engines::PartialModel m;
        m.partials.push_back({{220.0f, 220.0f, 221.0f, 0.0f}, {0.5f, 1.0f, 0.7f, 0.0f}});
        return m;
    };
    engines::AdditivePicture ap(ctx, additive);
    ap.refresh();
    const auto at = ap.graph().unitOf(1);
    CHECK(at.x == Catch::Approx(1.5f / 4.0f));
    CHECK(at.y == Catch::Approx(freq.unit(220.0f + 150.0f)));
}

TEST_CASE("The frame sounding now is drawn beside the head at its bands' frequencies and levels, only while it sounds",
          "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    const auto freq = hba::kit::hit::frequencyAxis();
    float head = -1.0f;
    engines::SpectralSetup spectral;
    spectral.sound = [&head] { return engines::Sound{.seconds = 1.0, .head = head}; };
    spectral.live = [] {
        return engines::LiveSpectrum{{20.0f, 100.0f, 1000.0f, 20000.0f},
                                     {-120.0f, -90.0f, -45.0f, std::numeric_limits<float>::quiet_NaN()}};
    };
    engines::SpectralPicture picture(ctx, spectral);
    picture.refresh();
    CHECK(picture.liveBands().empty());
    head = 0.5f;
    picture.refresh();
    const auto bands = picture.liveBands();
    REQUIRE(bands.size() == 4);
    CHECK(bands[0].y == 0.0f); // under the picture's floor: on its edge
    CHECK(bands[1].y == Catch::Approx(freq.unit(100.0f)));
    CHECK(bands[2].y == Catch::Approx(freq.unit(1000.0f)));
    CHECK(bands[3].y == 1.0f);
    CHECK(bands[0].reach == 0.0f);
    CHECK(bands[1].reach == 0.0f);
    CHECK(bands[2].reach == Catch::Approx(0.5f));
    CHECK(bands[3].reach == 0.0f); // a level that is not a number draws as silence
}

TEST_CASE("Each picture's caption reads only the parameters it was given", "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    model.values[taps] = 2.0f;
    engines::GranularSetup bare; // a product without Size or Density
    bare.taps = taps;
    bare.sound = [] { return engines::Sound{.seconds = 1.0}; };
    engines::GranularPicture granular(ctx, bare);
    granular.refresh();
    CHECK(granular.caption() == "3 taps");
    bare.size = size;
    engines::GranularPicture sized(ctx, bare);
    sized.refresh();
    CHECK(sized.caption() == "Size " + model.format(size, 40.0f) + "  \xc2\xb7  3 taps");

    engines::AdditiveSetup additive;
    additive.partials = partials;
    additive.sound = [] { return engines::Sound{.seconds = 1.0}; };
    additive.model = [] {
        engines::PartialModel m;
        m.analysing = true;
        return m;
    };
    engines::AdditivePicture analysing(ctx, additive);
    analysing.refresh();
    CHECK(analysing.caption().empty()); // the picture says it is analysing instead

    engines::SpectralSetup spectral;
    spectral.sift = sift;
    spectral.sound = [] { return engines::Sound{.seconds = 1.0}; };
    engines::SpectralPicture sifted(ctx, spectral);
    sifted.refresh();
    CHECK(sifted.caption() == "sift " + model.format(sift, 0.0f));
}
