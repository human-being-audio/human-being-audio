// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/print_recipe.h"

#include <hba/core/note_name.h>

namespace ln {

std::string printLabel(int generation, int root, const Params& params) {
    const auto bars = std::clamp(params.choice(ParamId::printBars), 0, static_cast<int>(kPrintBarCounts.size()) - 1);
    return "GEN " + std::to_string(generation) + " \xc2\xb7 " + hba::core::midiNoteName(root, false) + " \xc2\xb7 " +
           std::to_string(kPrintBarCounts[static_cast<std::size_t>(bars)]) + "b";
}

bool printsAlike(const PrintRecipe& a, const PrintRecipe& b, PrintKind kind) noexcept {
    return a.sampleRate == b.sampleRate && a.bpm == b.bpm && a.root == b.root && a.curves == b.curves &&
           heldParams(a.params, kind) == heldParams(b.params, kind) && printedRoutes(a.routes) == printedRoutes(b.routes);
}

} // namespace ln
