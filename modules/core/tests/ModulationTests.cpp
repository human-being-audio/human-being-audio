// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/matrix.h>
#include <hba/core/modulation.h>
#include <hba/core/preset_json.h>
#include <hba/core/value_text.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace {

// A product in miniature: four parameters, three sources.
enum class Kind : std::uint8_t { continuous, toggle, choice };
enum class Id : std::uint8_t { cutoff, level, phase, mode, count };
enum class Source : std::uint8_t { off, lfo, velocity, count };
enum class Dest : std::uint8_t {};

struct Spec {
    std::string_view key;
    Kind kind = Kind::continuous;
    float min = 0.0f, max = 1.0f, def = 0.0f;
    hba::core::Unit unit = hba::core::Unit::none;
    float skew = 1.0f;
    hba::core::ModScale mod = hba::core::ModScale::automatic;
    float modReach = 0.0f;
    hba::core::ModTiming timing = hba::core::ModTiming::block;
};

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

constexpr std::array<Spec, 4> kTable{{
    {"cutoff", Kind::continuous, 20.0f, 20000.0f, 1000.0f, Unit::hz, 0.0f, ModScale::automatic, 0.0f,
     ModTiming::sample},
    {"level", Kind::continuous, 0.0f, 1.0f, 0.5f, Unit::percent},
    {"phase", Kind::continuous, 0.0f, 360.0f, 0.0f, Unit::degrees, 1.0f, ModScale::automatic, 0.0f, ModTiming::hit},
    {"mode", Kind::choice, 0.0f, 2.0f, 0.0f},
}};

struct SourceInfo {
    std::string_view name;
    bool bipolar = false;
};
constexpr std::array<SourceInfo, 3> kSources{{{"Off", false}, {"LFO", true}, {"Velocity", false}}};

constexpr int kDestCount = hba::core::countModDests(kTable);
constexpr auto kDests = hba::core::makeModDests<kDestCount, Id>(kTable);
constexpr auto kDestIndex = hba::core::makeModDestIndex(kTable);

static_assert(kDestCount == 3);
static_assert(kDests[0].param == Id::cutoff && kDests[0].scale == ModScale::octaves && kDests[0].reach == 2.0);
static_assert(kDests[0].timing == ModTiming::sample && kDests[2].timing == ModTiming::hit);
static_assert(kDests[1].scale == ModScale::linear && kDests[1].reach == 0.5);
static_assert(kDests[2].scale == ModScale::wrap && kDests[2].reach == 180.0);
static_assert(kDestIndex[3] == -1 && kDestIndex[2] == 2);

using Route = hba::core::ModRoute<Source, Dest>;

} // namespace

TEST_CASE("Destinations move in octaves, units or degrees round the circle", "[core][modulation]") {
    const auto& cutoff = kDests[0];
    CHECK(hba::core::applyModulation(cutoff, 1000.0, 0.5) == Catch::Approx(2000.0));
    CHECK(hba::core::applyModulation(cutoff, 1000.0, -1.0) == Catch::Approx(250.0));
    CHECK(hba::core::applyModulation(cutoff, 1000.0, 10.0) == 20000.0); // kept in range
    CHECK(hba::core::applyModulation(kDests[1], 0.5, 0.4) == Catch::Approx(0.7));
    CHECK(hba::core::applyModulation(kDests[1], 0.5, -2.0) == 0.0);
    const double turned = hba::core::applyModulation(kDests[2], 300.0, 0.5); // +90 degrees, unwrapped
    CHECK(turned == Catch::Approx(390.0));
    CHECK(hba::core::displayValue(kDests[2], turned) == Catch::Approx(30.0));
    // With no routes, every destination plays exactly its value.
    for (const auto& info : kDests)
        for (double base : {info.min, 0.5 * (info.min + info.max), info.max})
            CHECK(hba::core::applyModulation(info, base, 0.0) == base);
}

