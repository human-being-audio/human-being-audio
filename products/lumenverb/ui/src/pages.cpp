// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The kit's shared pieces filled by Lumenverb: the macro bar (last MIDI note + glide summary), the library's
// audio-measured fingerprints in Lumenverb's cobalt-teal spectrum, and the top bar with Lumenverb's mark.
#include "ap/ui/editor.h"
#include "mark.h"
#include "panels.h"

#include <visage/widgets.h>

#include <hba/core/note_name.h>
#include <hba/kit/macros.h>

#include <cmath>
#include <cstdint>

namespace ap::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals().engine;
        return static_cast<float>(v.note) * 31.0f + (v.noteHeld ? 0.5f : 0.0f) +
               context.model.get(ParamId::glide) * 0.11f;
    };
    status.text = [&context] {
        const auto& v = context.model.visuals().engine;
        std::string line;
        if (v.note >= 0)
            line = hba::core::midiNoteName(v.note, false) + "     ";
        return line + hba::kit::voicingSummary(context, voicing());
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    return context.library(
        [](float t) { return hba::kit::oklchArgb(kHue - 24.0f + 36.0f * t, 0.56f + 0.28f * t, 0.15f); });
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    auto config = context.topBar("lumenverb", std::move(showAbout));
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{v.peakDbLeft, v.peakDbRight, v.gainReductionDb};
    };
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        drawMark(canvas, cx, cy, scale, context.theme.ink, context.theme.inkA(0.55f),
                 static_cast<float>(kDefaultWidth) * scale, 56.0f * scale);
    };
    return config;
}

} // namespace ap::ui
