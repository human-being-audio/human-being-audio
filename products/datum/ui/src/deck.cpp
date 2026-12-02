// SPDX-License-Identifier: AGPL-3.0-or-later
// The deck: the page of whatever is in focus. Every page follows the studio's grammar (hba/kit/page.h): its
// choices down the left, a picture of what that part of the kick does in the centre, drawn from the engine's own
// formulas (dt/kick.h, dt/shaper.h) as played (played.h), and its values compact on the right. Each picture
// names what is under the pointer with the numbers that play (Graph::describe), and each page says in one line
// what that stage of a kick is for.
#include "panels.h"
#include "played.h"
#include "widgets.h"

#include "dt/shaper.h"

#include <hba/core/note_name.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/play.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace dt::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::GridLine;
using hba::kit::handle;
using hba::kit::handleX;
using hba::kit::handleY;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::kRightW;
using hba::kit::kRightX;
using hba::kit::Tape;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

// ---- Small helpers -------------------------------------------------------------------------------

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }
int choiceIndex(const Context& ctx, ParamId id) { return static_cast<int>(std::lround(ctx.model.get(id))); }

double toDb(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-9)); }

template <class... Args> std::string fmt(const char* f, Args... args) {
    char buf[160];
    std::snprintf(buf, sizeof buf, f, args...);
    return buf;
}

std::string hz(double f) {
    return f >= 1000.0 ? fmt("%.2f kHz", f * 0.001) : fmt(f < 100.0 ? "%.1f Hz" : "%.0f Hz", f);
}
std::string note(double f) { return noteNameForHz(static_cast<float>(f)); }
std::string ms(double seconds) {
    const double m = seconds * 1000.0;
    return m >= 1000.0 ? fmt("%.2f s", seconds) : fmt(m < 10.0 ? "%.1f ms" : "%.0f ms", m);
}
std::string db(double d) { return fmt("%+.1f dB", d); }

template <std::size_t N, class F> std::array<float, N> sample(const Axis& axis, F&& f) {
    std::array<float, N> out{};
    for (std::size_t i = 0; i < N; ++i)
        out[i] = static_cast<float>(f(axis.value(static_cast<float>(i) / static_cast<float>(N - 1))));
    return out;
}

// The value in lo..hi that puts a monotonic f(value) at `target` (bisection), so a handle on a curve can be
// dragged along the curve's own scale.
template <class F> float solve(float lo, float hi, double target, F&& f) {
    const bool rising = f(hi) >= f(lo);
    for (int i = 0; i < 40; ++i) {
        const float mid = 0.5f * (lo + hi);
        if ((f(mid) < target) == rising)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5f * (lo + hi);
}

std::vector<GridLine> msLines(std::initializer_list<float> list) {
    std::vector<GridLine> out;
    for (float m : list)
        out.push_back({m * 0.001f,
                       m < 1000.0f ? std::to_string(static_cast<int>(m)) + (m == *list.begin() ? " ms" : "")
                                   : std::to_string(static_cast<int>(m / 1000.0f)) + " s",
                       false});
    return out;
}

std::vector<GridLine> dbLines(float lo, float hi, float step) {
    std::vector<GridLine> out;
    for (float d = std::ceil(lo / step) * step; d <= hi + 0.01f; d += step)
        out.push_back({d, std::to_string(static_cast<int>(d)) + (d == 0.0f ? " dB" : ""), d == 0.0f});
    return out;
}

// A handle's set position: the parameter as the next hit takes it, moved by the routes; or as it plays now.
double atRest(const Context& ctx, ParamId id) { return restParams(ctx)[id]; }
double atPlay(Context& ctx, ParamId id, bool played) {
    return played ? static_cast<double>(ctx.model.effective(id)) : atRest(ctx, id);
}

// Whether a sounding hit plays any of these away from where they rest (then the rest curve shows as a ghost).
bool moved(Context& ctx, std::initializer_list<ParamId> ids) {
    if (!ctx.model.sounding())
        return false;
    const Params rest = restParams(ctx);
    for (ParamId id : ids)
        if (std::abs(ctx.model.effective(id) - rest[id]) > 1.0e-4f)
            return true;
    return false;
}

void stationTabs(Page& p, Context& ctx, Focus f, std::vector<std::string> items) {
    p.setTabs(std::move(items), [&ctx, f] { return ctx.tab(f); }, [&ctx, f](int i) { ctx.setTab(f, i); });
}

// The frequency axis' grid for a log plot that may start below 50 Hz.
std::vector<GridLine> freqLines(float lo, float hi) { return hba::kit::frequencyLines(lo, hi); }

// ---------------------------------------------------------------------------------------------
// Play: how hits take voices and keys, the slots that strike it, and the kick's main moves.

std::unique_ptr<Page> playPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PLAY", [] { return std::string("Play"); });
    Page& p = *page;
    hba::kit::voicingColumn(p, voicing());
    std::vector<hba::kit::AuditionPads::Pad> pads;
    for (const auto name : choices::activeSlot)
        pads.push_back({std::string(name), {}});
    auto& audition = p.own<hba::kit::AuditionPads>(
        ctx, std::move(pads), [&ctx](int pad, float velocity) { ctx.model.triggerAudition(pad, velocity); },
        [](int) {}, // a hit plays itself out
        [&ctx](int pad) {
            const auto& v = ctx.model.visuals();
            return v.sounding && v.hit.slot == pad ? 1.0f : 0.0f;
        });
    // In Kit mode each slot has its key (MIDI 36 up); in Chromatic the keys play pitch and the pads only audition.
    audition.setDetail([&ctx](int pad) {
        return choiceIndex(ctx, ParamId::keyTrack) == 0 ? hba::core::midiNoteName(36 + pad) : std::string();
    });
    p.place(audition, kCentreX, 14.0f, kCentreW, 182.0f); // tall: the height is the velocity
    auto& slot = p.own<hba::kit::TokenRow>(ctx, ParamId::activeSlot, 11.0f, 12.0f, 23.0f);
    p.place(slot, kCentreX, 230.0f, 300.0f, 24.0f);
    p.value(ParamId::slotMorph, "MORPH", kCentreX + 330.0f, 212.0f, 158.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "Active slot", p.px(kCentreX), p.px(214.0f), p.px(12.0f), 0.42f);
    };
    p.valueAt(ParamId::tuneHz, "TUNE", 0, 0);
    p.valueAt(ParamId::punchAmt, "PUNCH", 1, 0);
    p.valueAt(ParamId::lengthMs, "LENGTH", 0, 1);
    p.valueAt(ParamId::tight, "TIGHT", 1, 1);
    p.valueAt(ParamId::clickAmt, "CLICK", 0, 2);
    p.valueAt(ParamId::drive, "DRIVE", 1, 2);
    // How hard the kick is struck: Velocity's default route lowers it for softer hits.
    p.valueAt(ParamId::force, "FORCE", 0, 3);
    p.valueAt(ParamId::humanize, "HUMANIZE", 1, 3);
    p.setRole("Tune it to the track's key first; Length and Tight set how it sits in the groove.");
    return page;
}

// ---------------------------------------------------------------------------------------------
// Core: the fundamental's pitch sweep, with the partials or modes the core adds over it.

constexpr std::array<std::string_view, 3> kCoreTabs{"SWEEP", "PARTIALS", "CURVES"};
std::vector<std::string> coreTabs() {
    return {std::string(kCoreTabs[0]), std::string(kCoreTabs[1]), std::string(kCoreTabs[2])};
}

void coreChoices(Page& p, Context& ctx) {
    p.tokens(ParamId::coreTopology, nullptr, 11.0f, 11.0f);
    p.toggle(ParamId::zeroCross, "Zero-X: end on a zero crossing");
    p.chooser(ParamId::headroomMode, "HEADROOM").setRelevant([&ctx] {
        return choiceIndex(ctx, ParamId::coreTopology) == static_cast<int>(CoreTopology::harmonic);
    });
}

