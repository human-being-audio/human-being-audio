// SPDX-License-Identifier: GPL-3.0-or-later
#include "RouteStore.h"

#include <lc/preset.h>

namespace livecut {

namespace {
const juce::Identifier kRoutesProp{"modMatrix"};
const juce::Identifier kMacroNamesProp{"macroNames"};
} // namespace

RouteStore::RouteStore(juce::AudioProcessorValueTreeState& state) : state_(state) {
    setRoutes(lc::defaultRoutes());
    setMacroNames(lc::defaultMacroNames());
}

void RouteStore::setRoutes(const lc::ModRoutes& routes) {
    mailbox_.set(routes);
    state_.state.setProperty(kRoutesProp, juce::String(lc::serialiseRoutes(routes)), nullptr);
    revision_.fetch_add(1, std::memory_order_release);
}

lc::MacroNames RouteStore::macroNames() const {
    const juce::ScopedLock sl(namesLock_);
    return names_;
}

void RouteStore::setMacroNames(const lc::MacroNames& names) {
    {
        const juce::ScopedLock sl(namesLock_);
        names_ = names;
    }
    state_.state.setProperty(kMacroNamesProp, juce::String::fromUTF8(lc::serialiseMacroNames(names).c_str()), nullptr);
    revision_.fetch_add(1, std::memory_order_release);
}

void RouteStore::reloadFromState() {
    mailbox_.set(state_.state.hasProperty(kRoutesProp)
                     ? lc::parseRoutes(state_.state.getProperty(kRoutesProp).toString().toStdString())
                     : lc::ModRoutes{});
    lc::MacroNames parsed = lc::defaultMacroNames();
    if (state_.state.hasProperty(kMacroNamesProp))
        if (const auto names = lc::parseMacroNames(state_.state.getProperty(kMacroNamesProp).toString().toStdString()))
            parsed = *names;
    {
        const juce::ScopedLock sl(namesLock_);
        names_ = parsed;
    }
    revision_.fetch_add(1, std::memory_order_release);
}

} // namespace livecut
