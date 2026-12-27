// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Lumenverb's stage:
//   - Left hero (Space Envelope Graph): non-exponential Dark Velvet Noise pulse cloud + contour curve (cobalt
//     cyan-blue) layered with the 8-line Kronecker FDN RT60 envelope (aqua-teal), combined energy outline in ink,
//     live acoustic door shutter when Choke closes, and two direct-manipulation handles (DVN Window x Shape, and
//     FDN Decay x Shimmer).
//   - Right hero (Virtual Chamber): interactive 8-wall resonant chamber geometry reflecting Size, Diffusion web,
//     Shimmer core glow, and live Doppler wall-motion wave rings (drag to sweep Size live with Doppler pitch bend),
//     paired with Balance tape and tactile Choke & Freeze doors.
//   - Bottom strip: five live stations (Envelope, Space, Shimmer, Tone, Output) with mini acoustic readouts.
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
#include <numbers>
#include <string>
#include <vector>

namespace ap::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::Hotspot;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kHeroY = 50.0f, kHeroH = 246.0f;
constexpr float kEnvX = kMarginX, kEnvW = 816.0f;
constexpr float kChamberX = kEnvX + kEnvW + 16.0f, kChamberW = kMarginX + kStageW - kChamberX;
constexpr float kMiniY = 312.0f, kMiniH = 36.0f, kStationLine = 360.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Envelope", Focus::envelope},
    {"Space", Focus::space},
    {"Shimmer", Focus::shimmer},
    {"Tone", Focus::tone},
    {"Output", Focus::output},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string shapeLabel(float shape) {
    if (shape > 0.25f)
        return "Suction";
    if (shape < -0.25f)
        return "Decay";
    return "Plate";
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::envelope: {
        const std::string len = flagOf(ctx, ParamId::dvnSync) ? choiceText(ctx, ParamId::dvnBeats)
                                                              : m.format(ParamId::dvnLength, m.get(ParamId::dvnLength));
        return len + "  " + shapeLabel(m.get(ParamId::shape));
    }
    case Focus::space:
        return choiceText(ctx, ParamId::geometry) + "  " +
               (flagOf(ctx, ParamId::freeze) ? std::string("Frozen") : m.format(ParamId::decay, m.get(ParamId::decay)));
    case Focus::shimmer:
        return choiceText(ctx, ParamId::shimmerShift) + "  " + pct(m.get(ParamId::shimmer));
    case Focus::tone:
        return hzText(m.get(ParamId::lowCut)) + " \xe2\x80\x93 " + hzText(m.get(ParamId::highCut));
    case Focus::output:
        return pct(m.get(ParamId::mix)) + (flagOf(ctx, ParamId::mixLock) ? " lock  " : " mix  ") +
               m.format(ParamId::outputGain, m.get(ParamId::outputGain));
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

class SpaceEnvelopePicture {
  public:
    SpaceEnvelopePicture(Context& ctx, std::shared_ptr<Pictured> pictured)
        : ctx_(ctx), pictured_(std::move(pictured)) {}

    void attach(Graph& g) {
        g.setInsets(36.0f, 30.0f, 14.0f, 20.0f);
        g.plotOnly = true;

        // Handle 1: DVN Aperture Window (X) x Non-Exponential Contour Shape (Y)
        for (const bool synced : {false, true}) {
            auto h = hba::kit::handle(ctx_.model, "Velvet Aperture", synced ? ParamId::dvnBeats : ParamId::dvnLength,
                                      ParamId::shape);
            h.follow = true;
            h.shown = [this, synced] { return flagOf(ctx_, ParamId::dvnSync) == synced; };
            h.place = [this](bool played) {
                const Pictures& p = played ? pictured_->now() : pictured_->rest();
                const float ux = kTimeAxis.unit(static_cast<float>(p.preDelaySec + p.dvnLengthSec));
                const float uy = std::clamp(0.5f + 0.44f * static_cast<float>(p.shape), 0.06f, 0.94f);
                return visage::Point{ux, uy};
            };
            h.pick = [this](visage::Point u) {
                const double preSec = pictured_->rest().preDelaySec;
                const double targetMs =
                    std::clamp((static_cast<double>(kTimeAxis.value(u.x)) - preSec) * 1000.0, 60.0, 2000.0);
                const double targetShape = std::clamp((static_cast<double>(u.y) - 0.5) / 0.44, -1.0, 1.0);
                setWindowAt(
                    ctx_, u.x, [&](double ms) { return kTimeAxis.unit(static_cast<float>(preSec + ms * 0.001)); },
                    targetMs);
                ctx_.model.set(ParamId::shape, ctx_.model.throughRoutes(ParamId::shape, targetShape));
            };
            g.addHandle(std::move(h));
        }

        // Handle 2: FDN RT60 Decay (X) x Shimmer (Y)
        {
            auto h = hba::kit::handle(ctx_.model, "FDN Tail", ParamId::decay, ParamId::shimmer);
            h.follow = true;
            const Axis decayAxis{150.0f, 24000.0f, true};
            h.place = [this, decayAxis](bool played) {
                const Pictures& p = played ? pictured_->now() : pictured_->rest();
                const float decayMs = static_cast<float>(p.decaySec * 1000.0);
                const float ux = std::clamp(0.18f + 0.78f * decayAxis.unit(decayMs), 0.12f, 0.96f);
                const float uy = std::clamp(0.10f + 0.80f * static_cast<float>(p.shimmer), 0.08f, 0.92f);
                return visage::Point{ux, uy};
            };
            h.pick = [this, decayAxis](visage::Point u) {
                const float decayU = std::clamp((u.x - 0.18f) / 0.78f, 0.0f, 1.0f);
                const double targetDecay = static_cast<double>(decayAxis.value(decayU));
                const double targetShim = std::clamp((static_cast<double>(u.y) - 0.10) / 0.80, 0.0, 1.0);
                ctx_.model.set(ParamId::decay, ctx_.model.throughRoutes(ParamId::decay, targetDecay));
                ctx_.model.set(ParamId::shimmer, ctx_.model.throughRoutes(ParamId::shimmer, targetShim));
            };
            fdnHandle_ = g.addHandle(std::move(h));
        }

        g.watch = [this] {
            const auto& e = ctx_.model.visuals().engine;
            Key k;
            k(ctx_.model.wiredKey())(pictured_->key())(std::round(e.chokeGate * 50.0f));
            return k.asFloat();
        };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paint(canvas, graph); };
        g.describe = [this](visage::Point unit) {
            const Pictures& p = pictured_->now();
            const double tSec = static_cast<double>(kTimeAxis.value(unit.x));
            const double tRel = tSec - p.preDelaySec;
            double dvnVal = 0.0;
            if (tRel >= 0.0 && tRel <= p.dvnLengthSec && p.dvnLengthSec > 1.0e-5)
                dvnVal = dvnContour(tRel / p.dvnLengthSec, p.shape);
            const double fdnVal = tRel >= 0.0 ? fdnEnvelopeAt(tRel, p.decaySec, p.freeze) : 0.0;
            const double fdnDb = 20.0 * std::log10(std::max(fdnVal, 1.0e-4));
            char buf[72];
            std::snprintf(buf, sizeof buf, "  DVN %.0f%%  \xc2\xb7  FDN %+.1f dB", dvnVal * 100.0, fdnDb);
            return timeText(tSec) + buf;
        };
    }

  private:
    void paint(visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx_.theme;
        const Axis ampAxis{0.0f, 1.08f};
        const std::vector<hba::kit::GridLine> ampLines{{0.0f, "0", true}, {0.5f, "50%", false}, {1.0f, "100%", true}};
        hba::kit::drawGrid(canvas, g, kTimeAxis, timeLines(), ampAxis, ampLines);
        hba::kit::drawCaption(canvas, g,
                              "SPACE ENVELOPE  \xc2\xb7  DARK VELVET NOISE + 8\xc3\x97"
                              "8 KRONECKER FDN");

        const Pictures& p = pictured_->now();
        const auto& eng = ctx_.model.visuals().engine;
        const bool sounding = ctx_.model.sounding();

        // Musical beat markers when DVN Window Sync is active
        if (p.dvnSync && p.bpm >= 20.0) {
            const double beatSec = 60.0 / p.bpm;
            for (const auto& [mult, label] :
                 {std::pair{0.5, "1/8"}, std::pair{1.0, "1/4"}, std::pair{2.0, "1/2"}, std::pair{4.0, "1B"}}) {
                const double sec = mult * beatSec;
                if (sec <= static_cast<double>(kTimeMaxSec)) {
                    const float bx = g.toX(kTimeAxis.unit(static_cast<float>(sec)));
                    vline(canvas, bx, g.plotY(), g.plotH(), 1.0f, hba::ui::colour::withAlpha(dvnColour(), 0.22f));
                    caps(canvas, ctx_, label, bx - g.px(28.0f), g.plotY() + g.px(4.0f), g.px(10.0f), 0.6f, 7.5f,
                         visage::Font::kRight, g.px(24.0f), dvnColour());
                }
            }
        }

        // Pre-delay marker line
        if (p.preDelaySec > 0.002) {
            const float preX = g.toX(kTimeAxis.unit(static_cast<float>(p.preDelaySec)));
            vline(canvas, preX, g.plotY(), g.plotH(), std::max(1.0f, g.px(1.0f)), t.inkA(0.22f));
        }

        // Exact Dark Velvet Noise sparse pulse cloud (drawn from kDvnTable & dvnContour)
        const double activePulses = dvnActivePulses(p.density);
        const float pulseAlphaBase =
            static_cast<float>(std::clamp(p.gDvn, 0.15, 1.0)) * (sounding ? (0.45f + 0.55f * eng.dvnLevel) : 0.42f);
        const float barW = std::max(1.0f, g.px(1.2f + 2.4f * static_cast<float>(p.darkness)));
        const float yZero = g.toY(0.0f);
        for (std::size_t i = 0; i < kDvnPulseCount; ++i) {
            const double presence = std::clamp(activePulses - static_cast<double>(i), 0.0, 1.0);
            if (presence <= 0.02)
                continue;
            const auto& pulse = kDvnTable[i];
            const double tSec = p.preDelaySec + pulse.normTime * p.dvnLengthSec;
            if (tSec > static_cast<double>(kTimeMaxSec))
                continue;
            const double c = dvnContour(pulse.normTime, p.shape) * p.gDvn;
            const float x = g.toX(kTimeAxis.unit(static_cast<float>(tSec)));
            const float yTop = g.toY(std::clamp(static_cast<float>(c) / 1.08f, 0.0f, 1.0f));
            const float a = pulseAlphaBase * static_cast<float>(presence) * (pulse.sign > 0.0f ? 0.65f : 0.42f);
            canvas.setColor(hba::ui::colour::withAlpha(dvnColour(), a));
            canvas.rectangle(x - barW * 0.5f, yTop, barW, std::max(1.0f, yZero - yTop));
        }

        // Rest ghost when modulated and sounding
        if (sounding) {
            ghost_.set(pictured_->rest().totalEnv, 0.0f, 1.08f);
            ghost_.draw(canvas, g, Look::ghost);
        }

        // FDN RT60 tail curve in luminous aqua-teal (warmed toward violet when Shimmer > 0)
        const unsigned fdnCol =
            hba::ui::colour::lerpArgb(fdnColour(), shimmerColour(), static_cast<float>(p.shimmer) * 0.65f);
        fdnTrace_.setTint(fdnCol);
        fdnTrace_.set(p.fdnEnv, 0.0f, 1.08f);
        fdnTrace_.draw(canvas, g, Look::light, 0.0f,
                       static_cast<float>(lerp(0.28f, 0.92f, static_cast<float>(std::clamp(p.gFdn, 0.0, 1.0)))));

        // DVN contour curve in Cobalt Cyan-Blue
        dvnTrace_.setTint(dvnColour());
        dvnTrace_.set(p.dvnEnv, 0.0f, 1.08f);
        dvnTrace_.draw(canvas, g, Look::light, -1.0f,
                       static_cast<float>(lerp(0.28f, 0.95f, static_cast<float>(std::clamp(p.gDvn, 0.0, 1.0)))));

        // Combined hybrid envelope outline in studio ink
        totalTrace_.set(p.totalEnv, 0.0f, 1.08f);
        totalTrace_.draw(canvas, g, Look::ink, -1.0f, 0.85f);

        // Live energy pulse sheen along bottom when sounding
        if (sounding && (eng.dvnLevel > 0.01f || eng.fdnLevel > 0.01f)) {
            const float levelW = g.plotW() * std::clamp(std::max(eng.dvnLevel, eng.fdnLevel), 0.0f, 1.0f);
            canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.28f));
            canvas.rectangle(g.plotX(), yZero - g.px(2.5f), levelW, g.px(2.5f));
        }

        // Choke acoustic door shutter overlay when Choke is active or closing
        const float doorShut = 1.0f - std::clamp(eng.chokeGate, 0.0f, 1.0f);
        if (p.choke || doorShut > 0.02f) {
            const float shut = p.choke ? std::max(doorShut, 0.72f) : doorShut;
            const float curtainW = g.plotW() * shut;
            canvas.setColor(hba::ui::colour::withAlpha(t.bg, 0.58f * shut));
            canvas.rectangle(g.plotX() + g.plotW() - curtainW, g.plotY(), curtainW, g.plotH());
            vline(canvas, g.plotX() + g.plotW() - curtainW, g.plotY(), g.plotH(), std::max(1.0f, g.px(1.5f)),
                  hba::ui::colour::withAlpha(t.alert, 0.85f));
            caps(canvas, ctx_, "CHOKED", g.plotX() + g.plotW() - g.px(66.0f), g.plotY() + g.px(6.0f), g.px(10.0f), 0.9f,
                 8.5f, visage::Font::kRight, g.px(60.0f), t.alert);
        } else if (p.freeze) {
            caps(canvas, ctx_, "FROZEN CLOUD", g.plotX() + g.plotW() - g.px(96.0f), g.plotY() + g.px(6.0f), g.px(10.0f),
                 0.95f, 8.5f, visage::Font::kRight, g.px(90.0f), fdnColour());
        }

        // Handle index tags & legend
        const auto u0 = g.unitOf(0);
        text(canvas, ctx_, "DVN", g.toX(u0.x) + g.px(9.0f), g.toY(u0.y) - g.px(18.0f), g.px(32.0f), g.px(13.0f), 9.5f,
             0.95f, Weight::semibold, visage::Font::kLeft, dvnColour());
        const auto u1 = g.unitOf(fdnHandle_);
        text(canvas, ctx_, "FDN", g.toX(u1.x) + g.px(9.0f), g.toY(u1.y) - g.px(18.0f), g.px(32.0f), g.px(13.0f), 9.5f,
             0.95f, Weight::semibold, visage::Font::kLeft, fdnCol);

        float lx = g.plotX() + g.plotW();
        const auto legend = [&](const std::string& label, unsigned colour, float alpha) {
            const float w = hba::kit::capsWidth(ctx_, label, 8.5f);
            lx -= w;
            caps(canvas, ctx_, label, lx, g.px(10.0f), g.px(10.0f), alpha, 8.5f, visage::Font::kLeft, 0.0f, colour);
            lx -= g.px(14.0f);
        };
        legend("HYBRID", hba::kit::kInk, 0.85f);
        legend("FDN 8\xc3\x97"
               "8",
               fdnCol, 0.95f);
        legend("VELVET", dvnColour(), 0.95f);
    }

    Context& ctx_;
    std::shared_ptr<Pictured> pictured_;
    std::size_t fdnHandle_ = 0;
    Trace dvnTrace_, fdnTrace_, totalTrace_, ghost_;
};

