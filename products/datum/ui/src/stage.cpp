// SPDX-License-Identifier: AGPL-3.0-or-later
// The stage. On the left, the hit as frequency over time (hit_view.cpp): measured from the engine's render, under
// the lines the formulas draw. On the right, Sub-Link: the kick against the
// bass on Datum's sidechain, how far apart they are in pitch and phase, and the two moves that line them up.
// Along the bottom the stations, in the order a kick is made, and the corner that hands the hit to the host.
#include "hit_view.h"
#include "panels.h"
#include "played.h"

#include <hba/kit/graph.h>
#include <hba/kit/mod.h>
#include <hba/kit/play.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <string>

namespace dt::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::GridLine;
using hba::kit::Trace;
using Look = Trace::Look;

// The engine's scope window (TelemetrySnapshot::kickScope): 256 signed peaks over the 180 ms after a hit.
constexpr float kScopeMs = 180.0f;

// The geometry, in design pixels of the 411-high stage. The hit's region is reserved for the shared picture.
constexpr float kHitX = 60.0f, kHitY = 52.0f, kHitW = 820.0f, kHitH = 292.0f;
constexpr float kLinkX = 900.0f, kLinkY = 52.0f, kLinkW = 340.0f;
constexpr float kStationY = 356.0f, kStationH = 48.0f, kStationW = 840.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{{"Play", Focus::play},
                                                        {"Core", Focus::core},
                                                        {"Impact", Focus::impact},
                                                        {"Shape", Focus::shape},
                                                        {"Master", Focus::master},
                                                        {"Compose", Focus::compose}}};

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string hzText(double hz) {
    char buf[32];
    std::snprintf(buf, sizeof buf, hz < 100.0 ? "%.1f Hz" : "%.0f Hz", hz);
    return buf;
}

// What each station is doing, in the words that step of making a kick needs.
std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::play:
        return choiceOf(ctx, ParamId::activeSlot);
    case Focus::core: {
        const double hz = restHit(ctx).baseHz;
        return noteNameForHz(static_cast<float>(hz)) + "  " + hzText(hz);
    }
    case Focus::impact:
        return choiceOf(ctx, ParamId::beaterType) + "  " + m.format(ParamId::clickAmt, m.get(ParamId::clickAmt));
    case Focus::shape:
        return choiceOf(ctx, ParamId::shaperType) + "  " + m.format(ParamId::drive, m.get(ParamId::drive));
    case Focus::master:
        return m.get(ParamId::limitOn) > 0.5f ? "Ceiling " + m.format(ParamId::ceilingDb, m.get(ParamId::ceilingDb))
                                              : std::string("Limit off");
    case Focus::compose:
        return (m.get(ParamId::seqRun) > 0.5f ? std::string("Running  ") : std::string()) +
               choiceOf(ctx, ParamId::seqSteps) + " \xc3\x97 " + choiceOf(ctx, ParamId::seqRate);
    default:
        return {};
    }
}

// The kick's phase against the bass's at `hz`, in degrees (positive: the kick leads), from the two signals the
// engine captured over the last hit's window. False when either is silent.
bool phaseAgainstBass(const TelemetrySnapshot& t, double hz, double& degrees) {
    std::complex<double> kick, bass;
    const double dt = static_cast<double>(kScopeMs) * 0.001 / static_cast<double>(kScopePoints);
    for (std::size_t i = 0; i < t.kickScope.size(); ++i) {
        const double time = (static_cast<double>(i) + 0.5) * dt;
        const auto turn = std::polar(1.0, -2.0 * kick::kPi * hz * time);
        kick += static_cast<double>(t.kickScope[i]) * turn;
        bass += static_cast<double>(t.scScope[i]) * turn;
    }
    if (std::abs(kick) < 1.0e-6 || std::abs(bass) < 1.0e-6)
        return false;
    degrees = std::arg(kick * std::conj(bass)) * (180.0 / kick::kPi);
    return true;
}

// Sub-Link: what the sidechain's bass and the kick are doing together, and the two moves that line them up.
class SubLink final : public Panel {
  public:
    explicit SubLink(Context& ctx)
        : Panel(ctx), scope_(add<Graph>(ctx)), match_(add<hba::kit::TextButton>(
                                                   ctx, "Match phase", [&ctx] { matchPhase(ctx); }, 11.5f)),
          tune_(add<hba::kit::TextButton>(ctx, "Tune to root", [&ctx] { tuneToRoot(ctx); }, 11.5f)) {
        setName("Sub-Link");
        buildScope();
    }

