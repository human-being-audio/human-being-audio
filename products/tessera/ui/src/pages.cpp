// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "mark.h"
#include "panels.h"
#include "ts/ui/editor.h"

#include <visage/widgets.h>

#include <hba/kit/macros.h>
#include <hba/ui/controls.h>

#include <cmath>
#include <cstdint>

namespace ts::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        Key k;
        k.add(static_cast<float>(v.activeVoices));
        k.add(static_cast<float>(v.activeGrainCount));
        k.add(context.model.get(ParamId::voiceMode));
        k.add(context.model.get(ParamId::glideMs));
        k.add(context.model.get(ParamId::bendRange));
        k.add(context.model.get(ParamId::quality));
        k.add(context.model.get(ParamId::refPitch));
        k.add(context.model.mpe && context.model.mpe() ? 1.0f : 0.0f);
        if (context.model.tuning.available())
            k.add(static_cast<float>(std::hash<std::string>{}(context.model.tuning.label()) & 0xFFFFu));
        return k.asFloat();
    };
    status.text = [&context] {
        const auto& v = context.model.visuals();
        std::string line;
        if (v.activeVoices > 0)
            line = std::to_string(v.activeVoices) + "V  ·  " + std::to_string(v.activeGrainCount) + "G     ";
        return line + hba::kit::voicingSummary(context, voicing());
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    return context.library(
        [](float t) { return hba::kit::oklchArgb(kHue - 10.0f + 24.0f * t, 0.56f + 0.28f * t, 0.13f); });
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    auto config = context.topBar("delaunay", std::move(showAbout));
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{hba::ui::linearToDb(v.peakL), hba::ui::linearToDb(v.peakR), v.limiterGrDb};
    };
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        drawMark(canvas, cx, cy, scale, context.theme.ink, context.theme.inkA(0.55f),
                 static_cast<float>(kDefaultWidth) * scale, 56.0f * scale);
    };
    return config;
}

} // namespace ts::ui
