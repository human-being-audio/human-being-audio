// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/print_recipe.h"

#include <hba/core/note_name.h>

#include <cmath>

namespace ln {

namespace {
int barsOf(const Params& params) noexcept {
    const auto bars = std::clamp(params.choice(ParamId::printBars), 0, static_cast<int>(kPrintBarCounts.size()) - 1);
    return kPrintBarCounts[static_cast<std::size_t>(bars)];
}
} // namespace

PrintLength printLength(const PrintRecipe& recipe) noexcept {
    const double rate = std::isfinite(recipe.sampleRate) ? std::clamp(recipe.sampleRate, 22050.0, 96000.0) : 48000.0;
    const double bpm = std::isfinite(recipe.bpm) ? std::clamp(recipe.bpm, kMinBpm, kMaxBpm) : 172.0;
    const int bars = barsOf(recipe.params);
    const double seconds = static_cast<double>(bars) * 4.0 * (60.0 / bpm);
    return {rate, bpm, bars, std::clamp(static_cast<int>(std::lround(seconds * rate)), 4096, kMaxPrintSamples)};
}

std::string printLabel(int generation, int root, const Params& params) {
    return "GEN " + std::to_string(generation) + " \xc2\xb7 " + hba::core::midiNoteName(root, false) + " \xc2\xb7 " +
           std::to_string(barsOf(params)) + "b";
}

bool printsAlike(const PrintRecipe& a, const PrintRecipe& b, PrintKind kind) noexcept {
    return a.sampleRate == b.sampleRate && a.bpm == b.bpm && a.root == b.root && a.curves == b.curves &&
           heldParams(a.params, kind) == heldParams(b.params, kind) &&
           printedRoutes(a.routes) == printedRoutes(b.routes);
}

} // namespace ln
