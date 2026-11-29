// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"

// A fresh instance plays the Cut Breaks preset (Sub Anchor, Limiter and a pad position).
// Tests that hold the engine to exact input start from the parameter layout's defaults.
inline void useLayoutDefaults(LivecutAudioProcessor& processor) {
    for (auto* parameter : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            ranged->setValueNotifyingHost(ranged->getDefaultValue());
}

inline void useClassicSurface (LivecutAudioProcessor& processor)
{
    processor.getParameterState ().getParameter (livecut::ids::surface)->setValueNotifyingHost (1.0f);
}
