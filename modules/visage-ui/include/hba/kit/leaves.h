// SPDX-License-Identifier: GPL-3.0-or-later
// How a page fits a narrow window without scrolling. Its controls come in named groups of rows, and it is turned in
// leaves: as many groups to a leaf as fit, a tab for each leaf, and the page's picture kept over all of them where the
// tallest group still fits under it. Nothing a player may be holding moves: a leaf changes only when its tab is
// tapped. Heights alone are decided here, in whatever unit the caller measures in; narrow.h places the frames.
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace hba::kit {

// What a row needs, and the most it can use.
struct Span {
    float least = 0.0f, most = 0.0f;
    bool operator==(const Span&) const = default;
};

struct LeafGroup {
    std::string name;
    std::vector<Span> rows;
};

struct LeafRoom {
    float height = 0.0f;
    float tabs = 0.0f;    // the leaves' tabs, where there is more than one
    float caption = 0.0f; // each group's name over it, where a leaf holds several
    Span picture;         // none where `most` is 0
};

// Consecutive rows of one group.
struct LeafPart {
    std::size_t group = 0, first = 0, count = 0;
    bool operator==(const LeafPart&) const = default;
};
struct Leaf {
    std::vector<LeafPart> parts; // none: the page's picture, on a leaf of its own
    float rows = 0.0f;           // what its rows and captions need
};

struct LeafPlan {
    float picture = 0.0f; // the picture's height over every leaf; 0 where it has a leaf of its own, or there is none
    float body = 0.0f;    // what each leaf has under the tabs
    std::vector<Leaf> leaves;
    bool tabs() const { return leaves.size() > 1; }
    bool pictureTurns() const { return !leaves.empty() && leaves.front().parts.empty(); }
};

namespace detail {
inline float leafNeed(const LeafGroup& group, const LeafPart& part) {
    float need = 0.0f;
    for (std::size_t i = part.first; i < part.first + part.count; ++i)
        need += group.rows[i].least;
    return need;
}
} // namespace detail

inline LeafPlan planLeaves(const LeafRoom& room, const std::vector<LeafGroup>& groups) {
    std::vector<LeafPart> whole;
    float all = 0.0f, tallest = 0.0f;
    for (std::size_t g = 0; g < groups.size(); ++g)
        if (!groups[g].rows.empty()) {
            whole.push_back({g, 0, groups[g].rows.size()});
            const float need = detail::leafNeed(groups[g], whole.back());
            all += need;
            tallest = std::max(tallest, need);
        }
    if (whole.size() > 1)
        all += room.caption * static_cast<float>(whole.size());

    const bool pictured = room.picture.most > 0.0f;
    const float least = pictured ? room.picture.least : 0.0f;
    // What is over the leaves' own needs goes to the picture, and what it cannot use to their rows.
    const auto finish = [&](LeafPlan plan, float tabs) {
        float rows = 0.0f;
        for (const Leaf& leaf : plan.leaves)
            rows = std::max(rows, leaf.rows);
        plan.picture = pictured && !plan.pictureTurns()
                           ? std::clamp(room.height - tabs - rows, least, std::max(least, room.picture.most))
                           : 0.0f;
        plan.body = std::max(0.0f, room.height - tabs - plan.picture);
        return plan;
    };
    if (whole.empty())
        return finish({.leaves = pictured ? std::vector<Leaf>{Leaf{}} : std::vector<Leaf>{}}, 0.0f);
    if (least + all <= room.height)
        return finish({.leaves = {Leaf{whole, all}}}, 0.0f);

    const bool stands = pictured && least + room.tabs + tallest <= room.height;
    const float body = room.height - room.tabs - (stands ? least : 0.0f);
    LeafPlan plan;
    if (pictured && !stands)
        plan.leaves.push_back({});
    // A list that can use all of a leaf has one to itself, whatever else would fit beside its fewest rows.
    const auto fills = [&](const LeafPart& part) {
        const auto& rows = groups[part.group].rows;
        for (std::size_t i = part.first; i < part.first + part.count; ++i)
            if (rows[i].most >= body)
                return true;
        return false;
    };
    const auto add = [&](const LeafPart& part) {
        const float need = detail::leafNeed(groups[part.group], part);
        if (!plan.leaves.empty() && !plan.leaves.back().parts.empty() && !fills(part) &&
            !fills(plan.leaves.back().parts.back())) {
            Leaf& leaf = plan.leaves.back();
            // The leaf's first group takes a caption too, once it is not alone.
            const float joined = leaf.rows + need + room.caption * (leaf.parts.size() == 1 ? 2.0f : 1.0f);
            if (joined <= body) {
                leaf.parts.push_back(part);
                leaf.rows = joined;
                return;
            }
        }
        plan.leaves.push_back({{part}, need});
    };
    for (const LeafPart& group : whole) {
        // A group taller than a leaf is cut between its rows.
        LeafPart part{group.group, 0, 0};
        float need = 0.0f;
        for (std::size_t i = 0; i < group.count; ++i) {
            const float row = groups[group.group].rows[i].least;
            if (part.count > 0 && need + row > body) {
                add(part);
                part = {group.group, i, 0};
                need = 0.0f;
            }
            ++part.count;
            need += row;
        }
        add(part);
    }
    return finish(std::move(plan), room.tabs);
}

// `room` shared among rows: what each needs, then the rest evenly as far as each can use it. A row alone takes no more
// than there is: a list shows fewer lines, not one cut by the window's edge.
inline std::vector<float> shareHeight(const std::vector<Span>& rows, float room) {
    if (rows.size() == 1)
        return {std::max(0.0f, std::min(room, rows.front().most))};
    std::vector<float> heights;
    heights.reserve(rows.size());
    for (const Span& row : rows) {
        heights.push_back(row.least);
        room -= row.least;
    }
    for (std::size_t turn = 0; turn < rows.size() && room > 0.01f; ++turn) {
        std::size_t growing = 0;
        for (std::size_t i = 0; i < rows.size(); ++i)
            growing += heights[i] < rows[i].most ? 1 : 0;
        if (growing == 0)
            break;
        const float each = room / static_cast<float>(growing);
        for (std::size_t i = 0; i < rows.size(); ++i)
            if (heights[i] < rows[i].most) {
                const float more = std::min(each, rows[i].most - heights[i]);
                heights[i] += more;
                room -= more;
            }
    }
    return heights;
}

} // namespace hba::kit
