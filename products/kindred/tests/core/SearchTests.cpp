// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <kd/search.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>

namespace {
const kd::Model& model() {
    static const kd::Model shared = [] {
        std::ifstream f(KD_MODEL_PATH, std::ios::binary);
        return kd::Model{std::vector<unsigned char>(std::istreambuf_iterator<char>(f), {})};
    }();
    return shared;
}
auto sounds(std::size_t n) {
    std::vector<kd::Analysis> a(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto angle = static_cast<float>(i) * 2.f / static_cast<float>(n);
        auto& s = a[i];
        s.overall[0] = s.peers[0] = std::cos(angle);
        s.overall[1] = s.peers[1] = std::sin(angle);
        s.tone[0] = 1;
        s.probability[1] = s.category[1] = 1;
        for (auto& phase : s.character)
            phase[0] = 1;
    }
    return a;
}
} // namespace

TEST_CASE("Pin search uses each segment's own expression and keeps a stable order on ties") {
    auto a = sounds(12);
    a[2].character[0] = {0, 1};
    a[1].character[2] = {0, 1};
    auto rank = [&](auto mode) { return model().nearby(a, 0, mode, {}); };
    CHECK(rank(kd::Match::overall).size() == 8);
    CHECK(rank(kd::Match::overall)[0].index == 1);
    CHECK(rank(kd::Match::attack)[1].index == 3);
    CHECK(rank(kd::Match::body)[0].index == 1);
    CHECK(rank(kd::Match::tail)[0].index == 2);
    std::vector<std::uint8_t> filter(a.size(), 0);
    filter[5] = filter[9] = 1;
    auto filtered = model().nearby(a, 0, kd::Match::overall, filter);
    REQUIRE(filtered.size() == 2);
    CHECK(filtered.front().index == 5);
    CHECK(filtered.back().index == 9);
    REQUIRE_THROWS_AS(model().nearby(a, a.size(), kd::Match::overall, filter), std::invalid_argument);
    filter.pop_back();
    REQUIRE_THROWS_AS(model().nearby(a, 0, kd::Match::overall, filter), std::invalid_argument);
}

TEST_CASE("Map graph and pin order agree for all sizes of small collections") {
    for (auto n : {1u, 2u, 5u, 48u, 49u, 201u, 521u}) {
        auto a = sounds(n);
        auto graph = kd::neighbors(a, kd::Metric::overall, {});
        REQUIRE(graph.size() == n);
        for (std::size_t i = 0; i < n; ++i) {
            REQUIRE(graph[i].size() == std::min(48u, n - 1));
            auto top = model().nearby(a, i, kd::Match::overall, {});
            for (std::size_t j = 0; j < top.size(); ++j) {
                CHECK(graph[i][j].index != i);
                CHECK(std::abs(graph[i][j].distance - top[j].distance) < 1.e-6f);
            }
        }
    }
}

TEST_CASE("Reciprocal neighbors can settle a close decision without changing the file evidence") {
    auto a = sounds(9);
    a[0].category = {.51f, .49f};
    auto p = kd::classify(a, {});
    REQUIRE(p.size() == 9);
    CHECK(p[0][1] > .6f);
    CHECK(p[0][0] == Catch::Approx(.306).margin(.00001));
    CHECK(a[0].category[0] == .51f);
    CHECK(kd::classify(a, [] { return true; }).empty());
    CHECK(kd::neighbors(a, kd::Metric::overall, [] { return true; }).empty());
    a.resize(1);
    CHECK(kd::classify(a, {}).front() == a[0].category);
}

