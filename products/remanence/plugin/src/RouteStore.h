// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "rm/modulation.h"
#include "rm/preset.h"

#include <hba/host/route_store.h>

namespace rm {

struct RouteCodec {
    using Routes = rm::ModRoutes;
    using Names = rm::MacroNames;
    static constexpr auto defaultRoutes = &rm::defaultRoutes;
    static constexpr auto missingRoutes = &rm::defaultRoutes;
    static constexpr auto defaultNames = &rm::defaultMacroNames;
    static constexpr auto writeRoutes = &rm::serialiseRoutes;
    static constexpr auto readRoutes = &rm::parseRoutes;
    static constexpr auto writeNames = &rm::serialiseMacroNames;
    static constexpr auto readNames = &rm::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace rm
