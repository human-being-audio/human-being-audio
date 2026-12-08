// SPDX-License-Identifier: AGPL-3.0-or-later
// The kit's shared pieces filled by Crestline: the macro bar (latency + live LUFS + Glide time), the library's
// audio-measured fingerprints in Crestline's Solar Amber spectrum, and the top bar with Crestline's mark.
#include "cr/ui/editor.h"
#include "mark.h"
#include "panels.h"

#include <visage/widgets.h>

#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/top_bar.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace cr::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        const float st = v.engine.active ? std::round(v.engine.shortTermLufs * 10.0f) : -1200.0f;
        return static_cast<float>(v.latencySamples) * 13.0f + st * 0.17f + context.model.get(ParamId::glide) * 0.11f;
    };
    status.text = [&context] {
        const auto& v = context.model.visuals();
        char buf[64];
        if (v.engine.active && v.engine.shortTermLufs > -70.0f)
            std::snprintf(buf, sizeof buf, "%.1f LUFS  \xc2\xb7  %d smp", static_cast<double>(v.engine.shortTermLufs),
                          v.latencySamples);
        else
            std::snprintf(buf, sizeof buf, "%s  \xc2\xb7  %d smp", v.latencySamples > 0 ? "Precision" : "Direct",
                          v.latencySamples);
        // Named, so the glide time beside the latency in samples is not read as the latency in ms.
        std::string text = buf;
        if (const float glide = context.model.get(ParamId::glide); glide > 0.0f)
            text += "  \xc2\xb7  Glide " + context.model.format(static_cast<int>(ParamId::glide), glide);
        return text;
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 12.0f + 46.0f * t, 0.58f + 0.26f * t, 0.14f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "crestline";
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

} // namespace cr::ui
