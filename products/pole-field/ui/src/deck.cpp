// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The deck (281 px): one page per station, in the studio's grammar (choices left, the picture that is the control in
// the centre, compact values right), each drawing from the formulas the engine plays (pf/response.h): Morph (the
// cube's eight corners, each a picture you can jump to), Filter (the sections one by one and together, magnitude or
// phase), Drive (the shaper's transfer), Sub (the split and Fit), Follow (the envelope follower), Imprint (the
// Imprint Cube's four corners) and Output (levels in and out, the limiter, latency and the voicing). Then the four
// Motion modulators, the matrix, the responses and the library.
#include "panels.h"
#include "pictures.h"

#include <hba/kit/deck.h>
#include <hba/kit/field.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <optional>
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

// The cube's corners as tiles, the front face (Z 0) on the left and the back (Z 1) on the right, each with the
// response that corner alone plays at the current Freq, Res and Transform, lit by how much of it plays now. Click one
// and the morph goes there (one undo step).
class CornerGallery final : public Panel {
  public:
    explicit CornerGallery(Context& ctx) : Panel(ctx) {
        // Each tile reachable from the keyboard and named for a screen reader: Return goes to that corner.
        for (int c = 0; c < kNumCorners; ++c)
            spots_.push_back(&add<Hotspot>(
                ctx,
                [this, c] {
                    const Params played = context_.model.playedParams();
                    const auto w =
                        cornerWeights(played[ParamId::morphX], played[ParamId::morphY], played[ParamId::morphZ]);
                    return "Morph to " + cornerName(context_, c) + ", " +
                           std::to_string(std::lround(w[static_cast<std::size_t>(c)] * 100.0f)) + "% now";
                },
                [this, c] { goTo(c); }));
        for (auto* s : spots_)
            s->setRow(&spots_);
    }

    // Two rows of four, or four rows of two where a narrow window has the height for them.
    hba::kit::Span narrowHeight(float width) const override {
        const float least = kTitleH + 2.0f * leastTile() + kTileGap;
        return {least, std::max(least, width < kBroad ? 1.05f * width : 0.5f * width)};
    }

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
        if (k != drawnKey_ || context_.model.sounding())
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = key();
        const auto& t = context_.theme;
        const Params played = context_.model.playedParams();
        const auto w = cornerWeights(played[ParamId::morphX], played[ParamId::morphY], played[ParamId::morphZ]);
        const int cube = choiceOf(context_, ParamId::cube);
        const auto imp = context_.model.imprint();
        refreshCurves(played, imp);
        for (int face = 0; face < 2; ++face)
            caps(canvas, context_, face == 0 ? "FRONT  \xc2\xb7  Z 0" : "BACK  \xc2\xb7  Z 1", faceAt(face).x,
                 faceAt(face).y + context_.px(2.0f), context_.px(12.0f), 0.45f, 8.5f);
        for (int c = 0; c < kNumCorners; ++c) {
            const auto [x, y, tw, th] = tile(c);
            const float weight = w[static_cast<std::size_t>(c)];
            const bool hovered = c == hover_;
            canvas.setColor(t.inkA(0.03f + 0.04f * (hovered ? 1.0f : 0.0f)));
            canvas.roundedRectangle(x, y, tw, th, context_.px(4.0f));
            canvas.setColor(t.accentA(0.06f + 0.55f * weight));
            canvas.roundedRectangleBorder(x, y, tw, th, context_.px(4.0f), std::max(1.0f, context_.px(1.0f + weight)));
            auto& d = data_[static_cast<std::size_t>(c)];
            canvas.setColor(t.accentA(0.35f + 0.6f * std::sqrt(weight)));
            // The name has the whole of a tile with no room for both, and how much it plays its foot.
            const bool slim = context_.narrow && tw < context_.px(120.0f);
            canvas.graphLine(d, x + context_.px(6.0f), y + context_.px(20.0f), tw - context_.px(12.0f),
                             th - context_.px(slim ? 38.0f : 26.0f), std::max(1.0f, context_.px(1.2f)));
            const float nameW = tw - context_.px(slim ? 10.0f : 40.0f), nameX = x + context_.px(slim ? 5.0f : 7.0f);
            text(canvas, context_, fitText(context_, cornerName(context_, c, cube, imp), nameW, 9.8f, Weight::medium),
                 nameX, y + context_.px(4.0f), nameW, context_.px(14.0f), 9.8f, 0.5f + 0.48f * std::sqrt(weight),
                 Weight::medium);
            char pc[8];
            std::snprintf(pc, sizeof pc, "%d%%", static_cast<int>(std::lround(weight * 100.0f)));
            tabular(canvas, context_, pc, x + tw - context_.px(40.0f),
                    slim ? y + th - context_.px(17.0f) : y + context_.px(4.0f), context_.px(14.0f), 9.5f,
                    0.3f + 0.6f * weight, Weight::regular, visage::Font::kRight, context_.px(34.0f));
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
        auto& m = context_.model;
        const std::array<std::pair<ParamId, float>, 3> to{{{ParamId::morphX, static_cast<float>(c & 1)},
                                                           {ParamId::morphY, static_cast<float>((c >> 1) & 1)},
                                                           {ParamId::morphZ, static_cast<float>((c >> 2) & 1)}}};
        for (const auto& [id, v] : to)
            context_.settle(id);
        m.beginPair(ParamId::morphX, ParamId::morphY);
        m.beginJoined(ParamId::morphZ);
        for (const auto& [id, v] : to)
            m.set(id, m.throughRoutes(id, static_cast<double>(v)));
        m.end(ParamId::morphZ);
        m.endPair(ParamId::morphX, ParamId::morphY);
    }

