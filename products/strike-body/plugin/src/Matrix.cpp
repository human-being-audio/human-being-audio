// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Matrix.h"

#include <hba/host/parameters.h>
#include "sb/preset.h"

namespace sb {

namespace {
const juce::Identifier kRoutesProp{"modMatrix"};
const juce::Identifier kMacroNamesProp{"macroNames"};
} // namespace

Matrix::Matrix(juce::AudioProcessorValueTreeState& state) : state_(state) {}

void Matrix::setRoutes(const ModRoutes& routes) {
    mailbox_.set(routes);
    state_.state.setProperty(kRoutesProp, hba::host::toJuce(serialiseRoutes(routes)), nullptr);
}

MacroNames Matrix::macroNames() const {
    if (!state_.state.hasProperty(kMacroNamesProp))
        return defaultMacroNames();
    MacroNames names{};
    const auto lines = juce::StringArray::fromLines(state_.state.getProperty(kMacroNamesProp).toString());
    for (int k = 0; k < std::min(lines.size(), kMacroCount); ++k)
        names[static_cast<std::size_t>(k)] = lines[k].toStdString();
    return names;
}

void Matrix::setMacroNames(const MacroNames& names) {
    juce::StringArray lines;
    for (const auto& name : names)
        lines.add(hba::host::toJuce(name).removeCharacters("\r\n"));
    state_.state.setProperty(kMacroNamesProp, lines.joinIntoString("\n"), nullptr);
}

void Matrix::reloadFromState() {
    mailbox_.set(state_.state.hasProperty(kRoutesProp)
                     ? parseRoutes(state_.state.getProperty(kRoutesProp).toString().toStdString())
                     : defaultRoutes());
}

} // namespace sb
