// SPDX-License-Identifier: AGPL-3.0-or-later
// The deck (281 px): the page of the station in focus, each in the kit's grammar: its choices down the left with a
// line on what it is for, its picture in the centre (drawn from the formulas the engine plays, pv/resonator.h, and
// the control: drag its handles), its values compact on the right. Then the Motion pages (four modulators, the
// matrix, the responses) and the library.
#include "panels.h"
#include "pictures.h"

#include <hba/core/value_text.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/transient_split.h>
#include <hba/kit/controls.h>
#include <hba/kit/graph.h>
#include <hba/kit/hit.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/pads.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace pv::ui {

using hba::kit::Hotspot;

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::GridLine;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::Trace;
using Look = Trace::Look;
using Page = hba::kit::PageOf<Context>;

std::string dbText(double db) { return hba::core::formatValueText(db, {hba::core::Unit::dB}); }
std::string hzText(double hz) { return hba::core::formatValueText(hz, {hba::core::Unit::hz}); }
std::string secondsText(double s) { return hba::core::formatValueText(s * 1000.0, {hba::core::Unit::ms}); }

std::vector<GridLine> dbLines(float lo, float hi, float step) {
    std::vector<GridLine> out;
    for (float d = std::ceil(lo / step) * step; d <= hi + 1.0e-3f; d += step)
        out.push_back({d, d == 0.0f ? "0 dB" : std::to_string(static_cast<int>(d)), d == 0.0f});
    return out;
}

// The values a page's picture draws: as played while it sounds, at rest otherwise; and the resting ghost.
Now ghostOf(const Context& ctx) {
    Now n = nowOf(ctx);
    n.played = ctx.model.restParams();
    n.sounding = false;
    return n;
}

// A curve across the frequency axis drawn as the response it is (light), with its resting ghost while modulation
// moves it.
void drawResponse(visage::Canvas& canvas, Graph& graph, Trace& trace, Trace& ghost, const std::vector<float>& now,
                  const std::vector<float>& rest, float lo, float hi, bool sounding) {
    if (sounding) {
        ghost.set(rest, lo, hi);
        ghost.draw(canvas, graph, Look::ghost);
    }
    trace.set(now, lo, hi);
    trace.draw(canvas, graph, Look::light, 0.0f);
}

// The engine's partial ticks under a response: each mode a faint line in its voice's colour.
void drawModeTicks(visage::Canvas& canvas, const Context& ctx, Graph& graph, const Axis& freq, const ModeTable& modes) {
    for (int i = 0; i < modes.count; ++i) {
        const Mode& m = modes.mode[static_cast<std::size_t>(i)];
        if (m.gainL == 0.0 && m.gainR == 0.0)
            continue;
        const float u = freq.unit(static_cast<float>(m.hz));
        if (u < 0.0f || u > 1.0f)
            continue;
        vline(canvas, graph.toX(u), graph.plotY() + graph.plotH() - ctx.px(10.0f), ctx.px(10.0f),
              std::max(1.0f, ctx.px(1.2f)), voiceColour(m.voice, m.partial == 1 ? 0.95f : 0.45f));
    }
}

// ---------------------------------------------------------------------------------------------
// Colour: one page per engine, the station shows the one playing.

// The decay strip under a resonator's response: each partial's time to -60 dB across frequency, Decay's handle at
// the bottom of the spectrum, Damp's high up.

// The Comb's ring at `hz`: the root's loop (its fundamental rings Decay exactly; the damping shortens the harmonics
// as its low-pass bites), read at that frequency; nothing rings below the root.
double combRingSeconds(double f0, double decayMs, double damp, double hz, double fs) {
    const CombLoop loop = combLoop(f0, modeT60Seconds(f0, decayMs, damp), damp, fs);
    const double g0 = std::abs(combLoopFilter(loop, std::max(hz, f0), fs)) * loop.feedback;
    return g0 >= 1.0 ? 60.0 : -3.0 / (f0 * std::log10(std::max(g0, 1.0e-9)));
}

void decayStrip(Page& p, Context& ctx, float y, float h, bool comb) {
    const Axis freq = frequencyAxis();
    const Axis secs{0.02f, 20.0f, true};
    auto& g = p.display(kCentreX, y, kCentreW, h);
    g.setInsets(40.0f, 6.0f, 8.0f, 16.0f);
    auto trace = std::make_shared<Trace>(), ghost = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey() + static_cast<float>(engineOf(ctx)); };
    g.onPaint = [&ctx, freq, secs, trace, ghost, comb](visage::Canvas& canvas, Graph& graph) {
        hba::kit::drawGrid(canvas, graph, freq, hba::kit::frequencyLines(freq.min, freq.max), secs,
                           {{0.1f, "0.1 s"}, {1.0f, "1 s", true}, {10.0f, "10 s"}});
        const Now n = nowOf(ctx), r = ghostOf(ctx);
        const auto t60 = [comb](const Now& at, double hz) {
            const double decay = static_cast<double>(at.played[ParamId::decay]);
            const double damp = static_cast<double>(at.played[ParamId::damp]);
            if (!comb || at.voices.count == 0)
                return modeT60Seconds(hz, decay, damp);
            return combRingSeconds(at.voices.voice[0].hz, decay, damp, hz, at.fs);
        };
        std::vector<float> now(160), rest(160);
        for (std::size_t i = 0; i < now.size(); ++i) {
            const double hz = freq.value(static_cast<float>(i) / 159.0f);
            now[i] = secs.unit(static_cast<float>(t60(n, hz)));
            rest[i] = secs.unit(static_cast<float>(t60(r, hz)));
        }
        if (n.sounding) {
            ghost->set(rest, 0.0f, 1.0f);
            ghost->draw(canvas, graph, Look::ghost);
        }
        trace->set(now, 0.0f, 1.0f);
        trace->draw(canvas, graph, Look::ink, 0.0f, 0.8f);
        hba::kit::drawCaption(canvas, graph,
                              comb ? "RING  \xc2\xb7  THE ROOT'S HARMONICS, TO -60 dB"
                                   : "RING  \xc2\xb7  EACH PARTIAL, TO -60 dB");
    };
    g.describe = [&ctx, freq, comb](visage::Point u) -> std::string {
        const Now n = nowOf(ctx);
        const double hz = freq.value(u.x);
        const double decay = n.played[ParamId::decay], damp = n.played[ParamId::damp];
        const double t = comb && n.voices.count > 0 ? combRingSeconds(n.voices.voice[0].hz, decay, damp, hz, n.fs)
                                                    : modeT60Seconds(hz, decay, damp);
        return hzText(hz) + "  \xc2\xb7  rings " + secondsText(t);
    };
    // Decay's handle on the curve: at the reference (the Lattice) or at the root's fundamental (the Comb), where the
    // ring is Decay shortened by Damp above the reference.
    const auto anchor = [&ctx, comb](bool played) {
        const Now n = played ? nowOf(ctx) : ghostOf(ctx);
        return comb && n.voices.count > 0 ? n.voices.voice[0].hz : kDampRefHz;
    };
    auto decay = hba::kit::handle(ctx.model, "Decay", -1, static_cast<int>(ParamId::decay));
    decay.place = [&ctx, freq, secs, anchor](bool played) {
        const float d = played ? ctx.model.played(static_cast<int>(ParamId::decay)) : ctx.model.get(ParamId::decay);
        const float dm = played ? ctx.model.played(static_cast<int>(ParamId::damp)) : ctx.model.get(ParamId::damp);
        const double hz = anchor(played);
        return visage::Point{freq.unit(static_cast<float>(hz)),
                             secs.unit(static_cast<float>(modeT60Seconds(hz, d, dm)))};
    };
    decay.pick = [&ctx, secs, anchor](visage::Point u) {
        const double hz = anchor(false);
        const double damp = ctx.model.played(static_cast<int>(ParamId::damp));
        const double shorten = std::exp2(-damp * std::log2(std::max(hz, kDampRefHz) / kDampRefHz));
        ctx.model.set(ParamId::decay,
                      ctx.model.throughRoutes(ParamId::decay, secs.value(u.y) * 1000.0 / std::max(shorten, 1.0e-6)));
    };
    g.addHandle(std::move(decay));
    // Damp's handle on the same curve at 3.2 kHz: the Lattice's T60 there is Decay x 2^(-4 Damp); the Comb's is its
    // root loop's, which falls as Damp rises (found by bisection).
    constexpr double kDampHz = 3200.0;
    const auto ringAt = [&ctx, comb](bool played, double decayMs, double damp) {
        const Now n = played ? nowOf(ctx) : ghostOf(ctx);
        return comb && n.voices.count > 0 ? combRingSeconds(n.voices.voice[0].hz, decayMs, damp, kDampHz, n.fs)
                                          : modeT60Seconds(kDampHz, decayMs, damp);
    };
    auto damp = hba::kit::handle(ctx.model, "Damp", -1, static_cast<int>(ParamId::damp));
    damp.place = [&ctx, freq, secs, ringAt](bool played) {
        const float d = played ? ctx.model.played(static_cast<int>(ParamId::decay)) : ctx.model.get(ParamId::decay);
        const float dm = played ? ctx.model.played(static_cast<int>(ParamId::damp)) : ctx.model.get(ParamId::damp);
        return visage::Point{freq.unit(static_cast<float>(kDampHz)),
                             secs.unit(static_cast<float>(ringAt(played, d, dm)))};
    };
    damp.pick = [&ctx, secs, ringAt](visage::Point u) {
        const double target = secs.value(u.y);
        const double decay = ctx.model.played(static_cast<int>(ParamId::decay));
        double lo = 0.0, hi = 1.0; // the ring at 3.2 kHz falls as Damp rises
        for (int i = 0; i < 40; ++i) {
            const double mid = 0.5 * (lo + hi);
            (ringAt(true, decay, mid) > target ? lo : hi) = mid;
        }
        ctx.model.set(ParamId::damp, ctx.model.throughRoutes(ParamId::damp, 0.5 * (lo + hi)));
    };
    g.addHandle(std::move(damp));
}

