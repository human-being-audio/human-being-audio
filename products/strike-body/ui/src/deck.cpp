// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The deck: the page of whatever is in focus. Every page follows the studio's grammar (hba/kit/page.h): its
// choices down the left, a picture of what that part does in the centre (drawn from the engine's own formulas
// in sb/formulas.h and sb/performance.h, as played while a hit sounds), and its values compact on the right.
#include "panels.h"
#include "played.h"

#include "sb/formulas.h"
#include "sb/modal_models.h"
#include "sb/performance.h"

#include <hba/core/value_text.h>
#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/play.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <string>
#include <vector>

namespace sb::ui {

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

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }
int choiceIndex(const Context& ctx, ParamId id) { return static_cast<int>(std::lround(ctx.model.get(id))); }

// Every value as the engine plays it (ui/src/played.h). Every formula below runs on these with no performance of
// its own (the perf:: helpers are the identity with their performance argument at 0).
float at(Context& ctx, ParamId id, bool played) {
    return played ? ctx.model.effective(id) : restValues(ctx)[static_cast<std::size_t>(id)];
}
bool moved(Context& ctx, std::initializer_list<ParamId> ids) {
    if (!ctx.model.sounding())
        return false;
    const auto rest = restValues(ctx);
    for (ParamId id : ids)
        if (std::abs(ctx.model.effective(id) - rest[static_cast<std::size_t>(id)]) > 1.0e-4f)
            return true;
    return false;
}
// The articulation a picture shows: the one sounding, or Main at rest.
Articulation shownArticulation(Context& ctx) {
    const auto& v = ctx.model.visuals();
    return v.active ? static_cast<Articulation>(std::clamp(v.lastArticulation, 0, 3)) : Articulation::main;
}

float toDb(double gain) { return static_cast<float>(20.0 * std::log10(std::max(gain, 1.0e-6))); }

template <std::size_t N, class F> std::array<float, N> sample(const Axis& axis, F&& f) {
    std::array<float, N> out{};
    for (std::size_t i = 0; i < N; ++i)
        out[i] = static_cast<float>(f(axis.value(static_cast<float>(i) / static_cast<float>(N - 1))));
    return out;
}

// The value of a parameter in lo..hi that puts a monotonic f(value) at `target` (bisection), so a handle on a
// curve can be dragged up and down the curve's own scale.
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

void setClamped(Context& ctx, ParamId id, float v) {
    const auto& s = spec(id);
    ctx.model.set(id, std::clamp(v, s.min, s.max));
}

std::vector<GridLine> msLines(std::initializer_list<float> ms) {
    std::vector<GridLine> out;
    for (float m : ms)
        out.push_back({m * 0.001f, m < 1000.0f ? std::to_string(static_cast<int>(m)) + " ms" : "1 s", false});
    return out;
}

std::vector<GridLine> dbLines(float lo, float hi, float step) {
    std::vector<GridLine> out;
    for (float d = std::ceil(lo / step) * step; d <= hi + 0.01f; d += step)
        out.push_back({d, std::to_string(static_cast<int>(d)) + (d == 0.0f ? " dB" : ""), d == 0.0f});
    return out;
}

// Play: how hits take voices and keys, the pads that strike it, and the performance moves.

std::unique_ptr<Page> playPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PLAY", [] { return std::string("Play"); });
    Page& p = *page;
    p.setRole("Play it: each pad strikes one articulation, louder toward its top. Force follows velocity.");
    hba::kit::voicingColumn(p, voicing());
    p.chooser(ParamId::layerSolo, "SOLO");
    auto& pads = p.own<hba::kit::AuditionPads>(
        ctx, std::vector<hba::kit::AuditionPads::Pad>{{"Main", {}}, {"Ghost", {}}, {"Rim", {}}, {"Roll", {}}},
        [&ctx](int pad, float velocity) { ctx.model.triggerAudition(static_cast<Articulation>(pad), velocity); },
        [](int) {}, // a hit plays itself out
        [&ctx](int pad) {
            const auto& v = ctx.model.visuals();
            return v.active && v.lastArticulation == pad ? 1.0f : 0.0f;
        });
    // In Kit mode each articulation has its key; in Chromatic the keys play pitch, and the pads only audition.
    pads.setDetail([&ctx](int pad) {
        static constexpr std::array<const char*, 4> kKit{"C2", "C#2", "D2", "D#2"};
        return choiceIndex(ctx, ParamId::keyTrack) == 0 ? std::string(kKit[static_cast<std::size_t>(pad)])
                                                        : std::string();
    });
    p.place(pads, kCentreX, 22.0f, kCentreW, 236.0f);
    p.valueAt(ParamId::punch, "PUNCH", 0, 0);
    p.valueAt(ParamId::tight, "TIGHT", 1, 0);
    p.valueAt(ParamId::metal, "METAL", 0, 1);
    p.valueAt(ParamId::smack, "SMACK", 1, 1);
    p.valueAt(ParamId::humanize, "HUMANIZE", 0, 2);
    // How hard the hit is played: the layers' gain and the shell's tension bend follow it. Every preset routes
    // Velocity to it (the matrix's first slot), so it follows the keys unless that route is changed.
    p.valueAt(ParamId::force, "FORCE", 1, 2);
    p.valueAt(ParamId::dynamics, "DYNAMICS", 1, 3);
    // In Kit mode a soft Main hit plays as a Ghost: below this velocity (0: never).
    p.valueAt(ParamId::ghostBelow, "GHOST BELOW", 0, 3).setRelevant([&ctx] {
        return choiceIndex(ctx, ParamId::keyTrack) == 0;
    });
    return page;
}

