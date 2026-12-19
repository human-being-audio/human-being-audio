// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The deck: the page of whatever is in focus. Every page follows the studio's grammar (hba/kit/page.h): its choices
// down the left, a picture of what that part does in the centre (drawn from the engine's own functions, with what the
// drums play with: resolveBar and buildDensityMap, swingBeat, applyDynamics), and its values compact on the right.
#include "grid_edit.h"
#include "kit_pages.h"
#include "panels.h"
#include "pictures.h"
#include "played.h"

#include "cl/hits.h"
#include "cl/resolve.h"

#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/play.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace cl::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::GridLine;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::kRightW;
using hba::kit::kRightX;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

// Groove: Density, Swing and Dynamics, each a picture you play.

using grid::Ladder;
float hitsAt(const Ladder& l, float d) { return grid::ladderHitsAt(l, d); }

Graph& densityGraph(Page& p, Context& ctx) {
    Graph& g = p.display(kCentreX, 30.0f, kCentreW, kPlotH - 16.0f);
    g.setInsets(34.0f, 22.0f, 10.0f, 22.0f);
    const Axis x{0.0f, 1.0f};
    // The ladder is cached: rebuilt when the pattern or the scene changes.
    struct Cache {
        float key = -1.0f;
        Ladder ladder;
    };
    auto cache = std::make_shared<Cache>();
    const auto ladder = [&ctx, cache]() -> const Ladder& {
        const Pattern& pattern = ctx.pattern();
        const Playing p = playingValues(ctx);
        std::uint32_t h = 2166136261u;
        for (const auto& lane : pattern.lanes)
            for (const auto& s : lane.steps)
                h = (h ^ (static_cast<std::uint32_t>(s.velocity) | (static_cast<std::uint32_t>(s.layer) << 8u) |
                          (static_cast<std::uint32_t>(s.ratchet) << 10u) | (s.flam ? 1u << 13u : 0u))) *
                    16777619u;
        for (const auto& lane : pattern.lanes)
            h = (h ^ (static_cast<std::uint32_t>(lane.length) | (lane.muted ? 256u : 0u) | (lane.solo ? 512u : 0u))) *
                16777619u;
        const float key = static_cast<float>(h % 1000003u) + static_cast<float>(pattern.bars) * 0.5f +
                          static_cast<float>(ctx.scene()) * 0.25f + p.dynamics * 0.37f + p.velocity * 0.59f;
        if (key != cache->key) {
            cache->key = key;
            cache->ladder = grid::densityLadder(pattern, ctx.model.groove().maps[static_cast<std::size_t>(ctx.scene())],
                                                p.dynamics, p.velocity);
        }
        return cache->ladder;
    };
    g.watch = [ladder, cache] {
        const Ladder& l = ladder(); // rebuilt when what it reads has changed
        return cache->key + l.most * 0.29f;
    };
    g.onPaint = [&ctx, ladder, x](visage::Canvas& canvas, Graph& gr) {
        const auto& t = ctx.theme;
        const Ladder& l = ladder();
        const Axis y{0.0f, l.most * 1.08f};
        std::vector<GridLine> xs{{0.0f, "0%"}, {0.25f, "25%"}, {0.5f, "50%", true}, {0.75f, "75%"}, {1.0f, "100%"}};
        std::vector<GridLine> ys;
        for (float hits = 0.0f; hits <= l.most; hits += l.most > 24.0f ? 8.0f : 4.0f)
            ys.push_back({hits, std::to_string(static_cast<int>(hits))});
        // Where the layers come in: Groove up to 50%, Detail above it.
        canvas.setColor(t.inkA(0.025f));
        canvas.rectangle(gr.toX(0.5f), gr.plotY(), gr.toX(1.0f) - gr.toX(0.5f), gr.plotH());
        hba::kit::drawGrid(canvas, gr, x, xs, y, ys);
        caps(canvas, ctx, "Groove comes in", gr.toX(0.0f), gr.toY(0.0f) - gr.px(16.0f), gr.px(12.0f), 0.42f, 8.5f,
             visage::Font::kCenter, gr.toX(0.5f) - gr.toX(0.0f));
        caps(canvas, ctx, "Detail comes in", gr.toX(0.5f), gr.toY(0.0f) - gr.px(16.0f), gr.px(12.0f), 0.42f, 8.5f,
             visage::Font::kCenter, gr.toX(1.0f) - gr.toX(0.5f));
        // The staircase: hits a bar as Density rises, each step one hit (or a ratchet's or flam's worth) arriving.
        const float line = std::max(1.0f, gr.px(1.5f));
        for (std::size_t i = 0; i < l.at.size(); ++i) {
            const float x0 = gr.toX(x.unit(l.at[i]));
            const float x1 = gr.toX(i + 1 < l.at.size() ? x.unit(l.at[i + 1]) : 1.0f);
            const float yy = gr.toY(y.unit(l.hits[i]));
            canvas.setColor(t.accentA(0.1f));
            canvas.rectangle(x0, yy, x1 - x0, gr.toY(0.0f) - yy);
            canvas.setColor(t.accent);
            canvas.rectangle(x0, yy - line * 0.5f, x1 - x0 + line, line);
            if (i > 0) {
                const float prev = gr.toY(y.unit(l.hits[i - 1]));
                canvas.rectangle(x0 - line * 0.5f, std::min(prev, yy), line, std::abs(prev - yy) + line * 0.5f);
                canvas.setColor(t.inkA(0.5f));
                canvas.rectangle(x0 - line * 0.5f, gr.toY(0.0f) - gr.px(5.0f), line, gr.px(5.0f));
            }
        }
        const Playing p = playingValues(ctx);
        char caption[64];
        std::snprintf(caption, sizeof caption, "Hits a bar  ·  %d at %d%%",
                      static_cast<int>(std::lround(hitsAt(l, p.density))),
                      static_cast<int>(std::lround(p.density * 100.0f)));
        hba::kit::drawCaption(canvas, gr, caption);
    };
    auto handle = hba::kit::handleX(ctx.model, "Density", ParamId::density);
    handle.place = [&ctx, ladder, x](bool played) {
        const float d = played ? ctx.model.played(static_cast<int>(ParamId::density)) : ctx.model.get(ParamId::density);
        const Ladder& l = ladder();
        return visage::Point{x.unit(d), hitsAt(l, d) / (l.most * 1.08f)};
    };
    handle.pick = [&ctx](visage::Point u) { ctx.model.set(ParamId::density, std::clamp(u.x, 0.0f, 1.0f)); };
    g.addHandle(std::move(handle));
    g.describe = [ladder](visage::Point u) {
        const Ladder& l = ladder();
        const float d = std::clamp(u.x, 0.0f, 1.0f);
        char out[96];
        std::snprintf(out, sizeof out, "At %d%%: %.0f hits a bar", static_cast<int>(std::lround(d * 100.0f)),
                      static_cast<double>(hitsAt(l, d)));
        std::string said = out;
        for (std::size_t i = 0; i < l.at.size(); ++i)
            if (l.at[i] > d + 1.0e-6f) {
                std::snprintf(out, sizeof out, " · the next arrives at %d%%",
                              static_cast<int>(std::ceil(l.at[i] * 100.0f - 1.0e-3f)));
                said += out;
                break;
            }
        return said;
    };
    return g;
}