void colourLeft(Page& p, EngineMode e) {
    p.tokens(ParamId::engine, nullptr, 12.0f, 14.0f);
    if (e == EngineMode::lattice)
        p.tokens(ParamId::series, "SERIES", 11.0f, 12.0f);
    if (e == EngineMode::vocoder)
        p.tokens(ParamId::carrier, "CARRIER", 11.0f, 12.0f);
    p.toggle(ParamId::freeze, "Freeze");
}

std::string engineTitle(EngineMode e) {
    switch (e) {
    case EngineMode::lattice:
        return "Lattice";
    case EngineMode::comb:
        return "Comb";
    case EngineMode::vocoder:
        return "Vocoder";
    case EngineMode::freeze:
        return "Freeze";
    }
    return "Lattice";
}

std::unique_ptr<Page> latticePage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "COLOUR  \xc2\xb7  ENGINE", [] { return engineTitle(EngineMode::lattice); });
    Page& p = *page;
    p.setRole("A tuned resonator at every partial of every chord note: what comes in rings out in the chord.");
    colourLeft(p, EngineMode::lattice);
    const Axis freq = frequencyAxis();
    const Axis db{-48.0f, 6.0f};
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 160.0f);
    g.setInsets(40.0f, 18.0f, 8.0f, 16.0f);
    auto trace = std::make_shared<Trace>(), ghost = std::make_shared<Trace>(), shade = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey() + static_cast<float>(engineOf(ctx)); };
    g.onPaint = [&ctx, freq, db, trace, ghost, shade](visage::Canvas& canvas, Graph& graph) {
        const Now n = nowOf(ctx), r = ghostOf(ctx);
        const ModeTable modes = modesOf(n), rest = modesOf(r);
        auto now = latticeCurve(freq, 400, modes, n.fs);
        auto was = latticeCurve(freq, 400, rest, r.fs);
        // dB re the loudest partial at rest, so a macro's move shows against where it was.
        const float top = latticeTopDb(rest, r.fs);
        for (auto& v : now)
            v -= top;
        for (auto& v : was)
            v -= top;
        hba::kit::drawGrid(canvas, graph, freq, hba::kit::frequencyLines(freq.min, freq.max), db,
                           dbLines(db.min, db.max, 12.0f));
        // The output, measured, behind it.
        const auto& v = ctx.model.visuals();
        if (n.sounding) {
            std::vector<float> out(v.outSpectrum.begin(), v.outSpectrum.end());
            const float loud = *std::max_element(out.begin(), out.end());
            for (auto& o : out)
                o -= loud;
            shade->set(out, db.min, db.max);
            shade->draw(canvas, graph, Look::shade, 0.0f, 0.7f);
        }
        drawModeTicks(canvas, ctx, graph, freq, modes);
        drawResponse(canvas, graph, *trace, *ghost, now, was, db.min, db.max, n.sounding);
        hba::kit::drawCaption(canvas, graph, "RESPONSE  \xc2\xb7  dB RE THE LOUDEST PARTIAL");
    };
    g.describe = [&ctx, freq](visage::Point u) -> std::string {
        const Now n = nowOf(ctx);
        const ModeTable modes = modesOf(n);
        const double hz = freq.value(u.x);
        // The nearest mode, named.
        const Mode* best = nullptr;
        double dist = 0.04;
        for (int i = 0; i < modes.count; ++i) {
            const Mode& m = modes.mode[static_cast<std::size_t>(i)];
            if (m.gainL == 0.0 && m.gainR == 0.0)
                continue;
            const double d = std::abs(std::log2(m.hz / hz));
            if (d < dist) {
                dist = d;
                best = &m;
            }
        }
        if (best == nullptr)
            return hzText(hz);
        const double t60 = modeT60Seconds(best->hz, n.played[ParamId::decay], n.played[ParamId::damp]);
        return noteOf(n.voices.voice[static_cast<std::size_t>(best->voice)].hz) + " partial " +
               std::to_string(best->partial) + "  " + hzText(best->hz) + "  \xc2\xb7  rings " + secondsText(t60);
    };
    // Tilt and Partials: the root's highest partial, dragged across for Partials and up for Tilt.
    const auto topPartial = [&ctx, freq, db](bool played) {
        const Now n = played ? nowOf(ctx) : ghostOf(ctx);
        const ModeTable modes = modesOf(n);
        const int last = std::clamp(static_cast<int>(std::ceil(n.played[ParamId::partials])), 1, kMaxPartials);
        int at = 0;
        for (int k = 0; k < last; ++k)
            if (modes.mode[static_cast<std::size_t>(k)].gainL + modes.mode[static_cast<std::size_t>(k)].gainR > 0.0)
                at = k;
        const Mode& m = modes.mode[static_cast<std::size_t>(at)];
        const Now r = ghostOf(ctx);
        return visage::Point{freq.unit(static_cast<float>(m.hz)),
                             db.unit(toDb(latticeGain(modes, m.hz, n.fs)) - latticeTopDb(modesOf(r), r.fs))};
    };
    auto tilt = hba::kit::handle(ctx.model, "Partials, Tilt", static_cast<int>(ParamId::partials),
                                 static_cast<int>(ParamId::tilt));
    tilt.follow = false;
    tilt.place = topPartial;
    g.addHandle(std::move(tilt));
    decayStrip(p, ctx, kPlotTop + 166.0f, 90.0f, false);
    p.valueAt(ParamId::color, "COLOR", 0, 0);
    p.valueAt(ParamId::decay, "DECAY", 1, 0);
    p.valueAt(ParamId::damp, "DAMP", 0, 1);
    p.valueAt(ParamId::tilt, "TILT", 1, 1);
    p.valueAt(ParamId::partials, "PARTIALS", 0, 2);
    p.valueAt(ParamId::stretch, "STRETCH", 1, 2);
    p.valueAt(ParamId::detune, "DETUNE", 0, 3);
    p.valueAt(ParamId::shift, "SHIFT", 1, 3);
    return page;
}

