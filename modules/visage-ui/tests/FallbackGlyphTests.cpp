// SPDX-License-Identifier: GPL-3.0-or-later
// A character the embedded Inter lacks, which a player's own preset, shape or macro name can hold: the system's font
// draws it, in the text's colour as Inter's are drawn, and an emoji in its own. Where no font of the system has the
// character, the box drawn in its place is held to the same. In a menu it is MenuTests.cpp's.
#include <hba/kit/field.h>
#include <hba/kit/shell.h>
#include <hba/kit/text.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using hba::kit::Context;

class PlainModel final : public hba::kit::Model {
  public:
    int paramCount() const override { return 0; }
    const hba::kit::ParamInfo& param(int) const override { return none_; }
    float get(int) const override { return 0.0f; }
    void begin(int) override {}
    void set(int, float) override {}
    void end(int) override {}
    std::string format(int, float) const override { return {}; }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

  private:
    hba::kit::ParamInfo none_{};
};

using Rgb = std::array<float, 3>;
Rgb rgb(unsigned argb) {
    return {static_cast<float>((argb >> 16) & 0xffu), static_cast<float>((argb >> 8) & 0xffu),
            static_cast<float>(argb & 0xffu)};
}

struct Strokes {
    int solid = 0; // pixels at least two thirds ink
    int stray = 0; // pixels that no share of the ink over the ground gives
};

// A part of a picture, in its pixels.
struct Area {
    int x = 0, y = 0, width = 0, height = 0;
};

Strokes strokes(const visage::Screenshot& picture, const Area& area, unsigned groundArgb, unsigned inkArgb) {
    const Rgb ground = rgb(groundArgb), ink = rgb(inkArgb);
    Strokes found;
    for (int y = area.y; y < area.y + area.height; ++y) {
        for (int x = area.x; x < area.x + area.width; ++x) {
            const auto* pixel = picture.data() + 4 * (y * picture.width() + x);
            float along = 0.0f, length = 0.0f, off = 0.0f;
            for (std::size_t c = 0; c < 3; ++c) {
                along += (static_cast<float>(pixel[c]) - ground[c]) * (ink[c] - ground[c]);
                length += (ink[c] - ground[c]) * (ink[c] - ground[c]);
            }
            const float share = std::clamp(along / length, 0.0f, 1.0f);
            for (std::size_t c = 0; c < 3; ++c)
                off = std::max(off, std::abs(static_cast<float>(pixel[c]) - std::lerp(ground[c], ink[c], share)));
            found.solid += share >= 0.66f ? 1 : 0;
            found.stray += off > 6.0f ? 1 : 0;
        }
    }
    return found;
}

// The yellows of a moon, which every system's emoji font draws in its own.
int yellowPixels(const visage::Screenshot& picture) {
    int found = 0;
    for (int i = 0; i < picture.width() * picture.height(); ++i) {
        const auto* pixel = picture.data() + 4 * i;
        found += pixel[0] > 180 && pixel[1] > 120 && pixel[0] - pixel[2] > 60 ? 1 : 0;
    }
    return found;
}

constexpr unsigned kGround = 0xff2040c0;

// What `draw` draws over kGround in a window of that size, on a display of that scale. Windows takes most of a second
// to open one, so a test draws its cases side by side.
visage::Screenshot drawn(int width, int height, float display,
                         const std::function<void(visage::Canvas&, const Context&)>& draw) {
    PlainModel model;
    Context context(model);
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    hba::kit::Shell shell(context, w, h);
    visage::Frame sheet;
    sheet.onDraw() = [&](visage::Canvas& canvas) {
        canvas.setColor(kGround);
        canvas.fill(0.0f, 0.0f, sheet.width(), sheet.height());
        draw(canvas, context);
    };
    shell.place(&sheet, {0.0f, 0.0f, w, h});
    shell.finish();
    shell.setDisplayScale(display);
    shell.openOffscreen(width, height);
    auto picture = shell.screenshot();
    shell.release();
    return picture;
}

} // namespace

