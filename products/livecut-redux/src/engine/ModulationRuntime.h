// SPDX-License-Identifier: GPL-3.0-or-later
// Livecut Redux's modulation as it plays, JUCE-free. It belongs
// to the audio thread (handing it the patch lock-free is the processor's job) and allocates nothing.
//
// Per processing block (beginBlock): every source as it stands (the macros from the parameters, the wheel,
// pressure and slide as the caller set them, the Motion modulators at the block's start on the host's timeline and
// the phrase's clocks, Phrase and Random for the current phrase), the modulators as they play
// (lc::liveModConfigs), the block-timed destinations moved (settings() for apply()), and each route's send.
// Per block of cuts (at(), the Cutter's BlockSettingsSource): the hit-timed destinations at the block's own start,
// exactly as forecastPhrase reads them.
#pragma once

#include "engine/BlockModulation.h"
#include "engine/Cutter.h"
#include "engine/EngineSettings.h"
#include "engine/Forecast.h"
#include "hba/dsp/nonblocking.h"

#include <lc/modulation.h>
#include <lc/modulators.h>
#include <lc/params.h>
#include <lc/telemetry.h>

#include <array>
#include <cstdint>

namespace livecut::engine {

class ModulationRuntime final : public Cutter::BlockSettingsSource {
  public:
    void prepare(double sampleRate) noexcept;

    // The patch, as stored (the macros among the parameters).
    void setParams(const lc::Params&) noexcept HBA_NONBLOCKING;
    void setRoutes(const lc::ModRoutes&) noexcept HBA_NONBLOCKING;
    void setCurves(const lc::ModCurves&) noexcept HBA_NONBLOCKING;
    // The performer's sources: the mod wheel and channel pressure 0..1, slide (CC74) -1..1. Held as floats, as the
    // telemetry carries them, so a forecast from the telemetry reads exactly what the engine did.
    void setPerformance(double wheel, double pressure, double slide) noexcept HBA_NONBLOCKING;

    // Where the host is at a processing block's first sample.
    struct Host {
        double ppq = 0.0;  // quarter notes on the host's timeline
        Position position; // the bar and the quarter notes into it, as the Cutter is given them
        Timing timing;
        std::int64_t frame = 0; // the render frame of the block's first sample (the free clock counts these)
    };
    // Before each processing block renders. `cutter` says where its phrase stands.
    void beginBlock(const Host&, const Cutter&) noexcept HBA_NONBLOCKING;
    // The settings this processing block plays (apply() them to the Cutter): its block-timed destinations moved.
    // The cut side comes from at(), block by block.
    const Settings& settings() const noexcept HBA_NONBLOCKING { return blockSettings; }

    // The Cutter's BlockSettingsSource: the cut side at a block's start.
    Cutter::CutSideSettings at(const Cutter::BlockPlanPoint&) noexcept HBA_NONBLOCKING override;

    // As played.
    const lc::ModSourceValues& sources() const noexcept HBA_NONBLOCKING { return now; }
    const std::array<float, lc::kModSlotCount>& sends() const noexcept HBA_NONBLOCKING { return routeSends; }
    const lc::ModConfigs& mods() const noexcept HBA_NONBLOCKING { return liveMods; }
    // Every parameter as played: a block-timed one as this processing block plays it, a hit-timed one as the last
    // planned block of cuts took it.
    lc::Params played() const noexcept HBA_NONBLOCKING;
    // The current phrase on the modulators' clocks (startPpq for its report, freeSec for a forecast of it).
    const PhraseOrigin& phrase() const noexcept HBA_NONBLOCKING { return origin; }
    bool hasPhrase() const noexcept HBA_NONBLOCKING { return havePhrase; }
    // The clocks at this processing block's start.
    const lc::PhraseClock& clock() const noexcept HBA_NONBLOCKING { return clockNow; }
    const lc::Params& params() const noexcept HBA_NONBLOCKING { return patch; }
    const lc::ModRoutes& routes() const noexcept HBA_NONBLOCKING { return matrix; }
    const lc::ModCurves& curves() const noexcept HBA_NONBLOCKING { return shapes; }

    // What forecastPhrase needs to draw the phrase `report` describes (or, with `bar` and `startUnits` moved on,
    // the next one), with what it took over from the phrase before.
    ForecastInput forecastInput(const lc::PhraseReport& report, const PhraseCarry& carry) const noexcept;

  private:
    double sampleRate = 48000.0;
    lc::Params patch = lc::Params::defaults();
    lc::ModRoutes matrix = lc::defaultRoutes();
    lc::ModCurves shapes = lc::defaultModCurves();
    double wheel = 0.0, pressure = 0.0, slide = 0.0;

    Host host;
    std::int64_t hostBar = 0; // the host's bar at the block's start, counted as the Cutter counts it
    double hostBarPpq = 0.0;  // that bar's line on the host's timeline
    lc::ModSourceValues now{};
    lc::ModConfigs liveMods = lc::modConfigs(lc::Params::defaults());
    hba::core::ModPlayback<lc::Motion> modPlayback{};
    lc::PhraseClock clockNow;
    std::array<float, lc::kModSlotCount> routeSends{};
    lc::Params blockTimed = lc::Params::defaults();
    lc::Params lastHit = lc::Params::defaults();
    Settings blockSettings;
    PhraseOrigin origin;
    bool havePhrase = false;
};

} // namespace livecut::engine