std::unique_ptr<Page> combPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "COLOUR  \xc2\xb7  ENGINE", [] { return engineTitle(EngineMode::comb); });
    Page& p = *page;
    p.setRole("A waveguide comb on each chord note, in tune; Drive saturates inside its loop, so the ring growls.");
    colourLeft(p, EngineMode::comb);
    const Axis freq = frequencyAxis();
    const Axis db{-48.0f, 6.0f};
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 160.0f);
    g.setInsets(40.0f, 18.0f, 8.0f, 16.0f);
    auto trace = std::make_shared<Trace>(), ghost = std::make_shared<Trace>(), shade = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey(); };
    g.onPaint = [&ctx, freq, db, trace, ghost, shade](visage::Canvas& canvas, Graph& graph) {
        const Now n = nowOf(ctx), r = ghostOf(ctx);
        const CombTable combs = combsOf(n), rest = combsOf(r);
        auto now = sampled(freq, 600, [&](double hz) { return combGain(combs, hz, n.fs); });
        auto was = sampled(freq, 600, [&](double hz) { return combGain(rest, hz, r.fs); });
        const float top = *std::max_element(was.begin(), was.end());
        for (auto& v : now)
            v -= top;
        for (auto& v : was)
            v -= top;
        hba::kit::drawGrid(canvas, graph, freq, hba::kit::frequencyLines(freq.min, freq.max), db,
                           dbLines(db.min, db.max, 12.0f));
        const auto& v = ctx.model.visuals();
        if (n.sounding) {
            std::vector<float> out(v.outSpectrum.begin(), v.outSpectrum.end());
            const float loud = *std::max_element(out.begin(), out.end());
            for (auto& o : out)
                o -= loud;
            shade->set(out, db.min, db.max);
            shade->draw(canvas, graph, Look::shade, 0.0f, 0.7f);
        }
        drawResponse(canvas, graph, *trace, *ghost, now, was, db.min, db.max, n.sounding);
        hba::kit::drawCaption(canvas, graph,
                              "RESPONSE  \xc2\xb7  SMALL SIGNAL, BEFORE THE DRIVE  \xc2\xb7  dB RE ITS PEAK");
    };
    g.describe = [&ctx, freq](visage::Point u) -> std::string {
        const Now n = nowOf(ctx);
        const CombTable combs = combsOf(n);
        const double hz = freq.value(u.x);
        return hzText(hz) + " " + noteOf(hz) + "  \xc2\xb7  " + dbText(toDb(combGain(combs, hz, n.fs)));
    };
    auto drive = hba::kit::handle(ctx.model, "Drive", -1, static_cast<int>(ParamId::drive));
    drive.follow = false;
    drive.place = [&ctx, db](bool played) {
        const float d = played ? ctx.model.played(static_cast<int>(ParamId::drive)) : ctx.model.get(ParamId::drive);
        return visage::Point{0.96f, db.unit(-40.0f + 40.0f * d)};
    };
    g.addHandle(std::move(drive));
    decayStrip(p, ctx, kPlotTop + 166.0f, 90.0f, true);
    p.valueAt(ParamId::color, "COLOR", 0, 0);
    p.valueAt(ParamId::decay, "DECAY", 1, 0);
    p.valueAt(ParamId::damp, "DAMP", 0, 1);
    p.valueAt(ParamId::drive, "DRIVE", 1, 1);
    p.valueAt(ParamId::detune, "DETUNE", 0, 2);
    p.valueAt(ParamId::shift, "SHIFT", 1, 2);
    p.valueAt(ParamId::width, "WIDTH", 0, 3);
    p.valueAt(ParamId::spin, "SPIN", 1, 3);
    return page;
}

std::unique_ptr<Page> vocoderPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "COLOUR  \xc2\xb7  ENGINE", [] { return engineTitle(EngineMode::vocoder); });
    Page& p = *page;
    p.setRole(
        "The input's band envelopes laid on the chord, played by saws, pulses or tuned noise, or on the sidechain.");
    colourLeft(p, EngineMode::vocoder);
    const Axis freq = frequencyAxis();
    const Axis db{-60.0f, 0.0f};
    auto& g = p.display();
    g.setInsets(40.0f, 18.0f, 8.0f, 18.0f);
    auto in = std::make_shared<Trace>(), out = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey() + ctx.model.get(ParamId::bands); };
    g.onPaint = [&ctx, freq, db, in, out](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Now n = nowOf(ctx);
        hba::kit::drawGrid(canvas, graph, freq, hba::kit::frequencyLines(freq.min, freq.max), db,
                           dbLines(db.min, db.max, 12.0f));
        // The bands: triangles on a log axis that sum to one, each a hairline peak at its centre.
        const int bands = std::clamp(static_cast<int>(std::lround(n.played[ParamId::bands])), 8, kMaxVocoderBands);
        for (int b = 0; b < bands; ++b) {
            visage::Path tri;
            for (int i = 0; i <= 48; ++i) {
                const float u = static_cast<float>(i) / 48.0f;
                const double c = vocoderBandHz(b, bands, n.fs);
                const double lo = b > 0 ? vocoderBandHz(b - 1, bands, n.fs) : c / 1.3;
                const double hi = b + 1 < bands ? vocoderBandHz(b + 1, bands, n.fs) : c * 1.3;
                const double hz = lo * std::pow(hi / lo, static_cast<double>(u));
                const double wgt = vocoderBandWeight(b, bands, hz, n.fs);
                const float x = graph.toX(freq.unit(static_cast<float>(hz)));
                const float y = graph.toY(static_cast<float>(wgt) * 0.22f);
                if (i == 0)
                    tri.moveTo(x, y);
                else
                    tri.lineTo(x, y);
            }
            canvas.setColor(t.inkA(b % 2 == 0 ? 0.22f : 0.14f));
            canvas.stroke(tri, 0.0f, 0.0f, graph.width(), graph.height(), std::max(1.0f, ctx.px(1.0f)),
                          visage::Path::Join::Round, visage::Path::EndCap::Round);
        }
        const auto& v = ctx.model.visuals();
        in->set(v.inSpectrum, db.min, db.max);
        in->draw(canvas, graph, Look::ink, -1.0f, 0.55f);
        out->set(v.outSpectrum, db.min, db.max);
        out->draw(canvas, graph, Look::light, 0.0f);
        const auto carrier = static_cast<Carrier>(n.played.choice(ParamId::carrier));
        const bool sc = carrier == Carrier::sidechain && v.sidechainHeard;
        hba::kit::drawCaption(canvas, graph,
                              std::to_string(bands) + " BANDS  \xc2\xb7  IN (INK) AND OUT, dBFS  \xc2\xb7  CARRIER " +
                                  (sc ? std::string("SIDECHAIN")
                                   : carrier == Carrier::sidechain
                                       ? std::string("SAW CHORD (NO SIDECHAIN)")
                                       : hba::kit::choiceName(ctx, static_cast<int>(ParamId::carrier))));
    };
    g.describe = [&ctx, freq](visage::Point u) -> std::string {
        const Now n = nowOf(ctx);
        const int bands = std::clamp(static_cast<int>(std::lround(n.played[ParamId::bands])), 8, kMaxVocoderBands);
        const double hz = freq.value(u.x);
        int best = 0;
        for (int b = 0; b < bands; ++b)
            if (vocoderBandWeight(b, bands, hz, n.fs) >= 0.5)
                best = b;
        return hzText(hz) + "  \xc2\xb7  band " + std::to_string(best + 1) + " of " + std::to_string(bands) + ", " +
               hzText(vocoderBandHz(best, bands, n.fs));
    };
    auto bands =
        hba::kit::handle(ctx.model, "Bands, Morph", static_cast<int>(ParamId::bands), static_cast<int>(ParamId::morph));
    bands.follow = false;
    bands.place = [&ctx](bool played) {
        const float b = ctx.model.get(ParamId::bands);
        const float m = played ? ctx.model.played(static_cast<int>(ParamId::morph)) : ctx.model.get(ParamId::morph);
        return visage::Point{(b - 8.0f) / 32.0f * 0.8f + 0.1f, 0.35f + 0.5f * m};
    };
    g.addHandle(std::move(bands));
    p.valueAt(ParamId::color, "COLOR", 0, 0);
    p.valueAt(ParamId::morph, "MORPH", 1, 0);
    p.valueAt(ParamId::bands, "BANDS", 0, 1);
    p.valueAt(ParamId::carrierTilt, "CARRIER TILT", 1, 1);
    p.valueAt(ParamId::decay, "DECAY", 0, 2);
    p.valueAt(ParamId::shimmer, "SHIMMER", 1, 2);
    p.valueAt(ParamId::detune, "DETUNE", 0, 3);
    p.valueAt(ParamId::shift, "SHIFT", 1, 3);
    return page;
}

