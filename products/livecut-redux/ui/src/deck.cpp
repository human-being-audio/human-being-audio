// SPDX-License-Identifier: GPL-3.0-or-later
// The deck (281 px): each page says what its part of the slicer is for, puts its choices on the left, a picture you
// play in the centre drawn from what the engine plays (the phrase and the procedures are the forecast the engine's
// own planner makes, block by block), and its values compact on the right. The Phrase page, a page for each of the
// six cutting procedures, the effects (effects.cpp), the two Motion modulators, the matrix, the responses and the
// library.
#include "deck.h"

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

// ---------------------------------------------------------------------------------------------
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

// The "cut with this procedure" button, or that it is the one playing.
void procedureButton(Page& p, Context& ctx, Procedure procedure) {
    auto& b = p.own<hba::kit::TextButton>(
        ctx, std::string("Cut with ") + std::string(choices::procedure[static_cast<std::size_t>(procedure)]),
        [&ctx, procedure] { setOnce(ctx, ParamId::procedure, static_cast<float>(procedure)); });
    b.setJustification(visage::Font::kLeft);
    p.leftFrame(b, 22.0f, nullptr, 180.0f);
    p.onTick = [&ctx, &b, procedure, before = std::move(p.onTick), shown = -1]() mutable {
        const bool playing = procedureOf(ctx) == procedure;
        const int now = playing ? 1 : 0;
        if (now != shown) {
            shown = now;
            b.setLabel(playing ? std::string("Cutting now")
                               : std::string("Cut with ") +
                                     std::string(choices::procedure[static_cast<std::size_t>(procedure)]));
            b.setActive(playing);
        }
        return before ? before() : false;
    };
}

// ---------------------------------------------------------------------------------------------
// 0. Phrase: how long a phrase is, its grid, its seed, its gates, swing and accent, and how it plays.

std::unique_ptr<Page> phrasePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PHRASE", [&ctx] {
        const int lo = static_cast<int>(std::lround(ctx.model.get(ParamId::phraseMin)));
        const int hi = static_cast<int>(std::lround(ctx.model.get(ParamId::phraseMax)));
        const int a = std::min(lo, hi), b = std::max(lo, hi);
        return (a == b ? std::to_string(a) : std::to_string(a) + "\xe2\x80\x93" + std::to_string(b)) +
               (b == 1 ? " bar" : " bars");
    });
    Page& p = *page;
    p.setRole(
        "A phrase is a few bars cut in blocks. It reseeds from the seed and its bar: a loop cuts alike each pass.");
    p.tokens(ParamId::grid, "UNITS A BAR", 11.0f, 10.0f);
    p.tokens(ParamId::play, "PLAY", 11.0f, 12.0f);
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
    p.valueAt(ParamId::swing, "SWING", 0, 2);
    p.valueAt(ParamId::accent, "ACCENT", 1, 2);
    // How it plays, beside the values: when Held lets go, Latch (keeps cutting after Cut is let go), Straight (every
    // cut on even divisions of the beat: no triplets) and Hold (the last whole phrase, held and played on).
    constexpr float kColumn2 = kRightX + hba::kit::kValueW + hba::kit::kValueGap;
    constexpr float kRow1 = hba::kit::kValueTop + hba::kit::kValuePitch;
    constexpr float kRow3 = hba::kit::kValueTop + 3.0f * hba::kit::kValuePitch;
    auto& q = p.own<hba::kit::Chooser>(ctx, static_cast<int>(ParamId::quantize), "LETS GO");
    q.setRelevant([&ctx] { return choiceOf(ctx, ParamId::play) == static_cast<int>(Play::held); });
    p.place(q, kColumn2, kRow1 + 2.0f, hba::kit::kValueW, 22.0f);
    p.place(p.own<hba::kit::Toggle>(ctx, static_cast<int>(ParamId::latch), "Latch"), kColumn2, kRow1 + 28.0f,
            hba::kit::kValueW, 20.0f);
    p.place(p.own<hba::kit::Toggle>(ctx, static_cast<int>(ParamId::straight), "Straight"), kRightX, kRow3 + 12.0f,
            hba::kit::kValueW, 20.0f);
    p.place(p.own<hba::kit::Toggle>(ctx, static_cast<int>(ParamId::hold), "Hold the phrase"), kColumn2, kRow3 + 12.0f,
            hba::kit::kValueW, 20.0f);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 1. Cut: one page for each procedure, each explaining what it does and shaping it, its next phrases drawn as it
