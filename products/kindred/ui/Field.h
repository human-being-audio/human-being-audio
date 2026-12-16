// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"

namespace kd::ui {
// The family captions on the map, in the caption voice a size up.
inline constexpr float labelSize = 12;
struct Label {
    Rect area;
    Region group;
};
Rect captionBox(XY pos, float widthPx, std::span<const Rect> obstacles);
struct Contour {
    XY a, b;
    Colour colour;
};
struct Field {
    std::weak_ptr<const Library> source;
    static constexpr int cell = 6;
    juce::Image density;
    std::vector<Contour> contours;
    std::vector<Label> labels;
    explicit Field(std::shared_ptr<const Library> library);
};
inline constexpr float centerX = 555, centerY = 463, worldScale = 1.045f;
inline XY local(const Sound& s) { return {centerX + s.point.x * worldScale, centerY + s.point.y * worldScale}; }
using Visibility = std::span<const std::uint8_t>;
struct Camera {
    XY origin;
    float zoom, radius;
    bool high;
    int scale;
    bool operator==(const Camera&) const = default;
};
struct Dots {
    juce::Image image;
    std::array<bool, regionNames.size()> groups{};
    Id drawn{};
};

// Same positions and cell boundaries for every pixel and every pointer event.
class Plot {
  public:
    explicit Plot(const Library& library);
    static constexpr Id adaptiveThreshold = 2500;
    using Levels = std::vector<std::uint8_t>;
    Levels arrange(Visibility mask) const;
    Id hit(XY location, float tolerance, Visibility mask, Id pin, float zoom = 64.f, Visibility matches = {}) const;
    void drawDots(Dots& result, Camera view, Visibility mask, std::span<const Contour> lines = {},
                  const juce::Image& density = {}, Visibility matches = {}) const;

  private:
    struct Dot {
        XY point;
        Id id;
        Region group;
        float strength;
    };
    // A search gets its own set of representatives, so even a single match
    // hidden inside a dense cluster will be drawn and can be picked.
    Levels overview;
    static constexpr int side = 24, columns = split / side + 1, rows = (height - top) / side + 1;
    std::vector<std::vector<Dot>> cells;
    template <class Visit> void each(Rect area, Visit visit) const;
};
} // namespace kd::ui