TEST_CASE("A character Inter lacks is drawn in the text's colour", "[kit][text]") {
    // Han, kana, Hangul, Hebrew, and é, which Inter has.
    const std::vector<std::string> names = {"夜", "よる", "밤", "לילה", "é"};
    const std::vector<unsigned> inks = {0xffff6000u, 0xfff4f2ecu, 0xff050505u};
    constexpr int kCellWidth = 180, kCellHeight = 60;
    // A column for each name; for each ink, a row of plain text and one of caps.
    const int width = kCellWidth * static_cast<int>(names.size());
    const int height = kCellHeight * 2 * static_cast<int>(inks.size());
    for (const int display : {1, 2}) {
        const auto picture =
            drawn(width, height, static_cast<float>(display), [&](visage::Canvas& canvas, const Context& context) {
                for (std::size_t n = 0; n < names.size(); ++n) {
                    for (std::size_t i = 0; i < inks.size(); ++i) {
                        const float x = static_cast<float>(kCellWidth) * static_cast<float>(n) + 10.0f;
                        const float y = static_cast<float>(kCellHeight * 2) * static_cast<float>(i);
                        hba::kit::text(canvas, context, names[n], x, y, 160.0f, 60.0f, 28.0f, 1.0f,
                                       hba::kit::Weight::regular, visage::Font::kLeft, inks[i]);
                        hba::kit::caps(canvas, context, names[n], x, y + 60.0f, 60.0f, 1.0f, 28.0f, visage::Font::kLeft,
                                       0.0f, inks[i]);
                    }
                }
            });
        REQUIRE(picture.width() == width * display);
        REQUIRE(picture.height() == height * display);
        for (std::size_t n = 0; n < names.size(); ++n) {
            for (std::size_t row = 0; row < inks.size() * 2; ++row) {
                const unsigned ink = inks[row / 2];
                INFO(names[n] << (row % 2 == 0 ? " as text" : " as caps") << " in " << std::hex << ink
                              << " at a display's scale of " << display);
                const auto found =
                    strokes(picture,
                            {static_cast<int>(n) * kCellWidth * display, static_cast<int>(row) * kCellHeight * display,
                             kCellWidth * display, kCellHeight * display},
                            kGround, ink);
                CHECK(found.solid > 20);
                CHECK(found.stray == 0);
            }
        }
    }
}

TEST_CASE("A text field shows a character Inter lacks in its ink", "[kit][text]") {
    PlainModel model;
    Context context(model);
    const auto typed = [&](const std::string& name) {
        hba::kit::Shell shell(context, 240.0f, 60.0f);
        hba::kit::EditField field(context);
        // Its border and its rounded corners lie outside the window: only the well and the text are drawn.
        shell.place(&field, {-20.0f, -20.0f, 280.0f, 100.0f});
        shell.finish();
        shell.setDisplayScale(2.0f);
        shell.openOffscreen(240, 60);
        field.keepOpen(28.0f, "", [](const std::string&) {});
        field.setMargin(60.0f, 0.0f);
        field.setText(name);
        const auto picture = shell.screenshot();
        const auto found =
            strokes(picture, {0, 0, picture.width(), picture.height()}, context.theme.field, context.theme.ink);
        shell.release();
        return found;
    };
    for (const std::string name : {"夜", "é"}) {
        INFO(name);
        const auto found = typed(name);
        CHECK(found.solid > 20);
        CHECK(found.stray == 0);
    }
}