// Body: the fundamental's pitch falling from its drop to the body note, with its decay shaded under it.

std::unique_ptr<Page> bodyPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "BODY", [&ctx] { return choiceOf(ctx, ParamId::bodyWave); });
    Page& p = *page;
    p.setRole("The weight and the note: a tone that drops from the strike to its pitch.");
    p.tokens(ParamId::bodyWave, nullptr, 11.0f, 11.0f);
    p.toggle(ParamId::bodyMute, "Mute");
    p.leftValue(ParamId::bodyPhase, "START PHASE");

    const Axis time{0.0f, 1.0f, false, true}; // seconds, square-root spaced: the drop lives in the first 50 ms
    const Axis hz{20.0f, 4000.0f, true};      // Body Hz with the longest drop and Punch reaches 2.9 kHz
    auto& g = p.display();
    g.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::punch) * 3.0f + ctx.model.get(ParamId::tight) * 5.0f +
               ctx.model.get(ParamId::pitchCurve) * 7.0f + ctx.model.get(ParamId::bodyDecay) * 0.011f;
    };
    // The values are played ones (performance applied), so the helpers run with no performance of their own.
    auto pitchAt = [&ctx](double seconds, bool played) {
        const double drop = at(ctx, ParamId::pitchDrop, played);
        const double dropSeconds = perf::dropPlayedSeconds(at(ctx, ParamId::pitchTime, played));
        const double shape = perf::dropShapeExponent(at(ctx, ParamId::pitchCurve, played));
        return at(ctx, ParamId::bodyHz, played) * std::exp2(pitchOffsetSt(seconds, drop, dropSeconds, shape) / 12.0);
    };
    g.onPaint = [&ctx, &g, time, hz, pitchAt, traces = std::make_shared<std::array<Trace, 3>>()](visage::Canvas& canvas,
                                                                                                 Graph&) {
        const bool played = ctx.model.sounding();
        hba::kit::drawGrid(canvas, g, time, msLines({10.0f, 50.0f, 100.0f, 200.0f, 500.0f}), hz,
                           hba::kit::frequencyLines(20.0f, 4000.0f));
        // The level, as a shade: the body envelope (Body Decay is its -60 dB point).
        const double tau = perf::bodyTauSeconds(at(ctx, ParamId::bodyDecay, played), 0.0);
        (*traces)[0].set(sample<160>(time, [tau](float t) { return std::exp(-t / tau); }), 0.0f, 1.0f);
        (*traces)[0].draw(canvas, g, Look::shade);
        if (moved(ctx,
                  {ParamId::bodyHz, ParamId::pitchDrop, ParamId::pitchTime, ParamId::pitchCurve, ParamId::punch})) {
            (*traces)[1].set(sample<160>(time, [&](float t) { return hz.unit(static_cast<float>(pitchAt(t, false))); }),
                             0.0f, 1.0f);
            (*traces)[1].draw(canvas, g, Look::ghost);
        }
        (*traces)[2].set(sample<160>(time, [&](float t) { return hz.unit(static_cast<float>(pitchAt(t, played))); }),
                         0.0f, 1.0f);
        (*traces)[2].draw(canvas, g, Look::light);
        hba::kit::drawCaption(canvas, g,
                              "Pitch  \xc2\xb7  " + ctx.model.format(ParamId::bodyHz, ctx.model.get(ParamId::bodyHz)));
    };
    // Both handles sit on the curve: the drop where the pitch starts, its time where the drop has run out
    // (Drop Time is its -60 dB point whatever Drop Curve's shape, so the curve is on the body note there).
    // Punch adds to the drop and shortens its time as it plays, so each handle sits on the played curve and a drag
    // sets the stored value that plays where the pointer is.
    auto drop = handleY(ctx.model, "Drop", ParamId::pitchDrop);
    drop.place = [hz, pitchAt](bool played) {
        return visage::Point{0.0f, hz.unit(static_cast<float>(pitchAt(0.0, played)))};
    };
    drop.pick = [&ctx, hz](visage::Point u) {
        const auto rest = restValues(ctx);
        const float body = rest[static_cast<std::size_t>(ParamId::bodyHz)];
        const float added = rest[static_cast<std::size_t>(ParamId::pitchDrop)] - ctx.model.get(ParamId::pitchDrop);
        setClamped(ctx, ParamId::pitchDrop, 12.0f * std::log2(hz.value(u.y) / body) - added);
    };
    g.addHandle(std::move(drop));
    auto dropTime = handleX(ctx.model, "Drop time", ParamId::pitchTime);
    dropTime.place = [&ctx, time, hz, pitchAt](bool played) {
        const double ms = at(ctx, ParamId::pitchTime, played);
        return visage::Point{time.unit(static_cast<float>(ms * 0.001)),
                             hz.unit(static_cast<float>(pitchAt(ms * 0.001, played)))};
    };
    dropTime.pick = [&ctx, time](visage::Point u) {
        const float set = ctx.model.get(ParamId::pitchTime);
        const float played = restValues(ctx)[static_cast<std::size_t>(ParamId::pitchTime)];
        const float ratio = set > 0.0f && played > 0.0f ? played / set : 1.0f; // what Punch does to it
        setClamped(ctx, ParamId::pitchTime, time.value(u.x) * 1000.0f / ratio);
    };
    g.addHandle(std::move(dropTime));
    // The note the body settles on.
    auto note = handleY(ctx.model, "Body", ParamId::bodyHz);
    note.place = [&ctx, hz](bool played) { return visage::Point{0.94f, hz.unit(at(ctx, ParamId::bodyHz, played))}; };
    note.pick = [&ctx, hz](visage::Point u) { // less what the routes do to it as it plays
        setClamped(ctx, ParamId::bodyHz, hz.value(u.y) / playedRatio(ctx, ParamId::bodyHz));
    };
    g.addHandle(std::move(note));

    p.valueAt(ParamId::bodyHz, "BODY", 0, 0);
    p.valueAt(ParamId::bodyDecay, "DECAY", 1, 0);
    p.valueAt(ParamId::pitchDrop, "DROP", 0, 1);
    p.valueAt(ParamId::pitchTime, "DROP TIME", 1, 1);
    p.valueAt(ParamId::pitchCurve, "DROP CURVE", 0, 2);
    p.valueAt(ParamId::bodyLevel, "LEVEL", 1, 2);
    p.valueAt(ParamId::bodyFm, "FM", 0, 3);
    p.valueAt(ParamId::bodyFmRatio, "FM RATIO", 1, 3);
    return page;
}

