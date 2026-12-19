// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The stage's hit picture (hit_view.cpp): the next hit as set, measured, under the lines dt/kick.h draws.
#pragma once

#include "panels.h"

#include "dt/hit.h"

#include <functional>
#include <memory>

namespace dt::ui {

// `focus` says which layer is lit: the core, the impact, or the whole hit.
std::unique_ptr<Panel> makeHitView(Context& context, std::function<HitPicture::Layer()> focus);

} // namespace dt::ui
