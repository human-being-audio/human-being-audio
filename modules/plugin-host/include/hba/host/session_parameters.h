// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <hba/host/parameters.h>

namespace hba::host {

// An older session may omit a control. Recall its declared default even on an already edited instance.
inline void fillMissingParameters(juce::ValueTree& session, const auto& specs) {
    for (const auto& spec : specs) {
        const auto id = toJuce(spec.key);
        if (!session.getChildWithProperty("id", id).isValid())
            session.appendChild({"PARAM", {{"id", id}, {"value", spec.def}}}, nullptr);
    }
}

} // namespace hba::host
