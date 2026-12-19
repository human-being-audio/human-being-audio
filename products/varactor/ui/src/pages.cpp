// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "mark.h"
#include "panels.h"
#include "vr/ui/editor.h"

#include <visage/widgets.h>

#include <hba/kit/macros.h>
#include <hba/ui/controls.h>

#include <cmath>
#include <cstdint>

namespace vr::ui {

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
        k.add(context.model.get(ParamId::seqMode));
        k.add(context.model.mpe && context.model.mpe() ? 1.0f : 0.0f);
        return k.asFloat();
    };
    status.text = [&context] {
        const auto& v = context.model.visuals();
        std::string line;
        if (v.activeVoices > 0)
            line = std::to_string(v.activeVoices) + "V   ";
        return line + hba::kit::voicingSummary(context, voicing());
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    return context.library(
        [](float t) { return hba::kit::oklchArgb(lerp(kCyanHue, kHue, t), 0.56f + 0.30f * t, 0.15f); });
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    auto config = context.topBar("varactor", std::move(showAbout));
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

} // namespace vr::ui
