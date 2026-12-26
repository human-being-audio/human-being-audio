// SPDX-License-Identifier: GPL-3.0-or-later
// The drag-out corner (play.h): what it hands over, and that it hands over and offers nothing while the product has
// nothing to give.
#include <hba/kit/context.h>
#include <hba/kit/play.h>
#include <hba/kit/shell.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Pointer = hba::kit::Shell::Pointer;

// The corner reads nothing from its model.
struct NoModel final : hba::kit::Model {
    hba::kit::ParamInfo none;
    int paramCount() const override { return 0; }
    const hba::kit::ParamInfo& param(int) const override { return none; }
    float get(int) const override { return 0.0f; }
    void begin(int) override {}
    void set(int, float) override {}
    void end(int) override {}
    std::string format(int, float) const override { return {}; }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return {}; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}
};

struct Corner {
    NoModel model;
    hba::kit::Context context{model};
    hba::kit::DragOut::Status status;
    int asks = 0, renders = 0, drags = 0;
    visage::MouseCursor cursor = visage::MouseCursor::Arrow;
    hba::kit::DragOut frame{context, "WAV", [this] { return status; }, [this] { ++renders; }, [this] { ++drags; }};
    hba::kit::Shell shell{context, 200.0f, 80.0f};

    Corner() {
        status.ready = true;
        status.detail = "4 bars";
        frame.onHover([this] { ++asks; });
        shell.place(&frame, {20.0f, 20.0f, 128.0f, 32.0f});
        shell.finish();
        shell.openOffscreen(200, 80);
        frame.eventHandler()->set_cursor_style = [this](visage::MouseCursor style) { cursor = style; };
    }
    ~Corner() { shell.release(); }

    void setEmpty(bool empty) {
        status.empty = empty;
        shell.advance(30);
    }
    void press(bool drag) {
        shell.pointer(Pointer::down, 60.0f, 36.0f);
        if (drag)
            shell.pointer(Pointer::drag, 90.0f, 50.0f);
        shell.pointer(Pointer::up, drag ? 90.0f : 60.0f, drag ? 50.0f : 36.0f);
    }
    int brightest() {
        shell.pointer(Pointer::move, 190.0f, 5.0f);
        shell.advance(60);
        const auto picture = shell.screenshot();
        int most = 0;
        for (int i = 0; i < picture.width() * picture.height() * 4; i += 4)
            most = std::max(most, static_cast<int>(picture.data()[i]));
        return most;
    }
};

} // namespace

TEST_CASE("A drag-out corner with nothing to hand over is greyed and does nothing", "[kit][drag-out]") {
    Corner corner;
    corner.setEmpty(false);
    corner.shell.pointer(Pointer::move, 60.0f, 36.0f);
    CHECK(corner.asks == 1);
    CHECK(corner.cursor == visage::MouseCursor::Pointing);
    CHECK(corner.frame.acceptsKeystrokes()); // what a screen reader hears it enabled by
    corner.press(false);
    CHECK(corner.renders == 1);
    corner.press(true);
    CHECK(corner.drags == 1);
    const int lit = corner.brightest();

    corner.shell.pointer(Pointer::move, 60.0f, 36.0f);
    CHECK(corner.cursor == visage::MouseCursor::Pointing);
    corner.setEmpty(true); // under the pointer
    CHECK(corner.cursor == visage::MouseCursor::Arrow);
    CHECK_FALSE(corner.frame.acceptsKeystrokes());
    const int asks = corner.asks;
    corner.shell.pointer(Pointer::move, 190.0f, 5.0f);
    corner.shell.pointer(Pointer::move, 60.0f, 36.0f);
    CHECK(corner.cursor == visage::MouseCursor::Arrow);
    CHECK(corner.asks == asks);
    corner.press(false);
    corner.press(true);
    corner.shell.key(visage::KeyCode::Return);
    CHECK(corner.renders == 1);
    CHECK(corner.drags == 1);
    CHECK(3 * corner.brightest() < 2 * lit);

    corner.setEmpty(false);
    CHECK(corner.frame.acceptsKeystrokes());
    corner.press(false);
    CHECK(corner.renders == 2);
}
