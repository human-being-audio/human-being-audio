// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum shared studio kit TopBar (with geodesic vector mark), MacroBar, and Preset Library.
#include "panels.h"

#include "cn/ui/editor.h"

#include <visage/widgets.h>

#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/top_bar.h>

#include <cmath>
#include <cstdio>

namespace cn::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        return context.model.get(ParamId::quality) * 19.0f + context.model.get(ParamId::subSplit) * 0.13f +
               context.model.get(ParamId::subShield) * 7.0f + context.model.get(ParamId::engineMode) * 31.0f +
               static_cast<float>(v.latencySamples) * 0.001f;
    };
    status.text = [&context] {
        const auto& v = context.model.visuals();
        const int fft = context.model.get(ParamId::quality) < 0.5f ? 1024 : 2048;
        const double latMs = static_cast<double>(v.latencySamples) * 1000.0 / std::max(v.sampleRate, 8000.0);
        const bool subOn = context.model.get(ParamId::subShield) >= 0.5f;
        const int subHz = static_cast<int>(std::lround(context.model.get(ParamId::subSplit)));
        char buf[96];
        if (subOn)
            std::snprintf(buf, sizeof buf, "%d pt  \xc2\xb7  %.1f ms  \xc2\xb7  Sub %d Hz", fft, latMs, subHz);
        else
            std::snprintf(buf, sizeof buf, "%d pt  \xc2\xb7  %.1f ms  \xc2\xb7  Sub off", fft, latMs);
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
    config.wordmark = "continuum";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{v.peakDbLeft, v.peakDbRight, -v.gainReductionDb};
    };
    // Exact vector mark matching brand/build.py (two poles, sweeping OT geodesic, conjugate mirror, midpoint ring)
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
        const auto drawArc = [&](float x0, float y0, float c1x, float c1y, float c2x, float c2y, float x3, float y3,
                                 float strokeW, unsigned col) {
            visage::Path p;
            p.moveTo(ox + x0 * k, oy + y0 * k);
            constexpr int kSteps = 18;
            for (int i = 1; i <= kSteps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kSteps);
                p.lineTo(ox + cubicAt(x0, c1x, c2x, x3, t) * k, oy + cubicAt(y0, c1y, c2y, y3, t) * k);
            }
            canvas.setColor(col);
            canvas.stroke(p, 0.0f, 0.0f, w, h, strokeW * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
        };
        // Stepped-back conjugate mirror arc
        drawArc(42.0f, 106.0f, 120.0f, 106.0f, 214.0f, 228.0f, 292.0f, 228.0f, 24.0f, context.theme.inkA(0.45f));
        // Primary Optimal Transport geodesic arc
        drawArc(42.0f, 246.0f, 122.0f, 246.0f, 212.0f, 88.0f, 292.0f, 88.0f, 30.0f, context.theme.inkA(0.95f));
        // Source & target poles
        const float rPole = 26.0f * k;
        canvas.setColor(context.theme.inkA(0.55f));
        canvas.circle(ox + 42.0f * k - rPole, oy + 246.0f * k - rPole, 2.0f * rPole);
        canvas.setColor(context.theme.accentA(0.95f));
        canvas.circle(ox + 292.0f * k - rPole, oy + 88.0f * k - rPole, 2.0f * rPole);
        // Midpoint bead ring
        const float rBead = 34.0f * k;
        canvas.setColor(context.theme.bg);
        canvas.circle(ox + 167.0f * k - rBead, oy + 167.0f * k - rBead, 2.0f * rBead);
        canvas.setColor(context.theme.inkA(0.95f));
        canvas.ring(ox + 167.0f * k - rBead, oy + 167.0f * k - rBead, 2.0f * rBead, 22.0f * k);
    };
    return config;
}

} // namespace cn::ui
