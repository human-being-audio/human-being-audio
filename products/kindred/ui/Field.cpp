// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Field.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace kd::ui {
Rect captionBox(XY pos, float w, std::span<const Rect> obstacles) {
    constexpr float h = 37;
    const Rect safe{10, 82, split - 20, height - top - 164};
    Rect best;
    float cost = std::numeric_limits<float>::max();
    for (const float y : {pos.y - 61, pos.y + 21})
        for (const float x : {pos.x + 19, pos.x - w - 19}) {
            const auto tag = Rect{x, y, w, h}.constrainedWithin(safe);
            if (tag.expanded(15).contains(pos))
                continue;
            float overlap = 0;
            for (const auto& area : obstacles) {
                const auto collision = area.getIntersection(tag.expanded(5));
                overlap += collision.getWidth() * collision.getHeight();
            }
            if (overlap == 0)
                return tag;
            if (overlap < cost) {
                best = tag;
                cost = overlap;
            }
        }
    return best;
}

namespace {
constexpr int cell = Field::cell, nx = split / cell + 1, ny = (height - top) / cell + 1;
using Grid = std::vector<float>;
int offset(int x, int y) { return y * nx + x; }

struct Density {
    Grid field;
    XY mode;
    float peak = 0;
    explicit Density(const std::vector<XY>& points) : field(nx * ny) {
        // Integrate into pixels first. Work after this pass is independent of library size.
        for (auto p : points) {
            const auto x = juce::roundToInt(p.x / cell), y = juce::roundToInt(p.y / cell);
            ++field[static_cast<Id>(offset(x, y))];
        }
        constexpr int radius = 13;
        std::array<float, radius * 2 + 1> weights{};
        for (int i = -radius; i <= radius; ++i)
            weights[static_cast<Id>(i + radius)] = std::exp(-.5f * static_cast<float>(i * i) / 16.f);
        Grid tmp(nx * ny);
        for (int y = 0; y < ny; ++y)
            for (int x = 0; x < nx; ++x) {
                const float v = field[static_cast<Id>(offset(x, y))];
                if (v == 0)
                    continue;
                for (int i = std::max(-radius, -x); i <= std::min(radius, nx - x - 1); ++i)
                    tmp[static_cast<Id>(offset(x + i, y))] += v * weights[static_cast<Id>(i + radius)];
            }
        std::fill(field.begin(), field.end(), 0);
        for (int y = 0; y < ny; ++y)
            for (int x = 0; x < nx; ++x) {
                const float v = tmp[static_cast<Id>(offset(x, y))];
                if (v == 0)
                    continue;
                for (int i = std::max(-radius, -y); i <= std::min(radius, ny - y - 1); ++i)
                    field[static_cast<Id>(offset(x, y + i))] += v * weights[static_cast<Id>(i + radius)];
            }
        const auto max = std::max_element(field.begin(), field.end());
        peak = *max;
        const int index = static_cast<int>(max - field.begin());
        mode = {static_cast<float>(index % nx * cell), static_cast<float>(index / nx * cell)};
    }
    float at(int x, int y) const { return field[static_cast<Id>(offset(x, y))]; }

    // Use the same footprint and normalisation as the contour lines. Build once on
    // the layout worker. A change of scale only transforms this small image.
    void shade(juce::Image& image, Colour colour) const {
        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readWrite);
        for (int y = 0; y < ny; ++y)
            for (int x = 0; x < nx; ++x) {
                const float t = std::sqrt(at(x, y) / peak);
                if (t <= 0)
                    continue;
                const auto prior = pixels.getPixelColour(x, y);
                pixels.setPixelColour(x, y, prior.interpolatedWith(colour, .21f * t));
            }
    }
    void trace(std::vector<Contour>& lines, Colour colour) const {
        for (float level : {.026f, .070f, .165f, .31f, .52f, .76f}) {
            const float target = level * peak;
            const auto stroke = colour.withAlpha(.15f + .12f * level);
            for (int y = 0; y < ny - 1; ++y)
                for (int x = 0; x < nx - 1; ++x) {
                    const float a = at(x, y), b = at(x + 1, y), c = at(x + 1, y + 1), d = at(x, y + 1);
                    if ((a < target) == (b < target) && (b < target) == (c < target) && (c < target) == (d < target))
                        continue;
                    const XY p{static_cast<float>(x * cell), static_cast<float>(y * cell)};
                    std::array<XY, 4> points;
                    Id n = 0;
                    if ((a < target) != (b < target))
                        points[n++] = p.translated(cell * (target - a) / (b - a), 0);
                    if ((b < target) != (c < target))
                        points[n++] = p.translated(cell, cell * (target - b) / (c - b));
                    if ((c < target) != (d < target))
                        points[n++] = p.translated(cell * (target - d) / (c - d), cell);
                    if ((d < target) != (a < target))
                        points[n++] = p.translated(0, cell * (target - a) / (d - a));
                    for (Id i = 0; i < n; i += 2)
                        lines.push_back({points[i], points[i + 1], stroke});
                }
        }
    }
};

