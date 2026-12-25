// SPDX-License-Identifier: GPL-3.0-or-later
// How a page is turned in leaves in a narrow window (hba/kit/leaves.h): at every height each row stands on one leaf,
// whole, and the picture keeps its place over them wherever the tallest group leaves it room.
#include <hba/kit/leaves.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <numeric>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using hba::kit::Leaf;
using hba::kit::LeafGroup;
using hba::kit::LeafPart;
using hba::kit::LeafPlan;
using hba::kit::LeafRoom;
using hba::kit::planLeaves;
using hba::kit::shareHeight;
using hba::kit::Span;

LeafGroup group(const char* name, int rows, float height = 48.0f) {
    return {name, std::vector<Span>(static_cast<std::size_t>(rows), Span{height, 1.25f * height})};
}

// A filter's page: a picture, its values, a shaper, then what every page ends with.
const std::vector<LeafGroup> kFilter{group("Filter", 3), group("Shaper", 4), group("Macros", 1, 138.0f),
                                     group("Sources", 1, 92.0f)};
constexpr Span kPicture{116.0f, 220.0f};

float need(const std::vector<LeafGroup>& groups, const Leaf& leaf, float caption) {
    float sum = leaf.parts.size() > 1 ? caption * static_cast<float>(leaf.parts.size()) : 0.0f;
    for (const LeafPart& part : leaf.parts)
        for (std::size_t i = part.first; i < part.first + part.count; ++i)
            sum += groups[part.group].rows[i].least;
    return sum;
}

} // namespace

TEST_CASE("A page whose controls all fit stands on one leaf without tabs", "[leaves]") {
    const LeafPlan plan = planLeaves({1000.0f, 46.0f, 16.0f, kPicture}, kFilter);
    REQUIRE(plan.leaves.size() == 1);
    CHECK_FALSE(plan.tabs());
    CHECK(plan.leaves[0].parts.size() == kFilter.size());
    // The picture takes what the rows leave, as far as it can use it, and the rows have the rest.
    CHECK(plan.picture == kPicture.most);
    CHECK(plan.body == 1000.0f - kPicture.most);
}

TEST_CASE("A page taller than its window is turned in leaves under a picture that stays", "[leaves]") {
    const LeafPlan plan = planLeaves({388.0f, 46.0f, 16.0f, kPicture}, kFilter);
    CHECK(plan.tabs());
    CHECK_FALSE(plan.pictureTurns());
    REQUIRE(plan.leaves.size() == 4);
    CHECK(plan.leaves[0].parts == std::vector<LeafPart>{{0, 0, 3}});
    CHECK(plan.leaves[1].parts == std::vector<LeafPart>{{1, 0, 4}});
    // As tall as the tallest leaf lets it be, and the same over every leaf.
    CHECK(plan.picture == 388.0f - 46.0f - 192.0f);
}

TEST_CASE("Groups share a leaf where they fit together, each under its name", "[leaves]") {
    const std::vector<LeafGroup> groups{group("Ensemble", 1), group("Phaser", 1), group("Output", 3)};
    const LeafPlan plan = planLeaves({46.0f + 160.0f, 46.0f, 16.0f, {}}, groups);
    REQUIRE(plan.leaves.size() == 2);
    CHECK(plan.leaves[0].parts == std::vector<LeafPart>{{0, 0, 1}, {1, 0, 1}});
    CHECK(plan.leaves[0].rows == 2.0f * 48.0f + 2.0f * 16.0f);
    CHECK(plan.leaves[1].rows == 3.0f * 48.0f);
}

TEST_CASE("Where the tallest group leaves a picture no room, the picture is the first leaf", "[leaves]") {
    const LeafPlan plan = planLeaves({287.0f, 46.0f, 16.0f, kPicture}, kFilter);
    REQUIRE(plan.pictureTurns());
    CHECK(plan.picture == 0.0f);
    CHECK(plan.body == 287.0f - 46.0f);
    CHECK(plan.leaves[1].parts.front() == LeafPart{0, 0, 3});
}

TEST_CASE("A group taller than a leaf is cut between its rows", "[leaves]") {
    const std::vector<LeafGroup> groups{group("Voice", 7)};
    const LeafPlan plan = planLeaves({46.0f + 150.0f, 46.0f, 16.0f, {}}, groups);
    REQUIRE(plan.leaves.size() == 3);
    CHECK(plan.leaves[0].parts == std::vector<LeafPart>{{0, 0, 3}});
    CHECK(plan.leaves[1].parts == std::vector<LeafPart>{{0, 3, 3}});
    CHECK(plan.leaves[2].parts == std::vector<LeafPart>{{0, 6, 1}});
}

