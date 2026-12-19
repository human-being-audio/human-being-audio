// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vt/modulation.h"
#include "vt/preset.h"

#include <hba/host/route_store.h>

namespace vt {

struct RouteCodec {
    using Routes = vt::ModRoutes;
    using Names = vt::MacroNames;
    static constexpr auto defaultRoutes = &vt::defaultRoutes;
    static constexpr auto missingRoutes = &vt::defaultRoutes;
    static constexpr auto defaultNames = &vt::defaultMacroNames;
    static constexpr auto writeRoutes = &vt::serialiseRoutes;
    static constexpr auto readRoutes = &vt::parseRoutes;
    static constexpr auto writeNames = &vt::serialiseMacroNames;
    static constexpr auto readNames = &vt::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace vt
