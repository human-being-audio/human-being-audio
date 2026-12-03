// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>
#include <hba/kit/context.h>
#include <hba/kit/model.h>
#include <hba/kit/play.h>

// Xlib defines Status as a macro, so the corner's status type is named before X11's headers come in.
using CornerStatus = hba::kit::DragOut::Status;

#include <visage/app.h>
#include <visage_windowing/linux/windowing_x11.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {
// The drag-out corner reads nothing from its model: an empty one stands in for the product's.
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

int grabPointer(Display* display) {
    return XGrabPointer(display, DefaultRootWindow(display), False, ButtonReleaseMask, GrabModeAsync, GrabModeAsync,
                        None, None, CurrentTime);
}
} // namespace

TEST_CASE("An embedded drag-out corner hands its X11 pointer grab to the native file drag", "[file-drag]") {
    std::unique_ptr<Display, decltype(&XCloseDisplay)> host{XOpenDisplay(nullptr), XCloseDisplay};
    REQUIRE(host != nullptr);
    const auto parent = XCreateSimpleWindow(host.get(), DefaultRootWindow(host.get()), 0, 0, 160, 80, 0, 0, 0);
    XMapWindow(host.get(), parent);
    XSync(host.get(), False);

    NoModel model;
    hba::kit::Context context(model);
    visage::ApplicationWindow app;
    int renders = 0, hostGrab = -1;
    const auto ready = [] {
        CornerStatus status;
        status.ready = true;
        return status;
    };
    hba::kit::DragOut corner(context, "WAV", ready, [&] { ++renders; }, [&] { hostGrab = grabPointer(host.get()); });
    app.addChild(&corner);
    corner.setBounds(0, 0, 160, 80);
    app.show(160, 80, reinterpret_cast<void*>(parent));
    corner.tick(); // reads the status: a file is there to drag
    auto* window = dynamic_cast<visage::WindowX11*>(app.window());
    REQUIRE(window != nullptr);
    REQUIRE(grabPointer(window->x11Connection()->display()) == GrabSuccess);
    REQUIRE(grabPointer(host.get()) == AlreadyGrabbed);

    visage::MouseEvent press;
    press.button_id = visage::kMouseButtonLeft;
    press.button_state = visage::kMouseButtonLeft;
    corner.mouseDown(press);
    auto drag = press;
    drag.window_position = drag.position = {8.0f, 8.0f};
    corner.mouseDrag(drag);
    CHECK(hostGrab == GrabSuccess);
    corner.mouseUp(drag);
    CHECK(renders == 0); // a drag is not a click
}