TEST_CASE("An emoji keeps its own colours in text of any colour", "[kit][text]") {
    // The ghost is mostly white, as a plain character's pixels are before the text colours them.
    const std::vector<std::string> emoji = {"🌙", "👻", "🔥"};
    const std::vector<unsigned> inks = {0xffffffffu, 0xff050505u, 0xffff6000u};
    constexpr int kCell = 60;
    const int width = kCell * static_cast<int>(emoji.size());
    // A row for each ink, then one of half-faded text.
    const int height = kCell * static_cast<int>(inks.size() + 1);
    const auto picture = drawn(width, height, 1.0f, [&](visage::Canvas& canvas, const Context& context) {
        for (std::size_t e = 0; e < emoji.size(); ++e) {
            for (std::size_t row = 0; row <= inks.size(); ++row) {
                const bool faded = row == inks.size();
                hba::kit::text(canvas, context, emoji[e], static_cast<float>(kCell) * static_cast<float>(e) + 10.0f,
                               static_cast<float>(kCell) * static_cast<float>(row), 50.0f, 60.0f, 28.0f,
                               faded ? 0.5f : 1.0f, hba::kit::Weight::regular, visage::Font::kLeft,
                               faded ? inks.front() : inks[row]);
            }
        }
    });
    REQUIRE(picture.width() == width);
    REQUIRE(picture.height() == height);
    const Rgb ground = rgb(kGround);
    for (std::size_t e = 0; e < emoji.size(); ++e) {
        int drawnPixels = 0;
        std::vector<int> off(inks.size() + 1);
        for (int y = 0; y < kCell; ++y) {
            for (int x = 0; x < kCell; ++x) {
                const auto at = [&](std::size_t row, std::size_t c) {
                    const int line = static_cast<int>(row) * kCell + y;
                    const int column = static_cast<int>(e) * kCell + x;
                    return static_cast<float>(picture.data()[4 * (line * width + column) + static_cast<int>(c)]);
                };
                bool inked = false;
                for (std::size_t c = 0; c < 3; ++c) {
                    inked = inked || std::abs(at(0, c) - ground[c]) > 40.0f;
                    for (std::size_t row = 1; row <= inks.size(); ++row) {
                        const float wanted = row < inks.size() ? at(0, c) : std::lerp(ground[c], at(0, c), 0.5f);
                        off[row] = std::max(off[row], static_cast<int>(std::abs(at(row, c) - wanted)));
                    }
                }
                drawnPixels += inked ? 1 : 0;
            }
        }
        INFO(emoji[e]);
        CHECK(drawnPixels > 100);
        for (std::size_t row = 1; row < inks.size(); ++row) {
            INFO("in " << std::hex << inks[row]);
            CHECK(off[row] <= 3);
        }
        CHECK(off[inks.size()] <= 3); // half as strong in text half as strong
    }
}

TEST_CASE("An emoji beside a character Inter lacks leaves that character the text's colour", "[kit][text]") {
    constexpr unsigned kInk = 0xff050505;
    float end = 0.0f; // where the first character ends
    const auto picture = drawn(240, 60, 2.0f, [&](visage::Canvas& canvas, const Context& context) {
        end = 10.0f + hba::kit::textWidth(context, "夜", 28.0f);
        hba::kit::text(canvas, context, "夜🌙", 10.0f, 0.0f, 220.0f, 60.0f, 28.0f, 1.0f, hba::kit::Weight::regular,
                       visage::Font::kLeft, kInk);
    });
    const auto han = strokes(picture, {0, 0, static_cast<int>(end * 2.0f), picture.height()}, kGround, kInk);
    CHECK(han.solid > 20);
    CHECK(han.stray == 0);
    CHECK(yellowPixels(picture) > 100);
}

TEST_CASE("An emoji has its own colours in the first frame it is drawn in", "[kit][text]") {
    // An editor may draw a name once and leave it. An editor's window draws more than one frame before a picture of it
    // can be taken, so this is a canvas of its own, in a size of text that nothing else here has drawn.
    PlainModel model;
    const Context context(model);
    visage::Canvas canvas;
    canvas.setWindowless(60, 60);
    canvas.setColor(kGround);
    canvas.fill(0.0f, 0.0f, 60.0f, 60.0f);
    hba::kit::text(canvas, context, "🌙", 10.0f, 0.0f, 50.0f, 60.0f, 31.0f, 1.0f, hba::kit::Weight::regular,
                   visage::Font::kLeft, 0xff050505u);
    CHECK(yellowPixels(canvas.takeScreenshot()) > 50);
}
