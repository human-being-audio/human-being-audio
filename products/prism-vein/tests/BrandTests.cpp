// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "mark_geometry.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <numbers>
#include <sstream>
#include <string>

namespace {
std::string readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string format(const char* pattern, double a, double b, double c, double d, double e, double f) {
    char out[160];
    std::snprintf(out, sizeof out, pattern, a, b, c, d, e, f);
    return out;
}
} // namespace

TEST_CASE("The editor draws the mark brand/build.py writes", "[brand]") {
    using namespace pv::ui::mark;
    const std::string svg = readFile(PV_BRAND_DIR "/logo/prism-vein-mark-on-dark.svg");
    REQUIRE_FALSE(svg.empty());
    const auto has = [&](const std::string& part) {
        INFO("the SVG has no `" << part << "`: ui/src/mark_geometry.h and brand/build.py must change together");
        CHECK(svg.find(part) != std::string::npos);
    };

    const double mark = kMark, middle = 0.5 * kMark, apex = kApex, base = kBase, height = kHeight;
    has(format("width=\"%g\" height=\"%g\"", mark, mark, 0, 0, 0, 0));
    has(format("stroke-width=\"%g\"", kStroke, 0, 0, 0, 0, 0));
    has(format("d=\"M%g,%g L%g,%g L%g,%g Z\"", apex, middle - 0.5 * height, apex - 0.5 * base, middle + 0.5 * height,
               apex + 0.5 * base, middle + 0.5 * height));

    const double face = std::hypot(0.5 * base, height);
    const double downX = 0.5 * base / face, downY = height / face;
    const double entry = apex - 0.25 * base;
    const double out = apex + 0.25 * base + kClear * face / height;
    const double end = mark - 0.5 * kStroke;
    has(format("d=\"M%g,%g H%g\"", 0.5 * kStroke, middle, entry, 0, 0, 0));
    has(format("<circle cx=\"%g\" cy=\"%g\" r=\"%g\"", entry, middle, kDot, 0, 0, 0));
    for (int vein = -1; vein <= 1; ++vein) {
        const double side = vein;
        const double x = out + side * kAlong * downX, y = middle + side * kAlong * downY;
        const double y1 = y + (end - x) * std::tan(side * kFanDegrees * std::numbers::pi / 180.0);
        has(format("d=\"M%.2f,%.2f L%g,%.2f\"", x, y, end, y1, 0, 0));
    }
}
