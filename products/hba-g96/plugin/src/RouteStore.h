// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ts/modulation.h"
#include "ts/preset.h"

#include <hba/host/route_store.h>

namespace ts {

struct RouteCodec {
    using Routes = ts::ModRoutes;
    using Names = ts::MacroNames;
    static constexpr auto defaultRoutes = &ts::defaultRoutes;
    static constexpr auto missingRoutes = &ts::defaultRoutes;
    static constexpr auto defaultNames = &ts::defaultMacroNames;
    static constexpr auto writeRoutes = &ts::serialiseRoutes;
    static constexpr auto readRoutes = &ts::parseRoutes;
    static constexpr auto writeNames = &ts::serialiseMacroNames;
    static constexpr auto readNames = &ts::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace ts