TEST_CASE("An empty response map is bit-identical to no map, over every source", "[core][modulation]") {
    hba::core::ModMapTables<4> tables;
    std::array<Route, 4> routes{};
    for (std::size_t s = 1; s < kSources.size(); ++s)
        routes[s] = {static_cast<Source>(s), Dest{0}, -0.37f};
    tables.build(routes, kSources);
    for (std::size_t s = 1; s < kSources.size(); ++s) {
        const auto& route = routes[s];
        for (int i = 0; i <= 1000; ++i) {
            const double v = kSources[s].bipolar ? -1.0 + 0.002 * i : 0.001 * i;
            std::array<double, 3> values{};
            values[s] = v;
            const double expected = v * static_cast<double>(route.amount);
            CHECK(hba::core::routeSend(route, values, kSources) == expected);
            CHECK(hba::core::routeSendTable(route, tables[s], v) == expected);
        }
    }
}

TEST_CASE("Routes sum per destination through their maps, and bound their reach", "[core][modulation]") {
    std::array<Route, 4> routes{};
    routes[0] = {Source::lfo, Dest{0}, 0.5f};
    routes[1] = {Source::velocity, Dest{0}, -0.25f};
    routes[2] = {Source::velocity, Dest{1}, 1.0f, hba::dsp::maps::make({{0.0f, 0.2f}, {1.0f, 0.6f}})};
    routes[3] = {Source::off, Dest{1}, 1.0f}; // inactive
    std::array<double, 3> values{0.0, -0.5, 0.5};
    std::array<float, 4> sends{};
    const auto sums = hba::core::modSums<kDestCount>(routes, values, kSources, sends);
    CHECK(sums[0] == Catch::Approx(0.5 * -0.5 - 0.25 * 0.5));
    CHECK(sums[1] == Catch::Approx(0.4));
    CHECK(sends[3] == 0.0f);

    const auto [lo0, hi0] = hba::core::modSumBounds(routes, Dest{0}, kSources);
    CHECK(lo0 == Catch::Approx(-0.5 - 0.25));
    CHECK(hi0 == Catch::Approx(0.5));
    const auto [lo1, hi1] = hba::core::modSumBounds(routes, Dest{1}, kSources);
    CHECK(lo1 == Catch::Approx(0.2));
    CHECK(hi1 == Catch::Approx(0.6));

    struct Params {
        std::array<float, 4> values{1000.0f, 0.5f, 300.0f, 1.0f};
        float operator[](Id id) const { return values[static_cast<std::size_t>(id)]; }
        float& operator[](Id id) { return values[static_cast<std::size_t>(id)]; }
    };
    const std::array<double, kDestCount> moved{0.5, 0.25, 0.5};
    const Params out = hba::core::modulatedParams(Params{}, kDests, moved);
    CHECK(out[Id::cutoff] == Catch::Approx(2000.0f));
    CHECK(out[Id::level] == Catch::Approx(0.625f)); // reach 0.5 x 0.25
    CHECK(out[Id::phase] == Catch::Approx(30.0f));
    CHECK(out[Id::mode] == 1.0f);
}

TEST_CASE("A route whose destination is out of range moves nothing", "[core][modulation]") {
    std::array<Route, 3> routes{};
    routes[0] = {Source::lfo, Dest{1}, 0.5f};
    routes[1] = {Source::lfo, static_cast<Dest>(kDestCount), 1.0f}; // one past the last
    routes[2] = {Source::velocity, static_cast<Dest>(200), -0.25f}; // far out (an old or corrupt preset)
    const std::array<double, 3> values{0.0, 1.0, 1.0};
    std::array<float, 3> sends{};
    const auto sums = hba::core::modSums<kDestCount>(routes, values, kSources, sends);
    CHECK(sums[0] == 0.0);
    CHECK(sums[1] == Catch::Approx(0.5));
    CHECK(sums[2] == 0.0); // the last destination is not where they land
    CHECK(sends[0] == Catch::Approx(0.5f));
    CHECK(sends[1] == 0.0f);
    CHECK(sends[2] == 0.0f);
}