// Swing: where each sixteenth of a beat plays. Straight is the diagonal; the second and fourth sixteenths move late
// by Swing x 1/8 beat (67% a triplet, 100% dotted). Drag the second sixteenth.
Graph& swingGraph(Page& p, Context& ctx) {
    Graph& g = p.display(kCentreX, 30.0f, kCentreW, kPlotH - 16.0f);
    g.setInsets(40.0f, 22.0f, 10.0f, 22.0f);
    const Axis axis{0.0f, 1.0f};
    auto played = std::make_shared<Trace>();
    auto ghost = std::make_shared<Trace>();
    g.onPaint = [&ctx, axis, played, ghost](visage::Canvas& canvas, Graph& gr) {
        const auto& t = ctx.theme;
        const Playing p = playingValues(ctx);
        const std::vector<GridLine> xs{{0.0f, "1", true}, {0.25f, "e"}, {0.5f, "+"}, {0.75f, "a"}, {1.0f, "2", true}};
        const std::vector<GridLine> ys{{0.0f, "0"},   {0.25f, "1/16"}, {1.0f / 3.0f, "1/8T"},
                                       {0.5f, "1/8"}, {0.75f, "3/16"}, {1.0f, "1 beat"}};
        hba::kit::drawGrid(canvas, gr, axis, xs, axis, ys);
        std::array<float, 97> line{}, straight{};
        for (std::size_t i = 0; i < line.size(); ++i) {
            const double b = static_cast<double>(i) / 96.0;
            line[i] = static_cast<float>(swingBeat(b, static_cast<double>(p.swing)));
            straight[i] = static_cast<float>(b);
        }
        ghost->set(straight, 0.0f, 1.0f);
        ghost->draw(canvas, gr, Look::ghost);
        played->set(line, 0.0f, 1.0f);
        played->draw(canvas, gr, Look::light, 0.0f);
        // Each sixteenth where it plays.
        for (int s = 0; s < 4; ++s) {
            const double b = static_cast<double>(s) * 0.25;
            const float at = static_cast<float>(swingBeat(b, static_cast<double>(p.swing)));
            canvas.setColor(s % 2 == 0 ? t.inkA(0.85f) : t.accent);
            canvas.circle(gr.toX(static_cast<float>(b)) - gr.px(3.5f), gr.toY(at) - gr.px(3.5f), gr.px(7.0f));
        }
        const auto& v = ctx.model.visuals();
        const double lateMs = 0.125 * static_cast<double>(p.swing) * 60000.0 / (std::max(20.0, v.bpm) * p.rate);
        char caption[80];
        std::snprintf(caption, sizeof caption, "One beat as played  ·  off-beat 16ths %.1f ms late", lateMs);
        hba::kit::drawCaption(canvas, gr, caption);
    };
    auto handle = hba::kit::handleY(ctx.model, "Swing", ParamId::swing);
    handle.place = [&ctx](bool live) {
        const float s = live ? ctx.model.played(static_cast<int>(ParamId::swing)) : ctx.model.get(ParamId::swing);
        return visage::Point{0.25f, static_cast<float>(swingBeat(0.25, static_cast<double>(s)))};
    };
    handle.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::swing, std::clamp((u.y - 0.25f) / 0.125f, 0.0f, 1.0f));
    };
    g.addHandle(std::move(handle));
    g.watch = [&ctx] {
        const Playing p = playingValues(ctx);
        return p.swing * 7.0f + static_cast<float>(p.rate) * 3.0f +
               static_cast<float>(ctx.model.visuals().bpm) * 0.001f;
    };
    g.describe = [&ctx](visage::Point u) {
        const Playing p = playingValues(ctx);
        const double b = std::clamp(static_cast<double>(u.x), 0.0, 1.0);
        const double at = swingBeat(b, static_cast<double>(p.swing));
        const auto& v = ctx.model.visuals();
        const double ms = (at - b) * 60000.0 / (std::max(20.0, v.bpm) * p.rate);
        char out[96];
        std::snprintf(out, sizeof out, "%.3f beat plays at %.3f · %.1f ms late", b, at, ms);
        return std::string(out);
    };
    return g;
}

