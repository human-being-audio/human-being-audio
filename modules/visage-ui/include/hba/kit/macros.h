// SPDX-License-Identifier: GPL-3.0-or-later
// The macro bar: eight assignable macros and one line of what the voice is doing. A macro is a host
// parameter whose only job is to move whatever it is routed to. Drag its number onto any control to
// give it a target; drag the rest of the cell to set it; right-click for its routes, rename, zero.
#pragma once

#include "context.h"

#include <functional>
#include <memory>
#include <string>

namespace hba::kit {

// The line at the bar's right end: the held note and the voicing (kit::voicingSummary). With
// Context::openVoicing set it is a button for the page that holds the voicing, in every product.
struct MacroBarStatus {
    std::function<std::string()> text;
    std::function<float()> key; // changes whenever that line would
};

std::unique_ptr<Panel> makeMacroBar(Context& context, MacroBarStatus status = {});

} // namespace hba::kit