// Shell: the 24 modes the struck shell rings at, each as loud as the strike position excites it, with what
// rings now in the light.

std::unique_ptr<Page> shellPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SHELL", [&ctx] { return choiceOf(ctx, ParamId::shellModel); });
    Page& p = *page;
    p.setRole("The drum ringing: 24 modes, each as loud as where you strike it.");
    p.chooser(ParamId::shellModel, "MODEL");
    p.chooser(ParamId::malletType, "MALLET");
    p.toggle(ParamId::shellInvert, "Invert");
    p.toggle(ParamId::shellMute, "Mute");

    const Axis hz{40.0f, 20000.0f, true};
    const Axis db{-48.0f, 0.0f};
    auto& g = p.display();
    g.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    g.watch = [&ctx] {
        float key = 0.0f;
        for (ParamId id : {ParamId::shellModel, ParamId::metal, ParamId::bodyHz, ParamId::strikePos,
                           ParamId::shellStretch, ParamId::shellDamp, ParamId::shellDecay, ParamId::tight})
            key += ctx.model.get(id) * (static_cast<float>(id) + 1.0f);
        return key;
    };
    const auto rootHz = [&ctx](bool played) {
        // Played values carry Metal already; the articulation (Rim, Ghost, Roll) shifts the shell as it sounds.
        // At rest it is Main's: what the stored tune means.
        const Articulation art = played ? shownArticulation(ctx) : Articulation::main;
        const double tune = at(ctx, ParamId::shellTune, played) + profileFor(art).shellPitchSt;
        return std::clamp(at(ctx, ParamId::bodyHz, played) * std::exp2(tune / 12.0), 45.0, 4400.0);
    };
    g.onPaint = [&ctx, &g, hz, db, rootHz](visage::Canvas& canvas, Graph&) {
        const bool played = ctx.model.sounding();
        const auto& t = ctx.theme;
        hba::kit::drawGrid(canvas, g, hz, hba::kit::frequencyLines(40.0f, 20000.0f), db, dbLines(-48.0f, 0.0f, 12.0f));
        const auto& geo = modalGeometry(static_cast<ShellModel>(choiceIndex(ctx, ParamId::shellModel)));
        const double root = rootHz(played);
        const double stretch = at(ctx, ParamId::shellStretch, played);
        const double pos =
            std::clamp(at(ctx, ParamId::strikePos, played) + profileFor(shownArticulation(ctx)).strikeShift, 0.0, 1.0);
        const double ceiling = shellModeCeilingHz(ctx.model.sampleRate());
        std::array<double, kModeCount> w{};
        double top = 1.0e-9;
        for (int k = 0; k < kModeCount; ++k) {
            const auto i = static_cast<std::size_t>(k);
            w[i] = strikeModeWeight(geo.gains[i], geo.radialOrder[i], geo.angularOrder[i], pos);
            top = std::max(top, w[i]);
        }
        const auto& v = ctx.model.visuals();
        const float line = std::max(1.0f, ctx.px(1.6f));
        for (int k = 0; k < kModeCount; ++k) {
            const auto i = static_cast<std::size_t>(k);
            const double f = root * stretchedRatio(geo.ratios[i], stretch);
            if (f > ceiling || f < 40.0) // modes above the ceiling are not played
                continue;
            const float x = g.toX(hz.unit(static_cast<float>(f)));
            const float y = g.toY(db.unit(toDb(w[i] / top)));
            canvas.setColor(t.inkA(0.5f));
            canvas.rectangle(x - line * 0.5f, y, line, g.toY(0.0f) - y);
            const float e = v.active ? std::clamp(v.modeEnergy[i], 0.0f, 1.0f) : 0.0f;
            if (e > 0.01f) {
                const float ey = g.toY(db.unit(toDb(e)));
                canvas.setColor(t.accentA(0.85f));
                canvas.rectangle(x - line, ey, 2.0f * line, g.toY(0.0f) - ey);
            }
        }
        hba::kit::drawCaption(
            canvas, g, "Modes  \xc2\xb7  root " + hba::core::formatValueText(root, spec(ParamId::bodyHz).style()));
    };
    // The shell's tuning against the body: drag the root along the spectrum.
    auto tune = handleX(ctx.model, "Tune", ParamId::shellTune);
    tune.place = [rootHz, hz](bool played) {
        return visage::Point{hz.unit(static_cast<float>(rootHz(played))), 0.96f};
    };
    tune.pick = [&ctx, hz](visage::Point u) {
        // The stored tune that plays this root on Main: less what Metal and the routes add as it plays.
        const auto rest = restValues(ctx);
        const float body = rest[static_cast<std::size_t>(ParamId::bodyHz)];
        const float added = rest[static_cast<std::size_t>(ParamId::shellTune)] - ctx.model.get(ParamId::shellTune);
        setClamped(ctx, ParamId::shellTune, 12.0f * std::log2(hz.value(u.x) / body) - added);
    };
    g.addHandle(std::move(tune));

    p.valueAt(ParamId::shellTune, "TUNE", 0, 0);
    p.valueAt(ParamId::shellDecay, "DECAY", 1, 0);
    p.valueAt(ParamId::strikePos, "STRIKE", 0, 1);
    p.valueAt(ParamId::shellTension, "TENSION", 1, 1);
    p.valueAt(ParamId::shellStretch, "STRETCH", 0, 2);
    p.valueAt(ParamId::shellDamp, "HI DAMP", 1, 2);
    p.valueAt(ParamId::shellSpread, "SPREAD", 0, 3);
    p.valueAt(ParamId::shellLevel, "LEVEL", 1, 3);
    return page;
}