// The written velocity the Dynamics handle sits on at Velocity `level`: as loud as can be while the line there stays
// inside 1..127 for every Dynamics (0.5 to 1.5 times its distance from 64); below 64 when Velocity is too high for
// any loud one to fit.
float dynamicsAnchor(float level) {
    const float l = std::max(0.05f, level);
    const float high = std::min(118.0f, 64.0f + (127.0f / l - 64.0f) / 1.5f);
    return high >= 80.0f ? std::floor(high) : 24.0f;
}

// Dynamics and Velocity: what each written velocity plays at. Dynamics turns the contrast about 64; Velocity scales
// it all. The pattern's own velocities sit on the line.
Graph& dynamicsGraph(Page& p, Context& ctx) {
    Graph& g = p.display(kCentreX, 30.0f, kCentreW, kPlotH - 16.0f);
    g.setInsets(34.0f, 22.0f, 10.0f, 22.0f);
    const Axis vel{1.0f, 127.0f};
    auto played = std::make_shared<Trace>();
    auto ghost = std::make_shared<Trace>();
    g.onPaint = [&ctx, vel, played, ghost](visage::Canvas& canvas, Graph& gr) {
        const auto& t = ctx.theme;
        const Playing p = playingValues(ctx);
        const std::vector<GridLine> lines{
            {1.0f, "1"}, {32.0f, "32"}, {64.0f, "64", true}, {96.0f, "96"}, {127.0f, "127"}};
        hba::kit::drawGrid(canvas, gr, vel, lines, vel, lines);
        std::array<float, 127> line{}, straight{};
        for (std::size_t i = 0; i < line.size(); ++i) {
            line[i] = static_cast<float>(applyDynamics(static_cast<int>(i) + 1, p.dynamics, p.velocity));
            straight[i] = static_cast<float>(i + 1);
        }
        ghost->set(straight, 1.0f, 127.0f);
        ghost->draw(canvas, gr, Look::ghost);
        played->set(line, 1.0f, 127.0f);
        played->draw(canvas, gr, Look::light, 0.0f);
        // The edited scene's written velocities.
        std::array<int, 128> count{};
        const Pattern& pattern = ctx.pattern();
        for (const auto& lane : pattern.lanes)
            for (int s = 0; s < patternSteps(pattern); ++s)
                if (lane.steps[static_cast<std::size_t>(s)].on())
                    ++count[lane.steps[static_cast<std::size_t>(s)].velocity];
        for (int v = 1; v < 128; ++v) {
            if (count[static_cast<std::size_t>(v)] == 0)
                continue;
            const float x = gr.toX(vel.unit(static_cast<float>(v)));
            const float y = gr.toY(vel.unit(static_cast<float>(applyDynamics(v, p.dynamics, p.velocity))));
            const float d =
                gr.px(5.0f + std::min(5.0f, std::sqrt(static_cast<float>(count[static_cast<std::size_t>(v)]))));
            canvas.setColor(t.inkA(0.9f));
            canvas.circle(x - d * 0.5f, y - d * 0.5f, d);
        }
        hba::kit::drawCaption(canvas, gr, "Written velocity, and what it plays at");
    };
    // Velocity: the line's height at 64. Dynamics: its height at 127, for the Velocity set.
    auto level = hba::kit::handleY(ctx.model, "Velocity", ParamId::velocity);
    level.place = [&ctx, vel](bool live) {
        const float l = live ? ctx.model.played(static_cast<int>(ParamId::velocity)) : ctx.model.get(ParamId::velocity);
        return visage::Point{vel.unit(64.0f), vel.unit(64.0f * l)};
    };
    level.pick = [&ctx, vel](visage::Point u) {
        ctx.model.set(ParamId::velocity, std::clamp(vel.value(u.y) / 64.0f, 0.0f, 2.0f));
    };
    g.addHandle(std::move(level));
    // Dynamics: the line's height at a written velocity it can reach over Dynamics' whole travel at this Velocity
    // (anchorOf), set against set and played against played, so a drag lands where it is drawn.
    auto contrast = hba::kit::handleY(ctx.model, "Dynamics", ParamId::dynamics);
    contrast.place = [&ctx, vel](bool live) {
        const float d = live ? ctx.model.played(static_cast<int>(ParamId::dynamics)) : ctx.model.get(ParamId::dynamics);
        const float l = live ? ctx.model.played(static_cast<int>(ParamId::velocity)) : ctx.model.get(ParamId::velocity);
        const float w = dynamicsAnchor(l);
        return visage::Point{vel.unit(w), vel.unit((64.0f + (w - 64.0f) * (0.5f + d)) * l)};
    };
    contrast.pick = [&ctx, vel](visage::Point u) {
        const float l = std::max(0.05f, ctx.model.get(ParamId::velocity));
        const float w = dynamicsAnchor(l);
        ctx.model.set(ParamId::dynamics, std::clamp((vel.value(u.y) / l - 64.0f) / (w - 64.0f) - 0.5f, 0.0f, 1.0f));
    };
    g.addHandle(std::move(contrast));
    g.watch = [&ctx] { return grooveKey(ctx); }; // the played Dynamics and Velocity, and the written velocities
    g.describe = [&ctx, vel](visage::Point u) {
        const Playing p = playingValues(ctx);
        const int v = std::clamp(static_cast<int>(std::lround(vel.value(u.x))), 1, 127);
        return "Written " + std::to_string(v) + " plays at " + std::to_string(applyDynamics(v, p.dynamics, p.velocity));
    };
    return g;
}

