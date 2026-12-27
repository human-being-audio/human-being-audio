// SPDX-License-Identifier: GPL-3.0-or-later
// The deck (281 px): each page says what its part of the slicer is for, puts its choices on the left, a picture you
// play in the centre drawn from what the engine plays (the phrase and the procedures are the forecast the engine's
// own planner makes, block by block), and its values compact on the right.
#include "cut_colours.h"
#include "deck.h"
#include "feel.h"
#include "performance.h"

#include <hba/kit/deck.h>
#include <hba/kit/controls.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace lc::ui {

namespace {

// Phrases in rows: the next phrases as `procedure` will cut them, from the forecast (the engine's own planner, each
// block's values read at its own start), on one bar axis so their lengths compare.

struct Rows {
    std::array<const PhraseReport*, 3> reports{};
    int count = 0;
    float units = 8.0f; // across the plot
    int unitsPerBar = 8;
};

// `fixedBars`: an axis of that many bars, still under a drag that changes the phrases' lengths (0: fit them).
Rows rowsOf(Context& ctx, Procedure procedure, int count, int fixedBars = 0) {
    Rows r;
    r.count = count;
    auto& f = forecaster(ctx);
    int bars = 1;
    for (int i = 0; i < count; ++i) {
        r.reports[static_cast<std::size_t>(i)] = &f.with(ctx, procedure, i);
        bars = std::max<int>(bars, r.reports[static_cast<std::size_t>(i)]->bars);
        r.unitsPerBar = std::max<int>(1, r.reports[static_cast<std::size_t>(i)]->unitsPerBar);
    }
    r.units = static_cast<float>(std::clamp(fixedBars > 0 ? fixedBars : bars, 1, kMaxPhraseBars) * r.unitsPerBar);
    return r;
}

// A row's lane inside the plot.
PhraseLayout rowLayout(const Graph& g, const Rows& rows, int row) {
    const float top = g.px(14.0f); // the caption
    const float pitch = (g.plotH() - top) / static_cast<float>(rows.count);
    PhraseLayout L;
    L.x = g.plotX();
    L.w = g.plotW();
    L.y = g.plotY() + top + pitch * static_cast<float>(row) + g.px(16.0f);
    L.h = pitch - g.px(22.0f);
    L.units = rows.units;
    return L;
}

Graph& phraseRows(Page& p, Context& ctx, std::function<Procedure()> procedureNow, int count,
                  std::function<void(visage::Canvas&, Graph&, const Rows&)> overlay = {}, int fixedBars = 0) {
    auto& g = p.display();
    g.setInsets(10.0f, 6.0f, 10.0f, 4.0f);
    g.watch = [&ctx] { return static_cast<float>(forecaster(ctx).key(ctx) % 1000003ull); };
    g.animate = [] { return false; };
    g.onPaint = [&ctx, procedureNow, count, overlay, fixedBars](visage::Canvas& canvas, Graph& graph) {
        const Rows rows = rowsOf(ctx, procedureNow(), count, fixedBars);
        for (int i = 0; i < rows.count; ++i) {
            const PhraseReport& report = *rows.reports[static_cast<std::size_t>(i)];
            PhrasePicture picture;
            picture.phrase = report;
            picture.planned = report.blockCount; // drawn whole: a forecast is all there is
            picture.live = false;
            PhraseStyle style;
            style.waves = false;
            style.threads = false;
            style.solid = true;
            style.presence = i == 0 ? 1.0f : 0.72f;
            const PhraseLayout L = rowLayout(graph, rows, i);
            drawPhrase(canvas, ctx, L, picture, style);
            caps(canvas, ctx, i == 0 ? "NEXT" : "THEN", L.x, L.y - graph.px(15.0f), graph.px(12.0f), 0.32f, 8.0f,
                 visage::Font::kRight, L.w);
        }
        if (overlay)
            overlay(canvas, graph, rows);
    };
    // Point at a cut and it says what it is and what it plays.
    g.describe = [&ctx, &g, procedureNow, count, fixedBars](visage::Point u) -> std::string {
        const Rows rows = rowsOf(ctx, procedureNow(), count, fixedBars);
        const float x = g.toX(u.x), y = g.toY(u.y);
        for (int i = 0; i < rows.count; ++i) {
            const PhraseLayout L = rowLayout(g, rows, i);
            if (y < L.y || y > L.y + L.h)
                continue;
            const auto& report = *rows.reports[static_cast<std::size_t>(i)];
            if (const auto cut = cutAt(report, L.xUnit(x)))
                return describeCut(report, *cut);
        }
        return {};
    };
    return g;
}

std::unique_ptr<Page> phrasePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "CUT", [&ctx] {
        const int lo = static_cast<int>(std::lround(ctx.model.get(ParamId::phraseMin)));
        const int hi = static_cast<int>(std::lround(ctx.model.get(ParamId::phraseMax)));
        const int a = std::min(lo, hi), b = std::max(lo, hi);
        return (a == b ? std::to_string(a) : std::to_string(a) + "\xe2\x80\x93" + std::to_string(b)) +
               (b == 1 ? " bar" : " bars");
    });
    Page& p = *page;
    cutTabs(p, ctx);
    p.setRole(
        "A phrase is a few bars cut in blocks. It reseeds from the seed and its bar: a loop cuts alike each pass.");
    p.tokens(ParamId::grid, "UNITS A BAR", 11.0f, 10.0f);
    p.tokens(ParamId::play, "PLAY", 11.0f, 12.0f);
    p.toggle(ParamId::midiNotes, "MIDI notes");
    auto& seed = p.own<hba::kit::TextButton>(ctx, "New seed", [&ctx] { ctx.model.reseed(); });
    seed.setJustification(visage::Font::kLeft);
    p.leftFrame(seed, 22.0f, nullptr, 120.0f);

    // The next three phrases, on one bar axis; the shortest and longest a phrase may be, dragged along it.
    auto& g = phraseRows(
        p, ctx, [&ctx] { return procedureOf(ctx); }, 3,
        [&ctx](visage::Canvas& canvas, Graph& graph, const Rows& rows) {
            const float one = std::max(1.0f, graph.px(1.0f));
            for (const auto id : {ParamId::phraseMin, ParamId::phraseMax}) {
                const float bars = std::round(ctx.model.get(id));
                const float x = graph.toX(bars * static_cast<float>(rows.unitsPerBar) / rows.units);
                canvas.setColor(ctx.theme.accentA(id == ParamId::phraseMin ? 0.3f : 0.55f));
                canvas.rectangle(x - one * 0.5f, graph.plotY() + graph.px(14.0f), one, graph.plotH() - graph.px(14.0f));
            }
            hba::kit::drawCaption(canvas, graph, "THE NEXT THREE PHRASES, AS THEY WILL CUT");
        },
        kMaxPhraseBars);
    for (const auto [id, label] :
         {std::pair{ParamId::phraseMin, "Shortest"}, std::pair{ParamId::phraseMax, "Longest"}}) {
        auto h = hba::kit::handleX(ctx.model, label, id);
        const float fy = id == ParamId::phraseMin ? 0.03f : 0.09f;
        h.place = [&ctx, id, fy](bool) {
            const Rows rows = rowsOf(ctx, procedureOf(ctx), 3, kMaxPhraseBars);
            return visage::Point{std::round(ctx.model.get(id)) * static_cast<float>(rows.unitsPerBar) / rows.units, fy};
        };
        h.pick = [&ctx, id](visage::Point u) {
            const Rows rows = rowsOf(ctx, procedureOf(ctx), 3, kMaxPhraseBars);
            const float bars = std::round(u.x * rows.units / static_cast<float>(rows.unitsPerBar));
            ctx.model.set(id, std::clamp(bars, 1.0f, static_cast<float>(kMaxPhraseBars)));
        };
        g.addHandle(std::move(h));
    }
    p.valueAt(ParamId::phraseMin, "SHORTEST", 0, 0);
    p.valueAt(ParamId::phraseMax, "LONGEST", 1, 0);
    p.valueAt(ParamId::seed, "SEED", 0, 1);
    // How it plays, beside the values: when Held lets go, Latch (keeps cutting after Cut is let go), Straight (every
    // cut on even divisions of the beat: no triplets) and Hold (the last whole phrase, held and played on).
    constexpr float kColumn2 = kRightX + hba::kit::kValueW + hba::kit::kValueGap;
    constexpr float kRow1 = hba::kit::kValueTop + hba::kit::kValuePitch;
    constexpr float kRow2 = kRow1 + hba::kit::kValuePitch;
    auto& q = p.own<hba::kit::Chooser>(ctx, static_cast<int>(ParamId::quantize), "LETS GO");
    q.setRelevant([&ctx] { return choiceOf(ctx, ParamId::play) == static_cast<int>(Play::held); });
    p.place(q, kColumn2, kRow1 + 2.0f, hba::kit::kValueW, 22.0f);
    p.place(p.own<hba::kit::Toggle>(ctx, static_cast<int>(ParamId::latch), "Latch"), kColumn2, kRow1 + 28.0f,
            hba::kit::kValueW, 20.0f);
    p.place(p.own<hba::kit::Toggle>(ctx, static_cast<int>(ParamId::straight), "Straight"), kRightX, kRow2 + 12.0f,
            hba::kit::kValueW, 20.0f);
    p.place(p.own<hba::kit::Toggle>(ctx, static_cast<int>(ParamId::hold), "Hold the loop"), kColumn2, kRow2 + 12.0f,
            hba::kit::kValueW, 20.0f);
    return page;
}