std::unique_ptr<Page> coreSweepPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "CORE", [&ctx] { return choiceOf(ctx, ParamId::coreTopology); });
    Page& p = *page;
    stationTabs(p, ctx, Focus::core, coreTabs());
    coreChoices(p, ctx);

    const Axis time{0.0f, 1.5f, false, true}; // seconds, square-root spaced: the sweep lives in the first 50 ms
    const Axis freq{20.0f, 8000.0f, true};
    auto& g = p.display();
    g.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    g.watch = [&ctx] { return playedKey(ctx); };
    g.onPaint = [&ctx, &g, time, freq](visage::Canvas& canvas, Graph&) {
        const auto& t = ctx.theme;
        const double fs = ctx.model.sampleRate();
        const Hit h = playedHit(ctx);
        hba::kit::drawGrid(canvas, g, time, msLines({10.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f}), freq,
                           freqLines(20.0f, 8000.0f));
        // The cavity: a resonance at its tune, fed by the core.
        if (h.v(ParamId::cavityQ) > 0.01) {
            const float y = g.toY(freq.unit(static_cast<float>(h.v(ParamId::cavityHz))));
            hline(canvas, g.plotX(), y, g.plotW(), std::max(1.0f, g.px(1.0f)),
                  t.inkA(0.12f + 0.4f * static_cast<float>(h.v(ParamId::cavityQ))));
        }
        // The partials or modes over the sweep, each as bright as it is loud (a 48 dB range), until the hit ends.
        constexpr int kSteps = 64;
        const float line = std::max(1.0f, g.px(1.2f));
        std::vector<std::vector<Line>> lines(kSteps + 1);
        std::vector<float> xs(kSteps + 1);
        for (int i = 0; i <= kSteps; ++i) {
            const double s = std::min(h.lengthSec, static_cast<double>(time.value(static_cast<float>(i) / kSteps)));
            xs[static_cast<std::size_t>(i)] = g.toX(time.unit(static_cast<float>(s)));
            lines[static_cast<std::size_t>(i)] = coreLines(h, s, fs);
        }
        for (int i = 0; i < kSteps; ++i) {
            const auto& a = lines[static_cast<std::size_t>(i)];
            const auto& b = lines[static_cast<std::size_t>(i + 1)];
            for (std::size_t j = 0; j < std::min(a.size(), b.size()); ++j) {
                if (a[j].index != b[j].index)
                    continue;
                const float alpha = static_cast<float>(std::clamp((toDb(a[j].level) + 48.0) / 48.0, 0.0, 1.0));
                if (alpha < 0.02f)
                    continue;
                canvas.setColor(t.inkA(0.55f * alpha));
                canvas.segment(xs[static_cast<std::size_t>(i)], g.toY(freq.unit(static_cast<float>(a[j].hz))),
                               xs[static_cast<std::size_t>(i + 1)], g.toY(freq.unit(static_cast<float>(b[j].hz))), line,
                               true);
            }
            if (time.value(static_cast<float>(i + 1) / kSteps) >= h.lengthSec)
                break;
        }
        // The fundamental: the sweep from where it starts to where it settles, ending with the hit (drawn as a
        // line that stops there, with its glow, and the rest curve as a ghost while a hit moves it).
        const auto sweep = [&](const Hit& hit, unsigned colour, float thickness, unsigned glow) {
            constexpr int kN = 160;
            const float end = time.unit(static_cast<float>(hit.lengthSec));
            float x0 = 0.0f, y0 = 0.0f;
            for (int i = 0; i <= kN; ++i) {
                const float s = time.value(end * static_cast<float>(i) / kN);
                const float x = g.toX(time.unit(s)), y = g.toY(freq.unit(static_cast<float>(hit.pitchAt(s))));
                if (i > 0) {
                    if (glow != 0u) {
                        canvas.setColor(glow);
                        canvas.segment(x0, y0, x, y, thickness * 3.0f, true);
                    }
                    canvas.setColor(colour);
                    canvas.segment(x0, y0, x, y, thickness, true);
                }
                x0 = x;
                y0 = y;
            }
        };
        if (moved(ctx, {ParamId::tuneHz, ParamId::punchAmt, ParamId::lengthMs, ParamId::pitchDepth, ParamId::force,
                        ParamId::tight}))
            sweep(restHit(ctx), t.inkA(0.3f), g.px(1.2f), 0u);
        sweep(h, t.accent, g.px(1.8f), t.accentA(0.07f));
        hba::kit::drawCaption(canvas, g,
                              "Pitch  \xc2\xb7  " + hz(h.pitchAt(0.0)) + " to " + hz(h.baseHz) + " " + note(h.baseHz) +
                                  "  \xc2\xb7  " + ms(h.lengthSec));
    };
    g.describe = [&ctx, time, freq](visage::Point u) -> std::string {
        const Hit h = playedHit(ctx);
        const double s = time.value(u.x), f = freq.value(u.y);
        if (s > h.lengthSec)
            return fmt("The hit has ended (%s)", ms(h.lengthSec).c_str());
        const auto near = [f](double at) { return std::abs(std::log2(f / std::max(1.0, at))) < 0.14; };
        const double f0 = h.pitchAt(s);
        if (near(f0))
            return fmt("Pitch at %s  %s %s  \xc2\xb7  from %s to %s %s, within a semitone by %s", ms(s).c_str(),
                       hz(f0).c_str(), note(f0).c_str(), hz(h.pitchAt(0.0)).c_str(), hz(h.baseHz).c_str(),
                       note(h.baseHz).c_str(), ms(settleSeconds(h)).c_str());
        for (const auto& l : coreLines(h, s, ctx.model.sampleRate()))
            if (near(l.hz))
                return fmt("%s at %s  %s  %s", lineName(h.core(), l.index).c_str(), ms(s).c_str(), hz(l.hz).c_str(),
                           db(toDb(l.level)).c_str());
        if (h.v(ParamId::cavityQ) > 0.01 && near(h.v(ParamId::cavityHz)))
            return fmt("Cavity  %s %s  \xc2\xb7  Q %.1f, %.0f%% into the body", hz(h.v(ParamId::cavityHz)).c_str(),
                       note(h.v(ParamId::cavityHz)).c_str(), kick::cavityQ(h.v(ParamId::cavityQ)),
                       100.0 * kick::cavityMix(h.v(ParamId::cavityQ)));
        return {};
    };

    // The sweep's end: across sets Length, up and down Tune (each as it plays, through the slot, Tight, Zero-X and
    // the routes, so the stored values are the ones that land the end where the pointer is).
    auto end = handle(ctx.model, "Length  \xc2\xb7  Tune", ParamId::lengthMs, ParamId::tuneHz);
    end.place = [&ctx, time, freq](bool played) {
        const Hit h = played ? playedHit(ctx) : restHit(ctx);
        return visage::Point{time.unit(static_cast<float>(h.lengthSec)), freq.unit(static_cast<float>(h.baseHz))};
    };
    end.pick = [&ctx, time, freq](visage::Point u) {
        const double semis = restHit(ctx).semis;
        ctx.model.set(ParamId::tuneHz, storeFor(ctx, ParamId::tuneHz, freq.value(u.y) * std::exp2(-semis / 12.0)));
        ctx.model.set(ParamId::lengthMs, lengthForEnd(ctx, time.value(u.x))); // after Tune: Zero-X snaps to it
    };
    g.addHandle(std::move(end));
    // The sweep's start: Punch, how far above the end it begins.
    auto punch = handleY(ctx.model, "Punch", ParamId::punchAmt);
    punch.place = [&ctx, freq](bool played) {
        const Hit h = played ? playedHit(ctx) : restHit(ctx);
        return visage::Point{0.0f, freq.unit(static_cast<float>(h.pitchAt(0.0)))};
    };
    // The start as it plays includes the Berger glide at the hit's first sample, which Punch does not move.
    punch.pick = [&ctx, freq](visage::Point u) {
        const Hit h = restHit(ctx);
        const double target = freq.value(u.y) / h.glideAt(0.0);
        const float played = solve(0.0f, 1.0f, target, [&](float pa) {
            return kick::pitchHz(h.pitch, 0.0, h.baseHz, h.endY,
                                 kick::sweepOctaves(h.v(ParamId::pitchDepth), static_cast<double>(pa), h.force));
        });
        ctx.model.set(ParamId::punchAmt, storeFor(ctx, ParamId::punchAmt, played));
    };
    g.addHandle(std::move(punch));
    // The cavity's tune, on its line.
    auto cavity = handleY(ctx.model, "Cavity tune", ParamId::cavityHz);
    cavity.place = [&ctx, freq](bool played) {
        return visage::Point{0.94f, freq.unit(static_cast<float>(atPlay(ctx, ParamId::cavityHz, played)))};
    };
    cavity.pick = [&ctx, freq](visage::Point u) {
        ctx.model.set(ParamId::cavityHz, storeFor(ctx, ParamId::cavityHz, freq.value(u.y)));
    };
    g.addHandle(std::move(cavity));

    p.valueAt(ParamId::tuneHz, "TUNE", 0, 0);
    p.valueAt(ParamId::punchAmt, "PUNCH", 1, 0);
    p.valueAt(ParamId::lengthMs, "LENGTH", 0, 1);
    p.valueAt(ParamId::pitchDepth, "PITCH DEPTH", 1, 1);
    p.valueAt(ParamId::startPhase, "START PHASE", 0, 2);
    p.valueAt(ParamId::tension, "TENSION", 1, 2);
    p.valueAt(ParamId::cavityHz, "CAVITY TUNE", 0, 3);
    p.valueAt(ParamId::cavityQ, "CAVITY", 1, 3);
    p.setRole("Where the kick's weight comes from: a sine or a body that rings, tuned to the track.");
    return page;
}