std::unique_ptr<Page> groovePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "GROOVE", [&ctx] {
        switch (ctx.grooveTab) {
        case GrooveTab::swing:
            return std::string("Swing");
        case GrooveTab::dynamics:
            return std::string("Dynamics");
        default:
            return std::string("Density");
        }
    });
    Page& p = *page;
    p.setRole("How busy, how swung and how hard. Density brings the layers in, Core first; nothing is random.");
    p.tokens(ParamId::seqRate, "RATE", 12.0f, 14.0f);
    p.tokens(ParamId::sceneQuantize, "SCENES SWITCH", 11.0f, 12.0f);
    // Three pictures, one showing: the tabs over them pick it.
    std::array<Graph*, 3> views{&densityGraph(p, ctx), &swingGraph(p, ctx), &dynamicsGraph(p, ctx)};
    auto& tabs = p.own<hba::kit::TabRow>(
        ctx, std::vector<std::string>{"Density", "Swing", "Dynamics"},
        [&ctx] { return static_cast<int>(ctx.grooveTab); },
        [&ctx](int i) { ctx.grooveTab = static_cast<GrooveTab>(std::clamp(i, 0, 2)); }, 11.5f, 18.0f);
    p.place(tabs, kCentreX, 6.0f, 260.0f, 18.0f);
    p.onTick = [&ctx, views, was = -1]() mutable {
        const int now = static_cast<int>(ctx.grooveTab);
        if (now == was)
            return false;
        was = now;
        for (int i = 0; i < 3; ++i)
            views[static_cast<std::size_t>(i)]->setVisible(i == now);
        return true;
    };
    p.valueAt(ParamId::density, "DENSITY", 0, 0);
    p.valueAt(ParamId::swing, "SWING", 1, 0);
    p.valueAt(ParamId::dynamics, "DYNAMICS", 0, 1);
    p.valueAt(ParamId::velocity, "VELOCITY", 1, 1);
    p.valueAt(ParamId::gateLen, "GATE", 0, 2);
    p.valueAt(ParamId::shiftMs, "SHIFT", 1, 2);
    return page;
}

// Fill: when the drawn fill takes over the end of a bar.

std::unique_ptr<Page> fillPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FILL", [&ctx] {
        const int every = static_cast<int>(ctx.model.get(ParamId::fillEvery) + 0.5f);
        return every == 0 ? std::string("Off") : "Every " + choiceOf(ctx, ParamId::fillEvery);
    });
    Page& p = *page;
    p.setRole("The fill you draw replaces the end of a bar, on the bars you choose. Off until you pick a count.");
    p.tokens(ParamId::fillEvery, "EVERY", 12.0f, 12.0f);
    p.toggle(ParamId::fillNow, "Fill now");
    p.choices([] { return std::vector<std::string>{"1 beat", "2 beats", "4 beats"}; },
              [&ctx] {
                  const int beats = ctx.pattern().fill.beats;
                  return beats >= 4 ? 2 : beats - 1;
              },
              [&ctx](int i) {
                  GrooveBank bank = ctx.model.groove().bank;
                  Pattern& pattern = bank.scenes[static_cast<std::size_t>(ctx.scene())];
                  const int beats = i == 2 ? 4 : i + 1;
                  if (pattern.fill.beats == beats)
                      return;
                  pattern.fill.beats = static_cast<std::uint8_t>(beats);
                  sanitise(pattern);
                  ctx.model.setGrooveBank(bank);
              },
              "LENGTH", 12.0f, 12.0f);
    auto& edit = p.own<hba::kit::TextButton>(ctx, "Draw the fill", [&ctx] { ctx.fillView = !ctx.fillView; }, 11.5f);
    edit.setJustification(visage::Font::kLeft);
    p.leftFrame(edit, 24.0f, nullptr, 140.0f);
    auto* phrase = p.adopt(makePhrasePicture(ctx));
    p.place(*phrase, kCentreX, 22.0f, kRightX + kRightW - kCentreX, 244.0f);
    p.onTick = [&ctx, &edit, was = -1]() mutable {
        const int now = ctx.fillView ? 1 : 0;
        if (now == was)
            return false;
        was = now;
        edit.setLabel(now != 0 ? "Back to the pattern" : "Draw the fill");
        edit.setActive(now != 0);
        return true;
    };
    return page;
}

