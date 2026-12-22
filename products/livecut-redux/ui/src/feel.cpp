// SPDX-License-Identifier: GPL-3.0-or-later
// How late each sixteenth of a bar is played: where Swing puts it, where the break has it, and where the cut lands.
#include "feel.h"
#include "cut_colours.h"
#include "performance.h"

#include <hba/kit/controls.h>

#include <visage/graphics.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace lc::ui {

namespace {
using livecut::engine::FeelGrid;
using livecut::engine::Humanise;
using livecut::engine::SwingGrid;

// Beats after the straight place: what the break may play early, up to the most Swing and Humanise can add.
constexpr Axis kLate{-.115f, .3f};
constexpr float kLabels = .1f;    // the plot's left end, for the scale
constexpr std::size_t kSwung = 2; // the first off-beat eighth, where Swing's handle sits

struct Feel {
    FeelGrid grid; // as it plays
    BreakTiming timing;
    std::size_t steps = 16;
    std::int64_t bar = 0;
    double beatsPerBar = 4, bpm = 120, swing = 50, groove = 0;
    Humanise humanise;

    double at(std::size_t step) const { return .25 * static_cast<double>(step); }
    double swung(std::size_t step) const {
        return SwingGrid::toPhysical(at(step), beatsPerBar, swing).value_or(at(step)) - at(step);
    }
    std::optional<double> played(std::size_t step) const {
        return timing.heard[step] ? std::optional(timing.late[step]) : std::nullopt;
    }
    double cut(std::size_t step) const { return grid.playedAt(at(step), bar) - at(step); }
    double ms(double beats) const { return beats * 60000 / bpm; }
};

double percent(const Params& played, ParamId id) { return static_cast<double>(played[id]); }

Feel feelOf(const Context& ctx, const Params& played) {
    const auto& v = ctx.model.visuals();
    Feel f;
    f.timing = v.breakTiming;
    f.beatsPerBar = v.beatsPerBar;
    f.bpm = v.bpm;
    f.steps = FeelGrid::stepsIn(v.beatsPerBar);
    f.swing = 100 * percent(played, ParamId::swing);
    f.groove = percent(played, ParamId::cutGroove);
    // The four-bar player cuts on the beat, and only the drums Flip lays there are humanised.
    f.humanise = {fourBarGrid(ctx) ? 0 : percent(played, ParamId::humanise),
                  static_cast<std::uint32_t>(played.whole(ParamId::seed))};
    if (v.playing)
        f.bar = v.phrase.bar +
                static_cast<std::int64_t>(std::floor((v.hostPpq - v.phrase.startPpq) / v.beatsPerBar + 1e-6));
    f.grid.set({f.swing, f.groove, f.humanise, 0}, f.timing, f.beatsPerBar, f.bar);
    return f;
}

Feel feelOf(const Context& ctx) { return feelOf(ctx, ctx.model.playedParams()); }

// The step where the break is furthest from Swing, for Groove's handle: a later one first, so that it climbs as it is
// turned up. 0: the break plays everything too near Swing to drag between them.
std::size_t telling(const Feel& f) {
    std::size_t best = 0;
    double furthest = .02;
    for (std::size_t i = 1; i < f.steps; ++i) {
        if (const auto late = f.played(i); late && i != kSwung) {
            const double apart = *late - f.swung(i), weight = apart > 0 ? 2 * apart : -apart;
            if (weight > furthest) {
                furthest = weight;
                best = i;
            }
        }
    }
    return best;
}

std::string milliseconds(double ms) {
    if (std::abs(ms) < .5)
        return "on the grid";
    std::array<char, 32> out{};
    std::snprintf(out.data(), out.size(), "%.0f ms %s", std::abs(ms), ms > 0 ? "late" : "early");
    return out.data();
}

std::string place(std::size_t step) {
    constexpr std::array parts{"", " e", " and", " a"};
    return std::to_string(step / 4 + 1) + parts[step % 4];
}

float columnUnit(const Feel& f, std::size_t step) {
    return kLabels + (1 - kLabels) * (static_cast<float>(step) + .5f) / static_cast<float>(f.steps);
}

} // namespace

