// SPDX-License-Identifier: AGPL-3.0-or-later
#include "RouteStore.h"

#include "tg/preset.h"

namespace tg {

namespace {
const juce::Identifier kRoutesProp{"modMatrix"};
const juce::Identifier kMacroNamesProp{"macroNames"};
} // namespace

RouteStore::RouteStore(juce::AudioProcessorValueTreeState& state) : state_(state) {
    setRoutes(defaultRoutes());
    setMacroNames(defaultMacroNames());
}

void RouteStore::setRoutes(const ModRoutes& routes) {
    mailbox_.set(routes);
    state_.state.setProperty(kRoutesProp, juce::String(serialiseRoutes(routes)), nullptr);
    revision_.fetch_add(1, std::memory_order_release);
}

MacroNames RouteStore::macroNames() const {
    const juce::ScopedLock sl(namesLock_);
    return names_;
}

void RouteStore::setMacroNames(const MacroNames& names) {
    {
        const juce::ScopedLock sl(namesLock_);
        names_ = names;
    }
    state_.state.setProperty(kMacroNamesProp, juce::String(serialiseMacroNames(names)), nullptr);
    revision_.fetch_add(1, std::memory_order_release);
}

void RouteStore::reloadFromState() {
    mailbox_.set(state_.state.hasProperty(kRoutesProp)
                     ? parseRoutes(state_.state.getProperty(kRoutesProp).toString().toStdString())
                     : defaultRoutes());
    MacroNames parsed = defaultMacroNames();
    if (state_.state.hasProperty(kMacroNamesProp))
        if (const auto names = parseMacroNames(state_.state.getProperty(kMacroNamesProp).toString().toStdString()))
            parsed = *names;
    {
        const juce::ScopedLock sl(namesLock_);
        names_ = parsed;
    }
    revision_.fetch_add(1, std::memory_order_release);
}

} // namespace tg
