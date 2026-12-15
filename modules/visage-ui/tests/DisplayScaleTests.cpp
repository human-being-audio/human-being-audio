// SPDX-License-Identifier: GPL-3.0-or-later
// Text is measured at the display's scale (hba::kit::font, hba::ui::fontPx): a width is the width the canvas draws on
// a 2x display too, and a scale that changes while the editor is open reaches what was laid out by a width. An editor
// drawn off-screen, as the harness and the UI tests draw it, is on the display it is told of.
#include <hba/core/test/environment.h>
#include <hba/kit/shell.h>
#include <hba/kit/snapshot_main.h>
#include <hba/kit/text.h>
#include <hba/kit/top_bar.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using hba::kit::Context;
using hba::kit::Weight;

// A model with nothing to show: the top bar needs only its preset's name.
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

// The width the canvas draws: visage::Canvas::text gives the font its own scale before it places a glyph.
float drawnWidth(const Context& context, std::string_view text, float designSize, Weight weight, float display) {
    return hba::ui::fontPx(context.textPx(designSize), 1.0f, weight)
        .withDpiScale(display)
        .stringWidth(visage::String::convertToUtf32(std::string(text)));
}

} // namespace

TEST_CASE("A width is measured at the display's scale, the one the canvas draws at", "[kit][text]") {
    PlainModel model;
    Context context(model);
    CHECK(context.displayScale() == 1.0f); // no window: a control on its own
    visage::Frame window;
    context.window = &window;

    struct Line {
        std::string_view text;
        float designSize;
        Weight weight;
    };
    const Line lines[] = {{"Asym Reese Monolith", 14.0f, Weight::medium},
                          {"Two filters in series, each with its own drive.", 11.5f, Weight::regular},
                          {"1/16", 8.0f, Weight::regular}};
    bool scaleMatters = false;
    for (float display : {1.0f, 1.25f, 1.5f, 2.0f}) {
        window.setDpiScale(display);
        REQUIRE(context.displayScale() == display);
        for (float editor : {0.8f, 1.0f, 1.25f, 1.5f}) {
            context.scale = editor;
            for (const Line& line : lines) {
                const float measured = hba::kit::textWidth(context, line.text, line.designSize, line.weight);
                CHECK(measured == drawnWidth(context, line.text, line.designSize, line.weight, display));
                scaleMatters |= measured != drawnWidth(context, line.text, line.designSize, line.weight, 1.0f);
            }
        }
    }
    // Or the test could not tell a width taken at 1x from the width drawn.
    CHECK(scaleMatters);
}

TEST_CASE("A display's scale that changes while the editor is open lays the top bar out again", "[kit][text]") {
    PlainModel model;
    Context context(model);
    hba::kit::Shell shell(context, 1280.0f, 800.0f);
    const std::string wordmark = "strike body";
    hba::kit::TopBarConfig config;
    config.wordmark = wordmark;
    hba::kit::TopBar bar(context, std::move(config));
    shell.place(&bar, {0.0f, 0.0f, 1280.0f, 56.0f});
    shell.finish();
    shell.showAt(1.0f);

    const visage::Frame* about = nullptr;
    for (const visage::Frame* child : bar.children()) {
        if (child->name() == "About " + wordmark)
            about = child;
    }
    REQUIRE(about != nullptr);

    // As wide as the name is drawn, plus room to click (TopBar::resized).
    const auto asDrawn = [&] {
        return hba::kit::textWidth(context, wordmark, 15.5f, Weight::medium) + context.px(10.0f);
    };
    std::vector<float> widths;
    for (float display : {1.0f, 2.0f, 1.5f}) {
        // As a window does when it moves to another display: its top frame is told, and that tells every frame below.
        shell.rootFrame().topParentFrame()->setDpiScale(display);
        REQUIRE(context.displayScale() == display);
        CHECK(about->width() == asDrawn());
        widths.push_back(about->width());
    }
    // Or a layout left at the first scale would pass.
    CHECK(widths[0] != widths[1]);
    CHECK(widths[1] != widths[2]);
    shell.release();
}

