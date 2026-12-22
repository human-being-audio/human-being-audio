// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The modulation matrix's routes and the macros' names as the session keeps them (hba::host::RouteStore), with
// Kick Stencil's types, text and session property keys.
#pragma once

#include "dt/modulation.h"
#include "dt/preset.h"

#include <hba/host/route_store.h>

namespace dt {

struct RouteCodec {
    using Routes = dt::ModRoutes;
    using Names = dt::MacroNames;
    static Routes defaultRoutes() { return dt::defaultRoutes(); }
    static Routes missingRoutes() { return dt::defaultRoutes(); }
    static constexpr auto defaultNames = &dt::defaultMacroNames;
    static constexpr auto writeRoutes = &dt::serializeRoutes;
    static constexpr auto readRoutes = &dt::parseRoutes;
    static constexpr auto writeNames = &dt::serializeMacroNames;
    static constexpr auto readNames = &dt::parseMacroNames;
    static constexpr const char* routesProperty = "KickStencilRoutesJson";
    static constexpr const char* namesProperty = "KickStencilMacroNamesJson";
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace dt