FeelGrid feelGrid(const Context& ctx) { return feelOf(ctx).grid; }

std::unique_ptr<Page> feelPage(Context& ctx, bool player) {
    auto page = std::make_unique<Page>(ctx, "CUT", [&ctx] {
        const bool groove = ctx.model.get(ParamId::cutGroove) > 0, loose = ctx.model.get(ParamId::humanise) > 0;
        return std::string(groove && loose ? "Grooved, loose" : groove ? "Grooved" : loose ? "Loose" : "On the grid");
    });
    Page& p = *page;
    cutTabs(p, ctx, !player);
    p.setRole(player ? "Groove lines the beats and Flip’s drums up with the break. Humanise loosens Flip’s drums."
                     : "Groove lines the cuts up with how the break is played. Humanise loosens them.");

    auto& g = p.display();
    g.setInsets(10.0f, 20.0f, 10.0f, 18.0f);
    g.watch = [&ctx] {
        const Feel f = feelOf(ctx);
        Key k;
        for (std::size_t i = 0; i < f.steps; ++i) {
            k(f.timing.heard[i] ? f.timing.late[i] : 9.);
            k(f.cut(i));
        }
        k(f.swing);
        k(f.bpm);
        return k.asFloat();
    };
    g.animate = [] { return false; };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const Feel f = feelOf(ctx);
        std::vector<hba::kit::GridLine> ms;
        // Lines far enough apart to read at any tempo.
        constexpr std::array spacings{10, 25, 50, 100, 200, 500};
        const auto wide = std::ranges::find_if(spacings, [&](int gap) { return gap * f.bpm / 60000 >= .06; });
        const int gap = wide != spacings.end() ? *wide : spacings.back();
        for (int at = -10 * gap; at <= 10 * gap; at += gap)
            if (const auto late = static_cast<float>(at * f.bpm / 60000); late >= kLate.min && late <= kLate.max)
                ms.push_back(
                    {late, at == 0 ? "0 ms" : (at > 0 ? "+" : "\xe2\x88\x92") + std::to_string(std::abs(at)), at == 0});
        std::vector<hba::kit::GridLine> beats;
        for (std::size_t i = 0; i < f.steps; i += 4)
            beats.push_back({columnUnit(f, i), std::to_string(i / 4 + 1)});
        hba::kit::drawGrid(canvas, graph, {0.f, 1.f}, beats, kLate, ms);
        hba::kit::drawCaption(canvas, graph, "HOW LATE EACH SIXTEENTH PLAYS");

        const auto& t = ctx.theme;
        const float one = std::max(1.f, graph.px(1.f)), half = .29f * graph.plotW() / static_cast<float>(f.steps);
        const auto y = [&](double late) { return graph.toY(kLate.unit(static_cast<float>(late))); };
        const float zero = y(0);
        for (std::size_t i = 0; i < f.steps; ++i) {
            const float x = graph.toX(columnUnit(f, i));
            if (const double late = f.swung(i); late > 0)
                hba::kit::hline(canvas, x - half, y(late), 2 * half, one, t.inkA(.34f));
            const float at = y(f.cut(i));
            canvas.setColor(t.accentA(.22f));
            canvas.rectangle(x - half, std::min(at, zero), 2 * half, std::abs(at - zero));
            hba::kit::hline(canvas, x - half, at, 2 * half, 2 * one, t.accent);
            if (const auto late = f.played(i)) {
                const float r = graph.px(3.2f);
                canvas.setColor(tint(Family::repeat));
                canvas.ring(x - r, y(*late) - r, 2 * r, std::max(1.f, graph.px(1.3f)));
            }
        }
        // What each mark is, over the plot's right end.
        float right = graph.toX(1.f);
        const auto key = [&](const char* label, unsigned argb) {
            const float w = hba::kit::textWidth(ctx, label, 9.f, Weight::medium);
            text(canvas, ctx, label, right - w, graph.plotY() - graph.px(17.f), w + one, graph.px(12.f), 9.f, .6f,
                 Weight::medium);
            canvas.setColor(argb);
            canvas.circle(right - w - graph.px(10.f), graph.plotY() - graph.px(14.f), graph.px(5.f));
            right -= w + graph.px(24.f);
        };
        key("Cuts", t.accent);
        key("The break", tint(Family::repeat));
        if (f.swing > 50)
            key("Swing", t.inkA(.45f));
    };
    g.describe = [&ctx](visage::Point u) -> std::string {
        const Feel f = feelOf(ctx);
        const float along = std::max(0.f, (u.x - kLabels) / (1 - kLabels));
        const auto step = std::min(f.steps - 1, static_cast<std::size_t>(along * static_cast<float>(f.steps)));
        const auto late = f.played(step);
        return place(step) + "  \xc2\xb7  the break " + (late ? milliseconds(f.ms(*late)) : "plays nothing here") +
               ", cuts " + milliseconds(f.ms(f.cut(step)));
    };

    // A handle's ring is at the value as set, which is what dragging it stores; its dot at the value as it plays.
    const auto handle = [&](ParamId id, const char* label, std::size_t (*stepOf)(const Feel&),
                            double (*lateAt)(const Feel&, std::size_t)) {
        Graph::Handle h;
        h.name = label;
        h.y = static_cast<int>(id);
        h.place = [&ctx, stepOf, lateAt](bool played) {
            const Feel set = feelOf(ctx, ctx.model.setValues());
            const auto step = stepOf(set);
            const double late = lateAt(played ? feelOf(ctx) : set, step);
            return visage::Point{columnUnit(set, step), kLate.unit(static_cast<float>(late))};
        };
        h.grabOnly = true;
        return h;
    };
    auto swing = handle(
        ParamId::swing, "Swing", [](const Feel&) { return kSwung; },
        [](const Feel& f, std::size_t step) { return f.swung(step); });
    swing.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::swing, .5f + std::clamp(kLate.value(u.y), 0.f, .25f));
    };
    swing.shown = [&ctx] { return FeelGrid::stepsIn(ctx.model.visuals().beatsPerBar) > kSwung; };
    g.addHandle(std::move(swing));
    auto groove = handle(ParamId::cutGroove, "Groove", telling, [](const Feel& f, std::size_t step) {
        return f.swung(step) + f.groove * (f.played(step).value_or(0) - f.swung(step));
    });
    groove.pick = [&ctx](visage::Point u) {
        const Feel f = feelOf(ctx, ctx.model.setValues());
        if (const auto step = telling(f); step != 0) {
            const double apart = *f.played(step) - f.swung(step);
            ctx.model.set(ParamId::cutGroove,
                          static_cast<float>(
                              std::clamp((static_cast<double>(kLate.value(u.y)) - f.swung(step)) / apart, 0., 1.)));
        }
    };
    groove.shown = [&ctx] { return telling(feelOf(ctx, ctx.model.setValues())) != 0; };
    g.addHandle(std::move(groove));

    p.valueAt(ParamId::swing, "SWING", 0, 0);
    p.valueAt(ParamId::cutGroove, "GROOVE", 1, 0);
    p.valueAt(ParamId::humanise, "HUMANISE", 0, 1);
    if (!player)
        p.valueAt(ParamId::accent, "ACCENT", 1, 1);
    return page;
}

void cutTabs(Page& p, Context& ctx, bool phrase) {
    if (phrase) {
        p.setTabs({"Mode", "Phrase", "Feel"}, [&ctx] { return ctx.cutTab; }, [&ctx](int i) { ctx.cutTab = i; });
        return;
    }
    p.setTabs({"Mode", "Feel"}, [&ctx] { return ctx.cutTab == 2 ? 1 : 0; }, [&ctx](int i) { ctx.cutTab = 2 * i; });
}

} // namespace lc::ui