    static constexpr float kTitleH = 18.0f, kTileGap = 8.0f, kFaceGap = 24.0f, kBroad = 480.0f; // design px

    struct Box {
        float x, y, w, h;
    };
    // A narrow page's tile: a finger's square, and its curve between its name and its share.
    float leastTile() const { return std::max(64.0f, hba::ui::TouchRouter::kSquare / context_.scale); }
    // The two faces side by side, or one over the other.
    Box faceAt(int face) const {
        const float gap = context_.px(kFaceGap), least = context_.px(2.0f * (kTitleH + 2.0f * leastTile() + kTileGap));
        if (context_.narrow && width() < context_.px(kBroad) && height() >= least + context_.px(kTileGap)) {
            const float h = (height() - context_.px(kTileGap)) * 0.5f;
            return {0.0f, static_cast<float>(face) * (h + context_.px(kTileGap)), width(), h};
        }
        const float w = (width() - gap) * 0.5f;
        return {static_cast<float>(face) * (w + gap), 0.0f, w, height()};
    }
    Box tile(int c) const {
        const Box face = faceAt((c >> 2) & 1);
        const float gap = context_.px(kTileGap), top = context_.px(kTitleH);
        const float tw = face.w * 0.5f - context_.px(4.0f), th = (face.h - top - gap) * 0.5f;
        return {face.x + static_cast<float>(c & 1) * (face.w * 0.5f + context_.px(4.0f)),
                face.y + top + static_cast<float>((c >> 1) & 1) * (th + gap), tw, th};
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
        const Params p = context_.model.playedParams();
        for (const auto id : {ParamId::morphX, ParamId::morphY, ParamId::morphZ, ParamId::freq, ParamId::res,
                              ParamId::transform, ParamId::cube, ParamId::topology, ParamId::stages})
            k(static_cast<double>(p[id]));
        k(static_cast<double>(hover_))(static_cast<double>(context_.model.imprintKey() % 1000003ull));
        k(context_.model.sampleRate())(static_cast<double>(context_.model.oversampling()));
        return k.asFloat();
    }
    void refreshCurves(const Params& played, const ImprintData& imp) {
        Key k;
        for (const auto id :
             {ParamId::freq, ParamId::res, ParamId::transform, ParamId::cube, ParamId::topology, ParamId::stages})
            k(static_cast<double>(played[id]));
        k(static_cast<double>(context_.model.imprintKey() % 1000003ull));
        k(context_.model.sampleRate())(static_cast<double>(context_.model.oversampling()));
        if (k.value() == curvesKey_)
            return;
        curvesKey_ = k.value();
        const int stages = kStageCounts[static_cast<std::size_t>(played.choice(ParamId::stages))];
        response::LatticeSetting setting;
        setting.topology = static_cast<Topology>(played.choice(ParamId::topology));
        setting.stages = stages;
        const double osRate = context_.model.sampleRate() * static_cast<double>(context_.model.oversampling());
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

    std::array<visage::GraphData, kNumCorners> data_{};
    std::uint64_t curvesKey_ = 0;
    int hover_ = -1;
    float drawnKey_ = -1.0f, syncedKey_ = -1.0f;
    std::vector<Hotspot*> spots_;
};

std::unique_ptr<Page> morphPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MORPH", [&ctx] { return hba::kit::choiceName(ctx, ParamId::cube); });
    Page& p = *page;
    p.setRole("Fourteen poles and zeros morphed between a cube's eight corners: X, Y and Z are where you stand in it.");
    for (const char* part : {"Place", "Tone", "Corners"})
        p.group(part);
    p.group("Place");
    p.chooser(ParamId::cube, "CUBE");
    p.leftValue(ParamId::motion, "MOTION");
    p.group("Corners");
    auto& gallery = p.own<CornerGallery>(ctx);
    p.place(gallery, kCentreX, 10.0f, kCentreW, 262.0f);
    p.toFoot(gallery);
    p.group("Place");
    p.valueAt(ParamId::morphX, "MORPH X", 0, 0);
    p.valueAt(ParamId::morphY, "MORPH Y", 1, 0);
    p.valueAt(ParamId::morphZ, "MORPH Z", 0, 1);
    p.group("Tone");
    p.valueAt(ParamId::freq, "FREQ", 1, 1);
    p.valueAt(ParamId::res, "RESONANCE", 0, 2);
    p.valueAt(ParamId::transform, "TRANSFORM", 1, 2);
    p.valueAt(ParamId::spread, "SPREAD", 0, 3);
    p.valueAt(ParamId::mix, "MIX", 1, 3);
    return page;
}

