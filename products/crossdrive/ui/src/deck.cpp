// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"
#include "pen.h"
#include "pictures.h"

#include <hba/kit/deck.h>
#include <hba/kit/field.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace xd::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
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

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

using P = ParamId;

auto inMix(Context& ctx) {
    return [&ctx] { return ctx.model.get(P::solo) < 0.5f; };
}

void bandAmounts(Page& page, Context& ctx) {
    constexpr std::array labels{"LOW WET", "MID WET", "HIGH WET"};
    for (std::size_t i = 0; i < kBandWet.size(); ++i)
        page.value(kBandWet[i], labels[i], kLeftX, 126.f + 49.f * static_cast<float>(i), hba::kit::kLeftW)
            .setRelevant([&ctx, i] {
                const auto solo = static_cast<int>(ctx.model.get(P::solo));
                return solo ? solo == static_cast<int>(i + 1)
                            : ctx.model.get(P::monitor) != static_cast<float>(Monitor::links);
            });
}

std::unique_ptr<Page> linksPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "INTERACTIONS", [] { return std::string("Links"); });
    auto& p = *page;
    p.setRole("Balance clean and shaped bands below. The links still hear the driven signal.");
    bandAmounts(p, ctx);
    probeGraph(ctx, p.display());
    p.valueAt(P::lowMid, "LOW + MID", 0, 0).setRelevant(inMix(ctx));
    p.valueAt(P::lowHigh, "LOW + HIGH", 1, 0).setRelevant(inMix(ctx));
    p.valueAt(P::midHigh, "MID + HIGH", 0, 1).setRelevant(inMix(ctx));
    p.valueAt(P::trio, "TRIO", 1, 1).setRelevant(inMix(ctx));
    p.valueAt(P::lowSplit, "LOW SPLIT", 0, 2);
    p.valueAt(P::highSplit, "HIGH SPLIT", 1, 2);
    p.valueAt(P::edge, "EDGE", 0, 3).setRelevant([&ctx] { return !isDrawingShape(ctx); });
    p.valueAt(P::trim, "COMPENSATE", 1, 3);
    return page;
}

std::unique_ptr<Page> bandsPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "BAND MIXER", [] { return std::string("Bands"); });
    auto& p = *page;
    p.setRole("Drag across for Feed, up for Wet. Each pad tests a −12 dB sine before Return.");
    bandAmounts(p, ctx);
    constexpr float pitch = kCentreW / 3;
    for (std::size_t i = 0; i < 3; ++i)
        bandPad(ctx, p.display(kCentreX + static_cast<float>(i) * pitch, kPlotTop, pitch, kPlotH), i);
    p.valueAt(P::lowSplit, "LOW SPLIT", 0, 0);
    p.valueAt(P::highSplit, "HIGH SPLIT", 1, 0);
    p.valueAt(P::lowFeed, "LOW FEED", 0, 1);
    const auto hearReturns = [&ctx] {
        return ctx.model.get(P::solo) < .5f && ctx.model.get(P::monitor) != static_cast<float>(Monitor::links);
    };
    p.valueAt(P::lowOut, "LOW RETURN", 1, 1).setRelevant(hearReturns);
    p.valueAt(P::midFeed, "MID FEED", 0, 2);
    p.valueAt(P::midOut, "MID RETURN", 1, 2).setRelevant(hearReturns);
    p.valueAt(P::highFeed, "HIGH FEED", 0, 3);
    p.valueAt(P::highOut, "HIGH RETURN", 1, 3).setRelevant(hearReturns);
    return page;
}

