// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "rc/modulation.h"
#include "rc/preset.h"

#include <hba/host/route_store.h>

namespace rc {

struct RouteCodec {
    using Routes = rc::ModRoutes;
    using Names = rc::MacroNames;
    static constexpr auto defaultRoutes = &rc::defaultRoutes;
    static constexpr auto missingRoutes = &rc::defaultRoutes;
    static constexpr auto defaultNames = &rc::defaultMacroNames;
    static constexpr auto writeRoutes = &rc::serialiseRoutes;
    static constexpr auto readRoutes = &rc::parseRoutes;
    static constexpr auto writeNames = &rc::serialiseMacroNames;
    static constexpr auto readNames = &rc::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace rc
