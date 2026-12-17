// SPDX-License-Identifier: GPL-3.0-or-later
// The sample engines' pictures (hba/kit/sample_engine.h): their handles sit where the parameters and the engine's laws
// put them, Sift and the band leave what Spectral's laws say, and the inverse of a tap law finds the spacing that put
// the taps there. A sound played backwards, a loop and a pitch are drawn as the engines play them.
#include <hba/dsp/grain_engine.h>
#include <hba/dsp/grain_law.h>
#include <hba/dsp/sample_view.h>
#include <hba/dsp/spectral_law.h>
#include <hba/kit/graph.h>
#include <hba/kit/sample_engine.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

namespace {

using hba::kit::Kind;
using hba::kit::ParamInfo;
namespace engines = hba::kit::engines;
namespace grid = hba::dsp::hit;

enum Id : int { size, spacing, taps, partials, shift, low, high, sift, taper, comb, formant, count };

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
        info_[taper] = {.key = "taper", .name = "Taper", .kind = Kind::choice, .max = 3.0f};
        info_[comb] = {.key = "comb", .name = "Comb", .min = 0.0f, .max = 1.0f};
        info_[formant] = {.key = "formant", .name = "Formant", .min = -24.0f, .max = 24.0f};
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

// A handle pressed where it is drawn and dragged to `to` (plot units), as the player drags it.
void dragHandle(hba::kit::Graph& g, std::size_t index, visage::Point to) {
    const auto from = g.unitOf(index);
    visage::MouseEvent e;
    e.button_id = visage::kMouseButtonLeft;
    e.button_state = visage::kMouseButtonLeft;
    e.window_position = e.position = {g.toX(from.x), g.toY(from.y)};
    g.mouseDown(e);
    e.window_position = e.position = {g.toX(to.x), g.toY(to.y)};
    g.mouseDrag(e);
    g.mouseUp(e);
}

// The grain law at a file played at the output's rate.
double grainSeconds(double sizeSeconds, double pitch) {
    return hba::dsp::grainLength(sizeSeconds * 1000.0, 48000.0, pitch, 48000.0) * pitch / 48000.0;
}

// A Granular voice as a product plays one: a mono file at the output's rate, its head moved on after every block.
struct Voice {
    std::vector<float> file;
    double rate = 48000.0;
    hba::dsp::SampleView view;
    hba::dsp::SampleHead head;
    std::unique_ptr<hba::dsp::GrainEngine> engine = std::make_unique<hba::dsp::GrainEngine>();
    hba::dsp::GrainEngine::Report report;
    double pitch = 1.0;

    Voice(std::vector<float> sound, double at, double step, double r) : file(std::move(sound)), rate(r) {
        view.channel = {file.data(), nullptr};
        view.channels = 1;
        view.frames = file.size();
        view.rate = rate;
        head = {at * static_cast<double>(file.size()), step};
        engine->prepare(rate);
        engine->start(view, head, rate, 1u);
    }
    // Plays `frames` at `pitch` and reads the engine's report.
    void play(const hba::dsp::GrainEngine::Params& params, double ratio, int frames) {
        pitch = ratio;
        std::vector<float> l(static_cast<std::size_t>(frames)), r(static_cast<std::size_t>(frames));
        engine->render(view, head, rate, pitch, params, l.data(), r.data(), frames);
        head.position += head.step * frames;
        engine->report(report);
    }
    double seconds() const { return static_cast<double>(file.size()) / rate; }
    // The report's grains as a product hands them to the picture: where each read next and what it has left from
    // there moved back one sample's read, to the sample its gain and age tell of.
    std::vector<engines::Grain> grains() const {
        std::vector<engines::Grain> out;
        const double read = (head.step < 0.0 ? -1.0 : 1.0) * pitch;
        for (int k = 0; k < report.count; ++k) {
            const auto& m = report.grains[static_cast<std::size_t>(k)];
            out.push_back({.at = static_cast<float>((m.position - read) / static_cast<double>(file.size())),
                           .seconds = static_cast<float>((m.span + read) / rate),
                           .level = m.level,
                           .age = m.age,
                           .taper = static_cast<int>(m.taper),
                           .tap = m.tap});
        }
        return out;
    }
};

std::vector<float> tone(std::size_t frames, double hz, double rate) {
    std::vector<float> out(frames);
    for (std::size_t n = 0; n < frames; ++n)
        out[n] = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(n) / rate));
    return out;
}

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

