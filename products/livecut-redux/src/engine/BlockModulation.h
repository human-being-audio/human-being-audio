// SPDX-License-Identifier: GPL-3.0-or-later
// Block-time modulation, as both its readers compute it: the ModulationRuntime that answers the Cutter as it plans
// each block (the engine) and forecastPhrase (the editor). A hit-timed destination is read once at the start of
// each block of cuts, with every source taken at that block's own place (lc::blockSources): the Motion modulators
// on the host's timeline and the phrase's clocks, the Phrase source at its share of the phrase, Random for its
// phrase, the macros and the performer's sources as they stand.
#pragma once

#include "engine/Cutter.h"
#include "engine/EngineSettings.h"
#include "hba/dsp/nonblocking.h"

#include <lc/modulation.h>
#include <lc/modulators.h>
#include <lc/params.h>

#include <array>
#include <cstdint>

namespace livecut::engine {

// Where a phrase starts, on each clock a block's sources read.
struct PhraseOrigin {
    std::int64_t bar = 0;    // the host bar it starts on
    double startPpq = 0.0;   // that bar line on the host's timeline, in quarter notes
    double startUnits = 0.0; // where its first block starts (after a mid-bar start), units into the phrase
    int bars = 0;            // its length; 0 while its length is being drawn
    int unitsPerBar = 8;
    double beatsPerBar = 4.0; // quarter notes a bar
    double bpm = 120.0;       // the tempo at its start: its clocks in seconds count at it
    double freeSec = 0.0;     // the free-running clock (Free mode) at its first block
    std::uint32_t seed = 1;   // the Seed parameter, which the Random source reads
};

// A block's start as its sources read it: its unswung place on the host's timeline (startPpq plus its units in
// quarter notes), the quarter notes and seconds since the phrase's first block, the free clock that far on, how
// far through the phrase it starts (0 on the first block) and the phrase's bar and seed.
lc::BlockPoint blockPoint(const PhraseOrigin&, double startUnits) noexcept HBA_NONBLOCKING;

struct MotionOrigins {
    std::array<hba::dsp::FreeLaneOrigin, lc::kModCount> lanes{};
    std::int64_t phraseBar = 0;
};

MotionOrigins motionOrigins(const lc::ModConfigs&, std::int64_t phraseBar) noexcept HBA_NONBLOCKING;

// The patch and the sources a block's settings are read from.
struct BlockSources {
    const lc::Params& params; // as stored
    const lc::ModRoutes& routes;
    const lc::ModCurves& curves;
    const lc::ModSourceValues& live; // the macros and the performer's sources as they stand
    MotionOrigins origins{};
};

// Every parameter a block plays: its hit-timed destinations moved by the routes at `point`.
lc::Params blockParamsAt(const BlockSources&, const lc::BlockPoint& point) noexcept HBA_NONBLOCKING;

Cutter::CutSideSettings blockSettingsAt(const BlockSources&, const lc::BlockPoint& point) noexcept HBA_NONBLOCKING;

// The parameters as a processing block plays them: its block-timed destinations moved by the routes for `now`
// (every source as it stands).
lc::Params blockTimedParams(const lc::Params&, const lc::ModRoutes&, const lc::ModSourceValues& now,
                            std::array<float, lc::kModSlotCount>* sends = nullptr) noexcept HBA_NONBLOCKING;

} // namespace livecut::engine
