// SPDX-License-Identifier: GPL-3.0-or-later
// An editor shown in an area too short for its whole design puts its deck away (hba/kit/editor.h): the frames under
// the deck close up, those that span it are that much shorter, and bringing it back restores every place. A page the
// player opens while it is away asks for it to be shown, since its page is all the tap was for. And a
// frame placed by a width it asks a child for gets that width at the scale of the moment, so an editor that grows
// (a size-menu step up, an iPad turned back to landscape) lays out as one opened at that size.
#include <hba/kit/mod.h>
#include <hba/kit/shell.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/top_bar.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Catch::Approx;
using hba::kit::Context;

// Four modulation sources and nothing else.
class SourcesModel final : public hba::kit::Model {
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
    int sourceCount() const override { return 5; }
    hba::kit::SourceInfo source(int s) const override {
        static constexpr std::string_view tags[] = {"", "Mod 1", "Mod 2", "Envelope", "Velocity"};
        hba::kit::SourceInfo info;
        info.name = tags[s];
        info.tag = tags[s];
        return info;
    }

  private:
    hba::kit::ParamInfo none_{};
};

enum class Focus { sound, voice, motion, library };

struct PagesContext final : hba::kit::StudioContext<SourcesModel, Focus> {
    explicit PagesContext(SourcesModel& model)
        : StudioContext(model, 30.0f, {.home = Focus::sound, .matrixTab = 2, .voicing = Focus::voice}) {}
    int sourcePage(int source) const override { return source == 1 || source == 2 ? source - 1 : matrixTab; }
};

// A station's tab, pressed as a stage takes a press on one it draws.
class Tab final : public visage::Frame {
  public:
    Tab(PagesContext& context, const char* name, Focus page) : context_(context), page_(page) { setName(name); }
    void mouseDown(const visage::MouseEvent&) override { context_.openStation(page_); }

  private:
    PagesContext& context_;
    Focus page_;
};

// An editor of a top bar, a stage with its stations' tabs and the sources, and a deck, under fingers, whose deck an
// iPad app has put away. `asked` counts how often it was asked to show it.
class Pages {
  public:
    explicit Pages(bool answers = false) {
        context.touch = true;
        shell.place(&bar_, {0.0f, 0.0f, 1280.0f, 56.0f});
        shell.place(&stage_, {0.0f, 56.0f, 1280.0f, 411.0f});
        shell.place(&deck, {0.0f, 467.0f, 1280.0f, 281.0f});
        shell.place(&macros_, {0.0f, 748.0f, 1280.0f, 52.0f});
        stage_.addChild(&sound_);
        stage_.addChild(&voice_);
        stage_.addChild(&sources_);
        shell.setDeck(&deck);
        shell.finish();
        shell.onDeckWanted = [this, answers] {
            ++asked;
            if (answers)
                shell.showDeck(true);
        };
        shell.openOffscreen(1280, 800);
        sound_.setBounds(0.0f, 0.0f, 200.0f, 60.0f);
        voice_.setBounds(200.0f, 0.0f, 200.0f, 60.0f);
        sources_.setBounds(0.0f, 200.0f, 1280.0f, 60.0f);
        shell.showDeck(false);
        shell.advance(2);
    }
    ~Pages() { shell.release(); }
    Pages(const Pages&) = delete;
    Pages& operator=(const Pages&) = delete;

    // A finger on the control so named, lifted, and the frame of time that follows.
    void tap(std::string_view name) {
        const visage::Frame* control = find(shell.rootFrame(), name);
        INFO("no '" << name << "' shows");
        REQUIRE(control != nullptr);
        const visage::Point at =
            control->positionInWindow() + visage::Point(0.5f * control->width(), 0.5f * control->height());
        using Pointer = hba::kit::Shell::Pointer;
        shell.finger(1, Pointer::down, at.x / context.scale, at.y / context.scale);
        shell.finger(1, Pointer::up, at.x / context.scale, at.y / context.scale);
        CHECK(asked == askedBefore_); // not inside the press: what it moves would move under the finger
        shell.advance(1);
    }
    int askedSince() {
        const int since = asked - askedBefore_;
        askedBefore_ = asked;
        return since;
    }

    SourcesModel model;
    PagesContext context{model};
    hba::kit::Shell shell{context, 1280.0f, 800.0f};
    visage::Frame deck;
    int asked = 0;

  private:
    static const visage::Frame* find(const visage::Frame& in, std::string_view name) {
        for (const visage::Frame* child : in.children()) {
            if (!child->isVisible())
                continue;
            if (std::string_view(child->name()).starts_with(name))
                return child;
            if (const visage::Frame* inside = find(*child, name))
                return inside;
        }
        return nullptr;
    }

    int askedBefore_ = 0;
    hba::kit::TopBar bar_{context, context.topBar("pages", [] {})};
    visage::Frame stage_, macros_;
    Tab sound_{context, "Sound page", Focus::sound}, voice_{context, "Voice page", Focus::voice};
    hba::kit::SourceStrip sources_{context, {1, 2, 3, 4, hba::kit::kNoSource}};
};

} // namespace