// Lanes: one drum, its note, its own loop and its pocket.

std::unique_ptr<Page> lanesPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "LANES", [&ctx] { return laneName(ctx, ctx.lane); });
    Page& p = *page;
    p.setRole("One drum: where it sits against the grid, its own loop against the pattern, and the note it sends.");
    p.choices(
        [&ctx] {
            std::vector<std::string> names;
            for (int lane = 0; lane < kDrumLaneCount; ++lane)
                names.push_back(laneName(ctx, lane));
            return names;
        },
        [&ctx] { return ctx.lane; }, [&ctx](int i) { ctx.selectLane(i); }, nullptr, 11.5f, 11.0f);
    const auto laneEdit = [&ctx](const std::function<bool(DrumLane&)>& change) {
        GrooveBank bank = ctx.model.groove().bank;
        if (change(bank.scenes[static_cast<std::size_t>(ctx.scene())].lanes[static_cast<std::size_t>(ctx.lane)]))
            ctx.model.setGrooveBank(bank);
    };
    p.choices([] { return std::vector<std::string>{"Plays", "Muted", "Solo"}; },
              [&ctx] {
                  const DrumLane& l = ctx.pattern().lanes[static_cast<std::size_t>(ctx.lane)];
                  return l.solo ? 2 : (l.muted ? 1 : 0);
              },
              [laneEdit](int i) {
                  laneEdit([i](DrumLane& l) {
                      const bool muted = i == 1, solo = i == 2;
                      if (l.muted == muted && l.solo == solo)
                          return false;
                      l.muted = muted;
                      l.solo = solo;
                      return true;
                  });
              },
              "LANE", 11.5f, 12.0f);
    auto* timeline = p.adopt(makeLaneTimeline(ctx));
    p.place(*timeline, kCentreX, 18.0f, kCentreW, 250.0f);
    // Its loop and its pocket as choices too, so the keyboard and the click reach them.
    auto& loopRow = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"Pattern", "3", "5", "6", "7", "12"}; },
        [&ctx] {
            const int len = laneLoopSteps(ctx.pattern(), ctx.lane);
            const std::array<int, 5> loops{3, 5, 6, 7, 12};
            for (std::size_t i = 0; i < loops.size(); ++i)
                if (len == loops[i] && len < patternSteps(ctx.pattern()))
                    return static_cast<int>(i) + 1;
            return len < patternSteps(ctx.pattern()) ? -1 : 0;
        },
        [&ctx](int i) {
            GrooveBank bank = ctx.model.groove().bank;
            Pattern& pattern = bank.scenes[static_cast<std::size_t>(ctx.scene())];
            const std::array<int, 6> loops{0, 3, 5, 6, 7, 12};
            const int n = loops[static_cast<std::size_t>(std::clamp(i, 0, 5))];
            const bool changed = n == 0 ? grid::setLaneLength(pattern, ctx.lane, patternSteps(pattern))
                                        : grid::setLaneLength(pattern, ctx.lane, n);
            if (changed)
                ctx.model.setGrooveBank(bank);
        },
        11.5f, 12.0f);
    p.place(loopRow, kRightX, 34.0f, kRightW, 24.0f);
    auto& pocketRow = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"-10", "-5", "0", "+5", "+10"}; },
        [&ctx] {
            const int ms = ctx.pattern().lanes[static_cast<std::size_t>(ctx.lane)].offsetMs;
            for (std::size_t i = 0; i < grid::kPocketChoicesMs.size(); ++i)
                if (grid::kPocketChoicesMs[i] == ms)
                    return static_cast<int>(i);
            return -1;
        },
        [&ctx](int i) {
            GrooveBank bank = ctx.model.groove().bank;
            if (grid::setLanePocket(bank.scenes[static_cast<std::size_t>(ctx.scene())], ctx.lane,
                                    grid::kPocketChoicesMs[static_cast<std::size_t>(std::clamp(i, 0, 4))]))
                ctx.model.setGrooveBank(bank);
        },
        11.5f, 12.0f);
    p.place(pocketRow, kRightX, 104.0f, kRightW, 24.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "Loop (steps)", p.px(kRightX), p.px(18.0f), p.px(12.0f), 0.42f, 8.5f);
        caps(canvas, ctx, "Pocket (ms)", p.px(kRightX), p.px(88.0f), p.px(12.0f), 0.42f, 8.5f);
        const DrumLane& l = ctx.pattern().lanes[static_cast<std::size_t>(ctx.lane)];
        const int note = effectiveLaneMidiNote(ctx.noteMap(), ctx.lane, l.midiNote);
        caps(canvas, ctx, "Note", p.px(kRightX), p.px(158.0f), p.px(12.0f), 0.42f, 8.5f);
        text(canvas, ctx, midiNoteLabel(note) + "  ·  " + std::to_string(note), p.px(kRightX), p.px(174.0f),
             p.px(kRightW), p.px(20.0f), 15.0f, 0.95f, Weight::medium);
        text(canvas, ctx, l.midiNote != 0 ? "Its own note in this scene (Output page)" : "From the kit map",
             p.px(kRightX), p.px(198.0f), p.px(kRightW), p.px(16.0f), 10.5f, 0.45f);
    };
    return page;
}

