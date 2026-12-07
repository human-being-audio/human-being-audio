// SPDX-License-Identifier: AGPL-3.0-or-later
#include "sb/archetypes.h"

#include "sb/performance.h"

#include <hba/core/mutate.h>

#include <cmath>
#include <vector>

namespace sb {

namespace {
// The recipes are written in percentages 0..100, with decays and the drop's time as one-pole time constants;
// these convert them to the parameters' units.
constexpr float pct(float percent) { return percent * 0.01f; }
float t60(float tauMs) { return static_cast<float>(static_cast<double>(tauMs) * kLn1000); }
// The drop's time constant with its curve (percent) steepening it, as the recipes draw it: its -60 dB point.
// (Each recipe's curve shapes the drop: above 50% it snaps down early.)
float dropTime(float tauMs, float curvePercent) {
    return static_cast<float>(
        perf::legacyDropTimeMs(static_cast<double>(tauMs), static_cast<double>(curvePercent) * 0.01));
}
} // namespace

ArchetypeRecipe makeArchetypeRecipe(Archetype kind) noexcept {
    Params p = Params::defaults();
    std::string_view name = "Init Snare";

    switch (kind) {
    case Archetype::snare:
        name = "Init Neuro Snare";
        p.set(ParamId::bodyHz, 185.0f);
        p.set(ParamId::bodyWave, 1.0f); // Warm Sine
        p.set(ParamId::pitchDrop, 19.0f);
        p.set(ParamId::pitchCurve, pct(62.0f));
        p.set(ParamId::pitchTime, dropTime(11.0f, 62.0f));
        p.set(ParamId::bodyDecay, t60(150.0f));
        p.set(ParamId::bodyFm, pct(20.0f));
        p.set(ParamId::bodyLevel, pct(92.0f));
        p.set(ParamId::shellModel, 0.0f); // Snare Shell
        p.set(ParamId::malletType, 0.0f); // Wood Stick
        p.set(ParamId::shellTune, 4.0f);
        p.set(ParamId::shellTension, pct(50.0f));
        p.set(ParamId::strikePos, pct(32.0f));
        p.set(ParamId::shellDecay, t60(170.0f));
        p.set(ParamId::shellDamp, pct(44.0f));
        p.set(ParamId::shellLevel, pct(74.0f));
        p.set(ParamId::wireColor, 0.0f);
        p.set(ParamId::wireBuzz, pct(42.0f));
        p.set(ParamId::clickAmt, pct(72.0f));
        p.set(ParamId::wireDuck, pct(78.0f));
        p.set(ParamId::wireLevel, pct(74.0f));
        p.set(ParamId::disperserAmt, pct(32.0f));
        p.set(ParamId::disperserHz, 380.0f);
        p.set(ParamId::drive, pct(42.0f));
        p.set(ParamId::scoopAmt, pct(24.0f));
        p.set(ParamId::roomAmt, pct(16.0f));
        break;

    case Archetype::clap:
        name = "Init Layered Clap";
        p.set(ParamId::bodyHz, 230.0f);
        p.set(ParamId::bodyWave, 2.0f); // Tri-Punch
        p.set(ParamId::pitchDrop, 14.0f);
        p.set(ParamId::pitchCurve, pct(70.0f));
        p.set(ParamId::pitchTime, dropTime(7.0f, 70.0f));
        p.set(ParamId::bodyDecay, t60(78.0f));
        p.set(ParamId::bodyLevel, pct(36.0f));
        p.set(ParamId::shellModel, 0.0f); // Snare Shell
        p.set(ParamId::malletType, 3.0f); // Rim Flam
        p.set(ParamId::shellTune, 7.0f);
        p.set(ParamId::shellTension, pct(44.0f));
        p.set(ParamId::strikePos, pct(66.0f));
        p.set(ParamId::shellDecay, t60(130.0f));
        p.set(ParamId::shellDamp, pct(32.0f));
        p.set(ParamId::shellSpread, pct(74.0f));
        p.set(ParamId::shellLevel, pct(68.0f));
        p.set(ParamId::wireColor, 2.0f); // Air Sizzle
        p.set(ParamId::wireBuzz, pct(55.0f));
        p.set(ParamId::clickAmt, pct(84.0f));
        p.set(ParamId::clickTone, 5600.0f);
        p.set(ParamId::wireDuck, pct(34.0f));
        p.set(ParamId::wireDuckMs, t60(6.0f));
        p.set(ParamId::wireTone, 4200.0f);
        p.set(ParamId::wireDecay, t60(195.0f));
        p.set(ParamId::wireWidth, pct(88.0f));
        p.set(ParamId::wireLevel, pct(94.0f));
        p.set(ParamId::disperserAmt, pct(24.0f));
        p.set(ParamId::disperserHz, 640.0f);
        p.set(ParamId::drive, pct(38.0f));
        p.set(ParamId::scoopAmt, pct(36.0f));
        p.set(ParamId::roomAmt, pct(38.0f));
        break;

    case Archetype::metal:
        name = "Init Steel Anvil";
        p.set(ParamId::bodyHz, 145.0f);
        p.set(ParamId::bodyWave, 3.0f); // Sub-Square
        p.set(ParamId::pitchDrop, 12.0f);
        p.set(ParamId::bodyFm, pct(48.0f));
        p.set(ParamId::bodyFmRatio, 2.76f);
        p.set(ParamId::bodyDecay, t60(190.0f));
        p.set(ParamId::bodyLevel, pct(54.0f));
        p.set(ParamId::shellModel, 1.0f); // Kirchhoff Plate
        p.set(ParamId::malletType, 2.0f); // Metal Hammer
        p.set(ParamId::shellTune, 11.0f);
        p.set(ParamId::shellTension, pct(68.0f));
        p.set(ParamId::strikePos, pct(74.0f));
        p.set(ParamId::shellStretch, pct(22.0f));
        p.set(ParamId::shellDecay, t60(420.0f));
        p.set(ParamId::shellDamp, pct(14.0f));
        p.set(ParamId::shellSpread, pct(78.0f));
        p.set(ParamId::shellLevel, pct(96.0f));
        p.set(ParamId::wireColor, 1.0f); // Crushed Metal
        p.set(ParamId::wireBuzz, pct(62.0f));
        p.set(ParamId::clickAmt, pct(82.0f));
        p.set(ParamId::clickTone, 7600.0f);
        p.set(ParamId::wireLevel, pct(44.0f));
        p.set(ParamId::disperserAmt, pct(36.0f));
        p.set(ParamId::disperserHz, 520.0f);
        p.set(ParamId::drive, pct(56.0f));
        p.set(ParamId::driveModel, 2.0f); // West Fold
        p.set(ParamId::scoopAmt, pct(22.0f));
        p.set(ParamId::roomAmt, pct(32.0f));
        break;

    case Archetype::tom:
        name = "Init Tension Tom";
        p.set(ParamId::bodyHz, 96.0f);
        p.set(ParamId::bodyWave, 1.0f); // Warm Sine
        p.set(ParamId::pitchDrop, 12.0f);
        p.set(ParamId::pitchCurve, pct(44.0f));
        p.set(ParamId::pitchTime, dropTime(28.0f, 44.0f));
        p.set(ParamId::bodyDecay, t60(260.0f));
        p.set(ParamId::bodyFm, pct(8.0f));
        p.set(ParamId::bodyLevel, pct(96.0f));
        p.set(ParamId::shellModel, 2.0f); // Drumhead
        p.set(ParamId::malletType, 4.0f); // Skin Thump
        p.set(ParamId::shellTune, 0.0f);
        p.set(ParamId::shellTension, pct(56.0f));
        p.set(ParamId::strikePos, pct(24.0f));
        p.set(ParamId::shellDecay, t60(310.0f));
        p.set(ParamId::shellDamp, pct(58.0f));
        p.set(ParamId::shellSpread, pct(28.0f));
        p.set(ParamId::shellLevel, pct(64.0f));
        p.set(ParamId::clickAmt, pct(42.0f));
        p.set(ParamId::clickTone, 2400.0f);
        p.set(ParamId::wireLevel, pct(16.0f));
        p.set(ParamId::disperserAmt, pct(14.0f));
        p.set(ParamId::drive, pct(28.0f));
        p.set(ParamId::driveModel, 1.0f); // Tube
        p.set(ParamId::scoopAmt, pct(-16.0f));
        p.set(ParamId::roomAmt, pct(24.0f));
        p.set(ParamId::chokeMode, 1.0f); // Poly 4
        p.set(ParamId::keyTrack, 1.0f);  // Chromatic
        break;

    case Archetype::perc:
        name = "Init Hyperpop Perc";
        p.set(ParamId::bodyHz, 295.0f);
        p.set(ParamId::bodyWave, 2.0f); // Tri-Punch
        p.set(ParamId::pitchDrop, 24.0f);
        p.set(ParamId::pitchCurve, pct(78.0f));
        p.set(ParamId::pitchTime, dropTime(9.0f, 78.0f));
        p.set(ParamId::bodyDecay, t60(85.0f));
        p.set(ParamId::bodyFm, pct(34.0f));
        p.set(ParamId::bodyFmRatio, 3.1f);
        p.set(ParamId::bodyLevel, pct(78.0f));
        p.set(ParamId::shellModel, 4.0f); // Hollow Pipe
        p.set(ParamId::malletType, 5.0f); // Laser Snap
        p.set(ParamId::shellTune, 9.0f);
        p.set(ParamId::shellTension, pct(74.0f));
        p.set(ParamId::strikePos, pct(52.0f));
        p.set(ParamId::shellDecay, t60(140.0f));
        p.set(ParamId::shellDamp, pct(28.0f));
        p.set(ParamId::shellSpread, pct(66.0f));
        p.set(ParamId::shellLevel, pct(88.0f));
        p.set(ParamId::wireLevel, pct(24.0f));
        p.set(ParamId::clickAmt, pct(78.0f));
        p.set(ParamId::disperserAmt, pct(64.0f));
        p.set(ParamId::disperserHz, 540.0f);
        p.set(ParamId::drive, pct(46.0f));
        p.set(ParamId::driveModel, 3.0f); // Fold
        p.set(ParamId::scoopAmt, pct(28.0f));
        p.set(ParamId::roomAmt, pct(22.0f));
        p.set(ParamId::chokeMode, 1.0f); // Poly 4
        p.set(ParamId::keyTrack, 1.0f);  // Chromatic
        break;
    }

    return {name, p};
}

Params mutateParams(const Params& base, std::mt19937& rng) {
    std::vector<ParamId> marked;
    std::vector<hba::core::MutateSlot> slots;
    for (const ParamSpec& s : kParams) {
        if (s.mutate <= 0.0f)
            continue;
        const bool continuous = s.kind == ParamKind::continuous;
        marked.push_back(s.id);
        slots.push_back({toNormalised(s, base.real(s.id)), s.mutate,
                         continuous ? 0 : static_cast<int>(std::lround(s.max - s.min)) + 1});
    }
    const auto drawn =
        hba::core::drawMutation(slots, hba::core::kMutateDefaultAmount, static_cast<std::uint32_t>(rng()));
    Params p = base;
    for (std::size_t k = 0; k < marked.size(); ++k)
        if (drawn[k] != slots[k].position)
            p.set(marked[k], fromNormalised(spec(marked[k]), drawn[k]));
    return p;
}

} // namespace sb
