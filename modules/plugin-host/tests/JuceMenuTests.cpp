// SPDX-License-Identifier: GPL-3.0-or-later
// A JUCE menu drawn as the kit's (hba/host/juce_menu.h), against the kit's own menu of the same options
// (hba/ui/menu.h): the same rows, width and marks, each menu in its own colours, and JUCE's keys and scrolling as they
// were. That every product's editor opens its menus this way is EditorMenuTests.cpp's.
#include <hba/host/desktop_test.h>
#include <hba/host/juce_menu.h>
#include <hba/host/kit_menu.h>
#include <hba/host/message_thread.h>
#include <hba/ui/menu.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>

namespace {

using hba::ui::kPointerMenu;

constexpr hba::ui::MenuLook kLime{0xff141417u, 0xfff3f1ecu, 0xffb3a900u, 0xff09090bu};
constexpr hba::ui::MenuLook kViolet{0xff141417u, 0xfff3f1ecu, 0xff9196ffu, 0xff09090bu};

juce::PopupMenu bank(int inFirst = 2) {
    juce::PopupMenu keys, pads, menu;
    for (int i = 0; i < inFirst; ++i)
        keys.addItem(10 + i, "Halide Grand " + juce::String(i));
    pads.addItem(1, "Slow Glass");
    pads.addItem(2, "Night Harbour", true, true);
    menu.addSubMenu("Keys", keys);
    menu.addSubMenu("Pads", pads, true, juce::Image(), true);
    menu.addSeparator();
    menu.addItem(3, "Mutate", false);
    menu.addItem(4, "Copy A to B (Shift+Enter on A/B)");
    return menu;
}

// A menu open in a window of its own, and what it was told to do.
struct Open {
    Open(juce::PopupMenu menu, const hba::ui::MenuLook& look) {
        hba::host::showJuceMenu(menu, look, juce::PopupMenu::Options().withTargetScreenArea({200, 200, 80, 20}),
                                [this](int id) { picked = id; });
        window = juce::Component::getCurrentlyModalComponent();
        REQUIRE(window != nullptr);
    }
    ~Open() {
        juce::PopupMenu::dismissAllActiveMenus();
        hba::host::runMessageThreadUntil([this] { return picked.has_value(); });
    }
    // The list the keys go to: the submenu open last.
    juce::Component& list() const { return *juce::Component::getCurrentlyModalComponent(); }
    void press(int key) const { REQUIRE(window->keyPressed(juce::KeyPress(key))); }

    juce::Component::SafePointer<juce::Component> window;
    std::optional<int> picked;
};

struct Area {
    float x, y, width, height;
};
Area rowArea(const juce::Component& list, int row, float left, float right) {
    const auto at = list.getChildComponent(row)->getBounds().toFloat();
    return {left, at.getY(), right - left, at.getHeight()};
}

int pixelsOf(const juce::Component& list, unsigned argb, const Area& area, float scale) {
    // Not a const function in JUCE, though it changes nothing.
    const auto shot = const_cast<juce::Component&>(list).createComponentSnapshot(list.getLocalBounds(), false, scale);
    const juce::Colour wanted(argb);
    const auto alike = [](juce::uint8 a, juce::uint8 b) { return std::abs(int(a) - int(b)) <= 3; };
    int found = 0;
    for (int y = int(area.y * scale); y < int((area.y + area.height) * scale); ++y)
        for (int x = int(area.x * scale); x < int((area.x + area.width) * scale); ++x) {
            const auto p = shot.getPixelAt(x, y);
            found += alike(p.getRed(), wanted.getRed()) && alike(p.getGreen(), wanted.getGreen()) &&
                             alike(p.getBlue(), wanted.getBlue())
                         ? 1
                         : 0;
        }
    return found;
}

// The column before the names, where the mark goes: inside the border, clear of the names.
constexpr float kMarkLeft = 5.0f, kMarkRight = kPointerMenu.nameLeft() - 1.0f;

} // namespace

