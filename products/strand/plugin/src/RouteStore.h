// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sn/modulation.h"
#include "sn/preset.h"

#include <hba/host/route_store.h>

namespace sn {

struct RouteCodec {
    using Routes = sn::ModRoutes;
    using Names = sn::MacroNames;
    static constexpr auto defaultRoutes = &sn::defaultRoutes;
    static constexpr auto missingRoutes = &sn::defaultRoutes;
    static constexpr auto defaultNames = &sn::defaultMacroNames;
    static constexpr auto writeRoutes = &sn::serialiseRoutes;
    static constexpr auto readRoutes = &sn::parseRoutes;
    static constexpr auto writeNames = &sn::serialiseMacroNames;
    static constexpr auto readNames = &sn::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace sn