TEST_CASE("Routes round-trip through preset JSON, maps included", "[core][modulation]") {
    std::array<Route, 4> routes{};
    routes[0] = {Source::lfo, Dest{2}, 0.5f, hba::dsp::maps::make({{0.0f, -1.0f}, {0.5f, 0.3f, 0.4f}, {1.0f, 1.0f}})};
    routes[2] = {Source::velocity, Dest{0}, -1.0f};
    const auto sourceName = [](Source s) { return kSources[static_cast<std::size_t>(s)].name; };
    const auto destKey = [](Dest d) {
        return kTable[static_cast<std::size_t>(kDests[static_cast<std::size_t>(d)].param)].key;
    };
    const auto findSource = [](const std::string& name) -> std::optional<Source> {
        for (std::size_t i = 0; i < kSources.size(); ++i)
            if (kSources[i].name == name)
                return static_cast<Source>(i);
        return std::nullopt;
    };
    const auto findDest = [](const std::string& key) -> std::optional<Dest> {
        for (std::size_t i = 0; i < kTable.size(); ++i)
            if (kTable[i].key == key && kDestIndex[i] >= 0)
                return static_cast<Dest>(kDestIndex[i]);
        return std::nullopt;
    };
    const auto json = hba::core::writeRoutesJson(routes, false, sourceName, destKey);
    REQUIRE(json.size() == 2);
    CHECK(json[0].contains("map"));
    CHECK(!json[1].contains("map"));
    std::array<Route, 4> back{};
    for (std::size_t i = 0; i < json.size(); ++i)
        back[i] = hba::core::readRouteJson<Route>(json[i], findSource, findDest).value();
    CHECK(back[0] == routes[0]);
    CHECK(back[1] == routes[2]);

    auto broken = json[0];
    broken["map"] = "not a map";
    CHECK(!hba::core::readRouteJson<Route>(broken, findSource, findDest).has_value());
    const auto lenient = hba::core::readRouteJson<Route>(broken, findSource, findDest, false);
    REQUIRE(lenient.has_value());
    CHECK(lenient->map.empty());
    auto unknown = json[1];
    unknown["dest"] = "mode"; // not a destination
    CHECK(!hba::core::readRouteJson<Route>(unknown, findSource, findDest).has_value());
}

