// SPDX-License-Identifier: GPL-3.0-or-later
// A gesture a control holds open while something else takes over. A flicked tape glides on with its parameter's gesture
// open, and stops when the model ends it for the next edit. A drag in the curve editor lets go when the curve it
// writes is replaced underneath, by a preset, an undo or the host's program change.
#include <hba/kit/controls.h>
#include <hba/kit/motion.h>
#include <hba/kit/shell.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Pointer = hba::kit::Shell::Pointer;

class GestureModel final : public hba::kit::Model {
  public:
    GestureModel() {
        info_.key = "amount";
        info_.name = "Amount";
        info_.max = 100.0f;
        curve_.count = 2;
        curve_.points[0] = {.x = 0.0f, .y = 0.5f};
        curve_.points[1] = {.x = 1.0f, .y = 0.5f};
    }
    int paramCount() const override { return 1; }
    const hba::kit::ParamInfo& param(int) const override { return info_; }
    float get(int) const override { return value; }
    void begin(int) override { ++open; }
    void set(int, float v) override { value = v; }
    void end(int) override {
        --open;
        gliding_ = false;
    }
    void glide(int) override { gliding_ = true; }
    bool gliding(int) const override { return gliding_; }
    std::string format(int, float) const override { return {}; }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    int curveCount() const override { return 1; }
    hba::dsp::Curve curve(int) const override { return curve_; }
    void setCurve(int, const hba::dsp::Curve& c) override { curve_ = c; }
    void beginCurveEdit() override { ++curveOpen; }
    void endCurveEdit() override { --curveOpen; }

    float value = 50.0f;
    int open = 0, curveOpen = 0;

  private:
    hba::kit::ParamInfo info_{};
    hba::dsp::Curve curve_{};
    bool gliding_ = false;
};

} // namespace

TEST_CASE("A flicked tape glides with its gesture open, and stops where the next edit ends it", "[ui][gesture]") {
    GestureModel model;
    hba::kit::Context context{model};
    hba::kit::Shell shell{context, 400.0f, 200.0f};
    hba::kit::Tape tape{context, 0};
    shell.place(&tape, {20.0f, 40.0f, 300.0f, 60.0f});
    shell.finish();
    shell.openOffscreen(400, 200);
    shell.advance(4);

    shell.pointer(Pointer::move, 170.0f, 70.0f);
    shell.pointer(Pointer::down, 170.0f, 70.0f);
    for (int i = 1; i <= 6; ++i) {
        shell.pointer(Pointer::drag, 170.0f + 14.0f * static_cast<float>(i), 70.0f);
        shell.advance(1);
    }
    shell.pointer(Pointer::up, 254.0f, 70.0f);
    const float released = model.value;
    shell.advance(3);
    REQUIRE(model.value != released);
    REQUIRE(model.open == 1);
    REQUIRE(model.gliding(0));

    SECTION("left alone it comes to rest and closes its gesture") { shell.advance(120); }
    SECTION("the model ends it") {
        model.end(0);
        const float ended = model.value;
        shell.advance(120);
        CHECK(model.value == ended);
    }
    CHECK(model.open == 0);
    CHECK_FALSE(model.gliding(0));
    shell.release();
}

TEST_CASE("A drag in the curve editor lets go of a curve replaced underneath", "[ui][gesture]") {
    GestureModel model;
    hba::kit::Context context{model};
    hba::kit::Shell shell{context, 700.0f, 330.0f};
    auto panel = hba::kit::makeCurveEditor(context, 0);
    shell.place(panel.get(), {0.0f, 0.0f, 700.0f, 330.0f});
    shell.finish();
    shell.openOffscreen(700, 330);
    shell.advance(4);
    const auto drawn = model.curve(0);

    shell.pointer(Pointer::move, 300.0f, 140.0f);
    shell.pointer(Pointer::down, 300.0f, 140.0f); // a point added
    shell.pointer(Pointer::drag, 304.0f, 110.0f);
    REQUIRE(model.curve(0) != drawn);
    REQUIRE(model.curveOpen == 1);

    auto preset = drawn;
    preset.points[0].y = 0.125f;
    model.setCurve(0, preset);
    SECTION("the drag goes on") { shell.pointer(Pointer::drag, 308.0f, 90.0f); }
    SECTION("the button is let go of") {}
    shell.pointer(Pointer::up, 308.0f, 90.0f);
    CHECK(model.curve(0) == preset);
    CHECK(model.curveOpen == 0);

    // The next press draws on the curve that is there now.
    shell.pointer(Pointer::down, 300.0f, 140.0f);
    shell.pointer(Pointer::drag, 304.0f, 110.0f);
    shell.pointer(Pointer::up, 304.0f, 110.0f);
    CHECK(model.curve(0).points[0].y == 0.125f);
    CHECK(model.curve(0).count > preset.count);
    CHECK(model.curveOpen == 0);
    shell.release();
}
