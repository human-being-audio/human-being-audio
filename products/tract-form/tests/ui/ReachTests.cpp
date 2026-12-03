// SPDX-License-Identifier: AGPL-3.0-or-later
// The kit draws each route's reach bar on a control's rail from Model::moved: where the engine takes the
// value. Tract Form's octave destinations sit on power-skewed rails, where a share of the range in octaves
// is not a share of the rail.
#include "tf/modulation.h"
#include "tf/ui/fake_model.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace tf;
using Catch::Approx;

TEST_CASE("a reach bar ends where the engine takes the value") {
    ui::FakeModel model;
    for (int d = 0; d < kModDestCount; ++d) {
        const auto& info = modDestInfo(static_cast<ModDest>(d));
        const auto& s = spec(info.param);
        CAPTURE(s.key);
        for (const float base : {s.min, s.def, s.max})
            for (const float sum : {-1.0f, -0.5f, 0.25f, 1.0f}) {
                const auto moved = model.moved(static_cast<int>(info.param), base, sum);
                REQUIRE(moved.has_value());
                CHECK(*moved == Approx(applyModulation(info, base, sum)).margin(1e-4));
            }
    }
    CHECK_FALSE(model.moved(static_cast<int>(ParamId::macro1), 0.0f, 1.0f).has_value());

    // Attack (1..500 ms on a power-skewed rail, moved in octaves) at its default: a full route lands on the
    // rail where its value does, which a share of the range read linearly on the rail misses by far.
    const auto& attack = spec(ParamId::ampAttack);
    const float base = attack.def;
    const float moved = *model.moved(static_cast<int>(ParamId::ampAttack), base, 1.0f);
    const float railAt = (moved - attack.min) / (attack.max - attack.min); // the kit's linear rail
    const float linear =
        (base - attack.min) / (attack.max - attack.min) + model.reach(static_cast<int>(ParamId::ampAttack));
    INFO("rail position " << railAt << ", linear share " << linear);
    CHECK(std::abs(railAt - linear) > 0.05f);
}
