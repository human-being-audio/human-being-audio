// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LinkProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new lg::LinkProcessor(); }
