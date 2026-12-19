// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "kd/layout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace kd {
namespace {
using Index = std::uint32_t;
using Graph = std::span<const std::vector<Neighbor>>;
using Cancel = std::function<bool()>;
constexpr Index empty = std::numeric_limits<Index>::max();

Point operator+(Point a, Point b) { return {a.x + b.x, a.y + b.y}; }
Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
Point operator*(Point a, float f) { return {a.x * f, a.y * f}; }
float squared(Point a) { return a.x * a.x + a.y * a.y; }
Point clip(Point p, Point b = kMapBounds) { return {std::clamp(p.x, -b.x, b.x), std::clamp(p.y, -b.y, b.y)}; }
bool closer(Neighbor a, Neighbor b) { return a.distance == b.distance ? a.index < b.index : a.distance < b.distance; }

// Dedicated deterministic stream. Library positions never depend on UI or playback state.
struct Random {
    Index state = 841;
    Index next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    float unit() { return static_cast<float>(next() >> 8) * 0x1p-24f; }
    Point offset() { return {unit() - .5f, unit() - .5f}; }
};

// Fit a single rotation and scale. Stretching axes independently changes neighbor order.
void orient(std::vector<Point>& points) {
    auto rotate = [](Point a, Point t) { return Point{a.x * t.x - a.y * t.y, a.x * t.y + a.y * t.x}; };
    float size = std::numeric_limits<float>::infinity();
    Point rotation{}, centre{};
    for (unsigned k = 0; k < 90; ++k) {
        float angle = std::numbers::pi_v<float> * static_cast<float>(k) / 90;
        Point t{std::cos(angle), std::sin(angle)};
        Point lo = rotate(points.front(), t), hi = lo;
        for (auto point : points) {
            auto a = rotate(point, t);
            lo = {std::min(a.x, lo.x), std::min(a.y, lo.y)};
            hi = {std::max(a.x, hi.x), std::max(a.y, hi.y)};
        }
        float next = std::max((hi.x - lo.x) / kMapBounds.x, (hi.y - lo.y) / kMapBounds.y);
        if (next < size) {
            rotation = t;
            centre = (hi + lo) * .5f;
            size = next;
        }
    }
    const float fill = std::min(.985f, std::sqrt(static_cast<float>(points.size()) / 48));
    const float scale = 2 * fill / std::max(size, 1e-8f);
    for (auto& point : points)
        point = clip((rotate(point, rotation) - centre) * scale);
}

// Refinement works in units of one point diameter. Keep the expensive geometric
// comparisons local, with a linked list per 3 x 3 cell and one link per sound.
struct Grid {
    Point extent;
    int width, height;
    std::vector<Index> heads, next;

    Grid(Index n, Point b)
        : extent(b), width(column(b.x) + 1), height(row(b.y) + 1),
          heads(static_cast<std::size_t>(width) * static_cast<unsigned>(height), empty), next(n) {}
    int column(float x) const { return static_cast<int>((x + extent.x) / 3); }
    int row(float y) const { return static_cast<int>((y + extent.y) / 3); }
    Index& cell(int x, int y) {
        return heads[static_cast<std::size_t>(x) + static_cast<std::size_t>(y) * static_cast<unsigned>(width)];
    }
    void clear() { std::ranges::fill(heads, empty); }
    void insert(Point p, Index i) {
        auto& h = cell(column(p.x), row(p.y));
        next[i] = h;
        h = i;
    }
    template <class F> void visit(Point p, float radius, F f) {
        int x0 = std::max(0, column(p.x - radius)), x1 = std::min(width - 1, column(p.x + radius));
        int y0 = std::max(0, row(p.y - radius)), y1 = std::min(height - 1, row(p.y + radius));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                for (Index i = cell(x, y); i != empty; i = next[i])
                    f(i);
    }

