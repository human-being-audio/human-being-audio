// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/BlockModulation.h"

#include <algorithm>

namespace livecut::engine {

lc::BlockPoint blockPoint(const PhraseOrigin& origin, double startUnits) noexcept HBA_NONBLOCKING {
    const auto unitsPerBar = static_cast<double>(std::max(origin.unitsPerBar, 1));
    const auto beatsPerUnit = origin.beatsPerBar / unitsPerBar;
    const auto since = std::max(0.0, startUnits - origin.startUnits);
    lc::BlockPoint point;
    point.clock.hostPpq = origin.startPpq + startUnits * beatsPerUnit;
    point.clock.phrasePpq = since * beatsPerUnit;
    point.clock.phraseSec = origin.bpm > 0.0 ? point.clock.phrasePpq * 60.0 / origin.bpm : 0.0;
    point.clock.freeSec = origin.freeSec + point.clock.phraseSec;
    point.clock.phraseBar = origin.bar;
    const auto span = static_cast<double>(origin.bars) * unitsPerBar - origin.startUnits;
    point.phraseShare = origin.bars > 0 && span > 0.0 ? std::clamp(since / span, 0.0, 1.0) : 0.0;
    point.seed = origin.seed;
    return point;
}

MotionOrigins motionOrigins(const lc::ModConfigs& mods, std::int64_t phraseBar) noexcept HBA_NONBLOCKING {
    MotionOrigins origins;
    origins.phraseBar = phraseBar;
    for (std::size_t i = 0; i < mods.size(); ++i)
        origins.lanes[i] = mods[i].origin;
    return origins;
}

lc::Params blockParamsAt(const BlockSources& in, const lc::BlockPoint& point) noexcept HBA_NONBLOCKING {
    // The modulators as they play at this point: their own settings (phase, depth, speed...) moved by the sources at
    // the block's start, so a route from Phrase, Random or the other modulator into one reads the same here as in
    // the forecast, whatever the processing block size.
    const auto sources = [&](lc::ModConfigs mods) noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < mods.size(); ++i) {
            const auto mode = hba::dsp::resolveLaneMode(mods, static_cast<int>(i));
            if (mode == lc::ModMode::freeRun ||
                (mode == lc::ModMode::freeRetrig && point.clock.phraseBar == in.origins.phraseBar))
                mods[i].origin = in.origins.lanes[i];
        }
        return lc::blockSources(mods, in.curves, point, in.live);
    };
    const auto first = sources(lc::modConfigs(in.params));
    return lc::blockParams(in.params, in.routes, sources(lc::liveModConfigs(in.params, in.routes, first)));
}

Cutter::CutSideSettings blockSettingsAt(const BlockSources& in, const lc::BlockPoint& point) noexcept HBA_NONBLOCKING {
    return cutSide(settingsFrom(blockParamsAt(in, point)));
}

lc::Params blockTimedParams(const lc::Params& params, const lc::ModRoutes& routes, const lc::ModSourceValues& now,
                            std::array<float, lc::kModSlotCount>* sends) noexcept HBA_NONBLOCKING {
    std::array<float, lc::kModSlotCount> scratch{};
    const auto sums = lc::modSums(routes, now, sends != nullptr ? *sends : scratch);
    return lc::applySums(params, sums, hba::core::ModTiming::block);
}

} // namespace livecut::engine
