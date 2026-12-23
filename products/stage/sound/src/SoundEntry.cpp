// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// On its own, so the stand-in DAW (tests/tools/stage_host.cpp) can hold both processors.
#include "SoundProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new st::SoundProcessor(); }
