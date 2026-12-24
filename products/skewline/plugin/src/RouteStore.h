// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sk/modulation.h"
#include "sk/preset.h"

#include <hba/host/route_store.h>

namespace sk {

struct RouteCodec {
    using Routes = sk::ModRoutes;
    using Names = sk::MacroNames;
    static constexpr auto defaultRoutes = &sk::defaultRoutes;
    static constexpr auto missingRoutes = &sk::defaultRoutes;
    static constexpr auto defaultNames = &sk::defaultMacroNames;
    static constexpr auto writeRoutes = &sk::serialiseRoutes;
    static constexpr auto readRoutes = &sk::parseRoutes;
    static constexpr auto writeNames = &sk::serialiseMacroNames;
    static constexpr auto readNames = &sk::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace sk
