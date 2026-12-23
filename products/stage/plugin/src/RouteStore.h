// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The modulation matrix's routes and the macros' names as the session keeps them (hba::host::RouteStore), with
// Stage's types and their text.
#pragma once

#include "st/modulation.h"
#include "st/preset.h"

#include <hba/host/route_store.h>

namespace st {

struct RouteCodec {
    using Routes = st::ModRoutes;
    using Names = st::MacroNames;
    static constexpr auto defaultRoutes = &st::defaultRoutes;
    static constexpr auto missingRoutes = &st::defaultRoutes; // a session without routes plays the defaults
    static constexpr auto defaultNames = &st::defaultMacroNames;
    static constexpr auto writeRoutes = &st::serialiseRoutes;
    static constexpr auto readRoutes = &st::parseRoutes;
    static constexpr auto writeNames = &st::serialiseMacroNames;
    static constexpr auto readNames = &st::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace st
