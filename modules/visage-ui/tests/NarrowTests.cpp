// SPDX-License-Identifier: GPL-3.0-or-later
// An editor in a window narrower than hba::ui::kNarrowBelow (hba/kit/narrow.h), with a product of stand-ins: two pages,
// one whose picture the stage draws. Whatever size the window has, nothing a finger may be on moves unless a tab is
// tapped, every control has a leaf it stands whole on, and the design comes back as it was.
#include <hba/core/mutate.h>
#include <hba/kit/deck.h>
#include <hba/kit/deck_editor.h>
#include <hba/kit/motion_pages.h>
#include <hba/kit/page.h>
#include <hba/kit/station_tabs.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

using hba::kit::Context;
using hba::kit::Span;
using Pointer = hba::kit::Shell::Pointer;

constexpr int kParams = 12;

class ValuesModel final : public hba::kit::Model {
  public:
    // `reach`: how far Mutate moves the first value (none: the product offers no Mutate).
    explicit ValuesModel(float reach = 0.0f) {
        for (int i = 0; i < kParams; ++i) {
            names_.push_back("Value " + std::to_string(i));
            values.push_back(0.5f);
        }
        for (int i = 0; i < kParams; ++i)
            infos_.push_back({.key = names_[static_cast<std::size_t>(i)].c_str(),
                              .name = names_[static_cast<std::size_t>(i)].c_str(),
                              .def = 0.5f});
        infos_.front().mutate = reach;
    }
    int paramCount() const override { return kParams; }
    const hba::kit::ParamInfo& param(int id) const override { return infos_[static_cast<std::size_t>(id)]; }
    float get(int id) const override { return values[static_cast<std::size_t>(id)]; }
    void begin(int) override { ++open; }
    void set(int id, float value) override { values[static_cast<std::size_t>(id)] = value; }
    void end(int) override { --open; }
    std::string format(int, float) const override { return {}; }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    std::vector<float> values;
    int open = 0;

  private:
    std::vector<std::string> names_;
    std::vector<hba::kit::ParamInfo> infos_;
};

struct PageContext : Context {
    using Context::Context;
    int page = 0;
};

class Stage final : public hba::kit::Panel, public hba::kit::NarrowStage {
  public:
    explicit Stage(PageContext& context) : Panel(context), pages_(context) {
        for (visage::Frame* frame : {&tabs, &picture, &sources})
            addChild(frame);
    }
    void resized() override {
        if (context_.narrow)
            return;
        tabs.setBounds(0.0f, 0.0f, width(), 40.0f);
        picture.setBounds(0.0f, 40.0f, width(), height() - 80.0f);
        sources.setBounds(0.0f, height() - 40.0f, width(), 40.0f);
        for (visage::Frame* frame : {&tabs, &picture, &sources})
            frame->setVisible(true);
    }
    float stationsHeight() const override { return 50.0f; }
    std::optional<hba::kit::NarrowPicture> narrowPicture(float width) const override {
        if (pages_.page != 0)
            return std::nullopt;
        return hba::kit::NarrowPicture{"Wave", {100.0f, 0.6f * width}};
    }
    float sourcesHeight(float) override { return 46.0f; }
    void placeNarrow(visage::Bounds stations, std::optional<visage::Bounds> at,
                     std::optional<visage::Bounds> row) override {
        const auto place = [](visage::Frame& frame, const std::optional<visage::Bounds>& bounds) {
            frame.setVisible(bounds.has_value());
            if (bounds)
                frame.setBounds(bounds->x(), bounds->y(), bounds->width(), bounds->height());
        };
        place(tabs, stations);
        place(picture, at);
        place(sources, row);
    }

    visage::Frame tabs, picture, sources;

  private:
    PageContext& pages_;
};

// Its controls in four groups; the first page's own display is the wide layout's alone.
std::unique_ptr<hba::kit::Page> makePage(PageContext& context, int index) {
    auto made = std::make_unique<hba::kit::Page>(context, "Page", [] { return std::string("One"); });
    hba::kit::Page& page = *made;
    page.group("First");
    page.toggle(0, "On");
    page.group("Second");
    page.toggle(1, "Loop");
    auto& display = page.display();
    if (index == 0)
        page.wideOnly(display);
    for (int i = 0; i < 8; ++i) {
        page.group(i < 4 ? "First" : i < 6 ? "Second" : "Third");
        page.valueAt(2 + i, "VALUE", i % 2, i / 2);
    }
    return made;
}