std::unique_ptr<Page> filterPage(Context& ctx, std::shared_ptr<ResponseCache> shared) {
    auto page = std::make_unique<Page>(ctx, "FILTER", [&ctx] { return hba::kit::choiceName(ctx, ParamId::topology); });
    Page& p = *page;
    p.setRole("Seven pole-zero sections in a row, in two branches, or side by side: how the fourteen poles add up.");
    p.group("Tone");
    p.group("Sections");
    p.tokens(ParamId::topology, "TOPOLOGY", 11.5f, 12.0f);
    p.tokens(ParamId::stages, "POLES", 11.5f, 12.0f);
    p.tokens(ParamId::stereoMode, "ROUTING", 11.5f, 12.0f);
    const auto view = std::make_shared<int>(0); // 0 magnitude, 1 phase

    auto& g = p.display();
    g.setName("Sections picture");
    g.plotOnly = true;
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    // On the curve at the centre of the poles, which follows the hand across as every pole slides with it.
    Graph::Handle h = hba::kit::handleX(ctx.model, "Freq", ParamId::freq);
    h.place = [shared, view, &g](bool played) {
        const auto& r = played ? shared->now() : shared->rest();
        const float x = kFreqAxis.unit(r.centreHz);
        if (*view == 0)
            return visage::Point{
                x, g.traceUnit((curveAt(r.latticeLeft, r.centreHz) - kFloorDb) / (kCeilingDb - kFloorDb))};
        return visage::Point{x, (phaseAt(r.phaseLeft, r.centreHz) + 180.0f) / 360.0f};
    };
    h.pick = [&ctx](visage::Point unit) { dropFreqAt(ctx.model, unit.x); };
    g.addHandle(std::move(h));
    auto& show = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"Magnitude", "Phase"}; }, [view] { return *view; },
        [view](int i) { *view = i; }, 10.5f, 10.0f, 20.0f);
    p.place(show, kCentreX + kCentreW - 150.0f, 4.0f, 150.0f, 20.0f);
    // With fingers the two words have a row of their own over the picture, which would take the presses beside them.
    p.onLayout = [&ctx, &show, &g, before = std::move(p.onLayout)] {
        before();
        if (!ctx.touch)
            return;
        const float row = hba::ui::TouchRouter::kSquare;
        show.setBounds(show.x(), 0.5f * (row - show.height()), show.width(), show.height());
        g.setBounds(g.x(), row, g.width(), g.bottom() - row);
    };
    const auto traces = std::make_shared<std::array<Trace, kNumStages + 2>>();
    g.watch = [&ctx, view] {
        return ctx.model.wiredKey() + static_cast<float>(*view) * 7.0f +
               static_cast<float>(choiceOf(ctx, ParamId::topology) * 3 + choiceOf(ctx, ParamId::stages));
    };
    g.onPaint = [&ctx, shared, traces, view](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& r = shared->now();
        if (*view == 0) {
            hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                               Axis{kFloorDb, kCeilingDb}, dbLines(graph));
            hba::kit::drawCaption(canvas, graph, "SECTIONS  \xc2\xb7  " + hba::kit::choiceName(ctx, ParamId::stages));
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
    g.describe = [shared, view](visage::Point unit) {
        const auto& r = shared->now();
        const auto i = static_cast<std::size_t>(std::clamp(
            static_cast<int>(std::lround(unit.x * static_cast<float>(kCurvePoints - 1))), 0, kCurvePoints - 1));
        char buf[48];
        if (*view == 0)
            std::snprintf(buf, sizeof buf, "  %+.1f dB", static_cast<double>(r.latticeLeft[i]));
        else
            std::snprintf(buf, sizeof buf, "  %+.0f\xc2\xb0", static_cast<double>(r.phaseLeft[i]));
        return hzText(static_cast<double>(gridHz(static_cast<int>(i)))) + buf;
    };
    p.group("Tone");
    p.valueAt(ParamId::freq, "FREQ", 0, 0);
    p.valueAt(ParamId::res, "RESONANCE", 1, 0);
    p.valueAt(ParamId::transform, "TRANSFORM", 0, 1);
    p.valueAt(ParamId::spread, "SPREAD", 1, 1);
    return page;
}

std::unique_ptr<Page> drivePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "DRIVE", [&ctx] { return hba::kit::choiceName(ctx, ParamId::foldType); });
    Page& p = *page;
    p.setRole("A shaper before, between or after the sections, driving the resonances from inside them.");
    p.group("Shaper");
    p.chooser(ParamId::foldType, "SHAPER");
    p.tokens(ParamId::drivePos, "DRIVE AT", 11.5f, 12.0f);
    p.group("FM");
    p.tokens(ParamId::fmSource, "FM FROM", 11.5f, 12.0f);

    auto& g = p.display();
    g.setName("Transfer");
    g.plotOnly = true;
    g.setInsets(30.0f, 24.0f, 10.0f, 20.0f);
    const Axis in{-1.5f, 1.5f}, out{-1.5f, 1.5f};
    // Asym across and Drive up, each over its whole range, moved by how far the hand goes: on the curve itself a dot
    // would move against the hand (more drive bends a full-scale input down, and Asym does not move it across).
    Graph::Handle h = hba::kit::handle(ctx.model, "Asym \xc2\xb7 Drive", ParamId::asym, ParamId::drive);
    h.follow = false;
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
    p.group("Shaper");
    p.valueAt(ParamId::drive, "DRIVE", 0, 0);
    p.valueAt(ParamId::asym, "ASYM", 1, 0);
    p.group("FM");
    p.valueAt(ParamId::fmAmount, "FM", 0, 1);
    return page;
}

