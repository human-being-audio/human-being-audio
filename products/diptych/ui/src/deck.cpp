// SPDX-License-Identifier: AGPL-3.0-or-later
// The deck (281 px): one page per station, in the studio's grammar (choices left, the picture that is the control in
// the centre, compact values right), each drawing from the formulas the engine plays (dp/circuit.h): Filter 1 and
// Filter 2 (the model, its own response in both channels, and its six values, named for what they do on that
// model), Circuit (the routing, the link and the balance, with what comes out in magnitude or phase), Follow (the
// envelope follower) and Output (levels in and out, the limiter, latency and the voicing). Then the four Motion
// modulators, the matrix, the responses and the library.
#include "panels.h"
#include "pictures.h"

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

namespace dp::ui {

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

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// ---- Filter 1, Filter 2: the model and its own response -----------------------------------------------------------

std::unique_ptr<Page> filterPage(Context& ctx, int filter, std::shared_ptr<Pictured> pictured) {
    const auto id = [filter](FilterField field) { return filterParam(filter, field); };
    const std::string number = std::to_string(filter + 1);
    auto page = std::make_unique<Page>(ctx, "FILTER " + number,
                                       [&ctx, filter] { return std::string(modelInfo(ctx, filter).name); });
    Page& p = *page;
    p.setRole(filter == 0 ? "The first of the two: any of the studio's filters, driven, and set apart left and right."
                          : "The second: after the first, beside it, or with a channel of its own (Circuit).");
    p.chooser(id(FilterField::model), "MODEL");
    p.toggle(id(FilterField::on), "On");

    auto& g = p.display();
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    g.addHandle(filterHandle(ctx, pictured, filter));
    const auto traces = std::make_shared<std::array<Trace, 4>>();
    g.watch = [&ctx, pictured, id] {
        return ctx.model.wiredKey() + pictured->key() + ctx.model.get(id(FilterField::model)) * 3.0f;
    };
    g.onPaint = [&ctx, pictured, traces, filter](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const auto f = static_cast<std::size_t>(filter);
        const auto& info = modelInfo(ctx, filter);
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        std::string caption = upper(info.name);
        if (!now.hasResponse[f])
            caption += "  \xc2\xb7  NO CURVE: IT MOVES EVERY FREQUENCY";
        else if (info.nonlinear)
            caption += "  \xc2\xb7  SMALL SIGNAL: IT SATURATES AS IT IS DRIVEN";
        hba::kit::drawCaption(canvas, graph, caption);
        if (!now.hasResponse[f])
            return;
        const unsigned light = filterColour(filter);
        const float presence = now.on[f] ? 1.0f : 0.3f;
        const int channel = now.channelOf(filter);
        const auto c = static_cast<std::size_t>(channel);
        // The other filter, faint, for where this one sits against it.
        const auto other = static_cast<std::size_t>(1 - filter);
        if (now.hasResponse[other] && now.on[other]) {
            (*traces)[3].set(now.filter[other][static_cast<std::size_t>(now.channelOf(1 - filter))], kFloorDb,
                             kCeilingDb);
            (*traces)[3].draw(canvas, graph, Look::ghost, -1.0f, 0.7f);
        }
        if (ctx.model.sounding()) { // where it sits at rest
            (*traces)[2].set(pictured->rest().filter[f][c], kFloorDb, kCeilingDb);
            (*traces)[2].draw(canvas, graph, Look::ghost);
        }
        // Set apart by Spread: the right channel's curve behind the left's.
        const bool apart =
            sharesChannels(now.routing) &&
            std::abs(ctx.model.played(static_cast<int>(filterParam(filter, FilterField::spread)))) > 0.001f;
        if (apart) {
            (*traces)[1].set(now.filter[f][1], kFloorDb, kCeilingDb);
            (*traces)[1].draw(canvas, graph, Look::ink, -1.0f, 0.5f * presence);
        }
        (*traces)[0].setTint(light);
        (*traces)[0].set(now.filter[f][c], kFloorDb, kCeilingDb);
        (*traces)[0].draw(canvas, graph, Look::light, dbUnit(kFloorDb), presence);
        if (now.on[f] && now.singsHz[f] >= kLowHz && now.singsHz[f] <= kHighHz) {
            const float x = graph.toX(kFreqAxis.unit(now.singsHz[f]));
            vline(canvas, x, graph.plotY(), graph.plotH(), std::max(1.0f, graph.px(1.0f)),
                  hba::ui::colour::withAlpha(light, 0.5f));
            caps(canvas, ctx, "SINGS  " + upper(hzText(static_cast<double>(now.singsHz[f]))), x + graph.px(4.0f),
                 graph.plotY() + graph.px(2.0f), graph.px(10.0f), 0.9f, 8.0f, visage::Font::kLeft, 0.0f, light);
        }
        if (apart || !sharesChannels(now.routing)) {
            const float x = graph.plotX() + graph.plotW();
            if (apart)
                caps(canvas, ctx, "L", x - graph.px(30.0f), graph.px(10.0f), graph.px(10.0f), 0.95f, 8.5f,
                     visage::Font::kLeft, 0.0f, light);
            caps(canvas, ctx, apart ? "R" : channelName(now.routing, channel), x - graph.px(16.0f), graph.px(10.0f),
                 graph.px(10.0f), apart ? 0.5f : 0.9f, 8.5f);
        }
    };
    g.describe = [pictured, filter](visage::Point unit) {
        const Pictures& now = pictured->now();
        const auto f = static_cast<std::size_t>(filter);
        const auto i = static_cast<std::size_t>(std::clamp(
            static_cast<int>(std::lround(unit.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        const std::string hz = hzText(static_cast<double>(gridHz(static_cast<int>(i))));
        if (!now.hasResponse[f])
            return hz;
        char buf[32];
        std::snprintf(buf, sizeof buf, "  %+.1f dB",
                      static_cast<double>(now.filter[f][static_cast<std::size_t>(now.channelOf(filter))][i]));
        return hz + buf;
    };

    // The six values, the first three named for what they do on this model (hba::dsp::FilterInfo).
    auto& cutoff = p.valueAt(id(FilterField::cutoff), "CUTOFF", 0, 0);
    auto& res = p.valueAt(id(FilterField::res), "RESONANCE", 1, 0);
    auto& shape = p.valueAt(id(FilterField::shape), "SHAPE", 0, 1);
    p.valueAt(id(FilterField::drive), "DRIVE", 1, 1);
    auto& spread = p.valueAt(id(FilterField::spread), "SPREAD", 0, 2);
    p.valueAt(id(FilterField::level), "LEVEL", 1, 2);
    cutoff.setRelevant([&ctx, filter] { return !modelInfo(ctx, filter).cutoff.empty(); });
    res.setRelevant([&ctx, filter] { return !modelInfo(ctx, filter).res.empty(); });
    shape.setRelevant([&ctx, filter] { return !modelInfo(ctx, filter).shape.empty(); });
    // Where each filter has a channel to itself there is nothing for Spread to set apart.
    spread.setRelevant([&ctx] { return sharesChannels(static_cast<Routing>(choiceOf(ctx, ParamId::routing))); });
    p.onTick = [&ctx, filter, &cutoff, &res, &shape, last = -1]() mutable {
        const int model = choiceOf(ctx, filterParam(filter, FilterField::model));
        if (model == last)
            return false;
        last = model;
        const auto& info = modelInfo(ctx, filter);
        cutoff.setLabel(info.cutoff.empty() ? "CUTOFF" : upper(info.cutoff));
        res.setLabel(info.res.empty() ? "RESONANCE" : upper(info.res));
        shape.setLabel(info.shape.empty() ? "SHAPE" : upper(info.shape));
        return true;
    };
    return page;
}

// ---- Circuit: the wiring, the link and the balance ----------------------------------------------------------------

std::unique_ptr<Page> circuitPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "CIRCUIT", [&ctx] { return choiceText(ctx, ParamId::routing); });
    Page& p = *page;
    p.setRole("How the two are wired, which of them the sound leans on, and whether Filter 2 follows Filter 1.");
    p.tokens(ParamId::routing, "ROUTING", 11.5f, 12.0f);
    p.toggle(ParamId::link, "Link Filter 2 to Filter 1");
    const auto view = std::make_shared<int>(0); // 0 magnitude, 1 phase

    auto& g = p.display();
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    for (int f = 0; f < kFilterCount; ++f) {
        Graph::Handle h = filterHandle(ctx, pictured, f);
        // On the phase view there is no curve of its own to sit on: along the foot of the plot.
        auto onCurve = h.place;
        h.place = [onCurve, view](bool played) {
            const visage::Point at = onCurve(played);
            return *view == 0 ? at : visage::Point{at.x, 0.04f};
        };
        g.addHandle(std::move(h));
    }
    auto& show = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"Magnitude", "Phase"}; }, [view] { return *view; },
        [view](int i) { *view = i; }, 10.5f, 10.0f, 20.0f);
    p.place(show, kCentreX + kCentreW - 150.0f, 4.0f, 150.0f, 20.0f);
    const auto traces = std::make_shared<std::array<Trace, 5>>();
    g.watch = [&ctx, pictured, view] {
        return ctx.model.wiredKey() + pictured->key() + static_cast<float>(*view) * 7.0f;
    };
    g.onPaint = [&ctx, pictured, traces, view](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        const std::string channels = now.parts ? std::string("  \xc2\xb7  ") + channelName(now.routing, 0) + " AND " +
                                                     channelName(now.routing, 1)
                                               : std::string();
        if (*view == 0) {
            hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                               Axis{kFloorDb, kCeilingDb}, dbLines());
            hba::kit::drawCaption(canvas, graph, "IN TO OUT" + channels);
            for (int f = 0; f < kFilterCount; ++f) {
                const auto i = static_cast<std::size_t>(f);
                if (!now.hasResponse[i] || !now.on[i])
                    continue;
                auto& own = (*traces)[2 + i];
                own.setTint(filterColour(f));
                own.set(now.filter[i][static_cast<std::size_t>(now.channelOf(f))], kFloorDb, kCeilingDb);
                own.draw(canvas, graph, Look::light, -1.0f,
                         lerp(0.2f, 0.6f, static_cast<float>(std::clamp(now.in[i], 0.0, 1.0))));
            }
            if (ctx.model.sounding() && pictured->rest().drawable[0]) {
                (*traces)[4].set(pictured->rest().total[0], kFloorDb, kCeilingDb);
                (*traces)[4].draw(canvas, graph, Look::ghost);
            }
            if (now.parts && now.drawable[1]) {
                (*traces)[1].set(now.total[1], kFloorDb, kCeilingDb);
                (*traces)[1].draw(canvas, graph, Look::ink, -1.0f, 0.42f);
            }
            if (now.drawable[0]) {
                (*traces)[0].set(now.total[0], kFloorDb, kCeilingDb);
                (*traces)[0].draw(canvas, graph, Look::ink, dbUnit(kFloorDb));
            }
        } else {
            std::vector<hba::kit::GridLine> ys;
            for (float deg : {-180.0f, -90.0f, 0.0f, 90.0f, 180.0f}) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "%+.0f", static_cast<double>(deg));
                ys.push_back({deg, deg == 0.0f ? "0" : buf, deg == 0.0f});
            }
            hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                               Axis{-180.0f, 180.0f}, ys);
            hba::kit::drawCaption(canvas, graph, "PHASE  \xc2\xb7  IN TO OUT" + channels);
            // Wrapped phase drawn as dots so a wrap reads as a jump, not a line across the plot.
            const float dot = graph.px(1.6f);
            for (int channel = now.parts ? 1 : 0; channel >= 0; --channel) {
                const auto c = static_cast<std::size_t>(channel);
                if (!now.drawable[c])
                    continue;
                canvas.setColor(t.inkA(channel == 0 ? 0.9f : 0.4f));
                for (int i = 0; i < kCurvePoints; ++i) {
                    const float x = graph.toX(static_cast<float>(i) / static_cast<float>(kCurvePoints - 1));
                    const float y = graph.toY((now.phase[c][static_cast<std::size_t>(i)] + 180.0f) / 360.0f);
                    canvas.circle(x - dot, y - dot, 2.0f * dot);
                }
            }
        }
        if (!now.drawable[0] || !now.drawable[1])
            caps(canvas, ctx, "FREQSHIFT MOVES EVERY FREQUENCY: IT HAS NO CURVE", graph.plotX(),
                 graph.plotY() + graph.plotH() - graph.px(18.0f), graph.px(10.0f), 0.5f, 8.5f, visage::Font::kCenter,
                 graph.plotW());
    };
    g.describe = [pictured, view](visage::Point unit) {
        const Pictures& now = pictured->now();
        const auto i = static_cast<std::size_t>(std::clamp(
            static_cast<int>(std::lround(unit.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        const std::string hz = hzText(static_cast<double>(gridHz(static_cast<int>(i))));
        if (!now.drawable[0])
            return hz;
        char buf[48];
        if (*view == 0)
            std::snprintf(buf, sizeof buf, "  %+.1f dB", static_cast<double>(now.total[0][i]));
        else
            std::snprintf(buf, sizeof buf, "  %+.0f\xc2\xb0", static_cast<double>(now.phase[0][i]));
        return hz + buf;
    };
    p.valueAt(ParamId::balance, "BALANCE", 0, 0);
    p.valueAt(ParamId::mix, "MIX", 1, 0);
    p.valueAt(ParamId::f1Cutoff, "CUTOFF 1", 0, 1);
    p.valueAt(ParamId::f2Cutoff, "CUTOFF 2", 1, 1);
    p.valueAt(ParamId::f1Res, "RESONANCE 1", 0, 2);
    p.valueAt(ParamId::f2Res, "RESONANCE 2", 1, 2);
    p.valueAt(ParamId::motion, "MOTION", 0, 3);
    return page;
}

// ---- Follow: the envelope follower --------------------------------------------------------------------------------

std::unique_ptr<Page> followPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FOLLOWER", [&ctx] { return choiceText(ctx, ParamId::envSource); });
    Page& p = *page;
    p.setRole("How loud what comes in is (or the sidechain), as the Env source: route it to anything that moves.");
    p.tokens(ParamId::envSource, "LISTENS TO", 11.5f, 12.0f);

    // The follower's last second and a half, and its rise and fall drawn at the times set (each 90% of the way).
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
    const auto traces = std::make_shared<std::array<Trace, 2>>();
    g.watch = [&ctx] { return ctx.model.wiredKey(); };
    g.onPaint = [&ctx, traces, time, level](visage::Canvas& canvas, Graph& graph) {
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
        (*traces)[0].set(curve, level.min, level.max);
        (*traces)[0].draw(canvas, graph, Look::light, 0.0f);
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

// ---- Output: levels, the limiter, latency and the voicing ---------------------------------------------------------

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
    p.setRole("What goes in and comes out, the dry and wet mix, the limiter, and the voicing MIDI plays with.");
    hba::kit::voicingColumn(p, voicing());
    p.toggle(ParamId::limit, "Limit");
    auto& levels = p.own<LevelPicture>(ctx);
    p.place(levels, kCentreX, 12.0f, kCentreW, 256.0f);
    p.valueAt(ParamId::inputGain, "INPUT", 0, 0);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 0);
    p.valueAt(ParamId::mix, "MIX", 0, 1);
    p.valueAt(ParamId::ceiling, "CEILING", 1, 1);
    p.valueAt(ParamId::glide, "GLIDE", 0, 2);
    return page;
}

// ---- Motion -------------------------------------------------------------------------------------------------------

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
        auto pictured = std::make_shared<Pictured>(ctx);
        pages_.push_back(filterPage(ctx, 0, pictured));
        pages_.push_back(filterPage(ctx, 1, pictured));
        pages_.push_back(circuitPage(ctx, pictured));
        pages_.push_back(followPage(ctx));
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
    std::size_t wanted() const {
        switch (context_.focus) {
        case Focus::motion:
            return static_cast<std::size_t>(kStationCount + std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pages_.size() - 1;
        default:
            return static_cast<std::size_t>(context_.focus);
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

} // namespace dp::ui