// The partials or modes as bars: how loud each is at the hit, and (a tick) how loud by its end.
std::unique_ptr<Page> corePartialsPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "CORE", [&ctx] { return choiceOf(ctx, ParamId::coreTopology); });
    Page& p = *page;
    stationTabs(p, ctx, Focus::core, coreTabs());
    coreChoices(p, ctx);

    const Axis ratio{0.8f, 8.0f, true};
    const Axis level{-48.0f, 6.0f};
    // Each line's ratio to the fundamental and its level at the hit and at its end, for the core shown.
    struct Bar {
        double ratio, start, end;
        int index;
    };
    const auto bars = [](const Hit& h) {
        std::vector<Bar> out;
        // The fundamental's sine (Twin-T plays it at 70%, its resonator adding to it), re a full-scale sine.
        const double sine = h.core() == CoreTopology::twinT ? 0.7 : 1.0;
        out.push_back({1.0, sine, sine, 1});
        const double tension = h.v(ParamId::tension);
        switch (h.core()) {
        case CoreTopology::harmonic:
            for (int k = 2; k <= kick::kHarmonicPartials; ++k) {
                const double a = h.v(static_cast<ParamId>(static_cast<int>(ParamId::harm2) + k - 2));
                out.push_back({static_cast<double>(k), a, a * kick::harmonicDecay(k, 1.0, h.v(ParamId::harmTilt)), k});
            }
            break;
        case CoreTopology::membrane:
            for (int m = 1; m < kick::kMembraneModes; ++m) {
                const double a = kick::membraneLevel(m, tension);
                out.push_back(
                    {kick::membraneRatio(m, tension), a, a * std::exp(-h.lengthSec / kick::membraneDecaySec(m)), m});
            }
            break;
        case CoreTopology::twinT:
            out.push_back({2.0, 0.25, 0.25 * std::exp(-3.5), 2});
            break;
        case CoreTopology::sine:
            break;
        }
        return out;
    };
    const auto describeBar = [&ctx, ratio, bars](visage::Point u) -> std::string {
        const Hit h = playedHit(ctx);
        const double r = ratio.value(u.x);
        for (const auto& b : bars(h)) {
            if (std::abs(std::log2(r / b.ratio)) > 0.08)
                continue;
            const double f = h.baseHz * b.ratio;
            if (b.index == 1 && b.ratio == 1.0)
                return fmt("Fundamental  %s %s  \xc2\xb7  the sub, and %s", hz(f).c_str(), note(f).c_str(),
                           h.core() == CoreTopology::twinT ? "a 70% sine and a struck Twin-T resonator"
                                                           : "its sweep's top feeds the body");
            if (h.core() == CoreTopology::membrane) {
                const double ring = kick::kLn1000 * kick::membraneDecaySec(b.index);
                const std::string fade = ring < h.lengthSec ? "rings " + ms(ring) +
                                                                  " to \xe2\x88\x92"
                                                                  "60 dB"
                                                            : "cut by the hit's end at " + ms(h.lengthSec);
                return fmt("Mode %d  \xc3\x97%.2f  %s  %s  \xc2\xb7  %s", b.index + 1, b.ratio, hz(f).c_str(),
                           db(toDb(b.start)).c_str(), fade.c_str());
            }
            return fmt("%s harmonic  %s  %s at the hit, %s by its end", ordinal(b.index), hz(f).c_str(),
                       db(toDb(b.start)).c_str(), db(toDb(b.end)).c_str());
        }
        return {};
    };
    const auto paintBars = [&ctx, ratio, level, bars](visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx.theme;
        const Hit h = playedHit(ctx);
        std::vector<GridLine> xs;
        for (int k = 1; k <= 8; ++k)
            xs.push_back({static_cast<float>(k), std::to_string(k) + "\xc3\x97", k == 1});
        hba::kit::drawGrid(canvas, g, ratio, xs, level, dbLines(-48.0f, 6.0f, 12.0f));
        const float w = std::max(2.0f, g.px(5.0f));
        for (const auto& b : bars(h)) {
            const float x = g.toX(ratio.unit(static_cast<float>(b.ratio)));
            const float top = g.toY(std::clamp(level.unit(static_cast<float>(toDb(b.start))), 0.0f, 1.0f));
            canvas.setColor(b.ratio == 1.0 ? t.inkA(0.7f) : t.accentA(0.85f));
            canvas.rectangle(x - w * 0.5f, top, w, g.toY(0.0f) - top);
            const float endY = g.toY(std::clamp(level.unit(static_cast<float>(toDb(b.end))), 0.0f, 1.0f));
            canvas.setColor(t.inkA(0.8f));
            canvas.rectangle(x - w * 1.4f, endY - g.px(0.75f), w * 2.8f, g.px(1.5f));
        }
        hba::kit::drawCaption(canvas, g, "Partials  \xc2\xb7  at the hit and (the tick) by its end, re a full sine");
    };
    const auto watch = [&ctx] { return playedKey(ctx); };

    // The Harmonic core: a bar for each partial, dragged to its level.
    auto& harmonic = p.display();
    harmonic.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    harmonic.watch = watch;
    harmonic.onPaint = paintBars;
    harmonic.describe = describeBar;
    for (int k = 2; k <= kick::kHarmonicPartials; ++k) {
        const auto id = static_cast<ParamId>(static_cast<int>(ParamId::harm2) + k - 2);
        auto bar = handleY(ctx.model, fmt("H%d", k), id);
        bar.place = [&ctx, ratio, level, id, k](bool played) {
            return visage::Point{ratio.unit(static_cast<float>(k)),
                                 std::clamp(level.unit(static_cast<float>(toDb(atPlay(ctx, id, played)))), 0.0f, 1.0f)};
        };
        bar.pick = [&ctx, level, id](visage::Point u) {
            const double a = u.y <= 0.004f ? 0.0 : std::pow(10.0, level.value(u.y) / 20.0);
            ctx.model.set(id, storeFor(ctx, id, a));
        };
        harmonic.addHandle(std::move(bar));
    }
    // Membrane: its modes, with Tension (which stretches and raises them) on its first.
    auto& modes = p.display();
    modes.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    modes.watch = watch;
    modes.onPaint = paintBars;
    modes.describe = describeBar;
    auto tension = handleY(ctx.model, "Tension", ParamId::tension);
    tension.place = [&ctx, ratio, level](bool played) {
        const double tn = atPlay(ctx, ParamId::tension, played);
        return visage::Point{ratio.unit(static_cast<float>(kick::membraneRatio(1, tn))),
                             level.unit(static_cast<float>(toDb(kick::membraneLevel(1, tn))))};
    };
    tension.follow = false; // tension moves the mode both ways at once: a drag moves it by how far it goes
    modes.addHandle(std::move(tension));
    // Sine and Twin-T: the fundamental (and Twin-T's second harmonic), nothing to drag.
    auto& plain = p.display();
    plain.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    plain.watch = watch;
    plain.onPaint = paintBars;
    plain.describe = describeBar;
    p.onTick = [&ctx, &harmonic, &modes, &plain, was = -1]() mutable {
        const int core = choiceIndex(ctx, ParamId::coreTopology);
        if (core == was)
            return false;
        was = core;
        harmonic.setVisible(core == static_cast<int>(CoreTopology::harmonic));
        modes.setVisible(core == static_cast<int>(CoreTopology::membrane));
        plain.setVisible(core == static_cast<int>(CoreTopology::sine) || core == static_cast<int>(CoreTopology::twinT));
        return true;
    };

    const auto harmonicOnly = [&ctx] {
        return choiceIndex(ctx, ParamId::coreTopology) == static_cast<int>(CoreTopology::harmonic);
    };
    p.valueAt(ParamId::harm2, "H2", 0, 0).setRelevant(harmonicOnly);
    p.valueAt(ParamId::harm3, "H3", 1, 0).setRelevant(harmonicOnly);
    p.valueAt(ParamId::harm4, "H4", 0, 1).setRelevant(harmonicOnly);
    p.valueAt(ParamId::harm5, "H5", 1, 1).setRelevant(harmonicOnly);
    p.valueAt(ParamId::harm6, "H6", 0, 2).setRelevant(harmonicOnly);
    p.valueAt(ParamId::harmTilt, "TILT", 1, 2).setRelevant(harmonicOnly);
    p.valueAt(ParamId::tension, "TENSION", 0, 3);
    p.valueAt(ParamId::pitchDepth, "PITCH DEPTH", 1, 3);
    p.setRole("The partials over the fundamental are the body; how fast they fade sets its colour.");
    return page;
}

std::unique_ptr<Page> coreCurvesPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "CORE", [] { return std::string("Curves"); });
    Page& p = *page;
    stationTabs(p, ctx, Focus::core, coreTabs());
    auto* editor = p.adopt(makeEnvelopeEditor(ctx));
    p.place(*editor, kCentreX, 18.0f, kCentreW, 252.0f);
    auto& resetPitch = p.own<hba::kit::TextButton>(
        ctx, "Reset pitch",
        [&ctx] {
            ctx.model.beginEnvelopeEdit();
            ctx.model.setPitchCurve(hba::dsp::defaultKickPitchCurve());
            ctx.model.endEnvelopeEdit();
        },
        11.5f);
    auto& resetAmp = p.own<hba::kit::TextButton>(
        ctx, "Reset level",
        [&ctx] {
            ctx.model.beginEnvelopeEdit();
            ctx.model.setAmpCurve(hba::dsp::defaultKickAmpCurve());
            ctx.model.endEnvelopeEdit();
        },
        11.5f);
    p.place(resetPitch, kLeftX, 150.0f, 110.0f, 26.0f);
    p.place(resetAmp, kLeftX + 120.0f, 150.0f, 110.0f, 26.0f);
    p.valueAt(ParamId::tuneHz, "TUNE", 0, 0);
    p.valueAt(ParamId::punchAmt, "PUNCH", 1, 0);
    p.valueAt(ParamId::lengthMs, "LENGTH", 0, 1);
    p.valueAt(ParamId::pitchDepth, "PITCH DEPTH", 1, 1);
    p.setRole("Draw how the pitch falls and the level fades; both stretch to the hit's length.");
    return page;
}

// ---------------------------------------------------------------------------------------------
// Impact: the beater's partials through its tone filter, and the noise band.

std::vector<std::string> impactTabs() { return {"BEATER", "NOISE"}; }

// The magnitude of one sine cycle `widthMs` long at `f`, relative to its value at its own frequency.
double oneCycleShape(double f, double widthMs) {
    return kick::oneCycleMagnitude(f, widthMs) / kick::oneCycleMagnitude(1000.0 / widthMs, widthMs);
}

std::unique_ptr<Page> beaterPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "IMPACT", [&ctx] { return choiceOf(ctx, ParamId::beaterType); });
    Page& p = *page;
    stationTabs(p, ctx, Focus::impact, impactTabs());
    p.tokens(ParamId::beaterType, nullptr, 11.0f, 11.0f);

    const Axis freq{50.0f, 20000.0f, true};
    const Axis level{-48.0f, 6.0f};
    auto& g = p.display();
    g.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    g.watch = [&ctx] { return playedKey(ctx); };
    const auto lowpass = [&ctx](double f, const Hit& h) {
        const double fs = ctx.model.sampleRate();
        return std::abs(kick::svfLowpass(f, kick::beaterFilterHz(h.v(ParamId::beaterTone), fs), kick::kBeaterQ, fs));
    };
    g.onPaint = [&ctx, &g, freq, level, lowpass,
                 traces = std::make_shared<std::array<Trace, 3>>()](visage::Canvas& canvas, Graph&) {
        const auto& t = ctx.theme;
        const Hit h = playedHit(ctx);
        hba::kit::drawGrid(canvas, g, freq, freqLines(50.0f, 20000.0f), level, dbLines(-48.0f, 6.0f, 12.0f));
        const auto type = static_cast<BeaterType>(h.p.choice(ParamId::beaterType));
        const auto b = kick::beaterSpectrum(type, h.v(ParamId::beaterHard));
        (*traces)[0].set(
            sample<200>(freq, [&](float f) { return level.unit(static_cast<float>(toDb(lowpass(f, h)))); }), 0.0f,
            1.0f);
        (*traces)[0].draw(canvas, g, Look::ink, -1.0f, 0.5f);
        if (b.noise > 0.0) { // Leather's noise, through the same filter
            (*traces)[1].set(
                sample<200>(freq,
                            [&](float f) { return level.unit(static_cast<float>(toDb(b.noise * lowpass(f, h)))); }),
                0.0f, 1.0f);
            (*traces)[1].draw(canvas, g, Look::shade, 0.0f);
        }
        if (b.diracWidthMs > 0.0) { // one sine cycle: a broad lobe round its frequency
            (*traces)[2].set(
                sample<200>(freq,
                            [&](float f) {
                                return level.unit(static_cast<float>(
                                    toDb(b.partials[0].level * oneCycleShape(f, b.diracWidthMs) * lowpass(f, h))));
                            }),
                0.0f, 1.0f);
            (*traces)[2].draw(canvas, g, Look::light, 0.0f);
        }
        const float w = std::max(2.0f, g.px(2.5f));
        for (int i = 0; i < b.count; ++i) {
            const auto& part = b.partials[static_cast<std::size_t>(i)];
            const float x = g.toX(freq.unit(static_cast<float>(part.hz)));
            const float top =
                g.toY(std::clamp(level.unit(static_cast<float>(toDb(part.level * lowpass(part.hz, h)))), 0.0f, 1.0f));
            canvas.setColor(t.accent);
            canvas.rectangle(x - w * 0.5f, top, w, g.toY(0.0f) - top);
        }
        hba::kit::drawCaption(canvas, g, "Beater  \xc2\xb7  its partials through the tone filter");
    };
    g.describe = [&ctx, freq, level, lowpass](visage::Point u) -> std::string {
        const Hit h = playedHit(ctx);
        const double f = freq.value(u.x);
        const auto type = static_cast<BeaterType>(h.p.choice(ParamId::beaterType));
        const auto b = kick::beaterSpectrum(type, h.v(ParamId::beaterHard));
        const std::string name = choiceOf(ctx, ParamId::beaterType);
        for (int i = 0; i < b.count; ++i) {
            const auto& part = b.partials[static_cast<std::size_t>(i)];
            if (std::abs(std::log2(f / part.hz)) > 0.08)
                continue;
            if (b.diracWidthMs > 0.0)
                return fmt("Dirac  one cycle, %.2f ms  \xc2\xb7  centred on %s", b.diracWidthMs, hz(part.hz).c_str());
            if (h.v(ParamId::clickAmt) * h.slot.click * h.force <= 1.0e-4)
                return fmt("%s partial %d  %s  \xc2\xb7  silent: Click is at 0", name.c_str(), i + 1,
                           hz(part.hz).c_str());
            return fmt("%s partial %d  %s  %s through the tone  \xc2\xb7  sounds %s", name.c_str(), i + 1,
                       hz(part.hz).c_str(), db(toDb(part.level * lowpass(part.hz, h))).c_str(),
                       ms(std::min(5.0 * b.gateTauMs * 0.001, h.lengthSec)).c_str());
        }
        const double filterDb = toDb(lowpass(f, h));
        if (std::abs(level.unit(static_cast<float>(filterDb)) - u.y) < 0.05f)
            return fmt("Tone filter  %s at %s", db(filterDb).c_str(), hz(f).c_str());
        return {};
    };
    auto tone = handleX(ctx.model, "Beater tone", ParamId::beaterTone);
    tone.place = [&ctx, freq, level](bool played) {
        const double fc = kick::beaterFilterHz(atPlay(ctx, ParamId::beaterTone, played), ctx.model.sampleRate());
        return visage::Point{freq.unit(static_cast<float>(fc)), level.unit(static_cast<float>(toDb(kick::kBeaterQ)))};
    };
    tone.pick = [&ctx, freq](visage::Point u) {
        ctx.model.set(ParamId::beaterTone, storeFor(ctx, ParamId::beaterTone, freq.value(u.x)));
    };
    g.addHandle(std::move(tone));

    p.valueAt(ParamId::beaterHard, "HARDNESS", 0, 0);
    p.valueAt(ParamId::beaterTone, "BEATER TONE", 1, 0);
    p.valueAt(ParamId::fmDepth, "FM DEPTH", 0, 1);
    p.valueAt(ParamId::fmRatio, "FM RATIO", 1, 1);
    p.valueAt(ParamId::fmDecayMs, "FM DECAY", 0, 2);
    p.valueAt(ParamId::clickAmt, "CLICK", 1, 2);
    p.setRole("The beater: what you hear before the pitch, and how the kick cuts through.");
    return page;
}

