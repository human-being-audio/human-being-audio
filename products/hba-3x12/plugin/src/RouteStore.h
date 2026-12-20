// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "hx/modulation.h"
#include "hx/preset.h"

#include <hba/host/route_store.h>

namespace hx {

struct RouteCodec {
    using Routes = hx::ModRoutes;
    using Names = hx::MacroNames;
    static constexpr auto defaultRoutes = &hx::defaultRoutes;
    static constexpr auto missingRoutes = &hx::defaultRoutes;
    static constexpr auto defaultNames = &hx::defaultMacroNames;
    static constexpr auto writeRoutes = &hx::serialiseRoutes;
    static constexpr auto readRoutes = &hx::parseRoutes;
    static constexpr auto writeNames = &hx::serialiseMacroNames;
    static constexpr auto readNames = &hx::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace hx
