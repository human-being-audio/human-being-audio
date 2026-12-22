// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ap/modulation.h"
#include "ap/preset.h"

#include <hba/host/route_store.h>

namespace ap {

struct RouteCodec {
    using Routes = ap::ModRoutes;
    using Names = ap::MacroNames;
    static constexpr auto defaultRoutes = &ap::defaultRoutes;
    static constexpr auto missingRoutes = &ap::defaultRoutes;
    static constexpr auto defaultNames = &ap::defaultMacroNames;
    static constexpr auto writeRoutes = &ap::serialiseRoutes;
    static constexpr auto readRoutes = &ap::parseRoutes;
    static constexpr auto writeNames = &ap::serialiseMacroNames;
    static constexpr auto readNames = &ap::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace ap