std::unique_ptr<Page> curvePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "DISTORTION", [&ctx] { return choiceText(ctx, P::shape); });
    auto& p = *page;
    p.setRole("Trace samples −1 to +1 into Draw. Use Pencil for a stroke or Points for precision.");
    p.chooser(P::shape, "SHAPE");
    using Button = hba::kit::TextButton;
    auto& trace = p.own<Button>(ctx, "Trace into Draw", [&ctx] { reshape(ctx, Tool::trace); });
    trace.setActive(true);
    p.place(trace, kLeftX, 164, 116, 28);
    harmonicGraph(ctx, p.display(kRightX, 187, kRightW, 77));
    auto& transfer = p.display();
    transferGraph(ctx, transfer, false);
    const auto mode = std::make_shared<PenMode>();
    auto& drawing = p.display();
    drawEditor(ctx, drawing, mode);
    p.valueAt(P::drive, "DRIVE", 0, 0);
    p.valueAt(P::trim, "COMPENSATE", 1, 0);
    auto& edge = p.valueAt(P::edge, "EDGE", 0, 1);
    auto& bias = p.valueAt(P::bias, "BIAS", 1, 1);
    auto& fold = p.valueAt(P::fold, "FOLD", 0, 2);
    p.valueAt(P::mix, "MIX", 1, 2).setRelevant(inMix(ctx));
    auto& pencil = p.own<Button>(ctx, "Pencil", [mode] { mode->pencil = true; });
    auto& dots = p.own<Button>(ctx, "Points", [mode] { mode->pencil = false; });
    p.place(pencil, kLeftX, 164, 76, 28);
    p.place(dots, kLeftX + 88, 164, 76, 28);
    auto button = [&](const char* name, Tool tool, float x, float y) {
        auto& action = p.own<Button>(ctx, name, [&ctx, tool] { reshape(ctx, tool); });
        action.setActive(true);
        p.place(action, x, y, 126, 30);
        return &action;
    };
    const std::array<visage::Frame*, 8> edits{&drawing,
                                              &pencil,
                                              &dots,
                                              button("Linear", Tool::linear, kLeftX, 206),
                                              button("Invert", Tool::flip, kLeftX + 144, 206),
                                              button("Mirror + to −", Tool::reflectPositive, kRightX, 80),
                                              button("Mirror − to +", Tool::reflectNegative, kRightX + 160, 80),
                                              button("Soften", Tool::soften, kRightX, 138)};
    const std::array<visage::Frame*, 5> fixed{&transfer, &trace, &edge, &bias, &fold};
    p.onTick = [&ctx, edits, fixed, &pencil, &dots, &drawing, mode, previous = -1]() mutable {
        const bool draw = isDrawingShape(ctx);
        const int state = draw ? (mode->pencil ? 1 : 2) : 0;
        if (state == previous)
            return false;
        previous = state;
        for (auto* f : edits)
            f->setVisible(draw);
        for (auto* f : fixed)
            f->setVisible(!draw);
        pencil.setActive(mode->pencil);
        dots.setActive(!mode->pencil);
        if (draw)
            drawing.redraw();
        return true;
    };
    p.onTick();
    return page;
}

