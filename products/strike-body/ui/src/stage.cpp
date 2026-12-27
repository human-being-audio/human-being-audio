// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The stage: the hit's anatomy. Frequency over time, where every layer is where you hear it:
// - the ground is the hit as the engine renders it from the parameters as set, measured (sb/anatomy.h): its
//   energy cell by cell, the layer in focus in the light;
// - over it, the lines the formulas draw (the body's falling pitch, the shell's modes fading at their own rates,
//   the wire's band, the click's flash), with handles on them: drag the body's end for its note and decay, its
//   start for the drop, the shell's root for its tune and decay, the wire's band for its tone and length;
// - at the right, the layers' first 12 ms in lanes of their own, with the body's zero crossings drawn through
//   all of them: drag the shell's or the wire's lane to line it up, and the sum shows what that does;
// - along the bottom, the stations that open each part's page, and the corner that hands the hit to the host.
#include "panels.h"
#include "played.h"

#include "sb/anatomy.h"
#include "sb/formulas.h"

#include <hba/core/note_name.h>
#include <hba/core/value_text.h>
#include <hba/kit/graph.h>
#include <hba/kit/hit.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>
#include <hba/kit/play.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace sb::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::GridLine;

// The geometry, in design pixels of the 411-high stage.
constexpr float kAnatX = 60.0f, kAnatY = 52.0f, kAnatW = 820.0f, kAnatH = 292.0f;
constexpr float kLanesX = 912.0f, kLanesY = 52.0f, kLanesW = 308.0f, kLanesH = 292.0f;
constexpr float kStationY = 356.0f, kStationH = 48.0f, kStationW = 900.0f;
constexpr float kFloorDb = -60.0f; // what the picture shows: 60 dB under the hit's loudest

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{{"Play", Focus::play},
                                                        {"Body", Focus::body},
                                                        {"Shell", Focus::shell},
                                                        {"Wire", Focus::wire},
                                                        {"Strike", Focus::strike},
                                                        {"Punch", Focus::punch},
                                                        {"Drive", Focus::drive},
                                                        {"Output", Focus::output}}};

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

// What each station is doing, in a few words.
std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::play:
        return choiceOf(ctx, ParamId::chokeMode);
    case Focus::body:
        return m.format(ParamId::bodyHz, m.get(ParamId::bodyHz));
    case Focus::shell:
        return choiceOf(ctx, ParamId::shellModel);
    case Focus::wire:
        return choiceOf(ctx, ParamId::wireColor);
    case Focus::strike:
        return m.get(ParamId::clapHands) > 0.0f ? choiceOf(ctx, ParamId::clapHands) + " hands"
                                                : m.format(ParamId::widthTime, m.get(ParamId::widthTime));
    case Focus::punch:
        return m.format(ParamId::disperserAmt, m.get(ParamId::disperserAmt));
    case Focus::drive:
        return choiceOf(ctx, ParamId::driveModel);
    case Focus::output:
        return m.format(ParamId::outputDb, m.get(ParamId::outputDb));
    default:
        return {};
    }
}

// A level in dB above the floor as an opacity, 0..1.
float presence(double db) {
    const double t = std::clamp((db - kFloorDb) / -kFloorDb, 0.0, 1.0);
    return static_cast<float>(std::pow(t, 1.4));
}

// The articulation the lines show: the one sounding, or Main at rest (the anatomy is rendered as Main).
Articulation artOf(Context& ctx, bool played) {
    const auto& v = ctx.model.visuals();
    return played ? static_cast<Articulation>(std::clamp(v.lastArticulation, 0, 3)) : Articulation::main;
}

Params paramsOf(const std::array<float, kParamCount>& values) {
    Params p = Params::defaults();
    p.values = values;
    return p;
}

float valueOf(const std::array<float, kParamCount>& v, ParamId id) { return v[static_cast<std::size_t>(id)]; }

float wireEndMs(const std::array<float, kParamCount>& v) {
    return valueOf(v, ParamId::wireDecay) + static_cast<float>(clapOf(paramsOf(v)).tailMs());
}

// The time axis: long enough for the longest layer as played, in the kit's steps (so it doesn't shift under a drag).
float axisSeconds(const std::array<float, kParamCount>& v) {
    return hba::kit::hit::axisSeconds(
        std::max({valueOf(v, ParamId::bodyDecay), valueOf(v, ParamId::shellDecay), wireEndMs(v)}) * 0.001f * 1.08f);
}

using hba::kit::hit::dbText;
using hba::kit::hit::hzText;
using hba::kit::hit::timeLines;
using hba::kit::hit::timeText;

// What is in focus: the layer whose page is open, or whose station the pointer is over; else the whole hit.
Anatomy::Layer layerFor(Focus f) {
    switch (f) {
    case Focus::body:
        return Anatomy::body;
    case Focus::shell:
        return Anatomy::shell;
    case Focus::wire:
    case Focus::strike:
        return Anatomy::wire;
    default:
        return Anatomy::sum;
    }
}

