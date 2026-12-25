// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The stage: the two filters and what they make together. On the left the response, as the engine plays it
// (dp/circuit.h): Filter 1's own curve in the product's light, Filter 2's in violet, and in ink what comes out of the
// plug-in, with what comes in as a shade behind; a handle on each filter (across its cutoff, up and down its
// resonance). On the right the circuit: how the two are wired, with the routing, the balance and the link. Under
// them the stations, each with a live picture of its part, which open the deck's pages; the modulation sources
// along the top. In a narrow window only the stations' tabs and the sources are left: each page has its own picture.
#include "gallery.h"
#include "panels.h"
#include "pictures.h"

#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/narrow.h>
#include <hba/kit/page.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace dp::ui {

namespace {

using hba::kit::Graph;
using hba::kit::Hotspot;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kTopBarH = 56.0f, kRowY = 25.0f, kHeroY = 50.0f, kHeroH = 246.0f;
constexpr float kResponseX = kMarginX, kResponseW = 836.0f;
constexpr float kPanelGap = 16.0f, kCircuitW = kStageW - kResponseW - kPanelGap;
constexpr float kMiniY = 312.0f, kMiniH = 36.0f, kStationLine = 360.0f;
constexpr float kTabsMargin = 4.0f; // over and under a narrow window's tabs
constexpr float kSelectorsW = 478.0f, kSourcesW = 660.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Filter 1", Focus::filter1},
    {"Filter 2", Focus::filter2},
    {"Circuit", Focus::circuit},
    {"Follow", Focus::follow},
    {"Output", Focus::output},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string filterValue(Context& ctx, int filter) {
    auto& m = ctx.model;
    if (!flagOf(ctx, filterParam(filter, FilterField::on)))
        return "Off";
    const ParamId cutoff = filterParam(filter, FilterField::cutoff);
    const auto& v = voice(ctx, filter);
    return std::string(brandName(v.source)) + "  ·  " + std::string(modelInfo(ctx, filter).name) + "  ·  " +
           m.format(cutoff, m.get(cutoff));
}

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::filter1:
        return filterValue(ctx, 0);
    case Focus::filter2:
        return filterValue(ctx, 1);
    case Focus::circuit:
        return choiceText(ctx, ParamId::routing) + (flagOf(ctx, ParamId::link) ? "  Linked" : "");
    case Focus::follow:
        return choiceText(ctx, ParamId::envSource) + "  " + m.format(ParamId::envSens, m.get(ParamId::envSens));
    case Focus::output:
        return pct(m.get(ParamId::mix)) + " mix  " + m.format(ParamId::outputGain, m.get(ParamId::outputGain));
    default:
        return {};
    }
}

// What a tab says under its name in a narrow window, where it has a fifth of the width.
std::string stationBrief(Context& ctx, Focus f) {
    switch (f) {
    case Focus::filter1:
    case Focus::filter2: {
        const int filter = f == Focus::filter1 ? 0 : 1;
        return flagOf(ctx, filterParam(filter, FilterField::on)) ? std::string(voice(ctx, filter).title) : "Off";
    }
    case Focus::circuit:
        return choiceText(ctx, ParamId::routing);
    case Focus::follow:
        return choiceText(ctx, ParamId::envSource);
    case Focus::output:
        return pct(ctx.model.get(ParamId::mix)) + " mix";
    default:
        return {};
    }
}

void panelBackground(visage::Canvas& canvas, const Context& ctx, float x, float y, float w, float h) {
    const auto& t = ctx.theme;
    canvas.setColor(visage::Brush::vertical(visage::Color(t.inkA(0.035f)), visage::Color(t.inkA(0.012f))));
    canvas.roundedRectangle(x, y, w, h, ctx.px(6.0f));
    canvas.setColor(t.inkA(0.07f));
    canvas.roundedRectangleBorder(x, y, w, h, ctx.px(6.0f), 1.0f);
}

class ResponsePicture {
  public:
    ResponsePicture(Context& ctx, std::shared_ptr<Pictured> pictured) : ctx_(ctx), pictured_(std::move(pictured)) {}

