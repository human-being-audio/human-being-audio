// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Field.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>

TEST_CASE("Field contours and legible labels follow the indexed sounds") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto lib = std::make_shared<kd::Library>();
    for (int i = 0; i < 60; ++i) {
        auto& s = lib->sounds.emplace_back();
        s.point = {static_cast<float>(i % 6) * 16.f + (i < 30 ? -242.f : 130.f),
                   static_cast<float>((i % 30) / 6) * 16.f};
        s.scores[i < 30 ? 0 : 1] = 1;
    }
    kd::ui::Field art(lib);
    REQUIRE(art.labels.size() == 2);
    CHECK_FALSE(art.labels.front().area.intersects(art.labels.back().area));
    for (const auto& label : art.labels) {
        CHECK(label.area.getY() > 68);
        for (const auto& s : lib->sounds)
            CHECK_FALSE(label.area.expanded(3).contains(kd::ui::local(s)));
    }
    CHECK(art.contours.size() > 100);
    for (auto& stroke : art.contours) {
        CHECK(stroke.a.getDistanceFrom(stroke.b) < 9.f);
        CHECK(stroke.colour.getAlpha() > 16);
    }
}

TEST_CASE("Field proximity respects camera edges, strict boundaries and filtered ties", "[field]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto lib = std::make_shared<kd::Library>();
    lib->sounds.resize(10001);
    for (kd::Id i = 0; i < lib->sounds.size(); ++i) {
        auto& s = lib->sounds[i];
        s.scores[i % 17] = 1.f;
        s.point = {static_cast<float>((i * 157) % 951) - 475.f, static_cast<float>((i * 237) % 663) - 331.f};
    }
    lib->sounds[1].point = lib->sounds[0].point;
    kd::ui::Plot field(*lib);
    const auto origin = kd::ui::local(lib->sounds[0]);
    std::vector<std::uint8_t> visible(lib->sounds.size(), 1);
    CHECK(field.hit(origin, 1, visible, kd::none) == 0);
    visible[0] = 0;
    CHECK(field.hit(origin, 1, visible, kd::none) == 1);
    CHECK(field.hit(origin, 1, visible, 0) == 0);
    CHECK(field.hit(origin.translated(-1.f, 0), 1, visible, 0) == kd::none);
    std::fill(visible.begin(), visible.end(), 0);
    for (kd::Id i = 0; i < visible.size(); i += 3)
        visible[i] = 1;
    for (kd::Id k = 0; k < 384; ++k) {
        const auto id = (k * 87) % visible.size();
        const float r = 11.f / static_cast<float>(1u << (k % 7));
        const auto point = kd::ui::local(lib->sounds[id]).translated(.7f * r, -.13f * r);
        auto expected = kd::none;
        auto distance = r * r;
        for (kd::Id i = 0; i < visible.size(); ++i) {
            if (!visible[i] && i != k)
                continue;
            const auto d = point.getDistanceSquaredFrom(kd::ui::local(lib->sounds[i]));
            if (d < distance) {
                expected = i;
                distance = d;
            }
        }
        CHECK(field.hit(point, r, visible, k) == expected);
    }
}

TEST_CASE("Dot layer keeps hits legible over hidden sounds and resolves both display scales", "[field]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto lib = std::make_shared<kd::Library>();
    for (int i = 0; i < 80; ++i) {
        auto& s = lib->sounds.emplace_back();
        s.scores[i ? 1 : 0] = 1.f;
        s.point = {0, 0};
    }
    kd::ui::Plot field(*lib);
    std::vector<std::uint8_t> mask(lib->sounds.size(), 0);
    mask[0] = 1;
    for (int scale : {1, 2}) {
        kd::ui::Dots layer;
        field.drawDots(layer, {{0, 0}, 1, 5, false, scale}, mask);
        const auto colour = layer.image.getPixelAt(555 * scale, 463 * scale);
        CHECK(colour == kd::ui::paintFor(kd::ui::Region::kicks));
        CHECK(layer.groups[0]);
        CHECK_FALSE(layer.groups[1]);
        field.drawDots(layer, {{-100, -40}, 1, 5, true, scale}, {});
        CHECK(layer.image.getPixelAt(555 * scale, 463 * scale) == kd::ui::black);
        CHECK(layer.image.getPixelAt(455 * scale, 423 * scale) == kd::ui::paintFor(kd::ui::Region::snares));
        CHECK(layer.groups[0]);
        CHECK(layer.groups[1]);
        field.drawDots(layer, {{-555, -463}, 1, 5, false, scale}, {});
        CHECK_FALSE(layer.image.getPixelAt(0, 0) == kd::ui::black);
    }
}

