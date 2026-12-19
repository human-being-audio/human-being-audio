// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vr/modulation.h"
#include "vr/preset.h"

#include <hba/host/route_store.h>

namespace vr {

struct RouteCodec {
    using Routes = vr::ModRoutes;
    using Names = vr::MacroNames;
    static constexpr auto defaultRoutes = &vr::defaultRoutes;
    static constexpr auto missingRoutes = &vr::defaultRoutes;
    static constexpr auto defaultNames = &vr::defaultMacroNames;
    static constexpr auto writeRoutes = &vr::serialiseRoutes;
    static constexpr auto readRoutes = &vr::parseRoutes;
    static constexpr auto writeNames = &vr::serialiseMacroNames;
    static constexpr auto readNames = &vr::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace vr
