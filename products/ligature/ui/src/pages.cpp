// SPDX-License-Identifier: AGPL-3.0-or-later
// Ligature's part of the kit's shared pieces: the top bar's mark and meter, the macro bar's line, and the library
// with each song's print (where its notes sit, from the bass to the top).
#include "panels.h"
#include "score.h"

#include <visage/widgets.h>

#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/top_bar.h>

#include "lg/generate.h"

#include <array>
#include <cmath>
#include <cstdio>

namespace lg::ui {

namespace {

// What plays now, in the music's words: the chord under the playhead, then where launches land.
std::string statusLine(Context& ctx) {
    const auto& t = ctx.model.telemetry();
    std::string line;
    if (t.playing && validItem(ctx.song(), t.performance.item)) {
        const auto& pattern = shownPattern(ctx, t.performance.item);
        const int span = pattern.spanAt(t.stepInItem);
        if (span >= 0 && span < static_cast<int>(pattern.spans.size())) {
            const auto& sp = pattern.spans[static_cast<std::size_t>(span)];
            line = chordName(sp.chord) + "  " + numeralText(pattern, sp) + "     ";
        }
    }
    const int land = static_cast<int>(std::lround(ctx.model.get(ParamId::land)));
    line += "LAND " + std::string(kLandChoices[static_cast<std::size_t>(std::clamp(land, 0, 2))]);
    const bool sound = ctx.model.get(ParamId::audition) >= 0.5f;
    if (!sound)
        line += "  \xc2\xb7  MIDI ONLY";
    else
        line += std::lround(ctx.model.get(ParamId::voices)) == 1 ? "  \xc2\xb7  STUDIO" : "  \xc2\xb7  KEYS";
    return line;
}

} // namespace

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& t = context.model.telemetry();
        return static_cast<float>(t.playing ? 1 : 0) * 1000.0f + t.stepInItem * 0.25f +
               static_cast<float>(t.performance.item.index) * 7.0f +
               static_cast<float>(context.doc().revision() % 997) * 0.01f + context.model.get(ParamId::land) * 3.0f +
               context.model.get(ParamId::audition) * 5.0f + context.model.get(ParamId::voices) * 11.0f;
    };
    status.text = [&context] { return statusLine(context); };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        std::string json;
        if (!context.model.presetJson(index, json))
            return false;
        key = std::hash<std::string>{}(json);
        // Where the song's notes sit: note time in 24 bands of three semitones from E1 up, each section and
        // bridge as written, the loudest band 1.
        job = [json = std::move(json)] {
            hba::kit::Print print{};
            const auto song = parseSong(json);
            if (!song)
                return print;
            for (const ItemRef item : stripOrder(*song)) {
                const Pattern pattern = buildPattern(*song, item);
                for (const auto& n : pattern.notes) {
                    const int band = std::clamp((n.pitch - 28) / 3, 0, hba::kit::kPrintBands - 1);
                    print[static_cast<std::size_t>(band)] += n.dur * n.velocity;
                }
            }
            float top = 0.0f;
            for (float v : print)
                top = std::max(top, v);
            for (auto& v : print)
                v = top > 0.0f ? std::sqrt(v / top) : 0.0f;
            return print;
        };
        return true;
    };
    // Ligature's light, from its deepest to its brightest as the notes rise.
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 25.0f + 50.0f * t, 0.5f + 0.32f * t, 0.15f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "ligature";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    // The built-in sound's sample peak, as it leaves Ligature (its MIDI is not metered).
    config.meter = [&context] {
        const float peak = context.model.telemetry().peak;
        const float db = peak > 1.0e-6f ? 20.0f * std::log10(peak) : -100.0f;
        return hba::kit::TopBarConfig::Meter{db, db, 0.0f};
    };
    // The mark, as brand/build.py draws it: two keys (a ring, its tonic at the centre) joined by the bridge's arc, the
    // pivot at its crown. Drawn on 512 units, scaled by 300/360 into the mark's 334-unit square, 20 design px across.
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        const float k = 20.0f * scale / 334.0f * (300.0f / 360.0f);
        const auto at = [&](float x, float y) { return visage::Point(cx + (x - 256.0f) * k, cy + (y - 253.0f) * k); };
        const auto a = at(126.0f, 304.0f), c1 = at(154.0f, 136.0f), c2 = at(358.0f, 136.0f), b = at(386.0f, 304.0f);
        const float ox = cx - 14.0f * scale, oy = cy - 14.0f * scale, box = 28.0f * scale;
        visage::Path arc;
        arc.moveTo(a.x - ox, a.y - oy);
        arc.bezierTo(c1.x - ox, c1.y - oy, c2.x - ox, c2.y - oy, b.x - ox, b.y - oy);
        canvas.setColor(context.theme.ink);
        canvas.stroke(arc, ox, oy, box, box, 28.0f * k);
        for (const auto& node : {a, b}) { // the ring's ink over the arc's end, its inside cleared, the tonic
            canvas.setColor(context.theme.ink);
            canvas.circle(node.x - 52.0f * k, node.y - 52.0f * k, 104.0f * k);
            canvas.setColor(context.theme.bg);
            canvas.circle(node.x - 28.0f * k, node.y - 28.0f * k, 56.0f * k);
            canvas.setColor(context.theme.ink);
            canvas.circle(node.x - 12.0f * k, node.y - 12.0f * k, 24.0f * k);
        }
        const auto apex = at(256.0f, 176.0f);
        canvas.setColor(context.theme.ink);
        canvas.circle(apex.x - 25.0f * k, apex.y - 25.0f * k, 50.0f * k);
    };
    return config;
}

} // namespace lg::ui