TEST_CASE("An editor off-screen draws at the shell's display scale, never the main screen's", "[kit][text]") {
    PlainModel model;
    Context context(model);
    hba::kit::Shell shell(context, 1280.0f, 800.0f);
    hba::kit::TopBarConfig config;
    config.wordmark = "diptych";
    hba::kit::TopBar bar(context, std::move(config));
    shell.place(&bar, {0.0f, 0.0f, 1280.0f, 56.0f});
    shell.finish();
    CHECK(shell.displayScale() == 1.0f);

    // 1 differs from a Retina Mac's main screen and 2 from CI's, so on either one a scale left to the machine fails.
    for (float display : {1.0f, 2.0f, 1.5f, 1.25f}) {
        shell.setDisplayScale(display);
        shell.showAt(1.0f);
        REQUIRE(context.displayScale() == display);
        // Where a popup menu attaches, which it fits and flips within.
        const auto* top = shell.rootFrame().topParentFrame();
        CHECK(top->dpiScale() == display);
        CHECK(top->width() == shell.rootFrame().width());
        CHECK(top->height() == shell.rootFrame().height());
        const auto picture = shell.screenshot();
        CHECK(picture.width() == std::lround(1280.0f * display));
        CHECK(picture.height() == std::lround(800.0f * display));
        // The size menu opens the editor again, on the same display.
        shell.showAt(0.8f);
        CHECK(context.displayScale() == display);
        CHECK(shell.screenshot().width() == std::lround(1024.0f * display));
    }
    shell.release();
}

TEST_CASE("The harness takes its display's scale off its command line", "[kit][text]") {
    using Args = std::vector<std::string>;
    struct Taken {
        std::optional<float> scale;
        Args left;
    };
    const auto take = [](Args args) {
        std::vector<char*> argv;
        for (auto& arg : args)
            argv.push_back(arg.data());
        argv.push_back(nullptr);
        int argc = static_cast<int>(args.size());
        Taken taken{hba::kit::takeDisplayScale(argc, argv.data(), "test"), {}};
        taken.left.assign(argv.begin(), argv.begin() + argc);
        CHECK(argv[static_cast<std::size_t>(argc)] == nullptr);
        return taken;
    };
    // The rest of the command line is read as it was without the option, wherever the option stood.
    const auto taken = [&take](Args args, float scale, const Args& left) {
        const auto result = take(std::move(args));
        REQUIRE(result.scale.has_value());
        CHECK(*result.scale == scale);
        CHECK(result.left == left);
    };
    taken({"x", "--script", "s.txt", "--display-scale", "2", "--no-shots", "p.json"}, 2.0f,
          {"x", "--script", "s.txt", "--no-shots", "p.json"});
    taken({"x", "out.png", "-", "1", "0", "--display-scale", "1.5"}, 1.5f, {"x", "out.png", "-", "1", "0"});
    taken({"x", "--display-scale", "1.25", "out.png"}, 1.25f, {"x", "out.png"});
    // Given twice, both come off and the last is the scale.
    taken({"x", "--display-scale", "2", "--script", "s.txt", "--display-scale", "1.5"}, 1.5f,
          {"x", "--script", "s.txt"});
    // No scale but one from 1 to 4: a percentage, a word, a missing value.
    for (const Args& bad : {Args{"x", "out.png", "--display-scale", "200"}, Args{"x", "--display-scale", "0.5"},
                            Args{"x", "--display-scale", "2x"}, Args{"x", "--display-scale", ""},
                            Args{"x", "--display-scale", "nan"}, Args{"x", "out.png", "--display-scale"}})
        CHECK_FALSE(take(bad).scale.has_value());
    // Nothing asked: 1, whatever the machine's screen, unless a test preset asks.
    if (!hba::core::test::environment(hba::kit::kDisplayScaleVariable))
        taken({"x", "--script", "s.txt"}, 1.0f, {"x", "--script", "s.txt"});
}
