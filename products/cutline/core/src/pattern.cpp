// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cl/pattern.h"

#include <hba/core/note_name.h>

#include <algorithm>

namespace cl {

std::string midiNoteLabel(int midiNote) { return hba::core::midiNoteName(std::clamp(midiNote, 0, 127)); }

} // namespace cl
