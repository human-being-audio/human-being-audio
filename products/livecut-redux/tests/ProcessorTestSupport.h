// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"
#include <catch2/catch_test_macros.hpp>

// A fresh instance opens on the First Response preset (limiter, a sixteenth grid).
// Tests that hold the engine to exact input start from the parameter layout's defaults.
inline void useLayoutDefaults(LivecutAudioProcessor& processor) {
    for (auto* parameter : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            ranged->setValueNotifyingHost(ranged->getDefaultValue());
}

// Classic tests exercise the original, variable-length cut procedures with the output chain engaged.
inline void useClassicSurface(LivecutAudioProcessor& processor) {
    const auto index = processor.presets.indexOf("Cut Breaks");
    REQUIRE(index >= 0);
    processor.presets.load(index);
}