// will cut them.

struct ProcedureText {
    const char* role;
};
constexpr std::array<ProcedureText, kProcedureCount> kProcedureText{{
    {"Nick Collins' BBCut: odd-length cuts played and repeated, and a stutter roll near the phrase's end."},
    {"Nick Collins' WarpCut: plain slices, or rolls that run even, speed up or slow down by Accel."},
    {"Nick Collins' SQPusher: quavers and semiquavers as busy as Activity, and a Squarepusher fill to close."},
    {"Straight hits, triplet bounces against the beat, a ratchet that climbs to close, the odd halftime bar."},
    {"The track as it is, and a roll of its last beats into every bar line: even, rushing or dragging."},
    {"The track plays a pass, then loops it, folding into its half, quarter and eighth toward the end."},
}};

std::unique_ptr<Page> cutPage(Context& ctx, Procedure procedure) {
    const auto index = static_cast<std::size_t>(procedure);
    auto page = std::make_unique<Page>(
        ctx, "CUT", [procedure] { return std::string(choices::procedure[static_cast<std::size_t>(procedure)]); });
    Page& p = *page;
    p.setRole(kProcedureText[index].role);
    // With the Grain or Tape reader the reader lays out every cut and the procedure rests: its values say so.
    const auto cuts = [&ctx] { return choiceOf(ctx, ParamId::reader) == static_cast<int>(Reader::cut); };
    const auto value = [&p, cuts](ParamId id, const char* label, int column, int row) {
        p.valueAt(id, label, column, row).setRelevant(cuts);
    };
    p.choices([] { return std::vector<std::string>(choices::procedure.begin(), choices::procedure.end()); },
              [&ctx] { return static_cast<int>(shownProcedure(ctx)); }, [&ctx](int i) { ctx.cutTab = i; }, nullptr,
              11.0f, 11.0f);
    procedureButton(p, ctx, procedure);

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
    g.onPaint = [&ctx, procedure, inner = g.onPaint](visage::Canvas& canvas, Graph& graph) {
        inner(canvas, graph);
        const bool cutting = choiceOf(ctx, ParamId::reader) == static_cast<int>(Reader::cut);
        hba::kit::drawCaption(canvas, graph,
                              !cutting                        ? "THE TEXTURE PAGE'S READER CUTS: THIS PROCEDURE RESTS"
                              : procedureOf(ctx) == procedure ? "AS IT WILL CUT THE NEXT PHRASES"
                                                              : "IF IT CUT THE NEXT PHRASES");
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
        value(ParamId::stutter, "STUTTER", 0, 0);
        value(ParamId::stutterArea, "STUTTER AREA", 1, 0);
        value(ParamId::repeatsMin, "FEWEST REPEATS", 0, 1);
        value(ParamId::repeatsMax, "MOST REPEATS", 1, 1);
        value(ParamId::gate, "GATE", 0, 2);
        value(ParamId::fillGate, "STUTTER GATE", 1, 2);
        break;
    }
    case Procedure::warpCut:
        value(ParamId::warpSlices, "SLICES", 0, 0);
        value(ParamId::warpEven, "EVEN", 1, 0);
        value(ParamId::warpRitard, "RITARD", 0, 1);
        value(ParamId::warpAccel, "ACCEL", 1, 1);
        value(ParamId::gate, "GATE", 0, 2);
        value(ParamId::fillGate, "ROLL GATE", 1, 2);
        break;
    case Procedure::sqPusher:
        value(ParamId::activity, "ACTIVITY", 0, 0);
        value(ParamId::gate, "GATE", 0, 1);
        value(ParamId::fillGate, "FILL GATE", 1, 1);
        break;
    case Procedure::bounce:
        value(ParamId::bounce, "BOUNCE", 0, 0);
        value(ParamId::ratchet, "RATCHET", 1, 0);
        value(ParamId::climb, "CLIMB", 0, 1);
        value(ParamId::halftime, "HALFTIME", 1, 1);
        value(ParamId::gate, "GATE", 0, 2);
        value(ParamId::fillGate, "RATCHET GATE", 1, 2);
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
            const float intoBar = std::fmod(u.x * rows.units, static_cast<float>(r.unitsPerBar));
            ctx.model.set(ParamId::rollBeats,
                          std::clamp(std::round((static_cast<float>(r.unitsPerBar) - intoBar) / upBeat), 1.0f, 4.0f));
        };
        g.addHandle(std::move(h));
        value(ParamId::rollBeats, "ROLL", 0, 0);
        value(ParamId::rollCurve, "CURVE", 1, 0);
        value(ParamId::rollPitch, "RISE", 0, 1);
        break;
    }
    case Procedure::loops:
        p.tokens(ParamId::loopLength, "THE LOOP", 11.0f, 12.0f);
        value(ParamId::loopDepth, "DEPTH", 0, 0);
        break;
    }
    return page;
}