// The layers' first 12 ms, one lane each (the sum on top), with the body's zero crossings through all of them.
// Drag the shell's or the wire's lane sideways to move it against the body: the gesture is its offset.
class Lanes final : public visage::Frame, public Live {
  public:
    explicit Lanes(Context& ctx) : ctx_(ctx) {
        setName("Layer alignment");
        ctx_.live.push_back(this);
    }
    ~Lanes() override {
        if (dragging_ >= 0)
            ctx_.model.end(param(dragging_));
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (!isDrawing())
            return;
        const auto anatomy = ctx_.model.anatomy();
        const std::uint64_t key = anatomy ? anatomy->key : 0;
        if (key != renderedKey_ || anatomy != anatomy_) { // a new render, with the offsets it was made with
            renderedKey_ = key;
            anatomy_ = anatomy;
            renderedShell_ = anatomy ? anatomy->shellOffsetMs : ctx_.model.get(ParamId::shellOffsetMs);
            renderedWire_ = anatomy ? anatomy->wireOffsetMs : ctx_.model.get(ParamId::wireOffsetMs);
            redraw();
        }
        const float drawKey = ctx_.model.get(ParamId::shellOffsetMs) * 7.0f + ctx_.model.get(ParamId::wireOffsetMs) +
                              ctx_.model.get(ParamId::shellInvert) * 3.0f + ctx_.model.get(ParamId::wireInvert) * 5.0f +
                              ctx_.model.visuals().phaseLockPct * 0.01f + static_cast<float>(hover_) * 11.0f +
                              static_cast<float>(dragging_) * 17.0f;
        if (drawKey != drawnKey_) {
            drawnKey_ = drawKey;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float w = width(), laneH = laneHeight(), x0 = labelW();
        const float plotW = w - x0;
        caps(canvas, ctx_, "Line them up  \xc2\xb7  first 12 ms", 0.0f, ctx_.px(2.0f), ctx_.px(12.0f), 0.42f);
        const auto& v = ctx_.model.visuals();
        char lock[32];
        std::snprintf(lock, sizeof lock, "Lock %d%%", static_cast<int>(std::lround(v.phaseLockPct)));
        hba::kit::text(canvas, ctx_, lock, x0, 0.0f, plotW, ctx_.px(16.0f), 11.0f, v.triggerCount > 0 ? 0.8f : 0.35f,
                       Weight::medium, visage::Font::kRight);
        if (!anatomy_) {
            hba::kit::text(canvas, ctx_, "Rendering", x0, laneTop(1), plotW, laneH, 11.0f, 0.3f);
            return;
        }
        const auto& a = *anatomy_;
        // The body's zero crossings, through every lane: the grid the other layers lock to.
        const auto& body = a.onset[Anatomy::body];
        canvas.setColor(t.inkA(0.09f));
        for (std::size_t i = 1; i < body.size(); ++i)
            if ((body[i - 1] < 0.0f) != (body[i] < 0.0f))
                canvas.rectangle(x0 + plotW * static_cast<float>(i) / static_cast<float>(body.size() - 1), laneTop(0),
                                 std::max(1.0f, ctx_.px(1.0f)), laneTop(4) - laneTop(0));
        struct Row {
            Anatomy::Layer layer;
            const char* name;
            float shiftMs; // how far it has moved since the render
        };
        const std::array<Row, 4> rows{
            {{Anatomy::sum, "Sum", 0.0f},
             {Anatomy::body, "Body", 0.0f},
             {Anatomy::shell, "Shell", ctx_.model.get(ParamId::shellOffsetMs) - renderedShell_},
             {Anatomy::wire, "Wire", ctx_.model.get(ParamId::wireOffsetMs) - renderedWire_}}};
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const auto& row = rows[r];
            const float y = laneTop(static_cast<int>(r)), mid = y + laneH * 0.5f;
            const bool draggable = r >= 2;
            const bool lit = static_cast<int>(r) == hover_ || static_cast<int>(r) == dragging_;
            caps(canvas, ctx_, row.name, 0.0f, mid - ctx_.px(6.0f), ctx_.px(12.0f), lit ? 0.8f : 0.42f);
            hline(canvas, x0, mid, plotW, std::max(1.0f, ctx_.px(1.0f)), t.inkA(0.07f));
            const auto& wave = a.onset[static_cast<std::size_t>(row.layer)];
            const float shift = row.shiftMs / Anatomy::kOnsetMs * plotW;
            visage::Path path;
            bool first = true;
            for (std::size_t i = 0; i < wave.size(); ++i) {
                const float px = x0 + plotW * static_cast<float>(i) / static_cast<float>(wave.size() - 1) + shift;
                if (px < x0 || px > w)
                    continue;
                const float py = mid - std::clamp(wave[i], -1.0f, 1.0f) * laneH * 0.46f;
                if (first)
                    path.moveTo(px, py);
                else
                    path.lineTo(px, py);
                first = false;
            }
            const bool sum = row.layer == Anatomy::sum;
            canvas.setColor(sum ? t.accent : t.inkA(lit ? 0.95f : (draggable ? 0.7f : 0.55f)));
            canvas.stroke(path, 0.0f, 0.0f, w, height(), std::max(1.0f, ctx_.px(sum ? 1.6f : 1.2f)),
                          visage::Path::Join::Round, visage::Path::EndCap::Round);
            if (draggable && lit) {
                // Peaks on the body's crossings add; against them they cancel. Drag to move this layer.
                const ParamId id = param(static_cast<int>(r));
                hba::kit::text(canvas, ctx_, "drag to move  " + ctx_.model.format(id, ctx_.model.get(id)), x0, y,
                               plotW - ctx_.px(4.0f), ctx_.px(16.0f), 10.5f, 0.7f, Weight::regular,
                               visage::Font::kRight);
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int row = rowAt(e.position.y);
        if (row != hover_) {
            hover_ = row;
            setCursorStyle(row >= 2 ? visage::MouseCursor::HorizontalResize : visage::MouseCursor::Arrow);
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        setCursorStyle(visage::MouseCursor::Arrow);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragging_ >= 0 || pressed_ >= 0)
            return; // the first button's release ends it
        const int row = rowAt(e.position.y);
        if (row < 2)
            return;
        if (e.isRightButton() || e.shouldTriggerPopup()) {
            hba::kit::showControlMenu(ctx_, *this, static_cast<int>(param(row)), e.position);
            return;
        }
        pressed_ = row;
        button_ = e.button_id;
        pressX_ = lastX_ = e.position.x;
        value_ = ctx_.model.get(param(row));
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (pressed_ < 0)
            return;
        const float dx = e.position.x - pressX_;
        if (dragging_ < 0) {
            if (std::abs(dx) < ctx_.px(3.0f))
                return; // a click alone opens no gesture and leaves no undo step
            ctx_.settle(static_cast<int>(param(pressed_)));
            ctx_.model.begin(param(pressed_));
            dragging_ = pressed_;
        }
        // Each move by its own travel (Shift for a tenth), so holding Shift mid-drag slows it from where it is.
        const float fine = e.isShiftDown() ? 0.1f : 1.0f;
        const auto& s = spec(param(dragging_));
        value_ += (e.position.x - lastX_) * fine / (width() - labelW()) * Anatomy::kOnsetMs;
        lastX_ = e.position.x;
        ctx_.model.set(param(dragging_), std::clamp(value_, s.min, s.max));
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (pressed_ < 0 || (e.button_id != button_ && !e.isCancelled()))
            return;
        if (dragging_ >= 0)
            ctx_.model.end(param(dragging_));
        dragging_ = pressed_ = -1;
        redraw();
    }

  private:
    static ParamId param(int row) { return row == 2 ? ParamId::shellOffsetMs : ParamId::wireOffsetMs; }
    float labelW() const { return ctx_.px(52.0f); }
    float laneTop(int row) const { return ctx_.px(24.0f) + laneHeight() * static_cast<float>(row); }
    float laneHeight() const { return (height() - ctx_.px(28.0f)) / 4.0f; }
    int rowAt(float y) const {
        const int row = static_cast<int>(std::floor((y - laneTop(0)) / laneHeight()));
        return row >= 0 && row < 4 ? row : -1;
    }

    Context& ctx_;
    std::shared_ptr<const Anatomy> anatomy_;
    std::uint64_t renderedKey_ = ~0ull;
    float renderedShell_ = 0.0f, renderedWire_ = 0.0f;
    float drawnKey_ = -1.0f;
    int hover_ = -1, pressed_ = -1, dragging_ = -1;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    float pressX_ = 0.0f, lastX_ = 0.0f, value_ = 0.0f;
};

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), sources_(add<hba::kit::SourceStrip>(
                          ctx, std::vector<int>{static_cast<int>(ModSource::env1), static_cast<int>(ModSource::env2),
                                                static_cast<int>(ModSource::lfo), static_cast<int>(ModSource::velocity),
                                                static_cast<int>(ModSource::note), static_cast<int>(ModSource::random),
                                                static_cast<int>(ModSource::wheel), hba::kit::kNoSource})),
          strike_(add<hba::kit::TextButton>(
              ctx, "Strike", [&ctx] { ctx.model.triggerAudition(Articulation::main, kShownVelocity); }, 12.5f)),
          ground_(add<hba::kit::hit::Layer>(
              ctx, [this](visage::Canvas& canvas) { paintGround(canvas, anatomy_); },
              [this] {
                  const auto a = context_.model.anatomy();
                  return static_cast<float>(focusLayer()) * 13.0f + axisNow() * 101.0f +
                         (a ? static_cast<float>(a->key % 1000003u) : -1.0f);
              })),
          anatomy_(add<Graph>(ctx)), playhead_(add<hba::kit::hit::Playhead>(
                                         ctx, anatomy_, [this] { return axisNow(); },
                                         [&ctx] {
                                             const auto& v = ctx.model.visuals(); // the engine's own clock
                                             return v.active ? v.sinceHit : -1.0f;
                                         })),
          lanes_(add<Lanes>(ctx)), autoAlign_(add<hba::kit::TextButton>(
                                       ctx, "Auto-align", [&ctx] { ctx.model.runAutoAlign(); }, 11.0f)),
          out_(add<hba::kit::DragOut>(
              ctx, "WAV",
              [&ctx] {
                  hba::kit::DragOut::Status s;
                  const auto state = ctx.model.bounceState();
                  s.ready = state == BounceState::ready;
                  s.working = state == BounceState::rendering;
                  s.failed = state == BounceState::failed;
                  return s;
              },
              [&ctx] { ctx.model.startBounce(); }, [&ctx] { ctx.model.dragBouncedWav(); })) {
        setName("Stage");
        strike_.setActive(true);
        buildAnatomy();
    }