std::unique_ptr<Page> subPage(Context& ctx) {
    auto page = std::make_unique<Page>(
        ctx, "SUB LOCK", [&ctx] { return flagOf(ctx, ParamId::subLock) ? std::string("Locked") : std::string("Off"); });
    Page& p = *page;
    p.setRole(
        "Below the split the low end stays mono and out of the filterbank; Fit turns its phase against the body.");
    p.group("Lock");
    p.toggle(ParamId::subLock, "Sub lock");

    const Axis hz{20.0f, 1000.0f, true}, db{-48.0f, 6.0f};
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 168.0f);
    g.setName("Crossover");
    g.plotOnly = true;
    p.picture(g, "Split");
    g.setInsets(30.0f, 24.0f, 10.0f, 18.0f);
    Graph::Handle split = hba::kit::handleX(ctx.model, "Sub split", ParamId::subSplit);
    throughRoutesX(
        ctx, split, ParamId::subSplit, [hz](float v) { return hz.unit(v); },
        [hz](float u) { return std::clamp(hz.value(u), 40.0f, 250.0f); }, db.unit(-6.02f));
    split.shown = [&ctx] { return flagOf(ctx, ParamId::subLock); }; // with the sub unlocked it splits nothing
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
    p.group("Fit");
    auto& fit = p.own<Graph>(ctx);
    fit.setName("Fit of the sub to the body");
    fit.plotOnly = true;
    p.place(fit, kCentreX, 192.0f, kCentreW, 80.0f);
    p.onLayout = [&p, &ctx, &g, &fit, before = std::move(p.onLayout)] {
        before();
        if (!ctx.touch) // a deck grown for fingers gives both the room, in the shares they have
            return;
        const float gap = p.px(10.0f), foot = p.height() - ctx.footPx(hba::kit::kDeckH - 192.0f - 80.0f);
        const float room = foot - g.y() - gap, split = std::round(room * 168.0f / 248.0f);
        g.setBounds(g.x(), g.y(), g.width(), split);
        fit.setBounds(fit.x(), g.bottom() + gap, fit.width(), room - split);
    };
    fit.animate = [&ctx] { return ctx.model.sounding(); };
    fit.setInsets(30.0f, 20.0f, 10.0f, 8.0f);
    // On a crest of the sub: drag it along the body's cycle and Fit follows (two cycles across the plot).
    Graph::Handle turn = hba::kit::handleX(ctx.model, "Fit", ParamId::fit);
    // Where it sits at rest: the crest under the hand, then the one nearest it as Fit turns. As played, the crest
    // nearest that one, so modulation never parts the dot from the ring by half the plot.
    const auto crest = std::make_shared<float>(0.0f);
    turn.place = [&ctx, crest](bool played) {
        constexpr float kCrestHeight = 0.5f + 0.5f / 1.25f; // the sub's peak on the plot's -1.25..1.25
        if (played)
            return visage::Point{fitCrestUnit(ctx.model.played(static_cast<int>(ParamId::fit)), *crest), kCrestHeight};
        *crest = fitCrestUnit(ctx.model.restParams()[ParamId::fit], *crest);
        return visage::Point{*crest, kCrestHeight};
    };
    turn.pick = [&ctx, crest](visage::Point unit) {
        *crest = unit.x;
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
    p.group("Lock");
    p.valueAt(ParamId::subSplit, "SUB SPLIT", 0, 0);
    p.group("Fit");
    p.valueAt(ParamId::fit, "FIT", 1, 0);
    return page;
}

std::unique_ptr<Page> followPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "FOLLOWER", [&ctx] { return hba::kit::choiceName(ctx, ParamId::envSource); });
    Page& p = *page;
    p.setRole("How loud what comes in is (or the sidechain), as the Env source: route it to anything that moves.");
    p.group("Follower");
    p.tokens(ParamId::envSource, "LISTENS TO", 11.5f, 12.0f);

    // A rise to a step up and a fall from a step down, each over the 2 s after the step: the curves the engine's
    // one-poles trace at the times set, which each handle sits on where it is 90% of the way.
    auto& g = p.display();
    g.setName("Rise and fall");
    g.plotOnly = true;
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
        // A picture too slim for the whole of the first half's caption names it alone.
        const std::string rise = "Rise  \xc2\xb7  90% of the way";
        const bool whole = graph.plotX() + capsWidth(ctx, rise) < graph.toX(0.5f);
        hba::kit::drawCaption(canvas, graph, whole ? rise : "Rise");
        caps(canvas, ctx, "Fall", graph.toX(0.5f) + graph.px(8.0f), graph.px(1.0f), graph.px(12.0f), 0.5f);
        const float line = std::max(1.0f, graph.px(0.8f));
        vline(canvas, graph.toX(0.5f), graph.plotY(), graph.plotH(), line, t.inkA(0.10f));
        // Each half's time from the change, on the same scale the handles move on.
        for (const float half : {0.0f, 0.5f})
            for (const auto& [seconds, label] :
                 {std::pair{0.05f, "50 ms"}, std::pair{0.25f, "250 ms"}, std::pair{1.0f, "1 s"}}) {
                const float x = graph.toX(half + time.unit(seconds) * 0.5f);
                vline(canvas, x, graph.plotY(), graph.plotH(), line, t.inkA(0.045f));
                const bool crowded =
                    seconds == 0.25f && 0.5f * graph.plotW() * (time.unit(0.25f) - time.unit(0.05f)) < graph.px(36.0f);
                if (crowded)
                    continue;
                text(canvas, ctx, label, x - graph.px(30.0f), graph.plotY() + graph.plotH() + graph.px(3.0f),
                     graph.px(60.0f), graph.px(13.0f), 9.5f, 0.42f, Weight::regular, visage::Font::kCenter);
            }
        const double a = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::envAttack))) * 0.001;
        const double r = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::envRelease))) * 0.001;
        std::array<float, 160> curve{};
        for (std::size_t i = 0; i < curve.size(); ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(curve.size() - 1);
            if (u < 0.5f)
                curve[i] = static_cast<float>(followerProgress(static_cast<double>(time.value(u * 2.0f)), a));
            else
                curve[i] =
                    static_cast<float>(1.0 - followerProgress(static_cast<double>(time.value((u - 0.5f) * 2.0f)), r));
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
    };
    p.valueAt(ParamId::envSens, "SENS", 0, 0);
    p.valueAt(ParamId::envAttack, "ATTACK", 1, 0);
    p.valueAt(ParamId::envRelease, "RELEASE", 0, 1);
    p.valueAt(ParamId::motion, "MOTION", 1, 1);
    return page;
}