// Interactive 8-wall virtual acoustic chamber: reflects Size (geometry scale), Diffusion (Kronecker butterfly web),
// Shimmer (inner harmonic prism), Freeze (crystalline lock), and live Doppler wall-motion wave rings.
// Drag horizontally/vertically to sweep Size live with Doppler pitch bend; click without dragging opens Space page.
class ChamberPicture final : public visage::Frame, public Live {
  public:
    ChamberPicture(Context& ctx, std::shared_ptr<Pictured> pictured) : ctx_(ctx), pictured_(std::move(pictured)) {
        ctx_.live.push_back(this);
        spot_ = std::make_unique<Hotspot>(
            ctx_,
            [this] {
                return "Virtual chamber, Size " + ctx_.model.format(ParamId::size, ctx_.model.get(ParamId::size)) +
                       ", open Space page";
            },
            [this] { ctx_.setFocus(Focus::space); });
        addChild(spot_.get());
    }
    ~ChamberPicture() override {
        if (gestureOpen_)
            ctx_.model.end(ParamId::size);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override { spot_->setBounds(0.0f, 0.0f, width(), height()); }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = key();
        if (k != drawnKey_ || ctx_.model.sounding()) {
            spot_->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = key();
        const auto& t = ctx_.theme;
        const Pictures& p = pictured_->now();
        const auto& eng = ctx_.model.visuals().engine;

        const float cx = width() * 0.5f;
        const float cy = height() * 0.52f;
        const float minDim = std::min(width(), height());
        const float sizeNorm =
            std::clamp(std::log(static_cast<float>(p.size) / 0.20f) / std::log(3.0f / 0.20f), 0.0f, 1.0f);
        const float outerR = minDim * (0.20f + 0.24f * sizeNorm);
        const float innerR = outerR * (0.46f + 0.16f * static_cast<float>(p.diffusion));
        const float line = std::max(1.0f, ctx_.px(1.25f));

        // Live acoustic energy bloom inside the chamber breathing with the FDN tail
        const float energy = std::clamp(std::max(eng.fdnLevel, eng.dvnLevel * 0.7f), 0.0f, 1.0f);
        if (energy > 0.015f) {
            const float bloomR = innerR * (0.65f + 0.55f * energy);
            const unsigned bloomCol = p.shimmer > 0.15 ? shimmerColour() : fdnColour();
            canvas.setColor(hba::ui::colour::withAlpha(bloomCol, 0.16f * energy));
            canvas.circle(cx - bloomR, cy - bloomR, bloomR * 2.0f);
        }

        // Subtle acoustic wave rings radiating when Doppler wall velocity is non-zero
        const float vel = std::abs(eng.wallVelocity);
        if (vel > 0.02f || dragging_) {
            const float doppAlpha = std::clamp(vel * 0.65f + (dragging_ ? 0.22f : 0.0f), 0.0f, 0.65f);
            for (int ring = 1; ring <= 2; ++ring) {
                const float r = outerR + ctx_.px(static_cast<float>(ring) * 8.0f * (0.6f + vel));
                canvas.setColor(hba::ui::colour::withAlpha(dvnColour(), doppAlpha / static_cast<float>(ring)));
                canvas.ring(cx - r, cy - r, r * 2.0f, std::max(1.0f, ctx_.px(1.0f)));
            }
        }

        // 8 octagon vertices = the 8 Kronecker FDN delay lines (scaled by active Geometry ratio)
        const auto& geomMs = fdnGeometryMs(p.geometry);
        const double geomMax = geomMs[kFdnLines - 1];
        std::array<visage::Point, kFdnLines> outer{}, inner{};
        for (int i = 0; i < kFdnLines; ++i) {
            const float a = -std::numbers::pi_v<float> * 0.5f +
                            2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(kFdnLines);
            const float lineRatio = static_cast<float>(geomMs[static_cast<std::size_t>(i)] / std::max(geomMax, 1.0));
            const float geomScale = p.geometry == FdnGeometry::plate       ? 0.88f
                                    : p.geometry == FdnGeometry::cathedral ? 1.08f
                                                                           : 1.0f;
            const float rOut = outerR * geomScale * (0.76f + 0.26f * lineRatio);
            const float rIn = innerR * geomScale * (0.80f + 0.22f * lineRatio);
            outer[static_cast<std::size_t>(i)] = {cx + rOut * std::cos(a), cy + rOut * std::sin(a)};
            inner[static_cast<std::size_t>(i)] = {
                cx + rIn * std::cos(a + (p.geometry == FdnGeometry::harmonic ? 0.0f : 0.14f)),
                cy + rIn * std::sin(a + (p.geometry == FdnGeometry::harmonic ? 0.0f : 0.14f))};
        }

        // Kronecker butterfly scattering web (brightens with Diffusion)
        const float webAlpha = (0.08f + 0.28f * static_cast<float>(p.diffusion)) * (hover_ ? 1.25f : 1.0f);
        canvas.setColor(hba::ui::colour::withAlpha(fdnColour(), webAlpha));
        for (int i = 0; i < kFdnLines; ++i) {
            const auto& a = outer[static_cast<std::size_t>(i)];
            const auto& b = outer[static_cast<std::size_t>((i + 3) % kFdnLines)];
            canvas.segment(a.x, a.y, b.x, b.y, std::max(1.0f, ctx_.px(0.9f)), true);
        }

        // Outer resonant walls (8 segments)
        const unsigned wallCol = p.choke ? t.alert : (p.freeze ? fdnColour() : dvnColour());
        const float wallAlpha = hover_ || dragging_ ? 0.95f : 0.72f;
        canvas.setColor(hba::ui::colour::withAlpha(wallCol, wallAlpha));
        for (int i = 0; i < kFdnLines; ++i) {
            const auto& a = outer[static_cast<std::size_t>(i)];
            const auto& b = outer[static_cast<std::size_t>((i + 1) % kFdnLines)];
            canvas.segment(a.x, a.y, b.x, b.y, line * (dragging_ ? 1.4f : 1.0f), true);
            // Vertex spoke connecting outer chamber to inner aperture
            canvas.setColor(t.inkA(0.16f));
            canvas.segment(a.x, a.y, inner[static_cast<std::size_t>(i)].x, inner[static_cast<std::size_t>(i)].y,
                           std::max(1.0f, ctx_.px(0.8f)), true);
            canvas.setColor(hba::ui::colour::withAlpha(wallCol, wallAlpha));
        }

        // Inner nonlinear shimmer prism
        const unsigned innerCol =
            hba::ui::colour::lerpArgb(t.inkA(0.55f), shimmerColour(), static_cast<float>(p.shimmer));
        canvas.setColor(hba::ui::colour::withAlpha(innerCol, 0.35f + 0.55f * static_cast<float>(p.shimmer)));
        for (int i = 0; i < kFdnLines; ++i) {
            const auto& a = inner[static_cast<std::size_t>(i)];
            const auto& b = inner[static_cast<std::size_t>((i + 1) % kFdnLines)];
            canvas.segment(a.x, a.y, b.x, b.y, line, true);
        }

        // Centre focal readout (Size multiplier + live Doppler hint)
        const std::string sizeText = ctx_.model.format(ParamId::size, static_cast<float>(p.size));
        text(canvas, ctx_, sizeText, cx - ctx_.px(44.0f), cy - ctx_.px(8.0f), ctx_.px(88.0f), ctx_.px(16.0f), 11.5f,
             0.90f, Weight::semibold, visage::Font::kCenter);
        caps(canvas, ctx_, vel > 0.04f ? "DOPPLER" : "DRAG SIZE", cx - ctx_.px(46.0f), height() - ctx_.px(14.0f),
             ctx_.px(10.0f), vel > 0.04f ? 0.85f : 0.38f, 8.0f, visage::Font::kCenter, ctx_.px(92.0f),
             vel > 0.04f ? dvnColour() : hba::kit::kInk);
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hover_ = true;
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = false;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.isRightButton()) {
            hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::size), e.position);
            return;
        }
        if (!e.isLeftButton() || dragging_)
            return;
        if (e.repeatClickCount() >= 2) {
            ctx_.model.begin(ParamId::size);
            ctx_.model.set(ParamId::size, spec(ParamId::size).def);
            ctx_.model.end(ParamId::size);
            return;
        }
        dragging_ = true;
        moved_ = false;
        startY_ = e.position.y;
        startX_ = e.position.x;
        startNorm_ = toNormalised(spec(ParamId::size), ctx_.model.get(ParamId::size));
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        const float dx = e.position.x - startX_;
        const float dy = startY_ - e.position.y;
        if (!moved_ && std::hypot(dx, dy) < ctx_.px(3.0f))
            return;
        if (!moved_) {
            moved_ = true;
            ctx_.model.begin(ParamId::size);
            gestureOpen_ = true;
        }
        const float fine = e.isShiftDown() ? 0.25f : 1.0f;
        const float delta = (dy + dx * 0.6f) / std::max(ctx_.px(140.0f), 40.0f) * fine;
        const float norm = std::clamp(startNorm_ + delta, 0.0f, 1.0f);
        ctx_.model.set(ParamId::size, fromNormalised(spec(ParamId::size), norm));
        redraw();
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (!dragging_ || (!e.isLeftButton() && !e.isCancelled()))
            return;
        dragging_ = false;
        if (gestureOpen_) {
            ctx_.model.end(ParamId::size);
            gestureOpen_ = false;
        } else if (!moved_) {
            ctx_.setFocus(Focus::space);
        }
        redraw();
    }
    bool mouseWheel(const visage::MouseEvent& e) override {
        if (dragging_)
            return true;
        const float turn = hba::kit::WheelSteps::notches(e);
        if (turn == 0.0f)
            return false;
        const float step = turn * (e.isShiftDown() ? 0.01f : 0.035f);
        const float curNorm = toNormalised(spec(ParamId::size), ctx_.model.get(ParamId::size));
        const float nextNorm = std::clamp(curNorm + step, 0.0f, 1.0f);
        ctx_.model.beginNudge(static_cast<int>(ParamId::size));
        ctx_.model.set(ParamId::size, fromNormalised(spec(ParamId::size), nextNorm));
        ctx_.model.end(ParamId::size);
        redraw();
        return true;
    }

  private:
    float key() {
        const Pictures& p = pictured_->now();
        const auto& eng = ctx_.model.visuals().engine;
        Key k;
        k(p.size)(p.diffusion)(p.shimmer)(static_cast<double>(p.geometry))(p.freeze ? 1.0 : 0.0)(p.choke ? 1.0 : 0.0);
        k(std::round(static_cast<double>(eng.wallVelocity) * 40.0))(hover_ ? 1.0 : 0.0)(dragging_ ? 1.0 : 0.0);
        return k.asFloat();
    }

    Context& ctx_;
    std::shared_ptr<Pictured> pictured_;
    std::unique_ptr<Hotspot> spot_;
    bool hover_ = false;
    bool dragging_ = false;
    bool moved_ = false;
    bool gestureOpen_ = false;
    float startX_ = 0.0f, startY_ = 0.0f, startNorm_ = 0.5f;
    float drawnKey_ = -1.0f;
};

