// SPDX-License-Identifier: GPL-3.0-or-later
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

// The Cut station's tabs: its mode, the phrase where the mode has one to set, and the feel.
void cutTabs(Page& p, Context& ctx, bool phrase = true);

std::unique_ptr<Page> samplerPage(Context& ctx);
std::unique_ptr<Page> tapeCutPage(Context& ctx);
std::unique_ptr<Page> slicePage(Context& ctx, int tab);
std::unique_ptr<Page> impactPage(Context& ctx, int tab);
std::unique_ptr<Page> glitchPage(Context& ctx, int tab);
std::unique_ptr<Page> resonancePage(Context& ctx, int tab);
std::unique_ptr<Page> outputPage(Context& ctx);

} // namespace lc::ui
