// SPDX-License-Identifier: AGPL-3.0-or-later
// The kit's shared frame for Torus Glide: the macro bar's line, the library's prints and the top bar.
#include "panels.h"

#include "tg/ui/editor.h"

#include <visage/widgets.h>

#include <hba/core/note_name.h>
#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/top_bar.h>

#include <visage/graphics.h>

#include <cmath>
#include <cstdint>
#include <numbers>

namespace tg::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        return static_cast<float>(v.heldNoteCount > 0 ? v.heldNotes[0] : -1) * 31.0f +
               static_cast<float>(v.heldNoteCount) * 3.0f + (v.sounding ? 0.5f : 0.0f) +
               context.model.get(ParamId::quality) * 7.0f + context.model.get(ParamId::glideMs) * 0.11f;
    };
    status.text = [&context] {
        const auto& v = context.model.visuals();
        std::string line;
        if (v.heldNoteCount > 0)
            line = hba::core::midiNoteName(v.heldNotes[0], false) + "     ";
        return line + hba::kit::voicingSummary(context, voicing());
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 14.0f + 30.0f * t, 0.55f + 0.30f * t, 0.15f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "torus glide";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        const auto db = [](float peak) { return peak > 1.0e-6f ? 20.0f * std::log10(peak) : -96.0f; };
        const float gr = v.limiterGain > 1.0e-6f ? -20.0f * std::log10(std::min(1.0f, v.limiterGain)) : 0.0f;
        return hba::kit::TopBarConfig::Meter{db(v.peakL), db(v.peakR), gr};
    };
    // The mark (brand/build.py, brand/logo/torus-glide-mark-on-dark.svg): the Shepard-Risset climb. A faded ring is
    // the loop; inside it a spiral climbs outward through a turn and a quarter, a dot riding its outer end.
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        const float k = 20.0f * scale / 334.0f; // the mark's 334-unit square, 20 design px across
        const float stroke = 30.0f * k, rim = (167.0f - 15.0f) * k;
        const float inner = rim * 0.18f, outer = rim * 0.66f;
        constexpr float kTurns = 1.25f, kStart = std::numbers::pi_v<float> * 0.5f;
        const float w = static_cast<float>(kDefaultWidth) * scale, h = 56.0f * scale;
        canvas.setColor(context.theme.inkA(0.55f));
        canvas.ring(cx - rim - stroke * 0.5f, cy - rim - stroke * 0.5f, 2.0f * rim + stroke, stroke);
        visage::Path climb;
        constexpr int kSteps = 96;
        for (int i = 0; i <= kSteps; ++i) {
            const float t = static_cast<float>(i) / kSteps;
            const float r = inner + (outer - inner) * t;
            const float a = kStart - 2.0f * std::numbers::pi_v<float> * kTurns * t;
            const float x = cx + r * std::cos(a), y = cy - r * std::sin(a);
            if (i == 0)
                climb.moveTo(x, y);
            else
                climb.lineTo(x, y);
        }
        canvas.setColor(context.theme.ink);
        canvas.stroke(climb, 0.0f, 0.0f, w, h, stroke, visage::Path::Join::Round, visage::Path::EndCap::Round);
        const float end = kStart - 2.0f * std::numbers::pi_v<float> * kTurns;
        const float dot = stroke * 0.95f;
        canvas.circle(cx + outer * std::cos(end) - dot, cy - outer * std::sin(end) - dot, 2.0f * dot);
    };
    return config;
}

} // namespace tg::ui