    void attach(Graph& g) {
        g.setInsets(34.0f, 30.0f, 12.0f, 20.0f);
        for (int f = 0; f < kFilterCount; ++f)
            g.addHandle(filterHandle(ctx_, pictured_, f));
        g.watch = [this] { return ctx_.model.wiredKey() + pictured_->key(); };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paint(canvas, graph); };
        g.describe = [this](visage::Point unit) {
            const Pictures& p = pictured_->now();
            const auto i = p.nearest(unit.x);
            std::string out = hzText(p.hz(i));
            char buf[48];
            if (p.parts) {
                for (int c = 0; c < 2; ++c) {
                    const auto cu = static_cast<std::size_t>(c);
                    if (!p.drawable[cu])
                        continue;
                    std::snprintf(buf, sizeof buf, "  %s %+.1f dB", channelName(p.routing, c),
                                  static_cast<double>(p.total[cu][i]));
                    out += buf;
                }
            } else if (p.drawable[0]) {
                std::snprintf(buf, sizeof buf, "  %+.1f dB", static_cast<double>(p.total[0][i]));
                out += buf;
            }
            return out;
        };
    }

  private:
    void paint(visage::Canvas& canvas, Graph& g) {
        const hba::kit::Axis dbAxis{kFloorDb, kCeilingDb};
        hba::kit::drawGrid(canvas, g, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz), dbAxis, dbLines(g));
        hba::kit::drawCaption(canvas, g, "RESPONSE  \xc2\xb7  IN TO OUT  \xc2\xb7  SMALL SIGNAL");

        const auto& v = ctx_.model.visuals();
        const bool sounding = ctx_.model.sounding();
        if (sounding) { // what comes in, behind the curves
            std::array<float, kCurvePoints> db{};
            for (int i = 0; i < kCurvePoints; ++i)
                db[static_cast<std::size_t>(i)] = spectrumAt(v.inputSpectrumDb, gridHz(i));
            spectrum_.set(db, -84.0f, 0.0f);
            spectrum_.draw(canvas, g, Look::shade, 0.0f);
        }
        const Pictures& p = pictured_->now();
        if (sounding && pictured_->rest().drawable[0]) { // where it sits at rest
            ghost_.set(pictured_->rest().total[0], kFloorDb, kCeilingDb);
            ghost_.draw(canvas, g, Look::ghost);
        }
        // Each filter's own curve, in its light, as much as it is in the circuit.
        for (int f = 0; f < kFilterCount; ++f) {
            const auto i = static_cast<std::size_t>(f);
            if (!p.hasResponse[i])
                continue;
            auto& trace = own_[i];
            trace.setTint(filterColour(f));
            trace.set(p.filter[i][static_cast<std::size_t>(p.channelOf(f))], kFloorDb, kCeilingDb);
            trace.draw(canvas, g, Look::light, dbUnit(kFloorDb),
                       p.on[i] ? lerp(0.30f, 0.85f, static_cast<float>(std::clamp(p.in[i], 0.0, 1.0))) : 0.14f);
        }
        // What comes out: the second channel behind the first where they differ.
        if (p.parts && p.drawable[1]) {
            total_[1].set(p.total[1], kFloorDb, kCeilingDb);
            total_[1].draw(canvas, g, Look::ink, -1.0f, 0.42f);
        }
        if (p.drawable[0]) {
            total_[0].set(p.total[0], kFloorDb, kCeilingDb);
            total_[0].draw(canvas, g, Look::ink, dbUnit(kFloorDb));
        }
        if (!p.drawable[0] || !p.drawable[1])
            caps(canvas, ctx_, "FREQSHIFT MOVES EVERY FREQUENCY: IT HAS NO CURVE", g.plotX(),
                 g.plotY() + g.plotH() - g.px(18.0f), g.px(10.0f), 0.5f, 8.5f, visage::Font::kCenter, g.plotW());

        // Where a filter sings on its own, and each handle's number in its filter's light.
        for (int f = 0; f < kFilterCount; ++f) {
            const auto i = static_cast<std::size_t>(f);
            const unsigned light = filterColour(f);
            if (p.on[i] && p.singsHz[i] >= kLowHz && p.singsHz[i] <= kHighHz) {
                const float x = g.toX(kFreqAxis.unit(p.singsHz[i]));
                vline(canvas, x, g.plotY(), g.plotH(), std::max(1.0f, g.px(1.0f)),
                      hba::ui::colour::withAlpha(light, 0.5f));
                caps(canvas, ctx_, "SINGS", x + g.px(4.0f), g.plotY() + g.px(2.0f), g.px(10.0f), 0.9f, 8.0f,
                     visage::Font::kLeft, 0.0f, light);
            }
            const auto u = g.unitOf(i);
            const float x = g.toX(u.x), y = g.toY(u.y);
            const float cx = x + g.px(u.x > 0.87f ? -16.0f : 16.0f), cy = y + g.px(u.y > 0.88f ? 17.0f : -17.0f);
            canvas.setColor(hba::ui::colour::withAlpha(light, p.on[i] ? 0.16f : 0.05f));
            canvas.circle(x - g.px(11), y - g.px(11), g.px(22));
            canvas.setColor(hba::ui::colour::withAlpha(light, p.on[i] ? 0.96f : 0.4f));
            canvas.circle(cx - g.px(8), cy - g.px(8), g.px(16));
            text(canvas, ctx_, std::to_string(f + 1), cx - g.px(8), cy - g.px(8), g.px(16), g.px(16), 10.5f, 1.0f,
                 Weight::semibold, visage::Font::kCenter, ctx_.theme.bg);
        }
        float x = g.plotX() + g.plotW();
        const auto key = [&](const std::string& label, unsigned colour, float alpha) {
            const float w = hba::kit::capsWidth(ctx_, label, 8.5f);
            x -= w;
            caps(canvas, ctx_, label, x, g.px(10.0f), g.px(10.0f), alpha, 8.5f, visage::Font::kLeft, 0.0f, colour);
            x -= g.px(14.0f);
        };
        if (p.parts) {
            key(std::string("OUT ") + channelName(p.routing, 1), hba::kit::kInk, 0.42f);
            key(std::string("OUT ") + channelName(p.routing, 0), hba::kit::kInk, 0.9f);
        } else {
            key("OUT", hba::kit::kInk, 0.9f);
        }
        key("FILTER 2", filterColour(1), 0.95f);
        key("FILTER 1", filterColour(0), 0.95f);
    }

    Context& ctx_;
    std::shared_ptr<Pictured> pictured_;
    std::array<Trace, kFilterCount> own_;
    std::array<Trace, 2> total_;
    Trace ghost_, spectrum_;
};

