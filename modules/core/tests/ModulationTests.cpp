// SPDX-License-Identifier: GPL-3.0-or-later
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
