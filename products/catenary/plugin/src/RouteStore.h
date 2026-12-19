// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ct/modulation.h"
#include "ct/preset.h"

#include <hba/host/route_store.h>

namespace ct {

struct RouteCodec {
    using Routes = ct::ModRoutes;
    using Names = ct::MacroNames;
    static constexpr auto defaultRoutes = &ct::defaultRoutes;
    static constexpr auto missingRoutes = &ct::defaultRoutes;
    static constexpr auto defaultNames = &ct::defaultMacroNames;
    static constexpr auto writeRoutes = &ct::serialiseRoutes;
    static constexpr auto readRoutes = &ct::parseRoutes;
    static constexpr auto writeNames = &ct::serialiseMacroNames;
    static constexpr auto readNames = &ct::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace ct
