// SPDX-License-Identifier: GPL-3.0-or-later
// The editor's forecast of a phrase: exactly the blocks and cuts the Cutter plans for it, from the same planner
// (PhrasePlanner) with each block's settings read at its own start (BlockModulation.h), as ModulationRuntime answers
// the Cutter. Not real time (it plans a whole phrase), but it allocates nothing.
#pragma once

#include "engine/BlockModulation.h"
#include "engine/PhrasePlanner.h"

#include <lc/modulation.h>
#include <lc/modulators.h>
#include <lc/params.h>
#include <lc/telemetry.h>

#include <cstdint>

namespace livecut::engine {

struct ForecastInput {
    lc::Params params = lc::Params::defaults(); // as stored
    lc::ModRoutes routes = lc::defaultRoutes();
    lc::ModCurves curves = lc::defaultModCurves();
    lc::ModConfigs mods{};      // the modulators as they play now (Telemetry::mods, ModulationRuntime::mods())
    lc::ModSourceValues live{}; // every source as it stands (Telemetry::sources): the macros and the performer's
                                // ones reach each block; the block-timed accent reads them all
    std::int64_t bar = 0;       // the host bar the phrase starts on
    double startPpq = 0.0;      // that bar line on the host's timeline
    double bpm = 120.0;
    double beatsPerBar = 4.0;
    double startUnits = 0.0;     // where its first block starts (a phrase begun mid-bar)
    double freeSec = 0.0;        // the free clock at its first block (ModulationRuntime::phrase().freeSec)
    double sampleRate = 48000.0; // for the half-sample rule a block or phrase end is reached by
    PhraseCarry carry{};         // what it takes over from the phrase before (Cutter::phraseCarry())
};

// The phrase's report as the Cutter will plan it: every block (planned = 0) and cut. Started, reversed and aligned
// flags are the engine's to set as it plays. `next`, if given, receives what the phrase after it takes over.
lc::PhraseReport forecastPhrase(const ForecastInput&, PhraseCarry* next = nullptr);

} // namespace livecut::engine
