// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The modulation matrix's routes and the macros' names as the session keeps them (hba::host::RouteStore), with
// Drive Braid's types and their text.
#pragma once

#include "xd/modulation.h"
#include "xd/preset.h"

#include <hba/host/route_store.h>

namespace xd {

struct RouteCodec {
    using Routes = xd::ModRoutes;
    using Names = xd::MacroNames;
    static constexpr auto defaultRoutes = &xd::defaultRoutes;
    static constexpr auto missingRoutes = &xd::defaultRoutes; // a session without routes plays the defaults
    static constexpr auto defaultNames = &xd::defaultMacroNames;
    static constexpr auto writeRoutes = &xd::serialiseRoutes;
    static constexpr auto readRoutes = &xd::parseRoutes;
    static constexpr auto writeNames = &xd::serialiseMacroNames;
    static constexpr auto readNames = &xd::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace xd
