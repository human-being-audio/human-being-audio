// SPDX-License-Identifier: AGPL-3.0-or-later
// The deck (281 px): one page per station, in the studio's grammar (choices left, the picture that is the control in
// the centre, compact values right), each drawing from the formulas the engine plays (pf/response.h): Morph (the
// cube's eight corners, each a picture you can jump to), Filter (the sections one by one and together, magnitude or
// phase), Drive (the shaper's transfer), Sub (the split and Fit), Follow (the envelope follower), Imprint (the
// Imprint Cube's four corners) and Output (levels in and out, the limiter, latency and the voicing). Then the four
// Motion modulators, the matrix, the responses and the library.
#include "panels.h"
#include "pictures.h"

#include <hba/kit/field.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace pf::ui {

using hba::kit::Hotspot;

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

float dbUnit(float db, float lo, float hi) { return (std::clamp(db, lo, hi) - lo) / (hi - lo); }

// The responses the deck's pictures draw, at rest and as played, worked out again only when what they show moves.
class SharedResponses {
  public:
    explicit SharedResponses(Context& ctx) : ctx_(ctx) {}
    // As played while the engine sounds, else at rest.
    const Responses& now() { return ctx_.model.sounding() ? get(ctx_.model.playedParams(), now_) : rest(); }
    // At rest: where a handle's ring sits.
    const Responses& rest() { return get(ctx_.model.restParams(), rest_); }

  private:
    struct Cached {
        Responses r{};
        float key = 0.0f;
        bool valid = false;
    };
    const Responses& get(const Params& p, Cached& c) {
        const auto imp = ctx_.model.imprint();
        const float key = responsesKey(p, imp, ctx_.model.sampleRate(), ctx_.model.oversampling());
        if (key != c.key || !c.valid) {
            c.r = computeResponses(p, imp, ctx_.model.sampleRate(), ctx_.model.oversampling());
            c.key = key;
            c.valid = true;
        }
        return c.r;
    }

    Context& ctx_;
    Cached now_{}, rest_{};
};

// ---- Morph: the cube's eight corners --------------------------------------------------------------------------------

