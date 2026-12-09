// SPDX-License-Identifier: AGPL-3.0-or-later
// Coriolis's hero stage:
//   - Left/Center Hero (Orbital Morph Arena): 4 interactive audio-reactive FX Node Orbs (A, B, C, D)
//     whose spatial layout smoothly morphs with the active DP/4 topology (Serial, Dual, Quad, Cross),
//     live glowing signal & bipolar cross-feedback plasma filaments (B->A, D->C, Spiral), and a tactile
//     live-playable Morph Orb (drag Morph X x Swirl Y with optional critically-damped Spring return,
//     comet trail, live Env->Morph recoil ring, double-click recenter, and click-any-node focus).
//   - Right Performance Console: Topology selector, Spring/Latch & Freeze tactile controls, and
//     compact live tapes for Morph, Swirl, Spiral, Env->Morph, and Mix.
//   - Bottom Station Strip: 7 stations (Node A, Node B, Node C, Node D, Routing, Tone, Output).
#include "panels.h"
#include "pictures.h"

#include <hba/kit/controls.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/learn.h>
#include <hba/kit/mod.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

namespace co::ui {

namespace {

using hba::kit::Hotspot;
using hba::kit::Tape;
using hba::kit::TextButton;
using hba::kit::TokenRow;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kHeroY = 44.0f;
constexpr float kHeroH = 252.0f;
constexpr float kArenaX = kMarginX;
constexpr float kArenaW = 848.0f;
constexpr float kConsoleX = kArenaX + kArenaW + 16.0f;
constexpr float kConsoleW = kMarginX + kStageW - kConsoleX;
constexpr float kStationY = 314.0f;
constexpr float kStationH = 78.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Node A", Focus::nodeA},
    {"Node B", Focus::nodeB},
    {"Node C", Focus::nodeC},
    {"Node D", Focus::nodeD},
    {"Routing", Focus::routing},
    {"Tone", Focus::tone},
    {"Output", Focus::output},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string signedPct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%+d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::nodeA:
    case Focus::nodeB:
    case Focus::nodeC:
    case Focus::nodeD: {
        const int n = static_cast<int>(f);
        return choiceText(ctx, nodeParam(n, NodeField::engine)) + "  " + pct(m.get(nodeParam(n, NodeField::level)));
    }
    case Focus::routing:
        return choiceText(ctx, ParamId::topology) + "  " + signedPct(m.get(ParamId::fbSpiral));
    case Focus::tone:
        return choiceText(ctx, ParamId::filterModel) + "  " + hzText(m.get(ParamId::subShieldHz));
    case Focus::output:
        return pct(m.get(ParamId::mix)) + (flagOf(ctx, ParamId::mixLock) ? " lock" : "") + "  " +
               m.format(ParamId::outputGain, m.get(ParamId::outputGain));
    default:
        return {};
    }
}

void panelBackground(visage::Canvas& canvas, const Context& ctx, float x, float y, float w, float h) {
    const auto& t = ctx.theme;
    canvas.setColor(visage::Brush::vertical(visage::Color(t.inkA(0.036f)), visage::Color(t.inkA(0.012f))));
    canvas.roundedRectangle(x, y, w, h, ctx.px(6.0f));
    canvas.setColor(t.inkA(0.075f));
    canvas.roundedRectangleBorder(x, y, w, h, ctx.px(6.0f), 1.0f);
}

// Quadratic Bezier stroke for curved signal and cross-feedback plasma filaments.
void drawFilament(visage::Canvas& canvas, float x0, float y0, float cx, float cy, float x1, float y1, float thick,
                  unsigned colour, float clipW, float clipH) {
    constexpr int kSteps = 22;
    visage::Path path;
    for (int i = 0; i <= kSteps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSteps);
        const float u = 1.0f - t;
        const float x = u * u * x0 + 2.0f * u * t * cx + t * t * x1;
        const float y = u * u * y0 + 2.0f * u * t * cy + t * t * y1;
        if (i == 0)
            path.moveTo(x, y);
        else
            path.lineTo(x, y);
    }
    canvas.setColor(colour);
    canvas.stroke(path, 0.0f, 0.0f, clipW, clipH, thick, visage::Path::Join::Round, visage::Path::EndCap::Round);
}

// Target normalized node positions (in arena [0, 1] x [0, 1]) for each DP/4 topology.
std::array<visage::Point, kNodeCount> topologyNodeAnchors(Topology topo) {
    switch (topo) {
    case Topology::serial:
        return {{{0.16f, 0.30f}, {0.39f, 0.72f}, {0.61f, 0.28f}, {0.84f, 0.70f}}};
    case Topology::dual:
        return {{{0.24f, 0.26f}, {0.76f, 0.26f}, {0.24f, 0.74f}, {0.76f, 0.74f}}};
    case Topology::quad:
        return {{{0.16f, 0.50f}, {0.38f, 0.24f}, {0.62f, 0.76f}, {0.84f, 0.50f}}};
    case Topology::cross:
    case Topology::count:
        return {{{0.22f, 0.28f}, {0.78f, 0.72f}, {0.22f, 0.72f}, {0.78f, 0.28f}}};
    }
    return {{{0.16f, 0.30f}, {0.39f, 0.72f}, {0.61f, 0.28f}, {0.84f, 0.70f}}};
}

// Interactive 2D Orbital Morph Arena with 4 sculpted FX Node Orbs, glowing filaments, and Spring/Latch Morph Orb.
class OrbitalArena final : public visage::Frame, public Live, public Context::Settler {
  public:
    explicit OrbitalArena(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        ctx_.settlers.push_back(this);
        const auto initPos = topologyNodeAnchors(static_cast<Topology>(choiceOf(ctx_, ParamId::topology)));
        for (int n = 0; n < kNodeCount; ++n) {
            const auto un = static_cast<std::size_t>(n);
            nodeX_[un].snap(initPos[un].x);
            nodeY_[un].snap(initPos[un].y);
            nodeSpots_[un] = std::make_unique<Hotspot>(
                ctx_,
                [this, n] {
                    static constexpr std::array<const char*, 4> kNames{"Node A", "Node B", "Node C", "Node D"};
                    return std::string(kNames[static_cast<std::size_t>(n)]) + ": " +
                           choiceText(ctx_, nodeParam(n, NodeField::engine)) + ", open editor";
                },
                [this, n] { ctx_.setFocus(static_cast<Focus>(n)); });
            addChild(nodeSpots_[un].get());
        }
        orbSpot_ = std::make_unique<Hotspot>(
            ctx_,
            [this] {
                return "Morph Orb, Morph " + ctx_.model.format(ParamId::morph, ctx_.model.get(ParamId::morph)) +
                       ", Swirl " + ctx_.model.format(ParamId::swirl, ctx_.model.get(ParamId::swirl));
            },
            [this] { ctx_.setFocus(Focus::routing); });
        addChild(orbSpot_.get());
        for (auto& spot : nodeSpots_) {
            spot->setRow(&spotRow_);
            spotRow_.push_back(spot.get());
        }
        orbSpot_->setRow(&spotRow_);
        spotRow_.push_back(orbSpot_.get());
    }