// Wire & click: the wire's band and the click's, as the filters that play them.

std::unique_ptr<Page> wirePage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "WIRE  \xc2\xb7  CLICK", [&ctx] { return choiceOf(ctx, ParamId::wireColor); });
    Page& p = *page;
    p.setRole("The snare wires and the stick: the rattle and the crack, ducked so the hit lands first.");
    p.tokens(ParamId::wireColor, nullptr, 11.0f, 11.0f);
    p.toggle(ParamId::wireInvert, "Invert");
    p.toggle(ParamId::wireMute, "Mute");
    p.leftValue(ParamId::wireWidth, "WIDTH");

    const Axis hz{200.0f, 20000.0f, true};
    const Axis db{-36.0f, 6.0f};
    auto& g = p.display();
    g.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    g.watch = [&ctx] { return ctx.model.get(ParamId::wireColor) * 3.0f; };
    g.onPaint = [&ctx, &g, hz, db, traces = std::make_shared<std::array<Trace, 2>>()](visage::Canvas& canvas, Graph&) {
        const bool played = ctx.model.sounding();
        const double sr = ctx.model.sampleRate();
        hba::kit::drawGrid(canvas, g, hz, hba::kit::frequencyLines(200.0f, 20000.0f), db, dbLines(-36.0f, 6.0f, 12.0f));
        const auto color = static_cast<WireColor>(choiceIndex(ctx, ParamId::wireColor));
        const double wireTone = at(ctx, ParamId::wireTone, played), clickTone = at(ctx, ParamId::clickTone, played);
        (*traces)[0].set(
            sample<200>(hz, [&](float f) { return db.unit(toDb(std::abs(clickResponse(f, clickTone, sr)))); }), 0.0f,
            1.0f);
        (*traces)[0].draw(canvas, g, Look::ink, -1.0f, 0.6f);
        (*traces)[1].set(
            sample<200>(hz, [&](float f) { return db.unit(toDb(std::abs(wireResponse(f, color, wireTone, sr)))); }),
            0.0f, 1.0f);
        (*traces)[1].draw(canvas, g, Look::light);
        hba::kit::drawCaption(canvas, g, "Wire  \xc2\xb7  click");
    };
    // Each tone's handle sits on its own curve at its frequency, and follows the pointer across.
    const auto onCurve = [&ctx, hz, db](Graph::Handle& h, ParamId tone, bool isWire) {
        h.place = [&ctx, hz, db, tone, isWire](bool played) {
            const double f = at(ctx, tone, played), sr = ctx.model.sampleRate();
            const auto color = static_cast<WireColor>(choiceIndex(ctx, ParamId::wireColor));
            const auto r = isWire ? wireResponse(f, color, f, sr) : clickResponse(f, f, sr);
            return visage::Point{hz.unit(static_cast<float>(f)), db.unit(toDb(std::abs(r)))};
        };
        h.pick = [&ctx, hz, tone](visage::Point u) { // less what the routes do to it as it plays
            setClamped(ctx, tone, hz.value(u.x) / playedRatio(ctx, tone));
        };
    };
    auto wire = handleX(ctx.model, "Wire tone", ParamId::wireTone);
    onCurve(wire, ParamId::wireTone, true);
    g.addHandle(std::move(wire));
    auto click = handleX(ctx.model, "Click tone", ParamId::clickTone);
    onCurve(click, ParamId::clickTone, false);
    g.addHandle(std::move(click));

    p.valueAt(ParamId::wireTone, "WIRE TONE", 0, 0);
    p.valueAt(ParamId::wireDecay, "DECAY", 1, 0);
    p.valueAt(ParamId::wireBuzz, "BUZZ", 0, 1);
    p.valueAt(ParamId::wireLevel, "LEVEL", 1, 1);
    p.valueAt(ParamId::clickTone, "CLICK TONE", 0, 2);
    p.valueAt(ParamId::clickAmt, "CLICK", 1, 2);
    p.valueAt(ParamId::wireDuck, "DUCK", 0, 3);
    p.valueAt(ParamId::wireDuckMs, "DUCK TIME", 1, 3);
    return page;
}

