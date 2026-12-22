// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The stage's cards in an iPad's upright windows, where the design is drawn at 0.58 to 0.8 of its size and a finger
// still needs its square: the real editor laid out for fingers, pressed by the iPad's rules and read as it is drawn.
#include "fake_model.h"
#include "hl/ui/editor.h"

#include <hba/kit/shell.h>
#include <hba/ui/touch_router.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace {

using hl::ParamId;
using hl::ui::FakeModel;
using Pointer = hba::kit::Shell::Pointer;

constexpr int kShapers = static_cast<int>(hl::DriveMode::count);
constexpr float kDisplayScale = 2.0f; // every iPad's

struct Box { // in points
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    bool holds(float px, float py) const { return px > x && px < right() && py > y && py < bottom(); }
};

Box boxOf(const visage::Frame& frame) {
    const auto at = frame.positionInWindow();
    return {at.x, at.y, frame.width(), frame.height()};
}

void collect(const visage::Frame& parent, std::string_view start, std::vector<const visage::Frame*>& found) {
    for (const auto* child : parent.children()) {
        if (!child->isVisible())
            continue;
        if (std::string_view(child->name()).starts_with(start))
            found.push_back(child);
        collect(*child, start, found);
    }
}

// The editor in a window `width` points across, held upright: whole, or with its deck away over the keys.
struct Upright {
    FakeModel model;
    hl::ui::Editor editor{model};
    hba::kit::Shell& shell = editor.shell();

    Upright(int width, bool deck) {
        shell.setDisplayScale(kDisplayScale);
        shell.setTouch(true);
        editor.showDeck(deck);
        const int design = deck ? editor.defaultHeight() : editor.heightWithoutDeck();
        shell.openOffscreen(width, width * design / editor.defaultWidth());
        shell.advance(10);
    }

    std::vector<const visage::Frame*> showing(std::string_view start) {
        std::vector<const visage::Frame*> found;
        collect(editor.rootFrame(), start, found);
        return found;
    }
    std::vector<const visage::Frame*> shapers() { return showing("Shaper "); }

    void tap(float x, float y) {
        const float scale = shell.context().scale;
        shell.finger(1, Pointer::down, x / scale, y / scale);
        shell.finger(1, Pointer::up, x / scale, y / scale);
        shell.advance(40); // past a double tap
    }
};

struct Rgb {
    int r = 0, g = 0, b = 0;
    int brightest() const { return std::max({r, g, b}); }
};

// Letters in the shaper's gold and in the bloom's cyan, against the greys around them.
bool gold(Rgb c) { return c.r > c.b + 40; }
bool cyan(Rgb c) { return c.b > c.r + 40; }
bool grey(Rgb c) { return c.brightest() > 70 && !gold(c) && !cyan(c); }

// How many of the picture's pixels in `box` pass `test`, which is given each one's colour and its place in points.
template <class Test> int count(const visage::Screenshot& shot, const Box& box, Test&& test) {
    int n = 0;
    for (int row = 0; row < shot.height(); ++row)
        for (int column = 0; column < shot.width(); ++column) {
            const float x = (static_cast<float>(column) + 0.5f) / kDisplayScale;
            const float y = (static_cast<float>(row) + 0.5f) / kDisplayScale;
            if (!box.holds(x, y))
                continue;
            const std::uint8_t* p = shot.data() + (static_cast<std::ptrdiff_t>(row) * shot.width() + column) * 4;
            n += test(Rgb{p[0], p[1], p[2]}, x, y) ? 1 : 0;
        }
    return n;
}

} // namespace

TEST_CASE("Each shaper button shows whole, clear of the card's title, and takes a finger in every upright iPad window",
          "[ui][touch]") {
    // iPad mini, 10.9 and 11 inches, 11 inches at More Space, 13 inches.
    const int width = GENERATE(744, 820, 834, 907, 1024);
    const bool deck = GENERATE(true, false);
    CAPTURE(width, deck);
    Upright upright(width, deck);
    auto& model = upright.model;
    model.set(ParamId::driveAmt, 0.0f); // its gauge is gold too

    const auto shapers = upright.shapers();
    REQUIRE(shapers.size() == static_cast<std::size_t>(kShapers));
    const Box card = boxOf(*shapers.front()->parent());
    std::vector<Box> buttons;
    for (const auto* button : shapers) {
        CAPTURE(button->name());
        buttons.push_back(boxOf(*button));
        const Box& b = buttons.back();
        CHECK(b.x >= card.x);
        CHECK(b.right() <= card.right());
        CHECK(b.w >= hba::ui::TouchRouter::kTarget - 0.5f);
        if (buttons.size() > 1)
            CHECK(b.x > buttons[buttons.size() - 2].right());
    }

    for (int i = 0; i < kShapers; ++i) {
        CAPTURE(i);
        const Box& b = buttons[static_cast<std::size_t>(i)];
        upright.tap(b.x + b.w * 0.5f, b.y + b.h * 0.5f);
        CHECK(static_cast<int>(model.get(ParamId::driveMode)) == i);
        CHECK(model.get(ParamId::driveAmt) == 0.0f);

        // Only the button chosen is gold: gold on another is the title drawn over it.
        const auto shot = upright.shell.screenshot();
        for (int other = 0; other < kShapers; ++other)
            if (other != i) {
                CAPTURE(other);
                CHECK(count(shot, buttons[static_cast<std::size_t>(other)],
                            [](Rgb c, float, float) { return gold(c); }) == 0);
            }
    }

    // The card keeps its title: with a clean shaper (its curve is grey), gold off the buttons is only that.
    model.set(ParamId::driveMode, 0.0f);
    upright.shell.advance(10);
    const auto shot = upright.shell.screenshot();
    const auto title = [&](Rgb c, float x, float y) {
        return gold(c) && std::none_of(buttons.begin(), buttons.end(), [&](const Box& b) { return b.holds(x, y); });
    };
    CHECK(count(shot, card, title) > 20);
    // It stands on the buttons' row wherever they leave it room, so no gap is left in its place.
    if (buttons.front().x - card.x > 40.0f)
        CHECK(count(shot, {card.x, card.y, buttons.front().x - card.x, buttons.front().bottom() - card.y}, title) > 20);

    // A finger has about the room on each that the top bar gives it.
    for (const auto& small : upright.shell.host().touch().smallTargets(36.0f)) {
        CAPTURE(small.control->name(), small.largest);
        CHECK_FALSE(std::string_view(small.control->name()).starts_with("Shaper "));
    }
}