    void resized() override {
        sources_.setBounds(px(900.0f), px(14.0f), px(340.0f), px(26.0f));
        strike_.setBounds(px(kAnatX - 6.0f), px(14.0f), px(64.0f), px(26.0f));
        ground_.setBounds(px(kAnatX), px(kAnatY), px(kAnatW), px(kAnatH));
        anatomy_.setBounds(px(kAnatX), px(kAnatY), px(kAnatW), px(kAnatH));
        playhead_.setBounds(px(kAnatX), px(kAnatY), px(kAnatW), px(kAnatH));
        lanes_.setBounds(px(kLanesX), px(kLanesY), px(kLanesW), px(kLanesH - 26.0f));
        autoAlign_.setBounds(px(kLanesX + kLanesW - 90.0f), px(kLanesY + kLanesH - 22.0f), px(90.0f), px(20.0f));
        out_.setBounds(px(1040.0f), px(kStationY + 8.0f), px(180.0f), px(32.0f));
    }

    void tick() override {
        bool moving = false;
        for (std::size_t i = 0; i < stations_.size(); ++i) {
            stations_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = stations_[i].step(context_.dt, 0.05f) || moving;
        }
        const auto& v = context_.model.visuals();
        float key = static_cast<float>(context_.focus) * 7.0f + static_cast<float>(v.triggerCount) * 0.37f +
                    v.lastFundamentalHz * 0.001f + v.lastVelocity * 3.0f;
        for (ParamId id :
             {ParamId::chokeMode, ParamId::bodyHz, ParamId::shellModel, ParamId::wireColor, ParamId::disperserAmt,
              ParamId::driveModel, ParamId::outputDb, ParamId::clapHands, ParamId::widthTime})
            key += context_.model.get(id) * (static_cast<float>(id) + 1.0f);
        if (moving || key != key_)
            redraw();
        key_ = key;
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        canvas.setColor(visage::Brush::radial(visage::Gradient(t.accentA(0.05f), t.accentA(0.0f)),
                                              {px(kAnatX + kAnatW * 0.3f), px(kAnatY + kAnatH * 0.6f)},
                                              px(kAnatW * 0.6f), px(kAnatH * 1.2f)));
        canvas.rectangle(0.0f, 0.0f, width(), height());
        drawReadout(canvas);
        caps(canvas, context_, "Motion", px(900.0f) - px(70.0f), px(21.0f), px(12.0f), 0.42f);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int at = stationAt(e.position.x, e.position.y);
        if (at != hover_) {
            hover_ = at;
            setCursorStyle(at >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int at = stationAt(e.position.x, e.position.y);
        if (at >= 0)
            context_.openStation(kStations[static_cast<std::size_t>(at)].focus);
    }

  private:
    // The layer in focus: the station under the pointer, or the page that is open.
    Anatomy::Layer focusLayer() const {
        if (hover_ >= 0)
            return layerFor(kStations[static_cast<std::size_t>(hover_)].focus);
        return layerFor(context_.focus);
    }

    // The handles sit on the lines the formulas draw, at the values as played; a drag stores the value that
    // plays where the pointer is (Tight's scaling of the decays, Punch's and Metal's offsets taken out).
    void buildAnatomy() {
        auto& g = anatomy_;
        auto& ctx = context_;
        g.setInsets(40.0f, 22.0f, 6.0f, 18.0f);
        g.plotOnly = true;
        g.animate = [this] { return context_.model.sounding(); };
        g.watch = [this] {
            float key = static_cast<float>(focusLayer()) * 13.0f;
            for (const auto& s : kParams)
                key += context_.model.get(s.id) * (static_cast<float>(s.id) * 0.37f + 1.0f);
            return key;
        };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paintLines(canvas, graph); };
        g.describe = [this](visage::Point u) { return describeAt(u); };

        const Axis hz{Anatomy::kLowHz, Anatomy::kHighHz, true};
        // The time axis comes from the next hit's values (not the last paint, nor what a sounding hit plays), so the
        // handles map the same whether or not the picture has been drawn; held, it holds still (axisNow).
        const auto time = [this] { return Axis{0.0f, axisNow(), false, true}; };
        const auto values = [&ctx](bool played) { return played ? playedValues(ctx) : restValues(ctx); };
        const auto storeTime = [&ctx](ParamId id, float seconds) {
            const auto& s = spec(id);
            ctx.model.set(id, std::clamp(seconds * 1000.0f / playedRatio(ctx, id), s.min, s.max));
        };
        const auto storeHz = [&ctx](ParamId id, float hzValue) { // less what the routes do to it as it plays
            const auto& s = spec(id);
            ctx.model.set(id, std::clamp(hzValue / playedRatio(ctx, id), s.min, s.max));
        };

        // The body: where its line ends is its note and its decay (Body Decay is its -60 dB point).
        auto body = hba::kit::handle(ctx.model, "Body  \xc2\xb7  decay", ParamId::bodyDecay, ParamId::bodyHz);
        body.place = [&ctx, time, hz, values](bool played) {
            const auto v = values(played);
            const double s = valueOf(v, ParamId::bodyDecay) * 0.001;
            const double pitch = anatomy::bodyPitchHz(paramsOf(v), s, artOf(ctx, played));
            return visage::Point{time().unit(static_cast<float>(s)), hz.unit(static_cast<float>(pitch))};
        };
        body.pick = [&ctx, time, hz, storeTime, storeHz](visage::Point u) {
            storeTime(ParamId::bodyDecay, time().value(u.x));
            // The note that puts the line's end under the pointer: there the pitch is the note times what the drop
            // still adds (a drop that outlasts the decay ends the line above the note).
            const auto v = restValues(ctx);
            const double note = std::max(1.0e-6, static_cast<double>(valueOf(v, ParamId::bodyHz)));
            const double still =
                anatomy::bodyPitchHz(paramsOf(v), valueOf(v, ParamId::bodyDecay) * 0.001, Articulation::main) / note;
            storeHz(ParamId::bodyHz, static_cast<float>(hz.value(u.y) / std::max(1.0e-6, still)));
        };
        g.addHandle(std::move(body));

        // The drop: where the body's pitch starts (Punch adds to it as it plays).
        auto drop = hba::kit::handleY(ctx.model, "Drop", ParamId::pitchDrop);
        drop.place = [&ctx, time, hz, values](bool played) {
            const double pitch = anatomy::bodyPitchHz(paramsOf(values(played)), 0.0, artOf(ctx, played));
            return visage::Point{time().unit(0.0004f), hz.unit(static_cast<float>(pitch))};
        };
        drop.pick = [&ctx, hz](visage::Point u) {
            const float body = restValues(ctx)[static_cast<std::size_t>(ParamId::bodyHz)];
            const auto& s = spec(ParamId::pitchDrop);
            ctx.model.set(ParamId::pitchDrop,
                          std::clamp(12.0f * std::log2(hz.value(u.y) / body) - playedOffset(ctx, ParamId::pitchDrop),
                                     s.min, s.max));
        };
        g.addHandle(std::move(drop));

        // The shell: its root mode's line ends at Shell Decay (the root's -60 dB point), at its tune.
        auto shell = hba::kit::handle(ctx.model, "Shell  \xc2\xb7  decay", ParamId::shellDecay, ParamId::shellTune);
        shell.place = [&ctx, time, hz, values](bool played) {
            const auto v = values(played);
            return visage::Point{time().unit(valueOf(v, ParamId::shellDecay) * 0.001f),
                                 hz.unit(static_cast<float>(anatomy::shellRootHz(paramsOf(v), artOf(ctx, played))))};
        };
        shell.pick = [&ctx, time, hz, storeTime](visage::Point u) {
            storeTime(ParamId::shellDecay, time().value(u.x));
            const float body = restValues(ctx)[static_cast<std::size_t>(ParamId::bodyHz)];
            const auto& s = spec(ParamId::shellTune);
            ctx.model.set(ParamId::shellTune,
                          std::clamp(12.0f * std::log2(hz.value(u.y) / body) - playedOffset(ctx, ParamId::shellTune),
                                     s.min, s.max));
        };
        g.addHandle(std::move(shell));

        // Wire Decay starts after the last hand.
        auto wire = hba::kit::handle(ctx.model, "Wire  \xc2\xb7  decay", ParamId::wireDecay, ParamId::wireTone);
        wire.place = [time, hz, values](bool played) {
            const auto v = values(played);
            return visage::Point{time().unit(wireEndMs(v) * 0.001f), hz.unit(valueOf(v, ParamId::wireTone))};
        };
        wire.pick = [&ctx, time, hz, storeTime, storeHz](visage::Point u) {
            const float start = static_cast<float>(clapOf(paramsOf(restValues(ctx))).tailMs()) * 0.001f;
            storeTime(ParamId::wireDecay, time().value(u.x) - start);
            storeHz(ParamId::wireTone, hz.value(u.y));
        };
        g.addHandle(std::move(wire));

        // The click: a flash at the start, at its tone.
        auto click = hba::kit::handleY(ctx.model, "Click", ParamId::clickTone);
        click.place = [this, &ctx, time, hz, values](bool played) {
            const Params p = paramsOf(values(played));
            const Articulation art = artOf(ctx, played);
            const auto [sec, freq] = cachedClick(p, art);
            return visage::Point{time().unit(static_cast<float>(sec)), hz.unit(static_cast<float>(freq))};
        };
        // The handle sits at the click's energy centre (above Click Tone: the burst's spectrum tilts it), so the tone
        // stored is the one whose centre is under the pointer: clickHz rises with the tone, solved by bisection.
        click.pick = [&ctx, hz, storeHz](visage::Point u) {
            Params p = paramsOf(restValues(ctx));
            const auto& s = spec(ParamId::clickTone);
            const double target = hz.value(u.y);
            double lo = std::log(static_cast<double>(s.min)), hi = std::log(static_cast<double>(s.max));
            for (int i = 0; i < 40; ++i) {
                const double mid = 0.5 * (lo + hi);
                p.values[static_cast<std::size_t>(ParamId::clickTone)] = static_cast<float>(std::exp(mid));
                (anatomy::clickHz(p, Articulation::main) < target ? lo : hi) = mid;
            }
            storeHz(ParamId::clickTone, static_cast<float>(std::exp(0.5 * (lo + hi))));
        };
        g.addHandle(std::move(click));
    }

    // What is under the pointer, named with its numbers from the same formulas the lines are drawn from, so the
    // picture explains how the hit is built: the click, then the body's line, a shell mode, the wire's band, and
    // otherwise what the render measured there.
    std::string describeAt(visage::Point u) {
        const bool played = context_.model.sounding();
        const auto values = played ? playedValues(context_) : restValues(context_);
        const Params p = paramsOf(values);
        const Articulation art = artOf(context_, played);
        const Axis time{0.0f, axisNow(), false, true};
        const Axis hz{Anatomy::kLowHz, Anatomy::kHighHz, true};
        const double s = time.value(u.x), f = hz.value(u.y);
        const auto near = [f](double target, double octaves) {
            return target > 0.0 && std::abs(std::log2(f / target)) < octaves;
        };
        const auto& m = context_.model;

        const auto [clickEnd, clickFreq] = cachedClick(p, art);
        if (s <= clickEnd * 1.5 && near(clickFreq, 0.4))
            return "Click  " + hzText(clickFreq) + "  the stick's first " + timeText(clickEnd);

        const double pitch = anatomy::bodyPitchHz(p, s, art), bodyDb = anatomy::bodyLevelDb(p, s, art);
        if (bodyDb > kFloorDb && near(pitch, 0.12)) {
            const double dropEnd = valueOf(values, ParamId::pitchTime) * 0.001;
            const std::string pitchLabel = hba::core::formatValueText(pitch, spec(ParamId::bodyHz).style());
            if (s < dropEnd)
                return "Body  " + pitchLabel + "  falling from " + hzText(anatomy::bodyPitchHz(p, 0.0, art)) +
                       " to its note by " + timeText(dropEnd);
            return "Body  " + pitchLabel + "  " + dbText(bodyDb) + "  rings out by " +
                   timeText(valueOf(values, ParamId::bodyDecay) * 0.001);
        }

        const auto modes = anatomy::shellModes(p, m.sampleRate(), art);
        for (std::size_t k = 0; k < modes.size(); ++k) {
            const auto& mode = modes[k];
            const double end = mode.tauSeconds * std::log(1000.0);
            if (mode.weightDb > kFloorDb && s < end && near(mode.hz, 0.04))
                return "Shell mode " + std::to_string(k + 1) + "  " + hzText(mode.hz) + "  " + dbText(mode.weightDb) +
                       " from the strike  rings " + timeText(end);
        }

        const auto [lo, hi] = cachedWireBand(p, m.sampleRate(), art);
        const double wireDb = anatomy::wireLevelDb(p, s, art);
        if (f >= lo && f <= hi && wireDb > kFloorDb) {
            const double duck = valueOf(values, ParamId::wireDuckMs) * 0.001;
            return "Wire  " + hzText(lo) + " to " + hzText(hi) + "  " + dbText(wireDb) +
                   (s < duck ? "  ducked under the hit" : "  rattles out by " + timeText(wireEndMs(values) * 0.001));
        }

        // Nothing drawn there: what the render measured.
        const auto anatomy = m.anatomy();
        if (!anatomy || s > anatomy->seconds)
            return {};
        const auto& a = *anatomy;
        const int column =
            std::clamp(static_cast<int>(std::sqrt(s / a.seconds) * Anatomy::kColumns), 0, Anatomy::kColumns - 1);
        const int row = std::clamp(static_cast<int>(std::log(f / Anatomy::kLowHz) /
                                                    std::log(Anatomy::kHighHz / Anatomy::kLowHz) * Anatomy::kRows),
                                   0, Anatomy::kRows - 1);
        const double db = a.at(Anatomy::sum, column, row);
        if (db <= kFloorDb)
            return {};
        return "The hit  " + dbText(db) + " at " + hzText(f) + ", " + timeText(s);
    }

    // The ground: the hit as rendered and measured, as a heat map the GPU interpolates between the measured
    // cells (one textured quad, not twelve thousand rectangles), the layer in focus in the light; then the
    // grid and its labels over it, so they read over the loudest part of the hit.
    void paintGround(visage::Canvas& canvas, Graph& g) {
        const float seconds = axisNow();
        const Axis time{0.0f, seconds, false, true};
        const Axis hz{Anatomy::kLowHz, Anatomy::kHighHz, true};

        const auto anatomy = context_.model.anatomy();
        const Anatomy::Layer focus = focusLayer();
        if (anatomy) {
            const auto& a = *anatomy;
            const auto layer = [&a](Anatomy::Layer l) -> const hba::dsp::hit::Cells& {
                return a.db[static_cast<std::size_t>(l)];
            };
            if (focus == Anatomy::sum) {
                hba::kit::hit::paintHeat(canvas, g, time, layer(Anatomy::sum), a.seconds, ramp_);
            } else {
                hba::kit::hit::paintHeat(canvas, g, time, layer(Anatomy::sum), a.seconds, hba::kit::hit::faintRamp());
                hba::kit::hit::paintHeat(canvas, g, time, layer(focus), a.seconds, ramp_);
            }
        }
        hba::kit::drawGrid(canvas, g, time, timeLines(seconds), hz, hba::kit::frequencyLines(30.0f, 20000.0f));
        const char* caption = focus == Anatomy::body    ? "The hit  \xc2\xb7  body"
                              : focus == Anatomy::shell ? "The hit  \xc2\xb7  shell"
                              : focus == Anatomy::wire  ? "The hit  \xc2\xb7  wire and click"
                                                        : "The hit";
        hba::kit::drawCaption(canvas, g, anatomy ? caption : "The hit  \xc2\xb7  rendering");
    }

    // The lines the formulas draw (as played while a hit sounds), the layer in focus in full ink.
    void paintLines(visage::Canvas& canvas, Graph& g) {
        const auto& t = context_.theme;
        const bool played = context_.model.sounding();
        const auto values = played ? playedValues(context_) : restValues(context_);
        const Params p = paramsOf(values);
        const Articulation art = artOf(context_, played);
        const double sr = context_.model.sampleRate();
        if (!played && !anatomy_.held())
            frozenAxis_ = axisSeconds(values);
        const Axis time{0.0f, played ? axisNow() : frozenAxis_, false, true};
        const Axis hz{Anatomy::kLowHz, Anatomy::kHighHz, true};
        const Anatomy::Layer focus = focusLayer();

        // The lines the formulas draw, the layer in focus in full ink.
        const float line = std::max(1.0f, px(1.6f));
        // One layer in focus: its lines in full ink, the rest faint. The whole hit: the body's pitch at a middle
        // weight and the shell's and wire's lighter (the ground already shows their modes and band), so the
        // measured hit reads through them.
        const auto ink = [&](Anatomy::Layer layer, float level) {
            const float whole = layer == Anatomy::body ? 0.6f : (layer == Anatomy::shell ? 0.22f : 0.4f);
            const float weight = focus == Anatomy::sum ? whole : (focus == layer ? 0.95f : 0.2f);
            return t.inkA(weight * level);
        };
        // The body's pitch, fading as it decays.
        {
            constexpr int kSteps = 160;
            float px0 = 0.0f, py0 = 0.0f;
            for (int i = 0; i <= kSteps; ++i) {
                const float u = static_cast<float>(i) / kSteps;
                const double s = time.value(u);
                const float x = g.toX(u), y = g.toY(hz.unit(static_cast<float>(anatomy::bodyPitchHz(p, s, art))));
                if (i > 0) {
                    const float level = presence(anatomy::bodyLevelDb(p, s, art));
                    if (level > 0.01f) {
                        canvas.setColor(ink(Anatomy::body, level));
                        canvas.segment(px0, py0, x, y, line, true);
                    }
                }
                px0 = x;
                py0 = y;
            }
        }
        // The shell's modes, each fading at its own rate from how loud the strike makes it.
        for (const auto& mode : anatomy::shellModes(p, sr, art)) {
            if (mode.weightDb <= kFloorDb || mode.hz < Anatomy::kLowHz || mode.hz > Anatomy::kHighHz)
                continue;
            const float y = g.toY(hz.unit(static_cast<float>(mode.hz)));
            constexpr int kSteps = 24;
            const double end = mode.tauSeconds * std::log(1000.0); // its -60 dB point
            for (int i = 0; i < kSteps; ++i) {
                const double s0 = end * i / kSteps, s1 = std::min<double>(end * (i + 1) / kSteps, time.max);
                if (s0 >= time.max)
                    break;
                const float level = presence(mode.weightDb - 60.0 * s0 / end);
                if (level < 0.01f)
                    break;
                canvas.setColor(ink(Anatomy::shell, level * 0.9f));
                const float x0 = g.toX(time.unit(static_cast<float>(s0)));
                const float x1 = g.toX(time.unit(static_cast<float>(s1)));
                canvas.rectangle(x0, y - line * 0.4f, std::max(1.0f, x1 - x0), line * 0.8f);
            }
        }
        // The wire's band: its two edges, fading as it decays (the duck cuts into its start).
        {
            const auto [lo, hi] = cachedWireBand(p, sr, art);
            constexpr int kSteps = 48;
            for (int i = 0; i < kSteps; ++i) {
                const float u0 = static_cast<float>(i) / kSteps, u1 = static_cast<float>(i + 1) / kSteps;
                const float level = presence(anatomy::wireLevelDb(p, time.value(u0), art));
                if (level < 0.01f)
                    continue;
                canvas.setColor(ink(Anatomy::wire, level * 0.7f));
                for (double f : {lo, hi})
                    canvas.rectangle(g.toX(u0), g.toY(hz.unit(static_cast<float>(f))) - line * 0.3f,
                                     std::max(1.0f, g.toX(u1) - g.toX(u0)), line * 0.6f);
            }
        }
        // The click: a short flash at its tone.
        {
            const auto [clickSec, clickFreq] = cachedClick(p, art);
            const float x0 = g.toX(0.0f);
            const float x1 = g.toX(time.unit(static_cast<float>(clickSec)));
            const float y = g.toY(hz.unit(static_cast<float>(clickFreq)));
            canvas.setColor(ink(Anatomy::wire, 1.0f));
            canvas.rectangle(x0, y - line, std::max(line, x1 - x0), 2.0f * line);
        }
    }

    std::pair<double, double> cachedWireBand(const Params& p, double sr, Articulation art) const {
        const int color = p.choice(ParamId::wireColor);
        const float tone = p[ParamId::wireTone];
        if (!wireBandValid_ || color != wireBandColor_ || tone != wireBandTone_ || sr != wireBandSr_) {
            wireBandCache_ = anatomy::wireBandHz(p, sr, art);
            wireBandColor_ = color;
            wireBandTone_ = tone;
            wireBandSr_ = sr;
            wireBandValid_ = true;
        }
        return wireBandCache_;
    }

    std::pair<double, double> cachedClick(const Params& p, Articulation art) const {
        const float tone = p[ParamId::clickTone];
        if (!clickValid_ || tone != clickToneCache_) {
            clickSecCache_ = anatomy::clickSeconds(p, art);
            clickHzCache_ = anatomy::clickHz(p, art);
            clickToneCache_ = tone;
            clickValid_ = true;
        }
        return {clickSecCache_, clickHzCache_};
    }

    // The stage's time axis: long enough for the next hit's longest layer, in steps; while a handle is held it keeps
    // the axis its drag began on, or a decay dragged past a step would grow the axis that maps the pointer to it.
    float axisNow() {
        if (!anatomy_.held())
            frozenAxis_ = axisSeconds(restValues(context_));
        return frozenAxis_;
    }

    void drawReadout(visage::Canvas& canvas) {
        const auto& v = context_.model.visuals();
        if (v.triggerCount == 0)
            return;
        static constexpr std::array<const char*, 4> kArt{"Main", "Ghost", "Rim", "Roll"};
        char vel[16];
        std::snprintf(vel, sizeof vel, "%d", static_cast<int>(std::lround(v.lastVelocity * 127.0f)));
        const std::string line =
            std::string(kArt[static_cast<std::size_t>(std::clamp(v.lastArticulation, 0, 3))]) + " " + vel + "   " +
            hba::core::formatValueText(static_cast<double>(v.lastFundamentalHz), spec(ParamId::bodyHz).style());
        hba::kit::text(canvas, context_, line, px(kAnatX + 72.0f), px(14.0f), px(360.0f), px(26.0f), 12.0f, 0.6f);
    }

    float stationX(int i) const {
        return px(kAnatX + kStationW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }

    int stationAt(float x, float y) const {
        if (y < px(kStationY) || y > px(kStationY + kStationH))
            return -1;
        const float half = px(kStationW / static_cast<float>(kStationCount) * 0.5f);
        for (int i = 0; i < kStationCount; ++i)
            if (std::abs(x - stationX(i)) < half)
                return i;
        return -1;
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float w = px(kStationW / static_cast<float>(kStationCount));
        hline(canvas, px(kAnatX), px(kStationY), px(kStationW), std::max(1.0f, px(1.0f)), t.inkA(0.1f));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& s = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == s.focus;
            const float x = stationX(i) - w * 0.5f, hov = stations_[static_cast<std::size_t>(i)].value;
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(x + px(8.0f), px(kStationY) - px(1.0f), w - px(16.0f), px(2.0f));
            }
            hba::kit::text(canvas, context_, s.name, x, px(kStationY + 8.0f), w, px(18.0f), 12.5f,
                           on ? 1.0f : 0.55f + 0.35f * hov, on ? Weight::medium : Weight::regular,
                           visage::Font::kCenter);
            hba::kit::text(canvas, context_, stationValue(context_, s.focus), x, px(kStationY + 27.0f), w, px(16.0f),
                           10.5f, 0.42f + 0.2f * hov, Weight::regular, visage::Font::kCenter);
        }
    }

    hba::kit::SourceStrip& sources_;
    hba::kit::TextButton& strike_;
    float frozenAxis_ = 1.0f;
    const visage::Gradient ramp_ = hba::kit::hit::heatRamp(kHue);
    hba::kit::hit::Layer& ground_;
    Graph& anatomy_;
    hba::kit::hit::Playhead& playhead_;
    Lanes& lanes_;
    hba::kit::TextButton& autoAlign_;
    hba::kit::DragOut& out_;
    std::array<Smooth, kStationCount> stations_{};
    int hover_ = -1;
    float key_ = -1.0f;
    mutable bool wireBandValid_ = false;
    mutable int wireBandColor_ = -1;
    mutable float wireBandTone_ = -1.0f;
    mutable double wireBandSr_ = 0.0;
    mutable std::pair<double, double> wireBandCache_{};
    mutable bool clickValid_ = false;
    mutable float clickToneCache_ = -1.0f;
    mutable double clickSecCache_ = 0.0;
    mutable double clickHzCache_ = 0.0;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace sb::ui
