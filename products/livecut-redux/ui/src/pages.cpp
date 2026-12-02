// SPDX-License-Identifier: GPL-3.0-or-later
// The kit's shared frame for Livecut Redux: the macro bar's line, the library's prints and the top bar.
#include "panels.h"

#include <visage/widgets.h>

#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/top_bar.h>

#include <visage/graphics.h>

#include <cmath>
#include <cstdint>
#include <cstdio>

namespace lc::ui {

namespace {
// How Livecut plays, in the few words the macro bar's right end has room for: Always or Held (and when a hold
// lands), at the host's tempo. It opens the Phrase page, where both are set.
std::string playSummary(Context& ctx) {
    const auto& v = ctx.model.visuals();
    std::string line = choiceOf(ctx, ParamId::play) == static_cast<int>(Play::held)
                           ? "Held, on the " + std::string(choiceOf(ctx, ParamId::quantize) == 0 ? "beat" : "bar")
                           : std::string("Always");
    if (v.playing) {
        char bpm[24];
        std::snprintf(bpm, sizeof bpm, "     %.0f BPM", v.bpm);
        line += bpm;
    }
    return line;
}
} // namespace

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        return context.model.get(ParamId::play) * 7.0f + context.model.get(ParamId::quantize) * 3.0f +
               (v.playing ? static_cast<float>(std::lround(v.bpm)) : -1.0f);
    };
    status.text = [&context] { return playSummary(context); };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 16.0f + 30.0f * t, 0.56f + 0.28f * t, 0.15f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "livecut redux";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        const auto db = [](float peak) { return peak > 1.0e-6f ? 20.0f * std::log10(peak) : -96.0f; };
        return hba::kit::TopBarConfig::Meter{db(v.outPeakL), db(v.outPeakR), std::max(0.0f, v.limiterGr)};
    };
    // The mark (brand/build.py, brand/logo/livecut-redux-mark-on-dark.svg): a roll as loops that close in. The faded
    // ring is the phrase; each repeat of the slice is a loop about 0.6 the size of the one before, every loop through
    // the cut point on the right; the dot is the hit the roll lands on. In the mark's 334-unit square: rings of
    // stroke 30 at (167, 167) r 152 (faded), (223, 167) r 96 and (261, 167) r 58, a dot at (261, 167) r 24.
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        const float k = 20.0f * scale / 334.0f; // the mark's 334-unit square, 20 design px across
        const float s = 30.0f * k;
        const auto ring = [&](float x, float y, float r) {
            const float px = cx + (x - 167.0f) * k, py = cy + (y - 167.0f) * k, pr = r * k;
            canvas.ring(px - pr - s * 0.5f, py - pr - s * 0.5f, 2.0f * pr + s, s);
        };
        canvas.setColor(context.theme.inkA(0.55f));
        ring(167.0f, 167.0f, 152.0f);
        canvas.setColor(context.theme.ink);
        ring(223.0f, 167.0f, 96.0f);
        ring(261.0f, 167.0f, 58.0f);
        const float dx = cx + (261.0f - 167.0f) * k, d = 24.0f * k;
        canvas.circle(dx - d, cy - d, 2.0f * d);
    };
    return config;
}

} // namespace lc::ui