// ---------------------------------------------------------------------------------------------
// Motion: the two modulators, the matrix and the responses.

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

std::unique_ptr<Page> responsesPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  RESPONSES", [&ctx] { return hba::kit::mappingTitle(ctx); });
    Page& p = *page;
    auto* editor = p.adopt(hba::kit::makeMappingEditor(ctx));
    p.onLayout = [&p, editor] { editor->setBounds(0.0f, 0.0f, p.width(), p.height()); };
    return page;
}

// ---------------------------------------------------------------------------------------------

constexpr int kCutPages = kProcedureCount;
constexpr int kImpactTabs = 3, kTextureTabs = 3, kResonanceTabs = 3;

class Deck final : public Panel {
  public:
    explicit Deck(Context& ctx) : Panel(ctx) {
        add(phrasePage(ctx));
        cutBase_ = pages_.size();
        for (int i = 0; i < kCutPages; ++i)
            add(cutPage(ctx, static_cast<Procedure>(i)));
        shape_ = add(shapePage(ctx));
        glitch_ = add(glitchPage(ctx));
        impactBase_ = pages_.size();
        for (int i = 0; i < kImpactTabs; ++i)
            add(impactPage(ctx, i));
        textureBase_ = pages_.size();
        for (int i = 0; i < kTextureTabs; ++i)
            add(texturePage(ctx, i));
        resonanceBase_ = pages_.size();
        for (int i = 0; i < kResonanceTabs; ++i)
            add(resonancePage(ctx, i));
        output_ = add(outputPage(ctx));
        motionBase_ = pages_.size();
        for (int m = 0; m < kModCount; ++m)
            add(modPage(ctx, m));
        add(matrixPage(ctx));
        add(responsesPage(ctx));
        library_ = add(makeLibrary(ctx));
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
    template <class P> std::size_t add(std::unique_ptr<P> page) {
        pages_.push_back(std::move(page));
        return pages_.size() - 1;
    }

    std::size_t wanted() const {
        const auto& c = context_;
        switch (c.focus) {
        case Focus::phrase:
            return 0;
        case Focus::cut:
            return cutBase_ + static_cast<std::size_t>(shownProcedure(c));
        case Focus::shape:
            return shape_;
        case Focus::glitch:
            return glitch_;
        case Focus::impact:
            return impactBase_ + static_cast<std::size_t>(std::clamp(c.impactTab, 0, kImpactTabs - 1));
        case Focus::texture:
            return textureBase_ + static_cast<std::size_t>(std::clamp(c.textureTab, 0, kTextureTabs - 1));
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

    void place() {
        const float t = smoothstep(reveal_.value);
        auto& page = *pages_[current_];
        page.setBounds(0.0f, (1.0f - t) * px(10.0f), width(), height());
        page.setAlphaTransparency(reveal_.value >= 1.0f ? 1.0f : t);
    }

    std::vector<std::unique_ptr<visage::Frame>> pages_;
    std::size_t cutBase_ = 0, shape_ = 0, glitch_ = 0, impactBase_ = 0, textureBase_ = 0, resonanceBase_ = 0,
                output_ = 0, motionBase_ = 0, library_ = 0;
    std::size_t current_ = 0;
    Smooth reveal_;
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace lc::ui
