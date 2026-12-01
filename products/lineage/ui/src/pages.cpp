// SPDX-License-Identifier: AGPL-3.0-or-later
// Lineage 2.0 shared studio kit top bar, macro bar, and preset library wiring.
#include "panels.h"

#include "ln/ui/editor.h"

#include <visage/widgets.h>

#include <hba/core/note_name.h>
#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/kit/page.h>
#include <hba/ui/top_bar.h>

#include <cmath>
#include <cstdint>

namespace ln::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        return static_cast<float>(v.note) * 31.0f + (v.gate ? 0.5f : 0.0f) +
               context.model.get(ParamId::playMode) * 7.0f + context.model.get(ParamId::quality) * 3.0f +
               context.model.get(ParamId::glide) * 0.11f + context.model.get(ParamId::bendRange) * 5.0f +
               context.model.get(ParamId::octave) * 13.0f;
    };
    status.text = [&context] {
        const auto& v = context.model.visuals();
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
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 12.0f + 26.0f * t, 0.55f + 0.30f * t, 0.15f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "lineage";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{v.peakDbLeft, v.peakDbRight, -v.gainReductionDb};
    };
    // Vector 3-strata mark matching brand/logo/lineage-mark-on-dark.svg (3 stacked geological wave crests)
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        const float k = 20.0f * scale / 334.0f;
        const float ox = cx - 167.0f * k;
        const float oy = cy - 167.0f * k;
        const float w = static_cast<float>(kDefaultWidth) * scale;
        const float h = 56.0f * scale;
        const auto cubicAt = [](float p0, float p1, float p2, float p3, float t) {
            const float u = 1.0f - t;
            return u * u * u * p0 + 3.0f * u * u * t * p1 + 3.0f * u * t * t * p2 + t * t * t * p3;
        };
        const auto wave = [&](float baseY, float alpha, unsigned col) {
            visage::Path p;
            const float peakY = baseY - 58.0f;
            p.moveTo(ox + 42.0f * k, oy + baseY * k);
            constexpr int kSteps = 12;
            for (int i = 1; i <= kSteps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kSteps);
                p.lineTo(ox + cubicAt(42.0f, 98.0f, 114.0f, 167.0f, t) * k,
                         oy + cubicAt(baseY, baseY, peakY, peakY, t) * k);
            }
            for (int i = 1; i <= kSteps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kSteps);
                p.lineTo(ox + cubicAt(167.0f, 220.0f, 236.0f, 292.0f, t) * k,
                         oy + cubicAt(peakY, peakY, baseY, baseY, t) * k);
            }
            canvas.setColor(hba::ui::colour::withAlpha(col, alpha));
            canvas.stroke(p, 0.0f, 0.0f, w, h, 30.0f * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
        };
        wave(232.0f, 0.95f, context.theme.accent);
        wave(167.0f, 0.85f, context.theme.ink);
        wave(102.0f, 0.55f, context.theme.ink);
        canvas.setColor(context.theme.accentA(0.95f));
        const float r = 14.0f * k;
        canvas.circle(ox + 167.0f * k - r, oy + 109.0f * k - r, 2.0f * r);
    };
    return config;
}

} // namespace ln::ui