TEST_CASE("A JUCE menu has the kit menu's rows and width", "[menu]") {
    const hba::host::DesktopTest desktop;
    const auto options = bank();
    const Open open(options, kLime);

    visage::Frame root;
    root.setBounds(0.0f, 0.0f, 900.0f, 700.0f);
    hba::ui::Menu::show(hba::host::kitMenu(options), root, kLime, false, {20.0f, 20.0f});
    auto* const kit = hba::ui::Menu::over(root);
    REQUIRE(kit != nullptr);
    const auto& list = *kit->lists().front();

    REQUIRE(open.window->getNumChildComponents() == list.numOptions());
    CHECK(static_cast<float>(open.window->getHeight()) == list.height());
    for (int row = 0; row < list.numOptions(); ++row) {
        INFO("row " << row);
        CHECK(open.window->getChildComponent(row)->getY() == list.yForIndex(row));
    }
    // Visage advances a glyph by whole pixels at the display's scale and JUCE by its true width.
    CHECK(std::abs(static_cast<float>(open.window->getWidth()) - list.width()) <= 0.05f * list.width());
}

TEST_CASE("A JUCE menu no wider than its names keeps the kit's least width", "[menu]") {
    const hba::host::DesktopTest desktop;
    juce::PopupMenu sizes;
    sizes.addItem(1, "100%");
    const Open open(sizes, kLime);
    CHECK(static_cast<float>(open.window->getWidth()) == kPointerMenu.minWidth);
}

TEST_CASE("Two JUCE menus are each drawn in their own colours", "[menu]") {
    const hba::host::DesktopTest desktop;
    auto* const processWide = &juce::LookAndFeel::getDefaultLookAndFeel();
    const Open open(bank(), kLime);
    // Another product's editor in the same host opens one after it: this menu keeps its own.
    const hba::host::JuceMenuLook other(kViolet);
    CHECK(&juce::LookAndFeel::getDefaultLookAndFeel() == processWide);
    open.press(juce::KeyPress::downKey);
    const auto& list = *open.window;
    for (const float scale : {1.0f, 2.0f}) {
        INFO("at a display's scale of " << scale);
        const auto lit = rowArea(list, 0, 0.0f, static_cast<float>(list.getWidth()));
        const int all = static_cast<int>(lit.width * lit.height * scale * scale);
        CHECK(pixelsOf(list, kLime.accent, lit, scale) > all / 2);
        CHECK(pixelsOf(list, kViolet.accent, lit, scale) == 0);
    }
}

TEST_CASE("A JUCE menu marks the option chosen and the submenu that holds it, and nothing else", "[menu]") {
    const hba::host::DesktopTest desktop;
    const Open open(bank(), kLime);
    for (const float scale : {1.0f, 2.0f}) {
        INFO("at a display's scale of " << scale);
        for (int row = 0; row < open.window->getNumChildComponents(); ++row) {
            INFO("row " << row);
            const int drawn =
                pixelsOf(*open.window, kLime.accent, rowArea(*open.window, row, kMarkLeft, kMarkRight), scale);
            CHECK((drawn > 0) == (row == 1));
        }
    }
    // On the lit row the mark is drawn as its name is.
    open.press(juce::KeyPress::downKey);
    open.press(juce::KeyPress::downKey);
    CHECK(pixelsOf(*open.window, kLime.onAccent, rowArea(*open.window, 1, kMarkLeft, kMarkRight), 2.0f) > 0);

    open.press(juce::KeyPress::rightKey);
    const auto& pads = open.list();
    REQUIRE(&pads != open.window.getComponent());
    // The first option is the one lit, the second the one chosen.
    CHECK(pixelsOf(pads, kLime.accent, rowArea(pads, 1, kMarkLeft, kMarkRight), 2.0f) > 0);
    CHECK(pixelsOf(pads, kLime.onAccent, rowArea(pads, 0, kMarkLeft, kMarkRight), 2.0f) == 0);
}

