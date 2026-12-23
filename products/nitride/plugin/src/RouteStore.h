// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "hl/modulation.h"
#include "hl/preset.h"

#include <hba/host/route_store.h>

namespace hl {

struct RouteCodec {
    using Routes = hl::ModRoutes;
    using Names = hl::MacroNames;
    static constexpr auto defaultRoutes = &hl::defaultRoutes;
    static constexpr auto missingRoutes = &hl::defaultRoutes;
    static constexpr auto defaultNames = &hl::defaultMacroNames;
    static constexpr auto writeRoutes = &hl::serialiseRoutes;
    static constexpr auto readRoutes = &hl::parseRoutes;
    static constexpr auto writeNames = &hl::serialiseMacroNames;
    static constexpr auto readNames = &hl::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace hl