std::unique_ptr<Page> noisePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "IMPACT", [] { return std::string("Noise"); });
    Page& p = *page;
    stationTabs(p, ctx, Focus::impact, impactTabs());
    p.tokens(ParamId::noiseMode, "FILTER", 11.0f, 11.0f);
    auto& load = p.own<hba::kit::TextButton>(ctx, "Load sample", [&ctx] { ctx.model.browseClickSample(); }, 11.5f);
    auto& align = p.own<hba::kit::TextButton>(ctx, "Align", [&ctx] { ctx.model.alignClickSample(); }, 11.5f);
    auto& clear = p.own<hba::kit::TextButton>(ctx, "Clear", [&ctx] { ctx.model.clearClickSample(); }, 11.5f);
    p.place(load, kLeftX, 204.0f, 104.0f, 24.0f);
    p.place(align, kLeftX + 112.0f, 204.0f, 70.0f, 24.0f);
    p.place(clear, kLeftX + 190.0f, 204.0f, 70.0f, 24.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const bool has = ctx.model.hasClickSample();
        text(canvas, ctx, has ? "Sample  \xc2\xb7  " + ctx.model.clickSampleName() : std::string("No sample loaded"),
             p.px(kLeftX), p.px(236.0f), p.px(hba::kit::kLeftW + 20.0f), p.px(16.0f), 11.0f, has ? 0.8f : 0.4f);
    };
    p.onTick = [&ctx, &align, &clear, was = std::string("\x01")]() mutable {
        const bool has = ctx.model.hasClickSample();
        const std::string now = has ? ctx.model.clickSampleName() : std::string();
        if (now == was)
            return false;
        was = now;
        align.setEnabled(has);
        clear.setEnabled(has);
        return true;
    };

    const Axis freq{50.0f, 20000.0f, true};
    const Axis level{-48.0f, 12.0f};
    // The noise's level through its filter (the engine: filtered x level x 0.85, its rate held by noiseRateScale).
    const auto response = [&ctx](double f, const Hit& h) {
        const double fs = ctx.model.sampleRate();
        const double fc = kick::noiseFilterHz(h.v(ParamId::noiseHz), fs), q = kick::noiseFilterQ(h.v(ParamId::noiseQ));
        switch (static_cast<NoiseMode>(h.p.choice(ParamId::noiseMode))) {
        case NoiseMode::lp:
            return std::abs(kick::svfLowpass(f, fc, q, fs));
        case NoiseMode::hp:
            return std::abs(kick::svfHighpass(f, fc, q, fs));
        case NoiseMode::bp:
            break;
        }
        return std::abs(kick::svfBandpass(f, fc, q, fs));
    };
    auto& g = p.display();
    g.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    g.watch = [&ctx] { return playedKey(ctx); };
    g.onPaint = [&ctx, &g, freq, level, response,
                 traces = std::make_shared<std::array<Trace, 2>>()](visage::Canvas& canvas, Graph&) {
        const Hit h = playedHit(ctx);
        hba::kit::drawGrid(canvas, g, freq, freqLines(50.0f, 20000.0f), level, dbLines(-48.0f, 12.0f, 12.0f));
        const auto band = [&](const Hit& hit) {
            return sample<200>(freq, [&](float f) {
                return level.unit(static_cast<float>(toDb(hit.v(ParamId::noiseLevel) * 0.85 * response(f, hit))));
            });
        };
        if (moved(ctx, {ParamId::noiseHz, ParamId::noiseLevel, ParamId::noiseQ})) {
            (*traces)[0].set(band(restHit(ctx)), 0.0f, 1.0f);
            (*traces)[0].draw(canvas, g, Look::ghost);
        }
        (*traces)[1].set(band(h), 0.0f, 1.0f);
        (*traces)[1].draw(canvas, g, Look::light, 0.0f);
        hba::kit::drawCaption(canvas, g, "Noise  \xc2\xb7  its band, at the hit");
    };
    g.describe = [&ctx, freq, response](visage::Point u) -> std::string {
        const Hit h = playedHit(ctx);
        const double f = freq.value(u.x);
        if (h.v(ParamId::noiseLevel) < 1.0e-4 || h.v(ParamId::clickAmt) * h.slot.click * h.force <= 1.0e-4)
            return "Noise  silent (Noise or Click at 0)";
        const double decay = h.v(ParamId::noiseDecayMs) * 0.001;
        if (decay > h.lengthSec)
            return fmt("Noise  %s at %s  \xc2\xb7  cut by the hit's end at %s",
                       db(toDb(h.v(ParamId::noiseLevel) * 0.85 * response(f, h))).c_str(), hz(f).c_str(),
                       ms(h.lengthSec).c_str());
        return fmt("Noise  %s at %s  \xc2\xb7  fades to \xe2\x88\x92"
                   "60 dB in %s",
                   db(toDb(h.v(ParamId::noiseLevel) * 0.85 * response(f, h))).c_str(), hz(f).c_str(),
                   ms(h.v(ParamId::noiseDecayMs) * 0.001).c_str());
    };
    // Across moves its tone, up and down its level (where the band peaks).
    auto band = handle(ctx.model, "Noise", ParamId::noiseHz, ParamId::noiseLevel);
    band.place = [&ctx, freq, level, response](bool played) {
        const Hit h = played ? playedHit(ctx) : restHit(ctx);
        const double fc = kick::noiseFilterHz(h.v(ParamId::noiseHz), ctx.model.sampleRate());
        return visage::Point{
            freq.unit(static_cast<float>(fc)),
            std::clamp(level.unit(static_cast<float>(toDb(h.v(ParamId::noiseLevel) * 0.85 * response(fc, h)))), 0.0f,
                       1.0f)};
    };
    band.pick = [&ctx, freq, level, response](visage::Point u) {
        ctx.model.set(ParamId::noiseHz, storeFor(ctx, ParamId::noiseHz, freq.value(u.x)));
        const Hit h = restHit(ctx);
        const double fc = kick::noiseFilterHz(h.v(ParamId::noiseHz), ctx.model.sampleRate());
        const double gain = u.y <= 0.004f ? 0.0 : std::pow(10.0, level.value(u.y) / 20.0) / (0.85 * response(fc, h));
        ctx.model.set(ParamId::noiseLevel, storeFor(ctx, ParamId::noiseLevel, gain));
    };
    g.addHandle(std::move(band));

    p.valueAt(ParamId::noiseLevel, "NOISE", 0, 0);
    p.valueAt(ParamId::noiseHz, "NOISE TONE", 1, 0);
    p.valueAt(ParamId::noiseQ, "NOISE Q", 0, 1);
    p.valueAt(ParamId::noiseDecayMs, "NOISE DECAY", 1, 1);
    p.valueAt(ParamId::airWidth, "AIR WIDTH", 0, 2);
    p.valueAt(ParamId::clickWavMix, "SAMPLE", 1, 2);
    p.setRole("Noise gives the attack air and grit; a sample layers your own.");
    return page;
}

// ---------------------------------------------------------------------------------------------
// Shape: the three bands and the envelope's regions, the shaper, the box cut.

std::vector<std::string> shapeTabs() { return {"BALANCE", "SHAPER", "BOX CUT"}; }

// The envelope regions' weights at `ms` (dt/kick.h regionGainDb): Attack, Body, Tail.
std::array<double, 3> regionWeights(double timeMs) {
    return {std::exp(-0.5 * (timeMs / 5.5) * (timeMs / 5.5)),
            std::exp(-0.5 * ((timeMs - 24.0) / 18.0) * ((timeMs - 24.0) / 18.0)),
            1.0 / (1.0 + std::exp(-(timeMs - 58.0) / 14.0))};
}
constexpr std::array<double, 3> kRegionScale{6.5, 5.5, 7.0};
constexpr std::array<ParamId, 3> kRegionParams{ParamId::envAttack, ParamId::envPunch, ParamId::envTail};
constexpr std::array<double, 3> kRegionHandleMs{1.0, 24.0, 150.0};

