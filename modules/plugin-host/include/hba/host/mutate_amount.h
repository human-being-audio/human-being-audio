// SPDX-License-Identifier: GPL-3.0-or-later
// Where the Mutate amount is kept (hba/core/mutate.h): in the session, beside the editor's size, so it comes back with
// the set and is the same with the editor closed. Not a host parameter and not in Undo or A/B: it is how a press
// varies the sound, not the sound. Message thread only.
#pragma once

#include <hba/core/mutate.h>
#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <cmath>

namespace hba::host {

inline const juce::Identifier kMutateAmountProperty{"mutateAmount"};

inline float sessionMutateAmount(const juce::ValueTree& tree) {
    if (!tree.hasProperty(kMutateAmountProperty))
        return hba::core::kMutateDefaultAmount;
    const double amount = tree.getProperty(kMutateAmountProperty);
    return std::isfinite(amount) ? std::clamp(static_cast<float>(amount), 0.0f, 1.0f) : hba::core::kMutateDefaultAmount;
}

inline void setSessionMutateAmount(juce::ValueTree& tree, float amount) {
    tree.setProperty(kMutateAmountProperty,
                     std::isfinite(amount) ? std::clamp(amount, 0.0f, 1.0f) : hba::core::kMutateDefaultAmount, nullptr);
}

} // namespace hba::host