TEST_CASE("A via source scales a route, and a route without one is untouched", "[core][modulation]") {
    using hba::core::viaGain;
    // A unipolar via is its value; a bipolar one is brought into 0..1, so it closes the route at -1.
    CHECK(viaGain(0.0, false) == 0.0);
    CHECK(viaGain(0.25, false) == 0.25);
    CHECK(viaGain(1.5, false) == 1.0);
    CHECK(viaGain(-0.5, false) == 0.0);
    CHECK(viaGain(-1.0, true) == 0.0);
    CHECK(viaGain(0.0, true) == 0.5);
    CHECK(viaGain(1.0, true) == 1.0);

    // Velocity lets the LFO's route through.
    Route plain{Source::lfo, Dest{0}, 0.8f};
    Route scaled = plain;
    scaled.via = Source::velocity;
    CHECK(!plain.scaled());
    CHECK(scaled.scaled());
    hba::core::ModMapTables<1> tables;
    tables.build(std::array<Route, 1>{scaled}, kSources);
    for (const double lfo : {-1.0, -0.3, 0.0, 0.6, 1.0})
        for (const double velocity : {0.0, 0.2, 0.5, 1.0}) {
            const std::array<double, 3> values{0.0, lfo, velocity};
            const double whole = lfo * static_cast<double>(plain.amount);
            CHECK(hba::core::routeSend(plain, values, kSources) == whole);
            CHECK(hba::core::routeSend(scaled, values, kSources) == whole * velocity);
            CHECK(hba::core::routeSendTable(scaled, tables[0], values, kSources) == whole * velocity);
            CHECK(hba::core::routeSendTable(plain, tables[0], values, kSources) == whole);
        }

    // A bipolar via: the LFO fading velocity's route in and out, never turning it over.
    Route tremolo{Source::velocity, Dest{1}, 1.0f};
    tremolo.via = Source::lfo;
    CHECK(hba::core::routeSend(tremolo, std::array<double, 3>{0.0, -1.0, 1.0}, kSources) == 0.0);
    CHECK(hba::core::routeSend(tremolo, std::array<double, 3>{0.0, 0.0, 1.0}, kSources) == 0.5);
    CHECK(hba::core::routeSend(tremolo, std::array<double, 3>{0.0, 1.0, 1.0}, kSources) == 1.0);

    // A via out of range (a corrupt preset) is no via.
    Route corrupt = plain;
    corrupt.via = static_cast<Source>(200);
    CHECK(!corrupt.scaled());
    CHECK(hba::core::routeSend(corrupt, std::array<double, 3>{0.0, 0.5, 0.0}, kSources) ==
          0.5 * static_cast<double>(plain.amount));

    // What a scaled route can reach includes nothing at all: a ring drawn from the bounds covers the closed route.
    CHECK(hba::core::routeSendBounds(plain, true) == std::pair{-0.8f * 1.0, 0.8f * 1.0});
    Route up{Source::velocity, Dest{0}, 0.5f, hba::dsp::maps::make({{0.0f, 0.4f}, {1.0f, 1.0f}})};
    CHECK(hba::core::routeSendBounds(up, false).first == Catch::Approx(0.2));
    up.via = Source::lfo;
    CHECK(hba::core::routeSendBounds(up, false).first == 0.0);
    CHECK(hba::core::routeSendBounds(up, false).second == Catch::Approx(0.5));

    // The sums carry it.
    std::array<Route, 2> routes{scaled, Route{Source::velocity, Dest{1}, 0.5f}};
    std::array<float, 2> sends{};
    const auto sums = hba::core::modSums<kDestCount>(routes, std::array<double, 3>{0.0, 1.0, 0.25}, kSources, sends);
    CHECK(sums[0] == Catch::Approx(0.8 * 0.25));
    CHECK(sums[1] == Catch::Approx(0.125));
    CHECK(sends[0] == Catch::Approx(0.2f));
}

TEST_CASE("A route's via source round-trips through JSON, written only when set", "[core][modulation]") {
    const auto sourceName = [](Source s) { return kSources[static_cast<std::size_t>(s)].name; };
    const auto destKey = [](Dest d) {
        return kTable[static_cast<std::size_t>(kDests[static_cast<std::size_t>(d)].param)].key;
    };
    const auto findSource = [](const std::string& name) -> std::optional<Source> {
        for (std::size_t i = 0; i < kSources.size(); ++i)
            if (kSources[i].name == name)
                return static_cast<Source>(i);
        return std::nullopt;
    };
    const auto findDest = [](const std::string& key) -> std::optional<Dest> {
        for (std::size_t i = 0; i < kTable.size(); ++i)
            if (kTable[i].key == key && kDestIndex[i] >= 0)
                return static_cast<Dest>(kDestIndex[i]);
        return std::nullopt;
    };
    std::array<Route, 2> routes{};
    routes[0] = {Source::lfo, Dest{0}, 0.5f};
    routes[0].via = Source::velocity;
    routes[1] = {Source::velocity, Dest{1}, 0.25f};
    const auto json = hba::core::writeRoutesJson(routes, false, sourceName, destKey);
    REQUIRE(json.size() == 2);
    CHECK(json[0]["via"] == "Velocity");
    CHECK(!json[1].contains("via"));
    CHECK(hba::core::readRouteJson<Route, true>(json[0], findSource, findDest).value() == routes[0]);
    CHECK(hba::core::readRouteJson<Route, true>(json[1], findSource, findDest).value() == routes[1]);

    // Products without a via control reject a scaled preset. Legacy sessions keep the underlying route.
    CHECK_FALSE(hba::core::readRouteJson<Route>(json[0], findSource, findDest));
    const auto unscaled = hba::core::readRouteJson<Route>(json[0], findSource, findDest, false);
    REQUIRE(unscaled);
    CHECK_FALSE(unscaled->scaled());
    CHECK(unscaled->source == routes[0].source);
    CHECK(unscaled->amount == routes[0].amount);

    auto malformed = json[0];
    malformed["via"] = 3;
    CHECK_FALSE(hba::core::readRouteJson<Route, true>(malformed, findSource, findDest));

    // A via this build does not know: a preset is rejected, a session keeps the route unscaled.
    auto unknown = json[0];
    unknown["via"] = "Aftertouch";
    CHECK(!hba::core::readRouteJson<Route, true>(unknown, findSource, findDest).has_value());
    const auto lenient = hba::core::readRouteJson<Route, true>(unknown, findSource, findDest, false);
    REQUIRE(lenient.has_value());
    CHECK(!lenient->scaled());
    CHECK(lenient->amount == 0.5f);
}