    ~OrbitalArena() override {
        finishGesture();
        std::erase(ctx_.settlers, static_cast<Context::Settler*>(this));
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void settle(int param) override {
        if (param != static_cast<int>(ParamId::morph) && param != static_cast<int>(ParamId::swirl))
            return;
        if (springing_) {
            springing_ = false;
            velM_ = velS_ = 0.0f;
            trailCount_ = 0;
            finishGesture();
            redraw();
        }
    }

    void resized() override { syncHotspots(); }

    void tick() override {
        if (!isDrawing())
            return;

        bool dirty = false;
        const auto topo = static_cast<Topology>(choiceOf(ctx_, ParamId::topology));
        const auto anchors = topologyNodeAnchors(topo);
        for (int n = 0; n < kNodeCount; ++n) {
            const auto un = static_cast<std::size_t>(n);
            nodeX_[un].target = anchors[un].x;
            nodeY_[un].target = anchors[un].y;
            if (nodeX_[un].step(ctx_.dt, 0.085f))
                dirty = true;
            if (nodeY_[un].step(ctx_.dt, 0.085f))
                dirty = true;
        }

        // Exact closed-form critically damped Spring return (zeta = 1, unconditionally stable at all dt and
        // springTime).
        if (springing_) {
            const float curM = ctx_.model.get(ParamId::morph);
            const float curS = ctx_.model.get(ParamId::swirl);
            const bool externalChange = !flagOf(ctx_, ParamId::springMode) || std::abs(curM - lastSpringM_) > 1.0e-3f ||
                                        std::abs(curS - lastSpringS_) > 1.0e-3f;
            if (externalChange) {
                springing_ = false;
                velM_ = velS_ = 0.0f;
                trailCount_ = 0;
                finishGesture();
            } else {
                const float dt = std::clamp(ctx_.dt, 1.0e-4f, 0.05f);
                const float springSec = std::clamp(ctx_.model.get(ParamId::springTime) * 0.001f, 0.06f, 1.2f);
                const float omega = 6.2f / springSec;
                const float decay = std::exp(-omega * dt);
                const auto stepAxis = [&](float x, float anchor, float& v) noexcept {
                    const float x0 = x - anchor;
                    const float v0 = v;
                    const float c2 = v0 + omega * x0;
                    const float xNext = anchor + decay * (x0 + c2 * dt);
                    v = decay * (v0 - omega * c2 * dt);
                    return std::clamp(xNext, 0.0f, 1.0f);
                };

                float nextM = stepAxis(curM, springAnchorM_, velM_);
                float nextS = stepAxis(curS, springAnchorS_, velS_);
                const bool settled = std::abs(nextM - springAnchorM_) < 0.0015f && std::abs(velM_) < 0.004f &&
                                     std::abs(nextS - springAnchorS_) < 0.0015f && std::abs(velS_) < 0.004f;
                if (settled) {
                    nextM = springAnchorM_;
                    nextS = springAnchorS_;
                    velM_ = velS_ = 0.0f;
                    springing_ = false;
                    trailCount_ = 0;
                }
                ctx_.model.set(ParamId::morph, nextM);
                ctx_.model.set(ParamId::swirl, nextS);
                lastSpringM_ = nextM;
                lastSpringS_ = nextS;
                if (!settled) {
                    const auto& eng = ctx_.model.visuals().engine;
                    const float liveM = ctx_.model.sounding()
                                            ? std::clamp(eng.effectiveMorph, 0.0f, 1.0f)
                                            : std::clamp(ctx_.model.restParams()[ParamId::morph], 0.0f, 1.0f);
                    const float liveS = ctx_.model.sounding()
                                            ? std::clamp(eng.effectiveSwirl, 0.0f, 1.0f)
                                            : std::clamp(ctx_.model.restParams()[ParamId::swirl], 0.0f, 1.0f);
                    pushTrail(liveM, liveS);
                }
                if (!springing_)
                    finishGesture();
            }
            dirty = true;
        }

        const float k = key();
        if (dirty || k != drawnKey_ || ctx_.model.sounding() || dragging_) {
            syncHotspots();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = key();
        const auto& t = ctx_.theme;
        const auto& eng = ctx_.model.visuals().engine;
        const bool sounding = ctx_.model.sounding();
        const bool frozen = flagOf(ctx_, ParamId::freeze);
        const bool springOn = flagOf(ctx_, ParamId::springMode);
        const auto topo = static_cast<Topology>(choiceOf(ctx_, ParamId::topology));

        panelBackground(canvas, ctx_, 0.0f, 0.0f, width(), height());

        const float padX = ctx_.px(38.0f);
        const float padY = ctx_.px(28.0f);
        const float innerW = std::max(1.0f, width() - padX * 2.0f);
        const float innerH = std::max(1.0f, height() - padY * 2.0f);
        const float cx = width() * 0.5f;
        const float cy = height() * 0.5f;

        // Subtle orbital polar coordinate rings & morph crosshair axes.
        for (int rIdx = 1; rIdx <= 3; ++rIdx) {
            const float rad = std::min(innerW, innerH) * (0.17f * static_cast<float>(rIdx));
            canvas.setColor(t.inkA(rIdx == 2 ? 0.065f : 0.038f));
            canvas.ring(cx - rad, cy - rad, rad * 2.0f, 1.0f);
        }
        hline(canvas, padX, cy, innerW, 1.0f, t.inkA(0.055f));
        vline(canvas, cx, padY, innerH, 1.0f, t.inkA(0.055f));

        // Subtle axis captions & header telemetry.
        caps(canvas, ctx_, "ORBITAL MORPH ARENA", ctx_.px(14.0f), ctx_.px(9.0f), ctx_.px(10.0f), 0.52f, 8.5f,
             visage::Font::kLeft, ctx_.px(220.0f), hba::kit::kInk);
        caps(canvas, ctx_,
             springOn ? "SPRING ARMED  \xc2\xb7  SHIFT-CLICK MUTE" : "DRAG ORB  \xc2\xb7  R-CLICK / SHIFT NODE",
             width() - ctx_.px(266.0f), ctx_.px(9.0f), ctx_.px(10.0f), springOn ? 0.85f : 0.44f, 8.3f,
             visage::Font::kRight, ctx_.px(252.0f), springOn ? morphColour() : hba::kit::kInk);

        caps(canvas, ctx_, "MORPH A", ctx_.px(14.0f), height() - ctx_.px(16.0f), ctx_.px(10.0f), 0.36f, 7.8f,
             visage::Font::kLeft, ctx_.px(80.0f));
        caps(canvas, ctx_, "MORPH B", width() - ctx_.px(94.0f), height() - ctx_.px(16.0f), ctx_.px(10.0f), 0.36f, 7.8f,
             visage::Font::kRight, ctx_.px(80.0f));

        // Resolve smoothed pixel centers of Nodes A..D.
        std::array<visage::Point, kNodeCount> pts{};
        for (int n = 0; n < kNodeCount; ++n) {
            const auto un = static_cast<std::size_t>(n);
            pts[un] = {padX + nodeX_[un].value * innerW, padY + nodeY_[un].value * innerH};
        }

        // Draw primary forward topology paths in quiet cool chrome.
        const unsigned pathCol = frozen ? hba::ui::colour::withAlpha(orbitColour(), 0.34f) : t.inkA(0.18f);
        const float pathW = std::max(1.0f, ctx_.px(1.5f));
        auto connectForward = [&](int a, int b, float bend) {
            const auto& p0 = pts[static_cast<std::size_t>(a)];
            const auto& p1 = pts[static_cast<std::size_t>(b)];
            const float mx = 0.5f * (p0.x + p1.x);
            const float my = 0.5f * (p0.y + p1.y) + ctx_.px(bend);
            drawFilament(canvas, p0.x, p0.y, mx, my, p1.x, p1.y, pathW, pathCol, width(), height());
        };
        if (topo == Topology::serial) {
            connectForward(0, 1, 20.0f);
            connectForward(1, 2, -20.0f);
            connectForward(2, 3, 20.0f);
        } else if (topo == Topology::dual) {
            connectForward(0, 1, -18.0f);
            connectForward(2, 3, 18.0f);
        } else if (topo == Topology::quad) {
            for (int n = 0; n < kNodeCount; ++n)
                drawFilament(canvas, cx, cy, 0.5f * (cx + pts[static_cast<std::size_t>(n)].x),
                             0.5f * (cy + pts[static_cast<std::size_t>(n)].y), pts[static_cast<std::size_t>(n)].x,
                             pts[static_cast<std::size_t>(n)].y, pathW, pathCol, width(), height());
        } else {
            connectForward(0, 1, -14.0f);
            connectForward(2, 3, 14.0f);
            connectForward(0, 3, -24.0f);
            connectForward(2, 1, 24.0f);
        }

        // Draw live glowing Cross-Feedback plasma filaments (B->A, D->C, Spiral D->A).
        const auto drawFbArc = [&](int from, int to, float amount, float energy, float bendY) {
            const float mag = std::abs(amount);
            if (mag < 0.015f)
                return;
            const auto& p0 = pts[static_cast<std::size_t>(from)];
            const auto& p1 = pts[static_cast<std::size_t>(to)];
            const float mx = 0.5f * (p0.x + p1.x);
            const float my = 0.5f * (p0.y + p1.y) + ctx_.px(bendY);
            const unsigned baseCol = amount >= 0.0f ? spiralColour() : orbitColour();
            const float alpha = std::clamp(0.18f + 0.55f * mag + (sounding ? 0.35f * energy : 0.0f), 0.12f, 0.95f);
            const float thick = ctx_.px(1.2f + 1.8f * mag + (sounding ? 1.4f * energy : 0.0f));
            // Outer glow pass + core filament pass.
            drawFilament(canvas, p0.x, p0.y, mx, my, p1.x, p1.y, thick * 2.5f,
                         hba::ui::colour::withAlpha(baseCol, alpha * 0.22f), width(), height());
            drawFilament(canvas, p0.x, p0.y, mx, my, p1.x, p1.y, thick, hba::ui::colour::withAlpha(baseCol, alpha),
                         width(), height());
        };
        drawFbArc(1, 0, ctx_.model.effective(ParamId::fbBtoA), eng.fbEnergyBtoA, -36.0f);
        drawFbArc(3, 2, ctx_.model.effective(ParamId::fbDtoC), eng.fbEnergyDtoC, 36.0f);
        drawFbArc(3, 0, ctx_.model.effective(ParamId::fbSpiral), eng.fbEnergySpiral, -58.0f);

        // Draw the four interactive sculpted Node Orbs (A, B, C, D).
        static constexpr std::array<const char*, kNodeCount> kLetters{"A", "B", "C", "D"};
        const float nodeR = ctx_.px(24.0f);
        for (int n = 0; n < kNodeCount; ++n) {
            const auto un = static_cast<std::size_t>(n);
            const auto& p = pts[un];
            const float lvl = ctx_.model.effective(nodeParam(n, NodeField::level));
            const float liveLvl = sounding ? eng.nodeLevel[un] : 0.0f;
            const bool selected = static_cast<int>(ctx_.focus) == n;
            const bool hovered = hoverNode_ == n;
            const unsigned col = nodeColour(n);

            // Live audio-reactive bloom halo.
            if (liveLvl > 0.015f || selected) {
                const float haloR = nodeR * (1.18f + 0.48f * liveLvl + (selected ? 0.14f : 0.0f));
                const float haloA = (selected ? 0.16f : 0.06f) + 0.22f * liveLvl;
                canvas.setColor(hba::ui::colour::withAlpha(col, haloA));
                canvas.circle(p.x - haloR, p.y - haloR, haloR * 2.0f);
            }

            // Dark obsidian disc.
            canvas.setColor(t.bg);
            canvas.circle(p.x - nodeR, p.y - nodeR, nodeR * 2.0f);

            // Crisp architectural ring scaled in brightness by level & focus; clearly dimmed when muted.
            const bool muted = lvl <= 0.01f;
            const float ringA = selected ? 0.96f : (muted ? 0.16f : (hovered ? 0.78f : (0.26f + 0.55f * lvl)));
            const float ringW = ctx_.px(selected ? 2.2f : 1.4f);
            canvas.setColor(hba::ui::colour::withAlpha(selected ? morphColour() : col, ringA));
            canvas.ring(p.x - nodeR, p.y - nodeR, nodeR * 2.0f, ringW);

            // Orbiting modulation satellite dot showing real-time LFO / orbital phase.
            if (!muted) {
                const float ph = eng.nodePhase[un] * 2.0f * std::numbers::pi_v<float>;
                const float sx = p.x + (nodeR + ctx_.px(5.0f)) * std::cos(ph);
                const float sy = p.y + (nodeR + ctx_.px(5.0f)) * std::sin(ph);
                const float dotR = ctx_.px(2.4f);
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.85f));
                canvas.circle(sx - dotR, sy - dotR, dotR * 2.0f);
            }

            // Node letter + legible obsidian-backed engine short name clear of orbiting satellite dot.
            text(canvas, ctx_, kLetters[un], p.x - ctx_.px(16.0f), p.y - ctx_.px(8.0f), ctx_.px(32.0f), ctx_.px(15.0f),
                 11.5f, muted ? 0.28f : (selected ? 0.98f : (0.55f + 0.40f * lvl)), Weight::semibold,
                 visage::Font::kCenter);
            const float lblY = p.y + nodeR + ctx_.px(9.5f);
            canvas.setColor(hba::ui::colour::withAlpha(t.bg, 0.78f));
            canvas.roundedRectangle(p.x - ctx_.px(44.0f), lblY - ctx_.px(1.5f), ctx_.px(88.0f), ctx_.px(13.0f),
                                    ctx_.px(3.0f));
            caps(canvas, ctx_, muted ? std::string("MUTED") : choiceText(ctx_, nodeParam(n, NodeField::engine)),
                 p.x - ctx_.px(48.0f), lblY, ctx_.px(11.0f), muted ? 0.34f : (selected ? 0.92f : 0.62f), 7.6f,
                 visage::Font::kCenter, ctx_.px(96.0f), selected ? morphColour() : hba::kit::kInk);
        }

        // Draw THE MORPH ORB (live playable X = Morph, Y = Swirl centerpiece!).
        const float restM = std::clamp(ctx_.model.restParams()[ParamId::morph], 0.0f, 1.0f);
        const float restS = std::clamp(ctx_.model.restParams()[ParamId::swirl], 0.0f, 1.0f);
        const float liveM = sounding ? std::clamp(eng.effectiveMorph, 0.0f, 1.0f) : restM;
        const float liveS = sounding ? std::clamp(eng.effectiveSwirl, 0.0f, 1.0f) : restS;

        const float restX = padX + restM * innerW;
        const float restY = padY + (1.0f - restS) * innerH;
        const float orbX = padX + liveM * innerW;
        const float orbY = padY + (1.0f - liveS) * innerH;

        // Elastic spring anchor tether while dragging or springing back.
        if (springOn && (dragging_ || springing_)) {
            const float ancX = padX + springAnchorM_ * innerW;
            const float ancY = padY + (1.0f - springAnchorS_) * innerH;
            canvas.setColor(hba::ui::colour::withAlpha(morphColour(), 0.45f));
            canvas.segment(ancX, ancY, orbX, orbY, std::max(1.0f, ctx_.px(1.4f)), true);
            const float ancR = ctx_.px(4.0f);
            canvas.ring(ancX - ancR, ancY - ancR, ancR * 2.0f, std::max(1.0f, ctx_.px(1.2f)));
        }

        // Luminous cyan-to-violet plasma comet ribbon while playing the orb with the mouse.
        if (trailCount_ >= 2) {
            for (int i = 1; i < trailCount_; ++i) {
                const float frac = static_cast<float>(i) / static_cast<float>(trailCount_);
                const auto& p0 = trail_[static_cast<std::size_t>(i - 1)];
                const auto& p1 = trail_[static_cast<std::size_t>(i)];
                const float x0 = padX + p0.x * innerW;
                const float y0 = padY + (1.0f - p0.y) * innerH;
                const float x1 = padX + p1.x * innerW;
                const float y1 = padY + (1.0f - p1.y) * innerH;
                const unsigned segCol = hba::ui::colour::lerpArgb(orbitColour(), morphColour(), frac);
                canvas.setColor(hba::ui::colour::withAlpha(segCol, 0.14f + 0.48f * frac));
                canvas.segment(x0, y0, x1, y1, ctx_.px(1.6f + 5.2f * frac), true);
            }
        }
        for (int i = 0; i < trailCount_; ++i) {
            const float frac = static_cast<float>(i + 1) / static_cast<float>(trailCount_ + 1);
            const auto& tp = trail_[static_cast<std::size_t>(i)];
            const float tx = padX + tp.x * innerW;
            const float ty = padY + (1.0f - tp.y) * innerH;
            const float r = ctx_.px(1.8f + 4.8f * frac);
            const unsigned dotCol = hba::ui::colour::lerpArgb(orbitColour(), morphColour(), frac);
            canvas.setColor(hba::ui::colour::withAlpha(dotCol, 0.24f * frac));
            canvas.circle(tx - r, ty - r, r * 2.0f);
        }

        // Live Env->Morph impulse tether between resting and modulated orb position.
        if (sounding && (std::abs(orbX - restX) > 2.0f || std::abs(orbY - restY) > 2.0f)) {
            canvas.setColor(hba::ui::colour::withAlpha(spiralColour(), 0.55f));
            canvas.segment(restX, restY, orbX, orbY, std::max(1.0f, ctx_.px(1.5f)), true);
            const float rDot = ctx_.px(3.5f);
            canvas.setColor(t.inkA(0.35f));
            canvas.ring(restX - rDot, restY - rDot, rDot * 2.0f, 1.0f);
        }

        // Audio-reactive transient pulse ring expanding from the Morph Orb on input peaks.
        if (sounding && eng.envLevel > 0.06f) {
            const float env = std::clamp(eng.envLevel, 0.0f, 1.0f);
            const float pulseR = ctx_.px(17.0f + 26.0f * env);
            canvas.setColor(hba::ui::colour::withAlpha(spiralColour(), 0.44f * (1.0f - 0.55f * env)));
            canvas.ring(orbX - pulseR, orbY - pulseR, pulseR * 2.0f, std::max(1.0f, ctx_.px(1.5f)));
        }

        // Luminous Morph Orb halo + crisp inner core.
        const unsigned orbCol = frozen ? orbitColour() : morphColour();
        const float outerGlowR =
            ctx_.px(dragging_ ? 34.0f : (hoverOrb_ ? 28.0f : 24.0f)) + ctx_.px(sounding ? 12.0f * eng.envLevel : 0.0f);
        canvas.setColor(hba::ui::colour::withAlpha(orbCol, dragging_ ? 0.26f : 0.16f));
        canvas.circle(orbX - outerGlowR, orbY - outerGlowR, outerGlowR * 2.0f);

        const float midR = ctx_.px(13.5f);
        canvas.setColor(hba::ui::colour::withAlpha(orbCol, 0.35f));
        canvas.circle(orbX - midR, orbY - midR, midR * 2.0f);
        canvas.setColor(hba::ui::colour::withAlpha(orbCol, 0.96f));
        canvas.ring(orbX - midR, orbY - midR, midR * 2.0f, ctx_.px(2.0f));

        const float coreR = ctx_.px(4.5f);
        canvas.setColor(t.ink);
        canvas.circle(orbX - coreR, orbY - coreR, coreR * 2.0f);

        // Live coordinate badge near the Morph Orb (clamped horizontally and flipped above near bottom margin).
        char coordBuf[32];
        std::snprintf(coordBuf, sizeof coordBuf, "%d%%  \xc2\xb7  %d%%", static_cast<int>(std::lround(liveM * 100.0f)),
                      static_cast<int>(std::lround(liveS * 100.0f)));
        const float pillW = ctx_.px(68.0f);
        const float pillH = ctx_.px(13.0f);
        const float pillMargin = ctx_.px(10.0f);
        const float pillX =
            std::clamp(orbX - pillW * 0.5f, pillMargin, std::max(pillMargin, width() - pillW - pillMargin));
        const bool flipAbove = orbY + ctx_.px(30.0f) > height() - ctx_.px(18.0f);
        const float pillY = flipAbove ? (orbY - ctx_.px(29.0f)) : (orbY + ctx_.px(15.0f));
        canvas.setColor(hba::ui::colour::withAlpha(t.bg, 0.72f));
        canvas.roundedRectangle(pillX, pillY, pillW, pillH, ctx_.px(3.0f));
        text(canvas, ctx_, coordBuf, pillX - ctx_.px(8.0f), pillY + ctx_.px(1.0f), pillW + ctx_.px(16.0f),
             ctx_.px(12.0f), 8.5f, dragging_ || hoverOrb_ ? 0.94f : 0.68f, Weight::medium, visage::Font::kCenter);
    }