// A page one frame draws the whole of, in one row that takes whatever height it is given.
std::unique_ptr<hba::kit::Page> makeDrawnPage(PageContext& context) {
    auto page = std::make_unique<hba::kit::Page>(context, "Page", [] { return std::string("Drawn"); });
    auto& canvas = page->own<visage::Frame>();
    canvas.setName("Drawn");
    page->drawn(canvas, {{"Rows", [](float) { return Span{200.0f, 2000.0f}; }, [](std::optional<visage::Bounds>) {}}});
    return page;
}

// Tabs of its own in a narrow window alone, and two values that take turns at one place beside a third.
constexpr int kTabbed = 4;
std::unique_ptr<hba::kit::Page> makeTabbedPage(PageContext& context) {
    auto made = std::make_unique<hba::kit::Page>(context, "Page", [] { return std::string("Tabbed"); });
    hba::kit::Page& page = *made;
    page.setNarrowTabs({"One", "Two"}, [] { return 0; }, [](int) {}, "Parts");
    page.group("First");
    page.place(page.own<hba::kit::Tape>(context, 2, "Length"), 924.0f, 17.0f, 136.0f, 46.0f);
    page.place(page.own<hba::kit::Tape>(context, 3, "Rate"), 924.0f, 17.0f, 136.0f, 46.0f);
    page.place(page.own<hba::kit::Tape>(context, 4, "Speed"), 1084.0f, 17.0f, 136.0f, 46.0f);
    return made;
}

class PanelOf final : public hba::kit::Panel {
  public:
    explicit PanelOf(PageContext& context) : Panel(context), value(add<hba::kit::Tape>(context, 11, "Macro")) {}
    void resized() override { value.setBounds(px(16.0f), 0.0f, width() - px(32.0f), px(46.0f)); }
    Span narrowHeight(float) const override { return {48.0f, 60.0f}; }
    hba::kit::Tape& value;
};

class Deck final : public hba::kit::DeckPages<hba::kit::Panel> {
  public:
    explicit Deck(PageContext& context) : DeckPages(context), pages_(context) {
        addPage(makePage(context, 0));
        addPage(makePage(context, 1));
        addPage(makeDrawnPage(context));
        addPage(makeDrawnPage(context));
        addPage(makeTabbedPage(context));
        showInitialPage();
    }

  private:
    std::size_t wanted() const override { return static_cast<std::size_t>(pages_.page); }
    PageContext& pages_;
};

hba::kit::TopBarConfig bar(PageContext&, std::function<void()>) {
    hba::kit::TopBarConfig config;
    config.wordmark = "stand-in";
    config.meter = [] { return hba::kit::TopBarConfig::Meter{}; };
    return config;
}

struct Editor : hba::kit::DeckEditor<PageContext> {
    explicit Editor(ValuesModel& model)
        : DeckEditor(model,
                     {.width = 1280.0f,
                      .height = 800.0f,
                      .topBar = {0.0f, 0.0f, 1280.0f, 56.0f},
                      .stage = {0.0f, 56.0f, 1280.0f, 411.0f},
                      .deck = {0.0f, 467.0f, 1280.0f, 281.0f},
                      .macroBar = {0.0f, 748.0f, 1280.0f, 52.0f},
                      .narrow = true},
                     bar, {}) {
        open({std::make_unique<Stage>(context), std::make_unique<Deck>(context), std::make_unique<PanelOf>(context)});
        shell.setTouch(true);
    }
};

using Places = std::map<const visage::Frame*, std::vector<float>>;

// Where every control showing stands in the window.
Places places(Editor& editor) {
    Places found;
    const auto visit = [&](auto& self, const visage::Frame& parent) -> void {
        for (const visage::Frame* child : parent.children())
            if (child->isVisible() && child->width() > 0.0f && child->height() > 0.0f) {
                const auto at = child->positionInWindow();
                if (editor.shell.host().touch().isControl(*child))
                    found[child] = {at.x, at.y, child->width(), child->height()};
                self(self, *child);
            }
    };
    visit(visit, editor.shell.host().window());
    return found;
}

int leaves(Editor& editor) { return static_cast<int>(editor.context.leaves.names().size()); }

} // namespace

