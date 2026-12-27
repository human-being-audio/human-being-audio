// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "wk/modulation.h"
#include "wk/preset.h"

#include <hba/host/route_store.h>

namespace wk {

struct RouteCodec {
    using Routes = wk::ModRoutes;
    using Names = wk::MacroNames;
    static constexpr auto defaultRoutes = &wk::defaultRoutes;
    static constexpr auto missingRoutes = &wk::defaultRoutes;
    static constexpr auto defaultNames = &wk::defaultMacroNames;
    static constexpr auto writeRoutes = &wk::serialiseRoutes;
    static constexpr auto readRoutes = &wk::parseRoutes;
    static constexpr auto writeNames = &wk::serialiseMacroNames;
    static constexpr auto readNames = &wk::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace wk
