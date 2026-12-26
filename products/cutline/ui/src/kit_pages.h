// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The Kit station's pages (kit_pages.cpp): one for each lane's voice, its hit drawn as it sounds, and one for the bus
// every lane on Main plays through.
#pragma once

#include "theme.h"

#include <hba/kit/page.h>

#include <memory>
#include <string>

namespace cl::ui {

std::unique_ptr<hba::kit::PageOf<Context>> makeVoicePage(Context& ctx, int lane);
std::unique_ptr<hba::kit::PageOf<Context>> makeBusPage(Context& ctx);

// What the Kit station shows under its name: the voice in focus and its engine, or the bus's filter.
std::string kitStationValue(const Context& ctx);

} // namespace cl::ui