TEST_CASE("A sound played backwards measures Size and Spacing from its Start toward its End, its taps ahead of the "
          "head on the file",
          "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    model.values[size] = 100.0f;  // 0.1 s
    model.values[spacing] = 0.8f; // 0.2 s by the law
    model.values[taps] = 2.0f;    // three
    engines::GranularSetup setup;
    setup.size = size;
    setup.spacing = spacing;
    setup.taps = taps;
    // Played from .75 back to .1 of the sound as it lies.
    setup.sound = [] { return engines::Sound{.seconds = 2.0, .start = 0.75f, .end = 0.1f}; };
    setup.tapSeconds = quarterSecond;
    engines::GranularPicture picture(ctx, setup);
    picture.setBounds(0.0f, 0.0f, 800.0f, 300.0f);
    picture.refresh();
    auto& g = picture.graph();
    CHECK(g.unitOf(0).x == Catch::Approx(0.75f - 0.1f / 2.0f));
    CHECK(g.unitOf(1).x == Catch::Approx(0.75f - 2.0f * 0.2f / 2.0f));
    const auto reads = picture.tapReads(true);
    REQUIRE(reads.size() == 3);
    for (const auto& read : reads)
        CHECK(read.at == Catch::Approx(0.75 - 0.2 + 0.1 * read.tap));
    // A handle dragged leftward on the file lengthens what it measures.
    dragHandle(g, 0, {0.75f - 0.15f / 2.0f, 0.86f});
    CHECK(model.values[size] == Catch::Approx(150.0f).margin(0.5f));
}

TEST_CASE("Once the head is in a loop every tap reads, wrapped into the loop as the engine wraps it",
          "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    model.values[spacing] = 1.0f;
    model.values[taps] = 7.0f;
    engines::GranularSetup setup;
    setup.size = size;
    setup.spacing = spacing;
    setup.taps = taps;
    setup.tapSeconds = [](double s, double) { return hba::dsp::grainTapOffset(1, s, 1.0); };
    const double apart = hba::dsp::grainTapOffset(1, 1.0, 1.0) / 2.0;
    for (const bool backwards : {false, true}) {
        CAPTURE(backwards);
        // A short loop at the region's end: the head stops at End, inside it.
        const engines::Sound sound = backwards
                                         ? engines::Sound{.seconds = 2.0, .start = 0.75f, .end = 0.25f, .loop = 0.3f}
                                         : engines::Sound{.seconds = 2.0, .start = 0.25f, .end = 0.75f, .loop = 0.7f};
        setup.sound = [sound] { return sound; };
        engines::GranularPicture picture(ctx, setup);
        picture.refresh();
        const auto reads = picture.tapReads(true);
        REQUIRE(reads.size() == 8);
        hba::dsp::LoopSpan loop;
        loop.a = std::min(sound.loop, sound.end);
        loop.b = std::max(sound.loop, sound.end);
        loop.wrap = hba::dsp::LoopWrap::loop;
        const double dir = backwards ? -1.0 : 1.0;
        for (const auto& read : reads) {
            CAPTURE(read.tap);
            const double expected = hba::dsp::foldIntoLoop(loop, sound.end - dir * apart * read.tap);
            CHECK(read.at == Catch::Approx(expected).margin(1.0e-9));
            CHECK(read.at >= loop.a - 1.0e-9);
            CHECK(read.at <= loop.b + 1.0e-9);
        }
    }
}