// How the two are wired, drawn from the routing: each filter a plate in its own light, as bright as it is in the
// circuit (its On and the balance), named for its model. A plate opens its filter's page.
class CircuitPicture final : public visage::Frame, public Live {
  public:
    CircuitPicture(Context& ctx, std::shared_ptr<Pictured> pictured) : ctx_(ctx), pictured_(std::move(pictured)) {
        ctx_.live.push_back(this);
        for (int f = 0; f < kFilterCount; ++f) {
            owned_.push_back(std::make_unique<Hotspot>(
                ctx_,
                [this, f] {
                    return "Filter " + std::to_string(f + 1) + " page, " + filterValue(ctx_, f) +
                           (ctx_.focus == (f == 0 ? Focus::filter1 : Focus::filter2) ? ", open" : "");
                },
                [this, f] { ctx_.setFocus(f == 0 ? Focus::filter1 : Focus::filter2); }));
            addChild(owned_.back().get());
            spots_.push_back(owned_.back().get());
        }
        for (auto* s : spots_)
            s->setRow(&spots_);
    }
    ~CircuitPicture() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void resized() override { placeSpots(); }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = key();
        if (k != drawnKey_) {
            placeSpots();
            for (auto* s : spots_)
                s->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = key();
        const auto& t = ctx_.theme;
        const Pictures& p = pictured_->now();
        const float line = std::max(1.0f, ctx_.px(1.2f));
        const float midY = height() * 0.5f;
        const auto wire = [&](float x0, float y0, float x1, float y1, float alpha) {
            canvas.setColor(t.inkA(alpha));
            canvas.segment(x0, y0, x1, y1, line, true);
        };
        const auto end = [&](const char* label, float x, float y, bool right) {
            caps(canvas, ctx_, label, right ? x - ctx_.px(30.0f) : x, y - ctx_.px(5.0f), ctx_.px(10.0f), 0.55f, 8.5f,
                 right ? visage::Font::kRight : visage::Font::kLeft, ctx_.px(30.0f));
        };
        const float left = ctx_.px(30.0f), right = width() - ctx_.px(30.0f);
        const std::array<Box, 2> b{plate(p.routing, 0), plate(p.routing, 1)};
        const auto level = [&](int f) {
            return static_cast<float>(std::clamp(p.in[static_cast<std::size_t>(f)], 0.0, 1.0));
        };
        switch (p.routing) {
        case Routing::serial:
            end("IN", 0.0f, midY, false);
            end("OUT", width(), midY, true);
            wire(left, midY, b[0].x, midY, 0.5f);
            wire(b[0].x + b[0].w, midY, b[1].x, midY, 0.5f);
            wire(b[1].x + b[1].w, midY, right, midY, 0.5f);
            // A filter that is out of the circuit is a wire: the way round it.
            for (int f = 0; f < kFilterCount; ++f) {
                const float round = 1.0f - level(f);
                if (round <= 0.01f)
                    continue;
                const Box& box = b[static_cast<std::size_t>(f)];
                const float y = box.y + box.h + ctx_.px(10.0f), x0 = box.x - ctx_.px(8.0f),
                            x1 = box.x + box.w + ctx_.px(8.0f);
                wire(x0, midY, x0, y, 0.45f * round);
                wire(x0, y, x1, y, 0.45f * round);
                wire(x1, y, x1, midY, 0.45f * round);
            }
            break;
        case Routing::parallel: {
            end("IN", 0.0f, midY, false);
            end("OUT", width(), midY, true);
            const float split = left + ctx_.px(16.0f), join = right - ctx_.px(16.0f);
            wire(left, midY, split, midY, 0.5f);
            wire(join, midY, right, midY, 0.5f);
            for (int f = 0; f < kFilterCount; ++f) {
                const Box& box = b[static_cast<std::size_t>(f)];
                const float y = box.y + box.h * 0.5f, a = 0.12f + 0.38f * level(f);
                wire(split, midY, split, y, a);
                wire(split, y, box.x, y, a);
                wire(box.x + box.w, y, join, y, a);
                wire(join, y, join, midY, a);
            }
            if (!p.on[0] && !p.on[1]) // neither is on: the wire
                wire(split, midY, join, midY, 0.45f);
            break;
        }
        case Routing::leftRight:
        case Routing::midSide:
            for (int f = 0; f < kFilterCount; ++f) {
                const Box& box = b[static_cast<std::size_t>(f)];
                const float y = box.y + box.h * 0.5f;
                const float lean = static_cast<float>(f == 0 ? lean_.first : lean_.second);
                end(channelName(p.routing, f), 0.0f, y, false);
                end(channelName(p.routing, f), width(), y, true);
                wire(left, y, box.x, y, 0.12f + 0.38f * lean);
                wire(box.x + box.w, y, right, y, 0.12f + 0.38f * lean);
                if (!p.on[static_cast<std::size_t>(f)]) { // off: the channel passes round it
                    const float under = box.y + box.h + ctx_.px(7.0f);
                    wire(box.x - ctx_.px(8.0f), y, box.x - ctx_.px(8.0f), under, 0.4f * lean);
                    wire(box.x - ctx_.px(8.0f), under, box.x + box.w + ctx_.px(8.0f), under, 0.4f * lean);
                    wire(box.x + box.w + ctx_.px(8.0f), under, box.x + box.w + ctx_.px(8.0f), y, 0.4f * lean);
                }
            }
            break;
        }
        for (int f = 0; f < kFilterCount; ++f) {
            const auto i = static_cast<std::size_t>(f);
            const Box& box = b[i];
            const unsigned light = filterColour(f);
            const float in = level(f);
            const bool open = ctx_.focus == (f == 0 ? Focus::filter1 : Focus::filter2);
            canvas.setColor(hba::ui::colour::withAlpha(light, (hover_ == f ? 0.16f : 0.07f) + 0.10f * in));
            canvas.roundedRectangle(box.x, box.y, box.w, box.h, ctx_.px(5.0f));
            canvas.setColor(hba::ui::colour::withAlpha(light, 0.22f + 0.70f * in));
            canvas.roundedRectangleBorder(box.x, box.y, box.w, box.h, ctx_.px(5.0f),
                                          std::max(1.0f, ctx_.px(open ? 1.8f : 1.1f)));
            text(canvas, ctx_, std::to_string(f + 1), box.x + ctx_.px(8.0f), box.y + ctx_.px(4.0f), ctx_.px(12.0f),
                 ctx_.px(14.0f), 10.5f, 0.45f + 0.5f * in, Weight::semibold, visage::Font::kLeft, light);
            caps(canvas, ctx_, brandName(voice(ctx_, f).source), box.x + ctx_.px(17), box.y + ctx_.px(5), ctx_.px(11),
                 0.86f, 7.8f, visage::Font::kCenter, box.w - ctx_.px(20), light);
            text(canvas, ctx_, p.on[i] ? std::string(modelInfo(ctx_, f).name) : std::string("Off"), box.x,
                 box.y + box.h * 0.5f - ctx_.px(4.0f), box.w, ctx_.px(16.0f), 11.0f,
                 p.on[i] ? 0.55f + 0.42f * in : 0.4f, Weight::medium, visage::Font::kCenter);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = plateAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        if (hover_ != -1) {
            hover_ = -1;
            redraw();
        }
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const int f = plateAt(e.position.x, e.position.y);
        if (f >= 0)
            ctx_.setFocus(f == 0 ? Focus::filter1 : Focus::filter2);
    }

  private:
    struct Box {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };
    // A filter's plate under a routing: in a row when one feeds the other, one above the other when each has a
    // branch or a channel to itself.
    Box plate(Routing routing, int f) const {
        const float w = std::max(ctx_.px(100.0f), 0.3f * width()), h = ctx_.px(41.0f);
        if (routing == Routing::serial) {
            const float gap = ctx_.px(20.0f), x0 = (width() - 2.0f * w - gap) * 0.5f;
            return {x0 + static_cast<float>(f) * (w + gap), height() * 0.5f - h * 0.5f, w, h};
        }
        const float gap = ctx_.px(16.0f), y0 = (height() - 2.0f * h - gap) * 0.5f;
        return {(width() - w) * 0.5f, y0 + static_cast<float>(f) * (h + gap), w, h};
    }
    int plateAt(float x, float y) const {
        const Routing routing = static_cast<Routing>(choiceOf(ctx_, ParamId::routing));
        for (int f = 0; f < kFilterCount; ++f) {
            const Box b = plate(routing, f);
            if (x >= b.x && x <= b.x + b.w && y >= b.y && y <= b.y + b.h)
                return f;
        }
        return -1;
    }
    void placeSpots() {
        const Routing routing = static_cast<Routing>(choiceOf(ctx_, ParamId::routing));
        for (int f = 0; f < kFilterCount; ++f) {
            const Box b = plate(routing, f);
            spots_[static_cast<std::size_t>(f)]->setBounds(b.x, b.y, b.w, b.h);
        }
    }
    float key() {
        const Pictures& p = pictured_->now();
        lean_ = lean(static_cast<double>(ctx_.model.played(static_cast<int>(ParamId::balance))));
        Key k;
        k(static_cast<double>(p.routing))(p.in[0])(p.in[1])(p.on[0] ? 1.0 : 0.0)(p.on[1] ? 1.0 : 0.0);
        k(lean_.first)(lean_.second)(static_cast<double>(hover_))(static_cast<double>(ctx_.focus));
        for (int f = 0; f < kFilterCount; ++f)
            k(selected(ctx_, f).index);
        return k.asFloat();
    }

    Context& ctx_;
    std::shared_ptr<Pictured> pictured_;
    Lean lean_{};
    std::vector<std::unique_ptr<Hotspot>> owned_;
    std::vector<Hotspot*> spots_;
    int hover_ = -1;
    float drawnKey_ = -1.0f;
};

class Stage final : public Panel, public hba::kit::NarrowStage {
  public:
    Stage(Context& ctx, std::shared_ptr<Pictured> pictured)
        : Panel(ctx), pictured_(std::move(pictured)), response_(ctx, pictured_) {
        setName("Stage");
        addChild(selectors_.get());
        addChild(gallery_.get());
        gallery_->setVisible(false);
        responseGraph_ = &add<Graph>(ctx);
        responseGraph_->setName("Response in to out");
        response_.attach(*responseGraph_);
        responseGraph_->animate = [&ctx] { return ctx.model.sounding(); };
        circuit_ = &add<CircuitPicture>(ctx, pictured_);
        routing_ = &add<hba::kit::TokenRow>(ctx, ParamId::routing, 10.8f, 11.0f, 22.0f);
        balance_ = &add<hba::kit::Tape>(ctx, ParamId::balance, "BALANCE");
        balance_->setCompact(true);
        balance_->setLive([&ctx] { return ctx.model.played(static_cast<int>(ParamId::balance)); });
        link_ = &add<hba::kit::Toggle>(ctx, ParamId::link, "Link");
        {
            std::vector<int> list;
            for (int m = 0; m < kModCount; ++m)
                list.push_back(static_cast<int>(modulatorSource(m)));
            for (const auto s : {ModSource::env, ModSource::key, ModSource::bend, ModSource::wheel, ModSource::slide,
                                 ModSource::pressure})
                list.push_back(static_cast<int>(s));
            list.push_back(hba::kit::kNoSource);
            sources_ = &add<hba::kit::SourceStrip>(ctx, std::move(list));
        }
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            stations_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, st] {
                    return std::string(st.name) + " page" + (ctx.focus == st.focus ? ", open" : "") + ", " +
                           stationValue(ctx, st.focus);
                },
                [&ctx, st] { ctx.setFocus(st.focus); }));
            stations_.back()->setRow(&stations_);
        }
    }

    void resized() override {
        if (context_.narrow)
            return; // placeNarrow
        at_ = places();
        // With fingers each source is a finger's square across: the filters' buttons give up what the strip lacks.
        float sourcesW = kSourcesW, selectorsW = kSelectorsW;
        if (context_.touch) {
            constexpr float kBetween = kStageW - kSelectorsW - kSourcesW;
            sourcesW = std::ceil(sources_->touchWidth() / context_.scale);
            selectorsW = std::min(kSelectorsW, kStageW - kBetween - sourcesW);
        }
        selectors_->setBounds(px(kMarginX), px(at_.row - 19.0f), px(selectorsW), px(38));
        const float trail = context_.touch ? 10.0f : 0.0f;
        sources_->setTrail(px(trail));
        sources_->setBounds(px(kMarginX + kStageW - sourcesW), px(at_.row - 13.0f), px(sourcesW + trail), px(26.0f));
        gallery_->setBounds(px(kMarginX), px(at_.hero), px(kStageW), px(at_.heroH));
        responseGraph_->setBounds(px(kResponseX), px(at_.hero), px(at_.responseW), px(at_.heroH));
        const float x = at_.circuitX;
        if (context_.touch) { // the picture, and under it one row a finger tall
            const float row = finger(), top = at_.hero + at_.heroH - row - 2.0f, middle = top + 0.5f * row;
            circuit_->setBounds(px(x + 8.0f), px(at_.hero + 18.0f), px(at_.circuitW - 16.0f),
                                px(top - at_.hero - 20.0f));
            routing_->setBounds(px(x + 14.0f), px(middle - 11.0f), px(236.0f), px(24.0f));
            link_->setBounds(px(x + 264.0f), px(middle - 10.0f), px(74.0f), px(20.0f));
            balance_->setBounds(px(x + 352.0f), px(middle - 23.0f), px(at_.circuitW - 366.0f), px(46.0f));
        } else {
            circuit_->setBounds(px(x + 8.0f), px(at_.hero + 26.0f), px(at_.circuitW - 16.0f), px(122.0f));
            routing_->setBounds(px(x + 14.0f), px(at_.hero + 154.0f), px(at_.circuitW - 28.0f), px(24.0f));
            balance_->setBounds(px(x + 14.0f), px(at_.hero + 190.0f), px(150.0f), px(46.0f));
            link_->setBounds(px(x + 196.0f), px(at_.hero + 204.0f), px(96.0f), px(20.0f));
        }
        const float top = at_.minis ? kMiniY - 4.0f : at_.line;
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - stationW() * 0.5f, px(top), stationW(),
                                                              px(at_.foot - top));
        showParts();
    }

    float stationsHeight() const override {
        return std::max(px(48.0f), hba::ui::TouchRouter::kSquare) + 2.0f * px(kTabsMargin);
    }
    std::optional<hba::kit::NarrowPicture> narrowPicture(float) const override { return std::nullopt; }
    float sourcesHeight(float width) override {
        return std::max(px(26.0f), hba::ui::TouchRouter::kSquare) * static_cast<float>(sources_->rowsIn(width));
    }
    void placeNarrow(visage::Bounds stations, std::optional<visage::Bounds>,
                     std::optional<visage::Bounds> sources) override {
        constexpr float kMargin = 16.0f;
        at_ = {.tabsX = kMargin, .tabsW = stations.width() / context_.scale - 2.0f * kMargin, .minis = false};
        at_.line = stations.y() / context_.scale + kTabsMargin;
        at_.foot = stations.bottom() / context_.scale - kTabsMargin;
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - stationW() * 0.5f, px(at_.line), stationW(),
                                                              px(at_.foot - at_.line));
        sourcesPlaced_ = sources.has_value();
        if (sources)
            sources_->setBounds(sources->x(), sources->y(), sources->width(), sources->height());
        showParts();
        redraw();
    }

    void tick() override {
        if (context_.browsing >= 0 && static_cast<int>(context_.focus) != context_.browsing)
            context_.browsing = -1;
        const bool browsing = !context_.narrow && context_.browsing >= 0;
        if (browsing != gallery_->isVisible()) {
            if (!browsing &&
                (gallery_->hasKeyboardFocus() ||
                 std::ranges::any_of(gallery_->children(), [](auto* child) { return child->hasKeyboardFocus(); })))
                parent()->requestKeyboardFocus();
            showParts();
            redraw();
        }
        const float k = drawKey();
        if (k != syncedKey_) {
            syncedKey_ = k;
            for (auto* s : stations_)
                s->sync();
        }
        bool moving = false;
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.06f) || moving;
        }
        if (moving || k != drawnKey_ || context_.model.sounding())
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = drawKey();
        if (context_.narrow) {
            drawTabs(canvas);
            return;
        }
        for (const auto& [x, w] : {std::pair{kResponseX, at_.responseW}, std::pair{at_.circuitX, at_.circuitW}})
            panelBackground(canvas, context_, px(x), px(at_.hero), px(w), px(at_.heroH));
        caps(canvas, context_, "CIRCUIT", px(at_.circuitX + 14.0f), px(at_.hero + 10.0f), px(10.0f), 0.5f, 8.5f);

        if (at_.minis)
            drawMinis(canvas);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = stationAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        if (hover_ != -1) {
            hover_ = -1;
            redraw();
        }
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const int st = stationAt(e.position.x, e.position.y);
        if (st >= 0)
            context_.setFocus(kStations[static_cast<std::size_t>(st)].focus);
    }

  private:
    // Where the stage's parts stand, in design pixels.
    struct Places {
        float row = kRowY; // the middle of the filters' buttons and the sources
        float hero = kHeroY, heroH = kHeroH, responseW = kResponseW, circuitX = kResponseX + kResponseW + kPanelGap,
              circuitW = kCircuitW;
        float tabsX = kMarginX, tabsW = kStageW, line = kStationLine, foot = kStationLine + 44.0f;
        bool minis = true; // the stations' pictures, over their line
    };
    float finger() const { return hba::ui::TouchRouter::kSquare / context_.scale; }
    // A deck grown for fingers takes its height from here. The stations' tabs keep a finger's height at the foot, their
    // pictures go, and the response and the circuit have what is left: the circuit is wider, its controls in one row.
    Places places() const {
        Places at;
        if (!context_.touch)
            return at;
        constexpr float kWiderCircuitW = 470.0f;
        at.foot = height() / context_.scale;
        at.line = at.foot - std::max(51.0f, finger());
        at.minis = false;
        // The row over the pictures keeps a finger's square between the top bar's and what the pictures take.
        const float square = hba::ui::TouchRouter::kSquare / context_.scale;
        at.row = std::max(kRowY, 1.5f * square - kTopBarH);
        at.hero = std::max(kHeroY, at.row + 0.48f * square);
        at.heroH = at.line - at.hero - 10.0f;
        at.circuitW = kWiderCircuitW;
        at.responseW = kStageW - kPanelGap - kWiderCircuitW;
        at.circuitX = kResponseX + at.responseW + kPanelGap;
        return at;
    }
    void showParts() {
        const bool wide = !context_.narrow, browsing = wide && context_.browsing >= 0;
        const auto show = [](visage::Frame* frame, bool shown) {
            if (frame->isVisible() != shown)
                frame->setVisible(shown);
        };
        show(selectors_.get(), wide);
        show(gallery_.get(), browsing);
        for (visage::Frame* frame : {static_cast<visage::Frame*>(responseGraph_), static_cast<visage::Frame*>(circuit_),
                                     static_cast<visage::Frame*>(routing_), static_cast<visage::Frame*>(link_),
                                     static_cast<visage::Frame*>(balance_)})
            show(frame, wide && !browsing);
        show(sources_, wide || sourcesPlaced_);
    }

    float stationX(int i) const {
        return px(at_.tabsX + at_.tabsW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }
    float stationW() const { return px(at_.tabsW / static_cast<float>(kStationCount)); }
    int stationAt(float x, float y) const {
        const auto it = std::ranges::find_if(stations_, [x, y](const Hotspot* spot) {
            return x >= spot->x() && x < spot->right() && y >= spot->y() && y < spot->bottom();
        });
        return it == stations_.end() ? -1 : static_cast<int>(it - stations_.begin());
    }

    float drawKey() {
        auto& m = context_.model;
        Key k;
        k(static_cast<double>(context_.focus))(m.wiredKey())(m.sounding() ? 1.0 : 0.0)(pictured_->key());
        for (const auto id :
             {ParamId::f1Model, ParamId::f2Model, ParamId::f1Instrument, ParamId::f2Instrument, ParamId::f1On,
              ParamId::f2On, ParamId::routing, ParamId::link, ParamId::envSource, ParamId::quality, ParamId::limit})
            k(static_cast<double>(m.get(id)));
        // The meters and the follower as they fall after the sound stops, a decibel (and a percent) at a time.
        const auto& v = m.visuals();
        for (const float db : {v.peakDbLeft, v.peakDbRight, v.inPeakDbLeft, v.inPeakDbRight, v.gainReductionDb})
            k(std::round(static_cast<double>(std::max(db, -90.0f))));
        k(std::round(static_cast<double>(v.engine.envLevel) * 100.0));
        return k.asFloat();
    }

    void drawMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const Pictures& p = pictured_->now();
        const float w = stationW() - px(60.0f), h = px(kMiniH);
        const float line = std::max(1.0f, px(1.3f));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float bright = on ? 1.0f : lerp(0.5f, 0.85f, glow_[static_cast<std::size_t>(i)].value);
            const float x = stationX(i) - w * 0.5f, y = px(kMiniY);
            const auto curve = [&](const auto& values, float lo, float hi, unsigned colour) {
                auto& d = minis_[static_cast<std::size_t>(i)];
                const int n = static_cast<int>(values.size());
                if (d.numPoints() != n)
                    d.setNumPoints(n);
                for (int k = 0; k < n; ++k)
                    d[k] = std::clamp(1.0f - (values[static_cast<std::size_t>(k)] - lo) / (hi - lo), 0.02f, 0.98f);
                canvas.setColor(colour);
                canvas.graphLine(d, x, y, w, h, line);
            };
            switch (st.focus) {
            case Focus::filter1:
            case Focus::filter2: {
                const int f = st.focus == Focus::filter1 ? 0 : 1;
                const auto fi = static_cast<std::size_t>(f);
                const float a = (p.on[fi] ? 0.9f : 0.3f) * bright;
                if (p.hasResponse[fi])
                    curve(p.filter[fi][static_cast<std::size_t>(p.channelOf(f))], kFloorDb, kCeilingDb,
                          hba::ui::colour::withAlpha(filterColour(f), a));
                break;
            }
            case Focus::circuit:
                if (p.drawable[0])
                    curve(p.total[0], kFloorDb, kCeilingDb, t.inkA(0.85f * bright));
                break;
            case Focus::follow:
                curve(m.visuals().envHistory, -0.05f, 1.05f, hba::ui::colour::withAlpha(t.accent, 0.9f * bright));
                break;
            case Focus::output: {
                const auto& v = m.visuals();
                const auto bar = [&](float db, float row, unsigned colour) {
                    const float u = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
                    canvas.setColor(t.inkA(0.10f));
                    canvas.rectangle(x, y + row, w, px(3.0f));
                    canvas.setColor(colour);
                    canvas.rectangle(x, y + row, w * u, px(3.0f));
                };
                bar(std::max(v.inPeakDbLeft, v.inPeakDbRight), h * 0.25f, t.inkA(0.6f * bright));
                bar(std::max(v.peakDbLeft, v.peakDbRight), h * 0.62f,
                    hba::ui::colour::withAlpha(t.accent, 0.9f * bright));
                break;
            }
            default:
                break;
            }
        }
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float y = px(at_.line);
        hline(canvas, px(kMarginX), y, px(kStageW), 1.0f, t.inkA(0.08f));
        const float colW = stationW();
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float glow = glow_[static_cast<std::size_t>(i)].value;
            const float cx = stationX(i);
            if (on) {
                canvas.setColor(st.focus == Focus::filter2 ? filterColour(1) : t.accent);
                canvas.rectangle(cx - colW * 0.36f, y - px(1.0f), colW * 0.72f, px(2.0f));
            }
            text(canvas, context_, st.name, cx - colW * 0.5f, y + px(7.0f), colW, px(16.0f), 11.2f,
                 on ? 0.98f : lerp(0.58f, 0.88f, glow), on ? Weight::semibold : Weight::medium, visage::Font::kCenter);
            text(canvas, context_, stationValue(context_, st.focus), cx - colW * 0.5f, y + px(24.0f), colW, px(14.0f),
                 9.5f, on ? 0.72f : 0.40f, Weight::regular, visage::Font::kCenter);
        }
    }

    // A narrow window's tabs: each its name and what it is set to, the open one lit.
    void drawTabs(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float w = stationW() - px(4.0f), top = px(at_.line), h = px(at_.foot - at_.line);
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const unsigned light = st.focus == Focus::filter2 ? filterColour(1) : t.accent;
            const float x = stationX(i) - 0.5f * w, middle = top + 0.5f * h;
            if (on) {
                canvas.setColor(hba::ui::colour::withAlpha(light, 0.12f));
                canvas.roundedRectangle(x, top, w, h, px(5.0f));
                canvas.setColor(light);
                canvas.rectangle(x + px(6.0f), top + h - px(2.0f), w - px(12.0f), px(2.0f));
            }
            const auto line = [&](const std::string& words, float y, float size, float alpha, Weight weight) {
                text(canvas, context_, hba::kit::fitText(context_, words, w - px(8.0f), size, weight), x + px(4.0f), y,
                     w - px(8.0f), px(size + 5.0f), size, alpha, weight, visage::Font::kCenter);
            };
            line(st.name, middle - px(16.0f), 11.2f, on ? 0.98f : 0.68f, on ? Weight::semibold : Weight::medium);
            line(stationBrief(context_, st.focus), middle + px(0.5f), 9.5f, on ? 0.76f : 0.46f, Weight::regular);
        }
    }

    std::shared_ptr<Pictured> pictured_;
    ResponsePicture response_;
    std::unique_ptr<Panel> selectors_ = makeSelectors(context_), gallery_ = makeGallery(context_);
    Graph* responseGraph_ = nullptr;
    CircuitPicture* circuit_ = nullptr;
    hba::kit::TokenRow* routing_ = nullptr;
    hba::kit::Tape* balance_ = nullptr;
    hba::kit::Toggle* link_ = nullptr;
    hba::kit::SourceStrip* sources_ = nullptr;
    std::vector<Hotspot*> stations_;
    Places at_{};
    bool sourcesPlaced_ = false;
    float syncedKey_ = -1.0f;
    std::array<Smooth, kStationCount> glow_{};
    std::array<visage::GraphData, kStationCount> minis_{};
    int hover_ = -1;
    float drawnKey_ = -1.0f;
};

} // namespace

std::unique_ptr<visage::Frame> makeCircuitPicture(Context& context, std::shared_ptr<Pictured> pictured) {
    return std::make_unique<CircuitPicture>(context, std::move(pictured));
}

std::unique_ptr<Panel> makeStage(Context& context, std::shared_ptr<Pictured> pictured) {
    return std::make_unique<Stage>(context, std::move(pictured));
}

} // namespace dp::ui
