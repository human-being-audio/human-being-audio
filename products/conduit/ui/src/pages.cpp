// SPDX-License-Identifier: AGPL-3.0-or-later
// Conduit shared studio kit TopBar (exact opposing magnetic parting arcs + 0-degree phase core mark),
// MacroBar, and Preset Library.
#include "panels.h"

#include "cd/ui/editor.h"

#include <visage/widgets.h>

#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/top_bar.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace cd::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        return context.model.get(ParamId::quality) * 19.0f + context.model.get(ParamId::partMode) * 31.0f +
               context.model.get(ParamId::triggerSource) * 13.0f + static_cast<float>(v.latencySamples) * 0.001f +
               static_cast<float>(v.osFactor) * 7.0f + static_cast<float>(v.sampleRate) * 1.0e-4f;
    };
    status.text = [&context] {
        const auto& v = context.model.visuals();
        const int os = std::max(1, v.osFactor);
        const int pm = std::clamp(static_cast<int>(std::lround(context.model.get(ParamId::partMode))), 0, 3);
        const int ts = std::clamp(static_cast<int>(std::lround(context.model.get(ParamId::triggerSource))), 0, 5);
        const double latMs = static_cast<double>(v.latencySamples) * 1000.0 / std::max(v.sampleRate, 8000.0);
        char buf[128];
        std::snprintf(buf, sizeof buf, "%dx  \xc2\xb7  %.1f ms  \xc2\xb7  %.*s  \xc2\xb7  %.*s", os, latMs,
                      static_cast<int>(kPartModeChoices[static_cast<std::size_t>(pm)].size()),
                      kPartModeChoices[static_cast<std::size_t>(pm)].data(),
                      static_cast<int>(kTriggerSourceChoices[static_cast<std::size_t>(ts)].size()),
                      kTriggerSourceChoices[static_cast<std::size_t>(ts)].data());
        return std::string(buf);
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 10.0f + 22.0f * t, 0.56f + 0.28f * t, 0.14f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "conduit";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{v.peakDbLeft, v.peakDbRight, v.gainReductionDb};
    };
    // Exact vector mark matching brand/build.py (symmetric opposing parting arcs + 0-deg phase lock core)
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
        const auto drawCurve = [&](float x0, float y0, float c1x, float c1y, float c2x, float c2y, float x3, float y3,
                                   float strokeW, unsigned col) {
            visage::Path p;
            p.moveTo(ox + x0 * k, oy + y0 * k);
            constexpr int kSteps = 14;
            for (int i = 1; i <= kSteps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kSteps);
                p.lineTo(ox + cubicAt(x0, c1x, c2x, x3, t) * k, oy + cubicAt(y0, c1y, c2y, y3, t) * k);
            }
            canvas.setColor(col);
            canvas.stroke(p, 0.0f, 0.0f, w, h, strokeW * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
        };
        const auto drawLine = [&](float x0, float y0, float x1, float y1, float strokeW, unsigned col) {
            visage::Path p;
            p.moveTo(ox + x0 * k, oy + y0 * k);
            p.lineTo(ox + x1 * k, oy + y1 * k);
            canvas.setColor(col);
            canvas.stroke(p, 0.0f, 0.0f, w, h, strokeW * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
        };
        // Outer opposing magnetic parting arcs
        drawCurve(26.0f, 128.0f, 92.0f, 22.0f, 242.0f, 22.0f, 308.0f, 128.0f, 22.0f, context.theme.inkA(0.95f));
        drawCurve(26.0f, 206.0f, 92.0f, 312.0f, 242.0f, 312.0f, 308.0f, 206.0f, 22.0f, context.theme.inkA(0.95f));
        // Secondary inner acoustic flux arcs
        drawCurve(58.0f, 146.0f, 114.0f, 82.0f, 220.0f, 82.0f, 276.0f, 146.0f, 14.0f, context.theme.inkA(0.45f));
        drawCurve(58.0f, 188.0f, 114.0f, 252.0f, 220.0f, 252.0f, 276.0f, 188.0f, 14.0f, context.theme.inkA(0.45f));
        // Center horizon guide ticks
        drawLine(24.0f, 167.0f, 96.0f, 167.0f, 12.0f, context.theme.inkA(0.32f));
        drawLine(238.0f, 167.0f, 310.0f, 167.0f, 12.0f, context.theme.inkA(0.32f));
        // 0-degree phase-locked bullseye ring + emerald core dot
        const float rRing = 44.0f * k;
        canvas.setColor(context.theme.inkA(0.95f));
        canvas.ring(ox + 167.0f * k - rRing, oy + 167.0f * k - rRing, 2.0f * rRing, 18.0f * k);
        const float rCore = 19.0f * k;
        canvas.setColor(context.theme.accentA(0.98f));
        canvas.circle(ox + 167.0f * k - rCore, oy + 167.0f * k - rCore, 2.0f * rCore);
    };
    return config;
}

} // namespace cd::ui