TEST_CASE("A grain reads as much of the sound as the engine's law says at the sound's pitch, in the window its taper "
          "draws",
          "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    model.values[size] = 100.0f;
    engines::GranularSetup setup;
    setup.size = size;
    setup.taper = taper;
    setup.grainSeconds = grainSeconds;
    setup.window = [](int t, double x) {
        return hba::dsp::GrainWindows::exact(static_cast<hba::dsp::GrainTaper>(t), x);
    };
    double pitch = 1.0;
    setup.sound = [&pitch] { return engines::Sound{.seconds = 4.0, .start = 0.25f, .end = 1.0f, .pitch = pitch}; };
    engines::GranularPicture picture(ctx, setup);
    picture.setBounds(0.0f, 0.0f, 800.0f, 300.0f);
    for (const double p : {0.5, 1.0, 2.0, 4.0}) {
        CAPTURE(p);
        pitch = p;
        picture.refresh();
        // An octave up a grain reads twice as much of the sound.
        CHECK(picture.grainSpan(true) == Catch::Approx(0.1 * p));
        CHECK(picture.graph().unitOf(0).x == Catch::Approx(0.25 + 0.1 * p / 4.0));
        // Its handle, dragged, sets the size that reads that far.
        dragHandle(picture.graph(), 0, {static_cast<float>(0.25 + 0.06 * p / 4.0), 0.86f});
        CHECK(model.values[size] == Catch::Approx(60.0f).margin(0.5f));
        model.values[size] = 100.0f;
    }
    // Its reach stops where the engine's does, however high the sound plays.
    model.values[size] = 250.0f;
    pitch = 16.0;
    picture.refresh();
    CHECK(picture.grainSpan(true) == Catch::Approx(hba::dsp::kGrainReachSeconds));
    pitch = 1.0;
    model.values[size] = 100.0f;
    picture.refresh();
    for (int t = 0; t < hba::dsp::kGrainTaperCount; ++t) {
        CAPTURE(t);
        model.values[taper] = static_cast<float>(t);
        for (const double x : {0.01, 0.04, 0.3, 0.5, 0.92, 0.99})
            CHECK(picture.windowAt(x, true) ==
                  Catch::Approx(hba::dsp::GrainWindows::exact(static_cast<hba::dsp::GrainTaper>(t), x)));
    }
}

TEST_CASE("Sift reads how far under the loudest a cell is after what weighs it, as the engine does", "[kit][engines]") {
    grid::Cells db{}, weighed{}, kept{};
    db.fill(grid::kFloorDb);
    weighed.fill(grid::kFloorDb);
    // Each column: a loud cell the band cuts by 60 dB and a cell 20 dB under it the band leaves.
    for (int c = 0; c < grid::kColumns; ++c) {
        const auto at = static_cast<std::size_t>(c * grid::kRows);
        db[at + 10] = 0.0f;
        db[at + 50] = -20.0f;
        weighed[at + 10] = -60.0f;
        weighed[at + 50] = -20.0f;
    }
    const auto law = [](double under) { return hba::dsp::spectralSiftGain(under, 0.9); };
    REQUIRE(law(-20.0) == 0.0);
    engines::siftCells(db, law, kept);
    CHECK(kept[50] == grid::kFloorDb);
    // Weighed, the cell the band leaves is the loudest the engine hears, so Sift keeps it whole.
    engines::siftCells(db, law, kept, &weighed);
    CHECK(kept[50] == Catch::Approx(-20.0f));
    CHECK(kept[10] == grid::kFloorDb);
}

