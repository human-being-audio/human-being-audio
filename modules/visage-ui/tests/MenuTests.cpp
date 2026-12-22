// SPDX-License-Identifier: GPL-3.0-or-later
// How a menu looks (hba/ui/menu.h, through Context::showMenu): in its own editor's colours, whatever other editor the
// process holds, with a mark beside the option that is chosen and beside the submenu that holds it. How fingers play
// one is FingerTests.cpp's.
#include <hba/kit/controls.h>
#include <hba/kit/shell.h>

#include <hba/ui/menu.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using hba::kit::Context;
using Pointer = hba::kit::Shell::Pointer;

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

// An editor of one button, which opens `menu` under itself.
struct Editor {
    Editor(float hue, bool touch, visage::PopupMenu shown) : menu(std::move(shown)) {
        context.theme.accent = hba::kit::oklchArgb(hue);
        context.touch = touch;
        context.keepMenus = true;
        shell.place(&button, {40.0f, 10.0f, 160.0f, 44.0f});
        shell.finish();
        shell.openOffscreen(600, 500);
        shell.pointer(Pointer::down, 100.0f, 30.0f);
        shell.pointer(Pointer::up, 100.0f, 30.0f);
        REQUIRE(open() != nullptr);
    }
    ~Editor() { shell.release(); }

    hba::ui::Menu* open() { return hba::ui::Menu::over(*shell.rootFrame().topParentFrame()); }

    // The editor drawn once its menu has faded in.
    visage::Screenshot picture() {
        for (int frame = 0; frame < 2000 && open()->opacity() < 1.0f; ++frame) {
            open()->redraw();
            shell.advance(1);
            shell.draw();
        }
        REQUIRE(open()->opacity() == 1.0f);
        for (auto* list : open()->lists())
            list->redraw();
        return shell.screenshot();
    }

    PlainModel model;
    Context context{model};
    hba::kit::Shell shell{context, 600.0f, 500.0f};
    visage::PopupMenu menu;
    hba::kit::TextButton button{context, "Menu", [this] { context.showMenu(menu, button); }};
};

float rowHeight(const visage::PopupList& list) { return static_cast<float>(list.yForIndex(1) - list.yForIndex(0)); }

// The part of an option's row from `left` to `right` across its list.
struct Area {
    float x, y, width, height;
};
Area rowArea(const visage::PopupList& list, int option, float left, float right) {
    const auto at = list.positionInWindow();
    return {at.x + left, at.y + static_cast<float>(list.yForIndex(option)) - list.yPosition(), right - left,
            rowHeight(list)};
}

int pixelsOf(const visage::Screenshot& picture, unsigned argb, const Area& area) {
    const auto near = [](int a, unsigned b) { return std::abs(a - static_cast<int>(b & 0xffu)) <= 3; };
    int found = 0;
    for (int y = static_cast<int>(area.y); y < static_cast<int>(area.y + area.height); ++y) {
        for (int x = static_cast<int>(area.x); x < static_cast<int>(area.x + area.width); ++x) {
            const auto* p = picture.data() + 4 * (y * picture.width() + x);
            found += near(p[0], argb >> 16) && near(p[1], argb >> 8) && near(p[2], argb) ? 1 : 0;
        }
    }
    return found;
}

// Four models, the third chosen.
visage::PopupMenu models() {
    visage::PopupMenu menu;
    for (int i = 0; i < 4; ++i)
        menu.addOption(i, "Model " + std::to_string(i)).select(i == 2);
    return menu;
}

// The column before the names, where the mark goes.
float markColumn(bool touch) { return touch ? 30.0f : 23.0f; }

} // namespace

TEST_CASE("A menu is drawn in its own editor's colours, beside another product's", "[kit][menu]") {
    Editor violet(278.0f, false, models()), lime(106.0f, false, models());
    REQUIRE(violet.context.theme.accent != lime.context.theme.accent);
    for (Editor* editor : {&violet, &lime}) {
        const auto& theme = editor->context.theme;
        const unsigned other = (editor == &violet ? lime : violet).context.theme.accent;
        const auto& list = *editor->open()->lists().front();
        const auto lit = rowArea(list, 1, 0.0f, list.width()), rest = rowArea(list, 3, 0.0f, list.width());
        editor->shell.finger(1, Pointer::down, lit.x + 30.0f, lit.y + lit.height * 0.5f);
        REQUIRE(list.hoverIndex() == 1);
        const auto picture = editor->picture();
        const int all = static_cast<int>(lit.width * lit.height);
        CHECK(pixelsOf(picture, theme.accent, lit) > all / 2);
        CHECK(pixelsOf(picture, theme.field, rest) > all / 2);
        CHECK(pixelsOf(picture, other, lit) == 0);
        editor->shell.finger(1, Pointer::cancel, lit.x, lit.y);
    }
}

TEST_CASE("A menu marks the option that is chosen and no other", "[kit][menu][touch]") {
    for (const bool touch : {false, true}) {
        INFO((touch ? "for fingers" : "for a mouse"));
        Editor editor(278.0f, touch, models());
        const auto& list = *editor.open()->lists().front();
        const auto picture = editor.picture();
        for (int i = 0; i < list.numOptions(); ++i) {
            INFO("option " << i);
            const int drawn = pixelsOf(picture, editor.context.theme.accent, rowArea(list, i, 1.0f, markColumn(touch)));
            CHECK((drawn > 0) == (i == 2));
        }
        CHECK(editor.shell.marked() == std::vector<std::string>{"Model 2"});
    }
}

