// SPDX-License-Identifier: AGPL-3.0-or-later
#include "mark.h"
#include "panels.h"
#include "ts/ui/editor.h"

#include <visage/widgets.h>

#include <hba/core/note_name.h>
#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/controls.h>
#include <hba/ui/top_bar.h>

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
        k.add(context.model.mpe && context.model.mpe() ? 1.0f : 0.0f);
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
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 10.0f + 24.0f * t, 0.56f + 0.28f * t, 0.13f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "tessera";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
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
