// SPDX-License-Identifier: GPL-3.0-or-later
// The hover text (Context::hoverTip, tip.h) keeps its own copy of what it is given: a caller may build the text in
// the call, and the tip still reads it once the delay has passed. A new part of one frame is a new tip.
#include <hba/kit/context.h>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

using hba::kit::Context;

static_assert(std::is_same_v<decltype(Context::Tip::text), std::string>,
              "Context::Tip must own its text: callers pass hoverTip a std::string built in the call, which is gone "
              "by the time the tip draws. Keep Tip::text a std::string and copy into it in hoverTip.");

// A model with nothing to show: a tip needs none of it.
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

// Longer than any small-string buffer, so the text lives on the heap and is freed with the string.
std::string tabTip(std::string_view title) { return "Click to open the " + std::string(title) + " deck page."; }

// The pointer rests a little past the delay: added up in steps, the clock may fall a rounding short of it.
void rest(Context& context) { context.now += Context::kTipDelay * 1.25; }

} // namespace

TEST_CASE("A tip keeps its text after the string it was given is gone", "[kit][tip]") {
    PlainModel model;
    Context context(model);
    visage::Frame tabs;

    context.hoverTip(tabs, -1, tabTip("Oscillators"));
    // Take back the freed block with other text, as the next frame's drawing would.
    std::vector<std::string> churn(64, std::string(tabTip("Oscillators").size(), '#'));
    rest(context);

    REQUIRE(context.tipDue());
    CHECK(context.tip.text == "Click to open the Oscillators deck page.");
    CHECK(context.tip.owner == &tabs);
}

TEST_CASE("A new part of one frame is a new tip; resting on one part keeps it", "[kit][tip]") {
    PlainModel model;
    Context context(model);
    visage::Frame chips;

    context.hoverTip(chips, -1, tabTip("Filter"));
    rest(context);
    context.hoverTip(chips, -1, tabTip("Filter"));
    CHECK(context.tipDue()); // the pointer moving over the part it shows does not take it away

    context.hoverTip(chips, 3, tabTip("Filter"));
    CHECK(context.tip.param == 3);
    CHECK_FALSE(context.tipDue()); // another parameter: the wait starts again

    rest(context);
    context.hoverTip(chips, 3, tabTip("Space"));
    CHECK(context.tip.text == "Click to open the Space deck page.");
    CHECK_FALSE(context.tipDue()); // another text: the wait starts again
    rest(context);
    CHECK(context.tipDue());

    context.hideTip();
    context.hoverTip(chips, 3, tabTip("Space"));
    CHECK_FALSE(context.tipDue()); // a press hides it until the pointer leaves the part
    context.hoverTip(chips, 3, tabTip("Matrix"));
    rest(context);
    CHECK(context.tipDue());

    context.leaveTip(chips);
    CHECK(context.tip.owner == nullptr);
    CHECK(context.tip.text.empty());
}
