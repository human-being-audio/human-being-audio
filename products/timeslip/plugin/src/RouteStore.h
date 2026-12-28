// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tl/modulation.h"
#include "tl/preset.h"

#include <hba/host/route_store.h>

namespace tl {

struct RouteCodec {
    using Routes = tl::ModRoutes;
    using Names = tl::MacroNames;
    static constexpr auto defaultRoutes = &tl::defaultRoutes;
    static constexpr auto missingRoutes = &tl::defaultRoutes;
    static constexpr auto defaultNames = &tl::defaultMacroNames;
    static constexpr auto writeRoutes = &tl::serialiseRoutes;
    static constexpr auto readRoutes = &tl::parseRoutes;
    static constexpr auto writeNames = &tl::serialiseMacroNames;
    static constexpr auto readNames = &tl::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace tl
