// SPDX-License-Identifier: AGPL-3.0-or-later
// Strike Body's part of the kit's shared pieces: the top bar's mark and meter, the macro bar's line, and the
// library.
#include "panels.h"

#include <visage/widgets.h>

#include <hba/core/note_name.h>
#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/kit/page.h>
#include <hba/ui/top_bar.h>

#include "sb/ui/editor.h"

#include <array>
#include <cmath>
#include <cstdio>

namespace sb::ui {

namespace {
constexpr std::array<const char*, 4> kArticulations{"Main", "Ghost", "Rim", "Roll"};
}

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        return static_cast<float>(v.triggerCount) * 3.0f + v.lastVelocity * 0.37f +
               static_cast<float>(v.lastArticulation) * 11.0f + context.model.get(ParamId::chokeMode) * 7.0f +
               context.model.get(ParamId::keyTrack) * 5.0f + context.model.get(ParamId::quality) * 13.0f;
    };
    // The last hit (its articulation and velocity), then the voicing summed up as every HBA instrument does it.
    status.text = [&context] {
        const auto& v = context.model.visuals();
        std::string line;
        if (v.triggerCount > 0) {
            char vel[16];
            std::snprintf(vel, sizeof vel, "%d", static_cast<int>(std::lround(v.lastVelocity * 127.0f)));
            line = std::string(kArticulations[static_cast<std::size_t>(std::clamp(v.lastArticulation, 0, 3))]) + " " +
                   vel + "     ";
        }
        return line + hba::kit::voicingSummary(context, voicing());
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    // Strike Body's light, from its deepest to its brightest as the bands rise.
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 10.0f + 20.0f * t, 0.55f + 0.3f * t, 0.15f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "strike body";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        const auto db = [](float peak) { return peak > 1.0e-6f ? 20.0f * std::log10(peak) : -100.0f; };
        return hba::kit::TopBarConfig::Meter{db(v.peakL), db(v.peakR), v.gainReductionDb};
    };
    // The mark, as brand/build.py draws it: the rim, the first nodal circle a step back, the strike between.
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        const float k = 20.0f * scale / 334.0f; // the mark's 334-unit square, 20 design px across
        const float stroke = 30.0f * k, rim = (167.0f - 15.0f) * k, nodal = rim * 0.45f;
        const float at = (rim + nodal) * 0.5f, dot = ((rim - nodal) / k - 30.0f) * 0.5f * k - 7.0f * k;
        canvas.setColor(context.theme.ink);
        canvas.ring(cx - rim - stroke * 0.5f, cy - rim - stroke * 0.5f, 2.0f * rim + stroke, stroke);
        canvas.setColor(context.theme.inkA(0.55f));
        canvas.ring(cx - nodal - stroke * 0.5f, cy - nodal - stroke * 0.5f, 2.0f * nodal + stroke, stroke);
        canvas.setColor(context.theme.ink);
        const float dx = at * 0.70710678f, dy = -at * 0.70710678f;
        canvas.circle(cx + dx - dot, cy + dy - dot, 2.0f * dot);
    };
    return config;
}

} // namespace sb::ui