#if JUCE_MAC // The one system sure to have a font with an emoji in it.
TEST_CASE("A preset name keeps the characters the editor's font has not", "[menu]") {
    const hba::host::DesktopTest desktop;
    juce::PopupMenu menu;
    menu.addItem(1, juce::String::fromUTF8("\xF0\x9F\x8C\x99")); // a crescent moon, in yellow
    const Open open(menu, kLime);
    const auto shot = open.window->createComponentSnapshot(open.window->getLocalBounds(), false, 2.0f);
    int coloured = 0;
    for (int y = 0; y < shot.getHeight(); ++y)
        for (int x = 0; x < shot.getWidth(); ++x)
            coloured += shot.getPixelAt(x, y).getSaturation() > 0.4f && shot.getPixelAt(x, y).getBrightness() > 0.4f;
    CHECK(coloured > 50);
}
#endif

TEST_CASE("The keyboard plays a JUCE menu, past what is greyed and into its submenus", "[menu]") {
    const hba::host::DesktopTest desktop;
    {
        Open open(bank(), kLime);
        open.press(juce::KeyPress::downKey);
        open.press(juce::KeyPress::downKey);
        open.press(juce::KeyPress::rightKey);
        REQUIRE(&open.list() != open.window.getComponent());
        REQUIRE(open.list().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
        REQUIRE(open.list().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
        REQUIRE(hba::host::runMessageThreadUntil([&] { return open.picked.has_value(); }));
        CHECK(*open.picked == 2);
    }
    {
        Open open(bank(), kLime);
        for (int i = 0; i < 3; ++i)
            open.press(juce::KeyPress::downKey);
        open.press(juce::KeyPress::returnKey);
        REQUIRE(hba::host::runMessageThreadUntil([&] { return open.picked.has_value(); }));
        CHECK(*open.picked == 4);
    }
    {
        Open open(bank(), kLime);
        open.press(juce::KeyPress::escapeKey);
        REQUIRE(hba::host::runMessageThreadUntil([&] { return open.picked.has_value(); }));
        CHECK(*open.picked == 0);
    }
}

TEST_CASE("A list the screen cannot hold fades out where it goes on, and scrolls", "[menu]") {
    const hba::host::DesktopTest desktop;
    juce::PopupMenu menu;
    for (int i = 1; i <= 400; ++i)
        menu.addItem(i, juce::String(i));
    std::optional<int> picked;
    hba::host::showJuceMenu(
        menu, kLime, juce::PopupMenu::Options().withTargetScreenArea({200, 200, 80, 20}).withMaximumNumColumns(1),
        [&](int id) { picked = id; });
    auto* const list = juce::Component::getCurrentlyModalComponent();
    REQUIRE(list != nullptr);
    REQUIRE(list->getHeight() < 400 * static_cast<int>(kPointerMenu.row));

    // An arrow is drawn over the rows in the middle of the list, where no name reaches.
    const auto arrowIn = [&](float top) {
        const float middle = static_cast<float>(list->getWidth()) * 0.5f;
        const auto shot = list->createComponentSnapshot(list->getLocalBounds(), false, 1.0f);
        for (int y = int(top); y < int(top) + 22; ++y)
            for (int x = int(middle) - 5; x < int(middle) + 5; ++x)
                if (shot.getPixelAt(x, y).getBrightness() > 0.5f)
                    return true;
        return false;
    };
    const float foot = static_cast<float>(list->getHeight()) - 23.0f;
    CHECK(arrowIn(foot));
    CHECK_FALSE(arrowIn(1.0f));
    const int before = list->getChildComponent(0)->getY();
    list->mouseWheelMove(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f,
                                          0.0f, 0.0f, list, list, {}, {}, {}, 1, false),
                         {0.0f, -1.0f, false, false, false});
    CHECK(list->getChildComponent(0)->getY() < before);
    CHECK(arrowIn(1.0f));

    juce::PopupMenu::dismissAllActiveMenus();
    CHECK(hba::host::runMessageThreadUntil([&] { return picked.has_value(); }));
}
