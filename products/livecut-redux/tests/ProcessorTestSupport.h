// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"

// A fresh instance plays the Cut Breaks preset (Sub Anchor, Limiter, a sixteenth grid).
// Tests that hold the engine to exact input start from the parameter layout's defaults.
inline void useLayoutDefaults(LivecutAudioProcessor& processor) {
    for (auto* parameter : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            ranged->setValueNotifyingHost(ranged->getDefaultValue());
}

// Play: Always, the way 2.1's Classic surface played (the default; a preset may say otherwise).
inline void useClassicSurface(LivecutAudioProcessor& processor) {
    auto* play = processor.getParameterState().getParameter("play");
    play->setValueNotifyingHost(play->convertTo0to1(static_cast<float>(lc::Play::always)));
}