constexpr float kImprintX = kCentreX, kImprintW = 1220.0f - kCentreX, kImprintTop = 14.0f, kImprintH = 252.0f;

// A button drawn on a corner: a finger resting on it has no menu to open.
class SlotButton final : public Hotspot, public hba::ui::HasNoMenu {
  public:
    using Hotspot::Hotspot;
};

class ImprintSlots final : public Panel {
  public:
    explicit ImprintSlots(Context& ctx) : Panel(ctx) {
        // Every button reachable from the keyboard and named for a screen reader.
        static constexpr std::array<const char*, kNumImprintSlots> kCorner{"A", "B", "C", "D"};
        for (int s = 0; s < kNumImprintSlots; ++s)
            for (int k = 0; k < 3; ++k)
                spots_.push_back(&add<SlotButton>(
                    ctx,
                    [this, s, k] {
                        const std::string corner =
                            std::string("Imprint corner ") + kCorner[static_cast<std::size_t>(s)];
                        const bool on = context_.model.imprint().slotEnabled(s);
                        const std::string now = on ? ", holds " + context_.model.imprintSlotLabel(s) : ", empty";
                        if (k == 0)
                            return corner + ": load audio" + now;
                        if (k == 1)
                            return corner + ": capture what came in" + now;
                        return corner + (on ? ": clear" + now : std::string(": clear, nothing to clear"));
                    },
                    [this, s, k] { press(s, k); }));
        for (auto* spot : spots_)
            spot->setRow(&spots_);
    }