TEST_CASE("A deck put away closes up what is under it and shortens what spans it", "[kit][layout]") {
    SourcesModel model;
    Context context(model);
    hba::kit::Shell shell(context, 1280.0f, 800.0f);
    visage::Frame top, stage, deck, macros, spanning;
    shell.place(&top, {0.0f, 0.0f, 1280.0f, 56.0f});
    shell.place(&stage, {0.0f, 56.0f, 1280.0f, 411.0f});
    shell.place(&deck, {0.0f, 467.0f, 1280.0f, 281.0f});
    shell.place(&macros, {0.0f, 748.0f, 1280.0f, 52.0f});
    shell.place(&spanning, {0.0f, 0.0f, 1280.0f, 800.0f});
    CHECK(shell.heightWithoutDeck() == 800.0f); // no deck named: the design is whole
    shell.setDeck(&deck);
    shell.finish();
    CHECK(shell.heightWithoutDeck() == 519.0f);

    shell.openOffscreen(1280, 800);
    REQUIRE(macros.y() == Approx(748.0f));
    REQUIRE(deck.isVisible());

    shell.showDeck(false);
    CHECK_FALSE(deck.isVisible());
    CHECK(top.y() == Approx(0.0f));
    CHECK(stage.y() == Approx(56.0f));
    CHECK(stage.height() == Approx(411.0f));
    CHECK(macros.y() == Approx(467.0f));
    CHECK(macros.height() == Approx(52.0f));
    CHECK(spanning.height() == Approx(519.0f));

    shell.showDeck(true);
    CHECK(deck.isVisible());
    CHECK(deck.y() == Approx(467.0f));
    CHECK(deck.height() == Approx(281.0f));
    CHECK(macros.y() == Approx(748.0f));
    CHECK(spanning.height() == Approx(800.0f));
    shell.release();
}

TEST_CASE("The source strip gives its width at the scale it is asked at", "[kit][layout]") {
    SourcesModel model;
    Context context(model);
    visage::Frame window;
    context.window = &window;
    hba::kit::SourceStrip strip(context, {1, 2, 3, 4});

    context.scale = 1.0f;
    const float small = strip.contentWidth();
    REQUIRE(small > 0.0f);
    strip.setBounds(0.0f, 0.0f, small, 26.0f);
    strip.tick(); // a frame passes: the strip lays its labels out in its bounds

    // The editor grows; whatever places the strip asks its width before it gives the strip its new bounds.
    context.scale = 2.0f;
    const float large = strip.contentWidth();
    CHECK(large > 1.8f * small);
    CHECK(large < 2.2f * small);
}

TEST_CASE("Opening a page with the deck away asks for the deck", "[kit][layout][touch]") {
    Pages pages;
    REQUIRE(pages.context.focus == Focus::sound);

    SECTION("a station") {
        pages.tap("Voice page");
        CHECK(pages.askedSince() == 1);
        CHECK(pages.context.focus == Focus::voice);
    }
    SECTION("the station underlined already") {
        pages.tap("Sound page");
        CHECK(pages.askedSince() == 1);
    }
    SECTION("the preset's name, and again while the library is still out of sight") {
        pages.tap("Preset");
        CHECK(pages.askedSince() == 1);
        CHECK(pages.context.focus == Focus::library);
        pages.tap("Preset");
        CHECK(pages.askedSince() == 1);
        CHECK(pages.context.focus == Focus::library);
        pages.shell.showDeck(true);
        pages.tap("Preset");
        CHECK(pages.context.focus == Focus::sound);
    }
    SECTION("a source, and the matrix") {
        pages.tap("Mod 2");
        CHECK(pages.askedSince() == 1);
        CHECK(pages.context.focus == Focus::motion);
        CHECK(pages.context.motionTab == 1);
        pages.tap("Modulation matrix");
        CHECK(pages.askedSince() == 1);
        CHECK(pages.context.motionTab == pages.context.matrixTab);
    }
    SECTION("the voicing, and a menu's matrix and responses") {
        for (const auto& open : {pages.context.openVoicing, pages.context.showMatrix,
                                 std::function<void()>([&] { pages.context.openMapping(1, -1); })}) {
            open();
            CHECK(pages.askedSince() == 0);
            pages.shell.advance(1);
            CHECK(pages.askedSince() == 1);
        }
    }
    pages.shell.advance(5);
    CHECK(pages.askedSince() == 0); // each time once
}

TEST_CASE("Only the player's own opening of a page asks for the deck", "[kit][layout][touch]") {
    SECTION("a page that keeps up with what is played on the stage, or that a host or a script shows") {
        Pages pages;
        pages.context.setFocus(Focus::voice);
        pages.context.setMotion(1);
        pages.context.show(static_cast<int>(Focus::library), 0);
        pages.shell.advance(2);
        CHECK(pages.askedSince() == 0);
    }
    SECTION("a page of a deck in sight") {
        Pages pages(true);
        pages.tap("Voice page");
        CHECK(pages.askedSince() == 1);
        CHECK(pages.deck.isVisible());
        for (const char* name : {"Sound page", "Mod 1", "Modulation matrix", "Preset"})
            pages.tap(name);
        CHECK(pages.context.focus == Focus::library);
        pages.tap("Preset");
        CHECK(pages.context.focus == Focus::motion);
        CHECK(pages.askedSince() == 0);
        // Put away again, the pages opened meanwhile are no reason to bring it back.
        pages.shell.showDeck(false);
        pages.shell.advance(2);
        CHECK(pages.askedSince() == 0);
    }
    SECTION("the narrow layout, which shows the page itself") {
        Pages pages;
        pages.context.narrow = true;
        pages.tap("Voice page");
        CHECK(pages.context.focus == Focus::voice);
        CHECK(pages.askedSince() == 0);
    }
    SECTION("an editor with no deck to put away") {
        SourcesModel model;
        PagesContext context(model);
        hba::kit::Shell shell(context, 1280.0f, 800.0f);
        shell.finish();
        int asked = 0;
        shell.onDeckWanted = [&asked] { ++asked; };
        shell.openOffscreen(1280, 800);
        shell.showDeck(false);
        context.openStation(Focus::voice);
        shell.advance(2);
        CHECK(asked == 0);
        shell.release();
    }
}