// Play: the PLAY pad, and the kit's drums struck by hand.

std::unique_ptr<Page> playPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PLAY", [&ctx] { return choiceOf(ctx, ParamId::padProgram); });
    Page& p = *page;
    p.setRole("Hold a program on the pad: it starts on the next sixteenth and comes back in time when you let go.");
    p.tokens(ParamId::padProgram, nullptr, 12.0f, 12.0f);
    p.toggle(ParamId::padHold, "Hold");
    p.toggle(ParamId::padMidi, "Pad MIDI (C4 to F4)");
    p.chooser(ParamId::padCcMode, "XY TO CC");
    auto* pad = p.adopt(makePlayPad(ctx));
    p.place(*pad, kCentreX, 18.0f, 300.0f, 250.0f);
    // Short names: a pad is a finger wide.
    const auto padName = [&ctx](int lane) {
        std::string name = laneName(ctx, lane);
        if (name == "Closed hat")
            return std::string("Hat");
        if (name == "Open hat")
            return std::string("Open");
        if (name.size() > 6 && name.find(' ') != std::string::npos)
            return name.substr(0, name.find(' '));
        return name;
    };
    std::vector<hba::kit::AuditionPads::Pad> lanes;
    for (int lane = 0; lane < kDrumLaneCount; ++lane)
        lanes.push_back({padName(lane), {}});
    auto& pads = p.own<hba::kit::AuditionPads>(
        ctx, std::move(lanes), [&ctx](int lane, float velocity) { ctx.model.strikeLane(lane, velocity); },
        [](int) {}, // a drum plays itself out
        [&ctx](int lane) { return ctx.model.visuals().laneFlash[static_cast<std::size_t>(lane)]; });
    pads.setPadName(padName);
    pads.setDetail([&ctx](int lane) {
        const int own = ctx.pattern().lanes[static_cast<std::size_t>(lane)].midiNote;
        return midiNoteLabel(effectiveLaneMidiNote(ctx.noteMap(), lane, own));
    });
    const float padsX = kCentreX + 320.0f, padsW = kRightX + kRightW - padsX;
    p.place(pads, padsX, 18.0f, padsW, 178.0f);

    // Keys: what notes played in do to the kit (cl/keys.h), below the pads they play.
    auto& keysRow = p.own<hba::kit::TokenRow>(ctx, ParamId::keysMode, 12.0f, 14.0f, 24.0f);
    p.place(keysRow, padsX + 44.0f, 206.0f, 300.0f, 24.0f);
    auto& keysLane = p.own<hba::kit::Chooser>(ctx, ParamId::keysLane, "LANE");
    p.place(keysLane, padsX + 356.0f, 208.0f, padsW - 356.0f, 22.0f);
    const auto keysNow = [&ctx] {
        return std::array<int, 3>{static_cast<int>(ctx.model.get(ParamId::keysMode) + 0.5f),
                                  static_cast<int>(ctx.model.get(ParamId::keysLane) + 0.5f),
                                  ctx.model.get(ParamId::padMidi) >= 0.5f ? 1 : 0};
    };
    p.onTick = [keysNow, drawn = std::array<int, 3>{-1, -1, -1}]() mutable {
        const auto now = keysNow();
        if (now == drawn)
            return false;
        drawn = now;
        return true;
    };
    p.onDraw = [&p, &ctx, padsX, padsW, keysNow](visage::Canvas& canvas) {
        caps(canvas, ctx, "Keys", p.px(padsX), p.px(213.0f), p.px(12.0f), 0.42f, 8.5f);
        const auto [modeAt, laneAt, padMidi] = keysNow();
        const auto mode = static_cast<KeysMode>(std::clamp(modeAt, 0, 5));
        const std::string lane = std::string(
            spec(ParamId::keysLane).choices[static_cast<std::size_t>(std::clamp(laneAt, 0, kit::kVoiceCount - 1))]);
        std::string what;
        switch (mode) {
        case KeysMode::off:
            what = "Notes played in leave the kit alone";
            break;
        case KeysMode::lanes:
            what = "Each lane plays on its own note, the one on its pad";
            break;
        case KeysMode::pitch:
            what = "C4 plays the " + lane + " as set, a semitone a key";
            break;
        case KeysMode::rnd:
            what = "Every key its own " + lane + ", the same each time; C4 as set";
            break;
        case KeysMode::roll:
            what = "Hold a key to roll the " + lane + ": 1/4 on C up to 1/128T on B";
            break;
        case KeysMode::flam:
            what = "A grace hit, then the " + lane + ": 50 ms apart on C, 6 ms on B";
            break;
        }
        if (padMidi != 0 && mode != KeysMode::off)
            what += "  \u00b7  C4 to F4 play the pad";
        text(canvas, ctx, what, p.px(padsX), p.px(240.0f), p.px(padsW), p.px(16.0f), 10.5f, 0.45f);
    };
    return page;
}

// Slicer: your chords and clips, cut by the gate.

// How the style in use strums a chord (phrase.cpp): the spread of each note after the one below, in Strums; the first
// note of the chord (Bass/Stab keeps its lowest for the kick); and whether Strum is used at all.
struct StrumView {
    float spread = 1.0f;
    int first = 0;
    const char* caption = "";
    bool used = true;
};

