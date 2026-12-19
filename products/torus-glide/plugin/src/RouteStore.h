// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The modulation matrix's routes and the macros' names as the session keeps them (hba::host::RouteStore), with
// Torus Glide's types and their text.
#pragma once

#include "tg/modulation.h"
#include "tg/preset.h"

#include <hba/host/route_store.h>

namespace tg {

struct RouteCodec {
    using Routes = tg::ModRoutes;
    using Names = tg::MacroNames;
    static constexpr auto defaultRoutes = &tg::defaultRoutes;
    static constexpr auto missingRoutes = &tg::defaultRoutes; // a session without routes plays the defaults
    static constexpr auto defaultNames = &tg::defaultMacroNames;
    static constexpr auto writeRoutes = &tg::serialiseRoutes;
    static constexpr auto readRoutes = &tg::parseRoutes;
    static constexpr auto writeNames = &tg::serialiseMacroNames;
    static constexpr auto readNames = &tg::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace tg