// The cube's corners as tiles, the front face (Z 0) on the left and the back (Z 1) on the right, each with the
// response that corner alone plays at the current Freq, Res and Transform, lit by how much of it plays now. Click one
// and the morph goes there (one undo step).
class CornerGallery final : public visage::Frame, public Live {
  public:
    explicit CornerGallery(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        // Each tile reachable from the keyboard and named for a screen reader: Return goes to that corner.
        for (int c = 0; c < kNumCorners; ++c)
            spots_.push_back(&spot(std::make_unique<Hotspot>(
                ctx_,
                [this, c] {
                    const Params played = ctx_.model.playedParams();
                    const auto w =
                        cornerWeights(played[ParamId::morphX], played[ParamId::morphY], played[ParamId::morphZ]);
                    return "Morph to " + cornerLabel(c) + ", " +
                           std::to_string(std::lround(w[static_cast<std::size_t>(c)] * 100.0f)) + "% now";
                },
                [this, c] { goTo(c); })));
        for (auto* s : spots_)
            s->setRow(&spots_);
    }
    ~CornerGallery() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void resized() override {
        for (int c = 0; c < kNumCorners; ++c) {
            const auto b = tile(c);
            spots_[static_cast<std::size_t>(c)]->setBounds(b.x, b.y, b.w, b.h);
        }
    }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = key();
        if (k != syncedKey_) {
            syncedKey_ = k;
            for (auto* s : spots_)
                s->sync();
        }
        if (k != drawnKey_ || ctx_.model.sounding())
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = key();
        const auto& t = ctx_.theme;
        const Params played = ctx_.model.playedParams();
        const auto w = cornerWeights(played[ParamId::morphX], played[ParamId::morphY], played[ParamId::morphZ]);
        const int cube = choiceOf(ctx_, ParamId::cube);
        const auto imp = ctx_.model.imprint();
        refreshCurves(played, imp);
        for (int face = 0; face < 2; ++face)
            caps(canvas, ctx_, face == 0 ? "FRONT  \xc2\xb7  Z 0" : "BACK  \xc2\xb7  Z 1", tileX(face, 0),
                 ctx_.px(2.0f), ctx_.px(12.0f), 0.45f, 8.5f);
        for (int c = 0; c < kNumCorners; ++c) {
            const auto [x, y, tw, th] = tile(c);
            const float weight = w[static_cast<std::size_t>(c)];
            const bool hovered = c == hover_;
            canvas.setColor(t.inkA(0.03f + 0.04f * (hovered ? 1.0f : 0.0f)));
            canvas.roundedRectangle(x, y, tw, th, ctx_.px(4.0f));
            canvas.setColor(t.accentA(0.06f + 0.55f * weight));
            canvas.roundedRectangleBorder(x, y, tw, th, ctx_.px(4.0f), std::max(1.0f, ctx_.px(1.0f + weight)));
            auto& d = data_[static_cast<std::size_t>(c)];
            canvas.setColor(t.accentA(0.35f + 0.6f * std::sqrt(weight)));
            canvas.graphLine(d, x + ctx_.px(6.0f), y + ctx_.px(20.0f), tw - ctx_.px(12.0f), th - ctx_.px(26.0f),
                             std::max(1.0f, ctx_.px(1.2f)));
            text(canvas, ctx_, cornerLabel(c, cube, imp), x + ctx_.px(7.0f), y + ctx_.px(4.0f), tw - ctx_.px(40.0f),
                 ctx_.px(14.0f), 9.8f, 0.5f + 0.48f * std::sqrt(weight), Weight::medium);
            char pc[8];
            std::snprintf(pc, sizeof pc, "%d%%", static_cast<int>(std::lround(weight * 100.0f)));
            tabular(canvas, ctx_, pc, x + tw - ctx_.px(40.0f), y + ctx_.px(4.0f), ctx_.px(14.0f), 9.5f,
                    0.3f + 0.6f * weight, Weight::regular, visage::Font::kRight, ctx_.px(34.0f));
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int c = cornerAt(e.position.x, e.position.y);
        if (c != hover_) {
            hover_ = c;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const int c = cornerAt(e.position.x, e.position.y);
        if (c >= 0)
            goTo(c);
    }

  private:
    // To the corner, through the routes, as one undo step.
    void goTo(int c) {
        auto& m = ctx_.model;
        const std::array<std::pair<ParamId, float>, 3> to{{{ParamId::morphX, static_cast<float>(c & 1)},
                                                           {ParamId::morphY, static_cast<float>((c >> 1) & 1)},
                                                           {ParamId::morphZ, static_cast<float>((c >> 2) & 1)}}};
        for (const auto& [id, v] : to)
            ctx_.settle(id);
        m.beginPair(ParamId::morphX, ParamId::morphY);
        m.beginJoined(ParamId::morphZ);
        for (const auto& [id, v] : to)
            m.set(id, m.throughRoutes(id, static_cast<double>(v)));
        m.end(ParamId::morphZ);
        m.endPair(ParamId::morphX, ParamId::morphY);
    }

    std::string cornerLabel(int c, int cube, const ImprintData& imp) const {
        if (cube == kNumCubes - 1 && c < kNumImprintSlots && imp.slotEnabled(c))
            return ctx_.model.imprintSlotLabel(c);
        return std::string(cubeAt(cube).cornerNames[static_cast<std::size_t>(c)]);
    }
    std::string cornerLabel(int c) const { return cornerLabel(c, choiceOf(ctx_, ParamId::cube), ctx_.model.imprint()); }

    struct Box {
        float x, y, w, h;
    };
    float tileX(int face, int col) const {
        const float faceW = (width() - ctx_.px(24.0f)) * 0.5f;
        return static_cast<float>(face) * (faceW + ctx_.px(24.0f)) +
               static_cast<float>(col) * (faceW * 0.5f + ctx_.px(4.0f));
    }
    Box tile(int c) const {
        const int face = (c >> 2) & 1, col = c & 1, row = (c >> 1) & 1;
        const float faceW = (width() - ctx_.px(24.0f)) * 0.5f;
        const float tw = faceW * 0.5f - ctx_.px(4.0f);
        const float top = ctx_.px(18.0f);
        const float th = (height() - top - ctx_.px(8.0f)) * 0.5f;
        return {tileX(face, col), top + static_cast<float>(row) * (th + ctx_.px(8.0f)), tw, th};
    }
    int cornerAt(float x, float y) const {
        for (int c = 0; c < kNumCorners; ++c) {
            const auto b = tile(c);
            if (x >= b.x && x <= b.x + b.w && y >= b.y && y <= b.y + b.h)
                return c;
        }
        return -1;
    }
    float key() const {
        Key k;
        const Params p = ctx_.model.playedParams();
        for (const auto id : {ParamId::morphX, ParamId::morphY, ParamId::morphZ, ParamId::freq, ParamId::res,
                              ParamId::transform, ParamId::cube, ParamId::topology, ParamId::stages})
            k(static_cast<double>(p[id]));
        k(static_cast<double>(hover_))(static_cast<double>(ctx_.model.imprintKey() % 1000003ull));
        return k.asFloat();
    }
    void refreshCurves(const Params& played, const ImprintData& imp) {
        Key k;
        for (const auto id :
             {ParamId::freq, ParamId::res, ParamId::transform, ParamId::cube, ParamId::topology, ParamId::stages})
            k(static_cast<double>(played[id]));
        (void)imp;
        k(static_cast<double>(ctx_.model.imprintKey() % 1000003ull));
        k(ctx_.model.sampleRate());
        if (k.value() == curvesKey_)
            return;
        curvesKey_ = k.value();
        const int stages = kStageCounts[static_cast<std::size_t>(played.choice(ParamId::stages))];
        response::LatticeSetting setting;
        setting.topology = static_cast<Topology>(played.choice(ParamId::topology));
        setting.stages = stages;
        const double osRate = ctx_.model.sampleRate() * static_cast<double>(ctx_.model.oversampling());
        constexpr int kPoints = 72;
        for (int c = 0; c < kNumCorners; ++c) {
            const auto lat = resolveLattice(played.choice(ParamId::cube), static_cast<float>(c & 1),
                                            static_cast<float>((c >> 1) & 1), static_cast<float>((c >> 2) & 1),
                                            played[ParamId::freq], played[ParamId::res], played[ParamId::transform],
                                            0.0f, &imp, stages, static_cast<int>(setting.topology));
            auto& d = data_[static_cast<std::size_t>(c)];
            d.setNumPoints(kPoints);
            for (int i = 0; i < kPoints; ++i) {
                const double hz = 30.0 * std::pow(18000.0 / 30.0, static_cast<double>(i) / (kPoints - 1));
                const double db =
                    20.0 * std::log10(std::max(std::abs(response::latticeResponse(lat, setting, hz, osRate)), 1e-6));
                d[i] = 1.0f - dbUnit(static_cast<float>(db), -30.0f, 30.0f);
            }
        }
    }

    Context& ctx_;
    std::array<visage::GraphData, kNumCorners> data_{};
    std::uint64_t curvesKey_ = 0;
    int hover_ = -1;
    float drawnKey_ = -1.0f, syncedKey_ = -1.0f;
    std::vector<std::unique_ptr<Hotspot>> owned_;
    std::vector<Hotspot*> spots_;
    Hotspot& spot(std::unique_ptr<Hotspot> h) {
        addChild(h.get());
        owned_.push_back(std::move(h));
        return *owned_.back();
    }
};

std::unique_ptr<Page> morphPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MORPH", [&ctx] { return choiceText(ctx, ParamId::cube); });
    Page& p = *page;
    p.setRole("Fourteen poles and zeros morphed between a cube's eight corners: X, Y and Z are where you stand in it.");
    p.chooser(ParamId::cube, "CUBE");
    p.leftValue(ParamId::motion, "MOTION");
    auto& gallery = p.own<CornerGallery>(ctx);
    p.place(gallery, kCentreX, 10.0f, kCentreW, 262.0f);
    p.valueAt(ParamId::morphX, "MORPH X", 0, 0);
    p.valueAt(ParamId::morphY, "MORPH Y", 1, 0);
    p.valueAt(ParamId::morphZ, "MORPH Z", 0, 1);
    p.valueAt(ParamId::freq, "FREQ", 1, 1);
    p.valueAt(ParamId::res, "RESONANCE", 0, 2);
    p.valueAt(ParamId::transform, "TRANSFORM", 1, 2);
    p.valueAt(ParamId::spread, "SPREAD", 0, 3);
    p.valueAt(ParamId::mix, "MIX", 1, 3);
    return page;
}