    void mouseMove(const visage::MouseEvent& e) override { updateHover(e.position); }
    void mouseExit(const visage::MouseEvent&) override {
        if (hoverNode_ != -1 || hoverOrb_) {
            hoverNode_ = -1;
            hoverOrb_ = false;
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup()) {
            const int hitNode = nodeAt(e.position);
            if (hitNode >= 0) {
                showNodeMenu(hitNode, e.position);
                return;
            }
            hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::morph), e.position);
            return;
        }
        if (!e.isLeftButton() || dragging_)
            return;

        const int hitNode = nodeAt(e.position);
        if (hitNode >= 0) {
            if (e.isShiftDown()) {
                toggleNodeMute(hitNode);
            } else {
                ctx_.setFocus(static_cast<Focus>(hitNode));
            }
            redraw();
            return;
        }

        if (e.repeatClickCount() >= 2) {
            ctx_.settle(ParamId::morph);
            ctx_.settle(ParamId::swirl);
            ctx_.model.beginPair(ParamId::morph, ParamId::swirl);
            ctx_.model.set(ParamId::morph, spec(ParamId::morph).def);
            ctx_.model.set(ParamId::swirl, spec(ParamId::swirl).def);
            ctx_.model.endPair(ParamId::morph, ParamId::swirl);
            redraw();
            return;
        }

        // Settle any coasting spring or tape on Morph/Swirl before opening one clean drag+spring gesture.
        ctx_.settle(ParamId::morph);
        ctx_.settle(ParamId::swirl);
        velM_ = velS_ = 0.0f;
        trailCount_ = 0;
        springAnchorM_ = ctx_.model.get(ParamId::morph);
        springAnchorS_ = ctx_.model.get(ParamId::swirl);
        dragging_ = true;
        gestureOpen_ = true;
        ctx_.model.beginPair(ParamId::morph, ParamId::swirl);
        applyPointer(e.position);
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        applyPointer(e.position);
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        dragging_ = false;
        if (flagOf(ctx_, ParamId::springMode) && !e.isCancelled()) {
            springing_ = true;
            lastSpringM_ = ctx_.model.get(ParamId::morph);
            lastSpringS_ = ctx_.model.get(ParamId::swirl);
        } else {
            trailCount_ = 0;
            finishGesture();
        }
        redraw();
    }

  private:
    void toggleNodeMute(int node) {
        const auto un = static_cast<std::size_t>(std::clamp(node, 0, kNodeCount - 1));
        const ParamId pLvl = nodeParam(node, NodeField::level);
        const float cur = ctx_.model.get(pLvl);
        float next = 0.0f;
        if (cur > 0.01f) {
            savedNodeLevel_[un] = cur;
            next = 0.0f;
        } else {
            next = savedNodeLevel_[un] > 0.05f ? savedNodeLevel_[un] : 0.85f;
        }
        ctx_.model.begin(pLvl);
        ctx_.model.set(pLvl, next);
        ctx_.model.end(pLvl);
    }

    void showNodeMenu(int node, visage::Point at) {
        static constexpr std::array<const char*, kNodeCount> kTitles{"NODE A", "NODE B", "NODE C", "NODE D"};
        const ParamId pEng = nodeParam(node, NodeField::engine);
        const int curEng = choiceOf(ctx_, pEng);
        const bool muted = ctx_.model.get(nodeParam(node, NodeField::level)) <= 0.01f;

        visage::PopupMenu menu;
        menu.addOption(-1, std::string(kTitles[static_cast<std::size_t>(node)]) + "  \xc2\xb7  ENGINE").enable(false);
        for (int i = 0; i < kNodeEngineCount; ++i) {
            const std::string label =
                std::string(choices::nodeEngine[static_cast<std::size_t>(i)]) + (i == curEng ? "  \xe2\x9c\x93" : "");
            menu.addOption(100 + i, label);
        }
        menu.addBreak();
        menu.addOption(200, muted ? "Unmute Node (Shift-click)" : "Mute Node (Shift-click)");
        menu.addOption(201, "Open Node Editor");

        menu.onSelection() = [this, node, pEng](int opt) {
            if (opt >= 100 && opt < 100 + kNodeEngineCount) {
                ctx_.model.begin(pEng);
                ctx_.model.set(pEng, static_cast<float>(opt - 100));
                ctx_.model.end(pEng);
                redraw();
            } else if (opt == 200) {
                toggleNodeMute(node);
                redraw();
            } else if (opt == 201) {
                ctx_.setFocus(static_cast<Focus>(node));
                redraw();
            }
        };
        ctx_.showMenu(menu, *this, at);
    }

    void finishGesture() {
        if (gestureOpen_) {
            ctx_.model.endPair(ParamId::morph, ParamId::swirl);
            gestureOpen_ = false;
        }
    }
    visage::Point arenaToUnit(visage::Point p) const {
        const float padX = ctx_.px(38.0f);
        const float padY = ctx_.px(28.0f);
        const float innerW = std::max(1.0f, width() - padX * 2.0f);
        const float innerH = std::max(1.0f, height() - padY * 2.0f);
        const float ux = std::clamp((p.x - padX) / innerW, 0.0f, 1.0f);
        const float uy = std::clamp(1.0f - (p.y - padY) / innerH, 0.0f, 1.0f);
        return {ux, uy};
    }

    void pushTrail(float m, float s) {
        constexpr std::size_t kCap = 12u;
        if (static_cast<std::size_t>(trailCount_) < kCap) {
            trail_[static_cast<std::size_t>(trailCount_++)] = {m, s};
        } else {
            for (std::size_t i = 1u; i < kCap; ++i)
                trail_[i - 1u] = trail_[i];
            trail_[kCap - 1u] = {m, s};
        }
    }

    void applyPointer(visage::Point p) {
        const auto u = arenaToUnit(p);
        pushTrail(u.x, u.y);
        ctx_.model.set(ParamId::morph, ctx_.model.throughRoutes(ParamId::morph, u.x));
        ctx_.model.set(ParamId::swirl, ctx_.model.throughRoutes(ParamId::swirl, u.y));
    }

    int nodeAt(visage::Point p) const {
        const float padX = ctx_.px(38.0f);
        const float padY = ctx_.px(28.0f);
        const float innerW = std::max(1.0f, width() - padX * 2.0f);
        const float innerH = std::max(1.0f, height() - padY * 2.0f);
        const float hitR = ctx_.px(28.0f);
        for (int n = 0; n < kNodeCount; ++n) {
            const auto un = static_cast<std::size_t>(n);
            const float nx = padX + nodeX_[un].value * innerW;
            const float ny = padY + nodeY_[un].value * innerH;
            const float dx = p.x - nx;
            const float dy = p.y - ny;
            if (dx * dx + dy * dy <= hitR * hitR)
                return n;
        }
        return -1;
    }

    void updateHover(visage::Point p) {
        const int nh = nodeAt(p);
        const auto u = arenaToUnit(p);
        const auto& rp = ctx_.model.restParams();
        const float curM = rp[ParamId::morph];
        const float curS = rp[ParamId::swirl];
        const bool oh = (nh < 0) && (std::hypot(u.x - curM, u.y - curS) < 0.08f);
        if (nh != hoverNode_ || oh != hoverOrb_) {
            hoverNode_ = nh;
            hoverOrb_ = oh;
            redraw();
        }
    }

    void syncHotspots() {
        const float padX = ctx_.px(38.0f);
        const float padY = ctx_.px(28.0f);
        const float innerW = std::max(1.0f, width() - padX * 2.0f);
        const float innerH = std::max(1.0f, height() - padY * 2.0f);
        const float r = ctx_.px(26.0f);
        for (int n = 0; n < kNodeCount; ++n) {
            const auto un = static_cast<std::size_t>(n);
            const float nx = padX + nodeX_[un].value * innerW;
            const float ny = padY + nodeY_[un].value * innerH;
            nodeSpots_[un]->setBounds(nx - r, ny - r, r * 2.0f, r * 2.0f);
            nodeSpots_[un]->sync();
        }
        const auto& rp = ctx_.model.restParams();
        const float ox = padX + rp[ParamId::morph] * innerW;
        const float oy = padY + (1.0f - rp[ParamId::swirl]) * innerH;
        const float orad = ctx_.px(22.0f);
        orbSpot_->setBounds(ox - orad, oy - orad, orad * 2.0f, orad * 2.0f);
        orbSpot_->sync();
    }

    float key() const {
        Key k;
        k(ctx_.model.wiredKey())(static_cast<float>(ctx_.focus))(ctx_.model.get(ParamId::topology))(
            ctx_.model.get(ParamId::freeze))(ctx_.model.get(ParamId::springMode))(ctx_.model.get(ParamId::morph))(
            ctx_.model.get(ParamId::swirl))(ctx_.model.get(ParamId::fbBtoA))(ctx_.model.get(ParamId::fbDtoC))(
            ctx_.model.get(ParamId::fbSpiral));
        for (int n = 0; n < kNodeCount; ++n)
            k(ctx_.model.get(nodeParam(n, NodeField::engine)))(ctx_.model.get(nodeParam(n, NodeField::level)));
        return k.asFloat();
    }

    Context& ctx_;
    std::array<Smooth, kNodeCount> nodeX_{};
    std::array<Smooth, kNodeCount> nodeY_{};
    std::array<std::unique_ptr<Hotspot>, kNodeCount> nodeSpots_{};
    std::unique_ptr<Hotspot> orbSpot_;
    std::vector<Hotspot*> spotRow_;

    std::array<visage::Point, 12> trail_{};
    int trailCount_ = 0;

    bool dragging_ = false;
    bool gestureOpen_ = false;
    bool springing_ = false;
    float springAnchorM_ = 0.25f;
    float springAnchorS_ = 0.35f;
    float lastSpringM_ = 0.25f;
    float lastSpringS_ = 0.35f;
    float velM_ = 0.0f;
    float velS_ = 0.0f;

    std::array<float, kNodeCount> savedNodeLevel_{0.85f, 0.85f, 0.85f, 0.85f};
    int hoverNode_ = -1;
    bool hoverOrb_ = false;
    float drawnKey_ = -1.0f;
};

