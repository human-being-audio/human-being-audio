// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The pages' own pictures that are not plots (pictures.cpp).
#pragma once

#include "theme.h"

#include <visage/ui.h>

#include <memory>

namespace cl::ui {

std::unique_ptr<visage::Frame> makePhrasePicture(Context& ctx); // the Fill page: the phrase as it will play
std::unique_ptr<visage::Frame> makeLaneTimeline(Context& ctx);  // the Lanes page: one lane in exact time
std::unique_ptr<visage::Frame> makePlayPad(Context& ctx);       // the Play page: the PLAY pad
std::unique_ptr<visage::Frame> makeKitKeys(Context& ctx);       // the Output page: the kit's notes on a keyboard

// Everything resolveBar reads (the played values, the edited scene's pattern, the kit map, the tempo), folded into one
// number: a picture that resolves bars redraws when it changes.
float grooveKey(const Context& ctx);

} // namespace cl::ui
