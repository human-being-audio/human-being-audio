// SPDX-License-Identifier: AGPL-3.0-or-later
// The kit's shared pieces as Pole Field fills them: the macro bar (the note MIDI last played and the voicing), the
// library's fingerprints in Pole Field's light, and the top bar with the mark drawn as brand/build.py draws it.
#include "mark.h"
#include "panels.h"
#include "pf/ui/editor.h"

#include <visage/widgets.h>

#include <hba/core/note_name.h>
#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/top_bar.h>

#include <cmath>
#include <cstdint>

namespace pf::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals().engine;
        return static_cast<float>(v.note) * 31.0f + (v.noteHeld ? 0.5f : 0.0f) +
               context.model.get(ParamId::quality) * 3.0f + context.model.get(ParamId::glide) * 0.11f;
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
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 14.0f + 28.0f * t, 0.55f + 0.30f * t, 0.15f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "pole field";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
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

} // namespace pf::ui