    // Four corners in a row, or two rows of two where a narrow window is too slim for three buttons on each of four.
    hba::kit::Span narrowHeight(float width) const override {
        const float rows = width < kFourAcross ? 2.0f : 1.0f;
        const auto all = [&](float tile) { return rows * tile + (rows - 1.0f) * kGap; };
        const float least = kNarrowHead + 4.0f + hba::ui::TouchRouter::kSquare / context_.scale;
        return {all(least), all(least + 130.0f)};
    }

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
        k(static_cast<double>(context_.model.imprintKey() % 1000003ull));
        k(static_cast<double>(hover_))(static_cast<double>(hoverButton_))(context_.model.sampleRate())(
            static_cast<double>(context_.model.oversampling()));
        k(static_cast<double>(choiceOf(context_, ParamId::cube)));
        for (int s = 0; s < kNumImprintSlots; ++s)
            k(std::string_view{context_.model.imprintSlotLabel(s)});
        if (k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            for (auto* spot : spots_)
                spot->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const auto imp = context_.model.imprint();
        const bool cubeOn = choiceOf(context_, ParamId::cube) == kNumCubes - 1;
        static constexpr std::array<const char*, kNumImprintSlots> kNames{
            "A  \xc2\xb7  TOP LEFT", "B  \xc2\xb7  TOP RIGHT", "C  \xc2\xb7  BOTTOM LEFT", "D  \xc2\xb7  BOTTOM RIGHT"};
        refreshCurves(imp);
        for (int s = 0; s < kNumImprintSlots; ++s) {
            const auto b = tile(s);
            const bool on = imp.slotEnabled(s);
            canvas.setColor(t.inkA(s == hover_ ? 0.06f : 0.03f));
            canvas.roundedRectangle(b.x, b.y, b.w, b.h, context_.px(5.0f));
            canvas.setColor(on ? t.accentA(cubeOn ? 0.5f : 0.25f) : t.inkA(0.10f));
            canvas.roundedRectangleBorder(b.x, b.y, b.w, b.h, context_.px(5.0f), 1.0f);
            const float top = context_.narrow ? 6.0f : 10.0f;
            caps(canvas, context_, kNames[static_cast<std::size_t>(s)], b.x + context_.px(10.0f),
                 b.y + context_.px(top), context_.px(12.0f), 0.5f, 8.5f);
            // What the drop and LOAD take: PluginEditor::isInterestedInFileDrag and PluginModel's file chooser. No file
            // is dropped where fingers play.
            const std::string empty = context_.touch ? "Load or capture" : "Drop an audio file";
            text(canvas, context_,
                 fitText(context_, on ? context_.model.imprintSlotLabel(s) : empty, b.w - context_.px(20.0f), 13.0f,
                         Weight::medium),
                 b.x + context_.px(10.0f), b.y + context_.px(top + 16.0f), b.w - context_.px(20.0f), context_.px(18.0f),
                 13.0f, on ? 0.95f : 0.4f, Weight::medium);
            // The imprinted corner's own response (its seven sections at Freq 0, Res as imprinted).
            const float gx = b.x + context_.px(10.0f), gy = b.y + context_.px(context_.narrow ? kNarrowHead : 52.0f),
                        gw = b.w - context_.px(20.0f),
                        gh = button(s, 0).y - gy - context_.px(context_.narrow ? 6.0f : 12.0f);
            const bool drawn = gh >= context_.px(16.0f);
            canvas.setColor(t.inkA(0.06f));
            if (drawn)
                canvas.rectangle(gx, gy + gh * 0.5f, gw, 1.0f);
            if (on && drawn) {
                canvas.setColor(t.accentA(cubeOn ? 0.95f : 0.5f));
                canvas.graphLine(data_[static_cast<std::size_t>(s)], gx, gy, gw, gh, std::max(1.0f, context_.px(1.3f)));
            }
            for (int k = 0; k < 3; ++k) {
                const auto bb = button(s, k);
                const bool enabled = k < 2 || on;
                const bool hot = s == hover_ && k == hoverButton_ && enabled;
                canvas.setColor(t.inkA(hot ? 0.12f : 0.05f));
                canvas.roundedRectangle(bb.x, bb.y, bb.w, bb.h, context_.px(3.0f));
                static constexpr std::array<const char*, 3> kLabels{"LOAD", "CAPTURE", "CLEAR"};
                caps(canvas, context_, kLabels[static_cast<std::size_t>(k)], bb.x,
                     bb.y + (context_.touch ? 0.5f * bb.h - context_.px(6.0f) : context_.px(6.0f)), context_.px(11.0f),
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
        if (!pressed_.keep(context_, e))
            pressAt(e.position);
    }
    // A finger's press waits for it to lift, still on the button it landed on: LOAD opens the system's files.
    void mouseUp(const visage::MouseEvent& e) override {
        int landed = -1, landedOn = -1, s = -1, k = -1;
        const auto press = pressed_.lift(*this, e);
        if (!press)
            return;
        hit(press->position.x, press->position.y, landed, landedOn);
        hit(e.position.x, e.position.y, s, k);
        const bool still = std::hypot(e.position.x - press->position.x, e.position.y - press->position.y) <=
                           hba::ui::TouchRouter::kSlop;
        if (still || (s == landed && k == landedOn))
            pressAt(press->position);
    }

  private:
    void pressAt(visage::Point at) {
        int s = -1, k = -1;
        hit(at.x, at.y, s, k);
        if (s >= 0 && k >= 0)
            press(s, k);
    }
    void press(int s, int k) {
        if (k == 0)
            context_.model.browseImprintAudioSlot(s);
        else if (k == 1)
            context_.model.captureLiveImprint(s);
        else if (context_.model.imprint().slotEnabled(s))
            context_.model.clearImprintSlot(s);
    }

    // In design pixels: what stands between corners, how wide a narrow page has all four in a row from, and a narrow
    // corner's caption and name.
    static constexpr float kGap = 10.0f, kFourAcross = 600.0f, kNarrowHead = 44.0f;

    struct Box {
        float x, y, w, h;
    };
    Box tile(int s) const {
        const float gap = context_.px(kGap);
        if (context_.narrow && width() < context_.px(kFourAcross)) {
            const float w = (width() - gap) * 0.5f, h = (height() - gap) * 0.5f;
            return {static_cast<float>(s & 1) * (w + gap), static_cast<float>(s >> 1) * (h + gap), w, h};
        }
        const float tw = (width() - 3.0f * gap) / 4.0f;
        return {static_cast<float>(s) * (tw + gap), 0.0f, tw, height()};
    }
    // Three across a corner's foot, each a finger's square with fingers.
    Box button(int s, int k) const {
        const auto b = tile(s);
        const float side = context_.px(context_.narrow ? 0.0f : 10.0f),
                    under = context_.px(context_.narrow ? 0.0f : 12.0f);
        const float gap = context_.px(context_.narrow ? 2.0f : 6.0f), bw = (b.w - 2.0f * side - 2.0f * gap) / 3.0f;
        const float bh = context_.touch ? hba::ui::TouchRouter::kSquare : context_.px(24.0f);
        return {b.x + side + static_cast<float>(k) * (bw + gap), b.y + b.h - bh - under, bw, bh};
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

    void refreshCurves(const ImprintData& imp) {
        Key k;
        k(static_cast<double>(context_.model.imprintKey() % 1000003ull))(context_.model.sampleRate())(
            static_cast<double>(context_.model.oversampling()));
        if (curvesValid_ && k.value() == curvesKey_)
            return;
        curvesKey_ = k.value();
        curvesValid_ = true;
        const double osRate = context_.model.sampleRate() * static_cast<double>(context_.model.oversampling());
        constexpr int kPoints = 80;
        for (int s = 0; s < kNumImprintSlots; ++s) {
            if (!imp.slotEnabled(s))
                continue;
            auto& d = data_[static_cast<std::size_t>(s)];
            d.setNumPoints(kPoints);
            pf::ResolvedLattice lat;
            lat.stages = imp.slotCorner(s).stages;
            lat.makeupLinear = static_cast<float>(hba::dsp::dbToGain(static_cast<double>(imp.slotCorner(s).makeupDb)));
            for (int i = 0; i < kPoints; ++i) {
                const double hz = 30.0 * std::pow(18000.0 / 30.0, static_cast<double>(i) / (kPoints - 1));
                const double db =
                    20.0 * std::log10(std::max(std::abs(response::latticeResponse(lat, {}, hz, osRate)), 1e-6));
                d[i] = 1.0f - dbUnit(static_cast<float>(db), -40.0f, 40.0f);
            }
        }
    }

    hba::kit::LiftedPress pressed_;
    std::array<visage::GraphData, kNumImprintSlots> data_{};
    bool curvesValid_ = false;
    std::uint64_t curvesKey_ = 0;
    int hover_ = -1, hoverButton_ = -1;
    float drawnKey_ = -1.0f;
    std::vector<Hotspot*> spots_;
};

std::unique_ptr<Page> imprintPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "IMPRINT", [&ctx] {
        return choiceOf(ctx, ParamId::cube) == kNumCubes - 1 ? std::string("Imprint Cube") : std::string("Imprint");
    });
    Page& p = *page;
    p.setRole("Any sound's resonances, found by 14th-order LPC, as the Imprint Cube's four front corners.");
    auto& use = p.own<hba::kit::TextButton>(
        ctx, "Use the Imprint Cube",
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
    p.group("Corners");
    p.group("Playing");
    p.leftFrame(use, 26.0f, "CUBE");
    // On the Imprint Cube already, it says so, lit as a chosen thing is (a press then changes nothing).
    p.onTick = [&ctx, &p, &use, touch = std::optional<bool>()]() mutable {
        const bool playing = choiceOf(ctx, ParamId::cube) == kNumCubes - 1;
        use.setLabel(playing ? "Imprint Cube in use" : "Use the Imprint Cube");
        use.setActive(playing);
        if (std::exchange(touch, ctx.touch) == ctx.touch)
            return false;
        p.setNote(std::string(ctx.touch ? "Load" : "Drop") + " an audio file on a corner, or\n" +
                  "capture the last 32,768 samples that came in\n(0.68 s at 48 kHz).");
        return true;
    };
    p.group("Corners");
    auto& slots = p.own<ImprintSlots>(ctx);
    p.place(slots, kImprintX, kImprintTop, kImprintW, kImprintH);
    p.toFoot(slots);
    return page;
}

class LevelPicture final : public visage::Frame, public Live {
  public:
    static constexpr float kTall = 256.0f; // as designed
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
        // The scale and its bars share the height the frame has. Shorter than the design (a narrow window), what is
        // said under them goes.
        constexpr float kWordsH = 62.0f, kScaleH = kTall - 42.0f - kWordsH;
        const float tall = height() / ctx_.scale;
        const bool whole = tall > kTall - 0.5f;
        const float share =
            std::abs(tall - kTall) < 0.5f ? 1.0f : std::max(0.0f, tall - 42.0f - (whole ? kWordsH : 0.0f)) / kScaleH;
        const auto down = [&](float y) { return ctx_.px(24.0f + (y - 24.0f) * share); };
        const auto thick = [&](float h) { return ctx_.px(h * share); };
        const auto under = [&](float y) { return down(176.0f) + ctx_.px(y - 176.0f); };
        const float x0 = ctx_.px(40.0f), x1 = width() - ctx_.px(10.0f);
        const auto xAt = [&](float db) { return x0 + (x1 - x0) * (std::clamp(db, lo, hi) - lo) / (hi - lo); };
        caps(canvas, ctx_, "Levels  \xc2\xb7  sample peak, dBFS", 0.0f, ctx_.px(4.0f), ctx_.px(12.0f), 0.5f, 8.5f);
        for (float db : {-60.0f, -48.0f, -36.0f, -24.0f, -12.0f, -6.0f, 0.0f}) {
            vline(canvas, xAt(db), ctx_.px(24.0f), thick(150.0f), 1.0f, t.inkA(db == 0.0f ? 0.2f : 0.06f));
            char buf[8];
            std::snprintf(buf, sizeof buf, "%.0f", static_cast<double>(db));
            text(canvas, ctx_, buf, xAt(db) - ctx_.px(16.0f), down(176.0f), ctx_.px(32.0f), ctx_.px(12.0f), 8.5f, 0.4f,
                 Weight::regular, visage::Font::kCenter);
        }
        const bool limiting = ctx_.model.get(ParamId::limit) >= 0.5f;
        const float ceiling = ctx_.model.played(static_cast<int>(ParamId::ceiling));
        if (limiting) {
            vline(canvas, xAt(ceiling), ctx_.px(24.0f), thick(150.0f), std::max(1.0f, ctx_.px(1.2f)), t.accentA(0.6f));
            if (whole)
                caps(canvas, ctx_, "CEILING", xAt(ceiling) - ctx_.px(60.0f), under(194.0f), ctx_.px(10.0f), 0.55f, 8.0f,
                     visage::Font::kRight, ctx_.px(56.0f));
        }
        // A bar over its track, and its label.
        const auto bar = [&](float y, float h, float from, float to, const char* label, unsigned colour) {
            caps(canvas, ctx_, label, 0.0f, down(y) + thick(1.0f), ctx_.px(10.0f), 0.5f, 8.0f);
            canvas.setColor(t.inkA(0.06f));
            canvas.rectangle(x0, down(y), x1 - x0, thick(h));
            canvas.setColor(colour);
            canvas.rectangle(from, down(y), to - from, thick(h));
        };
        const auto out = [&](float db) { return db >= 0.0f ? t.alert : t.accentA(0.9f); }; // red only for a real over
        bar(34.0f, 10.0f, x0, xAt(v.inPeakDbLeft), "IN L", t.inkA(0.6f));
        bar(50.0f, 10.0f, x0, xAt(v.inPeakDbRight), "IN R", t.inkA(0.6f));
        bar(84.0f, 10.0f, x0, xAt(v.peakDbLeft), "OUT L", out(v.peakDbLeft));
        bar(100.0f, 10.0f, x0, xAt(v.peakDbRight), "OUT R", out(v.peakDbRight));
        // The limiter's gain reduction, read from the limiter, as its own mark: down from the ceiling on the
        // meters' own scale, so a dB taken off is as wide as a dB of level.
        const float gr = std::max(v.gainReductionDb, 0.0f);
        const float top = limiting ? ceiling : 0.0f;
        bar(130.0f, 6.0f, xAt(top - gr), xAt(top), "GR", t.inkA(0.75f));
        if (!whole)
            return;
        const double rate = ctx_.model.sampleRate();
        char latency[80], at[24];
        std::snprintf(latency, sizeof latency, "Gain reduction %.1f dB   \xc2\xb7   latency %d samples (%.2f ms",
                      static_cast<double>(gr), v.latencySamples, 1000.0 * v.latencySamples / rate);
        std::snprintf(at, sizeof at, " at %.1f kHz", rate / 1000.0); // a narrow window has no room for the rate
        caps(canvas, ctx_, std::string(latency) + (ctx_.narrow ? "" : at) + ")", 0.0f, under(212.0f), ctx_.px(12.0f),
             0.55f, 8.5f);
        caps(canvas, ctx_,
             limiting ? "Limiter on: look-ahead, then a soft clip at the ceiling"
                      : "Limiter off: a soft clip from +6 dBFS",
             0.0f, under(232.0f), ctx_.px(12.0f), 0.4f, 8.5f);
    }

  private:
    Context& ctx_;
    float drawnKey_ = -1.0f;
};

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT", [] { return std::string("Output"); });
    Page& p = *page;
    p.setRole("What goes in and comes out, the dry and wet mix, the limiter, and the voicing MIDI plays with.");
    p.group("Gain");
    hba::kit::voicingColumn(p, voicing());
    p.group("Gain");
    p.toggle(ParamId::limit, "Limit");
    auto& levels = p.own<LevelPicture>(ctx);
    p.place(levels, kCentreX, 12.0f, kCentreW, LevelPicture::kTall);
    p.picture(levels, "Levels");
    p.toFoot(levels);
    p.valueAt(ParamId::inputGain, "INPUT", 0, 0);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 0);
    p.valueAt(ParamId::mix, "MIX", 0, 1);
    p.valueAt(ParamId::ceiling, "CEILING", 1, 1);
    p.group(hba::kit::kVoiceGroup);
    p.valueAt(ParamId::glide, "GLIDE", 0, 2);
    return page;
}

