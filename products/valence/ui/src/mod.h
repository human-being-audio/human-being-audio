// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Modulation gestures come from the studio kit (hba/kit/mod.h); Valence adds which page edits a source.
#pragma once

#include "kit_model.h"
#include "panels.h"

#include <hba/kit/mod.h>

namespace vl::ui {

using hba::kit::carryCancel;
using hba::kit::carryDrop;
using hba::kit::carryMove;
using hba::kit::carryStart;
using hba::kit::makeModOverlay;
using hba::kit::percent;
using hba::kit::showControlMenu;
using hba::kit::showMacroMenu;
using hba::kit::SourceStrip;

template <hba::kit::ParamEnum E> void showControlMenu(Context& ctx, visage::Frame& anchor, E id, visage::Point at) {
    hba::kit::showControlMenu(ctx, anchor, static_cast<int>(id), at);
}

} // namespace vl::ui
