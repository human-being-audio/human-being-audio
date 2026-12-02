// SPDX-License-Identifier: GPL-3.0-or-later
// The deck's pages, shared between deck.cpp (the phrase, the procedures, Motion and the deck itself) and
// effects.cpp (each cut's shape, its effects and the output).
#pragma once

#include "panels.h"
#include "phrase.h"

#include <hba/kit/graph.h>
#include <hba/kit/page.h>

#include <functional>
#include <memory>
#include <string>

namespace lc::ui {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::kRightW;
using hba::kit::kRightX;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

inline std::string name(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }
inline std::string valueText(Context& ctx, ParamId id) { return ctx.model.format(id, ctx.model.get(id)); }

// Sets one parameter as one undo step (a token, a button).
inline void setOnce(Context& ctx, ParamId id, float value) {
    if (ctx.model.get(id) == value)
        return;
    ctx.settle(id);
    ctx.model.begin(id);
    ctx.model.set(id, value);
    ctx.model.end(id);
}

// The effect pages.
std::unique_ptr<Page> shapePage(Context& ctx);
std::unique_ptr<Page> glitchPage(Context& ctx);
std::unique_ptr<Page> impactPage(Context& ctx, int tab);
std::unique_ptr<Page> texturePage(Context& ctx, int tab);
std::unique_ptr<Page> resonancePage(Context& ctx, int tab);
std::unique_ptr<Page> outputPage(Context& ctx);

} // namespace lc::ui