std::unique_ptr<Page> balancePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SHAPE", [] { return std::string("Balance"); });
    Page& p = *page;
    stationTabs(p, ctx, Focus::shape, shapeTabs());
    constexpr float kHalf = (kCentreW - 16.0f) * 0.5f;

    // The three bands' levels. Sub's Glue share and all of Body go into the shaper: their levels drive it.
    const Axis band{0.0f, 1.0f};
    const Axis amount{0.0f, 1.25f};
    constexpr std::array<ParamId, 3> kBands{ParamId::subLevel, ParamId::bodyLevel, ParamId::clickLevel};
    constexpr std::array<float, 3> kBandX{0.18f, 0.5f, 0.82f};
    constexpr std::array<const char*, 3> kBandNames{"Sub", "Body", "Click"};
    auto& bars = p.display(kCentreX, kPlotTop, kHalf, kPlotH);
    bars.setInsets(30.0f, 20.0f, 6.0f, 30.0f);
    bars.watch = [&ctx] { return playedKey(ctx); };
    bars.onPaint = [&ctx, &bars, band, amount, kBands, kBandX, kBandNames](visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx.theme;
        const Hit h = playedHit(ctx);
        hba::kit::drawGrid(canvas, g, band, {}, amount,
                           {{0.0f, "0", false}, {0.5f, "50", false}, {1.0f, "100%", true}, {1.25f, "", false}});
        const float w = g.px(26.0f);
        for (std::size_t i = 0; i < kBands.size(); ++i) {
            const float x = g.toX(kBandX[i]);
            const float top = g.toY(amount.unit(static_cast<float>(h.v(kBands[i]))));
            canvas.setColor(i == 2 ? t.inkA(0.5f) : t.accentA(0.75f));
            canvas.rectangle(x - w * 0.5f, top, w, g.toY(0.0f) - top);
            caps(canvas, ctx, kBandNames[i], x - g.px(40.0f), g.toY(0.0f) + g.px(4.0f), g.px(12.0f), 0.5f, 9.5f,
                 visage::Font::kCenter, g.px(80.0f));
        }
        caps(canvas, ctx, "into the shaper", g.toX(kBandX[0]) - g.px(30.0f), g.toY(0.0f) + g.px(16.0f), g.px(12.0f),
             0.32f, 8.5f, visage::Font::kLeft);
        (void)bars;
        hba::kit::drawCaption(canvas, g, "Balance");
    };
    bars.describe = [&ctx, kBandX](visage::Point u) -> std::string {
        const Hit h = playedHit(ctx);
        const auto pct = [](double v) { return static_cast<int>(std::lround(v * 100.0)); };
        if (std::abs(u.x - kBandX[0]) < 0.12f)
            return fmt("Sub %d%%: %d%% of it into the shaper", pct(h.v(ParamId::subLevel)),
                       pct(h.v(ParamId::shaperGlue)));
        if (std::abs(u.x - kBandX[1]) < 0.12f)
            return fmt("Body %d%%: all into the shaper", pct(h.v(ParamId::bodyLevel)));
        if (std::abs(u.x - kBandX[2]) < 0.12f)
            return fmt("Click %d%%: round the shaper", pct(h.v(ParamId::clickLevel)));
        return {};
    };
    for (std::size_t i = 0; i < kBands.size(); ++i) {
        const ParamId id = kBands[i];
        auto h = handleY(ctx.model, kBandNames[i], id);
        h.place = [&ctx, amount, id, x = kBandX[i]](bool played) {
            return visage::Point{x, amount.unit(static_cast<float>(atPlay(ctx, id, played)))};
        };
        h.pick = [&ctx, amount, id](visage::Point u) { ctx.model.set(id, storeFor(ctx, id, amount.value(u.y))); };
        bars.addHandle(std::move(h));
    }

    // The envelope's regions: the gain Attack, Body and Tail add over the hit, over its level (the shade).
    const Axis time{0.0f, 0.4f, false, true};
    const Axis gain{-8.0f, 8.0f};
    auto& regions = p.display(kCentreX + kHalf + 16.0f, kPlotTop, kHalf, kPlotH);
    regions.setInsets(30.0f, 20.0f, 6.0f, 18.0f);
    regions.watch = [&ctx] { return playedKey(ctx); };
    regions.onPaint = [&ctx, &regions, time, gain,
                       traces = std::make_shared<std::array<Trace, 2>>()](visage::Canvas& canvas, Graph& g) {
        const Hit h = playedHit(ctx);
        hba::kit::drawGrid(canvas, g, time, msLines({10.0f, 50.0f, 100.0f, 200.0f}), gain,
                           {{-6.0f, "-6", false}, {0.0f, "0 dB", true}, {6.0f, "+6", false}});
        double peak = 1.0e-6;
        const auto env = sample<160>(time, [&](float s) { return h.envelopeAt(s); });
        for (float e : env)
            peak = std::max(peak, static_cast<double>(e));
        std::array<float, 160> shade{};
        for (std::size_t i = 0; i < shade.size(); ++i)
            shade[i] = static_cast<float>(env[i] / peak);
        (*traces)[0].set(shade, 0.0f, 1.0f);
        (*traces)[0].draw(canvas, g, Look::shade, 0.0f);
        (*traces)[1].set(
            sample<160>(time,
                        [&](float s) {
                            return gain.unit(static_cast<float>(kick::regionGainDb(
                                s * 1000.0, h.v(ParamId::envAttack), h.v(ParamId::envPunch), h.v(ParamId::envTail))));
                        }),
            0.0f, 1.0f);
        (*traces)[1].draw(canvas, g, Look::light, gain.unit(0.0f));
        (void)regions;
        hba::kit::drawCaption(canvas, g, "Regions  \xc2\xb7  over the level");
    };
    regions.describe = [&ctx, time](visage::Point u) -> std::string {
        const Hit h = playedHit(ctx);
        const double s = time.value(u.x), m = s * 1000.0;
        if (s > h.lengthSec)
            return fmt("After the hit (%s)", ms(h.lengthSec).c_str());
        const auto w = regionWeights(m);
        const double total =
            kick::regionGainDb(m, h.v(ParamId::envAttack), h.v(ParamId::envPunch), h.v(ParamId::envTail));
        const std::size_t top = static_cast<std::size_t>(std::max_element(w.begin(), w.end()) - w.begin());
        // Each region's span: where it has at least half its effect.
        static constexpr std::array<const char*, 3> kSpans{"Attack 0\xe2\x80\x93"
                                                           "6.5 ms",
                                                           "Body 3\xe2\x80\x93"
                                                           "45 ms",
                                                           "Tail from 58 ms"};
        return fmt("%s: %s at %s", kSpans[top], db(total).c_str(), ms(s).c_str());
    };
    for (std::size_t r = 0; r < 3; ++r) {
        static constexpr std::array<const char*, 3> kNames{"Attack", "Body", "Tail"};
        const ParamId id = kRegionParams[r];
        auto h = handleY(ctx.model, kNames[r], id);
        const double at = kRegionHandleMs[r];
        h.place = [&ctx, time, gain, at](bool played) {
            const double g =
                kick::regionGainDb(at, atPlay(ctx, ParamId::envAttack, played), atPlay(ctx, ParamId::envPunch, played),
                                   atPlay(ctx, ParamId::envTail, played));
            return visage::Point{time.unit(static_cast<float>(at * 0.001)), gain.unit(static_cast<float>(g))};
        };
        // The amount that puts the curve at the pointer here, less what the other two regions add here.
        h.pick = [&ctx, gain, at, r, id](visage::Point u) {
            const auto w = regionWeights(at);
            double others = 0.0;
            for (std::size_t j = 0; j < 3; ++j)
                if (j != r)
                    others += kRegionScale[j] * atRest(ctx, kRegionParams[j]) * w[j];
            ctx.model.set(id, storeFor(ctx, id, (gain.value(u.y) - others) / (kRegionScale[r] * w[r])));
        };
        regions.addHandle(std::move(h));
    }

    p.valueAt(ParamId::subLevel, "SUB", 0, 0);
    p.valueAt(ParamId::bodyLevel, "BODY", 1, 0);
    p.valueAt(ParamId::clickLevel, "CLICK BAND", 0, 1);
    p.valueAt(ParamId::shaperGlue, "GLUE", 1, 1);
    p.valueAt(ParamId::envAttack, "ATTACK", 0, 2);
    p.valueAt(ParamId::envPunch, "BODY REGION", 1, 2);
    p.valueAt(ParamId::envTail, "TAIL", 0, 3);
    p.valueAt(ParamId::tight, "TIGHT", 1, 3);
    p.setRole("Balance sub, body and click, and set how long each part lasts.");
    return page;
}

std::unique_ptr<Page> shaperPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SHAPE", [&ctx] { return choiceOf(ctx, ParamId::shaperType); });
    Page& p = *page;
    stationTabs(p, ctx, Focus::shape, shapeTabs());
    p.chooser(ParamId::shaperType, "SHAPER");
    const Axis in{-1.5f, 1.5f};
    const Axis out{-1.5f, 1.5f};
    auto& g = p.display(kCentreX, kPlotTop, kPlotH, kPlotH);
    g.setInsets(30.0f, 20.0f, 6.0f, 18.0f);
    g.watch = [&ctx] { return playedKey(ctx); };
    // The static transfer, at the drive that plays (Drive x the slot's drive) for a full-level hit.
    const auto transfer = [](const Hit& h, double x) {
        return dt::shaper::transfer(static_cast<ShaperType>(h.p.choice(ParamId::shaperType)), x, h.drive(), 1.0);
    };
    g.onPaint = [&ctx, &g, in, out, transfer, traces = std::make_shared<std::array<Trace, 3>>()](visage::Canvas& canvas,
                                                                                                 Graph&) {
        const Hit h = playedHit(ctx);
        const std::vector<GridLine> lines{{-1.0f, "-1", false}, {0.0f, "0", true}, {1.0f, "1", false}};
        hba::kit::drawGrid(canvas, g, in, lines, out, lines);
        (*traces)[0].set(sample<200>(in, [&](float x) { return out.unit(x); }), 0.0f, 1.0f);
        (*traces)[0].draw(canvas, g, Look::ghost, -1.0f, 0.4f); // straight through, for reference
        if (moved(ctx, {ParamId::drive})) {
            const Hit rest = restHit(ctx);
            (*traces)[1].set(sample<200>(in, [&](float x) { return out.unit(static_cast<float>(transfer(rest, x))); }),
                             0.0f, 1.0f);
            (*traces)[1].draw(canvas, g, Look::ghost);
        }
        (*traces)[2].set(sample<200>(in, [&](float x) { return out.unit(static_cast<float>(transfer(h, x))); }), 0.0f,
                         1.0f);
        (*traces)[2].draw(canvas, g, Look::light);
        hba::kit::drawCaption(canvas, g, "Transfer");
    };
    g.describe = [&ctx, in, transfer](visage::Point u) -> std::string {
        const Hit h = playedHit(ctx);
        const double x = in.value(u.x);
        if (std::abs(x) < 0.01)
            return {};
        const double y = transfer(h, x);
        return fmt("In %+.2f  \xe2\x86\x92  out %+.2f  (%s)", x, y, db(toDb(std::abs(y)) - toDb(std::abs(x))).c_str());
    };
    // On the curve where a full-scale input lands; a drag moves Drive by how far it goes (where full scale lands
    // barely moves for the clippers and turns back on itself for the folders).
    auto drive = handleY(ctx.model, "Drive", ParamId::drive);
    drive.place = [&ctx, in, out, transfer](bool played) {
        const Hit h = played ? playedHit(ctx) : restHit(ctx);
        return visage::Point{in.unit(1.0f), out.unit(static_cast<float>(transfer(h, 1.0)))};
    };
    drive.follow = false;
    g.addHandle(std::move(drive));
    p.onTick = [&ctx, last = 0.0f]() mutable {
        const Hit h = playedHit(ctx);
        const float key = static_cast<float>(h.drive() * 1000.0 + h.v(ParamId::shaperGlue) * 7.0);
        const bool changed = key != last;
        last = key;
        return changed;
    };
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const Hit h = playedHit(ctx);
        const float x = p.px(kCentreX + kPlotH + 24.0f), w = p.px(kCentreW - kPlotH - 24.0f);
        caps(canvas, ctx, "Drive as it plays", x, p.px(40.0f), p.px(12.0f), 0.42f);
        text(
            canvas, ctx,
            fmt("%.0f%%  \xc3\x97  slot %.2f  =  %.0f%%", h.v(ParamId::drive) * 100.0, h.slot.drive, h.drive() * 100.0),
            x, p.px(56.0f), w, p.px(18.0f), 12.0f, 0.85f);
        caps(canvas, ctx, "Into it", x, p.px(92.0f), p.px(12.0f), 0.42f);
        text(canvas, ctx, fmt("Body, and %.0f%% of Sub", h.v(ParamId::shaperGlue) * 100.0), x, p.px(108.0f), w,
             p.px(18.0f), 12.0f, 0.85f);
    };
    p.valueAt(ParamId::drive, "DRIVE", 0, 0);
    p.valueAt(ParamId::shaperGlue, "GLUE", 1, 0);
    p.valueAt(ParamId::bodyLevel, "BODY", 0, 1);
    p.valueAt(ParamId::subLevel, "SUB", 1, 1);
    p.setRole("Drive adds harmonics so the kick reads on small speakers; Body's level drives it too.");
    return page;
}

