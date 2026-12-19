// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The modulation matrix's routes and the macros' names as the session keeps them (hba::host::RouteStore), with
// Prism Vein's types and their text.
#pragma once

#include "pv/modulation.h"
#include "pv/preset.h"

#include <hba/host/route_store.h>

namespace pv {

struct RouteCodec {
    using Routes = pv::ModRoutes;
    using Names = pv::MacroNames;
    static constexpr auto defaultRoutes = &pv::defaultRoutes;
    static constexpr auto missingRoutes = &pv::defaultRoutes; // a session without routes plays the defaults
    static constexpr auto defaultNames = &pv::defaultMacroNames;
    static constexpr auto writeRoutes = &pv::serialiseRoutes;
    static constexpr auto readRoutes = &pv::parseRoutes;
    static constexpr auto writeNames = &pv::serialiseMacroNames;
    static constexpr auto readNames = &pv::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace pv