class StationTab final : public visage::Frame, public Live {
  public:
    StationTab(Context& ctx, Station station) : ctx_(ctx), station_(station) {
        ctx_.live.push_back(this);
        spot_ = std::make_unique<Hotspot>(
            ctx_, [this] { return std::string(station_.name) + " " + stationValue(ctx_, station_.focus); },
            [this] { ctx_.setFocus(station_.focus); });
        addChild(spot_.get());
    }
    ~StationTab() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    Hotspot* hotspot() const { return spot_.get(); }

    void resized() override { spot_->setBounds(0.0f, 0.0f, width(), height()); }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = key();
        if (k != drawnKey_) {
            spot_->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = key();
        const auto& t = ctx_.theme;
        const bool selected = ctx_.focus == station_.focus;

        if (selected || hover_) {
            canvas.setColor(t.inkA(selected ? 0.06f : 0.03f));
            canvas.roundedRectangle(0.0f, 0.0f, width(), height(), ctx_.px(5.0f));
        }

        const unsigned barCol = selected ? morphColour() : t.inkA(hover_ ? 0.24f : 0.10f);
        hline(canvas, ctx_.px(6.0f), ctx_.px(4.0f), width() - ctx_.px(12.0f), ctx_.px(selected ? 2.0f : 1.0f), barCol);

        caps(canvas, ctx_, station_.name, ctx_.px(8.0f), ctx_.px(16.0f), ctx_.px(12.0f),
             selected ? 0.96f : (hover_ ? 0.76f : 0.56f), 9.5f, visage::Font::kLeft, width() - ctx_.px(16.0f),
             selected ? morphColour() : hba::kit::kInk);

        text(canvas, ctx_, stationValue(ctx_, station_.focus), ctx_.px(8.0f), ctx_.px(36.0f), width() - ctx_.px(16.0f),
             ctx_.px(18.0f), 11.0f, selected ? 0.92f : 0.62f, Weight::medium, visage::Font::kLeft);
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
        if (e.isLeftButton())
            ctx_.setFocus(station_.focus);
    }

