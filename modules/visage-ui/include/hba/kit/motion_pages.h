// SPDX-License-Identifier: GPL-3.0-or-later
// What the Motion pages of a deck share beside the parts in motion.h: the tabs that lead between them in a narrow
// window, and the matrix page whole.
#pragma once

#include "page.h"
#include "studio_context.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace hba::kit {

// A narrow window's way between the modulators and the matrix, whose sources are on a leaf of their own there.
template <class ModelT, class F> void addMotionTabs(StudioContext<ModelT, F>& ctx, Page& page) {
    std::vector<std::string> names;
    for (int m = 1; m <= ctx.matrixTab; ++m)
        names.push_back("MOD " + std::to_string(m));
    names.push_back("MATRIX");
    page.setNarrowTabs(
        std::move(names), [&ctx] { return ctx.motionTab; }, [&ctx](int tab) { ctx.setMotion(tab); }, "Motion");
}

// The routes, with `motion`, the amount that scales every modulator, beside them. `addTabs` gives the page the
// product's own tabs before anything else, so the keyboard comes to them first.
std::unique_ptr<Page> makeMatrixPage(Context& context, int motion, const std::function<void(Page&)>& addTabs);

} // namespace hba::kit
