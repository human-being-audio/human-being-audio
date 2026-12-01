// SPDX-License-Identifier: AGPL-3.0-or-later
// Datum's part of the kit's shared pieces: the top bar's mark and meter, the macro bar's line, and the library.
#include "panels.h"

#include <visage/widgets.h>

#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/kit/page.h>
#include <hba/ui/top_bar.h>

#include <array>
#include <cmath>
#include <cstdio>

namespace dt::ui {

namespace {
constexpr std::array<const char*, kKitSlots> kSlotNames{"A Main", "B Ghost", "C Double", "D Sub"};
}

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& h = context.model.visuals().hit;
        return static_cast<float>(h.count) * 3.0f + h.velocity * 0.37f + static_cast<float>(h.slot) * 11.0f +
               context.model.get(ParamId::chokeMode) * 7.0f + context.model.get(ParamId::keyTrack) * 5.0f +
               context.model.get(ParamId::quality) * 13.0f;
    };
    // The last hit (its slot and velocity), then the voicing summed up as every HBA instrument does it.
    status.text = [&context] {
        const auto& h = context.model.visuals().hit;
        std::string line;
        if (h.count > 0) {
            char vel[16];
            std::snprintf(vel, sizeof vel, "%d", static_cast<int>(std::lround(h.velocity * 127.0f)));
            line = std::string(kSlotNames[static_cast<std::size_t>(std::clamp(h.slot, 0, kKitSlots - 1))]) + " " + vel +
                   "     ";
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
    // Datum's light, from its deepest to its brightest as the bands rise.
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 12.0f + 24.0f * t, 0.55f + 0.3f * t, 0.15f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "datum";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    // The output after the ceiling (sample peaks), and the ceiling's own gain reduction.
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        const auto db = [](float peak) { return peak > 1.0e-6f ? 20.0f * std::log10(peak) : -100.0f; };
        return hba::kit::TopBarConfig::Meter{db(v.peakL), db(v.peakR), v.limiterGrDb};
    };
    // The mark, as brand/build.py draws it in its 334-unit square: the datum line (a step back), one decaying
    // cycle of a kick that starts and ends on it, and the dot where the phase locks.
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        const float k = 20.0f * scale / 334.0f, stroke = 30.0f * k;
        const auto at = [&](double x, double y) {
            return std::pair<float, float>{cx + (static_cast<float>(x) - 167.0f) * k,
                                           cy + (static_cast<float>(y) - 167.0f) * k};
        };
        const auto [l0x, l0y] = at(15.0, 196.0);
        const auto [l1x, l1y] = at(319.0, 196.0);
        canvas.setColor(context.theme.inkA(0.55f));
        canvas.segment(l0x, l0y, l1x, l1y, stroke, true);
        canvas.setColor(context.theme.ink);
        constexpr int kSteps = 32;
        auto prev = at(48.0, 196.0);
        for (int i = 1; i <= kSteps; ++i) {
            const double t = static_cast<double>(i) / kSteps;
            const double y = 196.0 - 168.0 * std::exp(-0.62 * t) * std::sin(2.0 * 3.14159265358979 * t);
            const auto next = at(48.0 + (304.0 - 48.0) * t, y);
            canvas.segment(prev.first, prev.second, next.first, next.second, stroke, true);
            prev = next;
        }
        const auto [dx, dy] = at(48.0, 196.0);
        canvas.circle(dx - stroke, dy - stroke, 2.0f * stroke);
    };
    return config;
}

} // namespace dt::ui