TEST_CASE("Contours stay thin through continuous zoom and right on the viewport edge", "[field]") {
    using namespace kd::ui;
    juce::ScopedJuceInitialiser_GUI gui;
    const kd::Library empty;
    Plot field(empty);
    const std::array strokes{Contour{{555, 447}, {555, 479}, ink}, Contour{{539, 463}, {571, 463}, ink}};
    Dots layer;
    for (int scale : {1, 2})
        for (float zoom : {1.f, 1.1f, 3.f, 9.f, 64.f}) {
            Camera view{{555.f * (1 - zoom), 463.f * (1 - zoom)}, zoom, 3.f, false, scale};
            field.drawDots(layer, view, {}, strokes);
            int across = 0, vertical = 0;
            for (int k = -40; k < 40; ++k) {
                across += layer.image.getPixelAt(555 * scale + k, 456 * scale).getBrightness() > .1f;
                vertical += layer.image.getPixelAt(550 * scale, 463 * scale + k).getBrightness() > .1f;
            }
            CHECK(across >= scale);
            CHECK(across <= scale + 2);
            CHECK(vertical == across);
            view.origin.x -= 555.f;
            field.drawDots(layer, view, {}, strokes);
            CHECK(layer.image.getPixelAt(0, 456 * scale).getBrightness() > .1f);
        }
}

TEST_CASE("Names with a shared prefix keep the note and take visible in the rail and orbit", "[filenames]") {
    juce::ScopedJuceInitialiser_GUI gui;
    using namespace kd::ui;
    const auto dots = Text::charToString(0x2026);
    const Text shortName = "Low tom 04";
    const Text prefix = "Studio_Sessions_Dark_Drum_Collection_2026__Room_Mics_Snare_F#3_";
    for (float available : {166.f, 198.f, 280.f}) {
        CHECK(sampleLabel(shortName, available, 16.5f) == shortName);
        CHECK(sampleLabel({}, available, 16.5f).isEmpty());
        for (Text take : {"Vel_045", "Vel_051", "Vel_114"}) {
            const auto label = sampleLabel(prefix + take, available, 16.5f);
            CHECK(label.startsWith("Stu"));
            CHECK(label.contains(dots));
            CHECK(label.endsWith(take));
            CHECK(length(label, 16.5f) <= available);
        }
    }
}

TEST_CASE("The name of the focused sound leaves room for headings, map controls and the pin", "[callout]") {
    using namespace kd::ui;
    const std::array titles{Rect{475, 339, 97, 33}, Rect{182, 415, 92, 35}};
    const Rect safe{10, 82, split - 20, height - top - 164};
    for (const float x : {-8.f, 22.f, 421.f, 713.f, 1099.f, 1117.f}) {
        for (const float y : {5.f, 77.f, 155.f, 408.f, 825.f, 901.f, 961.f}) {
            const XY point{x, y};
            const auto tag = captionBox(point, 298, titles);
            CHECK(safe.contains(tag));
            CHECK_FALSE(tag.expanded(13).contains(point));
            CHECK(tag.getWidth() == 298.f);
        }
    }
    auto tag = captionBox({421, 408}, 298, titles);
    for (auto title : titles)
        CHECK_FALSE(title.intersects(tag));
    const std::array pin{Rect{490, 343, 34, 34}};
    CHECK_FALSE(captionBox({421, 408}, 298, pin).intersects(pin[0]));
}

TEST_CASE("Map illumination follows the density grid through pan and zoom without shifting hits") {
    juce::ScopedJuceInitialiser_GUI gui;
    using namespace kd::ui;
    auto lib = std::make_shared<kd::Library>();
    for (int i = 0; i < 25; ++i) {
        auto& sound = lib->sounds.emplace_back();
        sound.scores[1] = 1;
        sound.point = {0, 0};
    }
    const Field art(lib);
    const Plot plot(*lib);
    Dots layer;
    for (int scale : {1, 2}) {
        const Camera view{{285 - 555 * 2, 315 - 463 * 2}, 2, 5, false, scale};
        plot.drawDots(layer, view, {}, {}, art.density);
        CHECK(layer.image.getPixelAt(285 * scale, 315 * scale) == paintFor(Region::snares));
        CHECK(layer.image.getPixelAt(299 * scale, 315 * scale).getRed() > black.getRed() + 14);
        CHECK(layer.image.getPixelAt(99 * scale, 315 * scale) == black);
        CHECK(plot.hit({555, 463}, 2, {}, kd::none) == 0);
    }
}

