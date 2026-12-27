// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"
#include "pictures.h"

#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace xd::ui {

namespace {

using hba::kit::Graph;
using hba::kit::Hotspot;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kHeroY = 50.0f, kHeroH = 284.0f;
constexpr float kLinksW = 806.0f;
constexpr float kCurveX = kMarginX + kLinksW + 22.0f;
constexpr float kCurveW = kMarginX + kStageW - kCurveX;
constexpr float kStationLine = 348.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Links", Focus::links},
    {"Bands", Focus::bands},
    {"Curve", Focus::curve},
    {"Follow", Focus::follow},
    {"Output", Focus::output},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    const auto value = [&m](ParamId id) { return m.format(id, m.get(id)); };
    switch (f) {
    case Focus::links:
        return m.get(ParamId::solo) > 0.f ? "Solo    " + choiceText(ctx, ParamId::solo)
                                          : "Trio    " + pct(m.get(ParamId::trio));
    case Focus::bands:
        return "Wet    " + pct(m.get(ParamId::lowWet)) + "   " + pct(m.get(ParamId::midWet)) + "   " +
               pct(m.get(ParamId::highWet));
    case Focus::curve:
        return choiceText(ctx, ParamId::shape) + "   /   " + value(ParamId::drive);
    case Focus::follow:
        return choiceText(ctx, ParamId::envSource) + "  " + m.format(ParamId::envSens, m.get(ParamId::envSens));
    case Focus::output:
        return (m.get(ParamId::solo) > 0.5f ? std::string("Solo") : pct(m.get(ParamId::mix)) + " mix") + "  " +
               value(ParamId::outputGain);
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

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx) : Panel(ctx) {
        setName("Stage");
        for (std::size_t i = 0; i < choices::shape.size(); ++i) {
            shapes_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, i] {
                    const bool selected = static_cast<int>(ctx.model.get(ParamId::shape)) == static_cast<int>(i);
                    return std::string(choices::shape[i]) + " shape" + (selected ? ", selected" : "");
                },
                [this, i] { selectShape(i); }));
            shapes_.back()->setRow(&shapes_);
            icons_[i].setNumPoints(65);
        }
        links_ = &add<Graph>(ctx);
        linksGraph(ctx, *links_);
        constexpr std::array labelsForBands{"LOW", "MID", "HIGH"};
        for (std::size_t i = 0; i < bandButtons_.size(); ++i) {
            bandButtons_[i] = &add<hba::kit::TextButton>(
                ctx, labelsForBands[i],
                [&ctx, i] {
                    auto& m = ctx.model;
                    const float band = static_cast<float>(i + 1);
                    const auto id = ParamId::solo;
                    m.begin(id);
                    m.set(id, m.get(id) == band ? 0.f : band);
                    m.end(id);
                },
                10.f);
            bandButtons_[i]->setActive(true);
            bandButtons_[i]->setOnRightClick([&ctx, this, i] {
                hba::kit::showControlMenu(ctx, *bandButtons_[i], static_cast<int>(ParamId::solo), {px(30), px(10)});
            });
        }
        splits_ = &add<Graph>(ctx);
        crossoverGraph(ctx, *splits_);
        transfer_ = &add<Graph>(ctx);
        transferGraph(ctx, *transfer_, true);
        solo_ = &add<hba::kit::TokenRow>(ctx, ParamId::solo, 11.0f, 20.0f, 24.0f);
        monitor_ = &add<hba::kit::TokenRow>(ctx, ParamId::monitor, 12.f, 23.f, 26.f);
        monitor_->setRelevant([&ctx] { return ctx.model.get(ParamId::solo) < .5f; });
        constexpr std::array ids{ParamId::drive,  ParamId::fold, ParamId::bias,   ParamId::trio,
                                 ParamId::spread, ParamId::mix,  ParamId::lowWet, ParamId::lowFeed};
        constexpr std::array labels{"DRIVE", "FOLD", "BIAS", "TRIO", "SPREAD", "MIX", "LOW WET", "LOW FEED"};
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto id = ids[i];
            auto& tape = add<hba::kit::Tape>(ctx, id, labels[i]);
            tape.setCompact(true);
            tape.setLive([&ctx, id] { return ctx.model.played(static_cast<int>(id)); });
            if (id == ParamId::trio || id == ParamId::mix || id == ParamId::spread)
                tape.setRelevant([&ctx] { return ctx.model.get(ParamId::solo) < 0.5f; });
            tapes_[i] = &tape;
            if (i >= 6)
                tape.setVisible(false);
        }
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
                [&ctx, st] { ctx.openStation(st.focus); }));
            stations_.back()->setRow(&stations_);
        }
    }

    void resized() override {
        links_->setBounds(px(kMarginX), px(kHeroY), px(kLinksW), px(126));
        for (std::size_t i = 0; i < bandButtons_.size(); ++i)
            bandButtons_[i]->setBounds(px(kMarginX + 48 + (kLinksW - 96) * static_cast<float>(i) * .5f - 30),
                                       px(kHeroY + 96), px(60), px(24));
        splits_->setBounds(px(kMarginX), px(kHeroY + 126), px(kLinksW), px(116));
        transfer_->setBounds(px(kCurveX), px(kHeroY), px(kCurveW), px(94));
        solo_->setBounds(px(kMarginX + 87), px(kHeroY + kHeroH - 32), px(kLinksW - 92), px(24));
        monitor_->setBounds(px(kCurveX + 111), px(kHeroY + kHeroH - 33), px(kCurveW - 111), px(26));
        for (std::size_t i = 0; i < tapes_.size(); ++i) {
            const auto cell = i < 6 ? i : i - 5;
            const float x = kCurveX + 8 + static_cast<float>(cell % 2) * 0.5f * kCurveW;
            const float y = kHeroY + 94 + static_cast<float>(cell / 2) * 51;
            tapes_[i]->setBounds(px(x), px(y), px(kCurveW * 0.5f - 18), px(46));
        }
        for (std::size_t i = 0; i < shapes_.size(); ++i)
            shapes_[i]->setBounds(px(kMarginX + static_cast<float>(i) * 99), px(6), px(97), px(38));
        sources_->setBounds(px(560.0f), px(12.0f), px(660.0f), px(26.0f));
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - colW * 0.5f, px(kStationLine), colW,
                                                              px(55));
    }

    void tick() override {
        const float k = drawKey();
        if (k != syncedKey_) {
            syncedKey_ = k;
            const bool draw = isDrawingShape(context_);
            tapes_[1]->setVisible(!draw);
            tapes_[2]->setVisible(!draw);
            tapes_[6]->setVisible(draw);
            tapes_[7]->setVisible(draw);
            for (auto* s : stations_)
                s->sync();
            for (auto* s : shapes_)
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
        panelBackground(canvas, context_, px(kMarginX), px(kHeroY), px(kLinksW), px(kHeroH));
        hline(canvas, px(kMarginX + 12), px(kHeroY + kHeroH - 40), px(kLinksW - 24), 1.0f, context_.theme.inkA(0.08f));
        const bool solo = context_.model.get(ParamId::solo) > 0.5f;
        caps(canvas, context_, solo ? "SOLO" : "LISTEN", px(kMarginX + 15), px(kHeroY + kHeroH - 25), px(10),
             solo ? 1.0f : 0.68f, 9.0f, visage::Font::kLeft, px(70), solo ? context_.theme.accent : context_.theme.ink);
        drawShapes(canvas);
        const bool listen = !solo && context_.model.get(ParamId::monitor) > .5f;
        if (listen) {
            canvas.setColor(context_.theme.accentA(.10f));
            canvas.roundedRectangle(px(kCurveX), px(kHeroY + kHeroH - 39), px(kCurveW), px(39), px(5));
        }
        caps(canvas, context_, solo ? "AFTER SOLO" : "MONITOR", px(kCurveX + 8), px(kHeroY + kHeroH - 25), px(10),
             listen ? 1.f : .68f, 9.f, visage::Font::kLeft, px(98),
             listen ? context_.theme.accent : context_.theme.ink);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int shape = shapeAt(e.position.x, e.position.y);
        if (shape != hoveredShape_) {
            hoveredShape_ = shape;
            setCursorStyle(shape >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
        const int h = stationAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        if (hoveredShape_ != -1) {
            hoveredShape_ = -1;
            setCursorStyle(visage::MouseCursor::Arrow);
            redraw();
        }
        if (hover_ != -1) {
            hover_ = -1;
            redraw();
        }
    }
    void mouseDown(const visage::MouseEvent& e) override {
        const int shape = shapeAt(e.position.x, e.position.y);
        if (shape >= 0 && e.shouldTriggerPopup()) {
            hba::kit::showControlMenu(context_, *this, static_cast<int>(ParamId::shape), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        if (shape >= 0) {
            selectShape(static_cast<std::size_t>(shape));
            return;
        }
        const int st = stationAt(e.position.x, e.position.y);
        if (st >= 0)
            context_.openStation(kStations[static_cast<std::size_t>(st)].focus);
    }

  private:
    void selectShape(std::size_t i) {
        auto& m = context_.model;
        const auto id = ParamId::shape;
        if (m.get(id) != static_cast<float>(i)) {
            m.begin(id);
            m.set(id, static_cast<float>(i));
            m.end(id);
        }
        context_.setFocus(Focus::curve);
        redraw();
    }

    int shapeAt(float x, float y) const {
        for (std::size_t i = 0; i < shapes_.size(); ++i) {
            const auto& hit = *shapes_[i];
            if (x >= hit.x() && x < hit.x() + hit.width() && y >= hit.y() && y < hit.y() + hit.height())
                return static_cast<int>(i);
        }
        return -1;
    }

    void drawShapes(visage::Canvas& c) {
        const auto& t = context_.theme;
        auto p = context_.model.restParams();
        const int chosen = p.choice(ParamId::shape);
        for (std::size_t i = 0; i < shapes_.size(); ++i) {
            const auto& button = *shapes_[i];
            const float x = button.x(), y = button.y();
            const bool on = chosen == static_cast<int>(i);
            const bool hot = hoveredShape_ == static_cast<int>(i);
            const unsigned color = on ? t.accent : t.ink;
            if (on || hot) {
                c.setColor(on ? t.accentA(.1f) : t.inkA(.055f));
                c.roundedRectangle(x, y, button.width(), button.height(), px(6));
            }
            // A recognisable swatch for each law, independent of the common gain and colour controls.
            p[ParamId::shape] = static_cast<float>(i);
            p[ParamId::edge] = .25f;
            p[ParamId::fold] = p[ParamId::bias] = 0;
            const auto shape = Circuit(p).shape;
            auto& curve = icons_[i];
            const double reach = i == static_cast<std::size_t>(Shape::draw) ? 1.0 : 3.5;
            for (int j = 0; j < curve.numPoints(); ++j)
                curve[j] = .5f - .46f * static_cast<float>(shape(reach * (static_cast<double>(j) / 32 - 1)));
            c.setColor(hba::ui::colour::withAlpha(color, on || hot ? 1.f : .65f));
            c.graphLine(curve, x + px(6), y + px(8), px(27), px(22), px(1.45f));
            text(c, context_, std::string(choices::shape[i]), x + px(39), y, button.width() - px(40), button.height(),
                 11.1f, on || hot ? 1.f : .78f, on ? Weight::semibold : Weight::medium, visage::Font::kLeft, color);
        }
    }

    float stationX(int i) const {
        return px(kMarginX + kStageW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }
    int stationAt(float x, float y) const {
        if (y < px(kStationLine) || y > px(kStationLine + 55))
            return -1;
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const int i = static_cast<int>(std::floor((x - px(kMarginX)) / colW));
        return i >= 0 && i < kStationCount ? i : -1;
    }

    float drawKey() {
        auto& m = context_.model;
        Key k;
        k(static_cast<double>(context_.focus))(pictureKey(context_));
        for (const auto id : {ParamId::monitor, ParamId::envSens, ParamId::envSource, ParamId::outputGain,
                              ParamId::quality, ParamId::limit})
            k(m.get(id));
        // The meters and the follower as they fall after the sound stops, a decibel (and a percent) at a time.
        const auto& v = m.visuals();
        for (const float db : {v.peakDbLeft, v.peakDbRight, v.inPeakDbLeft, v.inPeakDbRight, v.gainReductionDb})
            k(std::round(static_cast<double>(std::max(db, -90.0f))));
        k(std::round(static_cast<double>(v.engine.envLevel) * 100.0));
        return k.asFloat();
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float y = px(kStationLine);
        hline(canvas, px(kMarginX), y, px(kStageW), 1.0f, t.inkA(0.08f));
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float glow = glow_[static_cast<std::size_t>(i)].value;
            const float cx = stationX(i);
            if (on || glow > 0) {
                canvas.setColor(on ? t.accentA(.085f) : t.inkA(.04f * glow));
                canvas.roundedRectangle(cx - colW * .5f + px(4), y + px(4), colW - px(8), px(48), px(6));
            }
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(cx - colW * .35f, y, colW * .7f, px(2));
            }
            text(canvas, context_, st.name, cx - colW * 0.5f, y + px(10), colW, px(17), 13.f,
                 on ? 0.98f : lerp(0.68f, 0.90f, glow), on ? Weight::semibold : Weight::medium, visage::Font::kCenter,
                 on ? t.accent : t.ink);
            text(canvas, context_, stationValue(context_, st.focus), cx - colW * 0.5f, y + px(29), colW, px(15), 10.8f,
                 on ? 0.78f : 0.58f, Weight::regular, visage::Font::kCenter);
        }
    }

    std::array<hba::kit::TextButton*, 3> bandButtons_{};
    Graph* links_ = nullptr;
    Graph* splits_ = nullptr;
    Graph* transfer_ = nullptr;
    hba::kit::TokenRow* monitor_ = nullptr;
    hba::kit::TokenRow* solo_ = nullptr;
    std::array<hba::kit::Tape*, 8> tapes_{};
    hba::kit::SourceStrip* sources_ = nullptr;
    std::vector<Hotspot*> stations_, shapes_;
    std::array<visage::GraphData, choices::shape.size()> icons_{};
    int hoveredShape_ = -1;
    float syncedKey_ = -1.0f;
    std::array<Smooth, kStationCount> glow_{};
    int hover_ = -1;
    float drawnKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace xd::ui