namespace {
// A table past what a byte indexes: 300 destinations on a 16-bit index.
enum class WideId : std::uint16_t { count = 302 };
constexpr std::array<Spec, 302> kWideTable = [] {
    std::array<Spec, 302> t{};
    for (std::size_t i = 0; i < t.size(); ++i)
        t[i] = {"p", Kind::continuous, 0.0f, 1.0f, 0.5f, Unit::percent};
    t[0].kind = Kind::choice; // two that are not destinations, at either end
    t[0].max = 2.0f;
    t[301].mod = ModScale::none;
    return t;
}();
using WideMatrix = hba::core::ModMatrix<WideId, Source, kWideTable, kSources, 4, hba::core::KeepDests, std::uint16_t>;
static_assert(WideMatrix::kDestCount == 300 && sizeof(WideMatrix::Dest) == 2);
static_assert(static_cast<int>(*WideMatrix::destFor(static_cast<WideId>(300))) == 299);
static_assert(!WideMatrix::destFor(static_cast<WideId>(301)) && !WideMatrix::destFor(static_cast<WideId>(0)));
// A table within a byte keeps the byte every saved route was written with.
using NarrowMatrix = hba::core::ModMatrix<Id, Source, kTable, kSources, 4>;
static_assert(sizeof(NarrowMatrix::Dest) == 1);

struct WideParams {
    std::array<float, 302> values{};
    float& operator[](WideId id) noexcept { return values[static_cast<std::size_t>(id)]; }
    float operator[](WideId id) const noexcept { return values[static_cast<std::size_t>(id)]; }
};
} // namespace

TEST_CASE("A matrix past 256 destinations routes its last ones on a wider index", "[core][modulation]") {
    WideMatrix::Routes routes{};
    routes[0] = WideMatrix::route(Source::velocity, static_cast<WideId>(300), 0.25f);
    routes[1] = WideMatrix::route(Source::lfo, static_cast<WideId>(257), -0.5f);
    REQUIRE(routes[0].source == Source::velocity);
    CHECK(WideMatrix::destInfo(routes[0].dest).param == static_cast<WideId>(300));
    CHECK(WideMatrix::destInfo(routes[1].dest).param == static_cast<WideId>(257));
    WideMatrix::SourceValues values{};
    values[static_cast<std::size_t>(Source::velocity)] = 1.0;
    values[static_cast<std::size_t>(Source::lfo)] = 1.0;
    WideParams params;
    params.values.fill(0.5f);
    const auto played = WideMatrix::apply(params, WideMatrix::sums(routes, values));
    CHECK(played[static_cast<WideId>(300)] == Catch::Approx(0.625f)); // half the range at full depth
    CHECK(played[static_cast<WideId>(257)] == Catch::Approx(0.25f));
    CHECK(played[static_cast<WideId>(256)] == 0.5f);
}