TEST_CASE("Spectral's and Additive's frequencies are the ones that sound at the sound's pitch", "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    const auto freq = hba::kit::hit::frequencyAxis();
    double pitch = 2.0;
    engines::SpectralSetup spectral;
    spectral.low = low;
    spectral.high = high;
    spectral.sift = sift;
    spectral.sound = [&pitch] { return engines::Sound{.seconds = 1.0, .pitch = pitch}; };
    spectral.bandGain = hba::dsp::spectralBandGain;
    spectral.siftGain = hba::dsp::spectralSiftGain;
    // One row loud in every frame: 1 kHz as measured.
    auto cells = std::make_shared<grid::Cells>();
    cells->fill(grid::kFloorDb);
    int row = 0;
    while (grid::rowHz(row + 1) <= 1000.0f)
        ++row;
    for (int c = 0; c < grid::kColumns; ++c)
        (*cells)[static_cast<std::size_t>(c * grid::kRows + row)] = 0.0f;
    spectral.spectrum = [cells] { return cells; };
    spectral.key = [] { return 1.0f; };
    engines::SpectralPicture sp(ctx, spectral);
    for (const double p : {0.5, 1.0, 2.0}) {
        CAPTURE(p);
        pitch = p;
        sp.refresh();
        // The measured row is drawn where it sounds: its frequency times the pitch, up the same axis Low and High
        // sit on.
        const float drawn = freq.unit(grid::rowHz(row)) + sp.lift();
        CHECK(drawn == Catch::Approx(freq.unit(grid::rowHz(row) * static_cast<float>(p))).margin(1.0e-5));
    }
    // A High between the measured and the sounding frequency leaves the row an octave down and cuts it an octave up:
    // with every other cell at the floor, the cut row is no longer the loudest Sift hears.
    model.values[high] = 1500.0f;
    model.values[sift] = 0.5f;
    pitch = 0.5;
    sp.refresh();
    CHECK(sp.kept()[static_cast<std::size_t>(row)] == Catch::Approx(0.0f));
    pitch = 2.0;
    sp.refresh();
    CHECK(sp.shadeAt(freq.unit(grid::rowHz(row) * 2.0f)) == Catch::Approx(1.0f));

    model.values[shift] = 150.0f;
    engines::AdditiveSetup additive;
    additive.partials = partials;
    additive.shift = shift;
    additive.sound = [&pitch] { return engines::Sound{.seconds = 1.0, .pitch = pitch}; };
    additive.model = [] {
        engines::PartialModel m;
        m.partials.push_back({{220.0f, 220.0f, 221.0f, 0.0f}, {0.5f, 1.0f, 0.7f, 0.0f}});
        return m;
    };
    engines::AdditivePicture ap(ctx, additive);
    for (const double p : {0.5, 2.0}) {
        CAPTURE(p);
        pitch = p;
        ap.refresh();
        CHECK(ap.graph().unitOf(1).y == Catch::Approx(freq.unit(220.0f * static_cast<float>(p) + 150.0f)));
    }
}

TEST_CASE("An axis keeps the labels at both its ends and leaves out an inner one that would crowd a kept one",
          "[ui][axis]") {
    using hba::kit::keptLabels;
    using hba::kit::LabelSpan;
    using Kept = std::vector<bool>;
    // A hit's square-root time crowds its first lines: the second gives way to the first.
    CHECK(keptLabels({{0, 20}, {22, 20}, {60, 20}, {200, 20}}, 6) == Kept{true, false, true, true});
    // The label beside the right end gives way to it, where it used to push the end out.
    CHECK(keptLabels({{0, 20}, {60, 20}, {170, 20}, {195, 20}}, 6) == Kept{true, true, false, true});
    // Two ends too close for both: the first stays.
    CHECK(keptLabels({{0, 20}, {22, 20}}, 6) == Kept{true, false});
    CHECK(keptLabels({{0, 20}}, 6) == Kept{true});
    CHECK(keptLabels({}, 6).empty());
}