std::unique_ptr<Page> freezePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "COLOUR  \xc2\xb7  ENGINE", [] { return engineTitle(EngineMode::freeze); });
    Page& p = *page;
    p.setRole("A cloud of what came in, held at the decay's pace and sung back on the chord's partials.");
    colourLeft(p, EngineMode::freeze);
    const Axis freq = frequencyAxis();
    const Axis db{-60.0f, 0.0f};
    auto& g = p.display();
    g.setInsets(40.0f, 18.0f, 8.0f, 18.0f);
    auto mask = std::make_shared<Trace>(), ghost = std::make_shared<Trace>(), out = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey(); };
    g.onPaint = [&ctx, freq, db, mask, ghost, out](visage::Canvas& canvas, Graph& graph) {
        const Now n = nowOf(ctx), r = ghostOf(ctx);
        hba::kit::drawGrid(canvas, graph, freq, hba::kit::frequencyLines(freq.min, freq.max), db,
                           dbLines(db.min, db.max, 12.0f));
        // The partials the cloud is sung on, each a sine at its exact frequency (pv/resonator.h hannBinKernel), as
        // loud as the cloud holds there times the mode's weight: drawn as the weight, dB re the loudest, its resting
        // place a ghost; the octave Shimmer adds, fainter.
        const auto& v = ctx.model.visuals();
        out->set(v.outSpectrum, db.min, db.max);
        out->draw(canvas, graph, Look::shade, 0.0f, 0.8f);
        const auto stems = [&](const Now& at, float alpha, bool ghostOnly) {
            const ModeTable modes = modesOf(at);
            double loudest = 1.0e-12;
            for (int i = 0; i < modes.count; ++i)
                loudest = std::max(loudest, std::max(modes.mode[static_cast<std::size_t>(i)].gainL,
                                                     modes.mode[static_cast<std::size_t>(i)].gainR));
            const double shimmer = at.played[ParamId::shimmer];
            for (int i = 0; i < modes.count; ++i) {
                const Mode& m = modes.mode[static_cast<std::size_t>(i)];
                const double w = std::max(m.gainL, m.gainR) / loudest;
                if (w <= 1.0e-4)
                    continue;
                for (int octave = 1; octave <= (shimmer > 0.001 ? 2 : 1); ++octave) {
                    const double level = octave == 1 ? w : w * 0.55 * shimmer;
                    const float u = freq.unit(static_cast<float>(m.hz * octave));
                    if (u > 1.0f)
                        continue;
                    const float top = graph.toY(db.unit(toDb(level)));
                    const float base = graph.toY(0.0f);
                    canvas.setColor(ghostOnly ? ctx.theme.inkA(0.18f)
                                              : voiceColour(m.voice, alpha * (octave == 1 ? 1.0f : 0.5f)));
                    canvas.rectangle(graph.toX(u) - ctx.px(0.75f), top, ctx.px(1.5f), base - top);
                }
            }
        };
        if (n.sounding)
            stems(r, 0.0f, true);
        stems(n, 0.95f, false);
        (void)mask;
        (void)ghost;
        hba::kit::drawCaption(canvas, graph,
                              v.frozen ? "HELD  \xc2\xb7  THE PARTIALS, dB RE THE LOUDEST  \xc2\xb7  THE OUTPUT, dBFS"
                                       : "THE PARTIALS, dB RE THE LOUDEST  \xc2\xb7  THE OUTPUT, dBFS");
    };
    g.describe = [&ctx, freq](visage::Point u) -> std::string {
        const double hz = freq.value(u.x);
        const int bin =
            std::clamp(static_cast<int>(std::lround(12.0 * std::log2(hz / kSpectrumLowHz))), 0, kSpectrumBins - 1);
        return hzText(hz) + " " + noteOf(hz) + "  \xc2\xb7  out " +
               dbText(ctx.model.visuals().outSpectrum[static_cast<std::size_t>(bin)]);
    };
    p.valueAt(ParamId::color, "COLOR", 0, 0);
    p.valueAt(ParamId::decay, "DECAY", 1, 0);
    p.valueAt(ParamId::damp, "DAMP", 0, 1);
    p.valueAt(ParamId::shimmer, "SHIMMER", 1, 1);
    p.valueAt(ParamId::tilt, "TILT", 0, 2);
    p.valueAt(ParamId::partials, "PARTIALS", 1, 2);
    p.valueAt(ParamId::stretch, "STRETCH", 0, 3);
    p.valueAt(ParamId::shift, "SHIFT", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Chords: the four chords as a grid you edit, the progression, the tuning.

class ChordGrid final : public visage::Frame, public Live {
  public:
    explicit ChordGrid(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~ChordGrid() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        const auto& v = ctx_.model.visuals();
        Key key;
        key(hoverCol_)(hoverRow_)(v.slot)(v.midiChord ? 1 : 0)(std::floor(v.slotPhase * 80.0f));
        for (const auto& c : ctx_.model.chords())
            key(c.mask)(c.root);
        if (key.value() != key_)
            redraw();
        key_ = key.value();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const auto chords = ctx_.model.chords();
        const float left = ctx_.px(34.0f), top = ctx_.px(22.0f);
        const float cw = (width() - left) / static_cast<float>(kChordSlots);
        const float rh = (height() - top - ctx_.px(4.0f)) / 12.0f;
        for (int pc = 0; pc < 12; ++pc) {
            const float y = top + rh * static_cast<float>(11 - pc);
            text(ctx_, canvas, std::string(pitchClassName(pc)), 0.0f, y, left - ctx_.px(6.0f), rh, 9.5f, 0.45f);
        }
        if (hoverCol_ >= 0) // what a click does here
            caps(canvas, ctx_,
                 std::string("CLICK ") + std::string(pitchClassName(hoverRow_)) +
                     ": ADD OR REMOVE  \xc2\xb7  SHIFT: ROOT",
                 width(), top + rh * 12.0f + ctx_.px(4.0f), ctx_.px(12.0f), 0.45f, 8.0f, visage::Font::kRight);
        for (int s = 0; s < kChordSlots; ++s) {
            const float x = left + cw * static_cast<float>(s);
            const Chord c = chords[static_cast<std::size_t>(s)];
            const bool playing = !v.midiChord && v.slot == s;
            caps(canvas, ctx_, std::to_string(s + 1) + "  " + chordName(c), x + ctx_.px(4.0f), 0.0f, ctx_.px(16.0f),
                 playing ? 0.95f : 0.5f, 9.0f, visage::Font::kLeft, cw - ctx_.px(8.0f),
                 playing ? t.accent : hba::kit::kInk);
            if (playing) {
                canvas.setColor(t.accentA(0.06f));
                canvas.rectangle(x + ctx_.px(2.0f), top, cw - ctx_.px(4.0f), rh * 12.0f);
                canvas.setColor(t.accent);
                canvas.rectangle(x + ctx_.px(2.0f), top + rh * 12.0f + ctx_.px(1.0f),
                                 (cw - ctx_.px(4.0f)) * (v.progressing ? v.slotPhase : 1.0f), ctx_.px(2.0f));
            }
            for (int pc = 0; pc < 12; ++pc) {
                const float y = top + rh * static_cast<float>(11 - pc);
                const bool in = (c.mask & (1u << pc)) != 0u;
                const bool hover = hoverCol_ == s && hoverRow_ == pc;
                canvas.setColor(in ? (playing ? t.accentA(0.85f) : t.inkA(0.55f)) : t.inkA(hover ? 0.12f : 0.04f));
                canvas.roundedRectangle(x + ctx_.px(4.0f), y + ctx_.px(1.0f), cw - ctx_.px(8.0f), rh - ctx_.px(2.0f),
                                        ctx_.px(2.0f));
                if (in && c.root == pc) {
                    canvas.setColor(t.bg);
                    const float d = std::min(rh * 0.45f, ctx_.px(6.0f));
                    canvas.circle(x + ctx_.px(10.0f), y + rh * 0.5f - d * 0.5f, d);
                }
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        int col = -1, row = -1;
        cellAt(e.position.x, e.position.y, col, row);
        setCursorStyle(col >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        if (col != hoverCol_ || row != hoverRow_) {
            hoverCol_ = col;
            hoverRow_ = row;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hoverCol_ = hoverRow_ = -1;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        int col = -1, row = -1;
        if (!cellAt(e.position.x, e.position.y, col, row))
            return;
        Chord c = ctx_.model.chords()[static_cast<std::size_t>(col)];
        if (e.isShiftDown()) {
            c.root = static_cast<std::uint8_t>(row);
            c.mask = static_cast<std::uint16_t>(c.mask | (1u << row));
        } else if ((c.mask & (1u << row)) != 0u) {
            c.mask = static_cast<std::uint16_t>(c.mask & ~(1u << row));
            if (c.root == row && c.mask != 0u)
                for (int i = 1; i < 12; ++i)
                    if ((c.mask & (1u << ((row + i) % 12))) != 0u) {
                        c.root = static_cast<std::uint8_t>((row + i) % 12);
                        break;
                    }
        } else {
            if (c.empty())
                c.root = static_cast<std::uint8_t>(row);
            c.mask = static_cast<std::uint16_t>(c.mask | (1u << row));
        }
        ctx_.model.setChord(col, c);
        redraw();
    }

  private:
    static void text(const Context& ctx, visage::Canvas& canvas, const std::string& s, float x, float y, float w,
                     float h, float size, float alpha) {
        hba::kit::text(canvas, ctx, s, x, y + (h - ctx.px(size + 3.0f)) * 0.5f, w, ctx.px(size + 3.0f), size, alpha,
                       Weight::regular, visage::Font::kRight);
    }
    bool cellAt(float x, float y, int& col, int& row) const {
        const float left = ctx_.px(34.0f), top = ctx_.px(22.0f);
        const float cw = (width() - left) / static_cast<float>(kChordSlots);
        const float rh = (height() - top - ctx_.px(4.0f)) / 12.0f;
        if (x < left || y < top || y >= top + rh * 12.0f)
            return false;
        col = std::clamp(static_cast<int>((x - left) / cw), 0, kChordSlots - 1);
        row = 11 - std::clamp(static_cast<int>((y - top) / rh), 0, 11);
        return true;
    }

    Context& ctx_;
    int hoverCol_ = -1, hoverRow_ = -1;
    std::uint64_t key_ = 0;
};

std::unique_ptr<Page> chordsPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "CHORDS  \xc2\xb7  PROGRESSION", [&ctx] {
        const int prog = choiceOf(ctx, ParamId::progression);
        return prog == 0 ? "Hold " + std::to_string(choiceOf(ctx, ParamId::chord) + 1)
                         : "Every " + hba::kit::choiceName(ctx, static_cast<int>(ParamId::progression));
    });
    Page& p = *page;
    p.setRole("The chords the colour pulls toward: four that step with your bars, or the notes you hold.");
    p.tokens(ParamId::progression, "PROGRESSION", 11.0f, 11.0f);
    p.tokens(ParamId::chord, "CHORD", 11.0f, 11.0f);
    p.toggle(ParamId::hold, "MIDI hold");
    auto& grid = p.own<ChordGrid>(ctx);
    p.place(grid, kCentreX, kPlotTop, kCentreW, kPlotH);
    using hba::kit::kRightX, hba::kit::kValueGap, hba::kit::kValuePitch, hba::kit::kValueTop, hba::kit::kValueW;
    p.valueAt(ParamId::shift, "SHIFT", 0, 0);
    p.valueAt(ParamId::detune, "DETUNE", 1, 0);
    p.valueAt(ParamId::glideMs, "GLIDE", 0, 1);
    const float col1 = kRightX + kValueW + kValueGap;
    auto& octave = p.own<hba::kit::Chooser>(ctx, ParamId::octave, "OCTAVE");
    p.place(octave, col1, kValueTop + kValuePitch + 12.0f, kValueW, 22.0f);
    auto& tuning = p.own<hba::kit::Chooser>(ctx, ParamId::tuning, "TUNING");
    p.place(tuning, kRightX, kValueTop + 2.0f * kValuePitch + 12.0f, kValueW, 22.0f);
    auto& quality = p.own<hba::kit::Chooser>(ctx, ParamId::quality, "QUALITY");
    p.place(quality, col1, kValueTop + 2.0f * kValuePitch + 12.0f, kValueW, 22.0f);
    auto& from = p.own<hba::kit::Chooser>(ctx, ParamId::chordSource, "CHORDS FROM");
    p.place(from, kRightX, kValueTop + 3.0f * kValuePitch + 12.0f, 296.0f, 22.0f);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Space: every partial in the stereo field, spread by Width and turning by Spin.

std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  \xc2\xb7  STEREO", [&ctx] {
        return ctx.model.get(ParamId::spin) > 0.0f ? std::string("Spinning") : std::string("Spread");
    });
    Page& p = *page;
    p.setRole("Where the partials sit: Width spreads them about the chord note, Spin turns each at its own rate.");
    p.setNote("Below Sub Lock the sound is mono\nwith Sub Mono on.");
    const Axis freq = frequencyAxis();
    auto& g = p.display();
    g.setInsets(40.0f, 18.0f, 8.0f, 18.0f);
    g.watch = [&ctx] { return ctx.model.wiredKey() + static_cast<float>(ctx.model.visuals().spinCycles); };
    // Pan across, with room past either side so a partial panned hard sits clear of the frequency labels.
    const Axis panAxis{-1.18f, 1.12f};
    g.onPaint = [&ctx, freq, panAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Now n = nowOf(ctx);
        hba::kit::drawGrid(canvas, graph, panAxis, {{-1.0f, "L"}, {0.0f, "C", true}, {1.0f, "R"}}, freq,
                           hba::kit::frequencyLines(freq.min, freq.max));
        const ModeTable modes = modesOf(n);
        double loudest = 1.0e-12;
        for (int i = 0; i < modes.count; ++i)
            loudest = std::max(loudest, std::hypot(modes.mode[static_cast<std::size_t>(i)].gainL,
                                                   modes.mode[static_cast<std::size_t>(i)].gainR));
        for (int i = 0; i < modes.count; ++i) {
            const Mode& m = modes.mode[static_cast<std::size_t>(i)];
            const double g2 = m.gainL * m.gainL + m.gainR * m.gainR;
            if (g2 <= 1.0e-24)
                continue;
            const double pan = (m.gainR * m.gainR - m.gainL * m.gainL) / g2;
            const float x = graph.toX(panAxis.unit(static_cast<float>(pan)));
            const float y = graph.toY(freq.unit(static_cast<float>(m.hz)));
            const float size = ctx.px(3.0f + 6.0f * static_cast<float>(std::sqrt(g2) / loudest));
            canvas.setColor(voiceColour(m.voice, 0.85f));
            canvas.circle(x - size * 0.5f, y - size * 0.5f, size);
        }
        const float ySub = graph.toY(freq.unit(n.played[ParamId::subLockHz]));
        canvas.setColor(t.bgA(0.6f));
        canvas.rectangle(graph.plotX(), ySub, graph.plotW(), graph.plotY() + graph.plotH() - ySub);
        hba::kit::drawCaption(canvas, graph, "EACH PARTIAL'S PLACE  \xc2\xb7  ITS SIZE ITS LEVEL");
    };
    auto width =
        hba::kit::handle(ctx.model, "Width, Spin", static_cast<int>(ParamId::width), static_cast<int>(ParamId::spin));
    width.follow = false;
    width.place = [&ctx, panAxis](bool played) {
        const float w = played ? ctx.model.played(static_cast<int>(ParamId::width)) : ctx.model.get(ParamId::width);
        const float s = played ? ctx.model.played(static_cast<int>(ParamId::spin)) : ctx.model.get(ParamId::spin);
        return visage::Point{panAxis.unit(std::min(1.0f, 2.0f * w)), 0.08f + 0.84f * s};
    };
    g.addHandle(std::move(width));
    p.valueAt(ParamId::width, "WIDTH", 0, 0);
    p.valueAt(ParamId::spin, "SPIN", 1, 0);
    p.valueAt(ParamId::spinRate, "SPIN RATE", 0, 1);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Vowel: the formants the colour speaks through.

std::unique_ptr<Page> vowelPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "VOWEL  \xc2\xb7  FORMANTS", [&ctx] {
        return ctx.model.get(ParamId::talk) <= 0.0f ? std::string("Off")
                                                    : ctx.model.format(ParamId::vowel, ctx.model.get(ParamId::vowel));
    });
    Page& p = *page;
    p.setRole("Speaks the colour through a voice's three formants: A, E, I, O, U and every blend between.");
    p.choices([] { return std::vector<std::string>{"A", "E", "I", "O", "U"}; },
              [&ctx] { return static_cast<int>(std::lround(ctx.model.get(ParamId::vowel))); },
              [&ctx](int v) { setOnce(ctx, ParamId::vowel, static_cast<float>(v)); }, "VOWEL", 13.0f, 16.0f);
    const Axis freq{100.0f, 6000.0f, true};
    const Axis db{-36.0f, 6.0f};
    auto& g = p.display();
    g.setInsets(40.0f, 18.0f, 8.0f, 18.0f);
    auto trace = std::make_shared<Trace>(), ghost = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey(); };
    g.onPaint = [&ctx, freq, db, trace, ghost](visage::Canvas& canvas, Graph& graph) {
        const Now n = nowOf(ctx), r = ghostOf(ctx);
        hba::kit::drawGrid(canvas, graph, freq, hba::kit::frequencyLines(freq.min, freq.max), db,
                           dbLines(db.min, db.max, 12.0f));
        const auto curve = [&](const Now& at) {
            const Formants f = vowelFormants(at.played[ParamId::vowel], at.played[ParamId::size], at.fs);
            return sampled(freq, 300, [&](double hz) { return std::abs(formantResponse(f, hz, at.fs)); });
        };
        drawResponse(canvas, graph, *trace, *ghost, curve(n), curve(r), db.min, db.max, n.sounding);
        hba::kit::drawCaption(canvas, graph, "FORMANTS  \xc2\xb7  BLENDED IN BY TALK");
    };
    g.describe = [&ctx, freq](visage::Point u) -> std::string {
        const Now n = nowOf(ctx);
        const Formants f = vowelFormants(n.played[ParamId::vowel], n.played[ParamId::size], n.fs);
        const double hz = freq.value(u.x);
        return hzText(hz) + "  \xc2\xb7  " + dbText(toDb(std::abs(formantResponse(f, hz, n.fs)))) + "  \xc2\xb7  F1 " +
               hzText(f[0].hz) + ", F2 " + hzText(f[1].hz);
    };
    // The vowel: its first formant's peak, dragged across (A at the right, I at the left of the path); up is Talk.
    auto vowel =
        hba::kit::handle(ctx.model, "Vowel, Talk", static_cast<int>(ParamId::vowel), static_cast<int>(ParamId::talk));
    vowel.follow = false;
    vowel.place = [&ctx, freq, db](bool played) {
        const Now n = played ? nowOf(ctx) : ghostOf(ctx);
        const Formants f = vowelFormants(n.played[ParamId::vowel], n.played[ParamId::size], n.fs);
        return visage::Point{freq.unit(static_cast<float>(f[1].hz)), db.unit(-30.0f + 30.0f * n.played[ParamId::talk])};
    };
    g.addHandle(std::move(vowel));
    p.valueAt(ParamId::vowel, "VOWEL", 0, 0);
    p.valueAt(ParamId::talk, "TALK", 1, 0);
    p.valueAt(ParamId::size, "SIZE", 0, 1);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Shield: how much of a hit passes uncoloured, by how sharply it rises.