std::unique_ptr<Page> strikePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "STRIKE", [] { return std::string("Width and clap"); });
    Page& p = *page;
    p.setRole("Open the stereo field over time. Add hand strikes to the wire.");
    p.tokens(ParamId::clapHands, "CLAP HANDS");
    p.leftValue(ParamId::wireLevel, "WIRE LEVEL");
    const auto spreading = [&ctx] { return at(ctx, ParamId::widthTime, false) > 0.0f; };
    const auto clapping = [&ctx] { return choiceIndex(ctx, ParamId::clapHands) > 0; };
    p.valueAt(ParamId::attackWidth, "ATTACK WIDTH", 0, 0).setRelevant(spreading);
    p.valueAt(ParamId::widthTime, "WIDTH TIME", 1, 0);
    p.valueAt(ParamId::wireWidth, "WIRE TAIL", 0, 1);
    p.valueAt(ParamId::shellSpread, "SHELL SPREAD", 1, 1);
    p.valueAt(ParamId::clapGap, "CLAP GAP", 0, 2).setRelevant(clapping);
    p.valueAt(ParamId::clapTexture, "TEXTURE", 1, 2).setRelevant(clapping);
    p.valueAt(ParamId::wireTone, "WIRE TONE", 0, 3);
    p.valueAt(ParamId::wireDecay, "WIRE DECAY", 1, 3);

    constexpr float half = kPlotH * 0.5f;
    const Axis time{0.0f, 0.2f, false, true};
    auto& width = p.display(kCentreX, kPlotTop, kCentreW, half);
    width.setInsets(36.0f, 22.0f, 12.0f, 21.0f);
    width.watch = [&ctx] {
        const auto v = playedParams(ctx);
        return v[ParamId::widthTime] + v[ParamId::attackWidth] * 31.0f + v[ParamId::wireWidth] * 67.0f;
    };
    width.onPaint = [&ctx, time, trace = std::make_shared<Trace>()](visage::Canvas& canvas, Graph& g) {
        hba::kit::drawGrid(canvas, g, time, msLines({10, 40, 100, 200}), Axis{}, {{0.0f, "0%"}, {1.0f, "100%"}});
        const auto values = playedParams(ctx);
        const StrikeWidth curve{values[ParamId::attackWidth], values[ParamId::widthTime]};
        trace->set(sample<240>(time, [&](float t) { return curve.at(1000.0 * t, values[ParamId::wireWidth]); }), 0.0f,
                   1.0f);
        trace->draw(canvas, g, Look::light);
        hba::kit::drawCaption(canvas, g, "Wire width");
    };
    auto attack = handleY(ctx.model, "Attack", ParamId::attackWidth);
    attack.shown = spreading;
    attack.place = [&ctx](bool live) { return visage::Point{0.0f, at(ctx, ParamId::attackWidth, live)}; };
    attack.pick = [&ctx](visage::Point u) {
        setClamped(ctx, ParamId::attackWidth, u.y - playedOffset(ctx, ParamId::attackWidth));
    };
    width.addHandle(std::move(attack));
    auto tail = handle(ctx.model, "Tail", ParamId::widthTime, ParamId::wireWidth);
    tail.place = [&ctx, time](bool live) {
        return visage::Point{time.unit(0.001f * at(ctx, ParamId::widthTime, live)), at(ctx, ParamId::wireWidth, live)};
    };
    tail.pick = [&ctx, time](visage::Point u) {
        setClamped(ctx, ParamId::widthTime, 1000.0f * time.value(u.x) - playedOffset(ctx, ParamId::widthTime));
        setClamped(ctx, ParamId::wireWidth, u.y - playedOffset(ctx, ParamId::wireWidth));
    };
    width.addHandle(std::move(tail));

    const Axis spacing{0.0f, 0.1f};
    auto& clap = p.display(kCentreX, kPlotTop + half, kCentreW, half);
    clap.setInsets(36.0f, 22.0f, 12.0f, 21.0f);
    clap.watch = [&ctx] {
        const auto v = playedParams(ctx);
        return v[ParamId::clapHands] * 43.0f + v[ParamId::clapGap] + v[ParamId::clapTexture] * 13.0f;
    };
    clap.onPaint = [&ctx, spacing, trace = std::make_shared<Trace>()](visage::Canvas& canvas, Graph& g) {
        hba::kit::drawGrid(canvas, g, spacing, msLines({10, 30, 50, 70, 90}), Axis{}, {{0.0f, ""}, {1.0f, ""}});
        const auto values = playedParams(ctx);
        const auto hands = clapOf(values);
        trace->set(sample<512>(spacing, [&](float t) { return hands.gain(t * 1000.0); }), 0.0f, 1.0f);
        trace->draw(canvas, g, hands.gaps == 0 ? Look::ghost : Look::light);
        hba::kit::drawCaption(canvas, g, hands.gaps == 0 ? "Clap off" : "Clap excitation");
    };
    auto gap = handleX(ctx.model, "Clap gap", ParamId::clapGap);
    gap.shown = clapping;
    gap.place = [&ctx, spacing](bool live) {
        const float gaps = at(ctx, ParamId::clapHands, live);
        return visage::Point{spacing.unit(0.001f * gaps * at(ctx, ParamId::clapGap, live)), 0.0f};
    };
    gap.pick = [&ctx, spacing](visage::Point u) {
        const int gaps = choiceIndex(ctx, ParamId::clapHands);
        if (gaps > 0)
            setClamped(ctx, ParamId::clapGap,
                       1000.0f * spacing.value(u.x) / static_cast<float>(gaps) - playedOffset(ctx, ParamId::clapGap));
    };
    clap.addHandle(std::move(gap));
    return page;
}

// Punch: how much the disperser delays each frequency (the smear that makes it hit), and the scoop's level.

