// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ported from Livecut, Copyright 2003-2004 Remy Muller, which implements
// BBCutProc11 from Nick Collins' BBCut library for SuperCollider.

#include "engine/CutProcedures.h"
#include "engine/RealtimeAssert.h"
#include "engine/CutShaping.h"

#include <lc/telemetry.h>

#include <array>
#include <cassert>
#include <cmath>

namespace livecut::engine
{

namespace {
constexpr std::array cutsPerUnit{1, 2, 3, 4, 6, 8};
constexpr std::array stutterWeights{0.4, 0.3, 0.1, 0.1, 0.05, 0.05};
// Straight keeps the even speeds at their original weights.
constexpr std::array straightCutsPerUnit{1, 2, 4, 8};
constexpr std::array straightWeights{0.4, 0.3, 0.1, 0.05};
} // namespace

void CutProc11::chooseBlock(Random& random, const CutParameters& params, const BlockContext& context,
                            CutList& cuts) noexcept HBA_NONBLOCKING {
    const auto unitsLeft = static_cast<int> (std::lround (context.phraseUnits - context.unitsDone));
    LC_ASSERT(unitsLeft >= 1);
    cuts.clear();

    const auto inStutterArea = unitsLeft < params.stutterArea * context.unitsPerBar;

    if (inStutterArea && random.chance (params.stutterChance))
    {
        // Roll out the rest of the phrase in cuts of 1/n units. Livecut's
        // weighted choice of n replaces BBCut's fixed stutter speed.
        const auto perUnit = params.straight ? straightCutsPerUnit[random.weighted(straightWeights)]
                                             : cutsPerUnit[random.weighted(stutterWeights)];

        Cut cut;
        cut.units = 1.0 / perUnit;
        cut.gate = params.fillDutyCycle;
        cuts.assign (static_cast<std::size_t> (unitsLeft * perUnit), cut);
        sweep (cuts, random, params);
        cuts.kind = lc::BlockKind::stutter;
        return;
    }

    // An odd number of units, 2x + 1 <= subdivision / 2 + 1.
    auto unitsInCut = 2 * random.integer (0, context.unitsPerBar / 4) + 1;

    while (unitsInCut > unitsLeft)
        unitsInCut -= 2;

    auto plays = random.integer (params.minRepeats, params.maxRepeats) + 1;

    while (plays > 1 && plays * unitsInCut > unitsLeft)
        --plays;

    for (int i = 0; i < plays; ++i)
    {
        Cut cut;
        cut.units = unitsInCut;
        cut.gate = params.dutyCycle;
        cut.amp = static_cast<float> (random.uniform (params.minAmp, params.maxAmp));
        cuts.push_back (cut);
    }
    cuts.kind = plays > 1 ? lc::BlockKind::repeat : lc::BlockKind::plain;
}

} // namespace livecut::engine