struct ProcedureText {
    const char* role;
};
constexpr std::array<ProcedureText, 6> kProcedureText{{
    {"Odd-length slices played and repeated, with a stutter roll near the phrase's end."},
    {"Plain slices, or rolls that run even, speed up or slow down by Accel and Ritard."},
    {"Quavers and semiquavers scaled by Activity, closing with a fill into the bar line."},
    {"Straight hits, triplet bounces against the beat, a climbing ratchet and the odd halftime bar."},
    {"The track plays straight, then rolls its last beats into every bar line: even, rushing or dragging."},
    {"The track plays a pass, then loops it, folding into its half, quarter and eighth toward the end."},
}};

std::unique_ptr<Page> cutPage(Context& ctx, Procedure procedure) {
    const auto index = static_cast<std::size_t>(procedure);
    auto page = std::make_unique<Page>(
        ctx, "CUT", [procedure] { return std::string(choices::procedure[static_cast<std::size_t>(procedure)]); });
    Page& p = *page;
    cutTabs(p, ctx);
    p.setRole(kProcedureText[index].role);

    std::function<void(visage::Canvas&, Graph&, const Rows&)> overlay;
    switch (procedure) {
    case Procedure::cutProc11:
        // Where a stutter may start: the phrase's last Stutter Area of a bar.
        overlay = [&ctx](visage::Canvas& canvas, Graph& graph, const Rows& rows) {
            const float area = ctx.model.played(static_cast<int>(ParamId::stutterArea));
            for (int i = 0; i < rows.count; ++i) {
                const auto& r = *rows.reports[static_cast<std::size_t>(i)];
                const PhraseLayout L = rowLayout(graph, rows, i);
                const float end = r.units();
                const float x0 = L.unitX(std::max(0.0f, end - area * static_cast<float>(r.unitsPerBar)));
                canvas.setColor(ctx.theme.accentA(0.07f));
                canvas.rectangle(x0, L.y, L.unitX(end) - x0, L.h);
            }
        };
        break;
    case Procedure::sqPusher:
        overlay = [&ctx](visage::Canvas& canvas, Graph& graph, const Rows& rows) {
            for (int i = 0; i < rows.count; ++i) {
                const auto& r = *rows.reports[static_cast<std::size_t>(i)];
                const PhraseLayout L = rowLayout(graph, rows, i);
                const float x0 = L.unitX(std::max(0.0f, r.units() - static_cast<float>(r.unitsPerBar)));
                canvas.setColor(ctx.theme.accentA(0.06f));
                canvas.rectangle(x0, L.y, L.unitX(r.units()) - x0, L.h);
            }
        };
        break;
    case Procedure::rush:
        overlay = [&ctx](visage::Canvas& canvas, Graph& graph, const Rows& rows) {
            const float beats = std::round(ctx.model.played(static_cast<int>(ParamId::rollBeats)));
            for (int i = 0; i < rows.count; ++i) {
                const auto& r = *rows.reports[static_cast<std::size_t>(i)];
                const PhraseLayout L = rowLayout(graph, rows, i);
                const float upBeat = static_cast<float>(r.unitsPerBar) / std::max(0.5f, r.beatsPerBar);
                for (int bar = 1; bar <= r.bars; ++bar) {
                    const float line = static_cast<float>(bar * r.unitsPerBar);
                    const float x0 = L.unitX(std::max(0.0f, line - beats * upBeat));
                    canvas.setColor(ctx.theme.accentA(0.06f));
                    canvas.rectangle(x0, L.y, L.unitX(line) - x0, L.h);
                }
            }
        };
        break;
    default:
        break;
    }
    auto& g = phraseRows(p, ctx, [procedure] { return procedure; }, 2, overlay);
    g.onPaint = [inner = g.onPaint](visage::Canvas& canvas, Graph& graph) {
        inner(canvas, graph);
        hba::kit::drawCaption(canvas, graph, "THE NEXT TWO PHRASES, AS IT WILL CUT");
    };
    g.watch = [&ctx] {
        return static_cast<float>(forecaster(ctx).key(ctx) % 1000003ull) + ctx.model.get(ParamId::procedure);
    };

    switch (procedure) {
    case Procedure::cutProc11: {
        // The stutter area's edge, on the next phrase: drag it along the bar.
        auto h = hba::kit::handleX(ctx.model, "Stutter Area", ParamId::stutterArea);
        h.place = [&ctx](bool played) {
            const Rows rows = rowsOf(ctx, Procedure::cutProc11, 2);
            const auto& r = *rows.reports[0];
            const float area =
                played ? ctx.model.played(static_cast<int>(ParamId::stutterArea)) : ctx.model.get(ParamId::stutterArea);
            return visage::Point{(r.units() - area * static_cast<float>(r.unitsPerBar)) / rows.units, 0.75f};
        };
        h.pick = [&ctx](visage::Point u) {
            const Rows rows = rowsOf(ctx, Procedure::cutProc11, 2);
            const auto& r = *rows.reports[0];
            ctx.model.set(ParamId::stutterArea,
                          std::clamp((r.units() - u.x * rows.units) / static_cast<float>(r.unitsPerBar), 0.0f, 1.0f));
        };
        g.addHandle(std::move(h));
        p.valueAt(ParamId::stutter, "STUTTER", 0, 0);
        p.valueAt(ParamId::stutterArea, "STUTTER AREA", 1, 0);
        p.valueAt(ParamId::repeatsMin, "FEWEST REPEATS", 0, 1);
        p.valueAt(ParamId::repeatsMax, "MOST REPEATS", 1, 1);
        p.valueAt(ParamId::gate, "GATE", 0, 2);
        p.valueAt(ParamId::fillGate, "STUTTER GATE", 1, 2);
        break;
    }
    case Procedure::warpCut:
        p.valueAt(ParamId::warpSlices, "SLICES", 0, 0);
        p.valueAt(ParamId::warpEven, "EVEN", 1, 0);
        p.valueAt(ParamId::warpRitard, "RITARD", 0, 1);
        p.valueAt(ParamId::warpAccel, "ACCEL", 1, 1);
        p.valueAt(ParamId::gate, "GATE", 0, 2);
        p.valueAt(ParamId::fillGate, "ROLL GATE", 1, 2);
        break;
    case Procedure::sqPusher:
        p.valueAt(ParamId::activity, "ACTIVITY", 0, 0);
        p.valueAt(ParamId::gate, "GATE", 0, 1);
        p.valueAt(ParamId::fillGate, "FILL GATE", 1, 1);
        break;
    case Procedure::bounce:
        p.tokens(ParamId::pitchMode, "PITCH", 11.0f, 12.0f);
        p.valueAt(ParamId::bounce, "BOUNCE", 0, 0);
        p.valueAt(ParamId::ratchet, "RATCHET", 1, 0);
        p.valueAt(ParamId::climb, "CLIMB", 0, 1);
        p.valueAt(ParamId::halftime, "HALFTIME", 1, 1);
        p.valueAt(ParamId::gate, "GATE", 0, 2);
        p.valueAt(ParamId::fillGate, "RATCHET GATE", 1, 2);
        break;
    case Procedure::rush: {
        // How many beats roll into the bar line: drag the roll's start.
        auto h = hba::kit::handleX(ctx.model, "Roll", ParamId::rollBeats);
        h.place = [&ctx](bool played) {
            const Rows rows = rowsOf(ctx, Procedure::rush, 2);
            const auto& r = *rows.reports[0];
            const float beats = std::round(played ? ctx.model.played(static_cast<int>(ParamId::rollBeats))
                                                  : ctx.model.get(ParamId::rollBeats));
            const float upBeat = static_cast<float>(r.unitsPerBar) / std::max(0.5f, r.beatsPerBar);
            return visage::Point{(static_cast<float>(r.unitsPerBar) - beats * upBeat) / rows.units, 0.75f};
        };
        h.pick = [&ctx](visage::Point u) {
            const Rows rows = rowsOf(ctx, Procedure::rush, 2);
            const auto& r = *rows.reports[0];
            const float upBeat = static_cast<float>(r.unitsPerBar) / std::max(0.5f, r.beatsPerBar);
            const float intoBar = std::clamp(u.x * rows.units, 0.0f, static_cast<float>(r.unitsPerBar));
            ctx.model.set(ParamId::rollBeats,
                          std::clamp(std::round((static_cast<float>(r.unitsPerBar) - intoBar) / upBeat), 1.0f, 4.0f));
        };
        g.addHandle(std::move(h));
        p.tokens(ParamId::pitchMode, "PITCH", 11.0f, 12.0f);
        p.valueAt(ParamId::rollBeats, "ROLL", 0, 0);
        p.valueAt(ParamId::rollCurve, "CURVE", 1, 0);
        p.valueAt(ParamId::rollPitch, "RISE", 0, 1);
        break;
    }
    case Procedure::loops:
        p.tokens(ParamId::loopLength, "THE LOOP", 11.0f, 12.0f);
        p.valueAt(ParamId::loopDepth, "DEPTH", 0, 0);
        break;
    default:
        break;
    }
    return page;
}

