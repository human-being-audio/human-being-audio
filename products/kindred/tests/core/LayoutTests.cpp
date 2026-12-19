// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "kd/layout.h"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {

float squared(kd::Point a, kd::Point b) {
    const float x = a.x - b.x;
    const float y = a.y - b.y;
    return x * x + y * y;
}

// A known two-dimensional neighborhood, sampled at irregular intervals. No labels.
kd::Neighbors neighbors(unsigned n) {
    kd::Neighbors graph(n);
    auto point = [](unsigned i) {
        return kd::Point{static_cast<float>(i * 73 % 151) / 151, static_cast<float>(i * 53 % 107) / 107};
    };
    for (unsigned i = 0; i < n; ++i) {
        auto& row = graph[i];
        for (unsigned j = 0; j < n; ++j)
            if (i != j)
                row.push_back({j, squared(point(i), point(j))});
        std::ranges::sort(row, {}, &kd::Neighbor::distance);
        if (row.size() > 48)
            row.resize(48);
    }
    return graph;
}

void checkMap(std::span<const kd::Point> points) {
    float gap = std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < points.size(); ++i) {
        REQUIRE(std::abs(points[i].x) <= 475);
        REQUIRE(std::abs(points[i].y) <= 331);
        for (std::size_t j = 0; j < i; ++j)
            gap = std::min(gap, squared(points[i], points[j]));
    }
    REQUIRE(std::sqrt(gap) >= 11.99f);
}

struct Agreement {
    unsigned queries{}, first{}, hits{};
};

Agreement agreement(const kd::Neighbors& graph, std::span<const kd::Point> points, unsigned stride) {
    Agreement result;
    std::vector<kd::Neighbor> byPosition;
    for (unsigned i = 0; i < points.size(); i += stride) {
        byPosition.clear();
        for (unsigned j = 0; j < points.size(); ++j)
            if (i != j)
                byPosition.push_back({j, squared(points[i], points[j])});
        std::ranges::partial_sort(byPosition, byPosition.begin() + 8, {}, &kd::Neighbor::distance);
        ++result.queries;
        result.first += byPosition[0].index == graph[i][0].index;
        for (unsigned j = 0; j < 8; ++j)
            for (unsigned k = 0; k < 8; ++k)
                result.hits += byPosition[j].index == graph[i][k].index;
    }
    return result;
}

} // namespace

TEST_CASE("Map projection preserves local order and returns the same legible map on rerun") {
    const auto graph = neighbors(160);
    const auto points = kd::layout(graph);
    REQUIRE(points.size() == graph.size());
    REQUIRE(points == kd::layout(graph));
    checkMap(points);
    const auto scores = agreement(graph, points, 1);
    CHECK(scores.first >= scores.queries * 3 / 4);
    CHECK(scores.hits >= scores.queries * 6);
}

TEST_CASE("Tiny and indistinguishable libraries still have separate targets") {
    CHECK(kd::layout({}).empty());
    for (unsigned n : {1u, 2u, 3u, 9u, 120u}) {
        auto graph = neighbors(n);
        for (auto& row : graph)
            for (auto& edge : row)
                edge.distance = 0;
        const auto points = kd::layout(graph);
        REQUIRE(points.size() == n);
        checkMap(points);
    }
}

TEST_CASE("Adding sounds leaves the existing map intact, including a prefix with a hole") {
    auto existing = kd::layout(neighbors(90));
    const auto graph = neighbors(96);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    existing[5] = {nan, nan};
    const auto points = kd::layout(graph, {}, existing);
    REQUIRE(points.size() == graph.size());
    for (std::size_t i = 0; i < existing.size(); ++i)
        if (i != 5)
            CHECK(points[i] == existing[i]);
    checkMap(points);
    CHECK(kd::layout(graph, {}, points) == points);
}

TEST_CASE("Cancellation abandons the whole layout") {
    unsigned polls = 0;
    CHECK(kd::layout(neighbors(100), [&] { return ++polls == 4; }).empty());
    CHECK(polls == 4);
}

