// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence's part of the kit's shared pages: what the library's fingerprints measure, and the mark,
// name and meter in the top bar.
#include "panels.h"

#include <hba/kit/library.h>
#include <visage/widgets.h>

#include <hba/ui/top_bar.h>

#include "vl/ui/editor.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace vl::ui {

namespace {

std::uint64_t paramsKey(const Params& p) {
    std::uint64_t h = 1469598103934665603ull;
    for (float v : p.values) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        h = (h ^ bits) * 1099511628211ull;
    }
    return h;
}

// Plays one low note through a private engine and measures what comes out.
hba::kit::Print measure(const Params& params) {
    constexpr double kRate = 48000.0;
    std::vector<float> left, right;
    Engine::renderChord(params, kRate, {45}, 0.30, 0.0, 1, left, right);
    return hba::kit::measurePrint(left, right, kRate);
}

} // namespace

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        Params params;
        if (!context.model.presetParams(index, params))
            return false;
        key = paramsKey(params);
        job = [params] { return measure(params); };
        return true;
    };
    prints.colour = [](float t) { return spectralArgb(t); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "valence";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    config.meter = [&context] {
        const auto& tel = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{tel.peakDbLeft, tel.peakDbRight, tel.gainReductionDb};
    };
    // The dual-orbital emblem.
    config.drawMark = [](visage::Canvas& canvas, float cx, float cy, float scale) {
        const auto px = [scale](float v) { return v * scale; };
        const float r = px(9.0f);
        canvas.setColor(colour::ink);
        canvas.ring(cx - r, cy - r, 2.0f * r, px(1.6f));
        visage::Path lower, upper;
        lower.moveTo(cx - px(7.0f), cy - px(3.5f));
        lower.bezierTo(cx - px(3.0f), cy + px(6.0f), cx + px(3.0f), cy + px(6.0f), cx + px(7.0f), cy - px(3.5f));
        upper.moveTo(cx - px(7.0f), cy + px(3.5f));
        upper.bezierTo(cx - px(3.0f), cy - px(6.0f), cx + px(3.0f), cy - px(6.0f), cx + px(7.0f), cy + px(3.5f));
        const float w = px(static_cast<float>(kDefaultWidth)), h = px(56.0f);
        canvas.stroke(lower, 0.0f, 0.0f, w, h, px(1.9f));
        canvas.setColor(colour::inkA(0.55f));
        canvas.stroke(upper, 0.0f, 0.0f, w, h, px(1.9f));
    };
    return config;
}

} // namespace vl::ui