StrumView strumView(const Context& ctx) {
    if (ctx.mode() != EngineMode::slicer)
        return {1.0f, 0, "Strum plays in MIDI Slicer mode", false};
    switch (static_cast<SlicerStyle>(std::clamp(static_cast<int>(ctx.model.get(ParamId::slicerStyle) + 0.5f), 0, 4))) {
    case SlicerStyle::strumFlam:
        return {1.0f, 0, "Every step strums: up on beats 1 and 3, down on 2 and 4", true};
    case SlicerStyle::stabChop:
        return {1.0f, 0, "Stab Chop strums flammed steps only (Option-click a step)", true};
    case SlicerStyle::bassStab:
        return {0.45f, 1, "The lowest note plays on the kick; the stab spreads by 0.45 Strum, a flam by all of it",
                true};
    case SlicerStyle::breakArp:
        return {1.0f, 0, "Break Arp plays one note a step: Strum is not used", false};
    case SlicerStyle::clipSlice:
        break;
    }
    return {1.0f, 0, "Clip Slice replays the captured clip: Strum is not used", false};
}

std::unique_ptr<Page> slicerPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MIDI SLICER", [&ctx] {
        return ctx.mode() == EngineMode::slicer ? choiceOf(ctx, ParamId::slicerStyle) : std::string("Drums");
    });
    Page& p = *page;
    p.setRole("Hold notes and they play through the gate on the grid: chopped, strummed, arpeggiated, or a clip.");
    p.tokens(ParamId::engineMode, nullptr, 12.0f, 14.0f);
    p.tokens(ParamId::slicerStyle, "STYLE", 11.0f, 11.0f).setRelevant([&ctx] {
        return ctx.mode() == EngineMode::slicer;
    });
    p.toggle(ParamId::slicerLatch, "Hold MIDI");
    // The strum as the engine plays it (phrase.cpp): each held note starts Strum after the one below it, against a
    // sixteenth at the tempo and Rate. The handle is the second note to sound: one Strum after the first.
    Graph& g = p.display();
    g.setInsets(34.0f, 22.0f, 10.0f, 22.0f);
    const auto axis = [&ctx] {
        const StrumView s = strumView(ctx);
        const int voices = std::min(5, std::max(3, ctx.model.visuals().heldNotes.count)) - s.first;
        const float reach = static_cast<float>(std::max(1, voices - 1)) * s.spread * 45.0f;
        return Axis{0.0f, std::max(60.0f, std::ceil(reach / 15.0f) * 15.0f)};
    };
    g.onPaint = [&ctx, axis](visage::Canvas& canvas, Graph& gr) {
        const auto& t = ctx.theme;
        const auto& v = ctx.model.visuals();
        const StrumView s = strumView(ctx);
        const Axis ms = axis();
        const float step = ms.max > 90.0f ? 30.0f : 15.0f;
        std::vector<GridLine> xs;
        for (float at = 0.0f; at <= ms.max + 0.5f; at += step)
            xs.push_back({at, at + step > ms.max + 0.5f ? std::to_string(static_cast<int>(at)) + " ms"
                                                        : std::to_string(static_cast<int>(at))});
        hba::kit::drawGrid(canvas, gr, ms, xs, Axis{0.0f, 1.0f}, {});
        const float strum = ctx.model.played(static_cast<int>(ParamId::strumMs));
        const int notes = std::max(3, v.heldNotes.count);
        for (int i = 0; i < notes; ++i) {
            const bool bass = i < s.first; // Bass/Stab: the lowest note plays on the kick, not in the stab
            const float at = bass ? 0.0f : static_cast<float>(i - s.first) * s.spread * strum;
            const float y = 0.15f + 0.7f * static_cast<float>(i) / static_cast<float>(std::max(1, notes - 1));
            const float x = gr.toX(ms.unit(std::min(at, ms.max)));
            canvas.setColor(bass || !s.used ? t.inkA(0.22f) : t.accentA(at > ms.max ? 0.35f : 0.85f));
            canvas.roundedRectangle(x, gr.toY(y) - gr.px(4.0f), std::max(gr.px(2.0f), gr.toX(1.0f) - x), gr.px(8.0f),
                                    gr.px(2.0f));
        }
        const double sixteenth = 15000.0 / (std::max(20.0, v.bpm) * playingValues(ctx).rate);
        if (sixteenth < static_cast<double>(ms.max)) {
            const float x = gr.toX(ms.unit(static_cast<float>(sixteenth)));
            canvas.setColor(t.inkA(0.5f));
            canvas.rectangle(x, gr.plotY(), gr.px(1.0f), gr.plotH());
            caps(canvas, ctx, "1/16", x + gr.px(4.0f), gr.plotY(), gr.px(12.0f), 0.5f, 8.5f);
        }
        hba::kit::drawCaption(canvas, gr, s.caption);
    };
    g.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        float k = ctx.model.played(static_cast<int>(ParamId::strumMs)) * 1.3f + static_cast<float>(ctx.mode()) * 7.0f +
                  ctx.model.get(ParamId::slicerStyle) * 3.0f + static_cast<float>(v.heldNotes.count) * 11.0f +
                  static_cast<float>(v.bpm) * 0.01f + static_cast<float>(playingValues(ctx).rate) * 13.0f;
        for (int i = 0; i < v.heldNotes.count; ++i)
            k += static_cast<float>(v.heldNotes.notes[static_cast<std::size_t>(i)]) * 0.07f * static_cast<float>(i + 1);
        return k;
    };
    auto strum = hba::kit::handleX(ctx.model, "Strum", ParamId::strumMs);
    strum.place = [&ctx, axis](bool played) {
        const float v = played ? ctx.model.played(static_cast<int>(ParamId::strumMs)) : ctx.model.get(ParamId::strumMs);
        const StrumView s = strumView(ctx);
        const int notes = std::max(3, ctx.model.visuals().heldNotes.count);
        const float second = static_cast<float>(s.first + 1) / static_cast<float>(notes - 1);
        return visage::Point{axis().unit(v * s.spread), 0.15f + 0.7f * second};
    };
    strum.pick = [&ctx, axis](visage::Point u) {
        ctx.model.set(ParamId::strumMs, std::clamp(axis().value(u.x) / strumView(ctx).spread, 0.0f, 45.0f));
    };
    g.addHandle(std::move(strum));
    g.describe = [axis](visage::Point u) {
        char out[48];
        std::snprintf(out, sizeof out, "%.0f ms after the chord's first note", static_cast<double>(axis().value(u.x)));
        return std::string(out);
    };
    p.valueAt(ParamId::strumMs, "STRUM", 0, 0);
    p.valueAt(ParamId::gateLen, "GATE", 1, 0);
    p.valueAt(ParamId::swing, "SWING", 0, 1);
    p.valueAt(ParamId::dynamics, "DYNAMICS", 1, 1);
    p.valueAt(ParamId::density, "DENSITY", 0, 2);
    p.valueAt(ParamId::velocity, "VELOCITY", 1, 2);
    return page;
}

