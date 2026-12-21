// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"

#include <hba/kit/macros.h>
#include <hba/ui/accessible_controls.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

TEST_CASE("A macro drag owns its host gesture until release, cancellation or teardown", "[macro-gesture]") {
    using Key = visage::KeyCode;
    enum class Input { none, wheel, accessible, left, right, up, down };
    enum class End { release, cancel, teardown };
    constexpr auto id = dp::ParamId::macro1;
    for (const auto ending : {End::release, End::cancel, End::teardown}) {
        for (const auto input :
             {Input::none, Input::wheel, Input::accessible, Input::left, Input::right, Input::up, Input::down}) {
            CAPTURE(static_cast<int>(ending), static_cast<int>(input));
            dp::ui::FakeModel model;
            model.set(id, 0.25f);
            hba::kit::Context context(model);
            auto bar = hba::kit::makeMacroBar(context);
            bar->setBounds(0, 0, 1280, 60);
            const auto& children = bar->children();
            const auto found =
                std::find_if(children.begin(), children.end(), [](auto* f) { return f->name() == "Macro 1"; });
            REQUIRE(found != children.end());
            auto& slot = **found;
            auto* control = dynamic_cast<hba::ui::ParameterControl*>(&slot);
            REQUIRE(control != nullptr);
            visage::MouseEvent event;
            event.position = {88, 16};
            event.button_id = visage::kMouseButtonLeft;
            event.wheel_delta_y = 1.0f;
            slot.mouseDown(event);
            REQUIRE(model.openGestures() == 1);
            event.position.y -= 46;
            slot.mouseDrag(event);
            const float held = model.get(id);
            REQUIRE(held > 0.25f);
            const auto interrupt = [&] {
                if (input == Input::accessible) {
                    control->setFromNormalised(0.9f);
                    return true;
                }
                if (input == Input::wheel)
                    return slot.mouseWheel(event);
                const Key key = input == Input::left    ? Key::Left
                                : input == Input::right ? Key::Right
                                : input == Input::up    ? Key::Up
                                                        : Key::Down;
                return slot.keyPress({key, 0, true});
            };
            if (input != Input::none)
                REQUIRE(interrupt());
            CHECK(model.get(id) == held);
            CHECK(model.openGestures() == 1);
            if (ending != End::teardown) {
                if (ending == End::cancel) {
                    event.is_cancelled = true;
                    event.button_id = visage::kMouseButtonNone;
                }
                slot.mouseUp(event);
                CHECK(model.openGestures() == 0);
                if (input != Input::none) {
                    REQUIRE(interrupt());
                    CHECK(model.get(id) != held);
                    CHECK(model.openGestures() == 0);
                }
            }
            bar.reset();
            CHECK(model.openGestures() == 0);
        }
    }
}
