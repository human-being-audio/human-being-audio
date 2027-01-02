// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "aps/modulation.h"
#include "aps/preset.h"

#include <hba/host/route_store.h>

namespace aps {

struct RouteCodec {
    using Routes = aps::ModRoutes;
    using Names = aps::MacroNames;
    static constexpr auto defaultRoutes = &aps::defaultRoutes;
    static constexpr auto missingRoutes = &aps::defaultRoutes;
    static constexpr auto defaultNames = &aps::defaultMacroNames;
    static constexpr auto writeRoutes = &aps::serialiseRoutes;
    static constexpr auto readRoutes = &aps::parseRoutes;
    static constexpr auto writeNames = &aps::serialiseMacroNames;
    static constexpr auto readNames = &aps::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace aps
