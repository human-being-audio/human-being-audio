// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Matrix.h"

#include "bn/preset.h"

#include <algorithm>

namespace bn {

namespace {
const juce::Identifier kRoutesProp{"modMatrix"};
const juce::Identifier kMacroNamesProp{"macroNames"};
const juce::Identifier kLutCurveProp{"lutCurve"};
} // namespace

Matrix::Matrix(juce::AudioProcessorValueTreeState& state) : state_(state) { reloadFromState(); }

void Matrix::setRoutes(const ModRoutes& routes) {
    mailbox_.set(routes);
    state_.state.setProperty(kRoutesProp, juce::String(serialiseRoutes(routes)), nullptr);
    revision_.fetch_add(1, std::memory_order_release);
}

void Matrix::setLutCurve(const MapCurve& curve) {
    lutMailbox_.set(curve);
    state_.state.setProperty(kLutCurveProp, juce::String(serialiseLutCurve(curve)), nullptr);
    lutRevision_.fetch_add(1, std::memory_order_release);
}

MacroNames Matrix::macroNames() const {
    const juce::ScopedLock sl(namesLock_);
    return names_;
}

void Matrix::setMacroNames(const MacroNames& names) {
    {
        const juce::ScopedLock sl(namesLock_);
        names_ = names;
    }
    juce::StringArray lines;
    for (const auto& name : names)
        lines.add(juce::String(name).removeCharacters("\r\n"));
    state_.state.setProperty(kMacroNamesProp, lines.joinIntoString("\n"), nullptr);
    revision_.fetch_add(1, std::memory_order_release);
}

void Matrix::reloadFromState() {
    mailbox_.set(state_.state.hasProperty(kRoutesProp)
                     ? parseRoutes(state_.state.getProperty(kRoutesProp).toString().toStdString())
                     : defaultRoutes());
    lutMailbox_.set(state_.state.hasProperty(kLutCurveProp)
                        ? parseLutCurve(state_.state.getProperty(kLutCurveProp).toString().toStdString())
                        : defaultLutCurve());
    MacroNames parsed = defaultMacroNames();
    if (state_.state.hasProperty(kMacroNamesProp)) {
        const auto lines = juce::StringArray::fromLines(state_.state.getProperty(kMacroNamesProp).toString());
        for (int k = 0; k < std::min(lines.size(), kMacroCount); ++k)
            parsed[static_cast<std::size_t>(k)] = lines[k].toStdString();
    }
    {
        const juce::ScopedLock sl(namesLock_);
        names_ = std::move(parsed);
    }
    revision_.fetch_add(1, std::memory_order_release);
    lutRevision_.fetch_add(1, std::memory_order_release);
}

} // namespace bn