    // A new sound can be surrounded on all sides by fixed targets. Search horizontal
    // slices outward from its preferred position, skipping whole forbidden intervals.
    Point unoccupied(const std::vector<Point>& points, Point wanted) {
        Point best{};
        float cost = std::numeric_limits<float>::infinity();
        for (float y = 0; y * y < cost && y <= 2 * extent.y; y += .25f) {
            for (float dy : {y, -y}) {
                if (std::abs(wanted.y + dy) > extent.y)
                    continue;
                for (float dir : {1.f, -1.f}) {
                    Point q{wanted.x, wanted.y + dy};
                    while (std::abs(q.x) <= extent.x && squared(q - wanted) < cost) {
                        float step = 0;
                        visit(q, 1, [&](Index j) {
                            auto d = q - points[j];
                            if (squared(d) < 1)
                                step = std::max(step, std::sqrt(1 - d.y * d.y) - dir * d.x + .001f);
                        });
                        if (step == 0) {
                            cost = squared(q - wanted);
                            best = q;
                            if (cost == 0)
                                return best;
                            break;
                        }
                        q.x += dir * step;
                    }
                }
            }
        }
        if (!std::isfinite(cost))
            throw std::runtime_error("No free sample map position");
        return best;
    }
};

constexpr std::array<unsigned, 2> levels{5, 8};
constexpr unsigned chart = 20;
using Rings = std::array<float, levels.size()>;

// Each row contains the audio neighbors first, then nearby dots competing for
// their places. The radii move with the point as its visible density changes.
struct Node {
    Point anchor{}, velocity{};
    Rings radius{};
    std::array<Index, levels.back() + chart> links{};
    unsigned count = 0;

