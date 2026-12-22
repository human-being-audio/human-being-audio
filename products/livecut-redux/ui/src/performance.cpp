// SPDX-License-Identifier: GPL-3.0-or-later
#include "cut_colours.h"
#include "performance.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <span>
#include <string>

namespace lc::ui {
using namespace livecut::engine;

namespace {
struct Shape {
    const char *horizontal, *vertical, *help;
    float x, y;
};
constexpr std::array<Shape, kGestures> shapes{
    {{"Pace", "Lift", "Stretch a hit and play a reply. Push right to close with a roll.", .59f, .79f},
     {"Keep", "Stretch", "Keep the attack intact. Pull up to stretch the decay until the next hit.", .25f, .77f},
     {"Notes", "Strength", "Play a recent accent back as a pitched answer. Move right for more notes.", .53f, .61f},
     {"Repeats", "Gate", "Cut an earlier hit into this beat. Move up to reach two beats back.", .48f, .54f},
     {"Divisions", "Bend", "Fit a roll into one beat. Bend up to slow it down or down to accelerate.", .72f, .55f},
     {"Detail", "Gate", "Shuffle slices of the last beat. Raise the gate for a denser fill.", .58f, .62f},
     {"Divisions", "Climb", "Skip across triplets. Move up for a rising accent or right to double the rate.", .49f,
      .60f},
     {"Speed", "Rise", "Accelerate into the next beat. Move up to climb or down to fall.", .60f, .63f},
     {"Fold", "Reach", "Loop an earlier beat. Move right for smaller pieces and up to reach further back.", .52f, .41f},
     {"Pattern", "Reach", "Swap hits at their original speed. Move up to draw from further back.", .58f, .60f},
     {"Rhythm", "Brake", "Repeat the first hit on the grid. Raise the brake to bend just the copy.", .42f, .55f}}};
Gesture selected(const Context& ctx) {
    return performanceOn(ctx) ? static_cast<Gesture>(choiceOf(ctx, ParamId::gesture) - 1)
           : tapeSplice(ctx)  ? Gesture::tape
                              : Gesture::flip;
}
const Shape& shape(const Context& c) { return shapes[static_cast<std::size_t>(selected(c))]; }

std::string axisValue(const Context& ctx, ParamId id, bool horizontal) {
    const float u = ctx.model.get(id);
    if (selected(ctx) == Gesture::tape && horizontal) {
        constexpr const char* rhythms[] = {"Pickup", "Offbeat", "Pair", "Roll"};
        return rhythms[std::min(3, static_cast<int>(coordinate(stepIndex(u)) * 4))];
    }
    if (selected(ctx) == Gesture::flip) {
        const int steps = horizontal ? 5 : 4;
        const int n = std::min(steps, 1 + static_cast<int>(coordinate(stepIndex(u)) * static_cast<float>(steps)));
        if (horizontal)
            return std::to_string(n) + " / 5";
        return std::to_string(n) + (n == 1 ? " beat" : " beats");
    }
    if (selected(ctx) == Gesture::stretch) {
        if (horizontal)
            return std::to_string(std::lround(6 + 54 * u)) + " ms";
        char buf[16];
        std::snprintf(buf, sizeof buf, "%.1fx", 1. + 6. * u);
        return buf;
    }
    return std::to_string(std::lround(u * 100)) + "%";
}

PerformanceMove reported(const BlockReport& r) {
    return {r.gesture != 0, static_cast<Gesture>(r.gesture), r.x, r.y, r.variant, r.performanceBeat == 15};
}

// The beat as the engine played it with Flip's drums on it, or nullptr. A phrase joined partway reports from the beat
// it was joined on, so a beat is found by its number and not by its place.
const BlockReport* flipped(const Context& ctx, int beat) {
    const auto& v = ctx.model.visuals();
    if (!v.cutting)
        return nullptr;
    const auto played = std::span(v.phrase.blocks).first(v.phrase.blockCount);
    const auto block = std::ranges::find(played, beat, &BlockReport::performanceBeat);
    return block != played.end() && block->drumCount > 0 ? &*block : nullptr;
}

Performance displayPlan(const Context& ctx, Params p) {
    if (p.flag(ParamId::playerLocal) && performanceOn(ctx)) {
        for (const auto& route : ctx.model.routesNow()) {
            if (route.source == ModSource::off)
                continue;
            const auto id = modDestInfo(route.dest).param;
            if (id >= ParamId::playerChance && id <= ParamId::playerY)
                p.set(id, ctx.model.played(static_cast<int>(id)));
        }
    }
    return performanceFrom(p);
}

PerformanceMove displayMove(const Context& ctx, const Performance& plan, int beat, std::uint32_t seed,
                            bool force = false, const PhrasePicture* drawn = nullptr) {
    const auto& v = ctx.model.visuals();
    const auto& r = v.phrase;
    if (v.cutting && r.blockCount > 0) {
        const auto& last = r.blocks[r.blockCount - 1u];
        const auto* block = last.performanceBeat == beat ? &last : nullptr;
        if (ctx.recording && ctx.writing && beat < r.blockCount &&
            r.blocks[static_cast<std::size_t>(beat)].performanceBeat == beat)
            block = &r.blocks[static_cast<std::size_t>(beat)];
        if (block && (block->gesture != 0 || !force))
            return reported(*block);
    }
    if (!performanceOn(ctx) || flagOf(ctx, ParamId::playerLocal)) {
        const auto& picture = drawn ? *drawn : forecaster(ctx).now(ctx);
        const auto& report = picture.phrase;
        // A past edit may have since been pinned or changed. Only use the forecast for future beats.
        const auto start = performanceOn(ctx) ? picture.planned : 0;
        for (int i = start; i < report.blockCount; ++i) {
            const auto& block = report.blocks[static_cast<std::size_t>(i)];
            if (block.performanceBeat == beat && (!force || block.gesture != 0))
                return reported(block);
        }
        if (!performanceOn(ctx))
            return performanceFrom(ctx.model.playedParams()).move(beat, seed);
    }
    return plan.move(beat, seed, force);
}

void setPins(Context& ctx, const std::array<int, 12>& pins) {
    auto& m = ctx.model;
    std::array<ParamId, 12> edited{};
    std::size_t n = 0;
    for (std::size_t i = 0; i < pins.size(); ++i) {
        const auto id = static_cast<ParamId>(static_cast<int>(ParamId::pin1) + static_cast<int>(i));
        const auto value = static_cast<float>(pins[i]);
        if (m.get(id) == value)
            continue;
        ctx.settle(id);
        m.begin(id);
        edited[n++] = id;
        m.set(id, value);
    }
    while (n)
        m.end(edited[--n]);
}

void pad(Page& p, Context& ctx, bool placement, ParamId x, ParamId y) {
    auto& g = p.display(placement ? 359.f : 630.f, 14.f, 250.f, 248.f);
    g.plotOnly = true;
    g.setInsets(12, 30, 12, 27);
    g.addHandle(hba::kit::handle(ctx.model, placement ? "Placement" : "Gesture", x, y));
    g.animate = [] { return false; };
    g.watch = [&ctx] { return ctx.model.get(ParamId::gesture); };
    g.onPaint = [&ctx, x, y, placement](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& s = shape(ctx);
        const auto left = graph.plotX(), top = graph.plotY(), w = graph.plotW(), h = graph.plotH();
        const float cx = graph.toX(ctx.model.get(x)), cy = graph.toY(ctx.model.get(y));
        const float one = std::max(1.f, graph.px(1.f));
        canvas.setColor(t.inkA(.035f));
        canvas.roundedRectangle(left, top, w, h, graph.px(4));
        for (int i = 1; i < 8; ++i) {
            const auto c = t.inkA(i == 4 ? .18f : i % 2 ? .045f : .09f);
            const float u = static_cast<float>(i) / 8.f;
            hline(canvas, left, graph.toY(u), w, one, c);
            vline(canvas, graph.toX(u), top, h, one, c);
        }
        hline(canvas, left, cy, w, one, t.accentA(.58f));
        vline(canvas, cx, top, h, one, t.accentA(.58f));
        canvas.setColor(t.accentA(.16f));
        const float r = graph.px(15.f);
        canvas.circle(cx - r, cy - r, r * 2);
        auto label = [&](float yPos, const std::string& a, const std::string& b) {
            text(canvas, ctx, a, left, yPos, w, graph.px(16), 11.5f, .78f, Weight::medium, visage::Font::kLeft);
            tabular(canvas, ctx, b, left, yPos, graph.px(16), 11.5f, .94f, Weight::semibold, visage::Font::kRight, w);
        };
        label(top - graph.px(24), placement ? "Y    End bias" : "Y    " + std::string(s.vertical),
              placement ? valueText(ctx, y) : axisValue(ctx, y, false));
        label(top + h + graph.px(8), placement ? "X    Chance" : "X    " + std::string(s.horizontal),
              placement ? valueText(ctx, x) : axisValue(ctx, x, true));
    };
}
} // namespace

static void setJoined(Context& c, ParamId id, float value) {
    if (c.model.get(id) == value)
        return;
    c.settle(id);
    c.model.beginJoined(id);
    c.model.set(id, value);
    c.model.end(id);
}

void switchPlayer(Context& c, bool on) {
    const bool leavingPads = flagOf(c, ParamId::padMode);
    const bool changeGesture = performanceOn(c) != on;
    if (!leavingPads && !changeGesture)
        return;
    c.writing = c.recording = false;
    const auto main = leavingPads ? ParamId::padMode : ParamId::gesture;
    c.settle(main);
    c.model.begin(main);
    if (leavingPads) {
        c.model.setPad(-1);
        c.model.set(ParamId::padMode, 0.f);
        // A manual pad bank holds the input dry between strokes. Leaving its
        // surface must immediately give the chosen cutter the transport.
        setJoined(c, ParamId::play, static_cast<float>(Play::always));
        setJoined(c, ParamId::hold, 0.f);
        c.cutTab = 0;
        c.setFocus(Focus::cut);
    }
    if (changeGesture) {
        const int last = choiceOf(c, ParamId::returnGesture);
        if (!on)
            setJoined(c, ParamId::returnGesture, c.model.get(ParamId::gesture));
        else if (last == 0)
            setJoined(c, ParamId::playerLocal, 1.f);
        const float value = on ? static_cast<float>(std::max(last, 1)) : 0.f;
        if (leavingPads)
            setJoined(c, ParamId::gesture, value);
        else
            c.model.set(ParamId::gesture, value);
    }
    c.model.end(main);
}

void selectGesture(Context& c, int index) {
    if (choiceOf(c, ParamId::gesture) == index + 1)
        return;
    const auto& s = shapes[static_cast<std::size_t>(index)];
    c.settle(ParamId::gesture);
    c.model.begin(ParamId::gesture);
    c.model.set(ParamId::gesture, static_cast<float>(index + 1));
    const bool local = flagOf(c, ParamId::playerLocal);
    setJoined(c, local ? ParamId::playerX : ParamId::macro3, s.x);
    setJoined(c, local ? ParamId::playerY : ParamId::macro4, s.y);
    c.model.end(ParamId::gesture);
}

void cycleBeat(Context& ctx, int beat) {
    if (beat % 4 == 0 || !performanceOn(ctx))
        return;
    const auto p = ctx.model.setValues();
    const auto id = pinId(beat);
    const int current = p.whole(id);
    const auto next = current == 0   ? encodePin(displayMove(ctx, displayPlan(ctx, p), beat,
                                                             static_cast<std::uint32_t>(p.whole(ParamId::seed)), true))
                      : current == 1 ? 0
                                     : 1;
    setOnce(ctx, id, static_cast<float>(next));
}

static std::string drumNames(const Context& ctx, const PerformanceMove& move, int beat) {
    constexpr std::array names{" hat", " kick", " snare", " kick with a snare"};
    std::string out;
    if (const auto* played = move.mode == Gesture::flip && move.active ? flipped(ctx, beat) : nullptr)
        for (std::size_t i = 0; i < played->drumCount; ++i)
            out += (i == 0 ? " to" : ",") + std::string(names[static_cast<std::size_t>(played->drums[i].drum)]);
    return out;
}

std::string beatName(const Context& ctx, int beat) {
    const auto p = ctx.model.setValues();
    const auto m = displayMove(ctx, displayPlan(ctx, p), beat, static_cast<std::uint32_t>(p.whole(ParamId::seed)));
    const auto pin = p.whole(pinId(beat));
    const auto summary = "Bar " + std::to_string(beat / 4 + 1) + ", beat " + std::to_string(beat % 4 + 1) + ", " +
                         (m.active ? std::string(choices::gestures[static_cast<std::size_t>(m.mode) + 1]) : "clean") +
                         drumNames(ctx, m, beat);
    if (!performanceOn(ctx))
        return summary;
    return summary + (pin == 0   ? ", automatic. Press to pin a move."
                      : pin == 1 ? ", fixed. Press to follow the seed."
                                 : ", pinned. Press to keep clean.");
}

void drawPerformance(visage::Canvas& canvas, const Context& ctx, const PhraseLayout& L, const PhrasePicture& picture) {
    const auto& t = ctx.theme;
    const auto p = ctx.model.setValues();
    const auto plan = displayPlan(ctx, p);
    const auto seed = static_cast<std::uint32_t>(p.whole(ParamId::seed));
    const float w = L.w / 16.f;
    const auto& v = ctx.model.visuals();
    const int now = picture.live ? static_cast<int>(v.position * 16. / L.units) : -1;
    for (int i = 0; i < 16; ++i) {
        const auto left = L.x + w * static_cast<float>(i);
        const bool down = i % 4 == 0;
        const auto pin = down || !performanceOn(ctx) ? 0 : p.whole(pinId(i));
        const auto m = displayMove(ctx, plan, i, seed, false, &picture);
        const auto x = left + ctx.px(2), width = w - ctx.px(4);
        const auto family = gestureFamily(m.mode);
        canvas.setColor(m.active ? tint(family, now == i ? .30f : .15f)
                                 : t.inkA(now == i ? .18f
                                          : down   ? .086f
                                                   : .035f));
        canvas.roundedRectangle(x, L.y + ctx.px(2), width, L.h - ctx.px(4), ctx.px(4));
        if (down)
            caps(canvas, ctx, "BAR " + std::to_string(i / 4 + 1), x, L.y - ctx.px(15), ctx.px(12), .55f, 8.5f);
        const std::string label =
            m.active ? std::string(choices::gestures[static_cast<std::size_t>(m.mode) + 1]) : "Clean";
        text(canvas, ctx, std::to_string(i % 4 + 1), x, L.y + ctx.px(13), width, ctx.px(14), 11, .52f, Weight::medium,
             visage::Font::kCenter);
        text(canvas, ctx, label, x, L.y + ctx.px(41), width, ctx.px(18), 11.5f, m.active ? 1.f : .58f, Weight::semibold,
             visage::Font::kCenter, m.active && now != i ? tint(family) : t.ink);
        if (m.active)
            hline(canvas, x + ctx.px(6), L.y + ctx.px(3), width - ctx.px(12), ctx.px(2), tint(family, .88f));
        if (const auto* played = m.active && m.mode == Gesture::flip ? flipped(ctx, i) : nullptr)
            for (std::size_t d = 0; d < played->drumCount; ++d) {
                const auto& drum = played->drums[d];
                constexpr std::array letters{"H", "K", "S", "S"};
                const float at = left + w * drum.at;
                vline(canvas, at, L.y + ctx.px(61), ctx.px(12), ctx.px(1), tint(family, .55f));
                text(canvas, ctx, letters[static_cast<std::size_t>(drum.drum)], at + ctx.px(1), L.y + ctx.px(61),
                     ctx.px(10), ctx.px(12), 8.5f, drum.drum == Drum::other ? .6f : 1.f, Weight::semibold,
                     visage::Font::kLeft);
            }
        if (pin || down)
            caps(canvas, ctx, down ? "HOME" : "PIN", x, L.y + ctx.px(76), ctx.px(12), pin ? .92f : .42f, 8.5f,
                 visage::Font::kCenter, width);
        if (pin)
            hline(canvas, x + ctx.px(6), L.y + L.h - ctx.px(5), width - ctx.px(12), ctx.px(2), t.accent);
    }
    if (picture.live)
        vline(canvas, L.unitX(v.position), L.y, L.inY + L.inH - L.y, ctx.px(1.5f), t.accent);
}

void tickWrite(Context& c) {
    if (!c.writing)
        return;
    const auto& v = c.model.visuals();
    const auto& r = v.phrase;
    if (!performanceOn(c) || c.model.presetName() != c.writePreset) {
        c.writing = false;
        return;
    }
    if (!v.cutting || !r.blockCount || r.blocks[0].performanceBeat != 0 || r.startUnits != 0) {
        c.recording = false;
        return;
    }
    // One increment per phrase start and one per planned beat, even when Live loops to the same bar.
    c.recording = r.serial - r.blockCount != c.armedPass;
    if (!c.recording || r.blockCount != 16)
        return;
    std::array<int, 12> pins{};
    for (int i = 0; i < 16; ++i) {
        const auto& block = r.blocks[static_cast<std::size_t>(i)];
        if (block.performanceBeat != i)
            return;
        if (i % 4)
            pins[static_cast<std::size_t>((i / 4) * 3 + i % 4 - 1)] = encodePin(reported(block));
    }
    setPins(c, pins);
    c.writing = false;
}

std::unique_ptr<Page> performancePage(Context& ctx, Gesture classic, bool local) {
    const bool splice = classic == Gesture::tape;
    const bool standalone = classic != Gesture::phrase;
    const auto chance = splice       ? ParamId::spliceChance
                        : standalone ? ParamId::flipChance
                        : local      ? ParamId::playerChance
                                     : ParamId::macro1;
    const auto end = splice       ? ParamId::spliceEnd
                     : standalone ? ParamId::flipEnd
                     : local      ? ParamId::playerEnd
                                  : ParamId::macro2;
    const auto horizontal = splice       ? ParamId::splicePattern
                            : standalone ? ParamId::flipPattern
                            : local      ? ParamId::playerX
                                         : ParamId::macro3;
    const auto vertical = splice       ? ParamId::spliceBrake
                          : standalone ? ParamId::flipReach
                          : local      ? ParamId::playerY
                                       : ParamId::macro4;
    auto page = std::make_unique<Page>(
        ctx, "FOUR BARS", [&ctx, standalone] { return name(ctx, standalone ? ParamId::procedure : ParamId::gesture); });
    auto& p = *page;
    cutTabs(p, ctx, false);
    if (splice)
        p.tokens(ParamId::tapeLayout, "TAPE", 11.f, 12.f);
    p.setRole(splice       ? "Repeat the front of each chosen beat. Brake bends the copy after its first 24 ms."
              : standalone ? "Keep the first hit of each beat. Use the pads to change which slices land in between."
                           : "Tap a beat to pin its move. Tap again for clean, then again to follow the seed.");
    pad(p, ctx, true, chance, end);
    pad(p, ctx, false, horizontal, vertical);
    auto& write = p.own<hba::kit::TextButton>(ctx, "Write next pass", [&ctx] {
        const auto& v = ctx.model.visuals();
        ctx.writing = !ctx.writing;
        ctx.recording = false;
        ctx.armedPass = v.phrase.serial - v.phrase.blockCount;
        ctx.writePreset = ctx.model.presetName();
    });
    auto& clear = p.own<hba::kit::TextButton>(ctx, "Clear pins", [&ctx] {
        ctx.writing = false;
        setPins(ctx, {});
    });
    auto& detail = p.own<hba::kit::TextButton>(ctx, "Sampler FX", [&ctx] {
        ctx.glitchTab = 2;
        ctx.setFocus(Focus::glitch);
    });
    auto& seed = p.own<hba::kit::TextButton>(ctx, "New seed", [&ctx] { ctx.model.reseed(); });
    auto& hits = p.own<hba::kit::TokenRow>(ctx, static_cast<int>(ParamId::flipHits), 11.f, 12.f, 23.f);
    write.setVisible(!standalone);
    clear.setVisible(!standalone);
    p.place(hits, kLeftX, 136, 284, 23);
    p.place(write, 60, 166, 150, 28);
    p.place(clear, 216, 166, 110, 28);
    p.place(seed, 60, 207, 128, 28);
    p.place(detail, 194, 207, 132, 28);
    p.valueAt(chance, "CHANCE", 0, 0);
    p.valueAt(end, "END BIAS", 1, 0);
    auto& x = p.valueAt(horizontal, "SHAPE", 0, 1);
    auto& y = p.valueAt(vertical, "DEPTH", 1, 1);
    p.valueAt(ParamId::seed, "SEED", 0, 2);
    p.valueAt(ParamId::mix, "MIX", 1, 2);
    auto& quantize = p.own<hba::kit::Chooser>(ctx, static_cast<int>(ParamId::quantize), "LETS GO");
    auto& latch = p.own<hba::kit::Toggle>(ctx, static_cast<int>(ParamId::latch), "Latch");
    p.place(quantize, kLeftX, 247, 145, 20);
    p.place(latch, kLeftX + 160, 247, 110, 20);
    p.onTick = [&ctx, &hits, &quantize, &latch, &write, &clear, standalone, &x, &y, previous = -1]() mutable {
        const auto i = choiceOf(ctx, ParamId::gesture);
        if ((i == 0) != standalone)
            return false;
        const auto& s = shape(ctx);
        const bool held = choiceOf(ctx, ParamId::play) == static_cast<int>(Play::held);
        quantize.setVisible(held);
        latch.setVisible(held);
        hits.setVisible(selected(ctx) == Gesture::flip);
        write.setLabel(!ctx.writing ? "Write next pass" : ctx.recording ? "Recording · Cancel" : "Armed · Cancel");
        write.setActive(ctx.writing);
        const auto plan = performanceFrom(ctx.model.setValues());
        clear.setEnabled(ctx.writing ||
                         std::any_of(plan.pins.begin(), plan.pins.end(), [](int pin) { return pin != 0; }));
        if (i == previous)
            return false;
        previous = i;
        x.setLabel(s.horizontal);
        y.setLabel(s.vertical);
        return true;
    };
    p.onDraw = [&ctx, standalone, local](visage::Canvas& canvas) {
        if (!standalone)
            text(canvas, ctx, local ? "Independent pads · Assign macros in Matrix" : "Pad automation · Macros 1–4",
                 ctx.px(kRightX), ctx.px(248), ctx.px(kRightW), ctx.px(16), 10.5f, .60f, Weight::medium);
        const std::string hint(shape(ctx).help);
        const auto split = hint.find(". ");
        text(canvas, ctx, hint.substr(0, split + 1), ctx.px(kRightX), ctx.px(204), ctx.px(kRightW), ctx.px(17), 10.8f,
             .78f);
        text(canvas, ctx, hint.substr(split + 2), ctx.px(kRightX), ctx.px(223), ctx.px(kRightW), ctx.px(17), 10.8f,
             .65f);
    };
    return page;
}

} // namespace lc::ui