TEST_CASE("A live grain is drawn with the window it was born with, from where it began reading to where it ends, its "
          "stem at the gain it sounds at",
          "[kit][engines]") {
    using hba::dsp::GrainTaper;
    for (const GrainTaper shape : {GrainTaper::smooth, GrainTaper::pluck, GrainTaper::swell}) {
        CAPTURE(static_cast<int>(shape));
        FakeModel model;
        hba::kit::Context ctx(model);
        // A tone, so no onset stops a grain, read forward at the file's own speed, and in reverse.
        for (const double step : {1.0, -1.0}) {
            CAPTURE(step);
            Voice voice(tone(48000, 220.0, 48000.0), step > 0.0 ? 0.2 : 0.8, step, 48000.0);
            hba::dsp::GrainEngine::Params params;
            params.size = 40.0;
            params.density = 3.0;
            params.taper = shape;
            engines::GranularSetup setup;
            setup.sound = [&voice, step] {
                return engines::Sound{
                    .seconds = voice.seconds(),
                    .start = step > 0.0 ? 0.2f : 0.8f,
                    .end = step > 0.0 ? 0.9f : 0.1f,
                    .head = static_cast<float>(voice.head.position / static_cast<double>(voice.file.size()))};
            };
            setup.grains = [&voice] { return voice.grains(); };
            setup.window = [](int t, double x) { return hba::dsp::GrainWindows::exact(static_cast<GrainTaper>(t), x); };
            engines::GranularPicture picture(ctx, setup);
            // Each grain reads 40 ms of the file at its own pitch.
            const double length = hba::dsp::grainLength(40.0, 48000.0, 1.0, 48000.0) / 48000.0 / voice.seconds();
            std::vector<engines::GrainWindow> before;
            int drawn = 0, followed = 0;
            for (int block = 0; block < 60; ++block) {
                voice.play(params, 1.0, 64);
                picture.refresh();
                const auto windows = picture.liveWindows();
                const auto grains = voice.grains();
                std::size_t g = 0;
                for (const auto& w : windows) {
                    while (g < grains.size() && 1.0 - static_cast<double>(grains[g].age) < 1.0e-4)
                        ++g;
                    REQUIRE(g < grains.size());
                    const auto& grain = grains[g++];
                    CHECK(w.age == Catch::Approx(grain.age));
                    CHECK(w.taper == static_cast<int>(shape));
                    // Its whole window, the way it reads: what it has still to read is the rest of it.
                    CHECK(w.span == Catch::Approx(step * length).epsilon(1.0e-3));
                    CHECK(w.from + w.span * w.age == Catch::Approx(grain.at).margin(1.0e-6));
                    // Where nothing fades it, its stem sits on its window.
                    CHECK(w.level == Catch::Approx(hba::dsp::GrainWindows::shared().at(shape, w.age)).margin(1.0e-6));
                    ++drawn;
                    // A grain already sounding a block ago was drawn from the same place then. (The first block's
                    // grains start part way through, as though the voice had been playing all along.)
                    if (block == 0 || w.age * length * voice.seconds() * 48000.0 < 66.0)
                        continue;
                    bool same = false;
                    for (const auto& was : before)
                        same |= was.tap == w.tap && std::abs(was.from - w.from) < 1.0e-6 &&
                                std::abs(was.span - w.span) < 1.0e-5;
                    CHECK(same);
                    ++followed;
                }
                before = windows;
            }
            CHECK(drawn > 100);
            CHECK(followed > 50);
        }
    }
}