    void refresh(Grid& grid, const std::vector<Point>& points, Index i, std::span<const Neighbor> audio,
                 std::vector<Neighbor>& candidates, bool reset) {
        const auto nearest = static_cast<unsigned>(std::min<std::size_t>(chart, points.size() - 1));
        for (float range = 4;; range *= 2) {
            candidates.clear();
            grid.visit(points[i], range, [&](Index j) {
                if (i != j)
                    candidates.push_back({j, squared(points[i] - points[j])});
            });
            if (candidates.size() >= nearest)
                break;
        }
        std::partial_sort(candidates.begin(), candidates.begin() + nearest, candidates.end(), closer);
        const auto positives = static_cast<unsigned>(std::min<std::size_t>(levels.back(), audio.size()));
        for (unsigned k = 0; k < positives; ++k)
            links[k] = audio[k].index;
        count = positives;
        const auto end = links.begin() + positives;
        for (unsigned k = 0; k < nearest; ++k) {
            const auto j = candidates[k].index;
            if (std::find(links.begin(), end, j) == end)
                links[count++] = j;
        }
        if (reset)
            for (unsigned k = 0; k < levels.size(); ++k)
                radius[k] = std::max(1.f, candidates[std::min(nearest, levels[k]) - 1].distance);
    }
};

// A soft membership q = 1 / (1 + (distance²/radius²)^power). Repeatedly
// squaring the smaller ratio keeps sharp comparisons finite even on ties.
float inside(float distance, float radius, int squarings) {
    float ratio = std::min(radius, distance) / std::max(radius, distance);
    for (int b = 0; b < squarings; ++b)
        ratio *= ratio;
    return (distance < radius ? 1.f : ratio) / (1 + ratio);
}

struct Schedule {
    float progress, focus, step;
    int sharp;
    Schedule(int pass, int steps)
        : progress(static_cast<float>(pass) / static_cast<float>(steps)), focus(std::max(0.f, (progress - .4f) / .6f)),
          step(focus > 0 ? .2f * (1 - focus) + .003f : .3f * (1 - progress) + .016f),
          sharp(focus > 0 ? static_cast<int>(3 + focus * 3.5f) : 2) {}
};

// Rank one is a direct contest against the first audio hit. For each wider
// neighborhood, move its squared radius to admit k points. First optimize
// cross-entropy, then sharpen the boundary and maximize soft intersection.
// The fraction of true neighbors on that boundary corrects for its motion.
void forces(Node& node, Index i, std::span<const Neighbor> row, const std::vector<Point>& points,
            std::vector<Point>& delta, Schedule phase) {
    struct Edge {
        float distance, first;
        Rings membership;
    };
    std::array<Edge, levels.back() + chart> edges;
    Rings mass{}, hits{}, error{};
    // Ties have no unique nearest sound. Keep the wider neighborhoods in that case.
    const bool unique = !row.empty() && (row.size() == 1 || row[0].distance != row[1].distance);
    float rivals = 0;
    for (unsigned j = 0; j < node.count; ++j) {
        auto& edge = edges[j];
        edge.distance = .001f + squared(points[i] - points[node.links[j]]);
        if (j > 0 && unique) {
            edge.first = inside(edge.distance, edges[0].distance, phase.sharp);
            rivals += edge.first;
        }
        for (unsigned k = 0; k < levels.size() && levels[k] <= row.size(); ++k) {
            float q = inside(edge.distance, node.radius[k], phase.sharp);
            edge.membership[k] = q;
            float slope = q * (1 - q);
            mass[k] += slope;
            if (j < levels[k])
                hits[k] += slope;
            error[k] += (j < levels[k] ? 1.f : 0.f) - q;
        }
    }
    for (unsigned k = 0; k < levels.size(); ++k) {
        hits[k] /= mass[k] + 1e-5f;
        node.radius[k] *= 1 + std::clamp(error[k] * (phase.focus > 0 ? .03f : .12f), -.25f, .25f);
    }
    for (unsigned j = 0; j < node.count; ++j) {
        const auto& edge = edges[j];
        float push = unique ? 1.5f * (j == 0 ? -rivals : edge.first) / std::max(1.f, rivals) : 0;
        for (unsigned k = 0; k < levels.size() && levels[k] <= row.size(); ++k) {
            float q = edge.membership[k], target = j < levels[k] ? 1.f : 0.f;
            float u = q - target;
            if (phase.focus > 0)
                u = .015f * u + 4 * q * (1 - q) * (hits[k] - target);
            push += .8f * u;
        }
        float strength = push / edge.distance;
        if (edge.distance < 1.06f * 1.06f)
            strength += (1.06f / std::sqrt(edge.distance) - 1) * (45 * phase.progress * phase.progress);
        const Index other = node.links[j];
        auto force = (points[i] - points[other]) * strength;
        delta[i] = delta[i] + force;
        delta[other] = delta[other] - force;
    }
}

struct Projection {
    Graph graph;
    std::vector<Point>& points;
    std::span<const Index> moving;
    const Cancel& cancelled;
    const Index n = static_cast<Index>(graph.size());
    const float spacing = std::sqrt(4 * kMapBounds.x * kMapBounds.y / static_cast<float>(n));