std::unique_ptr<Page> punchPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PUNCH", [] { return std::string("Disperse  \xc2\xb7  scoop"); });
    Page& p = *page;
    p.setRole("Make it hit harder: smear the attack in time, and carve out the boxy middle.");
    const Axis hz{20.0f, 20000.0f, true};
    // The delay axis reaches past the most this corner can delay (at full amount: 36 ms at a 70 Hz corner, a few
    // ms at 2.4 kHz), so dragging the amount never rescales the axis under the pointer.
    // Held, it keeps the axis the drag began on: the corner moves under the pointer and must not rescale it.
    struct Frozen {
        Graph* graph = nullptr;
        Axis axis{0.0f, 4.0f};
    };
    auto frozen = std::make_shared<Frozen>();
    const auto delayAxis = [&ctx, hz, frozen](bool played) {
        if (frozen->graph != nullptr && frozen->graph->held())
            return frozen->axis;
        const double corner = at(ctx, ParamId::disperserHz, played);
        double peak = 0.0;
        for (int i = 0; i <= 64; ++i)
            peak = std::max(peak, disperserGroupDelayMs(hz.value(static_cast<float>(i) / 64.0f), 1.0, corner,
                                                        ctx.model.sampleRate()));
        frozen->axis = Axis{0.0f, static_cast<float>(std::max(4.0, std::ceil(peak * 1.15 / 4.0) * 4.0))};
        return frozen->axis;
    };
    const Axis db{-12.0f, 12.0f};
    constexpr float kHalf = (kCentreW - 16.0f) * 0.5f;

    auto& disperse = p.display(kCentreX, kPlotTop, kHalf, kPlotH);
    frozen->graph = &disperse;
    disperse.setInsets(34.0f, 20.0f, 6.0f, 18.0f);
    disperse.watch = [&ctx] { return ctx.model.get(ParamId::smack) * 3.0f; };
    disperse.onPaint = [&ctx, &disperse, hz, delayAxis, trace = std::make_shared<Trace>()](visage::Canvas& canvas,
                                                                                           Graph&) {
        const bool played = ctx.model.sounding();
        const double sr = ctx.model.sampleRate();
        const Axis delay = delayAxis(played);
        std::vector<GridLine> ms;
        const int step = static_cast<int>(delay.max) / 4;
        for (int d = 0; d <= static_cast<int>(delay.max); d += std::max(1, step))
            ms.push_back({static_cast<float>(d), std::to_string(d) + (d == 0 ? " ms" : ""), d == 0});
        hba::kit::drawGrid(canvas, disperse, hz, hba::kit::frequencyLines(20.0f, 20000.0f), delay, ms);
        const double amount = at(ctx, ParamId::disperserAmt, played), corner = at(ctx, ParamId::disperserHz, played);
        trace->set(sample<200>(hz,
                               [&](float f) {
                                   return delay.unit(static_cast<float>(disperserGroupDelayMs(f, amount, corner, sr)));
                               }),
                   0.0f, 1.0f);
        trace->draw(canvas, disperse, Look::light, 0.0f);
        hba::kit::drawCaption(canvas, disperse, "Group delay");
    };
    // On the curve at the corner: across moves the corner, up and down how much it delays there.
    auto corner = handle(ctx.model, "Disperse", ParamId::disperserHz, ParamId::disperserAmt);
    corner.place = [&ctx, hz, delayAxis](bool played) {
        const Axis delay = delayAxis(played);
        const double f = at(ctx, ParamId::disperserHz, played), amount = at(ctx, ParamId::disperserAmt, played);
        return visage::Point{
            hz.unit(static_cast<float>(f)),
            delay.unit(static_cast<float>(disperserGroupDelayMs(f, amount, f, ctx.model.sampleRate())))};
    };
    corner.pick = [&ctx, hz, delayAxis](visage::Point u) {
        const Axis delay = delayAxis(false);
        const float f = std::clamp(hz.value(u.x), spec(ParamId::disperserHz).min, spec(ParamId::disperserHz).max);
        setClamped(ctx, ParamId::disperserHz, f);
        const double sr = ctx.model.sampleRate();
        // Solve for the amount that plays there, then store it less what Smack adds as it plays.
        const float playedAmount =
            solve(0.0f, 1.0f, delay.value(u.y), [&](float a) { return disperserGroupDelayMs(f, a, f, sr); });
        const float added =
            restValues(ctx)[static_cast<std::size_t>(ParamId::disperserAmt)] - ctx.model.get(ParamId::disperserAmt);
        setClamped(ctx, ParamId::disperserAmt, playedAmount - added);
    };
    disperse.addHandle(std::move(corner));

    auto& scoop = p.display(kCentreX + kHalf + 16.0f, kPlotTop, kHalf, kPlotH);
    scoop.setInsets(34.0f, 20.0f, 6.0f, 18.0f);
    scoop.watch = [&ctx] { return ctx.model.get(ParamId::punch) * 3.0f + ctx.model.get(ParamId::smack) * 7.0f; };
    scoop.onPaint = [&ctx, &scoop, hz, db, trace = std::make_shared<Trace>()](visage::Canvas& canvas, Graph&) {
        const bool played = ctx.model.sounding();
        const double sr = ctx.model.sampleRate();
        hba::kit::drawGrid(canvas, scoop, hz, hba::kit::frequencyLines(20.0f, 20000.0f), db,
                           dbLines(-12.0f, 12.0f, 6.0f));
        const double amount = at(ctx, ParamId::scoopAmt, played);
        trace->set(sample<200>(hz, [&](float f) { return db.unit(toDb(std::abs(scoopResponse(f, amount, sr)))); }),
                   0.0f, 1.0f);
        trace->draw(canvas, scoop, Look::light, db.unit(0.0f));
        hba::kit::drawCaption(canvas, scoop, "Scoop");
    };
    // On the curve at the bell's centre: drag it to the level you want there.
    auto carve = handleY(ctx.model, "Scoop", ParamId::scoopAmt);
    carve.place = [&ctx, hz, db](bool played) {
        const double s = at(ctx, ParamId::scoopAmt, played);
        return visage::Point{hz.unit(static_cast<float>(kScoopBellHz)),
                             db.unit(toDb(std::abs(scoopResponse(kScoopBellHz, s, ctx.model.sampleRate()))))};
    };
    carve.pick = [&ctx, db](visage::Point u) {
        const double sr = ctx.model.sampleRate();
        const float playedScoop = solve(-1.0f, 1.0f, db.value(u.y),
                                        [&](float s) { return toDb(std::abs(scoopResponse(kScoopBellHz, s, sr))); });
        const float added =
            restValues(ctx)[static_cast<std::size_t>(ParamId::scoopAmt)] - ctx.model.get(ParamId::scoopAmt);
        setClamped(ctx, ParamId::scoopAmt, playedScoop - added); // less what Punch and Smack add as it plays
    };
    scoop.addHandle(std::move(carve));

    p.valueAt(ParamId::disperserAmt, "DISPERSE", 0, 0);
    p.valueAt(ParamId::disperserHz, "CORNER", 1, 0);
    p.valueAt(ParamId::scoopAmt, "SCOOP", 0, 1);
    p.valueAt(ParamId::punch, "PUNCH", 1, 1);
    p.valueAt(ParamId::smack, "SMACK", 0, 2);
    return page;
}