// A narrow window's way between the modulators and the matrix: its sources are on a leaf of their own.
void motionTabs(Context& ctx, Page& p) {
    std::vector<std::string> names;
    for (int m = 1; m <= kModCount; ++m)
        names.push_back("MOD " + std::to_string(m));
    names.push_back("MATRIX");
    p.setNarrowTabs(
        std::move(names), [&ctx] { return ctx.motionTab; }, [&ctx](int tab) { ctx.setMotion(tab); }, "Motion");
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : hba::kit::choiceName(ctx, field(ModField::shape));
    });
    Page& p = *page;
    motionTabs(ctx, p);
    for (const char* part : {"Time", "Shape", "Mode"})
        p.group(part);
    p.group("Time");
    p.toggle(field(ModField::on), "On");
    p.group("Shape");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.group("Mode");
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");

    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (hba::kit::kLeftW - 16.0f) * 0.5f;
        const float y = p.rowAfter(p.px(22.0f));
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };
    p.narrowRow({&follow, &ratio}, 22.0f);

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
    motionTabs(ctx, p);
    p.group("Routes");
    p.group("Motion");
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    hba::kit::addMatrix(p, 176.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(morphPage(ctx));
        addPage(filterPage(ctx, ctx.responses));
        addPage(drivePage(ctx));
        addPage(subPage(ctx));
        addPage(followPage(ctx));
        addPage(imprintPage(ctx));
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
        if (!context_.narrow)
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

int imprintSlotAt(const Context& context, float designX, float designY) {
    if (context.focus != Focus::imprint)
        return -1;
    const float y = designY - kDeckY - kImprintTop;
    const float x = designX - kImprintX;
    if (y < 0.0f || y > kImprintH || x < 0.0f || x > kImprintW)
        return -1;
    return ImprintSlots::slotAtLocal(kImprintW, x);
}

} // namespace pf::ui
