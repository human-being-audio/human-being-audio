// Tract Form's part of the kit's shared pieces: the top bar's mark and meter, the macro bar's line, and
// the library.
#include "panels.h"

#include <visage/widgets.h>

#include <hba/core/note_name.h>
#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/kit/page.h>
#include <hba/ui/top_bar.h>

#include "tf/ui/editor.h"

#include <cmath>

namespace tf::ui {

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        return static_cast<float>(v.note) * 31.0f + (v.gate ? 0.5f : 0.0f) +
               context.model.get(ParamId::playMode) * 7.0f + context.model.get(ParamId::quality) * 3.0f +
               context.model.get(ParamId::glide) * 0.11f + context.model.get(ParamId::bendRange) * 5.0f;
    };
    // The held note, then the voicing summed up as every HBA instrument does it.
    status.text = [&context] {
        const auto& v = context.model.visuals();
        std::string line;
        if (v.note >= 0)
            line = hba::core::midiNoteName(v.note, false) + "     ";
        return line + hba::kit::voicingSummary(context, voicing());
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    // Tract Form's light, from its deepest to its brightest as the bands rise.
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 12.0f + 24.0f * t, 0.55f + 0.3f * t, 0.15f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "tract form";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{v.peakDbLeft, v.peakDbRight, v.gainReductionDb};
    };
    // The mark: the two voices' strokes crossed by the tract, in ink (brand/logo/tract-form-mark-on-dark.svg).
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
