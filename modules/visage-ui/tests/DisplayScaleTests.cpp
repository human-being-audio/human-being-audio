// SPDX-License-Identifier: GPL-3.0-or-later
// Text is measured at the display's scale (hba::kit::font, hba::ui::fontPx): a width is the width the canvas draws on
// a 2x display too, and a scale that changes while the editor is open reaches what was laid out by a width.
#include <hba/kit/shell.h>
#include <hba/kit/text.h>
#include <hba/kit/top_bar.h>

#include <catch2/catch_test_macros.hpp>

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
