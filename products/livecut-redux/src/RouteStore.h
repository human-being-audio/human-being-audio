// SPDX-License-Identifier: GPL-3.0-or-later
// The modulation matrix's routes and the macros' names as the session keeps them (hba::host::RouteStore), with
// Livecut Redux's types and their text.
#pragma once

#include <lc/modulation.h>
#include <lc/preset.h>

#include <hba/host/route_store.h>

namespace livecut {

struct RouteCodec {
    using Routes = lc::ModRoutes;
    using Names = lc::MacroNames;
    static constexpr auto defaultRoutes = &lc::defaultRoutes;
    static lc::ModRoutes missingRoutes() noexcept { return {}; } // a session without routes plays none
    static constexpr auto defaultNames = &lc::defaultMacroNames;
    static constexpr auto writeRoutes = &lc::serialiseRoutes;
    static constexpr auto readRoutes = &lc::parseRoutes;
    static constexpr auto writeNames = &lc::serialiseMacroNames;
    static constexpr auto readNames = &lc::parseMacroNames;
};

using RouteStore = hba::host::RouteStore<RouteCodec>;

} // namespace livecut
