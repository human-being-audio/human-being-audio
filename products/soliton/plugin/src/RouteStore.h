// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "so/modulation.h"
#include "so/preset.h"

#include <hba/host/route_store.h>

namespace so {

struct RouteCodec {
    using Routes = so::ModRoutes;
    using Names = so::MacroNames;
    static constexpr auto defaultRoutes = &so::defaultRoutes;
    static constexpr auto missingRoutes = &so::defaultRoutes;
    static constexpr auto defaultNames = &so::defaultMacroNames;
    static constexpr auto writeRoutes = &so::serialiseRoutes;
    static constexpr auto readRoutes = &so::parseRoutes;
    static constexpr auto writeNames = &so::serialiseMacroNames;
    static constexpr auto readNames = &so::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace so