    bool stop() const { return cancelled && cancelled(); }
    bool seed();
    bool refine();
    bool run();
};

// Smooth a deterministic starting field on the neighbor graph, then sample
// attractive edges with a local cosine bandwidth and repulsive pairs uniformly.
// On rescan the old map is the starting field, with all known points frozen.
bool Projection::seed() {
    Random random;
    std::vector<float> cumulative;
    std::vector<std::size_t> begin(n);
    for (Index i : moving) {
        points[i] = random.offset();
        const auto& row = graph[i];
        if (row.empty())
            continue;
        begin[i] = cumulative.size();
        float spread = std::max(row[std::min<std::size_t>(row.size(), 10) - 1].distance - row.front().distance, 1e-7f);
        float sum = 0;
        for (auto e : row) {
            sum += std::exp(-3.5f * (e.distance - row.front().distance) / spread);
            cumulative.push_back(sum);
        }
        for (std::size_t k = begin[i]; k < cumulative.size(); ++k)
            cumulative[k] /= sum;
    }
    const bool append = moving.size() < n;
    const float unit = std::min(12.f, spacing * .45f);
    if (append) {
        std::vector<bool> placed(n, true);
        for (Index i : moving)
            placed[i] = false;
        for (auto& point : points)
            point = point * (1 / unit);
        for (Index i : moving) {
            for (auto e : graph[i])
                if (placed[e.index]) {
                    points[i] = points[i] + points[e.index];
                    break;
                }
            placed[i] = true;
        }
    } else {
        auto tmp = points;
        for (unsigned pass = 0; pass < 12; ++pass) {
            if (stop())
                return false;
            for (Index i : moving) {
                Point sum = points[i];
                auto count = std::min<std::size_t>(graph[i].size(), 16);
                for (std::size_t k = 0; k < count; ++k)
                    sum = sum + points[graph[i][k].index] * (1 / static_cast<float>(count));
                tmp[i] = sum * .65f;
            }
            tmp.swap(points);
        }
        for (auto& point : points)
            point = point + random.offset() * .2f;
    }
    const int epochs = n < 4096 ? 420 : 150;
    for (int pass = 0; pass < epochs; ++pass) {
        if (stop())
            return false;
        float alpha = .65f * (1 - static_cast<float>(pass) / static_cast<float>(epochs));
        for (Index i : moving) {
            if (!graph[i].empty()) {
                const auto first = cumulative.data() + begin[i];
                auto k =
                    static_cast<std::size_t>(std::lower_bound(first, first + graph[i].size(), random.unit()) - first);
                Index j = graph[i][k].index;
                Point d = points[i] - points[j];
                Point force = d * (alpha / (1 + squared(d)));
                points[i] = points[i] - force;
                if (!append)
                    points[j] = points[j] + force;
            }
            for (unsigned sample = 0; sample < 5; ++sample) {
                auto d = points[i] - points[random.next() % n];
                float s = squared(d);
                points[i] = points[i] + d * (alpha * 1.8f / ((s + .10f) * (1 + s)));
            }
        }
    }
    if (append)
        for (auto& point : points)
            point = clip(point * unit);
    else
        orient(points);
    return true;
}

bool Projection::refine() {
    const float unit = std::min(12.02f, spacing * .40f);
    Grid grid(n, kMapBounds * (1 / unit));
    std::vector<Node> nodes(n);
    std::vector<Point> delta(n);
    for (Index i = 0; i < n; ++i) {
        points[i] = points[i] * (1 / unit);
        nodes[i].anchor = points[i];
    }
    std::vector<Neighbor> candidates;
    const int steps = static_cast<int>(std::clamp(12 * spacing, 96.f, 320.f));
    for (int pass = 0; pass < steps; ++pass) {
        if (stop())
            return false;
        if (pass % 12 == 0) {
            grid.clear();
            for (Index i = 0; i < n; ++i)
                grid.insert(points[i], i);
            for (Index i : moving) {
                if (i % 1024 == 0 && stop())
                    return false;
                nodes[i].refresh(grid, points, i, graph[i], candidates, pass == 0);
            }
        }
        std::ranges::fill(delta, Point{});
        Schedule phase(pass, steps);
        for (Index i : moving)
            forces(nodes[i], i, graph[i], points, delta, phase);
        for (Index i : moving) {
            auto& node = nodes[i];
            const float prior = (phase.focus > 0 ? .005f : .14f) / std::max(node.radius.back(), 1.f);
            auto f = delta[i] + (node.anchor - points[i]) * prior;
            node.velocity = node.velocity * .68f + f * (.32f / std::sqrt(.12f + squared(f)));
            points[i] = clip(points[i] + node.velocity * phase.step, grid.extent);
        }
    }
    grid.clear();
    auto pending = moving.begin();
    for (Index i = 0; i < n; ++i) {
        if (pending != moving.end() && i == *pending)
            ++pending;
        else
            grid.insert(points[i], i);
    }
    for (Index i : moving) {
        if (i % 1024 == 0 && stop())
            return false;
        points[i] = grid.unoccupied(points, points[i]);
        grid.insert(points[i], i);
    }
    for (auto& point : points)
        point = clip(point * unit);
    return true;
}

// Contract only actual near edges. A coarse edge inherits the smallest distance
// between its members. Unfold at each scale so distant neighborhoods do not
// fold through one another before fine adjustment.
bool Projection::run() {
    if (n <= 1024 || moving.size() < n)
        return seed() && refine();

    Random random;
    std::vector<Index> group(n, empty);
    std::vector<std::vector<Index>> groups;
    std::vector<Index> order(moving.begin(), moving.end());
    for (Index i = 0; i < n; ++i)
        std::swap(order[i], order[i + random.next() % (n - i)]);
    for (Index i : order) {
        if (group[i] != empty)
            continue;
        Index g = static_cast<Index>(groups.size());
        const auto limit = std::min<std::size_t>(graph[i].size(), 5);
        for (unsigned k = 0; k < limit; ++k) {
            auto j = group[graph[i][k].index];
            if (j != empty && groups[j].size() < 6) {
                g = j;
                break;
            }
        }
        if (g == groups.size())
            groups.emplace_back();
        auto& row = groups[g];
        group[i] = g;
        row.push_back(i);
        for (unsigned k = 0; k < limit && row.size() < 4; ++k) {
            auto j = graph[i][k].index;
            if (group[j] == empty) {
                group[j] = g;
                row.push_back(j);
            }
        }
    }
    // A hub or insulated components can leave almost nothing to contract.
    if (groups.size() >= graph.size() * 3 / 4)
        return seed() && refine();

    Neighbors coarse(groups.size());
    std::vector<Index> at(groups.size(), empty);
    for (Index g = 0; g < groups.size(); ++g) {
        if (g % 1024 == 0 && stop())
            return false;
        auto& row = coarse[g];
        for (Index i : groups[g]) {
            for (auto edge : graph[i]) {
                auto j = group[edge.index];
                if (g == j)
                    continue;
                if (at[j] == empty) {
                    at[j] = static_cast<Index>(row.size());
                    row.push_back({j, edge.distance});
                } else {
                    auto& distance = row[at[j]].distance;
                    distance = std::min(distance, edge.distance);
                }
            }
        }
        for (auto edge : row)
            at[edge.index] = empty;
        std::ranges::sort(row, closer);
        if (row.size() > 48)
            row.resize(48);
    }
    std::vector<Point> centres(coarse.size());
    std::vector<Index> indices(coarse.size());
    std::iota(indices.begin(), indices.end(), 0u);
    if (!Projection{coarse, centres, indices, cancelled}.run())
        return false;
    for (Index i : moving)
        points[i] = clip(centres[group[i]] + random.offset() * (spacing * .5f));
    return refine();
}
} // namespace