class Stage final : public Panel {
  public:
    Stage(Context& ctx, std::shared_ptr<Pictured> pictured)
        : Panel(ctx), pictured_(std::move(pictured)), envPic_(ctx, pictured_) {
        setName("Stage");
        envGraph_ = &add<Graph>(ctx);
        envPic_.attach(*envGraph_);
        envGraph_->animate = [&ctx] { return ctx.model.sounding(); };

        chamber_ = &add<ChamberPicture>(ctx, pictured_);
        balance_ = &add<hba::kit::Tape>(ctx, ParamId::balance, "DVN \xe2\x86\x94 FDN");
        balance_->setCompact(true);
        balance_->setLive([&ctx] { return ctx.model.played(static_cast<int>(ParamId::balance)); });
        choke_ = &add<hba::kit::Toggle>(ctx, ParamId::choke, "Choke");
        freeze_ = &add<hba::kit::Toggle>(ctx, ParamId::freeze, "Freeze");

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
        envGraph_->setBounds(px(kEnvX), px(kHeroY), px(kEnvW), px(kHeroH));
        chamber_->setBounds(px(kChamberX + 12.0f), px(kHeroY + 26.0f), px(kChamberW - 24.0f), px(142.0f));
        balance_->setBounds(px(kChamberX + 14.0f), px(kHeroY + 186.0f), px(158.0f), px(46.0f));
        choke_->setBounds(px(kChamberX + 188.0f), px(kHeroY + 188.0f), px(124.0f), px(20.0f));
        freeze_->setBounds(px(kChamberX + 188.0f), px(kHeroY + 214.0f), px(124.0f), px(20.0f));
        sources_->setBounds(px(560.0f), px(12.0f), px(660.0f), px(26.0f));
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - colW * 0.5f, px(kMiniY - 4.0f), colW,
                                                              px(kStationLine + 44.0f - kMiniY));
    }

    void tick() override {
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
        for (const auto& [x, w] : {std::pair{kEnvX, kEnvW}, std::pair{kChamberX, kChamberW}})
            panelBackground(canvas, context_, px(x), px(kHeroY), px(w), px(kHeroH));
        caps(canvas, context_, "CHAMBER  \xc2\xb7  APERTURE DOORS", px(kChamberX + 14.0f), px(kHeroY + 10.0f),
             px(10.0f), 0.5f, 8.5f);
        drawSummary(canvas);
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
            context_.openStation(kStations[static_cast<std::size_t>(st)].focus);
    }

  private:
    float stationX(int i) const {
        return px(kMarginX + kStageW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }
    int stationAt(float x, float y) const {
        if (y < px(kMiniY - 6.0f) || y > px(kStationLine + 44.0f))
            return -1;
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const int i = static_cast<int>(std::floor((x - px(kMarginX)) / colW));
        return i >= 0 && i < kStationCount ? i : -1;
    }

    float drawKey() {
        auto& m = context_.model;
        Key k;
        k(static_cast<double>(context_.focus))(m.wiredKey())(m.sounding() ? 1.0 : 0.0)(pictured_->key());
        for (const auto id : {ParamId::shimmerShift, ParamId::choke, ParamId::freeze, ParamId::subLock,
                              ParamId::mixLock, ParamId::envSource, ParamId::limit, ParamId::geometry, ParamId::dvnSync,
                              ParamId::dvnBeats, ParamId::preDelaySync, ParamId::preDelayBeats, ParamId::midiDoor})
            k(static_cast<double>(m.get(id)));
        const auto& v = m.visuals();
        for (const float db : {v.peakDbLeft, v.peakDbRight, v.inPeakDbLeft, v.inPeakDbRight, v.gainReductionDb})
            k(std::round(static_cast<double>(std::max(db, -90.0f))));
        k(std::round(static_cast<double>(v.engine.duckGain) * 100.0));
        return k.asFloat();
    }

    void drawSummary(visage::Canvas& canvas) {
        auto& m = context_.model;
        const std::string lenText = flagOf(context_, ParamId::dvnSync)
                                        ? choiceText(context_, ParamId::dvnBeats)
                                        : m.format(ParamId::dvnLength, m.get(ParamId::dvnLength));
        std::string line = shapeLabel(m.get(ParamId::shape)) + " " + lenText + "  +  " +
                           choiceText(context_, ParamId::geometry) + " " +
                           (flagOf(context_, ParamId::freeze) ? std::string("Frozen")
                                                              : m.format(ParamId::decay, m.get(ParamId::decay)));
        if (m.get(ParamId::shimmer) > 0.02f)
            line += "  \xc2\xb7  " + choiceText(context_, ParamId::shimmerShift);
        const auto door = static_cast<MidiDoor>(choiceOf(context_, ParamId::midiDoor));
        if (door != MidiDoor::off)
            line += std::string("  \xc2\xb7  MIDI ") + (door == MidiDoor::gate ? "Gate" : "Choke");
        else if (flagOf(context_, ParamId::choke))
            line += "  \xc2\xb7  Choked";
        text(canvas, context_, line, px(kMarginX), px(16.0f), px(480.0f), px(18.0f), 13.0f, 0.82f, Weight::medium);
    }

    void drawMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const Pictures& p = pictured_->now();
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const float w = colW - px(60.0f), h = px(kMiniH);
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
            case Focus::envelope:
                curve(p.dvnEnv, 0.0f, 1.05f, hba::ui::colour::withAlpha(dvnColour(), 0.92f * bright));
                break;
            case Focus::space:
                curve(p.fdnEnv, 0.0f, 1.05f, hba::ui::colour::withAlpha(fdnColour(), 0.92f * bright));
                break;
            case Focus::shimmer:
                curve(p.driveTransfer, -1.0f, 1.0f,
                      hba::ui::colour::withAlpha(p.shimmer > 0.05 ? shimmerColour() : t.ink, 0.9f * bright));
                break;
            case Focus::tone:
                curve(p.toneDb, kFloorDb, kCeilingDb, t.inkA(0.88f * bright));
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
        const float y = px(kStationLine);
        hline(canvas, px(kMarginX), y, px(kStageW), 1.0f, t.inkA(0.08f));
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float glow = glow_[static_cast<std::size_t>(i)].value;
            const float cx = stationX(i);
            if (!on && glow > 0.01f) {
                canvas.setColor(t.inkA(0.04f * glow));
                canvas.roundedRectangle(cx - colW * 0.44f, px(kMiniY - 2.0f), colW * 0.88f,
                                        px(kStationLine + 42.0f - kMiniY), px(5.0f));
            }
            if (on) {
                const unsigned accent = st.focus == Focus::space     ? fdnColour()
                                        : st.focus == Focus::shimmer ? shimmerColour()
                                                                     : t.accent;
                canvas.setColor(accent);
                canvas.rectangle(cx - colW * 0.36f, y - px(1.0f), colW * 0.72f, px(2.0f));
            }
            text(canvas, context_, st.name, cx - colW * 0.5f, y + px(7.0f), colW, px(16.0f), 11.2f,
                 on ? 0.98f : lerp(0.58f, 0.88f, glow), on ? Weight::semibold : Weight::medium, visage::Font::kCenter);
            text(canvas, context_, stationValue(context_, st.focus), cx - colW * 0.5f, y + px(24.0f), colW, px(14.0f),
                 9.5f, on ? 0.72f : 0.40f, Weight::regular, visage::Font::kCenter);
        }
    }

    std::shared_ptr<Pictured> pictured_;
    SpaceEnvelopePicture envPic_;
    Graph* envGraph_ = nullptr;
    ChamberPicture* chamber_ = nullptr;
    hba::kit::Tape* balance_ = nullptr;
    hba::kit::Toggle* choke_ = nullptr;
    hba::kit::Toggle* freeze_ = nullptr;
    hba::kit::SourceStrip* sources_ = nullptr;
    std::vector<Hotspot*> stations_;
    float syncedKey_ = -1.0f;
    std::array<Smooth, kStationCount> glow_{};
    std::array<visage::GraphData, kStationCount> minis_{};
    int hover_ = -1;
    float drawnKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context, std::shared_ptr<Pictured> pictured) {
    return std::make_unique<Stage>(context, std::move(pictured));
}

} // namespace ap::ui
