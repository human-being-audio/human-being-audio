// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "kd/model.h"
#include "network.h"

namespace kd::net {

// Two estimates share a hidden layer. The first predicts the same instrument.
// The second estimates the same performance conditional on the instrument.
struct Variety {
    Values prior, mean, scale;
    Linear input, hidden, output;

    explicit Variety(Values& v)
        : prior(take(v, 32)), mean(take(v, 26)), scale(take(v, 26)), input(v, 26, 32), hidden(v, 32, 16),
          output(v, 16, 2) {}
    float repeat(const Analysis&, const Analysis&, float) const;
    float similarity(const Analysis& pin, const Analysis& other, float overall, std::size_t rank) const;
};
} // namespace kd::net
