// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The kit's shared pieces filled by Remanence: macro bar (MIDI note + voicing summary), library with
// audio-measured fingerprints in Oxide Gold-Ochre, and top bar with Remanence's twin-reel mark.
#include "mark.h"
#include "panels.h"
#include "rm/ui/editor.h"

#include <visage/widgets.h>

#include <hba/core/note_name.h>
#include <hba/kit/macros.h>

#include <cmath>
#include <cstdint>

namespace rm::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals().engine;
        const int rq = context.model.renderQuality ? context.model.renderQuality() : -1;
        return static_cast<float>(v.note) * 31.0f + (v.noteHeld ? 0.5f : 0.0f) +
               context.model.get(ParamId::glide) * 0.11f + context.model.get(ParamId::quality) * 0.23f +
               static_cast<float>(rq) * 0.37f;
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
        [](float t) { return hba::kit::oklchArgb(kHue - 22.0f + 36.0f * t, 0.58f + 0.26f * t, 0.14f); });
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    auto config = context.topBar("sendust", std::move(showAbout));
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

} // namespace rm::ui