// Drive: the shaper's transfer, with its drive and wet mix staged as the engine stages them.

std::unique_ptr<Page> drivePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "DRIVE", [&ctx] { return choiceOf(ctx, ParamId::driveModel); });
    Page& p = *page;
    p.setRole("Saturate the whole hit for weight and edge.");
    p.chooser(ParamId::driveModel, "SHAPER");
    const Axis in{-1.5f, 1.5f};
    const Axis out{-1.5f, 1.5f};
    auto& g = p.display(kCentreX, kPlotTop, kPlotH, kPlotH);
    g.setInsets(30.0f, 20.0f, 6.0f, 18.0f);
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::driveModel) * 3.0f + ctx.model.get(ParamId::punch) * 5.0f +
               ctx.model.get(ParamId::smack) * 7.0f;
    };
    g.onPaint = [&ctx, &g, in, out, traces = std::make_shared<std::array<Trace, 3>>()](visage::Canvas& canvas, Graph&) {
        const bool played = ctx.model.sounding();
        const std::vector<GridLine> lines{{-1.0f, "-1", false}, {0.0f, "0", true}, {1.0f, "1", false}};
        hba::kit::drawGrid(canvas, g, in, lines, out, lines);
        const auto model = shaperModelFor(choiceIndex(ctx, ParamId::driveModel));
        (*traces)[0].set(sample<200>(in, [&](float x) { return out.unit(x); }), 0.0f, 1.0f);
        (*traces)[0].draw(canvas, g, Look::ghost, -1.0f, 0.4f); // straight through, for reference
        if (moved(ctx, {ParamId::drive})) {
            const double rest = restValues(ctx)[static_cast<std::size_t>(ParamId::drive)];
            (*traces)[1].set(
                sample<200>(in, [&](float x) { return out.unit(static_cast<float>(driveTransfer(model, rest, x))); }),
                0.0f, 1.0f);
            (*traces)[1].draw(canvas, g, Look::ghost);
        }
        const double drive = at(ctx, ParamId::drive, played);
        (*traces)[2].set(
            sample<200>(in, [&](float x) { return out.unit(static_cast<float>(driveTransfer(model, drive, x))); }),
            0.0f, 1.0f);
        (*traces)[2].draw(canvas, g, Look::light);
        hba::kit::drawCaption(canvas, g, "Transfer");
    };
    // On the curve where a full-scale input lands.
    auto drive = handleY(ctx.model, "Drive", ParamId::drive);
    drive.place = [&ctx, in, out](bool played) {
        const auto model = shaperModelFor(choiceIndex(ctx, ParamId::driveModel));
        return visage::Point{in.unit(1.0f),
                             out.unit(static_cast<float>(driveTransfer(model, at(ctx, ParamId::drive, played), 1.0)))};
    };
    // A vertical drag moves Drive by how far it goes: where full scale lands barely moves for the clippers and
    // turns back on itself for the folders, so it can't be solved from the pointer.
    drive.follow = false;
    g.addHandle(std::move(drive));
    p.valueAt(ParamId::drive, "DRIVE", 0, 0);
    p.valueAt(ParamId::outputDb, "OUTPUT", 1, 0);
    return page;
}

