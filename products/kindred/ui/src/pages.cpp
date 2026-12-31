// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The kit's shared pieces as Kindred fills them: the macro bar with the transport summed up at its right end (which
// opens the Pattern page), the kits' fingerprints in Kindred's light, the top bar with the mark, and the drawing the
// stage and the deck share (a sound's peaks as played, the sound card).
#include "mark.h"
#include "panels.h"

#include <hba/kit/macros.h>

#include <visage/ui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace kd::ui {

std::string padNote(int pad) {
    static constexpr std::array<const char*, 12> names{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int note = kPadNotes[static_cast<std::size_t>(std::clamp(pad, 0, kPadCount - 1))];
    return std::string(names[static_cast<std::size_t>(note % 12)]) + std::to_string(note / 12 - 2);
}

std::string lengthText(double seconds) {
    char buf[32];
    if (!(seconds > 0.0))
        return "-";
    if (seconds < 1.0)
        std::snprintf(buf, sizeof buf, "%.0f ms", seconds * 1000.0);
    else if (seconds < 10.0)
        std::snprintf(buf, sizeof buf, "%.2f s", seconds);
    else
        std::snprintf(buf, sizeof buf, "%.1f s", seconds);
    return buf;
}

void drawPeaks(visage::Canvas& canvas, const Peaks& peaks, double from, double to, bool reverse, float x, float y,
               float w, float h, unsigned colour, float gain) {
    const std::size_t bins = peaks.bins();
    if (bins == 0 || !(to > from) || w < 1.0f)
        return;
    canvas.setColor(colour);
    const int columns = std::max(1, static_cast<int>(std::floor(w)));
    const float mid = y + h * 0.5f, half = h * 0.5f * gain;
    const float colW = w / static_cast<float>(columns);
    for (int c = 0; c < columns; ++c) {
        double a = from + (to - from) * static_cast<double>(c) / static_cast<double>(columns);
        double b = from + (to - from) * static_cast<double>(c + 1) / static_cast<double>(columns);
        if (reverse) {
            const double ra = to - (b - from), rb = to - (a - from);
            a = ra;
            b = rb;
        }
        auto i0 = static_cast<std::size_t>(std::clamp(a, 0.0, 1.0) * static_cast<double>(bins));
        auto i1 = static_cast<std::size_t>(std::ceil(std::clamp(b, 0.0, 1.0) * static_cast<double>(bins)));
        i0 = std::min(i0, bins - 1);
        i1 = std::clamp(i1, i0 + 1, bins);
        float lo = 0.0f, hi = 0.0f;
        for (std::size_t i = i0; i < i1; ++i) {
            lo = std::min(lo, peaks.minMax[2 * i]);
            hi = std::max(hi, peaks.minMax[2 * i + 1]);
        }
        const float top = mid - std::clamp(hi, 0.0f, 1.0f) * half, bottom = mid - std::clamp(lo, -1.0f, 0.0f) * half;
        canvas.rectangle(x + colW * static_cast<float>(c), top, std::max(colW * 0.72f, 1.0f),
                         std::max(bottom - top, 1.0f));
    }
}

float soundCardHeight(const Context& ctx) { return ctx.px(112.0f); }

float drawSoundCard(visage::Canvas& canvas, const Context& ctx, SoundId id, float x, float y, float w, bool showStar) {
    const auto& t = ctx.theme;
    const float h = soundCardHeight(ctx);
    const MapSound* s = ctx.model.sound(id);
    if (s == nullptr)
        return 0.0f;
    canvas.setColor(0xf2111114u);
    canvas.roundedRectangle(x, y, w, h, ctx.px(6.0f));
    canvas.setColor(t.inkA(0.10f));
    canvas.roundedRectangleBorder(x, y, w, h, ctx.px(6.0f), std::max(1.0f, ctx.px(1.0f)));
    const float pad = ctx.px(12.0f);
    const unsigned colour = familyColour(s->family);
    canvas.setColor(colour);
    const bool offline = ctx.model.map().offline(id);
    if (offline)
        drawCross(canvas, x + pad + ctx.px(3.5f), y + pad + ctx.px(8.0f), ctx.px(3.5f), ctx.px(1.5f), t.alert);
    else
        canvas.circle(x + pad, y + pad + ctx.px(4.5f), ctx.px(7.0f));
    const float nameX = x + pad + ctx.px(14.0f);
    const bool star = showStar && ctx.model.starred(id);
    const float nameW = w - (nameX - x) - pad - (star ? ctx.px(16.0f) : 0.0f);
    text(canvas, ctx, hba::kit::fitText(ctx, s->name, nameW, 12.5f, Weight::semibold), nameX, y + pad - ctx.px(2.0f),
         nameW, ctx.px(18.0f), 12.5f, 0.95f, Weight::semibold);
    if (star) {
        const float sx = x + w - pad - ctx.px(8.0f), sy = y + pad + ctx.px(7.0f), r = ctx.px(5.5f);
        canvas.setColor(t.accent);
        canvas.triangle(sx - r, sy - r * 0.2f, sx + r, sy - r * 0.2f, sx, sy + r * 0.9f);
        canvas.triangle(sx - r * 0.62f, sy + r * 0.9f, sx, sy - r, sx + r * 0.62f, sy + r * 0.9f);
    }
    const std::string detail =
        std::string(kFamilyNames[std::min<std::size_t>(s->family, kFamilyCount - 1)]) + "   " + lengthText(s->seconds);
    caps(canvas, ctx, offline ? "Folder offline" : detail, nameX, y + pad + ctx.px(18.0f), ctx.px(12.0f),
         offline ? 1.0f : 0.55f, 8.5f, visage::Font::kLeft, nameW, offline ? t.alert : hba::kit::kInk);
    const float waveY = y + pad + ctx.px(38.0f), waveH = h - (waveY - y) - pad - ctx.px(14.0f);
    canvas.setColor(t.inkA(0.05f));
    canvas.rectangle(x + pad, waveY + waveH * 0.5f, w - 2.0f * pad, std::max(1.0f, ctx.px(1.0f)));
    const Peaks peaks = ctx.model.soundPeaks(id);
    drawPeaks(canvas, peaks, 0.0, 1.0, false, x + pad, waveY, w - 2.0f * pad, waveH,
              hba::ui::colour::withAlpha(colour, 0.85f));
    text(canvas, ctx, hba::kit::fitText(ctx, s->folder, w - 2.0f * pad, 9.5f), x + pad, y + h - pad - ctx.px(10.0f),
         w - 2.0f * pad, ctx.px(12.0f), 9.5f, 0.38f);
    return h;
}

void showSoundMenu(Context& ctx, SoundId id, visage::Frame& anchor, visage::Point at) {
    enum Item { listen = 1, pinIt, starIt, reveal, copyPath, padBase = 100 };
    auto& m = ctx.model;
    visage::PopupMenu menu;
    menu.addOption(Item::listen, "Listen");
    menu.addOption(Item::pinIt, "Pin").enable(m.pinned() != id);
    menu.addOption(Item::starIt, m.starred(id) ? "Unstar" : "Star");
    visage::PopupMenu pads("Put on Pad");
    for (int p = 0; p < kPadCount; ++p) {
        const PadSound ps = m.padSound(p);
        std::string label = std::to_string(p + 1) + "  " + std::string(kPadNames[static_cast<std::size_t>(p)]);
        if (ps.locked)
            label += "  (locked)";
        pads.addOption(Item::padBase + p, label).enable(!ps.locked);
    }
    menu.addSubMenu(std::move(pads));
    menu.addBreak();
    menu.addOption(Item::reveal, "Show in Folder");
    menu.addOption(Item::copyPath, "Copy Path");
    menu.onSelection() = [&ctx, id](int item) {
        auto& model = ctx.model;
        if (item >= Item::padBase && item < Item::padBase + kPadCount) {
            const int p = item - Item::padBase;
            if (model.assign(p, id)) {
                ctx.selectPad(p, false);
                ctx.audition(p);
            }
            return;
        }
        switch (item) {
        case Item::listen:
            model.listen(id);
            break;
        case Item::pinIt:
            model.pin(id, false);
            break;
        case Item::starIt:
            model.star(id, !model.starred(id));
            break;
        case Item::reveal:
            model.revealSound(id);
            break;
        case Item::copyPath:
            model.copySoundPath(id);
            break;
        default:
            break;
        }
    };
    ctx.showMenu(menu, anchor, at);
}

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        Key k;
        k(v.playing ? 1.0 : 0.0)(v.armed)(v.withHost)(v.step)(std::round(v.bpm * 10.0));
        k(context.model.get(ParamId::followHost));
        return k.asFloat();
    };
    // The pattern's state: playing with the host, playing free on its own clock, armed and waiting for the host, or
    // stopped; then its tempo, the host's when it follows one.
    status.text = [&context] {
        const auto& v = context.model.visuals();
        const bool host = context.model.get(ParamId::followHost) >= 0.5f;
        const double bpm = host ? v.bpm : static_cast<double>(context.model.get(ParamId::tempo));
        char buf[80];
        if (v.playing && v.step >= 0)
            std::snprintf(buf, sizeof buf, "PLAYING %s  %d/16  %s     %.1f BPM", v.variation == 0 ? "A" : "B",
                          v.step + 1, v.withHost ? "WITH HOST" : "FREE", bpm);
        else if (v.armed && !v.playing)
            std::snprintf(buf, sizeof buf, "ARMED  WAITING FOR HOST     %.1f BPM", bpm);
        else
            std::snprintf(buf, sizeof buf, "STOPPED     %.1f BPM%s", bpm, host ? "  HOST" : "");
        return std::string(buf);
    };
    return hba::kit::makeMacroBar(context, std::move(status), hba::kit::MacroLook::units);
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    return context.library(
        [](float t) { return hba::kit::oklchArgb(kHue - 16.0f + 32.0f * t, 0.55f + 0.30f * t, 0.15f); });
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    auto config = context.topBar("kindred", std::move(showAbout));
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        return hba::kit::TopBarConfig::Meter{v.peakDbLeft, v.peakDbRight, 0.0f};
    };
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        drawMark(canvas, cx, cy, scale, context.theme.ink, context.theme.inkA(0.45f));
    };
    return config;
}

} // namespace kd::ui