TEST_CASE("Every control of a page stands whole on a leaf at every narrow size", "[kit][narrow]") {
    ValuesModel model;
    Editor editor(model);
    editor.shell.openOffscreen(1280, 800);
    CHECK_FALSE(editor.shell.host().isNarrow());
    Places whole;
    for (editor.context.page = 0; editor.context.page < 2; ++editor.context.page) {
        for (int width = 320; width < 700; width += 54)
            for (int height = 320; height <= 1110; height += 79) {
                INFO("page " << editor.context.page << ", " << width << " by " << height);
                editor.shell.openOffscreen(width, height);
                editor.shell.advance(2);
                REQUIRE(editor.shell.host().isNarrow());
                Places seen;
                for (int leaf = 0; leaf < leaves(editor); ++leaf) {
                    editor.context.leaves.show(leaf);
                    editor.shell.advance(1);
                    CHECK(editor.context.leaves.strays().empty());
                    for (const auto& [frame, at] : places(editor)) {
                        INFO(frame->name() << " at " << at[0] << "," << at[1] << ", " << at[2] << " by " << at[3]);
                        CHECK(at[0] >= -0.5f);
                        CHECK(at[1] >= -0.5f);
                        CHECK(at[0] + at[2] <= static_cast<float>(width) + 0.5f);
                        CHECK(at[1] + at[3] <= static_cast<float>(height) + 0.5f);
                        seen[frame] = at;
                    }
                }
                // Ten values and switches of the page's, and the macro.
                const auto values = std::count_if(seen.begin(), seen.end(), [](const auto& entry) {
                    return dynamic_cast<const hba::ui::ParameterControl*>(entry.first) != nullptr;
                });
                CHECK(values == 11);
            }
    }
}

TEST_CASE("A narrow window's picture and tabs stay where they are from leaf to leaf", "[kit][narrow]") {
    ValuesModel model;
    Editor editor(model);
    editor.shell.openOffscreen(402, 482);
    editor.shell.advance(2);
    REQUIRE(leaves(editor) > 2);
    auto& stage = dynamic_cast<Stage&>(*editor.stage);
    REQUIRE(stage.picture.isVisible());
    const visage::Bounds picture = stage.picture.bounds(), tabs = stage.tabs.bounds();
    const visage::Frame* row = nullptr;
    for (const auto& [frame, at] : places(editor))
        if (frame->name() == "Page part")
            row = frame;
    REQUIRE(row != nullptr);
    const float rowY = row->y();
    for (int leaf = 0; leaf < leaves(editor); ++leaf) {
        editor.context.leaves.show(leaf);
        editor.shell.advance(2);
        CHECK(stage.picture.isVisible());
        CHECK(stage.picture.bounds().y() == picture.y());
        CHECK(stage.picture.bounds().height() == picture.height());
        CHECK(stage.tabs.bounds().y() == tabs.y());
        CHECK(row->y() == rowY);
    }
}

TEST_CASE("Nothing in a narrow window moves under a finger, whichever way it drags", "[kit][narrow][touch]") {
    ValuesModel model;
    Editor editor(model);
    editor.shell.openOffscreen(402, 482);
    editor.shell.advance(2);
    const float s = editor.context.scale;
    const Places before = places(editor);
    int moved = 0;
    for (const auto& [frame, at] : before) {
        if (frame->name() == "Page part" || dynamic_cast<const hba::kit::Tape*>(frame) == nullptr)
            continue;
        const float x = (at[0] + 0.5f * at[2]) / s, y = (at[1] + 0.5f * at[3]) / s;
        const auto was = model.values;
        editor.shell.finger(1, Pointer::down, x, y);
        for (int step = 1; step <= 8; ++step) {
            editor.shell.finger(1, Pointer::drag, x + 5.0f * static_cast<float>(step),
                                y - 20.0f * static_cast<float>(step));
            editor.shell.advance(1);
            CHECK(places(editor) == before);
        }
        editor.shell.finger(1, Pointer::up, x + 40.0f, y - 160.0f);
        editor.shell.advance(120);
        moved += was != model.values ? 1 : 0;
        CHECK(model.open == 0);
    }
    CHECK(moved >= 3); // the controls themselves answered
    // And on the ground between them.
    editor.shell.finger(1, Pointer::down, 200.0f / s, 478.0f / s);
    editor.shell.finger(1, Pointer::drag, 200.0f / s, 200.0f / s);
    editor.shell.finger(1, Pointer::up, 200.0f / s, 200.0f / s);
    editor.shell.advance(30);
    CHECK(places(editor) == before);
}