TEST_CASE("The mark shows on the row under the pointer", "[kit][menu]") {
    Editor editor(278.0f, false, models());
    const auto& list = *editor.open()->lists().front();
    const auto chosen = rowArea(list, 2, 6.0f, markColumn(false));
    editor.shell.finger(1, Pointer::down, chosen.x + 30.0f, chosen.y + chosen.height * 0.5f);
    REQUIRE(list.hoverIndex() == 2);
    CHECK(pixelsOf(editor.picture(), editor.context.theme.bg, chosen) > 0);
    editor.shell.finger(1, Pointer::cancel, chosen.x, chosen.y);
}

TEST_CASE("A submenu that holds the chosen option is marked, and the option in it", "[kit][menu]") {
    visage::PopupMenu menu;
    for (const char* group : {"Osc", "Filter"}) {
        visage::PopupMenu sub(group);
        const bool holds = std::string_view(group) == "Filter";
        sub.addOption(holds ? 3 : 1, std::string(group) + " Level");
        sub.addOption(holds ? 4 : 2, std::string(group) + " Shape").select(holds);
        menu.addSubMenu(std::move(sub.select(holds)));
    }
    Editor editor(278.0f, false, menu);
    const unsigned accent = editor.context.theme.accent;
    const auto& groups = *editor.open()->lists().front();
    const auto closed = editor.picture();
    CHECK(pixelsOf(closed, accent, rowArea(groups, 0, 1.0f, markColumn(false))) == 0);
    CHECK(pixelsOf(closed, accent, rowArea(groups, 1, 1.0f, markColumn(false))) > 0);
    CHECK(editor.shell.marked() == std::vector<std::string>{"Filter Shape"});

    const auto filter = rowArea(groups, 1, 0.0f, groups.width());
    editor.shell.finger(1, Pointer::down, filter.x + 30.0f, filter.y + filter.height * 0.5f);
    editor.shell.finger(1, Pointer::up, filter.x + 30.0f, filter.y + filter.height * 0.5f);
    REQUIRE(editor.open()->lists().size() == 2);
    const auto& options = *editor.open()->lists().back();
    const auto opened = editor.picture();
    CHECK(pixelsOf(opened, accent, rowArea(options, 0, 1.0f, markColumn(false))) == 0);
    CHECK(pixelsOf(opened, accent, rowArea(options, 1, 1.0f, markColumn(false))) > 0);
}

TEST_CASE("A name in characters the menu's font lacks reads as the others do", "[kit][menu]") {
    visage::PopupMenu menu;
    for (int i = 0; const char* name : {"Night", "夜", "Night", "夜"})
        menu.addOption(i++, name);
    Editor editor(278.0f, false, menu);
    const auto& theme = editor.context.theme;
    const auto& list = *editor.open()->lists().front();
    const auto row = [&](int option) { return rowArea(list, option, markColumn(false), 80.0f); };
    // The row under the pointer has its own ground and ink.
    editor.shell.finger(1, Pointer::down, row(3).x, row(3).y + row(3).height * 0.5f);
    REQUIRE(list.hoverIndex() == 3);
    const auto picture = editor.picture();
    // The brightest and the darkest pixel of an option's name and the ground around it, of 765.
    const auto extremes = [&](int option) {
        const auto area = row(option);
        int low = 765, high = 0;
        // Inside the row's rounded ends.
        for (int y = static_cast<int>(area.y) + 3; y < static_cast<int>(area.y + area.height) - 3; ++y) {
            for (int x = static_cast<int>(area.x); x < static_cast<int>(area.x + area.width); ++x) {
                const auto* p = picture.data() + 4 * (y * picture.width() + x);
                low = std::min(low, p[0] + p[1] + p[2]);
                high = std::max(high, p[0] + p[1] + p[2]);
            }
        }
        return std::pair{low, high};
    };
    const auto sum = [](unsigned argb) {
        return static_cast<int>(((argb >> 16) & 0xffu) + ((argb >> 8) & 0xffu) + (argb & 0xffu));
    };
    const auto [ground, latin] = extremes(0);
    CHECK(std::abs(ground - sum(theme.field)) <= 9);
    const auto [low, high] = extremes(1);
    CHECK(low >= ground - 9); // nothing darker than the menu
    CHECK(high - ground > (latin - ground) / 2);
    const auto [ink, lit] = extremes(3);
    CHECK(std::abs(lit - sum(theme.accent)) <= 9);
    CHECK(lit - ink > (lit - sum(theme.bg)) / 2);
    editor.shell.finger(1, Pointer::cancel, 0.0f, 0.0f);
}

TEST_CASE("An emoji keeps its colours on the row under the pointer", "[kit][menu]") {
    visage::PopupMenu menu;
    for (int i = 0; i < 3; ++i)
        menu.addOption(i, "🌙");
    Editor editor(278.0f, false, menu);
    const auto& list = *editor.open()->lists().front();
    const auto row = [&](int option) { return rowArea(list, option, markColumn(false), 80.0f); };
    editor.shell.finger(1, Pointer::down, row(2).x, row(2).y + row(2).height * 0.5f);
    REQUIRE(list.hoverIndex() == 2);
    const auto picture = editor.picture();
    const auto yellow = [&](int option) {
        const auto area = row(option);
        int found = 0;
        for (int y = static_cast<int>(area.y); y < static_cast<int>(area.y + area.height); ++y) {
            for (int x = static_cast<int>(area.x); x < static_cast<int>(area.x + area.width); ++x) {
                const auto* p = picture.data() + 4 * (y * picture.width() + x);
                found += p[0] > 180 && p[1] > 120 && p[0] - p[2] > 60 ? 1 : 0;
            }
        }
        return found;
    };
    CHECK(yellow(0) > 10);
    CHECK(yellow(2) > yellow(0) / 2);
    editor.shell.finger(1, Pointer::cancel, 0.0f, 0.0f);
}