std::unique_ptr<Page> shieldPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SHIELD  \xc2\xb7  TRANSIENTS", [&ctx] {
        return ctx.model.format(ParamId::shield, ctx.model.get(ParamId::shield));
    });
    Page& p = *page;
    p.setRole("Keeps the hits sharp: the sharper a sound rises, the more of it passes around the colour, dry.");
    p.setNote("The hits still ring the colour;\nthe shield keeps their attack dry.");
    const Axis crest{0.0f, 1.0f};
    const Axis share{0.0f, 1.0f};
    auto& g = p.display();
    g.setInsets(40.0f, 18.0f, 8.0f, 18.0f);
    auto trace = std::make_shared<Trace>(), ghost = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey(); };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, crest, share, trace, ghost](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        hba::kit::drawGrid(canvas, graph, crest, {{0.0f, "steady"}, {0.5f, "0.5"}, {1.0f, "a hit"}}, share,
                           {{0.0f, "0%"}, {0.5f, "50%"}, {1.0f, "100% dry", true}});
        const auto curve = [](const Params& at) {
            std::vector<float> ys(120);
            for (std::size_t i = 0; i < ys.size(); ++i)
                ys[i] = static_cast<float>(
                    at[ParamId::shield] *
                    hba::dsp::TransientSplit::maskTarget(static_cast<double>(i) / 119.0, at[ParamId::shieldSens]));
            return ys;
        };
        const Now n = nowOf(ctx), r = ghostOf(ctx);
        drawResponse(canvas, graph, *trace, *ghost, curve(n.played), curve(r.played), share.min, share.max, n.sounding);
        const auto& v = ctx.model.visuals();
        if (v.sounding) { // where the detector is now: its crest, and the share it passes dry
            const float d = ctx.px(7.0f);
            canvas.setColor(t.ink);
            canvas.circle(graph.toX(crest.unit(v.crest)) - d * 0.5f, graph.toY(share.unit(v.shieldMask)) - d * 0.5f, d);
        }
        hba::kit::drawCaption(canvas, graph, "DRY SHARE BY CREST  \xc2\xb7  (FAST - SLOW RMS) / FAST");
    };
    g.describe = [&ctx, crest](visage::Point u) -> std::string {
        const double r = crest.value(u.x);
        const double m =
            ctx.model.played(static_cast<int>(ParamId::shield)) *
            hba::dsp::TransientSplit::maskTarget(r, ctx.model.played(static_cast<int>(ParamId::shieldSens)));
        char buf[64];
        std::snprintf(buf, sizeof buf, "crest %.2f  \xc2\xb7  %d%% passes dry", r,
                      static_cast<int>(std::lround(m * 100.0)));
        return buf;
    };
    // Sensitivity: where the curve leaves the floor (the onset threshold, 0.36 .. 0.12).
    auto sens = hba::kit::handle(ctx.model, "Sensitivity", static_cast<int>(ParamId::shieldSens), -1);
    sens.place = [&ctx](bool played) {
        const float s =
            played ? ctx.model.played(static_cast<int>(ParamId::shieldSens)) : ctx.model.get(ParamId::shieldSens);
        return visage::Point{0.36f - 0.24f * s, 0.0f};
    };
    sens.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::shieldSens,
                      ctx.model.throughRoutes(ParamId::shieldSens, std::clamp((0.36 - u.x) / 0.24, 0.0, 1.0)));
    };
    g.addHandle(std::move(sens));
    auto amount = hba::kit::handle(ctx.model, "Shield", -1, static_cast<int>(ParamId::shield));
    amount.place = [&ctx](bool played) {
        const float a = played ? ctx.model.played(static_cast<int>(ParamId::shield)) : ctx.model.get(ParamId::shield);
        return visage::Point{0.96f, a};
    };
    amount.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::shield, ctx.model.throughRoutes(ParamId::shield, std::clamp(u.y, 0.0f, 1.0f)));
    };
    g.addHandle(std::move(amount));
    p.valueAt(ParamId::shield, "SHIELD", 0, 0);
    p.valueAt(ParamId::shieldSens, "SENSITIVITY", 1, 0);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Sub: the LR4 crossover under which the colour never reaches.