TEST_CASE("At every height each row stands whole on one leaf, in order", "[leaves]") {
    const std::vector<std::vector<LeafGroup>> pages{
        kFilter,
        {group("Voice", 9), group("Macros", 1, 138.0f)},
        {group("Echo", 4), group("Ensemble", 1), group("Phaser", 1), group("Output", 3), group("Macros", 1, 138.0f)},
        {group("Empty", 0), group("Alone", 1)},
    };
    for (const auto& groups : pages)
        for (const Span picture : {Span{}, kPicture})
            for (float height = 190.0f; height <= 1400.0f; height += 1.0f) {
                const LeafRoom room{height, 46.0f, 16.0f, picture};
                const LeafPlan plan = planLeaves(room, groups);
                INFO("height " << height << ", picture " << picture.least);
                std::vector<LeafPart> parts;
                for (std::size_t i = 0; i < plan.leaves.size(); ++i) {
                    const Leaf& leaf = plan.leaves[i];
                    REQUIRE_THAT(leaf.rows, WithinAbs(need(groups, leaf, room.caption), 0.01));
                    REQUIRE(leaf.rows <= plan.body + 0.01f);
                    REQUIRE((!leaf.parts.empty() || (i == 0 && plan.pictureTurns())));
                    parts.insert(parts.end(), leaf.parts.begin(), leaf.parts.end());
                }
                std::size_t g = 0, row = 0;
                for (const LeafPart& part : parts) {
                    while (g < groups.size() && row == groups[g].rows.size()) {
                        ++g;
                        row = 0;
                    }
                    REQUIRE(part.group == g);
                    REQUIRE(part.first == row);
                    row += part.count;
                }
                while (g < groups.size() && row == groups[g].rows.size()) {
                    ++g;
                    row = 0;
                }
                REQUIRE(g == groups.size());
                REQUIRE_THAT(plan.picture + (plan.tabs() ? room.tabs : 0.0f) + plan.body, WithinAbs(height, 0.01));
                if (picture.most > 0.0f && !plan.pictureTurns())
                    REQUIRE(plan.picture >= picture.least);
            }
}

TEST_CASE("A list that can use all of a leaf has one to itself", "[leaves]") {
    const std::vector<LeafGroup> groups{
        {"Routes", {{140.0f, 900.0f}}}, {"Motion", {{48.0f, 60.0f}}}, {"Macros", {{60.0f, 70.0f}}}};
    // Everything fits: one leaf, no tabs, and the list has what is over.
    const LeafPlan whole = planLeaves({400.0f, 46.0f, 16.0f, {}}, groups);
    REQUIRE(whole.leaves.size() == 1);
    // It does not: the list is not cut to its fewest rows for what would fit beside them.
    const LeafPlan plan = planLeaves({290.0f, 46.0f, 16.0f, {}}, groups);
    REQUIRE(plan.leaves.size() == 2);
    CHECK(plan.leaves[0].parts == std::vector<LeafPart>{{0, 0, 1}});
    CHECK(plan.leaves[1].parts == std::vector<LeafPart>{{1, 0, 1}, {2, 0, 1}});
}

TEST_CASE("The rows share a leaf's room as far as each can use it", "[leaves]") {
    const std::vector<Span> rows{{48.0f, 48.0f}, {80.0f, 300.0f}, {48.0f, 60.0f}};
    CHECK(shareHeight(rows, 176.0f) == std::vector<float>{48.0f, 80.0f, 48.0f});
    const auto shared = shareHeight(rows, 300.0f);
    CHECK(shared[0] == 48.0f);
    CHECK_THAT(shared[2], WithinAbs(60.0, 0.01));
    CHECK_THAT(std::accumulate(shared.begin(), shared.end(), 0.0f), WithinAbs(300.0, 0.01));
    // Past what every row can use, the rest stays empty.
    CHECK(shareHeight(rows, 1000.0f) == std::vector<float>{48.0f, 300.0f, 60.0f});
    // Too little room is the plan's fault, never hidden by squeezing a row.
    CHECK(shareHeight(rows, 100.0f) == std::vector<float>{48.0f, 80.0f, 48.0f});
    // A list alone on its leaf ends where the window does.
    CHECK(shareHeight({{184.0f, 800.0f}}, 179.0f) == std::vector<float>{179.0f});
    CHECK(shareHeight({{184.0f, 800.0f}}, 400.0f) == std::vector<float>{400.0f});
}
