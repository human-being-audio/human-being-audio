// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's pictures draw every value as it plays (ui/src/played.h): at rest, the next hit as the routes and
// Punch, Tight, Metal and Smack will play it. These check that against the engine itself: the harness's model runs
// the real engine, so striking it (Main, full velocity) reports what the hit took.
#include "../../ui/tools/fake_model.h"
#include "played.h"

#include <hba/core/test/sweep.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

using namespace sb;
using namespace sb::ui;
using Catch::Approx;

namespace {

// Strikes the model and compares the hit the engine reports with the one drawn at rest: the destinations read
// at the hit, or with `everyParam` every parameter (for routes whose sources hold still while the hit sounds).
void checkRestIsPlayed(FakeModel& model, bool everyParam) {
    for (int i = 0; i < 12; ++i) // the last hit ends
        model.refreshVisuals();
    Context ctx(model);
    const auto rest = restValues(ctx);
    model.strike();
    model.refreshVisuals();
    const auto& t = model.visuals();
    REQUIRE(t.active);
    for (const auto& s : kParams) {
        const auto dest = modDestFor(s.id);
        if (!everyParam && (!dest || modDestInfo(*dest).timing != ModTiming::hit))
            continue;
        INFO(s.key);
        const auto i = static_cast<std::size_t>(s.id);
        CHECK(rest[i] == Approx(t.played[i]).margin(1.0e-4));
    }
    // While it sounds, the pictures read the engine's report.
    CHECK(model.sounding());
    const auto played = playedValues(ctx);
    for (std::size_t i = 0; i < played.size(); ++i)
        CHECK(played[i] == t.played[i]);
}

void checkPlayedPresetsQuarter(std::size_t quarter) {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(SB_PRESET_DIR))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    REQUIRE(!files.empty());
    const std::size_t begin = quarter * files.size() / 4;
    const std::size_t end = (quarter + 1) * files.size() / 4;
    for (std::size_t idx = begin; idx < end; idx += static_cast<std::size_t>(hba::core::test::sweepStep(5))) {
        const auto& file = files[idx];
        INFO(file.filename().string());
        FakeModel model;
        REQUIRE(model.loadFile(file.string()));
        checkRestIsPlayed(model, false);
    }
}

} // namespace

// Split across four quarters so ctest -j 4 runs the factory preset strikes in parallel.
TEST_CASE("The next hit the editor draws is the hit the engine plays across factory presets (1/4)", "[ui][played]") {
    checkPlayedPresetsQuarter(0);
}
TEST_CASE("The next hit the editor draws is the hit the engine plays across factory presets (2/4)", "[ui][played]") {
    checkPlayedPresetsQuarter(1);
}
TEST_CASE("The next hit the editor draws is the hit the engine plays across factory presets (3/4)", "[ui][played]") {
    checkPlayedPresetsQuarter(2);
}
TEST_CASE("The next hit the editor draws is the hit the engine plays across factory presets (4/4)", "[ui][played]") {
    checkPlayedPresetsQuarter(3);
}

TEST_CASE("The next hit the editor draws matches macros, Velocity and performance moves on every parameter",
          "[ui][played]") {
    FakeModel model;
    model.setModRoute(4, ModRoute{ModSource::macro1, destOf(ParamId::bodyHz), 0.5f, {}});
    model.setModRoute(5, ModRoute{ModSource::macro2, destOf(ParamId::drive), -0.4f, {}});
    model.setModRoute(6, ModRoute{ModSource::macro1, destOf(ParamId::bodyPhase), 0.3f, {}});
    model.setModRoute(7, ModRoute{ModSource::velocity, destOf(ParamId::punch), 0.25f, {}});
    model.set(ParamId::macro1, 0.6f);
    model.set(ParamId::macro2, 0.9f);
    model.set(ParamId::tight, 0.5f);
    model.set(ParamId::metal, 0.4f);
    model.set(ParamId::smack, 0.3f);
    checkRestIsPlayed(model, true);
}
