// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tf/ui/editor.h"
#include "panels.h"

#include <visage/widgets.h>

#include <hba/kit/macros.h>
#include <hba/ui/controls.h>

#include <cmath>
#include <cstdint>

namespace tf::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        Key k;
        k.add(static_cast<float>(v.activeVoices));
        k.add(context.model.get(ParamId::voiceMode));
        k.add(context.model.get(ParamId::glideMs));
        k.add(context.model.get(ParamId::bendRange));
        k.add(context.model.get(ParamId::quality));
        k.add(context.model.mpe && context.model.mpe() ? 1.0f : 0.0f);
        return k.asFloat();
    };
    status.text = [&context] {
        const auto& v = context.model.visuals();
        std::string line;
        if (v.activeVoices > 0)
            line = std::to_string(v.activeVoices) + "V     ";
        return line + hba::kit::voicingSummary(context, voicing());
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    return context.library(
        [](float t) { return hba::kit::oklchArgb(lerp(kHue, kCyanHue, t), 0.56f + 0.28f * t, 0.13f); });
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    auto config = context.topBar("tract form", std::move(showAbout));
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{hba::ui::linearToDb(v.peakL), hba::ui::linearToDb(v.peakR), v.limiterGrDb};
    };
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        const float k = 20.0f * scale / 334.0f; // the mark's 334-unit square, 20 design px across
        const float ox = cx - 167.0f * k + 23.0f * k, oy = cy - 167.0f * k + 307.0f * k;
        const auto at = [&](float x, float y) { return std::pair{ox + x * k, oy + y * k}; };
        const float w = static_cast<float>(kDefaultWidth) * scale, h = 56.0f * scale;
        const auto stroke = [&](std::initializer_list<std::pair<float, float>> pts, float alpha) {
            visage::Path path;
            bool first = true;
            for (const auto& [x, y] : pts) {
                const auto [px, py] = at(x, y);
                if (first)
                    path.moveTo(px, py);
                else
                    path.lineTo(px, py);
                first = false;
            }
            canvas.setColor(context.theme.inkA(alpha));
            canvas.stroke(path, 0.0f, 0.0f, w, h, 46.0f * k, visage::Path::Join::Round, visage::Path::EndCap::Round);
        };
        stroke({{78.0f, -284.0f}, {78.0f, -64.0f}, {90.0f, -18.0f}, {142.0f, 0.0f}, {158.0f, 0.0f}}, 1.0f);
        stroke({{210.0f, 4.0f}, {210.0f, -216.0f}, {222.0f, -262.0f}, {274.0f, -280.0f}, {290.0f, -280.0f}}, 0.55f);
        stroke({{0.0f, -164.0f}, {288.0f, -164.0f}}, 1.0f);
    };
    return config;
}

} // namespace tf::ui