std::unique_ptr<Page> padPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PADS", [&ctx] {
        return name(ctx, ParamId::padTrigger) + " · " + name(ctx, ParamId::padLength) + " steps";
    });
    auto& p = *page;
    p.setRole("Play a pad to recut the input.");
    p.chooser(ParamId::padLaunch, "Launch");
    p.chooser(ParamId::padRelease, "Release");
    p.chooser(ParamId::padLength, "Steps");
    p.chooser(ParamId::padProtect, "Keep");
    p.chooser(ParamId::padDefault, "Auto pad");
    p.toggle(ParamId::midiNotes, "MIDI notes");
    for (int i = 0; i < 8; ++i) {
        auto& action =
            p.own<hba::kit::Chooser>(ctx, padMove(i), std::to_string(i + 1) + "   /   " + std::to_string(i + 36));
        p.place(action, 376.f + static_cast<float>(i / 4) * 260.f, 39.f + static_cast<float>(i % 4) * 29.f, 243.f,
                26.f);
    }
    auto& align = p.own<hba::kit::TextButton>(ctx, "Play four quarter clicks to measure offset", [&ctx] {
        const auto& v = ctx.model.visuals();
        if (v.calibrated)
            setOnce(
                ctx, ParamId::syncSamples,
                std::clamp(ctx.model.get(ParamId::syncSamples) + static_cast<float>(v.syncError), -24000.f, 24000.f));
    });
    p.place(align, 376, 162, 345, 26);
    auto& reset = p.own<hba::kit::TextButton>(ctx, "Reset offset", [&ctx] { setOnce(ctx, ParamId::syncSamples, 0.f); });
    p.place(reset, 731, 162, 137, 26);
    p.onDraw = [&ctx](visage::Canvas& canvas) {
        for (int i = 0; i < 8; ++i) {
            canvas.setColor(tint(padFamily(ctx, i)));
            canvas.circle(ctx.px(362.f + static_cast<float>(i / 4) * 260.f),
                          ctx.px(49.f + static_cast<float>(i % 4) * 29.f), ctx.px(6.f));
        }
    };
    p.onTick = [&ctx, &align, last = std::array<Family, 8>{}]() mutable {
        const auto& v = ctx.model.visuals();
        align.setLabel(!v.calibrated      ? "Play four quarter clicks to measure offset"
                       : v.syncError == 0 ? "Clicks aligned"
                                          : "Apply click offset   " + std::to_string(v.syncError) +
                                                (std::abs(v.syncError) == 1 ? " sample" : " samples"));
        align.setEnabled(v.calibrated && v.syncError != 0);
        auto previous = last;
        for (int i = 0; i < 8; ++i)
            last[static_cast<std::size_t>(i)] = padFamily(ctx, i);
        return previous != last;
    };
    p.valueAt(ParamId::padDepth, "DEPTH", 0, 0);
    p.valueAt(ParamId::padGate, "GATE", 1, 0);
    p.valueAt(ParamId::padPitch, "TUNE", 0, 1);
    p.valueAt(ParamId::padDecay, "DECAY", 1, 1);
    p.valueAt(ParamId::padGroove, "GROOVE", 0, 2);
    p.valueAt(ParamId::padScatter, "SCATTER", 1, 2);
    p.valueAt(ParamId::padStretch, "STRETCH", 0, 3);
    p.valueAt(ParamId::syncSamples, "OFFSET · SMP", 1, 3);
    return page;
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1), [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : name(ctx, field(ModField::shape));
    });
    Page& p = *page;
    p.toggle(field(ModField::on), "On");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE  \xc2\xb7  RETRIG: AT EACH PHRASE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");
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
    p.setNote("Each block of cuts reads its routes at its\nown start: Phrase is how far in it is.");
    hba::kit::addMatrix(p, 150.0f);
    return page;
}

