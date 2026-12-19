// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "co/modulation.h"
#include "co/preset.h"

#include <hba/host/route_store.h>

namespace co {

struct RouteCodec {
    using Routes = co::ModRoutes;
    using Names = co::MacroNames;
    static constexpr auto defaultRoutes = &co::defaultRoutes;
    static constexpr auto missingRoutes = &co::defaultRoutes;
    static constexpr auto defaultNames = &co::defaultMacroNames;
    static constexpr auto writeRoutes = &co::serialiseRoutes;
    static constexpr auto readRoutes = &co::parseRoutes;
    static constexpr auto writeNames = &co::serialiseMacroNames;
    static constexpr auto readNames = &co::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace co