TEST_CASE("Malformed neighborhood data cannot reach the projection worker") {
    auto graph = neighbors(7);
    const auto first = graph[0][0];
    for (const kd::Neighbor bad :
         {kd::Neighbor{9, 0}, kd::Neighbor{0, 0}, kd::Neighbor{first.index, -1}, kd::Neighbor{first.index, 3},
          kd::Neighbor{first.index, NAN}, graph[0][1], graph[0][3]}) {
        graph[0][0] = bad;
        CHECK_THROWS_AS(kd::layout(graph), std::invalid_argument);
    }
    graph[0][0] = first;
    std::swap(graph[0][0], graph[0][1]);
    CHECK_THROWS_AS(kd::layout(graph), std::invalid_argument);
    std::swap(graph[0][0], graph[0][1]);
    const std::array<kd::Point, 8> tooMany{};
    CHECK_THROWS_AS(kd::layout(graph, {}, tooMany), std::invalid_argument);
    for (kd::Point bad : {kd::Point{NAN, 0}, kd::Point{-476, 0}, kd::Point{0, 332}})
        CHECK_THROWS_AS(kd::layout(graph, {}, {&bad, 1}), std::invalid_argument);
    graph[0].clear();
    CHECK_THROWS_AS(kd::layout(graph), std::invalid_argument);
}

TEST_CASE("Large charts retain a local neighborhood across scales") {
    constexpr unsigned n = 6400;
    kd::Neighbors graph(n);
    for (unsigned i = 0; i < n; ++i) {
        auto& row = graph[i];
        for (int y = -3; y <= 3; ++y)
            for (int x = -3; x <= 3; ++x) {
                if (x == 0 && y == 0)
                    continue;
                const auto j = (i + static_cast<unsigned>(static_cast<int>(n) + x + 80 * y)) % n;
                row.push_back({j, static_cast<float>(x * x + y * y) / 32.f});
            }
        std::ranges::sort(row, {}, &kd::Neighbor::distance);
    }
    const auto points = kd::layout(graph);
    REQUIRE(points.size() == n);
    const auto scores = agreement(graph, points, 41);
    REQUIRE(scores.hits >= scores.queries * 5);
}

TEST_CASE("An incoming sound uses the actual positions of its closest existing sounds") {
    const kd::Neighbors graph{{{1, .1f}, {2, .2f}}, {{0, .1f}, {2, .3f}}, {{0, .2f}, {1, .3f}}};
    const std::array<kd::Point, 2> previous{{{310, 160}, {-310, -160}}};
    const auto points = kd::layout(graph, {}, previous);
    REQUIRE(points.size() == 3);
    REQUIRE(squared(points[2], previous[0]) < 100.f * 100.f);
    checkMap(points);
}

TEST_CASE("A new sound can leave a fully occupied patch without moving its anchors") {
    std::vector<kd::Point> previous;
    for (int x = -5; x <= 5; ++x)
        for (int y = -5; y <= 5; ++y)
            previous.push_back({13.f * static_cast<float>(x), 13.f * static_cast<float>(y)});
    kd::Neighbors graph(previous.size() + 1);
    auto point = [&](unsigned i) { return i < previous.size() ? previous[i] : kd::Point{}; };
    for (unsigned i = 0; i < graph.size(); ++i) {
        for (unsigned j = 0; j < graph.size(); ++j)
            if (i != j)
                graph[i].push_back({j, squared(point(i), point(j)) / 20000});
        std::ranges::sort(graph[i], {}, &kd::Neighbor::distance);
    }
    const auto points = kd::layout(graph, {}, previous);
    REQUIRE(points.size() == graph.size());
    CHECK(std::equal(previous.begin(), previous.end(), points.begin()));
    checkMap(points);
}

TEST_CASE("A pair opens together near the centre") {
    const auto points = kd::layout(neighbors(2));
    REQUIRE(points.size() == 2);
    CHECK(std::abs(points[0].x + points[1].x) < .01f);
    CHECK(std::abs(points[0].y + points[1].y) < .01f);
    CHECK(std::abs(points[0].x) < 160.f);
    CHECK(std::abs(points[0].y) < 100.f);
}
