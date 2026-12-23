// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vn/modulation.h"
#include "vn/preset.h"

#include <hba/host/route_store.h>

namespace vn {

struct RouteCodec {
    using Routes = vn::ModRoutes;
    using Names = vn::MacroNames;
    static constexpr auto defaultRoutes = &vn::defaultRoutes;
    static constexpr auto missingRoutes = &vn::defaultRoutes;
    static constexpr auto defaultNames = &vn::defaultMacroNames;
    static constexpr auto writeRoutes = &vn::serialiseRoutes;
    static constexpr auto readRoutes = &vn::parseRoutes;
    static constexpr auto writeNames = &vn::serialiseMacroNames;
    static constexpr auto readNames = &vn::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace vn
