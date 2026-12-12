// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "so/image.h"

#include <juce_core/juce_core.h>

namespace so {
ImageResult loadImage(const juce::File& file);
} // namespace so
