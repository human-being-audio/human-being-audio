// SPDX-License-Identifier: AGPL-3.0-or-later
// The bottom line is the studio kit's macro bar; Valence supplies what its voice line says.
#include "panels.h"

#include <hba/core/note_name.h>
#include <hba/kit/macros.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace vl::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& tel = context.model.visuals();
        return static_cast<float>(tel.activeNote) * 31.0f + static_cast<float>(tel.activeVoices) +
               context.model.get(ParamId::playMode) * 7.0f + context.model.get(ParamId::quality) * 3.0f +
               context.model.get(ParamId::glide) * 11.0f + context.model.get(ParamId::bendRange) * 5.0f +
               context.model.get(ParamId::refPitch) * 0.1f +
               (context.model.mpe && context.model.mpe() ? 13.0f : 0.0f) +
               (context.model.tuning.available()
                    ? static_cast<float>(std::hash<std::string>{}(context.model.tuning.label()) & 0xFFFFu) * 0.01f
                    : 0.0f);
    };
    status.text = [&context] {
        const auto& tel = context.model.visuals();
        // The held note, then the voicing summed up as every HBA instrument does it.
        std::string line;
        if (tel.activeNote >= 0)
            line = hba::core::midiNoteName(tel.activeNote) + "     ";
        return line + hba::kit::voicingSummary(context, voicing());
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

} // namespace vl::ui
