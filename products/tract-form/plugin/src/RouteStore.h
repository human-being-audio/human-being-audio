// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tf/modulation.h"
#include "tf/preset.h"

#include <hba/host/route_store.h>

namespace tf {

struct RouteCodec {
    using Routes = tf::ModRoutes;
    using Names = tf::MacroNames;
    static constexpr auto defaultRoutes = &tf::defaultRoutes;
    static constexpr auto missingRoutes = &tf::defaultRoutes;
    static constexpr auto defaultNames = &tf::defaultMacroNames;
    static constexpr auto writeRoutes = &tf::serialiseRoutes;
    static constexpr auto readRoutes = &tf::parseRoutes;
    static constexpr auto writeNames = &tf::serialiseMacroNames;
    static constexpr auto readNames = &tf::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace tf