TEST_CASE("A leaf turned while a finger holds one of its controls ends that control's gesture",
          "[kit][narrow][touch]") {
    ValuesModel model;
    Editor editor(model);
    editor.shell.openOffscreen(402, 482);
    editor.shell.advance(2);
    const float s = editor.context.scale;
    for (const auto& [frame, at] : places(editor))
        if (dynamic_cast<const hba::kit::Tape*>(frame) != nullptr) {
            const float x = (at[0] + 0.5f * at[2]) / s, y = (at[1] + 0.5f * at[3]) / s;
            editor.shell.finger(1, Pointer::down, x, y);
            editor.shell.finger(1, Pointer::drag, x + 20.0f, y);
            break;
        }
    REQUIRE(model.open == 1);
    const auto held = model.values;
    editor.context.leaves.show(leaves(editor) - 1);
    editor.shell.advance(2);
    editor.shell.finger(1, Pointer::drag, 300.0f / s, 100.0f / s);
    editor.shell.finger(1, Pointer::up, 300.0f / s, 100.0f / s);
    editor.shell.advance(120);
    CHECK(model.open == 0);
    CHECK(model.values == held);
}

TEST_CASE("A window that grows from narrow shows the design as it was", "[kit][narrow]") {
    ValuesModel model;
    Editor editor(model);
    editor.shell.openOffscreen(1280, 800);
    editor.shell.advance(2);
    const Places design = places(editor);
    REQUIRE(design.size() > 10);
    // From every leaf: each has put something else of the design's away.
    editor.shell.openOffscreen(402, 482);
    editor.shell.advance(2);
    const int count = leaves(editor);
    for (int leaf = 0; leaf < count; ++leaf) {
        INFO("leaf " << leaf);
        editor.context.leaves.show(leaf);
        editor.shell.advance(2);
        CHECK(places(editor) != design);
        editor.shell.openOffscreen(1280, 800);
        editor.shell.advance(2);
        CHECK(places(editor) == design);
        editor.shell.openOffscreen(402, 482);
        editor.shell.advance(2);
    }
}

TEST_CASE("A page one frame draws covers the deck however it was reached", "[kit][narrow]") {
    ValuesModel model;
    Editor editor(model);
    editor.shell.openOffscreen(402, 482);
    for (const int page : {2, 3, 0, 3, 1, 2}) { // 2 and 3 take the same room, so nothing but the page changes
        INFO("page " << page);
        editor.context.page = page;
        editor.shell.advance(2);
        if (page < 2)
            continue;
        const visage::Frame* shown = dynamic_cast<Deck&>(*editor.deck).currentPage();
        CHECK(shown->height() == editor.deck->height());
        CHECK(shown->children().front()->height() == editor.deck->height());
        CHECK(shown->children().front()->width() == editor.deck->width());
    }
}

TEST_CASE("Tabs a page has in a narrow window alone come and go with it", "[kit][narrow]") {
    ValuesModel model;
    Editor editor(model);
    editor.context.page = kTabbed;
    for (const auto& [width, height, narrow] : {std::tuple{1280, 800, false}, {402, 720, true}, {1280, 800, false}}) {
        INFO(width << " by " << height);
        editor.shell.openOffscreen(width, height);
        editor.shell.advance(2);
        const Places showing = places(editor);
        const auto tabs =
            std::ranges::find_if(showing, [](const auto& entry) { return entry.first->name() == "Parts"; });
        CHECK((tabs != showing.end()) == narrow);
    }
}

TEST_CASE("Values that take turns at one place share it in a narrow window", "[kit][narrow]") {
    ValuesModel model;
    Editor editor(model);
    editor.context.page = kTabbed;
    editor.shell.openOffscreen(402, 720);
    editor.shell.advance(2);
    const auto at = [showing = places(editor)](int id) {
        const auto found = std::ranges::find_if(showing, [id](const auto& entry) {
            const auto* tape = dynamic_cast<const hba::kit::Tape*>(entry.first);
            return tape != nullptr && tape->id() == id;
        });
        REQUIRE(found != showing.end());
        return found->second;
    };
    CHECK(at(2) == at(3));
    CHECK(at(4)[0] > at(2)[0] + at(2)[2]);
    CHECK(at(4)[1] == at(2)[1]);
    CHECK(at(4)[2] == at(2)[2]);
}

