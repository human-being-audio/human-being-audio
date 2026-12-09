// SPDX-License-Identifier: AGPL-3.0-or-later
// The kit's shared frame for Prism Vein: the macro bar's line, the library's prints and the top bar.
#include "mark.h"
#include "panels.h"

#include "pv/ui/editor.h"

#include <visage/widgets.h>

#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/top_bar.h>

#include <visage/graphics.h>

#include <cmath>
#include <cstdint>

namespace pv::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        const int slot = choiceOf(context, ParamId::chord);
        const Chord shown = v.voiceCount > 0 ? v.chord : context.model.chords()[static_cast<std::size_t>(slot)];
        return static_cast<float>(shown.mask) * 0.37f + static_cast<float>(shown.root) * 7.0f +
               static_cast<float>(v.slot) * 13.0f + static_cast<float>(slot) * 23.0f + (v.midiChord ? 0.5f : 0.0f) +
               context.model.get(ParamId::quality) * 3.0f + context.model.get(ParamId::glideMs) * 0.11f +
               context.model.get(ParamId::octave) * 17.0f;
    };
    // The chord playing, then the voicing.
    status.text = [&context] {
        const auto& v = context.model.visuals();
        const Chord shown = v.voiceCount > 0
                                ? v.chord
                                : context.model.chords()[static_cast<std::size_t>(choiceOf(context, ParamId::chord))];
        return chordName(shown) + "     " + hba::kit::voicingSummary(context, voicing());
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 40.0f + 80.0f * t, 0.55f + 0.30f * t, 0.15f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "prism vein";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    // The output's sample peaks after the ceiling (the last thing before the host), and the ceiling's reduction.
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        const auto db = [](float peak) { return peak > 1.0e-6f ? 20.0f * std::log10(peak) : -96.0f; };
        return hba::kit::TopBarConfig::Meter{db(v.peakL), db(v.peakR), v.gainReductionDb};
    };
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        drawMark(canvas, cx, cy, scale, context.theme.ink, static_cast<float>(kDefaultWidth) * scale, 56.0f * scale);
    };
    return config;
}

} // namespace pv::ui
