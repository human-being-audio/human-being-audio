// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The kit's shared pieces filled by Resolvent: the macro bar's line (the target as it plays), the library with
// fingerprints in the product's light, and the top bar with Resolvent's mark.
#include "cn/ui/editor.h"
#include "mark.h"
#include "panels.h"
#include "pictures.h"

#include <hba/kit/macros.h>

#include <string>

namespace cn::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& e = context.model.visuals().engine;
        Key k;
        k(static_cast<double>(e.heldClasses))(static_cast<double>(e.lowestHeld))(static_cast<double>(e.toneCount));
        for (const ParamId id : {ParamId::target, ParamId::notes, ParamId::root, ParamId::octave})
            k(context.model.get(id));
        return k.asFloat();
    };
    status.text = [&context] { return targetLine(context); };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    return context.library(
        [](float t) { return hba::kit::oklchArgb(kHue - 12.0f + 24.0f * t, 0.56f + 0.28f * t, 0.14f); });
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    auto config = context.topBar("resolvent", std::move(showAbout));
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{v.peakDbLeft, v.peakDbRight, v.gainReductionDb};
    };
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        const auto& t = context.theme;
        drawMark(canvas, cx, cy, 20.0f * scale, {t.inkA(0.95f), t.inkA(0.45f), t.inkA(0.55f), moveColour(), t.bg},
                 static_cast<float>(kDefaultWidth) * scale, 56.0f * scale);
    };
    return config;
}

} // namespace cn::ui
