// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ss/modulation.h"
#include "ss/preset.h"

#include <hba/host/route_store.h>

namespace ss {

struct RouteCodec {
    using Routes = ss::ModRoutes;
    using Names = ss::MacroNames;
    static constexpr auto defaultRoutes = &ss::defaultRoutes;
    static constexpr auto missingRoutes = &ss::defaultRoutes;
    static constexpr auto defaultNames = &ss::defaultMacroNames;
    static constexpr auto writeRoutes = &ss::serialiseRoutes;
    static constexpr auto readRoutes = &ss::parseRoutes;
    static constexpr auto writeNames = &ss::serialiseMacroNames;
    static constexpr auto readNames = &ss::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace ss
