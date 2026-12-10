// SPDX-License-Identifier: GPL-3.0-or-later
// For tests: Mutate (hba::kit::Model::mutate) pressed again and again on a plug-in's model, as a player would, each
// variation measured as it plays and undone. The test every instrument with a Mutate runs.
#pragma once

#include <hba/kit/model.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace hba::host {

struct MutateTake {
    int made = 0;          // presses that made a variation
    int refused = 0;       // presses the level limit refused outright
    int overLimit = 0;     // variations that played louder than kMutateMaxRiseDb or fell more than kMutateMaxFallDb
    int silent = 0;        // variations below kMutateSilentDb RMS
    int unmarkedMoved = 0; // values the product's table does not mark (and `alsoMoves` does not name) that moved
    int notOneStep = 0;    // presses that one undo did not take back to exactly where they began
    int choicesMoved = 0;  // marked choices and switches that moved
    int continuousMoved = 0;
    float loudestRiseDb = -200.0f; // the most any variation rose, in RMS, sample peak or loudest 100 ms
    float deepestFallDb = 0.0f;    // the most any variation fell, in RMS
};

// Quieter than this in RMS is silence, whatever the sound it came from.
inline constexpr float kMutateSilentDb = -80.0f;

// Every parameter's value, by index, as the model reads it.
inline std::vector<float> modelValues(const hba::kit::Model& model) {
    std::vector<float> v(static_cast<std::size_t>(model.paramCount()));
    for (int p = 0; p < model.paramCount(); ++p)
        v[static_cast<std::size_t>(p)] = model.get(p);
    return v;
}

// Whether two sets of values are the same to float precision (a value's trip through the host's 0..1 and back).
inline bool sameValues(const hba::kit::Model& model, std::span<const float> a, std::span<const float> b) {
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto& info = model.param(static_cast<int>(i));
        if (std::abs(a[i] - b[i]) > 1.0e-5f * std::max(1.0f, info.max - info.min))
            return false;
    }
    return true;
}

// Presses Mutate `presses` times at `amount` (seeds 1..presses), each from the sound as it is now: measures the
// variation with `levelNow` (the product's own render of what it now plays), checks nothing unmarked moved, undoes
// it and checks every value is back. `alsoMoves`: parameters the product itself sets after a variation (Strike
// Body's alignment).
inline MutateTake probeMutate(hba::kit::Model& model, int presses, float amount,
                              const std::function<hba::core::Level()>& levelNow, std::span<const int> alsoMoves = {}) {
    MutateTake take;
    const int count = model.paramCount();
    const auto same = [&](float a, float b, int p) {
        const auto& info = model.param(p);
        return std::abs(a - b) <= 1.0e-5f * std::max(1.0f, info.max - info.min);
    };
    const float kept = model.mutateAmount();
    model.setMutateAmount(amount);
    const std::vector<float> start = modelValues(model);
    const hba::core::Level before = levelNow();
    for (int press = 1; press <= presses; ++press) {
        if (!model.mutate(static_cast<std::uint32_t>(press))) {
            ++take.refused;
            continue;
        }
        ++take.made;
        const std::vector<float> now = modelValues(model);
        for (int p = 0; p < count; ++p) {
            const auto i = static_cast<std::size_t>(p);
            if (same(now[i], start[i], p))
                continue;
            if (model.param(p).mutate > 0.0f)
                ++(model.param(p).kind == hba::kit::Kind::continuous ? take.continuousMoved : take.choicesMoved);
            else if (std::find(alsoMoves.begin(), alsoMoves.end(), p) == alsoMoves.end())
                ++take.unmarkedMoved;
        }
        const hba::core::Level after = levelNow();
        const float rise =
            std::max({after.rmsDb - before.rmsDb, after.peakDb - before.peakDb, after.loudestDb - before.loudestDb});
        take.loudestRiseDb = std::max(take.loudestRiseDb, rise);
        take.deepestFallDb = std::min(take.deepestFallDb, after.rmsDb - before.rmsDb);
        if (!hba::core::withinLevel(before, after))
            ++take.overLimit;
        if (after.rmsDb < kMutateSilentDb)
            ++take.silent;
        model.undo();
        if (!sameValues(model, modelValues(model), start))
            ++take.notOneStep;
    }
    model.setMutateAmount(kept);
    return take;
}

} // namespace hba::host