TEST_CASE("The bloom's title stays clear of its voice count in every upright iPad window", "[ui][touch]") {
    const int width = GENERATE(744, 820, 834, 907, 1024);
    const bool deck = GENERATE(true, false);
    CAPTURE(width, deck);
    Upright upright(width, deck);
    upright.model.set(ParamId::voiceMode, 2.0f); // Legato, its longest name
    upright.shell.advance(10);

    const auto shapers = upright.shapers();
    REQUIRE_FALSE(shapers.empty());
    const auto* shaper = shapers.front()->parent();
    const visage::Frame* bloom = nullptr; // the card beside it
    for (const auto* card : shaper->parent()->children())
        if (card->y() == shaper->y() && card->x() > shaper->x())
            bloom = card;
    REQUIRE(bloom != nullptr);
    CHECK(bloom->x() >= shaper->x() + shaper->width());

    const Box card = boxOf(*bloom);
    const float scale = upright.shell.context().scale;
    const Box head{card.x + 3.0f, card.y + 3.0f, card.w - 6.0f, 26.0f * scale - 4.0f};
    const auto shot = upright.shell.screenshot();
    float titleEnds = 0.0f, countStarts = card.right();
    count(shot, head, [&](Rgb c, float x, float) {
        if (cyan(c))
            titleEnds = std::max(titleEnds, x);
        else if (grey(c))
            countStarts = std::min(countStarts, x);
        return false;
    });
    CHECK(titleEnds > card.x);
    CHECK(countStarts - titleEnds >= 4.0f);
}

TEST_CASE("A tap on a filter's name opens its page and moves neither filter", "[ui][touch]") {
    Upright upright(834, true);
    auto& model = upright.model;
    model.set(ParamId::filt2Model, 1.0f);
    // Filter 2's orb the nearer to both names.
    model.set(ParamId::filt1Cutoff, 12000.0f);
    model.set(ParamId::filt2Cutoff, 60.0f);
    upright.shell.advance(10);
    const auto before = model.restParams();

    const float scale = upright.shell.context().scale;
    const auto tapName = [&](float designX) { upright.tap(designX * scale, 83.0f * scale); };
    tapName(620.0f);
    CHECK(upright.showing("Filter 1 Cutoff").size() == 1);
    CHECK(upright.showing("Filter 2 Cutoff").empty());
    tapName(770.0f);
    CHECK(upright.showing("Filter 1 Cutoff").empty());
    CHECK(upright.showing("Filter 2 Cutoff").size() == 1);

    for (const ParamId id : {ParamId::filt1Cutoff, ParamId::filt1Res, ParamId::filt2Cutoff, ParamId::filt2Res})
        CHECK(model.restParams()[id] == before[id]);
    CHECK(model.openGestures() == 0);

    // A filter that is off is turned on from its page, so its name opens it too.
    model.set(ParamId::filt2Model, 0.0f);
    tapName(620.0f);
    REQUIRE(upright.showing("Filter 2 Cutoff").empty());
    tapName(770.0f);
    CHECK(upright.showing("Filter 2 Cutoff").size() == 1);
}

TEST_CASE("A lifted finger leaves nothing lit on the filters' graph", "[ui][touch]") {
    Upright upright(834, true);
    upright.model.set(ParamId::filt2Model, 1.0f);
    upright.editor.setFocus(2); // Filter 1's page, the one its name opens
    upright.shell.advance(40);
    const auto picture = [&] {
        const visage::Screenshot shot = upright.shell.screenshot();
        return std::vector<std::uint8_t>(shot.data(), shot.data() + std::ptrdiff_t{4} * shot.width() * shot.height());
    };
    const auto before = picture();
    const float scale = upright.shell.context().scale;
    upright.tap(620.0f * scale, 83.0f * scale);
    const bool same = picture() == before; // a failed CHECK of the two would print them whole
    CHECK(same);
}