// Output: where the notes go, and the sound you hear here.

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT", [&ctx] { return choiceOf(ctx, ParamId::noteMap); });
    Page& p = *page;
    p.setRole("Drag a dot to change the MIDI key sent by that lane. Double-click to restore the kit note.");
    p.chooser(ParamId::noteMap, "KIT MAP");
    p.toggle(ParamId::audition, "Audition kit");
    p.tokens(ParamId::ccThinMs, "CC EVERY", 11.0f, 12.0f);
    auto* keys = p.adopt(makeKitKeys(ctx));
    p.place(*keys, kCentreX, 6.0f, kCentreW, 262.0f);
    p.valueAt(ParamId::auditionGain, "AUDITION", 0, 0);
    p.valueAt(ParamId::shiftMs, "SHIFT", 1, 0);
    return page;
}

// Motion: the two modulators, the matrix, the responses.

std::unique_ptr<Page> motionPage(Context& ctx, int m) {
    const auto field = [m](MotionField f) { return motionParam(m, f); };
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  " + std::to_string(m + 1), [&ctx, field] {
        return hba::kit::choiceName(ctx, static_cast<int>(field(MotionField::shape)));
    });
    Page& p = *page;
    p.setRole("A shape over bars, locked to the host: route it to Density for a build, or send it out as a CC.");
    p.tokens(field(MotionField::shape), nullptr, 11.0f, 11.0f);
    p.chooser(field(MotionField::send), "SENDS");
    hba::kit::MotionValues values;
    values.length = static_cast<int>(field(MotionField::length));
    values.feel = static_cast<int>(field(MotionField::feel));
    values.speed = static_cast<int>(field(MotionField::speed));
    values.phase = static_cast<int>(field(MotionField::phase));
    values.swing = static_cast<int>(field(MotionField::swing));
    values.depth = static_cast<int>(field(MotionField::depth));
    hba::kit::addMotionValues(p, m, values);
    hba::kit::addMotion(p, m); // last: its browser draws over the page
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.setRole("Every route from a macro or a Motion shape to what the drums play with, read at every block.");
    hba::kit::addMatrix(p, 150.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(groovePage(ctx));
        addPage(fillPage(ctx));
        addPage(lanesPage(ctx));
        for (int lane = 0; lane < kDrumLaneCount; ++lane)
            addPage(makeVoicePage(ctx, lane));
        addPage(makeBusPage(ctx));
        addPage(playPage(ctx));
        addPage(slicerPage(ctx));
        addPage(outputPage(ctx));
        for (int m = 0; m < kMotionCount; ++m)
            addPage(motionPage(ctx, m));
        addPage(matrixPage(ctx));
        addPage(hba::kit::makeResponsesPage(ctx));
        addPage(makeLibrary(ctx));
        showInitialPage();
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    // The Kit station's pages (a voice's for each lane, then the bus's) stand where one page would.
    static constexpr std::size_t kKitPages = kDrumLaneCount + 1;
    std::size_t wanted() const override {
        const auto at = static_cast<std::size_t>(context_.focus);
        switch (context_.focus) {
        case Focus::kit:
            return at + static_cast<std::size_t>(context_.kitBus ? kDrumLaneCount : context_.lane);
        case Focus::motion:
            return static_cast<std::size_t>(kStationCount + std::clamp(context_.motionTab, 0, kResponsesTab)) +
                   kKitPages - 1;
        case Focus::library:
            return pageCount() - 1;
        default:
            return at + (context_.focus > Focus::kit ? kKitPages - 1 : 0);
        }
    }

    // The incoming page rises a few pixels as it fades in.
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace cl::ui