// Output: the room's early reflections in time, and the output stage.

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT", [] { return std::string("Output"); });
    Page& p = *page;
    p.setRole("The room it sits in, and how loud it leaves.");
    p.toggle(ParamId::subMono, "Mono below 120 Hz");
    p.toggle(ParamId::limiter, "Limiter");
    const Axis time{0.0f, 0.04f, false, true};
    const Axis db{-48.0f, 0.0f};
    auto& g = p.display();
    g.watch = [&ctx] { return ctx.model.get(ParamId::tight) * 3.0f; };
    g.setInsets(36.0f, 20.0f, 8.0f, 18.0f);
    // The room's first arrivals, exactly where and how loud the engine's lines put them (before their
    // damping spreads each one a little), against the dry hit at 0 dB, and the level its feedback leaves
    // after each further pass round the lines.
    g.onPaint = [&ctx, &g, time, db, trace = std::make_shared<Trace>()](visage::Canvas& canvas, Graph&) {
        const bool played = ctx.model.sounding();
        const auto& t = ctx.theme;
        const double sr = ctx.model.sampleRate();
        hba::kit::drawGrid(canvas, g, time, msLines({1.0f, 5.0f, 10.0f, 20.0f, 40.0f}), db,
                           dbLines(-48.0f, 0.0f, 12.0f));
        const double room = at(ctx, ParamId::roomAmt, played);
        const float line = std::max(1.0f, ctx.px(2.0f));
        canvas.setColor(t.ink);
        canvas.rectangle(g.toX(0.0f), g.toY(1.0f), line, g.toY(0.0f) - g.toY(1.0f)); // the hit itself
        if (room <= 0.003) { // the engine leaves the room out below this
            hba::kit::drawCaption(canvas, g, "Room  \xc2\xb7  off");
            return;
        }
        double first = 0.0, mean = 0.0, earliest = 1.0;
        for (int k = 0; k < 4; ++k) {
            const auto i = static_cast<std::size_t>(k);
            const double gain =
                kRoomInject * kRoomOut * room * std::max(std::abs(kRoomMixLeft[i]), std::abs(kRoomMixRight[i]));
            first = std::max(first, gain);
            mean += roomLineSeconds(k, sr) * 0.25;
            earliest = std::min(earliest, roomLineSeconds(k, sr));
            const float x = g.toX(time.unit(static_cast<float>(roomLineSeconds(k, sr))));
            const float y = g.toY(db.unit(toDb(gain)));
            canvas.setColor(t.accentA(0.9f));
            canvas.rectangle(x - line * 0.5f, y, line, g.toY(0.0f) - y);
        }
        const double fb = perf::roomFeedback(room, at(ctx, ParamId::tight, played));
        trace->set(sample<160>(time,
                               [&](float s) {
                                   if (s < earliest) // nothing has come back yet
                                       return -1.0f;
                                   return db.unit(toDb(first * std::pow(fb, (s - earliest) / mean)));
                               }),
                   0.0f, 1.0f);
        trace->draw(canvas, g, Look::ghost);
        hba::kit::drawCaption(canvas, g, "Room  \xc2\xb7  first arrivals, before damping");
    };
    auto roomHandle = handleY(ctx.model, "Room", ParamId::roomAmt);
    roomHandle.place = [&ctx, time, db](bool played) {
        const double gain = kRoomInject * kRoomOut * at(ctx, ParamId::roomAmt, played);
        return visage::Point{time.unit(static_cast<float>(roomLineSeconds(0, ctx.model.sampleRate()))),
                             db.unit(toDb(gain))};
    };
    roomHandle.pick = [&ctx, db](visage::Point u) {
        setClamped(ctx, ParamId::roomAmt,
                   static_cast<float>(std::pow(10.0, db.value(u.y) / 20.0) / (kRoomInject * kRoomOut)));
    };
    g.addHandle(std::move(roomHandle));
    p.valueAt(ParamId::roomAmt, "ROOM", 0, 0);
    p.valueAt(ParamId::outputDb, "OUTPUT", 1, 0);
    p.valueAt(ParamId::humanize, "HUMANIZE", 0, 1);
    return page;
}

// Motion: the envelopes and the LFO (drawn curves, with the shape shelf), the matrix and the responses.

std::unique_ptr<Page> envelopePage(Context& ctx, int index, ParamId time) {
    const std::string name = std::string(kModCurveNames[static_cast<std::size_t>(index)]);
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  " + name, [name] { return name; });
    Page& p = *page;
    auto& length = p.own<Tape>(ctx, time, "TIME");
    auto* editor = p.adopt(hba::kit::makeCurveEditor(ctx, index));
    auto* shelf = p.adopt(hba::kit::makeShapeShelf(ctx, index));
    p.onLayout = [&p, &length, editor, shelf] {
        length.setBounds(p.px(kCentreX), p.px(14.0f), p.px(kCentreW), p.px(46.0f));
        shelf->setBounds(p.px(kCentreX), p.px(74.0f), p.px(kCentreW), p.px(196.0f));
        editor->setBounds(p.px(kRightX - 40.0f), p.px(20.0f), p.px(kRightW + 40.0f), p.height() - p.px(30.0f));
    };
    p.setNote("Starts with every hit");
    return page;
}

std::unique_ptr<Page> lfoPage(Context& ctx) {
    const int index = static_cast<int>(ModCurve::lfo);
    auto page =
        std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  LFO", [&ctx] { return choiceOf(ctx, ParamId::lfoShape); });
    Page& p = *page;
    p.tokens(ParamId::lfoShape, nullptr, 11.0f, 11.0f);
    p.tokens(ParamId::lfoMode, "MODE", 11.0f, 11.0f);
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
    p.onLayout = [&p, &rate, &hz, &phase, editor, shelf] {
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
    p.place(*editor, kCentreX, 40.0f, kRightX + kRightW - kCentreX, 232.0f); // under its caption, as HBA-2X9's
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

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(playPage(ctx));
        addPage(bodyPage(ctx));
        addPage(shellPage(ctx));
        addPage(wirePage(ctx));
        addPage(strikePage(ctx));
        addPage(punchPage(ctx));
        addPage(drivePage(ctx));
        addPage(outputPage(ctx));
        addPage(envelopePage(ctx, static_cast<int>(ModCurve::env1), ParamId::env1Time));
        addPage(envelopePage(ctx, static_cast<int>(ModCurve::env2), ParamId::env2Time));
        addPage(lfoPage(ctx));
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
    std::size_t wanted() const override {
        switch (context_.focus) {
        case Focus::motion:
            return static_cast<std::size_t>(kStationCount + std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pageCount() - 1;
        default:
            return static_cast<std::size_t>(context_.focus);
        }
    }
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace sb::ui