std::unique_ptr<Page> followPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FOLLOWER", [&ctx] { return choiceText(ctx, ParamId::envSource); });
    Page& p = *page;
    p.setRole("Let input or sidechain level move a link, the drive or any other destination.");
    p.tokens(ParamId::envSource, "LISTENS TO", 11.5f, 12.0f);

    // The curve reaches 90% of each transition at its handle.
    auto& g = p.display();
    g.setInsets(30.0f, 24.0f, 10.0f, 20.0f);
    const Axis time{0.0f, 2.0f, false, true}, level{0.0f, 1.05f};
    Graph::Handle attack = hba::kit::handleX(ctx.model, "Attack", ParamId::envAttack);
    throughRoutesX(
        ctx, attack, ParamId::envAttack, [time](float ms) { return time.unit(ms * 0.001f) * 0.5f; },
        [time](float u) { return std::clamp(time.value(u * 2.0f) * 1000.0f, 1.0f, 250.0f); }, 0.9f / 1.05f);
    g.addHandle(std::move(attack));
    Graph::Handle release = hba::kit::handleX(ctx.model, "Release", ParamId::envRelease);
    throughRoutesX(
        ctx, release, ParamId::envRelease, [time](float ms) { return 0.5f + time.unit(ms * 0.001f) * 0.5f; },
        [time](float u) { return std::clamp(time.value(std::max(0.0f, u - 0.5f) * 2.0f) * 1000.0f, 10.0f, 2000.0f); },
        0.1f / 1.05f);
    g.addHandle(std::move(release));
    const auto trace = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey(); };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, trace, time, level](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        hba::kit::drawCaption(canvas, graph, "RISE  \xc2\xb7  FALL  \xc2\xb7  90% OF THE WAY");
        const float line = std::max(1.0f, graph.px(0.8f));
        vline(canvas, graph.toX(0.5f), graph.plotY(), graph.plotH(), line, t.inkA(0.10f));
        const double a = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::envAttack))) * 0.001;
        const double r = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::envRelease))) * 0.001;
        std::array<float, 160> curve{};
        for (std::size_t i = 0; i < curve.size(); ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(curve.size() - 1);
            if (u < 0.5f) {
                const double s = static_cast<double>(time.value(u * 2.0f));
                curve[i] = static_cast<float>(1.0 - std::exp(-s * kFollowerTimeConstants / std::max(a, 1e-4)));
            } else {
                const double s = static_cast<double>(time.value((u - 0.5f) * 2.0f));
                curve[i] = static_cast<float>(std::exp(-s * kFollowerTimeConstants / std::max(r, 1e-3)));
            }
        }
        trace->set(curve, level.min, level.max);
        trace->draw(canvas, graph, Look::light, 0.0f);
        // Where the follower is now: the Env source's level.
        if (ctx.model.sounding()) {
            const float lv = std::clamp(ctx.model.visuals().engine.envLevel, 0.0f, 1.0f);
            const float y = graph.toY(level.unit(lv));
            hline(canvas, graph.plotX(), y, graph.plotW(), std::max(1.0f, graph.px(1.0f)), t.accentA(0.35f));
            caps(canvas, ctx, "NOW", graph.plotX() + graph.plotW() - graph.px(30.0f), y - graph.px(14.0f),
                 graph.px(10.0f), 0.6f, 8.0f);
        }
        for (const auto& [u, label] : {std::pair{0.25f, "RISE"}, std::pair{0.75f, "FALL"}})
            caps(canvas, ctx, label, graph.toX(u) - graph.px(30.0f), graph.plotY() + graph.plotH() + graph.px(4.0f),
                 graph.px(10.0f), 0.4f, 8.0f, visage::Font::kCenter, graph.px(60.0f));
    };
    p.valueAt(ParamId::envSens, "SENS", 0, 0);
    p.valueAt(ParamId::envAttack, "ATTACK", 1, 0);
    p.valueAt(ParamId::envRelease, "RELEASE", 0, 1);
    return page;
}