std::vector<Point> layout(Graph graph, const Cancel& cancelled, std::span<const Point> previous) {
    if (graph.size() > empty || previous.size() > graph.size())
        throw std::invalid_argument("Invalid map size");
    std::vector<Point> points(graph.size());
    std::vector<Index> moving;
    std::vector<Index> seen(graph.size(), empty);
    for (Index i = 0; i < graph.size(); ++i) {
        if (i % 1024 == 0 && cancelled && cancelled())
            return {};
        if (graph[i].empty() && graph.size() > 1)
            throw std::invalid_argument("Missing map neighbors");
        float last = 0;
        for (auto [j, d] : graph[i]) {
            if (j >= graph.size() || j == i || seen[j] == i || !(d >= last && d <= 2))
                throw std::invalid_argument("Invalid map neighbor");
            seen[j] = i;
            last = d;
        }
        if (i >= previous.size() || (std::isnan(previous[i].x) && std::isnan(previous[i].y)))
            moving.push_back(i);
        else if (std::abs(previous[i].x) <= kMapBounds.x && std::abs(previous[i].y) <= kMapBounds.y)
            points[i] = previous[i];
        else
            throw std::invalid_argument("Invalid prior map coordinate");
    }
    if (moving.empty() || points.size() < 2)
        return points;
    if (!Projection{graph, points, moving, cancelled}.run())
        return {};
    // Restore immutable coordinates bit for bit after the change of units.
    for (Index i = 0; i < previous.size(); ++i)
        if (std::isfinite(previous[i].x))
            points[i] = previous[i];
    return points;
}
} // namespace kd