TEST_CASE("Odd and even numbers of tiles preserve exact rankings, including ties at the boundaries") {
    for (const auto n : {1024u, 1043u}) {
        auto items = sounds(n);
        for (std::size_t i = 0; i < n; ++i) {
            // Binary fractions keep the oracle exact with and without fused instructions.
            items[i].peers = {};
            for (std::size_t k = 0; k < 13; ++k)
                items[i].peers[k] = static_cast<float>((i * 271 + i * i * (311 + k) + 17 * k) % 43u) / 256.f;
        }
        auto g = kd::neighbors(items, kd::Metric::peers, {});
        REQUIRE(g.size() == n);
        for (std::size_t i = 0; i < n; ++i) {
            std::vector<std::pair<float, std::size_t>> order;
            for (std::size_t j = 0; j < n; ++j)
                if (i != j) {
                    float distance = 1;
                    for (std::size_t k = 0; k < 13; ++k)
                        distance -= items[i].peers[k] * items[j].peers[k];
                    order.emplace_back(distance, j);
                }
            std::partial_sort(order.begin(), order.begin() + 8, order.end());
            REQUIRE(g[i].size() == 8);
            for (std::size_t k = 0; k < 8; ++k)
                REQUIRE(g[i][k].index == order[k].second);
        }
    }
}
TEST_CASE("Interrupted and invalid graph jobs never return a partially ranked map") {
    auto items = sounds(1281);
    int calls = 0;
    auto stopped = kd::neighbors(items, kd::Metric::peers, [&] { return ++calls == 3; });
    CHECK(stopped.empty());
    CHECK(calls == 3);
    items[1280].peers[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS_AS(kd::neighbors(items, kd::Metric::peers, {}), std::invalid_argument);
}

TEST_CASE("Bulk ranking and pinning use the identical final comparison even for very close neighbors") {
    std::vector<kd::Analysis> samples(299);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        auto& row = samples[i].overall;
        float energy = 0;
        for (std::size_t j = 0; j < row.size(); ++j) {
            row[j] = static_cast<float>(std::sin(.028 * static_cast<double>(j) + .000015 * static_cast<double>(i)));
            energy += row[j] * row[j];
        }
        for (auto& v : row)
            v /= std::sqrt(energy);
    }
    auto graph = kd::neighbors(samples, kd::Metric::overall, {});
    REQUIRE(graph.size() == samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        auto order = model().nearby(samples, i, kd::Match::overall, {});
        REQUIRE(order.size() == 8);
        for (std::size_t j = 0; j < order.size(); ++j) {
            REQUIRE(order[j].index == graph[i][j].index);
            REQUIRE(order[j].distance == graph[i][j].distance);
        }
    }
}

TEST_CASE("Instrument search uses the learned timbre vector and honors filters and cancellation") {
    auto a = sounds(12);
    for (auto& s : a) {
        s.probability = {};
        s.probability[10] = 1;
        s.profile.cepstrum[0] = 1;
        s.instrument[0] = 1;
    }
    a[0].instrument = {0, 1};
    a[7].instrument = {0, 1};
    CHECK(model().nearby(a, 0, kd::Match::instrument, {}).front().index == 7);
    CHECK(model().nearby(a, 0, kd::Match::overall, {}).front().index == 1);
    std::vector<std::uint8_t> filter(a.size(), 0);
    filter[4] = 1;
    CHECK(model().nearby(a, 0, kd::Match::instrument, filter).front().index == 4);
    CHECK(model().nearby(a, 0, kd::Match::instrument, {}, [] { return true; }).empty());
}

TEST_CASE("A recording identity tie break survives input shuffling and the Nearby cutoff") {
    auto items = sounds(48);
    std::vector<float> mono(7200);
    for (std::size_t i = 0; i < mono.size(); ++i)
        mono[i] = std::sin(.08f * static_cast<float>(i));
    auto clip = kd::Analyzer(model()).analyze(mono, 48000);
    std::fill(items.begin(), items.end(), clip);
    for (const auto mode : {kd::Match::overall, kd::Match::attack, kd::Match::variety}) {
        auto normal = model().nearby(items, 0, mode, {});
        auto shuffled = model().nearby(items, 0, mode, {}, {}, [](auto a, auto b) { return a > b; });
        REQUIRE(normal.size() == 8);
        REQUIRE(shuffled.size() == normal.size());
        for (std::size_t i = 0; i < normal.size(); ++i)
            CHECK(normal[i].index == items.size() - shuffled[i].index);
    }
}