// Limit labels to free ground near the most concentrated part of a family.
void place(std::vector<Label>& placed, const Density& density, Region group, const std::vector<XY>& points,
           const Grid& occupancy, bool dense) {
    const auto title = Text(regionNames[static_cast<Id>(group)]);
    const float w = length(title.toUpperCase(), dense ? 15.f : 18.f, bold) + 26.f;
    if (dense) {
        if (placed.size() >= 8)
            return;
        // Stay near the local mode. A name that only fits on the other
        // side of the map is more misleading than omitting the name.
        const Rect safe{22, 104, split - 44, height - top - 208};
        for (int distance = 0; distance <= 120; distance += 12)
            for (int direction = 0; direction < 8; ++direction) {
                const auto p = density.mode.getPointOnCircumference(static_cast<float>(distance),
                                                                    static_cast<float>(direction) *
                                                                        juce::MathConstants<float>::pi * .25f);
                const Rect label{p.x - w * .5f, p.y - 16.f, w, 32};
                if (!safe.contains(label) || std::ranges::any_of(placed, [&](const Label& prior) {
                        return prior.area.expanded(40).intersects(label);
                    }))
                    continue;
                placed.push_back({label, group});
                return;
            }
        return;
    }
    float best = std::numeric_limits<float>::max();
    Rect area;
    const XY origin{centerX, centerY};
    for (int y = 17; y < ny - 17; ++y)
        for (int x = 6; x < nx - 6; ++x) {
            const XY p{static_cast<float>(x * cell), static_cast<float>(y * cell)};
            const auto d = p.getDistanceFrom(density.mode);
            if (d > 345.f)
                continue;
            const Rect label{p.x - w * .5f, p.y - 18, w, 36};
            if (label.getX() < 26 || label.getRight() > split - 26)
                continue;
            if (std::any_of(placed.begin(), placed.end(),
                            [&](const auto& other) { return other.area.expanded(12).intersects(label); }))
                continue;
            const int r = static_cast<int>(std::ceil((w * .5f + 10.f) / cell));
            bool free = true;
            for (int row = y - 5; free && row <= y + 5; ++row)
                for (int col = std::max(0, x - r); col <= std::min(nx - 1, x + r); ++col)
                    if (occupancy[static_cast<Id>(offset(col, row))] > 0) {
                        free = false;
                        break;
                    }
            if (!free)
                continue;
            const float preference = d - .56f * p.getDistanceFrom(origin);
            if (preference >= best)
                continue;
            float nearest = 1.e6f;
            for (auto dot : points)
                nearest = std::min(nearest, p.getDistanceFrom(dot));
            if (nearest > 160.f)
                continue;
            const float value = preference + std::abs(nearest - 65.f) * .6f;
            if (value < best) {
                best = value;
                area = label;
            }
        }
    if (!area.isEmpty())
        placed.push_back({area, group});
}
} // namespace

Field::Field(std::shared_ptr<const Library> data) : source(data) {
    density = juce::Image(juce::Image::RGB, nx, ny, true, juce::SoftwareImageType());
    density.clear(density.getBounds(), black);
    std::array<std::vector<XY>, regionNames.size()> groups;
    Grid occupancy(nx * ny);
    for (const auto& s : data->sounds) {
        const auto dot = local(s);
        groups[static_cast<Id>(region(s))].push_back(dot);
        occupancy[static_cast<Id>(offset(juce::roundToInt(dot.x / cell), juce::roundToInt(dot.y / cell)))] = 1;
    }
    std::array<Id, regionNames.size()> order;
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](Id a, Id b) { return groups[a].size() > groups[b].size(); });
    for (auto i : order) {
        if (groups[i].size() < 5)
            break;
        const auto group = static_cast<Region>(i);
        const Density layer(groups[i]);
        layer.shade(density, paintFor(group));
        layer.trace(contours, paintFor(group));
        place(labels, layer, group, groups[i], occupancy, data->sounds.size() >= Plot::adaptiveThreshold);
    }
}
} // namespace kd::ui