TEST_CASE("A tap the voice's budget thins is drawn dimmer by its share of the grains, and the picture says thinned",
          "[kit][engines]") {
    FakeModel model;
    hba::kit::Context ctx(model);
    model.values[taps] = 7.0f;
    model.values[spacing] = 0.0f;
    float head = 0.5f;
    std::vector<float> shares;
    engines::GranularSetup setup;
    setup.size = size;
    setup.spacing = spacing;
    setup.taps = taps;
    setup.sound = [&head] { return engines::Sound{.seconds = 2.0, .start = 0.25f, .end = 0.9f, .head = head}; };
    setup.tapSeconds = [](double s, double) { return hba::dsp::grainTapOffset(1, s, 1.0); };
    setup.tapGain = hba::dsp::grainTapGain;
    setup.tapShares = [&shares] { return shares; };
    engines::GranularPicture picture(ctx, setup);
    const auto drawnShares = [&picture] {
        picture.refresh();
        std::vector<double> out;
        for (const auto& read : picture.tapReads(true))
            out.push_back(read.share);
        return out;
    };

    SECTION("What the engine reports, through grainTapShare, at the costliest settings at 192 kHz") {
        std::vector<float> noise(192000);
        std::mt19937 seed(3);
        std::uniform_real_distribution<float> any(-0.3f, 0.3f);
        for (auto& v : noise)
            v = any(seed);
        for (const bool budget : {true, false}) {
            CAPTURE(budget);
            Voice voice(noise, 0.25, 0.67, 192000.0);
            hba::dsp::GrainEngine::Params params;
            params.size = hba::dsp::kGrainSizeMinMs;
            params.density = hba::dsp::kGrainDensityMax;
            params.taps = hba::dsp::kGrainMaxTaps;
            params.budget = budget;
            for (int block = 0; block < 40; ++block)
                voice.play(params, 8.0, 512);
            shares.clear();
            for (std::size_t k = 0; k < 8; ++k)
                shares.push_back(static_cast<float>(hba::dsp::grainTapShare(
                    voice.report.density[k], hba::dsp::kGrainDensityMax, voice.report.waiting[k])));
            const auto drawn = drawnShares();
            REQUIRE(drawn.size() == 8);
            bool fewer = false;
            for (std::size_t k = 0; k < drawn.size(); ++k) {
                CAPTURE(k);
                CHECK(drawn[k] == Catch::Approx(shares[k]));
                fewer |= drawn[k] < 1.0;
            }
            // The budget thins the quietest taps first; lifted, every tap lays every grain.
            CHECK(fewer == budget);
            CHECK(picture.thinned() == budget);
            CHECK(drawn.front() >= drawn.back());
        }
    }
    SECTION("A tap whose head has not reached where the voice started lays nothing yet, and is not thinned") {
        Voice voice(tone(96000, 220.0, 48000.0), 0.1, 1.0, 48000.0);
        hba::dsp::GrainEngine::Params params;
        params.taps = hba::dsp::kGrainMaxTaps;
        params.spacing = 1.0;
        // The head's frames past where the voice started before tap k starts.
        const auto due = [](int k) { return hba::dsp::grainTapOffset(k, 1.0, 48000.0); };
        int checked = 0;
        for (int block = 0; block < 400 && voice.head.position - 0.1 * 96000.0 < due(7) + 1024.0; ++block) {
            voice.play(params, 1.0, 256);
            const double past = voice.head.position - 0.1 * 96000.0;
            shares.clear();
            for (std::size_t k = 0; k < 8; ++k) {
                CAPTURE(block, k);
                const bool waiting = voice.report.waiting[k];
                // The engine's own say, against where its head is: none waits once its head has passed the start.
                if (std::abs(past - due(static_cast<int>(k))) > 300.0)
                    CHECK(waiting == (past < due(static_cast<int>(k))));
                if (waiting)
                    CHECK(voice.report.density[k] == 0.0f);
                shares.push_back(static_cast<float>(
                    hba::dsp::grainTapShare(voice.report.density[k], params.density, voice.report.waiting[k])));
            }
            picture.refresh();
            // Nothing here costs the voice more than its budget: a tap that waits is not thinned.
            CHECK_FALSE(picture.thinned());
            ++checked;
        }
        CHECK(checked > 50);
    }
    SECTION("Silent, nothing is thinned; the parameters as set lay every grain") {
        shares = {1.0f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
        picture.refresh();
        CHECK(picture.thinned());
        for (const auto& read : picture.tapReads(false))
            CHECK(read.share == 1.0);
        head = -1.0f;
        picture.refresh();
        CHECK_FALSE(picture.thinned());
        for (const auto& read : picture.tapReads(true))
            CHECK(read.share == 1.0);
    }
}
