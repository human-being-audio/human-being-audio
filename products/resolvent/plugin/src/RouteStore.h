// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "cn/modulation.h"
#include "cn/preset.h"

#include <hba/host/route_store.h>

namespace cn {

struct RouteCodec {
    using Routes = cn::ModRoutes;
    using Names = cn::MacroNames;
    static constexpr auto defaultRoutes = &cn::defaultRoutes;
    static constexpr auto missingRoutes = &cn::defaultRoutes;
    static constexpr auto defaultNames = &cn::defaultMacroNames;
    static constexpr auto writeRoutes = &cn::serialiseRoutes;
    static constexpr auto readRoutes = &cn::parseRoutes;
    static constexpr auto writeNames = &cn::serialiseMacroNames;
    static constexpr auto readNames = &cn::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace cn