class LevelPicture final : public visage::Frame, public Live {
  public:
    explicit LevelPicture(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~LevelPicture() override { std::erase(ctx_.live, static_cast<Live*>(this)); }
    void tick() override {
        if (!isDrawing())
            return;
        const auto& v = ctx_.model.visuals();
        Key k;
        k(v.peakDbLeft)(v.peakDbRight)(v.inPeakDbLeft)(v.inPeakDbRight)(v.gainReductionDb)(static_cast<double>(
            v.latencySamples))(ctx_.model.played(static_cast<int>(ParamId::ceiling)))(ctx_.model.get(ParamId::limit));
        if (k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            redraw();
        }
    }
    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const float lo = -60.0f, hi = 6.0f;
        const float x0 = ctx_.px(40.0f), x1 = width() - ctx_.px(10.0f);
        const auto xAt = [&](float db) { return x0 + (x1 - x0) * (std::clamp(db, lo, hi) - lo) / (hi - lo); };
        caps(canvas, ctx_, "LEVELS  \xc2\xb7  SAMPLE PEAK, DBFS", 0.0f, ctx_.px(4.0f), ctx_.px(12.0f), 0.5f, 8.5f);
        for (float db : {-60.0f, -48.0f, -36.0f, -24.0f, -12.0f, -6.0f, 0.0f}) {
            vline(canvas, xAt(db), ctx_.px(24.0f), ctx_.px(150.0f), 1.0f, t.inkA(db == 0.0f ? 0.2f : 0.06f));
            char buf[8];
            std::snprintf(buf, sizeof buf, "%.0f", static_cast<double>(db));
            text(canvas, ctx_, buf, xAt(db) - ctx_.px(16.0f), ctx_.px(176.0f), ctx_.px(32.0f), ctx_.px(12.0f), 8.5f,
                 0.4f, Weight::regular, visage::Font::kCenter);
        }
        const bool limiting = ctx_.model.get(ParamId::limit) >= 0.5f;
        const float ceiling = ctx_.model.played(static_cast<int>(ParamId::ceiling));
        if (limiting) {
            vline(canvas, xAt(ceiling), ctx_.px(24.0f), ctx_.px(150.0f), std::max(1.0f, ctx_.px(1.2f)),
                  t.accentA(0.6f));
            caps(canvas, ctx_, "CEILING", xAt(ceiling) - ctx_.px(60.0f), ctx_.px(194.0f), ctx_.px(10.0f), 0.55f, 8.0f,
                 visage::Font::kRight, ctx_.px(56.0f));
        }
        const auto bar = [&](float y, float db, const char* label, bool output) {
            caps(canvas, ctx_, label, 0.0f, y + ctx_.px(1.0f), ctx_.px(10.0f), 0.5f, 8.0f);
            canvas.setColor(t.inkA(0.06f));
            canvas.rectangle(x0, y, x1 - x0, ctx_.px(10.0f));
            const bool over = output && db >= 0.0f; // red only for a real over
            canvas.setColor(over ? t.alert : (output ? t.accentA(0.9f) : t.inkA(0.6f)));
            canvas.rectangle(x0, y, xAt(db) - x0, ctx_.px(10.0f));
        };
        bar(ctx_.px(34.0f), v.inPeakDbLeft, "IN L", false);
        bar(ctx_.px(50.0f), v.inPeakDbRight, "IN R", false);
        bar(ctx_.px(84.0f), v.peakDbLeft, "OUT L", true);
        bar(ctx_.px(100.0f), v.peakDbRight, "OUT R", true);
        // The limiter's gain reduction, read from the limiter, as its own mark.
        caps(canvas, ctx_, "GR", 0.0f, ctx_.px(131.0f), ctx_.px(10.0f), 0.5f, 8.0f);
        const float gr = std::clamp(v.gainReductionDb, 0.0f, 24.0f);
        canvas.setColor(t.inkA(0.06f));
        canvas.rectangle(x0, ctx_.px(130.0f), x1 - x0, ctx_.px(6.0f));
        canvas.setColor(t.inkA(0.75f));
        const float grW = (x1 - x0) * gr / 24.0f;
        canvas.rectangle(x0, ctx_.px(130.0f), grW, ctx_.px(6.0f));
        char buf[96];
        const double rate = ctx_.model.sampleRate();
        std::snprintf(buf, sizeof buf, "GAIN REDUCTION %.1f DB   \xc2\xb7   LATENCY %d SAMPLES (%.2f MS AT %.1f KHZ)",
                      static_cast<double>(gr), v.latencySamples, 1000.0 * v.latencySamples / rate, rate / 1000.0);
        caps(canvas, ctx_, buf, 0.0f, ctx_.px(212.0f), ctx_.px(12.0f), 0.55f, 8.5f);
        caps(canvas, ctx_,
             limiting ? "LIMITER ON: LOOK-AHEAD, THEN A SOFT CLIP AT THE CEILING"
                      : "LIMITER OFF: A SOFT CLIP FROM +6 DBFS",
             0.0f, ctx_.px(232.0f), ctx_.px(12.0f), 0.4f, 8.5f);
    }

  private:
    Context& ctx_;
    float drawnKey_ = -1.0f;
};

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT", [] { return std::string("Output"); });
    Page& p = *page;
    p.setRole("Set levels and blend the dry signal. Limit catches peaks before the host.");
    hba::kit::voicingColumn(p, voicing());
    p.toggle(ParamId::limit, "Limit");
    auto& levels = p.own<LevelPicture>(ctx);
    p.place(levels, kCentreX, 12.0f, kCentreW, 256.0f);
    p.valueAt(ParamId::inputGain, "INPUT", 0, 0);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 0);
    p.valueAt(ParamId::mix, "MIX", 0, 1).setRelevant(inMix(ctx));
    p.valueAt(ParamId::ceiling, "CEILING", 1, 1).setRelevant([&ctx] { return ctx.model.get(P::limit) > 0.5f; });
    p.valueAt(ParamId::glide, "GLIDE", 0, 2);
    return page;
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
    });
    Page& p = *page;
    p.toggle(field(ModField::on), "On");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");

    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (hba::kit::kLeftW - 16.0f) * 0.5f;
        const float y = p.leftBottom() + p.px(2.0f);
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };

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
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    hba::kit::addMatrix(p, 176.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(linksPage(ctx));
        addPage(bandsPage(ctx));
        addPage(curvePage(ctx));
        addPage(followPage(ctx));
        addPage(outputPage(ctx));
        for (int m = 0; m < kModCount; ++m)
            addPage(modPage(ctx, m));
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

} // namespace xd::ui