std::unique_ptr<Page> boxPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SHAPE", [] { return std::string("Box cut"); });
    Page& p = *page;
    stationTabs(p, ctx, Focus::shape, shapeTabs());
    p.toggle(ParamId::boxZeroPhase, "Zero-phase: a gain on each partial");
    const Axis freq{30.0f, 3000.0f, true};
    const Axis gain{-21.0f, 3.0f};
    const auto boxDb = [&ctx](double f, const Hit& h) {
        return kick::boxCutGainDb(f, h.v(ParamId::boxCutHz), h.boxDepthDb, h.p.flag(ParamId::boxZeroPhase),
                                  ctx.model.sampleRate());
    };
    auto& g = p.display();
    g.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    g.watch = [&ctx] { return playedKey(ctx); };
    g.onPaint = [&ctx, &g, freq, gain, boxDb, traces = std::make_shared<std::array<Trace, 2>>()](visage::Canvas& canvas,
                                                                                                 Graph&) {
        const auto& t = ctx.theme;
        const Hit h = playedHit(ctx);
        hba::kit::drawGrid(canvas, g, freq, freqLines(30.0f, 3000.0f), gain, dbLines(-18.0f, 0.0f, 6.0f));
        // The span the fundamental sweeps through: what the cut acts on as the pitch passes.
        const float x0 = g.toX(std::clamp(freq.unit(static_cast<float>(h.baseHz)), 0.0f, 1.0f));
        const float x1 = g.toX(std::clamp(freq.unit(static_cast<float>(h.pitchAt(0.0))), 0.0f, 1.0f));
        canvas.setColor(t.inkA(0.05f));
        canvas.rectangle(x0, g.plotY(), std::max(0.0f, x1 - x0), g.plotH());
        caps(canvas, ctx, "the sweep", x0 + g.px(4.0f), g.toY(0.0f) - g.px(14.0f), g.px(12.0f), 0.3f, 8.5f);
        if (moved(ctx, {ParamId::boxCutHz, ParamId::boxCutDb, ParamId::tight})) {
            const Hit rest = restHit(ctx);
            (*traces)[0].set(sample<200>(freq, [&](float f) { return gain.unit(static_cast<float>(boxDb(f, rest))); }),
                             0.0f, 1.0f);
            (*traces)[0].draw(canvas, g, Look::ghost);
        }
        (*traces)[1].set(sample<200>(freq, [&](float f) { return gain.unit(static_cast<float>(boxDb(f, h))); }), 0.0f,
                         1.0f);
        (*traces)[1].draw(canvas, g, Look::light, gain.unit(0.0f));
        hba::kit::drawCaption(canvas, g,
                              h.p.flag(ParamId::boxZeroPhase) ? "Box cut  \xc2\xb7  zero-phase"
                                                              : "Box cut  \xc2\xb7  minimum-phase band-pass");
    };
    g.describe = [&ctx, freq, boxDb](visage::Point u) -> std::string {
        const Hit h = playedHit(ctx);
        const double f = freq.value(u.x), d = boxDb(f, h);
        // When the sweep passes this frequency, if it does.
        std::string when;
        if (f >= h.baseHz && f <= h.pitchAt(0.0)) {
            for (int i = 0; i <= 400; ++i) {
                const double s = h.lengthSec * static_cast<double>(i) / 400.0;
                if (h.pitchAt(s) <= f) {
                    when = "  \xc2\xb7  the sweep passes here at " + ms(s);
                    break;
                }
            }
        }
        if (std::abs(std::log2(f / h.v(ParamId::boxCutHz))) < 0.1 && h.boxDepthDb > 0.05)
            return fmt("Box cut  %s at %s, where boxy lives%s", db(-h.boxDepthDb).c_str(),
                       hz(h.v(ParamId::boxCutHz)).c_str(), when.c_str());
        return fmt("%s at %s%s", db(d).c_str(), hz(f).c_str(), when.c_str());
    };
    // On the cut's centre: across its tune, down its depth (as it plays: Box cut + 2.5 dB x Tight).
    auto cut = handle(ctx.model, "Box cut", ParamId::boxCutHz, ParamId::boxCutDb);
    cut.place = [&ctx, freq, gain](bool played) {
        const Hit h = played ? playedHit(ctx) : restHit(ctx);
        return visage::Point{freq.unit(static_cast<float>(h.v(ParamId::boxCutHz))),
                             gain.unit(static_cast<float>(-h.boxDepthDb))};
    };
    cut.pick = [&ctx, freq, gain](visage::Point u) {
        ctx.model.set(ParamId::boxCutHz, storeFor(ctx, ParamId::boxCutHz, freq.value(u.x)));
        const double depth = std::max(0.0, -static_cast<double>(gain.value(u.y)));
        ctx.model.set(ParamId::boxCutDb, storeFor(ctx, ParamId::boxCutDb, depth - 2.5 * atRest(ctx, ParamId::tight)));
    };
    g.addHandle(std::move(cut));
    p.valueAt(ParamId::boxCutHz, "BOX TUNE", 0, 0);
    p.valueAt(ParamId::boxCutDb, "BOX CUT", 1, 0);
    p.valueAt(ParamId::tight, "TIGHT", 0, 1);
    p.setRole("Cut the boxy band the sweep passes through; Tight deepens it.");
    return page;
}

// ---------------------------------------------------------------------------------------------
// Master: the rotator and the disperser, then the output and its ceiling.

std::vector<std::string> masterTabs() { return {"PHASE", "OUTPUT"}; }