TEST_CASE("A page's picture takes the height a deck grown for fingers has, clear of the macros under it",
          "[kit][touch]") {
    ValuesModel model;
    Editor editor(model);
    editor.context.page = 1;
    const auto picture = [&editor] {
        for (const visage::Frame* child : dynamic_cast<Deck&>(*editor.deck).currentPage()->children())
            if (const auto* graph = dynamic_cast<const hba::kit::Graph*>(child))
                return graph;
        FAIL("the page has no picture");
        return static_cast<const hba::kit::Graph*>(nullptr);
    };
    for (const float scale : {0.8f, 0.885f, 1.0f}) {
        INFO("scale " << scale);
        editor.shell.openOffscreen(static_cast<int>(1280.0f * scale), static_cast<int>(800.0f * scale));
        editor.shell.advance(20);
        const float px = editor.context.scale, foot = editor.deck->height() - picture()->bottom();
        CHECK(picture()->height() > hba::kit::kPlotH * px + 1.0f);
        CHECK(foot >= 11.0f * px - 0.5f);
        // Half of what stands between the picture and a macro, 14 below the deck, is the macro's.
        const float above = 0.5f * (foot + 14.0f * px), below = 38.0f * px;
        CHECK(above + below >= hba::ui::TouchRouter::kTarget);
    }
    editor.shell.setTouch(false);
    editor.shell.openOffscreen(1280, 800);
    editor.shell.advance(20);
    CHECK(picture()->height() == hba::kit::kPlotH);
}

TEST_CASE("A narrow page opens on the leaf it was left on, or the one asked for", "[kit][narrow]") {
    ValuesModel model;
    Editor editor(model);
    editor.shell.openOffscreen(402, 482);
    editor.shell.advance(2);
    const auto shown = [&editor] {
        const auto names = editor.context.leaves.names();
        return names[static_cast<std::size_t>(editor.context.leaves.shown())];
    };
    const int last = leaves(editor) - 1;
    editor.context.leaves.show(last);
    const std::string left = shown();
    editor.context.page = 1;
    editor.shell.advance(2);
    CHECK(editor.context.leaves.shown() == 0);
    editor.context.page = 0;
    editor.shell.advance(2);
    CHECK(shown() == left);

    // On the page that is open, and on one that opens as it is asked for.
    REQUIRE(left.find("Second") == std::string::npos);
    editor.context.turnTo = "Second";
    editor.shell.advance(2);
    CHECK(shown().find("Second") != std::string::npos);
    CHECK(editor.context.turnTo.empty());
    editor.context.leaves.show(last);
    editor.context.page = 1;
    editor.context.turnTo = "Macros";
    editor.shell.advance(2);
    CHECK(shown().find("Macros") != std::string::npos);
    CHECK(editor.context.turnTo.empty());
}

TEST_CASE("What a narrow top bar has no room for is in More, Mutate's steps too", "[kit][narrow]") {
    ValuesModel model(0.5f);
    Editor editor(model);
    editor.shell.openOffscreen(375, 667);
    editor.shell.advance(2);
    const auto more = [&editor]() -> hba::kit::Shell& {
        for (const auto& [frame, at] : places(editor))
            if (frame->name() == "More") {
                const float x = (at[0] + 0.5f * at[2]) / editor.context.scale;
                const float y = (at[1] + 0.5f * at[3]) / editor.context.scale;
                editor.shell.finger(1, Pointer::down, x, y);
                editor.shell.finger(1, Pointer::up, x, y);
                editor.shell.advance(1);
            }
        return editor.shell;
    };
    CHECK(more().offers("Mutate") == true);
    CHECK(more().offers("Redo") == false); // there, with nothing to redo
    for (const float amount : hba::core::kMutateAmounts) {
        const std::string step = std::to_string(std::lround(amount * 100.0f)) + "%";
        INFO(step);
        REQUIRE(more().choose(step));
        CHECK(model.mutateAmount() == amount);
        const auto marked = more().marked();
        CHECK(std::count(marked.begin(), marked.end(), step) == 1);
        editor.shell.dismiss();
    }
}

