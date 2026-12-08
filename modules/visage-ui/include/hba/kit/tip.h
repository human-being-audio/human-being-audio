// SPDX-License-Identifier: GPL-3.0-or-later
// The hover text: once the pointer has rested on a control for Context::kTipDelay, its one-sentence description
// (ParamInfo::description) in a small plate beside it. It takes no clicks, never covers the control (whose value
// stays in view), and stays inside the editor; a press, a wheel turn or a key hides it (Context::hideTip).
#pragma once

#include "context.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hba::kit {

struct TipLayout {
    visage::Bounds box;   // the plate, in window pixels
    visage::Bounds owner; // the control it describes
    int param = -1;       // the parameter it describes
    std::vector<std::string> lines;
};

// Where the tip shows in a `width` × `height` window, or nothing when no tip is due. `dpi` is the display's scale,
// the one the plate's text is drawn at.
std::optional<TipLayout> placeTip(const Context& context, float width, float height, float dpi);
// A plate of `text` beside `owner` (window pixels) as the tip places one: below, above, right or left, whichever
// first fits whole without covering it.
TipLayout placePlate(const Context& context, visage::Bounds owner, std::string_view text, float width, float height,
                     float dpi);
void drawPlate(visage::Canvas& canvas, const Context& context, const TipLayout& plate, float alpha = 1.0f);

// The overlay Shell::finish places over everything.
std::unique_ptr<Panel> makeTipOverlay(Context& context);

} // namespace hba::kit