    void resized() override {
        scope_.setBounds(0.0f, px(44.0f), width(), px(124.0f));
        match_.setBounds(0.0f, px(262.0f), px(160.0f), px(26.0f));
        tune_.setBounds(width() - px(160.0f), px(262.0f), px(160.0f), px(26.0f));
    }

    void tick() override {
        const auto& v = context_.model.visuals();
        const bool active = v.scActive;
        // A root Tune can reach, an octave of it included (a 120..140 Hz root plays an octave down).
        const bool rootOk = active && tuneForRoot(context_, static_cast<double>(v.scRootHz)).has_value();
        if (active != matchOn_) {
            matchOn_ = active;
            match_.setEnabled(active);
        }
        if (rootOk != tuneOn_) {
            tuneOn_ = rootOk;
            tune_.setEnabled(rootOk);
        }
        const float key = (active ? 1.0f : 0.0f) + v.scRootHz * 0.37f + v.scCorrelation * 3.1f +
                          v.scPeakDeltaDb * 0.71f + static_cast<float>(v.hit.count) * 5.0f +
                          context_.model.get(ParamId::tuneHz) * 0.013f +
                          context_.model.get(ParamId::startPhase) * 0.11f;
        if (key != key_) {
            key_ = key;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        caps(canvas, context_, "Sub-Link", 0.0f, px(2.0f), px(12.0f), 0.5f);
        text(canvas, context_, "In phase, kick and bass add; against each other, they cancel.", 0.0f, px(18.0f),
             width(), px(16.0f), 10.5f, 0.42f);

        const Hit hit = restHit(context_);
        const bool active = v.scActive;
        const bool rootOk = active && v.scRootHz > 1.0f;
        struct Row {
            const char* label;
            std::string value;
            bool lit;
        };
        std::array<Row, 4> rows{};
        rows[0] = {"Bass root",
                   rootOk ? noteNameForHz(v.scRootHz) + "  " + hzText(v.scRootHz) : std::string("\xe2\x80\x94"),
                   rootOk};
        {
            std::string kick = noteNameForHz(static_cast<float>(hit.baseHz)) + "  " + hzText(hit.baseHz);
            if (rootOk) {
                char st[32];
                std::snprintf(st, sizeof st, "  \xc2\xb7  %+.1f st", 12.0 * std::log2(hit.baseHz / v.scRootHz));
                kick += st;
            }
            rows[1] = {"Kick", kick, true};
        }
        {
            const double at = rootOk ? static_cast<double>(v.scRootHz) : hit.baseHz;
            double deg = 0.0;
            std::string phase = "\xe2\x80\x94";
            if (active && v.hit.count > 0 && phaseAgainstBass(v, at, deg)) {
                char buf[64];
                const int rounded = static_cast<int>(std::lround(deg / 5.0)) * 5;
                if (rounded == 0)
                    std::snprintf(buf, sizeof buf, "in phase at %.0f Hz", at);
                else
                    std::snprintf(buf, sizeof buf, "kick %d\xc2\xb0 %s at %.0f Hz", std::abs(rounded),
                                  rounded > 0 ? "ahead" : "behind", at);
                phase = buf;
            }
            rows[2] = {"Phase", phase, active};
        }
        {
            std::string together = "\xe2\x80\x94";
            if (active && v.hit.count > 0) {
                char buf[64];
                std::snprintf(buf, sizeof buf, "%+.2f  \xc2\xb7  peaks %+.1f dB with the bass",
                              static_cast<double>(v.scCorrelation), static_cast<double>(v.scPeakDeltaDb));
                together = buf;
            }
            rows[3] = {"Together", together, active};
        }
        float y = px(178.0f);
        for (const auto& row : rows) {
            caps(canvas, context_, row.label, 0.0f, y + px(2.0f), px(12.0f), 0.42f);
            text(canvas, context_, row.value, px(84.0f), y, width() - px(84.0f), px(16.0f), 11.5f,
                 row.lit ? 0.88f : 0.35f);
            y += px(20.0f);
        }
        (void)t;
    }

  private:
    void buildScope() {
        scope_.setInsets(0.0f, 18.0f, 0.0f, 14.0f);
        scope_.watch = [this] {
            const auto& v = context_.model.visuals();
            float k = static_cast<float>(v.hit.count) + (v.scActive ? 0.5f : 0.0f);
            for (std::size_t i = 0; i < v.kickScope.size(); i += 16)
                k += v.kickScope[i] * static_cast<float>(i + 1) + v.scScope[i] * static_cast<float>(i + 7);
            return k;
        };
        const Axis time{0.0f, kScopeMs};
        const Axis level{-1.0f, 1.0f};
        scope_.onPaint = [this, time, level](visage::Canvas& canvas, Graph& g) {
            const auto& v = context_.model.visuals();
            std::vector<GridLine> xs;
            for (float ms : {50.0f, 100.0f, 150.0f})
                xs.push_back({ms, std::to_string(static_cast<int>(ms)) + (ms == 50.0f ? " ms" : ""), false});
            hba::kit::drawGrid(canvas, g, time, xs, level, {{0.0f, "", true}});
            // One scale for both, so the bass's level against the kick's is as it is.
            const float peak = shownPeak(v);
            std::array<float, kScopePoints> kick{}, bass{};
            for (std::size_t i = 0; i < kick.size(); ++i) {
                kick[i] = v.kickScope[i] / peak;
                bass[i] = v.scScope[i] / peak;
            }
            if (v.scActive) {
                traces_[0].set(bass, -1.0f, 1.0f);
                traces_[0].draw(canvas, g, Look::light);
            }
            traces_[1].set(kick, -1.0f, 1.0f);
            traces_[1].draw(canvas, g, Look::ink, -1.0f, 0.85f);
            hba::kit::drawCaption(canvas, g,
                                  v.scActive ? "Kick  \xc2\xb7  bass, the last hit"
                                             : "Kick  \xc2\xb7  no bass on the sidechain");
        };
        scope_.describe = [this, time](visage::Point u) -> std::string {
            const auto& v = context_.model.visuals();
            if (v.hit.count == 0)
                return {};
            const float ms = time.value(u.x);
            const auto i = static_cast<std::size_t>(
                std::clamp(static_cast<int>(ms / kScopeMs * static_cast<float>(kScopePoints)), 0, kScopePoints - 1));
            char buf[96];
            const float k = v.kickScope[i], b = v.scScope[i];
            if (!v.scActive) {
                std::snprintf(buf, sizeof buf, "At %.0f ms  kick %+.2f", static_cast<double>(ms),
                              static_cast<double>(k));
                return buf;
            }
            const bool together = (k >= 0.0f) == (b >= 0.0f);
            std::snprintf(buf, sizeof buf, "At %.0f ms  kick %+.2f  bass %+.2f: %s", static_cast<double>(ms),
                          static_cast<double>(k), static_cast<double>(b), together ? "they add" : "they cancel");
            return buf;
        };
    }

    static float shownPeak(const TelemetrySnapshot& v) {
        float peak = 1.0e-4f;
        for (std::size_t i = 0; i < v.kickScope.size(); ++i)
            peak = std::max({peak, std::abs(v.kickScope[i]), v.scActive ? std::abs(v.scScope[i]) : 0.0f});
        return peak * 1.06f;
    }

    Graph& scope_;
    hba::kit::TextButton& match_;
    hba::kit::TextButton& tune_;
    std::array<Trace, 2> traces_;
    float key_ = -1.0f;
    bool matchOn_ = true, tuneOn_ = true;
};

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), sources_(add<hba::kit::SourceStrip>(
                          ctx, std::vector<int>{static_cast<int>(ModSource::env1), static_cast<int>(ModSource::env2),
                                                static_cast<int>(ModSource::lfo), static_cast<int>(ModSource::velocity),
                                                static_cast<int>(ModSource::note), static_cast<int>(ModSource::random),
                                                hba::kit::kNoSource})),
          strike_(add<hba::kit::TextButton>(
              ctx, "Strike", [&ctx] { ctx.model.triggerAudition(-1, kFullVelocity); }, 11.5f)),
          link_(add<SubLink>(ctx)),
          out_(add<hba::kit::DragOut>(
              ctx, "WAV",
              [&ctx] {
                  hba::kit::DragOut::Status s;
                  const auto state = ctx.model.exportState(ExportKind::hit);
                  s.ready = state == ExportState::ready;
                  s.working = state == ExportState::rendering;
                  s.failed = state == ExportState::failed;
                  return s;
              },
              [&ctx] { ctx.model.startExport(ExportKind::hit); }, [&ctx] { ctx.model.dragExport(ExportKind::hit); })) {
        setName("Stage");
        // The hit picture, its layer lit by the station under the pointer or the page that is open.
        hit_ = makeHitView(ctx, [this] { return focusLayer(); });
        addChild(hit_.get());
    }

    void resized() override {
        sources_.setBounds(px(900.0f), px(14.0f), px(340.0f), px(26.0f));
        hit_->setBounds(px(kHitX), px(kHitY), px(kHitW), px(kHitH));
        strike_.setBounds(px(kHitX + kHitW - 190.0f), px(12.0f), px(90.0f), px(26.0f));
        link_.setBounds(px(kLinkX), px(kLinkY), px(kLinkW), px(kStationY - kLinkY - 12.0f));
        out_.setBounds(px(1040.0f), px(kStationY + 8.0f), px(180.0f), px(32.0f));
    }

    void tick() override {
        bool moving = false;
        for (std::size_t i = 0; i < stations_.size(); ++i) {
            stations_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = stations_[i].step(context_.dt, 0.05f) || moving;
        }
        float key = static_cast<float>(context_.focus) * 7.0f;
        for (const auto& s : kParamSpecs)
            key += context_.model.get(s.id) * (static_cast<float>(s.id) * 0.37f + 1.0f);
        const auto pattern = context_.model.pattern();
        for (const auto& slot : pattern.slots)
            key += slot.tuneOffsetSt * 0.71f + slot.lengthScale * 1.3f;
        const auto& hit = context_.model.visuals().hit;
        key += static_cast<float>(hit.count) * 0.013f + hit.velocity * 0.7f;
        if (moving || key != key_)
            redraw();
        key_ = key;
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        canvas.setColor(visage::Brush::radial(visage::Gradient(t.accentA(0.06f), t.accentA(0.0f)),
                                              {px(kHitX + kHitW * 0.35f), px(kHitY + kHitH * 0.5f)}, px(kHitW * 0.6f),
                                              px(kHitH * 1.2f)));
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
            context_.setFocus(kStations[static_cast<std::size_t>(at)].focus);
    }

  private:
    // The layer in focus: the core for Core, the impact for Impact (the station under the pointer, or the page
    // that is open); the whole hit otherwise.
    HitPicture::Layer focusLayer() const {
        const Focus f = hover_ >= 0 ? kStations[static_cast<std::size_t>(hover_)].focus : context_.focus;
        return f == Focus::core ? HitPicture::core : (f == Focus::impact ? HitPicture::impact : HitPicture::sum);
    }

    void drawReadout(visage::Canvas& canvas) {
        const auto& h = context_.model.visuals().hit;
        caps(canvas, context_, "Datum", px(kHitX), px(21.0f), px(12.0f), 0.42f);
        if (h.count == 0)
            return;
        char buf[128];
        std::snprintf(
            buf, sizeof buf, "%s  %s  \xc2\xb7  %.0f ms  \xc2\xb7  %s  \xc2\xb7  velocity %d",
            noteNameForHz(h.baseHz).c_str(), hzText(h.baseHz).c_str(), static_cast<double>(h.lengthMs),
            std::string(choices::activeSlot[static_cast<std::size_t>(std::clamp(h.slot, 0, kKitSlots - 1))]).c_str(),
            static_cast<int>(std::lround(h.velocity * 127.0f)));
        hba::kit::text(canvas, context_, buf, px(kHitX + 60.0f), px(14.0f), px(560.0f), px(20.0f), 12.5f, 0.85f,
                       Weight::medium);
    }

    float stationX(int i) const {
        return px(kHitX + kStationW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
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
        hline(canvas, px(kHitX), px(kStationY), px(kStationW), std::max(1.0f, px(1.0f)), t.inkA(0.1f));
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
    SubLink& link_;
    hba::kit::DragOut& out_;
    std::unique_ptr<Panel> hit_;
    std::array<Smooth, kStationCount> stations_{};
    int hover_ = -1;
    float key_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace dt::ui
