// SPDX-License-Identifier: AGPL-3.0-or-later
// Bench shared studio kit TopBar (with 3-lane bus manifold mark), MacroBar, and Preset Library.
#include "panels.h"

#include "bn/ui/editor.h"

#include <visage/widgets.h>

#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/top_bar.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bn::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        return context.model.get(ParamId::quality) * 19.0f + context.model.get(ParamId::splitMode) * 31.0f +
               context.model.get(ParamId::subShield) * 7.0f + static_cast<float>(v.latencySamples) * 0.001f;
    };
    status.text = [&context] {
        const auto& v = context.model.visuals();
        const int q = std::clamp(static_cast<int>(std::lround(context.model.get(ParamId::quality))), 0, 2);
        const int os = q == 2 ? 4 : (q == 1 ? 2 : 1);
        const int sm = std::clamp(static_cast<int>(std::lround(context.model.get(ParamId::splitMode))), 0, 3);
        const double latMs = static_cast<double>(v.latencySamples) * 1000.0 / std::max(v.sampleRate, 8000.0);
        char buf[96];
        std::snprintf(buf, sizeof buf, "%dx  \xc2\xb7  %.1f ms  \xc2\xb7  %.*s", os, latMs,
                      static_cast<int>(kSplitModeChoices[static_cast<std::size_t>(sm)].size()),
                      kSplitModeChoices[static_cast<std::size_t>(sm)].data());
        return std::string(buf);
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 12.0f + 24.0f * t, 0.56f + 0.28f * t, 0.14f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "bench";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{v.peakDbLeft, v.peakDbRight, v.gainReductionDb};
    };
    // Exact vector mark matching brand/build.py (3-lane split-and-rejoin bus manifold)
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
        // Center rail (stepped back)
        drawLine(42.0f, 167.0f, 134.0f, 167.0f, 24.0f, context.theme.inkA(0.45f));
        drawLine(200.0f, 167.0f, 292.0f, 167.0f, 24.0f, context.theme.inkA(0.45f));
        // Upper and lower split-and-rejoin rails
        drawCurve(42.0f, 167.0f, 88.0f, 167.0f, 94.0f, 68.0f, 134.0f, 68.0f, 24.0f, context.theme.inkA(0.95f));
        drawCurve(200.0f, 68.0f, 240.0f, 68.0f, 246.0f, 167.0f, 292.0f, 167.0f, 24.0f, context.theme.inkA(0.95f));
        drawCurve(42.0f, 167.0f, 88.0f, 167.0f, 94.0f, 266.0f, 134.0f, 266.0f, 24.0f, context.theme.inkA(0.95f));
        drawCurve(200.0f, 266.0f, 240.0f, 266.0f, 246.0f, 167.0f, 292.0f, 167.0f, 24.0f, context.theme.inkA(0.95f));
        // Input/Output/Center nodes
        const float rNode = 26.0f * k;
        canvas.setColor(context.theme.inkA(0.92f));
        canvas.circle(ox + 42.0f * k - rNode, oy + 167.0f * k - rNode, 2.0f * rNode);
        canvas.circle(ox + 292.0f * k - rNode, oy + 167.0f * k - rNode, 2.0f * rNode);
        canvas.setColor(context.theme.accentA(0.95f));
        const float rMid = 28.0f * k;
        canvas.circle(ox + 167.0f * k - rMid, oy + 167.0f * k - rMid, 2.0f * rMid);
        // Upper & lower open processing rings
        const float rRing = 28.0f * k;
        canvas.setColor(context.theme.inkA(0.95f));
        canvas.ring(ox + 167.0f * k - rRing, oy + 68.0f * k - rRing, 2.0f * rRing, 20.0f * k);
        canvas.ring(ox + 167.0f * k - rRing, oy + 266.0f * k - rRing, 2.0f * rRing, 20.0f * k);
    };
    return config;
}

} // namespace bn::ui