  private:
    float key() const {
        Key k;
        k(ctx_.model.wiredKey())(static_cast<float>(ctx_.focus == station_.focus));
        return k.asFloat();
    }

    Context& ctx_;
    Station station_;
    std::unique_ptr<Hotspot> spot_;
    bool hover_ = false;
    float drawnKey_ = -1.0f;
};

// Stage toggle pad bound to a real toggle parameter so hover tips, right-click menus, MIDI Learn,
// keyboard toggles, and ParameterControl accessibility work uniformly with every other studio control.
class ParamPad final : public hba::kit::ParamFrame {
  public:
    ParamPad(Context& ctx, ParamId id, std::function<std::string(bool)> labelFn, unsigned activeCol)
        : ParamFrame(ctx, static_cast<int>(id)), labelFn_(std::move(labelFn)), activeCol_(activeCol) {
        setCursorStyle(visage::MouseCursor::Pointing);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup()) {
            hba::kit::showControlMenu(context_, *this, id(), e.position);
            return;
        }
        if (e.isLeftButton())
            commit(value() >= 0.5f ? 0.0f : 1.0f);
    }

    bool keyPress(const visage::KeyEvent& key) override {
        if (!key.isMainModifier() && (key.keyCode() == visage::KeyCode::Space ||
                                      (key.keyCode() == visage::KeyCode::Return && !key.isShiftDown()))) {
            if (!key.isRepeat()) {
                keyboardUsed();
                commit(value() >= 0.5f ? 0.0f : 1.0f);
            }
            return true;
        }
        return ParamFrame::keyPress(key);
    }

  protected:
    void paint(visage::Canvas& canvas) override {
        const bool on = value() >= 0.5f;
        const bool hov = active();
        const float r = context_.px(4.0f);
        canvas.setColor(on ? hba::ui::colour::withAlpha(activeCol_, hov ? 0.22f : 0.16f)
                           : context_.theme.inkA(hov ? 0.055f : 0.025f));
        canvas.roundedRectangle(0.0f, 0.0f, width(), height(), r);
        canvas.setColor(on ? hba::ui::colour::withAlpha(activeCol_, 0.72f) : context_.theme.inkA(hov ? 0.20f : 0.09f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, width(), height(), r, 1.0f);
        const std::string lbl = labelFn_ ? labelFn_(on) : std::string(info().name);
        const float mw = hba::kit::learnMarkWidth(context_, id());
        if (mw > 0.0f) {
            hba::kit::text(canvas, context_, lbl, context_.px(4.0f), 0.0f,
                           std::max(1.0f, width() - mw - context_.px(8.0f)), height(), 9.2f,
                           on ? 0.96f : (hov ? 0.80f : 0.56f), Weight::medium, visage::Font::kLeft,
                           on ? activeCol_ : hba::kit::kInk);
            hba::kit::drawLearnMark(canvas, context_, id(), width() - mw - context_.px(4.0f), 0.0f, height(),
                                    visage::Font::kRight, mw);
        } else {
            hba::kit::text(canvas, context_, lbl, 0.0f, 0.0f, width(), height(), 9.6f,
                           on ? 0.96f : (hov ? 0.80f : 0.56f), Weight::medium, visage::Font::kCenter,
                           on ? activeCol_ : hba::kit::kInk);
        }
    }

  private:
    std::function<std::string(bool)> labelFn_;
    unsigned activeCol_;
};

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), sources_(ctx, {static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                     static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                     static_cast<int>(ModSource::morph), static_cast<int>(ModSource::swirl),
                                     static_cast<int>(ModSource::env), static_cast<int>(ModSource::key),
                                     static_cast<int>(ModSource::bend), static_cast<int>(ModSource::wheel),
                                     static_cast<int>(ModSource::slide), static_cast<int>(ModSource::pressure),
                                     hba::kit::kNoSource}),
          arena_(ctx), topology_(ctx, ParamId::topology, 10.5f, 10.0f),
          mutateBtn_(
              ctx, "MUTATE", [this] { mutateField(); }, 8.6f),
          springBtn_(
              ctx, ParamId::springMode, [](bool on) { return std::string(on ? "SPRING" : "LATCH"); }, morphColour()),
          syncBtn_(
              ctx, ParamId::tempoSync, [](bool) { return std::string("SYNC"); }, spiralColour()),
          freezeBtn_(
              ctx, ParamId::freeze, [](bool) { return std::string("FREEZE"); }, orbitColour()),
          morphTape_(ctx, ParamId::morph, "MORPH"), swirlTape_(ctx, ParamId::swirl, "SWIRL"),
          spiralTape_(ctx, ParamId::fbSpiral, "SPIRAL"), envMorphTape_(ctx, ParamId::envToMorph, "ENV -> MORPH"),
          mixTape_(ctx, ParamId::mix, "MIX") {
        addChild(&sources_);
        addChild(&arena_);
        addChild(&topology_);
        addChild(&mutateBtn_);
        addChild(&springBtn_);
        addChild(&syncBtn_);
        addChild(&freezeBtn_);
        for (const auto& pair : std::array<std::pair<Tape*, ParamId>, 5>{{
                 {&morphTape_, ParamId::morph},
                 {&swirlTape_, ParamId::swirl},
                 {&spiralTape_, ParamId::fbSpiral},
                 {&envMorphTape_, ParamId::envToMorph},
                 {&mixTape_, ParamId::mix},
             }}) {
            pair.first->setCompact(true);
            const int pid = static_cast<int>(pair.second);
            if (ctx.model.reportsPlayed(pid))
                pair.first->setLive([&model = ctx.model, pid] { return model.played(pid); });
            addChild(pair.first);
        }
        stationSpots_.reserve(kStationCount);
        for (int i = 0; i < kStationCount; ++i) {
            stations_[static_cast<std::size_t>(i)] =
                std::make_unique<StationTab>(ctx, kStations[static_cast<std::size_t>(i)]);
            auto* spot = stations_[static_cast<std::size_t>(i)]->hotspot();
            spot->setRow(&stationSpots_);
            stationSpots_.push_back(spot);
            addChild(stations_[static_cast<std::size_t>(i)].get());
        }
    }

    void tick() override {
        const float subKey = context_.model.get(ParamId::subLock) * 1000.0f + context_.model.get(ParamId::subShieldHz);
        if (subKey != drawnSubKey_) {
            drawnSubKey_ = subKey;
            redraw();
        }
    }

    void resized() override {
        sources_.setBounds(px(460.0f), px(10.0f), px(760.0f), px(26.0f));
        arena_.setBounds(px(kArenaX), px(kHeroY), px(kArenaW), px(kHeroH));

        const float cx = px(kConsoleX + 14.0f);
        const float cw = px(kConsoleW - 28.0f);
        mutateBtn_.setBounds(cx + cw - px(64.0f), px(kHeroY + 6.0f), px(64.0f), px(17.0f));
        topology_.setBounds(cx, px(kHeroY + 25.0f), cw, px(26.0f));

        const float padGap = px(6.0f);
        const float padW = (cw - padGap * 2.0f) / 3.0f;
        springBtn_.setBounds(cx, px(kHeroY + 58.0f), padW, px(26.0f));
        syncBtn_.setBounds(cx + padW + padGap, px(kHeroY + 58.0f), padW, px(26.0f));
        freezeBtn_.setBounds(cx + (padW + padGap) * 2.0f, px(kHeroY + 58.0f), padW, px(26.0f));

        const float half = (cw - px(10.0f)) * 0.5f;
        morphTape_.setBounds(cx, px(kHeroY + 96.0f), half, px(42.0f));
        swirlTape_.setBounds(cx + half + px(10.0f), px(kHeroY + 96.0f), half, px(42.0f));
        spiralTape_.setBounds(cx, px(kHeroY + 146.0f), half, px(42.0f));
        envMorphTape_.setBounds(cx + half + px(10.0f), px(kHeroY + 146.0f), half, px(42.0f));
        mixTape_.setBounds(cx, px(kHeroY + 196.0f), cw, px(42.0f));

        const float gap = px(10.0f);
        const float tabW =
            (px(kStageW) - gap * static_cast<float>(kStationCount - 1)) / static_cast<float>(kStationCount);
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(px(kMarginX) + static_cast<float>(i) * (tabW + gap),
                                                              px(kStationY), tabW, px(kStationH));
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());

        // Right-hand performance console backdrop + TOPOLOGY/MUTATE header.
        panelBackground(canvas, context_, px(kConsoleX), px(kHeroY), px(kConsoleW), px(kHeroH));
        caps(canvas, context_, "TOPOLOGY", px(kConsoleX + 14.0f), px(kHeroY + 10.0f), px(10.0f), 0.45f, 8.2f,
             visage::Font::kLeft, px(140.0f));

        const float cx = px(kConsoleX + 14.0f);
        const float cw = px(kConsoleW - 28.0f);
        canvas.setColor(context_.theme.inkA(0.025f));
        canvas.roundedRectangle(cx + cw - px(64.0f), px(kHeroY + 6.0f), px(64.0f), px(17.0f), px(4.0f));
        canvas.setColor(context_.theme.inkA(0.09f));
        canvas.roundedRectangleBorder(cx + cw - px(64.0f), px(kHeroY + 6.0f), px(64.0f), px(17.0f), px(4.0f), 1.0f);

        // Top subtle eyebrow line: live Sub Shield status on the left, SourceStrip on the right.
        const bool subOn = flagOf(context_, ParamId::subLock);
        caps(canvas, context_,
             subOn ? ("SUB SHIELD  \xc2\xb7  MONO < " + hzText(context_.model.get(ParamId::subShieldHz)))
                   : std::string("SUB SHIELD  \xc2\xb7  OFF"),
             px(kMarginX), px(16.0f), px(12.0f), subOn ? 0.72f : 0.34f, 8.8f, visage::Font::kLeft, px(360.0f),
             subOn ? orbitColour() : hba::kit::kInk);
    }

  private:
    void mutateField() {
        // Curated musical FX mutation wrapped in ONE single Undo step; preserves user's Mix, Output & Sub Shield.
        auto nextU32 = [this]() {
            mutateSeed_ ^= mutateSeed_ << 13u;
            mutateSeed_ ^= mutateSeed_ >> 17u;
            mutateSeed_ ^= mutateSeed_ << 5u;
            return mutateSeed_;
        };
        auto unit = [&]() { return static_cast<float>(nextU32() & 0xFFFFu) / 65535.0f; };
        auto range = [&](float lo, float hi) { return lo + unit() * (hi - lo); };

        // Mix current state once so pressing MUTATE on different presets explores distinct trajectories.
        mutateSeed_ ^=
            static_cast<std::uint32_t>(std::lround(context_.model.get(ParamId::morph) * 1000.0f)) * 2654435761u;
        if (mutateSeed_ == 0u)
            mutateSeed_ = 0x5EED1234u;

        std::array<int, kNodeEngineCount> pool{0, 1, 2, 3, 4, 5, 6, 7};
        for (int i = kNodeEngineCount - 1; i > 0; --i) {
            const int j = static_cast<int>(nextU32() % static_cast<std::uint32_t>(i + 1));
            std::swap(pool[static_cast<std::size_t>(i)], pool[static_cast<std::size_t>(j)]);
        }

        std::vector<std::pair<ParamId, float>> changes;
        changes.reserve(32);
        const int topo = static_cast<int>(nextU32() % static_cast<std::uint32_t>(kTopologyCount));
        changes.push_back({ParamId::topology, static_cast<float>(topo)});
        changes.push_back({ParamId::morph, range(0.16f, 0.52f)});
        changes.push_back({ParamId::swirl, range(0.18f, 0.62f)});
        const bool cleanFb = unit() < 0.58f;
        changes.push_back({ParamId::fbBtoA, cleanFb ? 0.0f : range(-0.36f, 0.36f)});
        changes.push_back({ParamId::fbDtoC, cleanFb ? 0.0f : range(-0.34f, 0.34f)});
        changes.push_back({ParamId::fbSpiral, (unit() < 0.45f) ? 0.0f : range(-0.34f, 0.36f)});
        changes.push_back({ParamId::envToMorph, (unit() < 0.55f) ? 0.0f : range(-0.25f, 0.42f)});
        changes.push_back({ParamId::drive, (unit() < 0.55f) ? 0.0f : range(0.08f, 0.34f)});

        // Keep Mutate focused and clear: 2 active hero nodes (75%) or 3 layered nodes (25%).
        const int activeCount = (unit() < 0.75f) ? 2 : 3;
        std::array<int, kNodeCount> slots{0, 1, 2, 3};
        for (int i = kNodeCount - 1; i > 0; --i) {
            const int j = static_cast<int>(nextU32() % static_cast<std::uint32_t>(i + 1));
            std::swap(slots[static_cast<std::size_t>(i)], slots[static_cast<std::size_t>(j)]);
        }
        std::array<bool, kNodeCount> active{};
        for (int i = 0; i < activeCount; ++i)
            active[static_cast<std::size_t>(slots[static_cast<std::size_t>(i)])] = true;

        for (int n = 0; n < kNodeCount; ++n) {
            const int eng = pool[static_cast<std::size_t>(n)];
            changes.push_back({nodeParam(n, NodeField::engine), static_cast<float>(eng)});
            // Keep Micro-Pitch in consonant micro-detune or +5th/+octave shimmer zones.
            const float r = (eng == static_cast<int>(NodeEngine::microPitch))
                                ? ((unit() < 0.55f) ? range(0.14f, 0.28f) : range(0.66f, 0.96f))
                                : range(0.18f, 0.78f);
            changes.push_back({nodeParam(n, NodeField::rate), r});
            changes.push_back({nodeParam(n, NodeField::depth), range(0.42f, 0.82f)});
            changes.push_back({nodeParam(n, NodeField::spread), range(0.30f, 0.92f)});
            changes.push_back({nodeParam(n, NodeField::feedback), (eng == static_cast<int>(NodeEngine::octaChorus))
                                                                      ? range(-0.30f, 0.30f)
                                                                      : range(-0.68f, 0.68f)});
            changes.push_back(
                {nodeParam(n, NodeField::level), active[static_cast<std::size_t>(n)] ? range(0.58f, 0.96f) : 0.0f});
        }

        context_.settle(ParamId::morph);
        context_.settle(ParamId::swirl);
        for (std::size_t i = 0; i < changes.size(); ++i) {
            if (i == 0u)
                context_.model.begin(changes[i].first);
            else
                context_.model.beginJoined(changes[i].first);
        }
        for (const auto& [id, val] : changes)
            context_.model.set(id, val);
        for (const auto& [id, val] : changes)
            context_.model.end(id);
        redraw();
    }

    hba::kit::SourceStrip sources_;
    OrbitalArena arena_;
    TokenRow topology_;
    TextButton mutateBtn_;
    ParamPad springBtn_;
    ParamPad syncBtn_;
    ParamPad freezeBtn_;
    Tape morphTape_, swirlTape_, spiralTape_, envMorphTape_, mixTape_;
    std::array<std::unique_ptr<StationTab>, kStationCount> stations_;
    std::vector<Hotspot*> stationSpots_;
    std::uint32_t mutateSeed_ = 0xC0510115u;
    float drawnSubKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace co::ui