std::unique_ptr<Page> phasePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MASTER", [] { return std::string("Phase"); });
    Page& p = *page;
    stationTabs(p, ctx, Focus::master, masterTabs());
    constexpr float kHalf = (kCentreW - 16.0f) * 0.5f;
    const Axis freq{20.0f, 2000.0f, true};
    const Axis phase{-180.0f, 180.0f};
    constexpr double kRotorHandleHz = 60.0;

    auto& rotor = p.display(kCentreX, kPlotTop, kHalf, kPlotH);
    rotor.setInsets(34.0f, 20.0f, 6.0f, 18.0f);
    rotor.watch = [&ctx] { return playedKey(ctx); };
    rotor.onPaint = [&ctx, &rotor, freq, phase,
                     traces = std::make_shared<std::array<Trace, 2>>()](visage::Canvas& canvas, Graph& g) {
        const double fs = ctx.model.sampleRate();
        hba::kit::drawGrid(canvas, g, freq, freqLines(20.0f, 2000.0f), phase,
                           {{-180.0f, "-180\xc2\xb0", false},
                            {-90.0f, "", false},
                            {0.0f, "0", true},
                            {90.0f, "", false},
                            {180.0f, "180\xc2\xb0", false}});
        const auto curve = [&](double deg) {
            return sample<200>(
                freq, [&](float f) { return phase.unit(static_cast<float>(kick::rotatorPhaseDeg(f, deg, fs))); });
        };
        if (moved(ctx, {ParamId::phaseRotate})) {
            (*traces)[0].set(curve(atRest(ctx, ParamId::phaseRotate)), 0.0f, 1.0f);
            (*traces)[0].draw(canvas, g, Look::ghost);
        }
        const double deg = atPlay(ctx, ParamId::phaseRotate, ctx.model.sounding());
        (*traces)[1].set(curve(deg), 0.0f, 1.0f);
        (*traces)[1].draw(canvas, g, Look::light);
        (void)rotor;
        // Founder's call pending: 0 degrees bypasses the rotator, so the first degree also adds its chain's phase.
        hba::kit::drawCaption(canvas, g,
                              kick::rotatorActive(deg) ? "Rotator  \xc2\xb7  any angle adds its chain's phase"
                                                       : "Rotator  \xc2\xb7  bypassed at 0\xc2\xb0");
    };
    rotor.describe = [&ctx, freq](visage::Point u) -> std::string {
        const double f = freq.value(u.x);
        const double deg = atPlay(ctx, ParamId::phaseRotate, ctx.model.sounding());
        if (!kick::rotatorActive(deg))
            return fmt("%s: untouched (0\xc2\xb0 bypasses it)", hz(f).c_str());
        return fmt("At %s the kick turns %+.0f\xc2\xb0", hz(f).c_str(),
                   kick::rotatorPhaseDeg(f, deg, ctx.model.sampleRate()));
    };
    auto turn = handleY(ctx.model, "Phase rotate", ParamId::phaseRotate);
    turn.place = [&ctx, freq, phase](bool played) {
        const double deg = atPlay(ctx, ParamId::phaseRotate, played);
        return visage::Point{
            freq.unit(static_cast<float>(kRotorHandleHz)),
            phase.unit(static_cast<float>(kick::rotatorPhaseDeg(kRotorHandleHz, deg, ctx.model.sampleRate())))};
    };
    turn.follow = false; // the phase there wraps round: a drag turns the angle by how far it goes
    rotor.addHandle(std::move(turn));

    // The disperser: how long each frequency is delayed, and (the founder's call pending) how its dry/wet mix
    // dips the level, which an all-pass alone would not.
    // Its scale reaches past the most the tune can delay (at full amount), in 2 ms steps; a drag keeps the scale
    // it started on, so moving the tune never rescales the plot under the pointer.
    const auto frozen = std::make_shared<std::pair<double, Axis>>(-1.0, Axis{});
    const auto delayAxis = [&ctx, freq, frozen](bool played) {
        if (ctx.now - frozen->first < 0.25)
            return frozen->second;
        const double corner = atPlay(ctx, ParamId::disperseHz, played);
        double peak = 0.0;
        for (int i = 0; i <= 64; ++i)
            peak = std::max(peak, kick::disperserGroupDelayMs(freq.value(static_cast<float>(i) / 64.0f), 1.0, corner,
                                                              ctx.model.sampleRate()));
        return Axis{0.0f, static_cast<float>(std::max(2.0, std::ceil(peak * 1.15 / 2.0) * 2.0))};
    };
    auto& disperse = p.display(kCentreX + kHalf + 16.0f, kPlotTop, kHalf, kPlotH);
    disperse.setInsets(34.0f, 20.0f, 6.0f, 18.0f);
    disperse.watch = [&ctx] { return playedKey(ctx); };
    disperse.onPaint = [&ctx, &disperse, freq, delayAxis, trace = std::make_shared<Trace>()](visage::Canvas& canvas,
                                                                                             Graph& g) {
        const bool played = ctx.model.sounding();
        const double fs = ctx.model.sampleRate();
        const Axis delay = delayAxis(played);
        std::vector<GridLine> lines;
        const int step = std::max(1, static_cast<int>(delay.max) / 4);
        for (int d = 0; d <= static_cast<int>(delay.max); d += step)
            lines.push_back({static_cast<float>(d), std::to_string(d) + (d == 0 ? " ms" : ""), d == 0});
        hba::kit::drawGrid(canvas, g, freq, freqLines(20.0f, 2000.0f), delay, lines);
        const double amount = atPlay(ctx, ParamId::disperseAmt, played),
                     corner = atPlay(ctx, ParamId::disperseHz, played);
        trace->set(sample<200>(freq,
                               [&](float f) {
                                   return delay.unit(
                                       static_cast<float>(kick::disperserGroupDelayMs(f, amount, corner, fs)));
                               }),
                   0.0f, 1.0f);
        trace->draw(canvas, g, Look::light, 0.0f);
        double dip = 0.0;
        for (int i = 0; i <= 200; ++i)
            dip = std::min(dip, kick::gainDb(kick::disperserResponse(freq.value(static_cast<float>(i) / 200.0f), amount,
                                                                     corner, fs)));
        (void)disperse;
        hba::kit::drawCaption(
            canvas, g, dip < -0.05 ? fmt("Delay  \xc2\xb7  mix dips %.1f dB", -dip) : std::string("Group delay"));
    };
    disperse.describe = [&ctx, freq](visage::Point u) -> std::string {
        const bool played = ctx.model.sounding();
        const double f = freq.value(u.x), fs = ctx.model.sampleRate();
        const double amount = atPlay(ctx, ParamId::disperseAmt, played),
                     corner = atPlay(ctx, ParamId::disperseHz, played);
        if (amount <= 1.0e-4)
            return "Disperser  off";
        return fmt("%s: delayed %.2f ms, %s", hz(f).c_str(), kick::disperserGroupDelayMs(f, amount, corner, fs),
                   db(kick::gainDb(kick::disperserResponse(f, amount, corner, fs))).c_str());
    };
    auto corner = handle(ctx.model, "Disperser", ParamId::disperseHz, ParamId::disperseAmt);
    corner.place = [&ctx, freq, delayAxis](bool played) {
        const Axis delay = delayAxis(played);
        const double f = atPlay(ctx, ParamId::disperseHz, played), amount = atPlay(ctx, ParamId::disperseAmt, played);
        return visage::Point{
            freq.unit(static_cast<float>(f)),
            delay.unit(static_cast<float>(kick::disperserGroupDelayMs(f, amount, f, ctx.model.sampleRate())))};
    };
    corner.pick = [&ctx, freq, delayAxis, frozen](visage::Point u) {
        const Axis delay = delayAxis(false);
        *frozen = {ctx.now, delay};
        const auto& s = spec(ParamId::disperseHz);
        const float f = std::clamp(freq.value(u.x), s.min, s.max);
        ctx.model.set(ParamId::disperseHz, storeFor(ctx, ParamId::disperseHz, f));
        const double fs = ctx.model.sampleRate();
        const double tune = atRest(ctx, ParamId::disperseHz);
        const float amount = solve(0.0f, 1.0f, delay.value(u.y),
                                   [&](float a) { return kick::disperserGroupDelayMs(tune, a, tune, fs); });
        ctx.model.set(ParamId::disperseAmt, storeFor(ctx, ParamId::disperseAmt, amount));
    };
    disperse.addHandle(std::move(corner));

    p.valueAt(ParamId::phaseRotate, "PHASE ROTATE", 0, 0);
    p.valueAt(ParamId::disperseAmt, "DISPERSER", 0, 1);
    p.valueAt(ParamId::disperseHz, "DISPERSER TUNE", 1, 1);
    p.setRole("Turn its phase against the bass and keep its peaks under the ceiling.");
    return page;
}

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MASTER", [] { return std::string("Output"); });
    Page& p = *page;
    stationTabs(p, ctx, Focus::master, masterTabs());
    p.toggle(ParamId::limitOn, "Limit at the ceiling");
    const Axis in{0.0f, 1.5f};
    const Axis out{0.0f, 1.5f};
    const auto bound = [&ctx](bool played) {
        return kick::ceiling(atPlay(ctx, ParamId::ceilingDb, played), ctx.model.get(ParamId::limitOn) > 0.5f);
    };
    auto& g = p.display(kCentreX, kPlotTop, kPlotH, kPlotH);
    g.setInsets(30.0f, 20.0f, 6.0f, 18.0f);
    g.watch = [&ctx] { return playedKey(ctx); };
    g.onPaint = [&ctx, &g, in, out, bound, traces = std::make_shared<std::array<Trace, 2>>()](visage::Canvas& canvas,
                                                                                              Graph&) {
        const auto& t = ctx.theme;
        const bool played = ctx.model.sounding();
        const bool limit = ctx.model.get(ParamId::limitOn) > 0.5f;
        const double ceilingDb = atPlay(ctx, ParamId::ceilingDb, played);
        const std::vector<GridLine> lines{{0.5f, "0.5", false}, {1.0f, "1", true}};
        hba::kit::drawGrid(canvas, g, in, lines, out, lines);
        const auto c = bound(played);
        hline(canvas, g.plotX(), g.toY(out.unit(static_cast<float>(c.bound))), g.plotW(), std::max(1.0f, g.px(1.0f)),
              t.accentA(0.35f));
        vline(canvas, g.toX(in.unit(static_cast<float>(c.knee))), g.plotY(), g.plotH(), std::max(1.0f, g.px(1.0f)),
              t.inkA(0.12f));
        (*traces)[0].set(sample<200>(in, [&](float x) { return out.unit(x); }), 0.0f, 1.0f);
        (*traces)[0].draw(canvas, g, Look::ghost, -1.0f, 0.4f);
        (*traces)[1].set(
            sample<200>(
                in, [&](float x) { return out.unit(static_cast<float>(kick::ceilingTransfer(x, ceilingDb, limit))); }),
            0.0f, 1.0f);
        (*traces)[1].draw(canvas, g, Look::light);
        hba::kit::drawCaption(canvas, g, "Sample-peak ceiling");
    };
    g.describe = [&ctx, in](visage::Point u) -> std::string {
        const bool played = ctx.model.sounding(), limit = ctx.model.get(ParamId::limitOn) > 0.5f;
        const double ceilingDb = atPlay(ctx, ParamId::ceilingDb, played);
        const double x = in.value(u.x);
        if (x < 1.0e-3)
            return {};
        const auto c = kick::ceiling(ceilingDb, limit);
        const double y = kick::ceilingTransfer(x, ceilingDb, limit);
        if (x <= c.knee)
            return fmt("%.1f dBFS passes untouched", toDb(x));
        return fmt("%.1f dBFS in, %.1f out: %s", toDb(x), toDb(y),
                   limit ? fmt("held under %.1f", toDb(c.bound)).c_str() : "safety clip (Limit off)");
    };
    auto ceiling = handleY(ctx.model, "Ceiling", ParamId::ceilingDb);
    ceiling.place = [out, bound](bool played) {
        return visage::Point{0.92f, out.unit(static_cast<float>(bound(played).bound))};
    };
    ceiling.pick = [&ctx, out](visage::Point u) {
        if (ctx.model.get(ParamId::limitOn) < 0.5f) // Limit off: a fixed safety clip, the Ceiling unused
            return;
        ctx.model.set(ParamId::ceilingDb,
                      storeFor(ctx, ParamId::ceilingDb, toDb(std::max(1.0e-3, static_cast<double>(out.value(u.y))))));
    };
    g.addHandle(std::move(ceiling));
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const auto& v = ctx.model.visuals();
        const float x = p.px(kCentreX + kPlotH + 24.0f), w = p.px(kCentreW - kPlotH - 24.0f);
        caps(canvas, ctx, "Holding now", x, p.px(40.0f), p.px(12.0f), 0.42f);
        text(canvas, ctx, v.limiterGrDb > 0.05f ? fmt("%.1f dB", static_cast<double>(v.limiterGrDb)) : std::string("—"),
             x, p.px(56.0f), w, p.px(18.0f), 12.0f, 0.85f);
        caps(canvas, ctx, "True peak out", x, p.px(92.0f), p.px(12.0f), 0.42f);
        text(canvas, ctx, fmt("%.1f dBTP", static_cast<double>(v.truePeakDb)), x, p.px(108.0f), w, p.px(18.0f), 12.0f,
             0.85f);
    };
    p.onTick = [&ctx, last = -1.0f]() mutable {
        const auto& v = ctx.model.visuals();
        const float key = std::round(v.limiterGrDb * 10.0f) + std::round(v.truePeakDb * 10.0f) * 1000.0f;
        const bool changed = key != last;
        last = key;
        return changed;
    };
    p.valueAt(ParamId::outputDb, "OUTPUT", 0, 0);
    p.valueAt(ParamId::ceilingDb, "CEILING", 1, 0).setRelevant([&ctx] {
        return ctx.model.get(ParamId::limitOn) > 0.5f;
    });
    p.setRole("Set the level; the ceiling then holds its sample peaks (not the ones between samples).");
    return page;
}

// ---------------------------------------------------------------------------------------------
// Compose: the kit's four slots and the pattern that plays them.

