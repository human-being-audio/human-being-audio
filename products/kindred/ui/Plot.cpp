// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Field.h"
#include <algorithm>
#include <cmath>

namespace kd::ui {
namespace {
using Pixel = juce::PixelARGB;
using Pixels = juce::Image::BitmapData;
bool shown(Visibility mask, Id i) { return mask.empty() || mask[i] != 0; }

// This layer is only 186 x 160. Expand each row once and reuse it for
// every scanline of the same cell. Only the last vertical blend is per pixel.
// The camera is axis aligned and both images are software RGB.
void backdrop(Pixels& dest, const juce::Image& density, Camera view, bool filtered) {
    const Pixels src(density, Pixels::readOnly);
    const float scale = static_cast<float>(view.scale);
    const float step = 1.f / (Field::cell * scale * view.zoom);
    const XY start = (XY{.5f, .5f} - view.origin * scale) * step;
    using RGB = juce::PixelRGB;
    const auto base = black.getPixelARGB();
    const auto width = static_cast<Id>(dest.width);
    std::array<std::vector<RGB>, 2> rows;
    for (auto& row : rows)
        row.resize(width);
    int last = -2;
    for (int y = 0; y < dest.height; ++y) {
        const float v = std::clamp(start.y + static_cast<float>(y) * step, 0.f, static_cast<float>(src.height - 1));
        const int line = static_cast<int>(v);
        for (int j = std::max(last + 2, line); j <= line + 1; ++j) {
            const auto* input = reinterpret_cast<const RGB*>(src.getLinePointer(std::min(j, src.height - 1)));
            auto& row = rows[static_cast<Id>(j & 1)];
            for (Id i = 0; i < width; ++i) {
                const float u =
                    std::clamp(start.x + static_cast<float>(i) * step, 0.f, static_cast<float>(src.width - 1));
                const int x = static_cast<int>(u);
                auto pixel = input[x];
                pixel.tween(input[std::min(x + 1, src.width - 1)],
                            static_cast<juce::uint32>((u - static_cast<float>(x)) * 256));
                pixel.tween(base, filtered ? 230u : 148u);
                row[i] = pixel;
            }
        }
        last = line;
        auto* out = dest.getLinePointer(y);
        const auto* a = reinterpret_cast<const juce::uint8*>(rows[static_cast<Id>(line & 1)].data());
        const auto* b = reinterpret_cast<const juce::uint8*>(rows[static_cast<Id>((line + 1) & 1)].data());
        const unsigned int mix = static_cast<unsigned int>((v - static_cast<float>(line)) * 256);
        for (Id i = 0; i < width * sizeof(RGB); ++i)
            out[i] = static_cast<juce::uint8>((a[i] * (256 - mix) + b[i] * mix) >> 8);
    }
}

// The disc edge is a one-pixel coverage ramp. Work with squared distances so
// subpixel centres stay continuous without a square root in the inner loop.
void disc(Pixels& px, XY centre, float radius, Pixel colour) {
    const auto x = centre.x - .5f, y = centre.y - .5f;
    const float edge = radius + .5f, outer = edge * edge, slope = 128.f / radius;
    const auto left = std::max(0, static_cast<int>(x - edge + 1));
    const auto right = std::min(px.width, static_cast<int>(x + edge + 1));
    const auto bottom = std::min(px.height, static_cast<int>(y + edge + 1));
    for (int j = std::max(0, static_cast<int>(y - edge + 1)); j < bottom; ++j) {
        auto* row = reinterpret_cast<juce::PixelRGB*>(px.getLinePointer(j));
        const auto dy = static_cast<float>(j) - y;
        const auto extent = outer - dy * dy;
        for (int i = left; i < right; ++i) {
            const float dx = static_cast<float>(i) - x;
            const float amount = slope * (extent - dx * dx);
            if (amount > 0)
                row[i].blend(colour, static_cast<juce::uint32>(std::min(256.f, amount)));
        }
    }
}

// Sample the contour along its longer axis. Thickness is measured in screen
// units, so a line stays fine even at maximum magnification.
void stroke(Pixels& px, XY a, XY b, float width, Pixel colour) {
    const bool steep = std::abs(a.y - b.y) > std::abs(a.x - b.x);
    if (steep) {
        std::swap(a.x, a.y);
        std::swap(b.x, b.y);
    }
    if (a.x > b.x)
        std::swap(a, b);
    const auto w = steep ? px.height : px.width, h = steep ? px.width : px.height;
    if (a.x == b.x || a.x >= static_cast<float>(w) || b.x <= 0)
        return;
    const auto slope = (b.y - a.y) / (b.x - a.x);
    const float edge = .5f * (1.f + width * std::sqrt(1.f + slope * slope));
    const int end = std::min(w, static_cast<int>(std::ceil(b.x)));
    for (int x = std::max(0, static_cast<int>(a.x)); x < end; ++x) {
        const float left = std::max(static_cast<float>(x), a.x), right = std::min(static_cast<float>(x + 1), b.x);
        const float centre = a.y + slope * (.5f * (left + right) - a.x) - .5f;
        const float alpha = 256.f * (right - left);
        const int bottom = std::min(h, static_cast<int>(centre + edge + 1.f));
        for (int y = std::max(0, static_cast<int>(centre - edge + 1.f)); y < bottom; ++y) {
            const float amount = std::clamp(edge - std::abs(centre - static_cast<float>(y)), 0.f, 1.f);
            auto* dest = steep ? px.getPixelPointer(y, x) : px.getPixelPointer(x, y);
            reinterpret_cast<juce::PixelRGB*>(dest)->blend(colour, static_cast<juce::uint32>(amount * alpha));
        }
    }
}
} // namespace

Plot::Plot(const Library& library) : cells(rows * columns) {
    for (Id i = 0; i < library.sounds.size(); ++i) {
        const auto& s = library.sounds[i];
        const auto p = local(s);
        const auto slot = static_cast<Id>(static_cast<int>(p.y) / side * columns + static_cast<int>(p.x) / side);
        cells.at(slot).push_back({p, i, region(s), s.confidence()});
    }
    overview = arrange({});
}

// Nested sets of actual samples. Space them in map units, so that panning
// never changes the winner, and keep each winner as more sounds appear.
// Index only accepted samples at each scale. The grid is temporary.
Plot::Levels Plot::arrange(Visibility mask) const {
    Id count = 0;
    for (const auto& cell : cells)
        count += cell.size();
    if (count < adaptiveThreshold ||
        (!mask.empty() && std::count(mask.begin(), mask.end(), 1) < static_cast<std::ptrdiff_t>(adaptiveThreshold)))
        return {};
    Levels levels(count, 32);
    std::vector<const Dot*> pending, placed;
    pending.reserve(count);
    placed.reserve(count);
    for (const auto& cell : cells)
        for (const auto& dot : cell)
            if (shown(mask, dot.id))
                pending.push_back(&dot);
    // Prefer confident classifications to ambiguous ones without a full sort.
    std::partition(pending.begin(), pending.end(), [](auto dot) { return dot->strength >= .8f; });
    std::vector<int> next(count);
    for (int zoom = 1; zoom <= 16 && !pending.empty(); zoom *= 2) {
        const float gap = 12.f / static_cast<float>(zoom);
        const int width = static_cast<int>(split / gap) + 3;
        const int heightCells = static_cast<int>((height - top) / gap) + 3;
        std::vector<int> grid(static_cast<Id>(heightCells * width), -1);
        auto key = [&](XY point) {
            return (static_cast<int>(point.y / gap) + 1) * width + static_cast<int>(point.x / gap) + 1;
        };
        auto insert = [&](Id index) {
            auto& head = grid[static_cast<Id>(key(placed[index]->point))];
            next[index] = head;
            head = static_cast<int>(index);
        };
        for (Id i = 0; i < placed.size(); ++i)
            insert(i);
        std::erase_if(pending, [&](const Dot* dot) {
            const int centre = key(dot->point);
            for (int row = -width; row <= width; row += width)
                for (int dx = -1; dx <= 1; ++dx)
                    for (int i = grid[static_cast<Id>(centre + row + dx)]; i >= 0; i = next[static_cast<Id>(i)])
                        if (dot->point.getDistanceSquaredFrom(placed[static_cast<Id>(i)]->point) < gap * gap)
                            return false;
            levels[dot->id] = static_cast<std::uint8_t>(zoom);
            placed.push_back(dot);
            insert(placed.size() - 1);
            return true;
        });
    }
    return levels;
}
template <class Visit> void Plot::each(Rect area, Visit visit) const {
    const int right = std::min(columns - 1, static_cast<int>(area.getRight()) / side);
    const int bottom = std::min(rows - 1, static_cast<int>(area.getBottom()) / side);
    const int start = std::max(0, static_cast<int>(area.getX()) / side);
    for (int y = std::max(0, static_cast<int>(area.getY()) / side); y <= bottom; ++y)
        for (int x = start; x <= right; ++x)
            for (auto& dot : cells[static_cast<Id>(y * columns + x)])
                visit(dot);
}

Id Plot::hit(XY point, float tolerance, Visibility mask, Id pin, float zoom, Visibility matches) const {
    const Visibility layer = mask.empty() ? Visibility(overview) : matches;
    auto best = tolerance * tolerance;
    Id id = none;
    each({point.x - tolerance, point.y - tolerance, 2 * tolerance, 2 * tolerance}, [&](const Dot& d) {
        if (pin != d.id && (!shown(mask, d.id) || (!layer.empty() && zoom <= .60f * layer[d.id])))
            return;
        const auto distance = point.getDistanceSquaredFrom(d.point);
        if (distance < best || (id != none && distance == best && d.id < id)) {
            best = distance;
            id = d.id;
        }
    });
    return id;
}

void Plot::drawDots(Dots& result, Camera view, Visibility mask, std::span<const Contour> lines,
                    const juce::Image& density, Visibility matches) const {
    const int w = split * view.scale, h = (height - top) * view.scale;
    if (result.image.getWidth() != w || result.image.getHeight() != h)
        result.image = juce::Image(juce::Image::RGB, w, h, true, juce::SoftwareImageType());
    const bool adaptive = !overview.empty();
    const bool shaded = density.isValid() && !view.high;
    if (!adaptive || !shaded)
        result.image.clear(result.image.getBounds(), black);
    result.groups.fill(false);
    result.drawn = 0;
    const float scale = static_cast<float>(view.scale);
    if (shaded && !adaptive) {
        Canvas g(result.image);
        const float size = Field::cell * scale * view.zoom;
        const auto offset = view.origin * scale - XY{size * .5f, size * .5f};
        g.setOpacity(mask.empty() ? 1.f : .25f);
        g.setImageResamplingQuality(Canvas::mediumResamplingQuality);
        g.drawImageTransformed(density, juce::AffineTransform::scale(size).translated(offset.x, offset.y));
    }
    Pixels px(result.image, Pixels::readWrite);
    if (shaded && adaptive)
        backdrop(px, density, view, !mask.empty());
    for (const auto& line : lines) {
        const auto a = (view.origin + line.a * view.zoom) * scale;
        const auto b = (view.origin + line.b * view.zoom) * scale;
        stroke(px, a, b, scale * 1.05f,
               line.colour.withMultipliedAlpha((adaptive ? .56f : 1.f) * (mask.empty() ? 1.f : .5f)).getPixelARGB());
    }
    const auto ring = ink.withAlpha(.82f).getPixelARGB();
    const float radius = overview.empty() ? view.radius : std::max(2.45f, view.radius);
    const float pad = radius * 1.06f + 1.5f;
    const Rect area{(-pad - view.origin.x) / view.zoom, (-pad - view.origin.y) / view.zoom,
                    (split + 2 * pad) / view.zoom, (height - top + 2 * pad) / view.zoom};
    // Dim sounds always go behind search hits, even in a dense stack of unisons.
    auto paint = [&](bool active) {
        const Visibility layer = active && !mask.empty() ? matches : Visibility(overview);
        each(area, [&](const Dot& d) {
            if (active != shown(mask, d.id))
                return;
            // Grow new points in place. At zero coverage they aren't targets.
            const float reveal =
                layer.empty() ? 1.f : std::min(1.f, (view.zoom / static_cast<float>(layer[d.id]) - .60f) * 2.5f);
            if (reveal <= 0.f || !area.contains(d.point))
                return;
            if (active) {
                ++result.drawn;
                result.groups[static_cast<Id>(d.group)] = true;
            }
            const auto pos = (view.origin + d.point * view.zoom) * scale;
            const float r = scale * radius * (.44f + .56f * reveal) * (.88f + .18f * d.strength);
            const auto colour = paintFor(d.group);
            if (active && !view.high && view.radius >= 3.5f)
                disc(px, pos, r + scale, black.withAlpha(.65f).getPixelARGB());
            if (view.high && active) {
                disc(px, pos, r + .425f * scale, ring);
                disc(px, pos, r - .425f * scale, colour.getPixelARGB());
            } else
                disc(px, pos, r, colour.withAlpha(reveal * (active ? .73f + .27f * d.strength : .105f)).getPixelARGB());
        });
    };
    if (!mask.empty())
        paint(false);
    paint(true);
}
} // namespace kd::ui
