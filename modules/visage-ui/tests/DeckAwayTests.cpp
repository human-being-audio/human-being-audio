// SPDX-License-Identifier: GPL-3.0-or-later
// An editor shown in an area too short for its whole design puts its deck away (hba/kit/editor.h): the frames under
// the deck close up, those that span it are that much shorter, and bringing it back restores every place. And a
// frame placed by a width it asks a child for gets that width at the scale of the moment, so an editor that grows
// (a size-menu step up, an iPad turned back to landscape) lays out as one opened at that size.
#include <hba/kit/mod.h>
#include <hba/kit/shell.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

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
