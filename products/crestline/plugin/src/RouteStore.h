// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "cr/modulation.h"
#include "cr/preset.h"

#include <hba/host/route_store.h>

namespace cr {

struct RouteCodec {
    using Routes = cr::ModRoutes;
    using Names = cr::MacroNames;
    static constexpr auto defaultRoutes = &cr::defaultRoutes;
    static constexpr auto missingRoutes = &cr::defaultRoutes;
    static constexpr auto defaultNames = &cr::defaultMacroNames;
    static constexpr auto writeRoutes = &cr::serialiseRoutes;
    static constexpr auto readRoutes = &cr::parseRoutes;
    static constexpr auto writeNames = &cr::serialiseMacroNames;
    static constexpr auto readNames = &cr::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace cr