std::unique_ptr<Page> subPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SUB  \xc2\xb7  MONO FLOOR", [&ctx] {
        return ctx.model.format(ParamId::subLockHz, ctx.model.get(ParamId::subLockHz));
    });
    Page& p = *page;
    p.setRole("Below Sub Lock the sound passes around the colour untouched, in phase, mono with Sub Mono.");
    p.toggle(ParamId::subMono, "Sub Mono");
    const Axis freq{20.0f, 1000.0f, true};
    const Axis db{-36.0f, 6.0f};
    auto& g = p.display();
    g.setInsets(40.0f, 18.0f, 8.0f, 18.0f);
    auto lowT = std::make_shared<Trace>(), highT = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey() + static_cast<float>(ctx.model.sampleRate()) * 1.0e-4f; };
    g.onPaint = [&ctx, freq, db, lowT, highT](visage::Canvas& canvas, Graph& graph) {
        const Now n = nowOf(ctx);
        hba::kit::drawGrid(canvas, graph, freq,
                           {{30.0f, "30"}, {50.0f, "50"}, {100.0f, "100 Hz", true}, {200.0f, "200"}, {500.0f, "500"}},
                           db, dbLines(db.min, db.max, 12.0f));
        const double fc = n.played[ParamId::subLockHz];
        const double level = std::pow(10.0, static_cast<double>(n.played[ParamId::subLevelDb]) / 20.0);
        const auto lo = sampled(freq, 240, [&](double hz) { return level * std::abs(crossoverLow(hz, fc, n.fs)); });
        const auto hi = sampled(freq, 240, [&](double hz) { return std::abs(crossoverHigh(hz, fc, n.fs)); });
        highT->set(hi, db.min, db.max);
        highT->draw(canvas, graph, Look::ink, -1.0f, 0.5f);
        lowT->set(lo, db.min, db.max);
        lowT->draw(canvas, graph, Look::light, 0.0f);
        hba::kit::drawCaption(canvas, graph, "LR4  \xc2\xb7  THE SUB (LIGHT) AND THE BODY (INK), AT THE ENGINE'S RATE");
    };
    g.describe = [&ctx, freq](visage::Point u) -> std::string {
        const Now n = nowOf(ctx);
        const double hz = freq.value(u.x);
        const double fc = n.played[ParamId::subLockHz];
        return hzText(hz) + "  \xc2\xb7  sub " +
               dbText(toDb(std::abs(crossoverLow(hz, fc, n.fs))) + n.played[ParamId::subLevelDb]) +
               "  \xc2\xb7  body " + dbText(toDb(std::abs(crossoverHigh(hz, fc, n.fs))));
    };
    // The crossover's handle sits at -6 dB on the split (both bands of an LR4 are -6 dB there).
    auto split = hba::kit::handle(ctx.model, "Sub Lock", static_cast<int>(ParamId::subLockHz), -1);
    split.place = [&ctx, freq, db](bool played) {
        const float hz =
            played ? ctx.model.played(static_cast<int>(ParamId::subLockHz)) : ctx.model.get(ParamId::subLockHz);
        return visage::Point{freq.unit(hz), db.unit(-6.0f)};
    };
    split.pick = [&ctx, freq](visage::Point u) {
        ctx.model.set(ParamId::subLockHz, ctx.model.throughRoutes(ParamId::subLockHz, freq.value(u.x)));
    };
    g.addHandle(std::move(split));
    // The sub's level, at 30 Hz on its curve.
    auto level = hba::kit::handle(ctx.model, "Sub Level", -1, static_cast<int>(ParamId::subLevelDb));
    level.place = [&ctx, freq, db](bool played) {
        const Now n = played ? nowOf(ctx) : ghostOf(ctx);
        const double fc = n.played[ParamId::subLockHz];
        return visage::Point{freq.unit(30.0f),
                             db.unit(n.played[ParamId::subLevelDb] + toDb(std::abs(crossoverLow(30.0, fc, n.fs))))};
    };
    level.pick = [&ctx, db, freq](visage::Point u) {
        const Now n = ghostOf(ctx);
        const double fc = n.played[ParamId::subLockHz];
        (void)freq;
        ctx.model.set(
            ParamId::subLevelDb,
            ctx.model.throughRoutes(ParamId::subLevelDb, db.value(u.y) - toDb(std::abs(crossoverLow(30.0, fc, n.fs)))));
    };
    g.addHandle(std::move(level));
    p.valueAt(ParamId::subLockHz, "SUB LOCK", 0, 0);
    p.valueAt(ParamId::subLevelDb, "SUB LEVEL", 1, 0);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Tame: its cut per Bark band, live, and how hard it leans across the spectrum.