TEST_CASE("The stations' tabs share a narrow window's width, each a finger wide while it can be",
          "[kit][narrow][touch]") {
    constexpr float kFinger = hba::ui::TouchRouter::kSquare;
    constexpr float kRounding = 0.01f; // of places worked out in design pixels
    ValuesModel model;
    Context context(model);
    for (const float scale : {0.8f, 1.0f, 1.25f, 2.0f})
        for (const int count : {4, 5, 7}) {
            context.scale = scale;
            std::vector<std::unique_ptr<hba::kit::Hotspot>> owned;
            std::vector<hba::kit::Hotspot*> tabs;
            for (int i = 0; i < count; ++i)
                tabs.push_back(owned
                                   .emplace_back(std::make_unique<hba::kit::Hotspot>(
                                       context, [] { return std::string("Station"); }, [] {}))
                                   .get());
            hba::kit::StationTabs row(context, {});
            const float height = row.height();
            for (float width = 300.0f; width < 700.0f; width += 7.0f) {
                INFO(count << " tabs in " << width << " at " << scale);
                row.place({0.0f, 48.0f, width, height}, tabs);
                const float margin = tabs.front()->x();
                CHECK(margin >= -kRounding);
                CHECK(margin <= context.px(16.0f) + kRounding);
                CHECK(std::abs(width - tabs.back()->right() - margin) < kRounding);
                for (std::size_t i = 0; i < tabs.size(); ++i) {
                    CHECK(tabs[i]->width() >= std::min(kFinger, width / static_cast<float>(count)) - kRounding);
                    CHECK(tabs[i]->height() >= kFinger - kRounding);
                    CHECK(tabs[i]->y() >= 48.0f - kRounding);
                    CHECK(tabs[i]->bottom() <= 48.0f + height + kRounding);
                    if (i > 0)
                        CHECK(std::abs(tabs[i]->x() - tabs[i - 1]->right()) < kRounding);
                }
            }
        }
}

TEST_CASE("The open station's tab is lit where a finger presses it, and no other", "[kit][narrow]") {
    constexpr int kWidth = 360, kOpen = 2;
    constexpr float kSpace = 6.0f;
    ValuesModel model;
    Context context(model);
    hba::kit::StationTabs drawn(context, {.tabs = kSpace});
    const int height = static_cast<int>(drawn.height());
    hba::kit::Shell shell(context, static_cast<float>(kWidth), static_cast<float>(height));
    std::vector<std::unique_ptr<hba::kit::Hotspot>> owned;
    std::vector<hba::kit::Hotspot*> tabs;
    visage::Frame row;
    for (int i = 0; i < 5; ++i) {
        owned.push_back(std::make_unique<hba::kit::Hotspot>(context, [] { return std::string("Station"); }, [] {}));
        tabs.push_back(owned.back().get());
        row.addChild(tabs.back());
    }
    row.onDraw() = [&](visage::Canvas& canvas) {
        canvas.setColor(0xff000000u);
        canvas.fill(0.0f, 0.0f, row.width(), row.height());
        for (std::size_t i = 0; i < tabs.size(); ++i)
            drawn.draw(canvas, i,
                       {.name = "Filter",
                        .brief = "Serial",
                        .light = 0xffff0000u,
                        .open = i == static_cast<std::size_t>(kOpen)});
    };
    shell.place(&row, {0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(height)});
    shell.finish();
    shell.openOffscreen(kWidth, height);
    drawn.place({0.0f, 0.0f, row.width(), row.height()}, tabs);
    const auto picture = shell.screenshot();
    const auto& open = *tabs[static_cast<std::size_t>(kOpen)];
    int left = kWidth, right = -1;
    for (int y = 0; y < picture.height(); ++y)
        for (int x = 0; x < picture.width(); ++x) {
            const auto* pixel = picture.data() + 4 * (y * picture.width() + x);
            if (pixel[0] < 20 || pixel[1] > 0) // the words are ink, which has green
                continue;
            left = std::min(left, x);
            right = std::max(right, x);
        }
    CHECK(std::abs(static_cast<float>(left) - (open.x() + 0.5f * kSpace)) <= 1.0f);
    CHECK(std::abs(static_cast<float>(right + 1) - (open.right() - 0.5f * kSpace)) <= 1.0f);
    shell.release();
}

TEST_CASE("The keyboard comes to the matrix page's own tabs before anything on it", "[kit][narrow]") {
    ValuesModel model;
    PageContext context(model);
    const auto page = hba::kit::makeMatrixPage(context, 0, [](hba::kit::Page& at) {
        at.setNarrowTabs({"MOD 1", "MATRIX"}, [] { return 1; }, [](int) {}, "Motion");
    });
    REQUIRE(page->children().size() > 1);
    CHECK(page->children().front()->name() == "Motion");
}