constexpr int kSliceTabs = 2, kImpactTabs = 3, kGlitchTabs = 3, kResonanceTabs = 3;

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        cutBase_ = pageCount();
        for (int i = 0; i < 6; ++i)
            addPage(cutPage(ctx, static_cast<Procedure>(i)));
        addPage(performancePage(ctx, livecut::engine::Gesture::flip));
        addPage(tapeCutPage(ctx));
        phrase_ = addPage(phrasePage(ctx));
        feel_ = addPage(feelPage(ctx, false));
        playerFeel_ = addPage(feelPage(ctx, true));
        pads_ = addPage(padPage(ctx));
        performance_ = addPage(performancePage(ctx));
        local_ = addPage(performancePage(ctx, livecut::engine::Gesture::phrase, true));
        splice_ = addPage(performancePage(ctx, livecut::engine::Gesture::tape));
        sliceBase_ = pageCount();
        for (int i = 0; i < kSliceTabs; ++i)
            addPage(slicePage(ctx, i));
        impactBase_ = pageCount();
        for (int i = 0; i < kImpactTabs; ++i)
            addPage(impactPage(ctx, i));
        glitchBase_ = pageCount();
        for (int i = 0; i < kGlitchTabs; ++i)
            addPage(glitchPage(ctx, i));
        resonanceBase_ = pageCount();
        for (int i = 0; i < kResonanceTabs; ++i)
            addPage(resonancePage(ctx, i));
        output_ = addPage(outputPage(ctx));
        motionBase_ = pageCount();
        for (int m = 0; m < kModCount; ++m)
            addPage(modPage(ctx, m));
        addPage(matrixPage(ctx));
        addPage(hba::kit::makeResponsesPage(ctx));
        library_ = addPage(makeLibrary(ctx));
        showInitialPage();
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    std::size_t wanted() const override {
        const auto& c = context_;
        switch (c.focus) {
        case Focus::cut:
            if (flagOf(c, ParamId::padMode))
                return pads_;
            if (c.cutTab == 2)
                return fourBarGrid(c) ? playerFeel_ : feel_;
            if (performanceOn(c))
                return flagOf(c, ParamId::playerLocal) ? local_ : performance_;
            if (tapeSplice(c))
                return splice_;
            if (procedureOf(c) == Procedure::flip)
                return cutBase_ + static_cast<std::size_t>(Procedure::flip);
            return c.cutTab == 1 ? phrase_ : cutBase_ + static_cast<std::size_t>(procedureOf(c));
        case Focus::slice:
            return sliceBase_ + static_cast<std::size_t>(std::clamp(c.sliceTab, 0, kSliceTabs - 1));
        case Focus::impact:
            return impactBase_ + static_cast<std::size_t>(std::clamp(c.impactTab, 0, kImpactTabs - 1));
        case Focus::glitch:
            return glitchBase_ + static_cast<std::size_t>(std::clamp(c.glitchTab, 0, kGlitchTabs - 1));
        case Focus::resonance:
            return resonanceBase_ + static_cast<std::size_t>(std::clamp(c.resonanceTab, 0, kResonanceTabs - 1));
        case Focus::output:
            return output_;
        case Focus::motion:
            return motionBase_ + static_cast<std::size_t>(std::clamp(c.motionTab, 0, kResponsesTab));
        case Focus::library:
            return library_;
        }
        return 0;
    }

    std::size_t pads_ = 0, performance_ = 0, local_ = 0, splice_ = 0, cutBase_ = 0, phrase_ = 0, feel_ = 0,
                playerFeel_ = 0, sliceBase_ = 0, impactBase_ = 0, glitchBase_ = 0, resonanceBase_ = 0, output_ = 0,
                motionBase_ = 0, library_ = 0;
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace lc::ui