std::unique_ptr<Page> tamePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "TAME  \xc2\xb7  BARK AUTO-TAME", [&ctx] {
        return ctx.model.format(ParamId::tame, ctx.model.get(ParamId::tame));
    });
    Page& p = *page;
    p.setRole("Cuts a resonance that stands out of its neighbours, hardest near the focus: the colour, never harsh.");
    const Axis freq{50.0f, 16000.0f, true};
    const Axis db{-18.0f, 0.0f};
    auto& g = p.display();
    g.setInsets(40.0f, 18.0f, 8.0f, 18.0f);
    auto lean = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey(); };
    g.onPaint = [&ctx, freq, db, lean](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Now n = nowOf(ctx);
        hba::kit::drawGrid(canvas, graph, freq, hba::kit::frequencyLines(freq.min, freq.max), db,
                           {{-12.0f, "-12"}, {-6.0f, "-6"}, {0.0f, "0 dB", true}});
        // The most it can cut at each frequency (-17 dB times Tame times the focus' lean), as a line.
        const double tame = n.played[ParamId::tame], focus = n.played[ParamId::tameFocusHz];
        const auto ys = sampled(freq, 200, [&](double hz) {
            return std::max(1.0e-3, 1.0 - 0.86 * std::min(1.0, tame * tameFocusWeight(hz, focus) * 1.15));
        });
        lean->set(ys, db.min, db.max);
        lean->draw(canvas, graph, Look::ink, -1.0f, 0.6f);
        // The cut now, per Bark band.
        const auto& v = ctx.model.visuals();
        for (int b = 0; b < kBarkBands; ++b) { // band 0 starts at 0 Hz: drawn from the axis' foot
            const float lo =
                graph.toX(freq.unit(std::max(freq.min, static_cast<float>(kBarkEdges[static_cast<std::size_t>(b)]))));
            const float hi = graph.toX(freq.unit(static_cast<float>(kBarkEdges[static_cast<std::size_t>(b) + 1])));
            const float cut = -v.tameDb[static_cast<std::size_t>(b)];
            const float y0 = graph.toY(db.unit(0.0f)), y1 = graph.toY(db.unit(std::max(db.min, cut)));
            canvas.setColor(t.accentA(0.75f));
            canvas.rectangle(lo + ctx.px(1.0f), y0, std::max(ctx.px(1.0f), hi - lo - ctx.px(2.0f)), y1 - y0);
        }
        hba::kit::drawCaption(canvas, graph, "CUT PER BARK BAND, NOW  \xc2\xb7  THE MOST IT WILL CUT (INK)");
    };
    g.describe = [&ctx, freq](visage::Point u) -> std::string {
        const double hz = freq.value(u.x);
        const int b = barkBandOf(hz);
        return "Bark band " + std::to_string(b + 1) + "  " + hzText(kBarkEdges[static_cast<std::size_t>(b)]) + "-" +
               hzText(kBarkEdges[static_cast<std::size_t>(b) + 1]) + "  \xc2\xb7  cut " +
               dbText(-ctx.model.visuals().tameDb[static_cast<std::size_t>(b)]);
    };
    auto focus = hba::kit::handle(ctx.model, "Focus, Tame", static_cast<int>(ParamId::tameFocusHz),
                                  static_cast<int>(ParamId::tame));
    focus.place = [&ctx, freq, db](bool played) {
        const float f =
            played ? ctx.model.played(static_cast<int>(ParamId::tameFocusHz)) : ctx.model.get(ParamId::tameFocusHz);
        const float t = played ? ctx.model.played(static_cast<int>(ParamId::tame)) : ctx.model.get(ParamId::tame);
        return visage::Point{freq.unit(f), db.unit(toDb(std::max(1.0e-3, 1.0 - 0.86 * std::min(1.0, t * 1.15))))};
    };
    focus.pick = [&ctx, freq, db](visage::Point u) {
        ctx.model.set(ParamId::tameFocusHz, ctx.model.throughRoutes(ParamId::tameFocusHz, freq.value(u.x)));
        const double g = std::pow(10.0, static_cast<double>(db.value(u.y)) / 20.0);
        ctx.model.set(ParamId::tame,
                      ctx.model.throughRoutes(ParamId::tame, std::clamp((1.0 - g) / 0.86 / 1.15, 0.0, 1.0)));
    };
    g.addHandle(std::move(focus));
    p.valueAt(ParamId::tame, "TAME", 0, 0);
    p.valueAt(ParamId::tameFocusHz, "FOCUS", 1, 0);
    p.valueAt(ParamId::tameSelect, "SELECT", 0, 1);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Output: grit, air, levels and the ceiling.

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT  \xc2\xb7  GRIT, AIR, CEILING", [&ctx] {
        return ctx.model.format(ParamId::outputDb, ctx.model.get(ParamId::outputDb));
    });
    Page& p = *page;
    p.setRole(
        "Grit on the coloured body (oversampled), air on top, then the sub and the hits back in, and the ceiling.");
    p.chooser(ParamId::gritType, "SHAPER");
    p.toggle(ParamId::limitOn, "Ceiling");
    const Axis in{-24.0f, 6.0f};
    const Axis out{-24.0f, 6.0f};
    auto& g = p.display();
    g.setInsets(40.0f, 18.0f, 8.0f, 18.0f);
    auto trace = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey() + ctx.model.get(ParamId::limitOn); };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, in, out, trace](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Now n = nowOf(ctx);
        hba::kit::drawGrid(canvas, graph, in, {{-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0 dB in", true}}, out,
                           {{-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0 dB out", true}});
        const double ceiling = std::pow(10.0, static_cast<double>(n.played[ParamId::ceilingDb]) / 20.0);
        const bool limit = flagOf(ctx, ParamId::limitOn);
        std::vector<float> ys(160);
        for (std::size_t k = 0; k < ys.size(); ++k) {
            const double x = std::pow(10.0, static_cast<double>(in.value(static_cast<float>(k) / 159.0f)) / 20.0);
            ys[k] = toDb(limit ? hba::dsp::softClip(x, 0.78 * ceiling, ceiling) : x);
        }
        trace->set(ys, out.min, out.max);
        trace->draw(canvas, graph, Look::light, 0.0f);
        const auto& v = ctx.model.visuals();
        if (v.sounding) {
            const float peak = toDb(std::max(v.peakL, v.peakR));
            const float d = ctx.px(7.0f);
            canvas.setColor(v.gainReductionDb > 0.05f ? t.accent : t.ink);
            canvas.circle(graph.toX(in.unit(peak + v.gainReductionDb)) - d * 0.5f, graph.toY(out.unit(peak)) - d * 0.5f,
                          d);
        }
        hba::kit::drawCaption(canvas, graph,
                              limit ? "THE CEILING  \xc2\xb7  SAMPLE PEAK, SOFT FROM 78% OF IT"
                                    : "NO CEILING  \xc2\xb7  A SOFT GUARD FROM +8 dB");
    };
    auto ceilingHandle = hba::kit::handle(ctx.model, "Ceiling", -1, static_cast<int>(ParamId::ceilingDb));
    ceilingHandle.place = [&ctx, out](bool played) {
        const float c =
            played ? ctx.model.played(static_cast<int>(ParamId::ceilingDb)) : ctx.model.get(ParamId::ceilingDb);
        return visage::Point{0.96f, out.unit(c)};
    };
    ceilingHandle.pick = [&ctx, out](visage::Point u) {
        ctx.model.set(ParamId::ceilingDb, ctx.model.throughRoutes(ParamId::ceilingDb, out.value(u.y)));
    };
    g.addHandle(std::move(ceilingHandle));
    p.valueAt(ParamId::grit, "GRIT", 0, 0);
    p.valueAt(ParamId::airDb, "AIR", 1, 0);
    p.valueAt(ParamId::inputDb, "INPUT", 0, 1);
    p.valueAt(ParamId::outputDb, "OUTPUT", 1, 1);
    p.valueAt(ParamId::ceilingDb, "CEILING", 0, 2);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Motion.

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1), [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope")
                                        : hba::kit::choiceName(ctx, static_cast<int>(field(ModField::shape)));
    });
    Page& p = *page;
    p.toggle(field(ModField::on), "On");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");
    p.setNote("Retrig and Envelope start on each MIDI note\nand on each hit the shield hears.");
    hba::kit::MotionValues values;
    values.length = static_cast<int>(field(ModField::rate));
    values.hz = static_cast<int>(field(ModField::hz));
    values.feel = static_cast<int>(field(ModField::feel));
    values.speed = static_cast<int>(field(ModField::speed));
    values.phase = static_cast<int>(field(ModField::phase));
    values.swing = static_cast<int>(field(ModField::swing));
    values.sustain = static_cast<int>(field(ModField::sustain));
    values.depth = static_cast<int>(field(ModField::depth));
    hba::kit::addMotionValues(p, mod, values);
    hba::kit::addMotion(p, mod);
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.setNote("What an effect hears is a source too:\nthe input, the sidechain, the hits.");
    hba::kit::addMatrix(p, 150.0f);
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
        pages_.push_back(latticePage(ctx));
        pages_.push_back(combPage(ctx));
        pages_.push_back(vocoderPage(ctx));
        pages_.push_back(freezePage(ctx));
        pages_.push_back(chordsPage(ctx));
        pages_.push_back(spacePage(ctx));
        pages_.push_back(vowelPage(ctx));
        pages_.push_back(shieldPage(ctx));
        pages_.push_back(subPage(ctx));
        pages_.push_back(tamePage(ctx));
        pages_.push_back(outputPage(ctx));
        for (int m = 0; m < kModCount; ++m)
            pages_.push_back(modPage(ctx, m));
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
    // Pages: the four Colour pages (by engine), the seven other stations, the Motion tabs, the library.
    static constexpr std::size_t kColourPages = 4;
    std::size_t wanted() const {
        switch (context_.focus) {
        case Focus::colour:
            return static_cast<std::size_t>(engineOf(context_));
        case Focus::motion:
            return kColourPages + kStationCount - 1 +
                   static_cast<std::size_t>(std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pages_.size() - 1;
        default:
            return kColourPages + static_cast<std::size_t>(context_.focus) - 1;
        }
    }

    void place() {
        const float t = smoothstep(reveal_.value);
        auto& page = *pages_[current_];
        page.setBounds(0.0f, (1.0f - t) * px(10.0f), width(), height());
        page.setAlphaTransparency(reveal_.value >= 1.0f ? 1.0f : t);
    }

    std::vector<std::unique_ptr<visage::Frame>> pages_;
    std::size_t current_ = 0;
    Smooth reveal_;
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace pv::ui
