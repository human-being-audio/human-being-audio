// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/print_recipe.h"

namespace ln {

bool printsAlike(const PrintRecipe& a, const PrintRecipe& b, PrintKind kind) noexcept {
    return a.sampleRate == b.sampleRate && a.bpm == b.bpm && a.root == b.root && a.curves == b.curves &&
           heldParams(a.params, kind) == heldParams(b.params, kind) && printedRoutes(a.routes) == printedRoutes(b.routes);
}

} // namespace ln
