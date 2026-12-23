// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The interface's model held to the engine: what it shows at rest and while it plays.
#include "fake_model.h"
#include "theme.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

namespace {
using st::ParamId;
using st::ui::FakeModel;
} // namespace

TEST_CASE("At rest every control shows where it is set, with its macros and held sources applied", "[ui]") {
    FakeModel model;
    model.set(ParamId::knob1, 0.3f);
    model.refreshVisuals();
    CHECK_FALSE(model.sounding());
    CHECK(model.restParams()[ParamId::knob1] == Catch::Approx(0.3f));
    model.set(ParamId::macro1, 1.0f); // Init routes Macro 1 to Knob 1 at 45%
    model.refreshVisuals();
    CHECK(model.restParams()[ParamId::knob1] == Catch::Approx(0.75f));
}

TEST_CASE("While it plays the lanes scroll with what the engine sends, and stand still at rest", "[ui]") {
    FakeModel model;
    model.play(true);
    for (int i = 0; i < 60; ++i)
        model.refreshVisuals();
    CHECK(model.sounding());
    const auto& lane = model.visuals().knobs[0];
    CHECK(lane.back() == model.visuals().engine.played[static_cast<std::size_t>(ParamId::knob1)]);
    CHECK(*std::max_element(lane.end() - 60, lane.end()) > 0.6f);
    model.play(false);
    for (int i = 0; i < 90; ++i)
        model.refreshVisuals();
    CHECK_FALSE(model.sounding());
    const auto still = model.visuals().knobs;
    for (int i = 0; i < 30; ++i)
        model.refreshVisuals();
    CHECK(model.visuals().knobs == still);
}

TEST_CASE("Every heard source opens the Sound page, and the rest open theirs", "[ui]") {
    FakeModel model;
    const st::ui::Context context(model);
    for (const auto source : st::ui::kHeardSources)
        CHECK(context.sourceStation(static_cast<int>(source)) == st::ui::Focus::sound);
    CHECK_FALSE(context.sourceStation(static_cast<int>(st::ModSource::key)));
    CHECK(context.sourcePage(static_cast<int>(st::ModSource::mod3)) == 2);
    CHECK(context.sourcePage(static_cast<int>(st::ModSource::velocity)) == st::ui::kMatrixTab);
}

TEST_CASE("Every bank preset's fingerprint is a real measurement", "[ui][library]") {
    FakeModel model;
    model.loadBank(ST_PRESET_DIR "/init.json");
    std::uint64_t key = 0;
    std::function<std::array<float, 24>()> job;
    REQUIRE(model.presetPrint(0, key, job));
    const auto print = job();
    for (std::size_t k = 0; k < 8; ++k) {
        CHECK(print[k * 3] <= print[k * 3 + 1] + 1.0e-4f);
        CHECK(print[k * 3 + 1] <= print[k * 3 + 2] + 1.0e-4f);
    }
    CHECK(print[2] - print[0] > 0.05f); // Low moves Knob 1 over the bass and drums
}