TEST_CASE("Only keyboard navigation lights an action's focus cue, including a click on the same control") {
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::Component panel;
    kd::ui::Action action;
    action.setup(panel, "test", "Test", [](auto& g, auto, bool) { g.fillAll(kd::ui::desk); }, [] {});
    action.setSize(100, 48);
    const auto bright = [&] {
        auto image = action.createComponentSnapshot(action.getLocalBounds());
        int visible = 0;
        for (int y = 0; y < 48; ++y)
            for (int x = 0; x < 100; ++x)
                if (image.getPixelAt(x, y).getBlue() > 128)
                    ++visible;
        return visible;
    };
    using C = juce::Component;
    action.focusGained(C::focusChangedByMouseClick);
    CHECK(bright() == 0);
    action.focusGained(C::focusChangedByTabKey);
    CHECK(bright() > 120);
    auto click = juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {10, 10},
                                  juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &action, &action, {}, {10, 10},
                                  {}, 1, false);
    static_cast<C&>(action).mouseDown(click);
    CHECK(bright() == 0);
    action.focusLost(C::focusChangedDirectly);
    action.focusGained(C::focusChangedDirectly);
    CHECK(bright() == 0);
}

TEST_CASE("Dense maps reveal real samples progressively and filtered hits have independent visibility", "[field]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Library lib;
    lib.sounds.resize(6400);
    for (kd::Id i = 0; i < lib.sounds.size(); ++i) {
        auto& s = lib.sounds[i];
        s.point = {static_cast<float>(i % 80) - 40.f, static_cast<float>(i / 80) - 40.f};
        s.scores[i % 6] = 1.f;
    }
    kd::ui::Plot plot(lib);
    const auto overview = plot.arrange({});
    REQUIRE(overview.size() == lib.sounds.size());
    const auto first = static_cast<kd::Id>(std::ranges::find(overview, 1) - overview.begin());
    const auto hidden =
        static_cast<kd::Id>(std::ranges::find_if(overview, [](auto z) { return z > 1; }) - overview.begin());
    REQUIRE(first < overview.size());
    REQUIRE(hidden < overview.size());
    const auto pos = kd::ui::local(lib.sounds[hidden]);
    CHECK(plot.hit(pos, .1f, {}, kd::none, 1.f) == kd::none);
    CHECK(plot.hit(pos, .1f, {}, hidden, 1.f) == hidden);
    CHECK(plot.hit(pos, .1f, {}, kd::none, 64.f) == hidden);
    std::vector<std::uint8_t> mask(overview.size(), 0);
    mask[hidden] = 1;
    const auto single = plot.arrange(mask);
    CHECK(single.empty());
    CHECK(plot.hit(pos, .1f, mask, kd::none, 1.f, single) == hidden);
    for (kd::Id i = 0; i < mask.size(); ++i)
        mask[i] = static_cast<std::uint8_t>(i % 2);
    const auto matches = plot.arrange(mask);
    REQUIRE(matches.size() == mask.size());
    kd::ui::Dots out;
    const kd::ui::XY centre{kd::ui::centerX, kd::ui::centerY};
    for (int scale : {1, 2}) {
        kd::Id previous = 0;
        for (float zoom : {1.f, 2.f, 4.f, 8.f}) {
            const kd::ui::Camera view{centre * (1 - zoom), zoom, 2.f, false, scale};
            plot.drawDots(out, view, {});
            REQUIRE(out.drawn > previous);
            previous = out.drawn;
            CHECK(plot.hit(kd::ui::local(lib.sounds[first]), .5f, {}, kd::none, zoom) == first);
            plot.drawDots(out, view, mask, {}, {}, matches);
            kd::Id visible = 0;
            for (kd::Id i = 0; i < mask.size(); ++i) {
                const auto world = kd::ui::local(lib.sounds[i]);
                const auto hit = plot.hit(world, .1f, mask, kd::none, zoom, matches);
                if (mask[i] && static_cast<float>(matches[i]) <= zoom) {
                    ++visible;
                    REQUIRE(hit == i);
                    const auto pixel = ((view.origin + world * zoom) * static_cast<float>(scale)).roundToInt();
                    REQUIRE(out.image.getPixelAt(pixel.x, pixel.y) != kd::ui::black);
                } else
                    REQUIRE(hit == kd::none);
            }
            CHECK(out.drawn == visible);
        }
    }
}
