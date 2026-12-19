// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The modulation matrix's routes and the macros' names as the session keeps them (hba::host::RouteStore), with
// Pole Field's types and their text.
#pragma once

#include "pf/modulation.h"
#include "pf/preset.h"

#include <hba/host/route_store.h>

namespace pf {

struct RouteCodec {
    using Routes = pf::ModRoutes;
    using Names = pf::MacroNames;
    static constexpr auto defaultRoutes = &pf::defaultRoutes;
    static constexpr auto missingRoutes = &pf::defaultRoutes; // a session without routes plays the defaults
    static constexpr auto defaultNames = &pf::defaultMacroNames;
    static constexpr auto writeRoutes = &pf::serialiseRoutes;
    static constexpr auto readRoutes = &pf::parseRoutes;
    static constexpr auto writeNames = &pf::serialiseMacroNames;
    static constexpr auto readNames = &pf::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace pf