// ---- Filter: the sections, one by one and together ---------------------------------------------------------------

std::unique_ptr<Page> filterPage(Context& ctx, std::shared_ptr<SharedResponses> shared) {
    auto page = std::make_unique<Page>(ctx, "FILTER", [&ctx] { return choiceText(ctx, ParamId::topology); });
    Page& p = *page;
    p.setRole("Seven pole-zero sections in a row, in two branches, or side by side: how the fourteen poles add up.");
    p.tokens(ParamId::topology, "TOPOLOGY", 11.5f, 12.0f);
    p.tokens(ParamId::stages, "POLES", 11.5f, 12.0f);
    p.tokens(ParamId::stereoMode, "ROUTING", 11.5f, 12.0f);
    const auto view = std::make_shared<int>(0); // 0 magnitude, 1 phase

    auto& g = p.display();
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    // On the response's highest point: across moves Freq, up and down Resonance, by how far the hand goes.
    Graph::Handle h = hba::kit::handle(ctx.model, "Freq \xc2\xb7 Res", ParamId::freq, ParamId::res);
    h.follow = false;
    h.place = [shared, view](bool played) {
        const auto& r = played ? shared->now() : shared->rest();
        const float x = kFreqAxis.unit(r.peakHz);
        if (*view == 0)
            return visage::Point{x, dbUnit(r.peakDb, kFloorDb, kCeilingDb)};
        // On the phase view it rides the phase curve, at the peak's frequency.
        const auto i = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        return visage::Point{x, (r.phaseLeft[i] + 180.0f) / 360.0f};
    };
    g.addHandle(std::move(h));
    auto& show = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"Magnitude", "Phase"}; }, [view] { return *view; },
        [view](int i) { *view = i; }, 10.5f, 10.0f, 20.0f);
    p.place(show, kCentreX + kCentreW - 150.0f, 4.0f, 150.0f, 20.0f);
    const auto traces = std::make_shared<std::array<Trace, kNumStages + 2>>();
    g.watch = [&ctx, view] {
        return ctx.model.wiredKey() + static_cast<float>(*view) * 7.0f +
               static_cast<float>(choiceOf(ctx, ParamId::topology) * 3 + choiceOf(ctx, ParamId::stages));
    };
    g.onPaint = [&ctx, shared, traces, view](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& r = shared->now();
        if (*view == 0) {
            std::vector<hba::kit::GridLine> ys;
            for (float db : {-36.0f, -24.0f, -12.0f, 0.0f, 12.0f, 24.0f}) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "%+.0f", static_cast<double>(db));
                ys.push_back({db, db == 0.0f ? "0" : buf, db == 0.0f});
            }
            hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                               Axis{kFloorDb, kCeilingDb}, ys);
            hba::kit::drawCaption(canvas, graph, "SECTIONS  \xc2\xb7  " + choiceText(ctx, ParamId::stages));
            for (int s = 0; s < r.stages; ++s) {
                auto& tr = (*traces)[static_cast<std::size_t>(s)];
                tr.set(r.sections[static_cast<std::size_t>(s)], kFloorDb, kCeilingDb);
                tr.draw(canvas, graph, Look::ghost, -1.0f, 0.55f + 0.06f * static_cast<float>(s));
            }
            auto& total = (*traces)[kNumStages];
            total.set(r.latticeLeft, kFloorDb, kCeilingDb);
            total.draw(canvas, graph, Look::light, dbUnit(kFloorDb, kFloorDb, kCeilingDb));
        } else {
            std::vector<hba::kit::GridLine> ys;
            for (float deg : {-180.0f, -90.0f, 0.0f, 90.0f, 180.0f}) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "%+.0f", static_cast<double>(deg));
                ys.push_back({deg, deg == 0.0f ? "0" : buf, deg == 0.0f});
            }
            hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                               Axis{-180.0f, 180.0f}, ys);
            hba::kit::drawCaption(canvas, graph, "PHASE  \xc2\xb7  FILTERBANK  \xc2\xb7  LEFT");
            // Wrapped phase drawn as dots so a wrap reads as a jump, not a line across the plot.
            const float dot = graph.px(1.6f);
            canvas.setColor(t.accentA(0.9f));
            for (int i = 0; i < kCurvePoints; ++i) {
                const float x = graph.toX(static_cast<float>(i) / static_cast<float>(kCurvePoints - 1));
                const float y = graph.toY((r.phaseLeft[static_cast<std::size_t>(i)] + 180.0f) / 360.0f);
                canvas.circle(x - dot, y - dot, 2.0f * dot);
            }
        }
    };
    g.describe = [&ctx, shared, view](visage::Point unit) {
        const auto& r = shared->now();
        const auto i = static_cast<std::size_t>(std::clamp(
            static_cast<int>(std::lround(unit.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        char buf[48];
        if (*view == 0)
            std::snprintf(buf, sizeof buf, "  %+.1f dB", static_cast<double>(r.latticeLeft[i]));
        else
            std::snprintf(buf, sizeof buf, "  %+.0f\xc2\xb0", static_cast<double>(r.phaseLeft[i]));
        (void)ctx;
        return hzText(static_cast<double>(gridHz(static_cast<int>(i)))) + buf;
    };
    p.valueAt(ParamId::freq, "FREQ", 0, 0);
    p.valueAt(ParamId::res, "RESONANCE", 1, 0);
    p.valueAt(ParamId::transform, "TRANSFORM", 0, 1);
    p.valueAt(ParamId::spread, "SPREAD", 1, 1);
    return page;
}

// ---- Drive: the shaper's transfer ---------------------------------------------------------------------------------

std::unique_ptr<Page> drivePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "DRIVE", [&ctx] { return choiceText(ctx, ParamId::foldType); });
    Page& p = *page;
    p.setRole("A shaper before, between or after the sections, driving the resonances from inside them.");
    p.chooser(ParamId::foldType, "SHAPER");
    p.tokens(ParamId::drivePos, "DRIVE AT", 11.5f, 12.0f);
    p.tokens(ParamId::fmSource, "FM FROM", 11.5f, 12.0f);

    auto& g = p.display();
    g.setInsets(30.0f, 24.0f, 10.0f, 20.0f);
    const Axis in{-1.5f, 1.5f}, out{-1.5f, 1.5f};
    // On the curve where a full-scale input lands: up and down Drive, across Asym, by how far the hand goes.
    Graph::Handle h = hba::kit::handle(ctx.model, "Drive \xc2\xb7 Asym", ParamId::asym, ParamId::drive);
    h.follow = false;
    h.place = [&ctx, in, out](bool played) {
        const Params p = played ? ctx.model.playedParams() : ctx.model.restParams();
        const auto topology = static_cast<Topology>(p.choice(ParamId::topology));
        const auto pos = static_cast<DrivePos>(p.choice(ParamId::drivePos));
        const double y =
            response::driveTransfer(static_cast<FoldType>(p.choice(ParamId::foldType)),
                                    response::shaperDrive(p[ParamId::drive], topology, pos), p[ParamId::asym], 1.0);
        return visage::Point{in.unit(1.0f), out.unit(static_cast<float>(y))};
    };
    g.addHandle(std::move(h));
    const auto traces = std::make_shared<std::array<Trace, 3>>();
    g.watch = [&ctx] {
        return ctx.model.wiredKey() + static_cast<float>(choiceOf(ctx, ParamId::foldType)) * 5.0f +
               static_cast<float>(choiceOf(ctx, ParamId::drivePos) * 3 + choiceOf(ctx, ParamId::topology));
    };
    g.onPaint = [&ctx, traces, in, out](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const std::vector<hba::kit::GridLine> lines{{-1.0f, "-1", false}, {0.0f, "0", true}, {1.0f, "1", false}};
        hba::kit::drawGrid(canvas, graph, in, lines, out, lines);
        const Params played = ctx.model.playedParams();
        const auto topology = static_cast<Topology>(played.choice(ParamId::topology));
        const auto pos = static_cast<DrivePos>(played.choice(ParamId::drivePos));
        const auto fold = static_cast<FoldType>(played.choice(ParamId::foldType));
        const double each = response::shaperDrive(played[ParamId::drive], topology, pos);
        const int series = response::shapersInSeries(topology, pos);
        char cap[64];
        std::snprintf(cap, sizeof cap, "TRANSFER  \xc2\xb7  %sDRIVE %d%%", series == 2 ? "TWO IN SERIES, EACH " : "",
                      static_cast<int>(std::lround(each * 100.0)));
        hba::kit::drawCaption(canvas, graph, cap);
        // The line a straight wire draws, and how loud the input is now.
        const float line = std::max(1.0f, graph.px(1.0f));
        canvas.setColor(t.inkA(0.12f));
        canvas.segment(graph.toX(0.0f), graph.toY(0.0f), graph.toX(1.0f), graph.toY(1.0f), line, true);
        const auto& v = ctx.model.visuals();
        if (ctx.model.sounding()) {
            const float peak = std::clamp(std::max(v.engine.inPeakL, v.engine.inPeakR), 0.0f, 1.5f);
            canvas.setColor(t.accentA(0.06f));
            canvas.rectangle(graph.toX(in.unit(-peak)), graph.plotY(),
                             graph.toX(in.unit(peak)) - graph.toX(in.unit(-peak)), graph.plotH());
        }
        std::array<float, 160> y{}, rest{};
        const Params home = ctx.model.restParams();
        const double homeEach = response::shaperDrive(home[ParamId::drive], topology, pos);
        for (std::size_t i = 0; i < y.size(); ++i) {
            const double x = static_cast<double>(in.value(static_cast<float>(i) / static_cast<float>(y.size() - 1)));
            y[i] = static_cast<float>(response::driveTransfer(fold, each, played[ParamId::asym], x));
            rest[i] = static_cast<float>(response::driveTransfer(fold, homeEach, home[ParamId::asym], x));
        }
        if (ctx.model.sounding()) {
            (*traces)[1].set(rest, out.min, out.max);
            (*traces)[1].draw(canvas, graph, Look::ghost);
        }
        (*traces)[0].set(y, out.min, out.max);
        (*traces)[0].draw(canvas, graph, Look::light);
    };
    g.describe = [&ctx, in](visage::Point unit) {
        const Params played = ctx.model.playedParams();
        const auto topology = static_cast<Topology>(played.choice(ParamId::topology));
        const auto pos = static_cast<DrivePos>(played.choice(ParamId::drivePos));
        const double x = static_cast<double>(in.value(unit.x));
        const double y = response::driveTransfer(static_cast<FoldType>(played.choice(ParamId::foldType)),
                                                 response::shaperDrive(played[ParamId::drive], topology, pos),
                                                 played[ParamId::asym], x);
        char buf[48];
        std::snprintf(buf, sizeof buf, "in %+.2f  out %+.2f", x, y);
        return std::string(buf);
    };
    p.valueAt(ParamId::drive, "DRIVE", 0, 0);
    p.valueAt(ParamId::asym, "ASYM", 1, 0);
    p.valueAt(ParamId::fmAmount, "FM", 0, 1);
    return page;
}

// ---- Sub: the split and Fit ---------------------------------------------------------------------------------------

std::unique_ptr<Page> subPage(Context& ctx) {
    auto page = std::make_unique<Page>(
        ctx, "SUB LOCK", [&ctx] { return flagOf(ctx, ParamId::subLock) ? std::string("Locked") : std::string("Off"); });
    Page& p = *page;
    p.setRole(
        "Below the split the low end stays mono and out of the filterbank; Fit turns its phase against the body.");
    p.toggle(ParamId::subLock, "Sub lock");

    const Axis hz{20.0f, 1000.0f, true}, db{-48.0f, 6.0f};
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 168.0f);
    g.setInsets(30.0f, 24.0f, 10.0f, 18.0f);
    Graph::Handle split = hba::kit::handleX(ctx.model, "Sub split", ParamId::subSplit);
    throughRoutesX(
        ctx, split, ParamId::subSplit, [hz](float v) { return hz.unit(v); },
        [hz](float u) { return std::clamp(hz.value(u), 40.0f, 250.0f); }, db.unit(-6.02f));
    g.addHandle(std::move(split));
    const auto traces = std::make_shared<std::array<Trace, 2>>();
    g.watch = [&ctx] { return ctx.model.wiredKey() + (flagOf(ctx, ParamId::subLock) ? 0.5f : 0.0f); };
    g.onPaint = [&ctx, traces, hz, db](visage::Canvas& canvas, Graph& graph) {
        const std::vector<hba::kit::GridLine> ys{{-48.0f, "-48", false}, {-24.0f, "-24", false}, {0.0f, "0", true}};
        hba::kit::drawGrid(canvas, graph, hz, hba::kit::frequencyLines(20.0f, 1000.0f), db, ys);
        const bool lock = flagOf(ctx, ParamId::subLock);
        hba::kit::drawCaption(canvas, graph, lock ? "LR4 SPLIT  \xc2\xb7  SUB MONO BELOW" : "SUB LOCK OFF");
        const double split = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::subSplit)));
        std::array<float, 120> lo{}, hi{};
        for (std::size_t i = 0; i < lo.size(); ++i) {
            const double f = static_cast<double>(hz.value(static_cast<float>(i) / static_cast<float>(lo.size() - 1)));
            lo[i] = static_cast<float>(
                20.0 * std::log10(std::max(1e-6, std::abs(response::lr4Low(f, split, ctx.model.sampleRate())))));
            hi[i] = static_cast<float>(
                20.0 * std::log10(std::max(1e-6, std::abs(response::lr4High(f, split, ctx.model.sampleRate())))));
        }
        (*traces)[1].set(hi, db.min, db.max);
        (*traces)[1].draw(canvas, graph, Look::ink, -1.0f, lock ? 0.8f : 0.3f);
        (*traces)[0].set(lo, db.min, db.max);
        (*traces)[0].draw(canvas, graph, Look::light, 0.0f, lock ? 1.0f : 0.3f);
    };
    g.describe = [&ctx, hz](visage::Point unit) {
        const double f = static_cast<double>(hz.value(unit.x));
        const double split = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::subSplit)));
        char buf[64];
        std::snprintf(buf, sizeof buf, "  sub %.1f dB  body %.1f dB",
                      20.0 * std::log10(std::max(1e-6, std::abs(response::lr4Low(f, split, ctx.model.sampleRate())))),
                      20.0 * std::log10(std::max(1e-6, std::abs(response::lr4High(f, split, ctx.model.sampleRate())))));
        return hzText(f) + buf;
    };

    // Fit: the sub's cycle against the body's, the sub turned by Fit (it leads by Fit, to 0.15 degrees, 20..400 Hz).
    auto& fit = p.own<Graph>(ctx);
    p.place(fit, kCentreX, 192.0f, kCentreW, 80.0f);
    fit.animate = [&ctx] { return ctx.model.sounding(); };
    fit.setInsets(30.0f, 20.0f, 10.0f, 8.0f);
    // On the sub's first crest: drag it along the body's cycle and Fit follows (two cycles across the plot).
    Graph::Handle turn = hba::kit::handleX(ctx.model, "Fit", ParamId::fit);
    turn.place = [&ctx](bool played) {
        const float deg =
            played ? ctx.model.played(static_cast<int>(ParamId::fit)) : ctx.model.restParams()[ParamId::fit];
        const float crest = std::fmod(std::fmod(90.0f - deg, 360.0f) + 360.0f, 360.0f);
        return visage::Point{crest / 720.0f, 0.5f + 0.5f / 1.25f};
    };
    turn.pick = [&ctx](visage::Point unit) {
        const double deg = std::fmod(std::fmod(90.0 - static_cast<double>(unit.x) * 720.0, 360.0) + 360.0, 360.0);
        ctx.model.set(ParamId::fit, ctx.model.throughRoutes(ParamId::fit, deg));
    };
    fit.addHandle(std::move(turn));
    const auto waves = std::make_shared<std::array<Trace, 2>>();
    fit.onPaint = [&ctx, waves](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const float deg = ctx.model.played(static_cast<int>(ParamId::fit));
        char cap[48];
        std::snprintf(cap, sizeof cap, "FIT  \xc2\xb7  SUB LEADS BY %.0f\xc2\xb0", static_cast<double>(deg));
        hba::kit::drawCaption(canvas, graph, cap);
        hline(canvas, graph.plotX(), graph.toY(0.5f), graph.plotW(), std::max(1.0f, graph.px(0.8f)), t.inkA(0.08f));
        std::array<float, 120> body{}, sub{};
        for (std::size_t i = 0; i < body.size(); ++i) {
            const double ph =
                2.0 * std::numbers::pi * 2.0 * static_cast<double>(i) / static_cast<double>(body.size() - 1);
            body[i] = static_cast<float>(std::sin(ph));
            sub[i] = static_cast<float>(std::sin(ph + static_cast<double>(deg) * std::numbers::pi / 180.0));
        }
        (*waves)[0].set(body, -1.25f, 1.25f);
        (*waves)[0].draw(canvas, graph, Look::ghost);
        (*waves)[1].set(sub, -1.25f, 1.25f);
        (*waves)[1].draw(canvas, graph, Look::light);
    };
    p.valueAt(ParamId::subSplit, "SUB SPLIT", 0, 0);
    p.valueAt(ParamId::fit, "FIT", 1, 0);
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
    p.valueAt(ParamId::motion, "MOTION", 1, 1);
    return page;
}

