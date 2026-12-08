// SPDX-License-Identifier: GPL-3.0-or-later
// The on-render Quality (hba/core/render_quality.h): what the engine plays, and the choice the voicing offers.
#include <hba/core/render_quality.h>

#include <catch2/catch_test_macros.hpp>

using hba::core::kRenderAsLive;
using hba::core::renderChoicePosition;
using hba::core::renderChoiceStep;
using hba::core::renderedQuality;

TEST_CASE("Playing live, the engine plays the live Quality whatever is chosen for rendering", "[render-quality]") {
    for (int live = 0; live < 3; ++live)
        for (int onRender = kRenderAsLive; onRender < 3; ++onRender)
            CHECK(renderedQuality(live, onRender, false) == live);
}

TEST_CASE("Rendering offline, the engine plays the on-render step when it is above the live one", "[render-quality]") {
    CHECK(renderedQuality(0, kRenderAsLive, true) == 0);
    CHECK(renderedQuality(0, 2, true) == 2);
    CHECK(renderedQuality(1, 2, true) == 2);
    // Never below what was heard.
    CHECK(renderedQuality(2, 1, true) == 2);
    CHECK(renderedQuality(2, 0, true) == 2);
}

TEST_CASE("The voicing offers As live and each step above the live one", "[render-quality]") {
    // Live at step 1 of three: As live, step 2.
    CHECK(renderChoicePosition(1, kRenderAsLive) == 0);
    CHECK(renderChoicePosition(1, 2) == 1);
    CHECK(renderChoiceStep(1, 0) == kRenderAsLive);
    CHECK(renderChoiceStep(1, 1) == 2);
    // A chosen step the live Quality has reached or passed shows as As live, which is what it renders at.
    CHECK(renderChoicePosition(2, 2) == 0);
    CHECK(renderChoicePosition(2, 1) == 0);
    // Every position the list offers stores a step that position reads back.
    for (int live = 0; live < 3; ++live)
        for (int position = 0; position < 3 - live; ++position)
            CHECK(renderChoicePosition(live, renderChoiceStep(live, position)) == position);
}