void loadGroove(Context& ctx, int which) {
    auto pat = ctx.model.pattern();
    for (auto& st : pat.steps)
        st = {0, 0, 1};
    if (which == 0) {
        const auto slots = pat.slots;
        pat = defaultComposePattern();
        pat.slots = slots;
    } else if (which == 1) { // halftime
        pat.steps[0] = {124, 0, 1};
        pat.steps[7] = {74, 1, 1};
        pat.steps[10] = {108, 3, 1};
        pat.steps[16] = {124, 0, 1};
        pat.steps[23] = {70, 1, 1};
        pat.steps[28] = {104, 2, 2};
    } else if (which == 2) { // four to the floor
        for (std::size_t i = 0; i < pat.steps.size(); i += 4)
            pat.steps[i] = {120, 0, 1};
        pat.steps[15] = {86, 1, 1};
        pat.steps[30] = {98, 2, 2};
    }
    if (pat == ctx.model.pattern())
        return;
    ctx.model.beginPatternEdit();
    ctx.model.setPattern(pat);
    ctx.model.endPatternEdit();
}

std::unique_ptr<Page> composePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "COMPOSE", [] { return std::string("Compose"); });
    Page& p = *page;
    p.toggle(ParamId::seqRun, "Play the pattern");
    p.tokens(ParamId::seqSteps, "STEPS", 11.0f, 12.0f);
    p.tokens(ParamId::seqRate, "RATE", 11.0f, 12.0f);
    auto& reference = p.own<hba::kit::Chooser>(ctx, ParamId::refBassMode, "REFERENCE SUB");
    p.place(reference, kRightX, 222.0f, kRightW, 22.0f);
    auto* grid = p.adopt(makeStepGrid(ctx));
    p.place(*grid, kCentreX, 20.0f, kCentreW, 122.0f);
    auto* slots = p.adopt(makeSlotTable(ctx));
    p.place(*slots, kCentreX, 154.0f, kCentreW, 120.0f);
    p.valueAt(ParamId::seqSwing, "SWING", 0, 0);
    p.valueAt(ParamId::slotMorph, "MORPH", 1, 0);
    static constexpr std::array<const char*, 4> kGrooves{"2-step", "Half", "4/4", "Clear"};
    for (int i = 0; i < 4; ++i) {
        auto& b = p.own<hba::kit::TextButton>(
            ctx, kGrooves[static_cast<std::size_t>(i)], [&ctx, i] { loadGroove(ctx, i == 3 ? 3 : i); }, 11.0f);
        p.place(b, kRightX + static_cast<float>(i) * 76.0f, 82.0f, 68.0f, 24.0f);
    }
    auto& midi = p.own<hba::kit::DragOut>(
        ctx, "MIDI",
        [] {
            hba::kit::DragOut::Status s;
            s.ready = true; // written as it is dragged
            return s;
        },
        [] {}, [&ctx] { ctx.model.dragPatternMidi(); });
    p.place(midi, kRightX, 130.0f, kRightW, 32.0f);
    auto& loop = p.own<hba::kit::DragOut>(
        ctx, "Loop WAV",
        [&ctx] {
            hba::kit::DragOut::Status s;
            const auto state = ctx.model.exportState(ExportKind::loop);
            s.ready = state == ExportState::ready;
            s.working = state == ExportState::rendering;
            s.failed = state == ExportState::failed;
            return s;
        },
        [&ctx] { ctx.model.startExport(ExportKind::loop); }, [&ctx] { ctx.model.dragExport(ExportKind::loop); });
    p.place(loop, kRightX, 172.0f, kRightW, 32.0f);
    p.setRole("Arrange the kit's four slots into a pattern; drag it out as MIDI or audio.");
    return page;
}

// ---------------------------------------------------------------------------------------------
// Motion: the envelopes and the LFO (drawn curves, with the shape shelf), the matrix and the responses.

std::unique_ptr<Page> envelopePage(Context& ctx, int index) {
    const std::string name = std::string(kModulatorNames[static_cast<std::size_t>(index)]);
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  " + name, [name] { return name; });
    Page& p = *page;
    auto& length = p.own<Tape>(ctx, envTimeParam(index), "TIME");
    auto& depth = p.own<Tape>(ctx, envDepthParam(index), "DEPTH");
    auto* editor = p.adopt(hba::kit::makeCurveEditor(ctx, index));
    auto* shelf = p.adopt(hba::kit::makeShapeShelf(ctx, index));
    p.onLayout = [&p, &length, &depth, editor, shelf] {
        length.setBounds(p.px(kCentreX), p.px(14.0f), p.px(kCentreW), p.px(46.0f));
        depth.setBounds(p.px(kCentreX), p.px(62.0f), p.px(kCentreW), p.px(46.0f));
        shelf->setBounds(p.px(kCentreX), p.px(118.0f), p.px(kCentreW), p.px(152.0f));
        editor->setBounds(p.px(kRightX - 40.0f), p.px(20.0f), p.px(kRightW + 40.0f), p.height() - p.px(30.0f));
    };
    p.setRole("Plays once from every hit, over its time.");
    return page;
}

std::unique_ptr<Page> lfoPage(Context& ctx) {
    const int index = static_cast<int>(Modulator::lfo);
    auto page =
        std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  LFO", [&ctx] { return choiceOf(ctx, ParamId::lfoShape); });
    Page& p = *page;
    p.tokens(ParamId::lfoShape, nullptr, 11.0f, 11.0f);
    p.tokens(ParamId::lfoMode, "MODE", 11.0f, 11.0f);
    p.leftValue(ParamId::lfoDepth, "DEPTH");
    const auto freeClock = [&ctx] { return choiceIndex(ctx, ParamId::lfoMode) >= 2; };
    auto& rate = p.own<Tape>(ctx, ParamId::lfoRate, "RATE");
    rate.setTickText([](float v) {
        const auto& s = spec(ParamId::lfoRate);
        const auto i = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1));
        return std::string(s.choices[i]);
    });
    auto& hz = p.own<Tape>(ctx, ParamId::lfoHz, "RATE");
    auto& phase = p.own<Tape>(ctx, ParamId::lfoPhase, "PHASE");
    auto* editor = p.adopt(hba::kit::makeCurveEditor(ctx, index));
    auto* shelf = p.adopt(hba::kit::makeShapeShelf(ctx, index));
    auto before = std::move(p.onLayout);
    p.onLayout = [&p, &rate, &hz, &phase, editor, shelf, before = std::move(before)] {
        if (before)
            before();
        rate.setBounds(p.px(kCentreX), p.px(14.0f), p.px(kCentreW), p.px(46.0f));
        hz.setBounds(p.px(kCentreX), p.px(14.0f), p.px(kCentreW), p.px(46.0f));
        phase.setBounds(p.px(kCentreX), p.px(62.0f), p.px(kCentreW), p.px(46.0f));
        shelf->setBounds(p.px(kCentreX), p.px(118.0f), p.px(kCentreW), p.px(152.0f));
        editor->setBounds(p.px(kRightX - 40.0f), p.px(20.0f), p.px(kRightW + 40.0f), p.height() - p.px(30.0f));
    };
    // Free clocks are read in Hz, synced ones in note values: show the one in play.
    p.onTick = [&rate, &hz, freeClock, was = -1]() mutable {
        const int now = freeClock() ? 1 : 0;
        if (now == was)
            return false;
        was = now;
        rate.setVisible(now == 0);
        hz.setVisible(now == 1);
        return true;
    };
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    auto* editor = p.adopt(hba::kit::makeMatrixEditor(ctx));
    p.place(*editor, kCentreX, 40.0f, kRightX + kRightW - kCentreX, 232.0f); // under its caption, as Valence's
    auto& responses = p.own<hba::kit::TextButton>(ctx, "Responses", [&ctx] {
        if (ctx.openMapping)
            ctx.openMapping(hba::kit::kNoSource, -1);
    });
    responses.setJustification(visage::Font::kLeft); // on the left column's edge, under the title
    p.place(responses, kLeftX, 110.0f, 120.0f, 28.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "Routes", p.px(kCentreX), p.px(24.0f), p.px(12.0f), 0.5f);
    };
    return page;
}

std::unique_ptr<Page> responsesPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  RESPONSES", [&ctx] { return hba::kit::mappingTitle(ctx); });
    Page& p = *page;
    auto* editor = p.adopt(hba::kit::makeMappingEditor(ctx));
    p.onLayout = [&p, editor] { editor->setBounds(0.0f, 0.0f, p.width(), p.height()); };
    return page;
}

class Deck final : public Panel {
  public:
    explicit Deck(Context& ctx) : Panel(ctx) {
        pages_.push_back(playPage(ctx));
        pages_.push_back(coreSweepPage(ctx));
        pages_.push_back(corePartialsPage(ctx));
        pages_.push_back(coreCurvesPage(ctx));
        pages_.push_back(beaterPage(ctx));
        pages_.push_back(noisePage(ctx));
        pages_.push_back(balancePage(ctx));
        pages_.push_back(shaperPage(ctx));
        pages_.push_back(boxPage(ctx));
        pages_.push_back(phasePage(ctx));
        pages_.push_back(outputPage(ctx));
        pages_.push_back(composePage(ctx));
        motion_ = pages_.size();
        pages_.push_back(envelopePage(ctx, static_cast<int>(Modulator::env1)));
        pages_.push_back(envelopePage(ctx, static_cast<int>(Modulator::env2)));
        pages_.push_back(lfoPage(ctx));
        pages_.push_back(matrixPage(ctx));
        pages_.push_back(responsesPage(ctx));
        pages_.push_back(makeLibrary(ctx));
        for (auto& page : pages_) {
            addChild(page.get());
            page->setVisible(false);
        }
        current_ = wanted();
        pages_[current_]->setVisible(true);
        reveal_.snap(1.0f);
    }

    void resized() override { place(); }

    void tick() override {
        const std::size_t want = wanted();
        if (want != current_) {
            pages_[current_]->setVisible(false);
            pages_[current_]->setAlphaTransparency(1.0f);
            current_ = want;
            pages_[current_]->setVisible(true);
            reveal_.snap(0.0f);
            reveal_.target = 1.0f;
            place();
        }
        if (reveal_.step(context_.dt, 0.07f)) {
            place();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    std::size_t wanted() const {
        switch (context_.focus) {
        case Focus::motion:
            return motion_ + static_cast<std::size_t>(std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pages_.size() - 1;
        default:
            break;
        }
        const auto station = static_cast<std::size_t>(context_.focus);
        std::size_t first = 0;
        for (std::size_t i = 0; i < station; ++i)
            first += static_cast<std::size_t>(kStationTabs[i]);
        return first + static_cast<std::size_t>(std::clamp(context_.tab(context_.focus), 0, kStationTabs[station] - 1));
    }

    // The incoming page rises a few pixels as it fades in.
    void place() {
        const float t = hba::kit::smoothstep(reveal_.value);
        auto& page = *pages_[current_];
        page.setBounds(0.0f, (1.0f - t) * px(10.0f), width(), height());
        page.setAlphaTransparency(reveal_.value >= 1.0f ? 1.0f : t);
    }

    std::vector<std::unique_ptr<visage::Frame>> pages_;
    std::size_t current_ = 1, motion_ = 0;
    Smooth reveal_;
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace dt::ui