// ---- Imprint: the Imprint Cube's four front corners ---------------------------------------------------------------

constexpr float kImprintX = kCentreX, kImprintW = 1220.0f - kCentreX, kImprintTop = 14.0f, kImprintH = 252.0f;

class ImprintSlots final : public visage::Frame, public Live {
  public:
    explicit ImprintSlots(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        // Every button reachable from the keyboard and named for a screen reader.
        static constexpr std::array<const char*, kNumImprintSlots> kCorner{"A", "B", "C", "D"};
        for (int s = 0; s < kNumImprintSlots; ++s)
            for (int k = 0; k < 3; ++k)
                spots_.push_back(&spot(std::make_unique<Hotspot>(
                    ctx_,
                    [this, s, k] {
                        const std::string corner =
                            std::string("Imprint corner ") + kCorner[static_cast<std::size_t>(s)];
                        const bool on = ctx_.model.imprint().slotEnabled(s);
                        const std::string now = on ? ", holds " + ctx_.model.imprintSlotLabel(s) : ", empty";
                        if (k == 0)
                            return corner + ": load audio" + now;
                        if (k == 1)
                            return corner + ": capture what came in" + now;
                        return corner + (on ? ": clear" + now : std::string(": clear, nothing to clear"));
                    },
                    [this, s, k] { press(s, k); })));
        for (auto* spot : spots_)
            spot->setRow(&spots_);
    }
    ~ImprintSlots() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void resized() override {
        for (int s = 0; s < kNumImprintSlots; ++s)
            for (int k = 0; k < 3; ++k) {
                const auto b = button(s, k);
                spots_[static_cast<std::size_t>(s * 3 + k)]->setBounds(b.x, b.y, b.w, b.h);
            }
    }

