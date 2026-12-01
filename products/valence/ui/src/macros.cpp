// SPDX-License-Identifier: AGPL-3.0-or-later
// The bottom line is the studio kit's macro bar; Valence supplies what its voice line says.
#include "panels.h"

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
               context.model.get(ParamId::playMode) * 7.0f + context.model.get(ParamId::quality) * 3.0f;
    };
    status.text = [&context] {
        const auto& tel = context.model.visuals();
        static constexpr const char* kNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        const auto choice = [&context](ParamId id) {
            const auto& s = spec(id);
            const auto idx = static_cast<std::size_t>(std::clamp(static_cast<int>(std::lround(context.model.get(id))),
                                                                 0, static_cast<int>(s.choices.size()) - 1));
            return std::string(s.choices[idx]);
        };
        std::string line;
        if (tel.activeNote >= 0)
            line = std::string(kNames[tel.activeNote % 12]) + std::to_string(tel.activeNote / 12 - 1) + "     ";
        line += choice(ParamId::playMode) + "     " + std::to_string(std::max(0, tel.activeVoices)) + " / 16     " +
                choice(ParamId::quality) + " OS";
        return line;
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

} // namespace vl::ui
