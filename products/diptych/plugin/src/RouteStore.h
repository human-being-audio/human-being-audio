// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The modulation matrix's routes and the macros' names as the session keeps them (hba::host::RouteStore), with
// Diptych's types and their text.
#pragma once

#include "dp/modulation.h"
#include "dp/preset.h"

#include <hba/host/route_store.h>

namespace dp {

struct RouteCodec {
    using Routes = dp::ModRoutes;
    using Names = dp::MacroNames;
    static constexpr auto defaultRoutes = &dp::defaultRoutes;
    static constexpr auto missingRoutes = &dp::defaultRoutes; // a session without routes plays the defaults
    static constexpr auto defaultNames = &dp::defaultMacroNames;
    static constexpr auto writeRoutes = &dp::serialiseRoutes;
    static constexpr auto readRoutes = &dp::parseRoutes;
    static constexpr auto writeNames = &dp::serialiseMacroNames;
    static constexpr auto readNames = &dp::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace dp