    static int slotAtLocal(float w, float x) {
        const float tw = w / 4.0f;
        const int s = static_cast<int>(std::floor(x / tw));
        return s >= 0 && s < kNumImprintSlots ? s : -1;
    }

    void tick() override {
        if (!isDrawing())
            return;
        Key k;
        k(static_cast<double>(ctx_.model.imprintKey() % 1000003ull));
        k(static_cast<double>(hover_))(static_cast<double>(hoverButton_))(ctx_.model.sampleRate());
        k(static_cast<double>(choiceOf(ctx_, ParamId::cube)));
        if (k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            for (auto* spot : spots_)
                spot->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto imp = ctx_.model.imprint();
        const bool cubeOn = choiceOf(ctx_, ParamId::cube) == kNumCubes - 1;
        static constexpr std::array<const char*, kNumImprintSlots> kNames{
            "A  \xc2\xb7  TOP LEFT", "B  \xc2\xb7  TOP RIGHT", "C  \xc2\xb7  BOTTOM LEFT", "D  \xc2\xb7  BOTTOM RIGHT"};
        const double osRate = ctx_.model.sampleRate() * static_cast<double>(ctx_.model.oversampling());
        for (int s = 0; s < kNumImprintSlots; ++s) {
            const auto b = tile(s);
            const bool on = imp.slotEnabled(s);
            canvas.setColor(t.inkA(s == hover_ ? 0.06f : 0.03f));
            canvas.roundedRectangle(b.x, b.y, b.w, b.h, ctx_.px(5.0f));
            canvas.setColor(on ? t.accentA(cubeOn ? 0.5f : 0.25f) : t.inkA(0.10f));
            canvas.roundedRectangleBorder(b.x, b.y, b.w, b.h, ctx_.px(5.0f), 1.0f);
            caps(canvas, ctx_, kNames[static_cast<std::size_t>(s)], b.x + ctx_.px(10.0f), b.y + ctx_.px(10.0f),
                 ctx_.px(12.0f), 0.5f, 8.5f);
            text(canvas, ctx_, on ? ctx_.model.imprintSlotLabel(s) : std::string("Drop a WAV here"),
                 b.x + ctx_.px(10.0f), b.y + ctx_.px(26.0f), b.w - ctx_.px(20.0f), ctx_.px(18.0f), 13.0f,
                 on ? 0.95f : 0.4f, Weight::medium);
            // The imprinted corner's own response (its seven sections at Freq 0, Res as imprinted).
            const float gx = b.x + ctx_.px(10.0f), gy = b.y + ctx_.px(52.0f), gw = b.w - ctx_.px(20.0f),
                        gh = b.h - ctx_.px(100.0f);
            canvas.setColor(t.inkA(0.06f));
            canvas.rectangle(gx, gy + gh * 0.5f, gw, 1.0f);
            if (on) {
                constexpr int kPoints = 80;
                auto& d = data_[static_cast<std::size_t>(s)];
                d.setNumPoints(kPoints);
                pf::ResolvedLattice lat;
                lat.stages = imp.slotCorner(s).stages;
                lat.makeupLinear =
                    static_cast<float>(hba::dsp::dbToGain(static_cast<double>(imp.slotCorner(s).makeupDb)));
                for (int i = 0; i < kPoints; ++i) {
                    const double hz = 30.0 * std::pow(18000.0 / 30.0, static_cast<double>(i) / (kPoints - 1));
                    const double db =
                        20.0 * std::log10(std::max(std::abs(response::latticeResponse(lat, {}, hz, osRate)), 1e-6));
                    d[i] = 1.0f - dbUnit(static_cast<float>(db), -40.0f, 40.0f);
                }
                canvas.setColor(t.accentA(cubeOn ? 0.95f : 0.5f));
                canvas.graphLine(d, gx, gy, gw, gh, std::max(1.0f, ctx_.px(1.3f)));
            }
            // Load, Capture, Clear.
            for (int k = 0; k < 3; ++k) {
                const auto bb = button(s, k);
                const bool enabled = k < 2 || on;
                const bool hot = s == hover_ && k == hoverButton_ && enabled;
                canvas.setColor(t.inkA(hot ? 0.12f : 0.05f));
                canvas.roundedRectangle(bb.x, bb.y, bb.w, bb.h, ctx_.px(3.0f));
                static constexpr std::array<const char*, 3> kLabels{"LOAD", "CAPTURE", "CLEAR"};
                caps(canvas, ctx_, kLabels[static_cast<std::size_t>(k)], bb.x, bb.y + ctx_.px(6.0f), ctx_.px(11.0f),
                     enabled ? (hot ? 0.95f : 0.7f) : 0.2f, 8.5f, visage::Font::kCenter, bb.w);
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        int s = -1, k = -1;
        hit(e.position.x, e.position.y, s, k);
        hover_ = s;
        hoverButton_ = k;
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        hoverButton_ = -1;
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        int s = -1, k = -1;
        hit(e.position.x, e.position.y, s, k);
        if (s >= 0 && k >= 0)
            press(s, k);
    }

  private:
    void press(int s, int k) {
        if (k == 0)
            ctx_.model.browseImprintAudioSlot(s);
        else if (k == 1)
            ctx_.model.captureLiveImprint(s);
        else if (ctx_.model.imprint().slotEnabled(s))
            ctx_.model.clearImprintSlot(s);
    }

  private:
    struct Box {
        float x, y, w, h;
    };
    Box tile(int s) const {
        const float gap = ctx_.px(10.0f), tw = (width() - 3.0f * gap) / 4.0f;
        return {static_cast<float>(s) * (tw + gap), 0.0f, tw, height()};
    }
    Box button(int s, int k) const {
        const auto b = tile(s);
        const float gap = ctx_.px(6.0f), bw = (b.w - ctx_.px(20.0f) - 2.0f * gap) / 3.0f, bh = ctx_.px(24.0f);
        return {b.x + ctx_.px(10.0f) + static_cast<float>(k) * (bw + gap), b.y + b.h - bh - ctx_.px(12.0f), bw, bh};
    }
    void hit(float x, float y, int& s, int& k) const {
        s = -1;
        k = -1;
        for (int i = 0; i < kNumImprintSlots; ++i) {
            const auto b = tile(i);
            if (x < b.x || x > b.x + b.w || y < b.y || y > b.y + b.h)
                continue;
            s = i;
            for (int j = 0; j < 3; ++j) {
                const auto bb = button(i, j);
                if (x >= bb.x && x <= bb.x + bb.w && y >= bb.y && y <= bb.y + bb.h)
                    k = j;
            }
        }
    }

    Context& ctx_;
    std::array<visage::GraphData, kNumImprintSlots> data_{};
    int hover_ = -1, hoverButton_ = -1;
    float drawnKey_ = -1.0f;
    std::vector<std::unique_ptr<Hotspot>> owned_;
    std::vector<Hotspot*> spots_;
    Hotspot& spot(std::unique_ptr<Hotspot> h) {
        addChild(h.get());
        owned_.push_back(std::move(h));
        return *owned_.back();
    }
};

std::unique_ptr<Page> imprintPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "IMPRINT", [&ctx] {
        return choiceOf(ctx, ParamId::cube) == kNumCubes - 1 ? std::string("Imprint Cube") : std::string("Imprint");
    });
    Page& p = *page;
    p.setRole("Any sound's resonances, found by 14th-order LPC, as the Imprint Cube's four front corners.");
    auto& use = p.own<hba::kit::TextButton>(
        ctx, "Play the Imprint Cube",
        [&ctx] {
            if (choiceOf(ctx, ParamId::cube) == kNumCubes - 1)
                return;
            ctx.settle(ParamId::cube);
            ctx.model.begin(ParamId::cube);
            ctx.model.set(ParamId::cube, static_cast<float>(kNumCubes - 1));
            ctx.model.end(ParamId::cube);
        },
        11.5f);
    use.setJustification(visage::Font::kLeft); // on the left column's edge, as its choices are
    p.leftFrame(use, 26.0f, "CUBE");
    p.setNote(
        "Drop a WAV, AIFF or FLAC on a corner, or\ncapture the last 32,768 samples that came in\n(0.68 s at 48 kHz).");
    auto& slots = p.own<ImprintSlots>(ctx);
    p.place(slots, kImprintX, kImprintTop, kImprintW, kImprintH);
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
        auto shared = std::make_shared<SharedResponses>(ctx);
        pages_.push_back(morphPage(ctx));
        pages_.push_back(filterPage(ctx, shared));
        pages_.push_back(drivePage(ctx));
        pages_.push_back(subPage(ctx));
        pages_.push_back(followPage(ctx));
        pages_.push_back(imprintPage(ctx));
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

int imprintSlotAt(const Context& context, float designX, float designY) {
    if (context.focus != Focus::imprint)
        return -1;
    constexpr float kDeckY = 467.0f;
    const float y = designY - kDeckY - kImprintTop;
    const float x = designX - kImprintX;
    if (y < 0.0f || y > kImprintH || x < 0.0f || x > kImprintW)
        return -1;
    return ImprintSlots::slotAtLocal(kImprintW, x);
}

} // namespace pf::ui
