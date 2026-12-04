// SPDX-License-Identifier: AGPL-3.0-or-later
// Conduit Stage (411 px): Acoustic Force-Field Chamber featuring:
//  - Left/Center Hero Bay (74%): Live 24-Band Bark Mix Radar (Main vs Key overlay),
//    bipolar Repel/Attract Force-Field curve, symmetrical Stereo-Azimuth Parting halos,
//    Focus/Sub/Parting frequency guides, and draggable Performance Morph XY Puck (perfX, perfY)
//  - Right Optical Bay (26%):
//      * Top: 0-Degree Adaptive Kick-Sub Polar Phase Radar (RAW vs LOCKED needle + Coherence ring)
//      * Bottom: Interactive 4-Bus Multi-Track Peer Field Bus Matrix (P1..P4 click-to-trigger)
//  - Top strip: TriggerSource tokens, Audition scene chooser, Monitor/Delta toggles, SourceStrip
//  - Bottom dock: 7 Station Plates (FIELD, PARTING, SUB PHASE, STN & GLUE, PEER BUS, MASTER, MOTION)
#include "panels.h"

#include "cd/dsp_law.h"

#include <hba/kit/controls.h>
#include <hba/kit/mod.h>
#include <hba/kit/pads.h>
#include <hba/kit/play.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace cd::ui {

namespace {

constexpr float kPadX = 24.0f;
constexpr float kTopY = 12.0f;
constexpr float kHeroTop = 52.0f;
constexpr float kHeroH = 294.0f;
constexpr float kDockTop = 356.0f;
constexpr float kDockH = 44.0f;

int choiceInt(const Model& m, ParamId id) { return static_cast<int>(std::lround(m.get(id))); }

unsigned withAlpha(unsigned argb, float alpha) {
    const auto a = static_cast<unsigned>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    return (a << 24u) | (argb & 0x00ffffffu);
}

// Warm gold-amber key color (OKLCH hue 68°) contrasts crisply with Magnetic Emerald (148°) and cool ink.
unsigned keyColor(float alpha) { return withAlpha(hba::kit::oklchArgb(68.0f, 0.78f, 0.14f), alpha); }

float logHzToNorm(double hz) {
    constexpr double kMinL = 4.906890595608519; // log2(30)
    constexpr double kMaxL = 14.13570928610440; // log2(18000)
    return static_cast<float>(std::clamp((std::log2(std::max(20.0, hz)) - kMinL) / (kMaxL - kMinL), 0.0, 1.0));
}

// -----------------------------------------------------------------------------
// Circular 0-Degree Kick-Sub Phase Radar (Right Optical Bay, Top)
// -----------------------------------------------------------------------------
class PhaseRadarPanel final : public Panel {
  public:
    explicit PhaseRadarPanel(Context& ctx) : Panel(ctx) {}

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        context_.setFocus(Focus::subPhase);
        redraw();
    }

    void tick() override {
        const auto& v = context_.model.visuals();
        const float key = v.rawPhaseErrDeg * 0.11f + v.lockedPhaseErrDeg * 0.17f + v.subCoherence * 31.0f +
                          context_.model.get(ParamId::subLock) * 23.0f +
                          context_.model.get(ParamId::subPhaseDeg) * 0.03f +
                          context_.model.get(ParamId::subFreq) * 0.07f +
                          static_cast<float>(context_.focus == Focus::subPhase ? 1 : 0) * 41.0f +
                          (v.sounding ? 1.0f : 0.0f) + (v.keyActive ? 59.0f : 0.0f);
        if (std::abs(key - lastKey_) > 1.0e-3f) {
            lastKey_ = key;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const float w = width();
        const float h = height();
        const float r = px(6.0f);
        const bool sel = context_.focus == Focus::subPhase;

        canvas.setColor(t.inkA(sel ? 0.048f : (hovered_ ? 0.034f : 0.022f)));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(sel ? t.accentA(0.55f) : t.inkA(hovered_ ? 0.18f : 0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, std::max(1.0f, px(1.0f)));

        caps(canvas, context_, "0\xc2\xb0 SUB PHASE RADAR", px(12.0f), px(8.0f), px(12.0f), sel ? 0.94f : 0.68f, 9.0f);

        const float lockPct = context_.model.effective(ParamId::subLock) * 100.0f;
        char lockBuf[32];
        std::snprintf(lockBuf, sizeof lockBuf, "LOCK %.0f%%", lockPct);
        text(canvas, context_, lockBuf, w - px(82.0f), px(8.0f), px(70.0f), px(12.0f), 9.0f,
             lockPct > 1.0f ? 0.88f : 0.42f, Weight::medium, visage::Font::kRight);

        // Polar scope center & radius
        const float cx = w * 0.5f;
        const float cy = px(26.0f) + (h - px(52.0f)) * 0.5f;
        const float dialR = std::max(px(18.0f), std::min(w * 0.34f, (h - px(58.0f)) * 0.48f));

        // Concentric scope rings
        canvas.setColor(t.inkA(0.09f));
        canvas.ring(cx - dialR, cy - dialR, 2.0f * dialR, std::max(1.0f, px(1.0f)));
        const float innerR = dialR * 0.55f;
        canvas.setColor(t.inkA(0.055f));
        canvas.ring(cx - innerR, cy - innerR, 2.0f * innerR, std::max(1.0f, px(1.0f)));

        // Crosshair axes (0 deg at top = -pi/2 in screen coords)
        hline(canvas, cx - dialR, cy, cx + dialR, 1.0f, t.inkA(0.06f));
        vline(canvas, cx, cy - dialR, cy + dialR, 1.0f, t.inkA(0.06f));

        // 0-degree locked zenith marker tick
        canvas.setColor(t.accentA(0.92f));
        canvas.roundedRectangle(cx - px(1.5f), cy - dialR - px(3.0f), px(3.0f), px(7.0f), px(1.5f));

        // Cardinal labels
        text(canvas, context_, "0\xc2\xb0", cx - px(16.0f), cy - dialR - px(13.0f), px(32.0f), px(10.0f), 8.2f, 0.72f,
             Weight::medium, visage::Font::kCenter);
        text(canvas, context_, "-90", cx - dialR - px(26.0f), cy - px(5.0f), px(22.0f), px(10.0f), 8.0f, 0.36f,
             Weight::regular, visage::Font::kRight);
        text(canvas, context_, "+90", cx + dialR + px(4.0f), cy - px(5.0f), px(24.0f), px(10.0f), 8.0f, 0.36f,
             Weight::regular, visage::Font::kLeft);

        // Coherence glow ring
        const float coh = v.sounding ? std::clamp(v.subCoherence, 0.0f, 1.0f) : 0.0f;
        if (coh > 0.05f) {
            const float cR = dialR * (0.28f + 0.72f * coh);
            canvas.setColor(t.accentA(0.16f + 0.34f * coh));
            canvas.ring(cx - cR, cy - cR, 2.0f * cR, std::max(1.2f, px(1.8f)));
        }

        const auto drawVector = [&](float deg, float lenRatio, float strokeW, unsigned col) {
            // 0 deg points straight up (zenith); positive degrees go clockwise.
            const float rad = (deg - 90.0f) * (static_cast<float>(law::kPi) / 180.0f);
            const float ex = cx + std::cos(rad) * dialR * lenRatio;
            const float ey = cy + std::sin(rad) * dialR * lenRatio;
            visage::Path p;
            p.moveTo(cx, cy);
            p.lineTo(ex, ey);
            canvas.setColor(col);
            canvas.stroke(p, 0.0f, 0.0f, w, h, strokeW, visage::Path::Join::Round, visage::Path::EndCap::Round);
            const float dotR = strokeW * 1.45f;
            canvas.circle(ex - dotR, ey - dotR, 2.0f * dotR);
        };

        if (v.sounding) {
            // Amber ghost vector: raw incoming kick-sub offset
            drawVector(v.rawPhaseErrDeg, 0.80f, std::max(1.2f, px(1.5f)), keyColor(0.55f));
            // Luminous emerald needle: post-servo locked phase converging onto 0 deg!
            drawVector(v.lockedPhaseErrDeg, 0.94f, std::max(1.8f, px(2.4f)), t.accentA(0.98f));
        }

        // Center hub dot
        const float hub = px(3.0f);
        canvas.setColor(t.inkA(0.85f));
        canvas.circle(cx - hub, cy - hub, 2.0f * hub);

        // Plain-English bottom status strip so beginners immediately know if Kick & Sub are locked!
        char statBuf[72];
        if (v.sounding && coh > 0.30f) {
            if (std::abs(v.lockedPhaseErrDeg) < 22.0f) {
                std::snprintf(statBuf, sizeof statBuf,
                              "LOCKED 0\xc2\xb0  \xc2\xb7  MAX PUNCH (%+.0f\xc2\xb0 \xe2\x86\x92 %+.0f\xc2\xb0)",
                              v.rawPhaseErrDeg, v.lockedPhaseErrDeg);
            } else if (lockPct < 5.0f) {
                std::snprintf(statBuf, sizeof statBuf, "CLASH %+.0f\xc2\xb0  \xc2\xb7  RAISE SUB LOCK",
                              v.rawPhaseErrDeg);
            } else {
                std::snprintf(statBuf, sizeof statBuf,
                              "ALIGNING %+.0f\xc2\xb0 \xe2\x86\x92 %+.0f\xc2\xb0  \xc2\xb7  COH %.0f%%",
                              v.rawPhaseErrDeg, v.lockedPhaseErrDeg, coh * 100.0f);
            }
        } else if (v.sounding && !v.keyActive) {
            std::snprintf(statBuf, sizeof statBuf, "NEEDS KEY SUB  \xc2\xb7  SPLIT %.0f Hz",
                          context_.model.get(ParamId::subFreq));
        } else {
            std::snprintf(statBuf, sizeof statBuf, "KICK\xe2\x80\x93SUB ALIGN  \xc2\xb7  SPLIT %.0f Hz",
                          context_.model.get(ParamId::subFreq));
        }
        text(canvas, context_, statBuf, px(8.0f), h - px(19.0f), w - px(16.0f), px(13.0f), 8.8f,
             v.sounding ? 0.86f : 0.48f, Weight::medium, visage::Font::kCenter);
    }

  private:
    bool hovered_ = false;
    float lastKey_ = -1.0f;
};

// -----------------------------------------------------------------------------
// Live 4-Bus Multi-Track Peer Field Bus Matrix (Right Optical Bay, Bottom)
// Explicit 1-click KEY (receive), SEND (broadcast), and THRU (dry sender) buttons!
// -----------------------------------------------------------------------------
class PeerBusMatrix final : public Panel {
  public:
    explicit PeerBusMatrix(Context& ctx) : Panel(ctx) {}

    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const float w = width();
        // Header THRU pill (toggles dry pass-through Mix=0% / 100% for transparent Key Senders!)
        const float thruX = w - px(48.0f);
        if (e.position.y < px(22.0f) && e.position.x >= thruX && e.position.x <= w - px(8.0f)) {
            const bool isThru = context_.model.get(ParamId::mix) <= 0.01f;
            context_.model.begin(ParamId::mix);
            context_.model.set(ParamId::mix, isThru ? 1.0f : 0.0f);
            context_.model.end(ParamId::mix);
            redraw();
            return;
        }

        const float top = px(23.0f);
        const float rowGap = px(3.0f);
        const float rowH = (height() - top - px(7.0f) - rowGap * static_cast<float>(kPeerBusCount - 1)) /
                           static_cast<float>(kPeerBusCount);
        const float rowStep = std::max(rowH + rowGap, 1.0f);
        const float relY = e.position.y - top;
        const int row = static_cast<int>(std::floor(relY / rowStep));
        const float inRowY = relY - static_cast<float>(row) * rowStep;
        if (relY >= 0.0f && row >= 0 && row < kPeerBusCount && inRowY <= rowH) {
            // Rightmost SEND pill toggles broadcasting this track on Peer (row + 1)
            const float sendX = w - px(48.0f);
            if (e.position.x >= sendX && e.position.x <= w - px(8.0f)) {
                const int curSend = std::clamp(choiceInt(context_.model, ParamId::peerSendBus), 0, 4);
                const float nextSend = (curSend == row + 1) ? 0.0f : static_cast<float>(row + 1);
                context_.model.begin(ParamId::peerSendBus);
                context_.model.set(ParamId::peerSendBus, nextSend);
                context_.model.end(ParamId::peerSendBus);
                redraw();
                return;
            }
            // Clicking KEY pill or left/middle of row sets this track to follow Peer (row + 1)
            const float target = static_cast<float>(static_cast<int>(TriggerSource::peer1) + row);
            context_.model.begin(ParamId::triggerSource);
            context_.model.set(ParamId::triggerSource, target);
            context_.model.end(ParamId::triggerSource);
            redraw();
        } else {
            context_.setFocus(Focus::peerBus);
            redraw();
        }
    }

    void tick() override {
        const auto& v = context_.model.visuals();
        float key = context_.model.get(ParamId::triggerSource) * 19.0f +
                    context_.model.get(ParamId::peerSendBus) * 23.0f + context_.model.get(ParamId::peerRole) * 11.0f +
                    context_.model.get(ParamId::mix) * 43.0f +
                    static_cast<float>(context_.focus == Focus::peerBus ? 1 : 0) * 31.0f;
        for (int i = 0; i < kPeerBusCount; ++i) {
            const auto iu = static_cast<std::size_t>(i);
            key += (v.peerActive[iu] ? 7.0f : 0.0f) + static_cast<float>(v.peerRole[iu]) * 0.7f + v.peerRms[iu] * 13.0f;
        }
        if (std::abs(key - lastKey_) > 1.0e-3f) {
            lastKey_ = key;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const float w = width();
        const float h = height();
        const float r = px(6.0f);
        const bool sel = context_.focus == Focus::peerBus;
        const bool isThru = context_.model.get(ParamId::mix) <= 0.01f;

        canvas.setColor(t.inkA(sel ? 0.048f : 0.022f));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(sel ? t.accentA(0.55f) : t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, std::max(1.0f, px(1.0f)));

        caps(canvas, context_, "PEER FIELD BUS", px(12.0f), px(7.0f), px(11.0f), sel ? 0.94f : 0.68f, 9.0f);
        const int myRole = std::clamp(choiceInt(context_.model, ParamId::peerRole), 0, 7);
        const int sendBus = std::clamp(choiceInt(context_.model, ParamId::peerSendBus), 0, 4);
        const int trigSrc = std::clamp(choiceInt(context_.model, ParamId::triggerSource), 0, 5);
        std::string myBadge = std::string(kPeerRoleChoices[static_cast<std::size_t>(myRole)]);
        if (sendBus > 0)
            myBadge += " \xe2\x86\x92 P" + std::to_string(sendBus);
        text(canvas, context_, myBadge, w - px(142.0f), px(7.0f), px(88.0f), px(11.0f), 8.2f, 0.55f, Weight::medium,
             visage::Font::kRight);

        // 1-click THRU dry pass-through pill in header for clean Key Sender tracks
        const float thruX = w - px(48.0f);
        const float thruW = px(40.0f);
        const float thruY = px(4.5f);
        const float thruH = px(14.5f);
        canvas.setColor(isThru ? keyColor(0.24f) : t.inkA(0.04f));
        canvas.roundedRectangle(thruX, thruY, thruW, thruH, px(3.0f));
        canvas.setColor(isThru ? keyColor(0.80f) : t.inkA(0.14f));
        canvas.roundedRectangleBorder(thruX, thruY, thruW, thruH, px(3.0f), std::max(1.0f, px(0.9f)));
        text(canvas, context_, "THRU", thruX, thruY, thruW, thruH, 7.6f, isThru ? 0.96f : 0.48f, Weight::semibold,
             visage::Font::kCenter);

        const float top = px(23.0f);
        const float rowGap = px(3.0f);
        const float rowH =
            (h - top - px(7.0f) - rowGap * static_cast<float>(kPeerBusCount - 1)) / static_cast<float>(kPeerBusCount);

        for (int i = 0; i < kPeerBusCount; ++i) {
            const auto iu = static_cast<std::size_t>(i);
            const float ry = top + static_cast<float>(i) * (rowH + rowGap);
            const bool isRx = (trigSrc == static_cast<int>(TriggerSource::peer1) + i);
            const bool isTx = (sendBus == i + 1);
            const bool active = v.peerActive[iu];

            canvas.setColor(isRx ? t.accentA(0.13f) : t.inkA(active ? 0.038f : 0.018f));
            canvas.roundedRectangle(px(8.0f), ry, w - px(16.0f), rowH, px(3.5f));
            if (isRx || isTx) {
                canvas.setColor(isRx ? t.accentA(0.60f) : keyColor(0.55f));
                canvas.roundedRectangleBorder(px(8.0f), ry, w - px(16.0f), rowH, px(3.5f), std::max(1.0f, px(1.0f)));
            }

            // Status LED dot
            const float dotD = px(5.0f);
            canvas.setColor(active ? t.accentA(0.95f) : t.inkA(0.18f));
            canvas.circle(px(14.0f), ry + (rowH - dotD) * 0.5f, dotD);

            // Peer tag + Role
            char pLabel[32];
            const int rIdx = std::clamp(v.peerRole[iu], 0, 7);
            const char* roleName = active ? kPeerRoleChoices[static_cast<std::size_t>(rIdx)].data() : "Idle";
            std::snprintf(pLabel, sizeof pLabel, "P%d %s", i + 1, roleName);
            text(canvas, context_, pLabel, px(23.0f), ry + (rowH - px(11.0f)) * 0.5f, px(76.0f), px(11.0f), 8.9f,
                 active ? 0.92f : 0.42f, isRx ? Weight::semibold : Weight::regular);

            // Live RMS micro-meter bar
            const float keyBtnX = w - px(88.0f);
            const float sendBtnX = w - px(48.0f);
            const float btnW = px(36.0f);
            const float btnH = std::max(px(13.0f), rowH - px(5.0f));
            const float btnY = ry + (rowH - btnH) * 0.5f;

            const float barX = px(102.0f);
            const float barW = std::max(px(18.0f), keyBtnX - barX - px(6.0f));
            const float barH = px(4.0f);
            const float barY = ry + (rowH - barH) * 0.5f;
            canvas.setColor(t.inkA(0.08f));
            canvas.roundedRectangle(barX, barY, barW, barH, px(2.0f));
            if (active && v.peerRms[iu] > 0.01f) {
                const float fill = std::clamp(v.peerRms[iu], 0.0f, 1.0f) * barW;
                canvas.setColor(isRx ? t.accentA(0.92f) : keyColor(0.78f));
                canvas.roundedRectangle(barX, barY, fill, barH, px(2.0f));
            }

            // Explicit 1-click KEY (follow) & SEND (broadcast) pills on every row!
            canvas.setColor(isRx ? t.accentA(0.28f) : t.inkA(0.04f));
            canvas.roundedRectangle(keyBtnX, btnY, btnW, btnH, px(2.5f));
            canvas.setColor(isRx ? t.accentA(0.85f) : t.inkA(0.14f));
            canvas.roundedRectangleBorder(keyBtnX, btnY, btnW, btnH, px(2.5f), std::max(1.0f, px(0.8f)));
            text(canvas, context_, "KEY", keyBtnX, btnY, btnW, btnH, 7.6f, isRx ? 0.98f : 0.48f, Weight::semibold,
                 visage::Font::kCenter);

            canvas.setColor(isTx ? keyColor(0.28f) : t.inkA(0.04f));
            canvas.roundedRectangle(sendBtnX, btnY, px(38.0f), btnH, px(2.5f));
            canvas.setColor(isTx ? keyColor(0.85f) : t.inkA(0.14f));
            canvas.roundedRectangleBorder(sendBtnX, btnY, px(38.0f), btnH, px(2.5f), std::max(1.0f, px(0.8f)));
            text(canvas, context_, "SEND", sendBtnX, btnY, px(38.0f), btnH, 7.6f, isTx ? 0.98f : 0.48f,
                 Weight::semibold, visage::Font::kCenter);
        }
    }

  private:
    float lastKey_ = -1.0f;
};

// -----------------------------------------------------------------------------
// Main 24-Band Bark Acoustic Force-Field Radar + Morph XY Puck (Left/Center Bay)
// -----------------------------------------------------------------------------
class ForceFieldRadar final : public Panel {
  public:
    explicit ForceFieldRadar(Context& ctx) : Panel(ctx) {}
    ~ForceFieldRadar() override {
        if (draggingXY_) {
            draggingXY_ = false;
            context_.model.endPair(ParamId::perfX, ParamId::perfY);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int hit = hitQuickAction(e.position);
        if (hit != hoverAction_) {
            hoverAction_ = hit;
            setCursorStyle(hit >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hoverAction_ >= 0) {
            hoverAction_ = -1;
            setCursorStyle(visage::MouseCursor::Arrow);
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() || draggingXY_)
            return;
        const int hit = hitQuickAction(e.position);
        if (hit >= 0) {
            runQuickAction(hit);
            redraw();
            return;
        }
        const float plotTop = px(32.0f);
        const float plotBot = height() - px(24.0f);
        if (e.position.y >= plotTop && e.position.y <= plotBot) {
            if (e.repeatClickCount() >= 2) {
                context_.model.beginPair(ParamId::perfX, ParamId::perfY);
                context_.model.set(ParamId::perfX, 0.0f);
                context_.model.set(ParamId::perfY, 0.0f);
                context_.model.endPair(ParamId::perfX, ParamId::perfY);
                redraw();
                return;
            }
            draggingXY_ = true;
            button_ = e.button_id;
            context_.model.beginPair(ParamId::perfX, ParamId::perfY);
            updateXY(e.position);
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!draggingXY_)
            return;
        updateXY(e.position);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!draggingXY_ || (e.button_id != button_ && !e.isCancelled()))
            return;
        draggingXY_ = false;
        button_ = visage::kMouseButtonNone;
        context_.model.endPair(ParamId::perfX, ParamId::perfY);
    }

    void tick() override {
        const auto& v = context_.model.visuals();
        float key =
            context_.model.effective(ParamId::force) * 19.0f + context_.model.effective(ParamId::parting) * 23.0f +
            context_.model.effective(ParamId::perfX) * 13.0f + context_.model.effective(ParamId::perfY) * 17.0f +
            context_.model.effective(ParamId::focusLowHz) * 0.03f +
            context_.model.effective(ParamId::focusHighHz) * 0.005f +
            context_.model.effective(ParamId::subFreq) * 0.07f + context_.model.effective(ParamId::partFreqHz) * 0.02f +
            context_.model.get(ParamId::deltaListen) * 37.0f + context_.model.get(ParamId::triggerSource) * 29.0f +
            context_.model.get(ParamId::auditionScene) * 43.0f + context_.model.get(ParamId::peerSendBus) * 61.0f +
            context_.model.get(ParamId::mix) * 67.0f + static_cast<float>(hoverAction_) * 71.0f +
            (v.sounding ? 1.0f : 0.0f) + (v.keyActive ? 53.0f : 0.0f);
        for (int p = 0; p < kPeerBusCount; ++p)
            key += v.peerActive[static_cast<std::size_t>(p)] ? static_cast<float>(p + 1) * 79.0f : 0.0f;
        if (v.sounding) {
            for (int b = 0; b < kBarkCount; b += 3) {
                const auto bu = static_cast<std::size_t>(b);
                key += v.barkMain[bu] * 3.0f + v.barkKey[bu] * 5.0f + v.barkGainDb[bu] * 0.3f + v.barkPart[bu] * 7.0f;
            }
        }
        if (std::abs(key - lastKey_) > 1.0e-3f) {
            lastKey_ = key;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const float w = width();
        const float h = height();
        const float r = px(6.0f);

        // Chamber frame
        canvas.setColor(t.inkA(0.022f));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, std::max(1.0f, px(1.0f)));

        // Header strip (leaves space on right for DRAG WAV overlay button)
        const float effForce = context_.model.effective(ParamId::force);
        const char* polarityWord = effForce < -0.02f ? "REPEL" : (effForce > 0.02f ? "ATTRACT" : "NEUTRAL");
        const bool deltaOn = context_.model.get(ParamId::deltaListen) >= 0.5f;
        char hdr[96];
        std::snprintf(hdr, sizeof hdr, "ACOUSTIC FORCE-FIELD  \xc2\xb7  %s %+.0f%%  \xc2\xb7  PART %.0f%%%s",
                      polarityWord, effForce * 100.0f, context_.model.effective(ParamId::parting) * 100.0f,
                      deltaOn ? "  \xc2\xb7  DELTA" : "");
        caps(canvas, context_, hdr, px(14.0f), px(9.0f), px(13.0f), 0.88f, 9.4f);

        // Legend pills (positioned clearly left of DRAG WAV button at right - 168px)
        const float legRight = w - px(176.0f);
        const auto drawLeg = [&](float x, const char* label, unsigned col) {
            const float d = px(5.0f);
            canvas.setColor(col);
            canvas.circle(x, px(12.5f), d);
            text(canvas, context_, label, x + px(8.0f), px(9.0f), px(44.0f), px(12.0f), 8.6f, 0.62f, Weight::medium);
        };
        drawLeg(legRight - px(164.0f), "MAIN", t.inkA(0.65f));
        drawLeg(legRight - px(110.0f), "KEY", keyColor(0.90f));
        drawLeg(legRight - px(60.0f), "FIELD", t.accentA(0.95f));

        // Plot bounds
        const float x0 = px(14.0f);
        const float x1 = w - px(14.0f);
        const float plotW = std::max(1.0f, x1 - x0);
        const float y0 = px(32.0f);
        const float y1 = h - px(24.0f);
        const float plotH = std::max(1.0f, y1 - y0);
        const float horizonY = y0 + plotH * 0.34f; // 0 dB Force-Field horizon line

        // Focus bandpass highlight window
        const float fLoX = x0 + logHzToNorm(context_.model.effective(ParamId::focusLowHz)) * plotW;
        const float fHiX = x0 + logHzToNorm(context_.model.effective(ParamId::focusHighHz)) * plotW;
        if (fHiX > fLoX + 2.0f) {
            canvas.setColor(t.accentA(0.032f));
            canvas.rectangle(fLoX, y0, fHiX - fLoX, plotH);
            vline(canvas, fLoX, y0, y1, 1.0f, t.accentA(0.20f));
            vline(canvas, fHiX, y0, y1, 1.0f, t.accentA(0.20f));
        }

        // Sub split & Parting floor guides
        const float subX = x0 + logHzToNorm(context_.model.effective(ParamId::subFreq)) * plotW;
        vline(canvas, subX, y0, y1, 1.0f, t.inkA(0.18f));
        text(canvas, context_, "SUB", subX + px(3.0f), y0 + px(3.0f), px(28.0f), px(10.0f), 7.8f, 0.44f,
             Weight::medium);

        const float partX = x0 + logHzToNorm(context_.model.effective(ParamId::partFreqHz)) * plotW;
        vline(canvas, partX, y0, y1, 1.0f, t.accentA(0.26f));
        text(canvas, context_, "PART", partX + px(3.0f), y0 + px(3.0f), px(32.0f), px(10.0f), 7.8f, 0.50f,
             Weight::medium);

        // Log frequency vertical grid & bottom labels
        static constexpr std::array<std::pair<double, const char*>, 9> kGridHz{{
            {50.0, "50"},
            {100.0, "100"},
            {250.0, "250"},
            {500.0, "500"},
            {1000.0, "1k"},
            {2000.0, "2k"},
            {4000.0, "4k"},
            {8000.0, "8k"},
            {16000.0, "16k"},
        }};
        for (const auto& [hz, lbl] : kGridHz) {
            const float gx = x0 + logHzToNorm(hz) * plotW;
            vline(canvas, gx, y0, y1, 1.0f, t.inkA(0.048f));
            text(canvas, context_, lbl, gx - px(16.0f), y1 + px(5.0f), px(32.0f), px(12.0f), 8.4f, 0.42f,
                 Weight::regular, visage::Font::kCenter);
        }

        // 0 dB Force-Field horizon line
        hline(canvas, x0, horizonY, x1, 1.0f, t.inkA(0.16f));
        text(canvas, context_, "0 dB", x0 + px(2.0f), horizonY - px(12.0f), px(28.0f), px(10.0f), 8.0f, 0.36f,
             Weight::regular);

        // Compute 24-Bark x-positions across log frequency axis
        std::array<float, kBarkCount> bx{};
        for (int b = 0; b < kBarkCount; ++b)
            bx[static_cast<std::size_t>(b)] =
                x0 + logHzToNorm(law::kBarkCentersHz[static_cast<std::size_t>(b)]) * plotW;

        if (v.sounding) {
            // 1. Main 24-Bark translucent ink silhouette + contour
            visage::Path mainFill, mainLine;
            mainFill.moveTo(bx[0], y1);
            for (int b = 0; b < kBarkCount; ++b) {
                const auto bu = static_cast<std::size_t>(b);
                const float py = y1 - std::clamp(v.barkMain[bu], 0.0f, 1.0f) * plotH * 0.88f;
                mainFill.lineTo(bx[bu], py);
                if (b == 0)
                    mainLine.moveTo(bx[bu], py);
                else
                    mainLine.lineTo(bx[bu], py);
            }
            mainFill.lineTo(bx[kBarkCount - 1], y1);
            mainFill.close();
            canvas.setColor(t.inkA(0.085f));
            canvas.fill(mainFill, 0.0f, 0.0f, w, h);
            canvas.setColor(t.inkA(0.38f));
            canvas.stroke(mainLine, 0.0f, 0.0f, w, h, std::max(1.2f, px(1.3f)), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);

            // 2. Key / Sidechain 24-Bark warm gold contour
            visage::Path keyLine;
            for (int b = 0; b < kBarkCount; ++b) {
                const auto bu = static_cast<std::size_t>(b);
                const float py = y1 - std::clamp(v.barkKey[bu], 0.0f, 1.0f) * plotH * 0.86f;
                if (b == 0)
                    keyLine.moveTo(bx[bu], py);
                else
                    keyLine.lineTo(bx[bu], py);
            }
            canvas.setColor(keyColor(0.74f));
            canvas.stroke(keyLine, 0.0f, 0.0f, w, h, std::max(1.3f, px(1.5f)), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);

            // 3. Stereo-Azimuth Parting Halo Bars (symmetric emerald flux blooming around colliding bands!)
            for (int b = 0; b < kBarkCount; ++b) {
                const auto bu = static_cast<std::size_t>(b);
                const float pAmt = std::clamp(v.barkPart[bu], 0.0f, 1.0f);
                if (pAmt < 0.02f)
                    continue;
                const float span = pAmt * plotH * 0.24f;
                const float bw = std::max(px(2.5f), px(4.0f));
                canvas.setColor(t.accentA(0.18f + 0.42f * pAmt));
                canvas.roundedRectangle(bx[bu] - bw * 0.5f, horizonY - span, bw, 2.0f * span, bw * 0.5f);
            }

            // 4. Bipolar Repel / Attract Force-Field Gain Curve (exact barkGainDb[0..23] over -36..+12 dB!)
            visage::Path fieldFill, fieldLine;
            fieldFill.moveTo(bx[0], horizonY);
            for (int b = 0; b < kBarkCount; ++b) {
                const auto bu = static_cast<std::size_t>(b);
                const float gDb = std::clamp(v.barkGainDb[bu], -36.0f, 12.0f);
                const float dy =
                    (gDb < 0.0f) ? (-gDb / 36.0f) * (y1 - horizonY) * 0.88f : -(gDb / 12.0f) * (horizonY - y0) * 0.86f;
                const float py = std::clamp(horizonY + dy, y0 + px(2.0f), y1 - px(2.0f));
                fieldFill.lineTo(bx[bu], py);
                if (b == 0)
                    fieldLine.moveTo(bx[bu], py);
                else
                    fieldLine.lineTo(bx[bu], py);
            }
            fieldFill.lineTo(bx[kBarkCount - 1], horizonY);
            fieldFill.close();
            canvas.setColor(t.accentA(0.16f));
            canvas.fill(fieldFill, 0.0f, 0.0f, w, h);
            canvas.setColor(t.accentA(0.96f));
            canvas.stroke(fieldLine, 0.0f, 0.0f, w, h, std::max(1.8f, px(2.2f)), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        }

        // 5. Draggable Performance Morph XY Puck (X = Force Repel<->Attract, Y = Parting Tight<->Wide)
        const float pxNorm = 0.5f + 0.5f * std::clamp(context_.model.effective(ParamId::perfX), -1.0f, 1.0f);
        const float pyNorm = 0.5f - 0.5f * std::clamp(context_.model.effective(ParamId::perfY), -1.0f, 1.0f);
        const float padX = px(22.0f);
        const float padY = px(18.0f);
        const float ux = x0 + padX + pxNorm * std::max(1.0f, plotW - 2.0f * padX);
        const float uy = y0 + padY + pyNorm * std::max(1.0f, plotH - 2.0f * padY);

        // Subtle XY reticle lines when dragged or offset from center
        if (draggingXY_ || std::abs(context_.model.get(ParamId::perfX)) > 0.01f ||
            std::abs(context_.model.get(ParamId::perfY)) > 0.01f) {
            vline(canvas, ux, y0, y1, 1.0f, t.accentA(0.18f));
            hline(canvas, x0, uy, x1, 1.0f, t.accentA(0.18f));
        }

        const float outerR = px(draggingXY_ ? 13.0f : 11.0f);
        const float innerDot = px(4.0f);
        canvas.setColor(t.bg);
        canvas.circle(ux - outerR, uy - outerR, 2.0f * outerR);
        canvas.setColor(t.accentA(draggingXY_ ? 0.98f : 0.78f));
        canvas.ring(ux - outerR, uy - outerR, 2.0f * outerR, std::max(1.5f, px(1.8f)));
        canvas.setColor(t.accentA(0.95f));
        canvas.circle(ux - innerDot, uy - innerDot, 2.0f * innerDot);
        if (draggingXY_) {
            char puckTxt[48];
            std::snprintf(puckTxt, sizeof puckTxt, "%s %+.0f%% \xc2\xb7 PART %.0f%%", polarityWord, effForce * 100.0f,
                          context_.model.effective(ParamId::parting) * 100.0f);
            text(canvas, context_, puckTxt, ux + outerR + px(6.0f), uy - px(6.0f), px(155.0f), px(12.0f), 8.2f, 0.92f,
                 Weight::semibold);
        } else {
            text(canvas, context_, "XY", ux + outerR + px(5.0f), uy - px(5.5f), px(24.0f), px(11.0f), 8.0f, 0.58f,
                 Weight::semibold);
        }

        // 5b. Subtle plain-English 4-edge XY compass guides (brighten while dragging XY!)
        const float compassA = draggingXY_ ? 0.74f : 0.28f;
        text(canvas, context_, "\xe2\x86\x90 CARVE", x0 + px(4.0f), horizonY + px(4.0f), px(62.0f), px(11.0f), 7.8f,
             compassA, Weight::medium, visage::Font::kLeft);
        text(canvas, context_, "GLUE \xe2\x86\x92", x1 - px(66.0f), horizonY + px(4.0f), px(62.0f), px(11.0f), 7.8f,
             compassA, Weight::medium, visage::Font::kRight);
        text(canvas, context_, "\xe2\x86\x91 WIDE STEREO PART", x0 + plotW * 0.5f - px(64.0f), y0 + px(4.0f),
             px(128.0f), px(10.0f), 7.6f, compassA, Weight::medium, visage::Font::kCenter);

        // 6. Interactive 1-click Quick-Start strip when Main audio plays without an active Key (or in Dry Thru TX
        // mode).
        const auto actions = quickActions();
        if (!actions.empty()) {
            const float barH = px(28.0f);
            const float barY = y1 - barH - px(8.0f);
            const float barX = x0 + px(12.0f);
            const float barW = plotW - px(24.0f);
            const bool isDrySender = isDryKeySender();

            canvas.setColor(t.bgA(0.92f));
            canvas.roundedRectangle(barX, barY, barW, barH, px(5.0f));
            canvas.setColor(isDrySender ? t.accentA(0.65f) : keyColor(0.72f));
            canvas.roundedRectangleBorder(barX, barY, barW, barH, px(5.0f), std::max(1.0f, px(1.0f)));

            char msg[96];
            if (isDrySender) {
                const int sb = std::clamp(choiceInt(context_.model, ParamId::peerSendBus), 1, 4);
                std::snprintf(msg, sizeof msg,
                              "SENDING CLEAN KEY \xe2\x86\x92 P%d (DRY THRU)  \xc2\xb7  ON TARGET TRACK CLICK KEY P%d",
                              sb, sb);
            } else {
                std::snprintf(msg, sizeof msg, "NO KEY AUDIO YET \xe2\x80\x94 PICK ONE:");
            }
            const float labelW = actions.front().x - barX - px(14.0f);
            text(canvas, context_, msg, barX + px(10.0f), barY, std::max(px(80.0f), labelW), barH, 8.6f, 0.90f,
                 Weight::medium, visage::Font::kLeft);

            for (std::size_t i = 0; i < actions.size(); ++i) {
                const auto& a = actions[i];
                const bool hov = (static_cast<int>(i) == hoverAction_);
                const unsigned fillCol = a.primary
                                             ? t.accentA(hov ? 0.34f : 0.22f)
                                             : (a.amber ? keyColor(hov ? 0.30f : 0.16f) : t.inkA(hov ? 0.14f : 0.06f));
                const unsigned borderCol =
                    a.primary ? t.accentA(0.90f) : (a.amber ? keyColor(0.75f) : t.inkA(hov ? 0.42f : 0.22f));
                canvas.setColor(fillCol);
                canvas.roundedRectangle(a.x, a.y, a.w, a.h, px(3.5f));
                canvas.setColor(borderCol);
                canvas.roundedRectangleBorder(a.x, a.y, a.w, a.h, px(3.5f), std::max(1.0f, px(0.9f)));
                text(canvas, context_, a.label, a.x + px(4.0f), a.y, a.w - px(8.0f), a.h, 8.3f,
                     hov || a.primary ? 0.98f : 0.86f, Weight::semibold, visage::Font::kCenter);
            }
        } else {
            text(canvas, context_, "\xe2\x86\x93 TIGHT CENTER", x0 + plotW * 0.5f - px(52.0f), y1 - px(14.0f),
                 px(104.0f), px(10.0f), 7.6f, compassA, Weight::medium, visage::Font::kCenter);
        }
    }

  private:
    enum class QuickActionId { useSelf, linkPeer, sendPeer1, playDemo, resumeFx };

    struct QuickAction {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        QuickActionId id = QuickActionId::useSelf;
        int peerIndex = 0;
        std::string label;
        bool primary = false;
        bool amber = false;
    };

    bool isDryKeySender() const {
        const auto& v = context_.model.visuals();
        const int sendBus = std::clamp(choiceInt(context_.model, ParamId::peerSendBus), 0, 4);
        const int sceneIdx = std::clamp(choiceInt(context_.model, ParamId::auditionScene), 0, 4);
        return v.sounding && !v.keyActive && sceneIdx == 0 && sendBus > 0 && context_.model.get(ParamId::mix) <= 0.01f;
    }

    std::vector<QuickAction> quickActions() const {
        std::vector<QuickAction> out;
        const auto& v = context_.model.visuals();
        const int trigIdx = std::clamp(choiceInt(context_.model, ParamId::triggerSource), 0, 5);
        const int sceneIdx = std::clamp(choiceInt(context_.model, ParamId::auditionScene), 0, 4);
        if (!v.sounding || v.keyActive || sceneIdx != 0)
            return out;

        const float x0 = px(14.0f);
        const float plotW = std::max(1.0f, width() - 2.0f * x0);
        const float y1 = height() - px(24.0f);
        const float barH = px(28.0f);
        const float barY = y1 - barH - px(8.0f);
        const float barRight = x0 + plotW - px(18.0f);
        const float btnH = px(20.0f);
        const float btnY = barY + (barH - btnH) * 0.5f;
        const float gap = px(6.0f);

        if (isDryKeySender()) {
            const float bw = px(96.0f);
            out.push_back({barRight - bw, btnY, bw, btnH, QuickActionId::resumeFx, 0, "Resume FX", false, false});
            return out;
        }
        if (trigIdx == static_cast<int>(TriggerSource::self))
            return out;

        // Detect if another Conduit instance is already broadcasting live on Peer 1..4!
        int livePeer = -1;
        for (int p = 0; p < kPeerBusCount; ++p) {
            if (v.peerActive[static_cast<std::size_t>(p)]) {
                livePeer = p;
                break;
            }
        }

        const float w3 = px(108.0f);
        const float w2 = livePeer >= 0 ? px(124.0f) : px(122.0f);
        const float w1 = px(136.0f);
        const float x3 = barRight - w3;
        const float x2 = x3 - gap - w2;
        const float x1 = x2 - gap - w1;

        out.push_back({x1, btnY, w1, btnH, QuickActionId::useSelf, 0, "Use This Track (Self)", livePeer < 0, false});
        if (livePeer >= 0) {
            const int rIdx = std::clamp(v.peerRole[static_cast<std::size_t>(livePeer)], 0, 7);
            const std::string lbl = "Link P" + std::to_string(livePeer + 1) + " (" +
                                    std::string(kPeerRoleChoices[static_cast<std::size_t>(rIdx)]) + ")";
            out.push_back({x2, btnY, w2, btnH, QuickActionId::linkPeer, livePeer, lbl, true, false});
        } else {
            out.push_back({x2, btnY, w2, btnH, QuickActionId::sendPeer1, 0, "Send Key \xe2\x86\x92 P1", false, true});
        }
        out.push_back({x3, btnY, w3, btnH, QuickActionId::playDemo, 0, "Play 2-Track Demo", false, false});
        return out;
    }

    int hitQuickAction(visage::Point pt) const {
        const auto actions = quickActions();
        for (std::size_t i = 0; i < actions.size(); ++i) {
            const auto& a = actions[i];
            if (pt.x >= a.x && pt.x <= a.x + a.w && pt.y >= a.y && pt.y <= a.y + a.h)
                return static_cast<int>(i);
        }
        return -1;
    }

    void runQuickAction(int idx) {
        const auto actions = quickActions();
        if (idx < 0 || idx >= static_cast<int>(actions.size()))
            return;
        const auto& a = actions[static_cast<std::size_t>(idx)];
        switch (a.id) {
        case QuickActionId::useSelf:
            context_.model.begin(ParamId::triggerSource);
            context_.model.set(ParamId::triggerSource, static_cast<float>(TriggerSource::self));
            context_.model.end(ParamId::triggerSource);
            break;
        case QuickActionId::linkPeer:
            context_.model.begin(ParamId::triggerSource);
            context_.model.set(ParamId::triggerSource,
                               static_cast<float>(static_cast<int>(TriggerSource::peer1) + a.peerIndex));
            context_.model.end(ParamId::triggerSource);
            break;
        case QuickActionId::sendPeer1:
            context_.model.beginPair(ParamId::peerSendBus, ParamId::mix);
            context_.model.set(ParamId::peerSendBus, static_cast<float>(PeerSendBus::peer1));
            context_.model.set(ParamId::mix, 0.0f);
            context_.model.endPair(ParamId::peerSendBus, ParamId::mix);
            break;
        case QuickActionId::playDemo:
            context_.model.beginPair(ParamId::auditionScene, ParamId::monitorTrigger);
            context_.model.set(ParamId::auditionScene, static_cast<float>(AuditionScene::vocalPad));
            context_.model.set(ParamId::monitorTrigger, 1.0f);
            context_.model.endPair(ParamId::auditionScene, ParamId::monitorTrigger);
            break;
        case QuickActionId::resumeFx:
            context_.model.begin(ParamId::mix);
            context_.model.set(ParamId::mix, 1.0f);
            context_.model.end(ParamId::mix);
            break;
        }
    }

    void updateXY(visage::Point pt) {
        const float x0 = px(14.0f) + px(22.0f);
        const float x1 = width() - px(14.0f) - px(22.0f);
        const float y0 = px(32.0f) + px(18.0f);
        const float y1 = height() - px(24.0f) - px(18.0f);
        const float nx = std::clamp((pt.x - x0) / std::max(1.0f, x1 - x0), 0.0f, 1.0f);
        const float ny = std::clamp((pt.y - y0) / std::max(1.0f, y1 - y0), 0.0f, 1.0f);
        context_.model.set(ParamId::perfX, nx * 2.0f - 1.0f);
        context_.model.set(ParamId::perfY, 1.0f - ny * 2.0f);
        redraw();
    }

    bool draggingXY_ = false;
    int hoverAction_ = -1;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    float lastKey_ = -1.0f;
};

// -----------------------------------------------------------------------------
// Bottom Station Dock Plate (7 stations: FIELD, PARTING, SUB PHASE, STN & GLUE, PEER BUS, MASTER, MOTION)
// -----------------------------------------------------------------------------
class StationPlate final : public Panel {
  public:
    StationPlate(Context& ctx, Focus target, std::string title, std::function<std::string()> detail,
                 std::function<bool()> activeDot)
        : Panel(ctx), target_(target), title_(std::move(title)), detail_(std::move(detail)),
          activeDot_(std::move(activeDot)) {}

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        if (target_ == Focus::motion)
            context_.setMotion(context_.motionTab);
        else
            context_.setFocus(target_);
        redraw();
    }

    void tick() override {
        const bool sel = context_.focus == target_;
        const bool act = activeDot_ ? activeDot_() : false;
        const std::string det = detail_ ? detail_() : std::string{};
        if (sel != lastSel_ || act != lastAct_ || det != lastDet_) {
            lastSel_ = sel;
            lastAct_ = act;
            lastDet_ = det;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float w = width();
        const float h = height();
        const float r = px(5.0f);
        const bool sel = context_.focus == target_;
        const bool act = activeDot_ ? activeDot_() : false;
        const std::string det = detail_ ? detail_() : std::string{};

        canvas.setColor(sel ? t.inkA(0.080f) : (hovered_ ? t.inkA(0.048f) : t.inkA(0.025f)));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(sel ? t.accentA(0.70f) : t.inkA(hovered_ ? 0.18f : 0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, std::max(1.0f, px(1.0f)));

        if (sel) {
            canvas.setColor(t.accentA(0.95f));
            canvas.rectangle(px(8.0f), 0.5f, w - px(16.0f), px(2.0f));
        }
        if (act) {
            const float d = px(5.0f);
            canvas.setColor(t.accentA(0.92f));
            canvas.circle(w - px(13.0f), px(9.0f), d);
        }

        caps(canvas, context_, title_, px(10.0f), px(7.0f), px(11.0f), sel ? 0.96f : 0.60f, 8.8f);
        text(canvas, context_, det, px(10.0f), px(21.0f), w - px(18.0f), px(16.0f), 10.2f, sel ? 0.90f : 0.56f,
             Weight::regular);
    }

  private:
    Focus target_;
    std::string title_;
    std::function<std::string()> detail_;
    std::function<bool()> activeDot_;
    bool hovered_ = false;
    bool lastSel_ = false;
    bool lastAct_ = false;
    std::string lastDet_;
};

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), trigChooser_(ctx, ParamId::triggerSource, "KEY"),
          auditionChooser_(ctx, ParamId::auditionScene, "DEMO"), monitorToggle_(ctx, ParamId::monitorTrigger, "Hear"),
          deltaToggle_(ctx, ParamId::deltaListen, "Delta"),
          sources_(ctx, {static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                         static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                         static_cast<int>(ModSource::mod5), static_cast<int>(ModSource::mod6),
                         static_cast<int>(ModSource::keyEnv), static_cast<int>(ModSource::collision),
                         static_cast<int>(ModSource::phaseErr), static_cast<int>(ModSource::centroid),
                         static_cast<int>(ModSource::flux), hba::kit::kNoSource}),
          radar_(ctx), phaseRadar_(ctx), peerMatrix_(ctx),
          dragOut_(
              ctx, "DRAG WAV",
              [this]() -> hba::kit::DragOut::Status {
                  const auto st = context_.model.exportState();
                  return {st == ExportState::ready, st == ExportState::rendering, st == ExportState::failed, "2 bars"};
              },
              [this] { context_.model.bounceExport(); }, [this] { context_.model.dragExportedFile(); }) {
        addChild(&trigChooser_);
        addChild(&auditionChooser_);
        addChild(&monitorToggle_);
        addChild(&deltaToggle_);
        addChild(&sources_);
        addChild(&radar_);
        addChild(&phaseRadar_);
        addChild(&peerMatrix_);
        addChild(&dragOut_);

        // 7 Station Plates across the bottom dock
        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::field, "FIELD",
            [this] {
                const float f = context_.model.get(ParamId::force);
                const char* dir = f < -0.02f ? "Repel " : (f > 0.02f ? "Attract " : "Flat ");
                return std::string(dir) + formatValue(spec(ParamId::force), f);
            },
            [this] { return std::abs(context_.model.get(ParamId::force)) > 0.01f; }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::parting, "PARTING",
            [this] {
                const int pm = std::clamp(choiceInt(context_.model, ParamId::partMode), 0, 3);
                return std::string(kPartModeChoices[static_cast<std::size_t>(pm)]) + " \xc2\xb7 " +
                       formatValue(spec(ParamId::parting), context_.model.get(ParamId::parting));
            },
            [this] { return context_.model.get(ParamId::parting) > 0.01f; }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::subPhase, "SUB PHASE",
            [this] {
                return "Lock " + formatValue(spec(ParamId::subLock), context_.model.get(ParamId::subLock)) +
                       " \xc2\xb7 " + formatValue(spec(ParamId::subFreq), context_.model.get(ParamId::subFreq));
            },
            [this] { return context_.model.get(ParamId::subLock) > 0.01f; }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::stnGlue, "STN & GLUE",
            [this] {
                return "STN " + formatValue(spec(ParamId::stnFocus), context_.model.get(ParamId::stnFocus)) +
                       " \xc2\xb7 Drive " + formatValue(spec(ParamId::drive), context_.model.get(ParamId::drive));
            },
            [this] {
                return context_.model.get(ParamId::drive) > 0.02f || context_.model.get(ParamId::bodyGlue) > 0.02f ||
                       std::abs(context_.model.get(ParamId::transPunch)) > 0.02f;
            }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::peerBus, "PEER BUS",
            [this] {
                const int r = std::clamp(choiceInt(context_.model, ParamId::peerRole), 0, 7);
                const int sb = std::clamp(choiceInt(context_.model, ParamId::peerSendBus), 0, 4);
                return std::string(kPeerRoleChoices[static_cast<std::size_t>(r)]) + " \xe2\x86\x92 " +
                       std::string(kPeerSendBusChoices[static_cast<std::size_t>(sb)]);
            },
            [this] {
                return choiceInt(context_.model, ParamId::peerSendBus) > 0 ||
                       choiceInt(context_.model, ParamId::triggerSource) >= static_cast<int>(TriggerSource::peer1);
            }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::master, "MASTER",
            [this] {
                static constexpr std::array<const char*, 4> kShort{"LP", "BP", "HP", "Notch"};
                const int fm = std::clamp(choiceInt(context_.model, ParamId::filterMode), 0, 3);
                return std::string(kShort[static_cast<std::size_t>(fm)]) + " " +
                       formatValue(spec(ParamId::filterHz), context_.model.get(ParamId::filterHz));
            },
            [this] { return context_.model.get(ParamId::limit) >= 0.5f; }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::motion, "MOTION",
            [this] {
                int active = 0;
                for (int s = 0; s < kModSlotCount; ++s)
                    if (context_.model.modRoute(s).active())
                        ++active;
                return std::to_string(active) + " routes \xc2\xb7 " +
                       formatValue(spec(ParamId::motion), context_.model.get(ParamId::motion));
            },
            [this] { return context_.model.get(ParamId::motion) > 0.01f; }));

        for (auto& st : stations_)
            addChild(st.get());
    }

    void resized() override {
        const float w = width();
        const float padX = px(kPadX);
        const float topY = px(kTopY);

        trigChooser_.setBounds(padX, topY + px(3.0f), px(142.0f), px(22.0f));
        auditionChooser_.setBounds(padX + px(152.0f), topY + px(3.0f), px(176.0f), px(22.0f));
        monitorToggle_.setBounds(padX + px(340.0f), topY + px(4.0f), px(66.0f), px(20.0f));
        deltaToggle_.setBounds(padX + px(416.0f), topY + px(4.0f), px(72.0f), px(20.0f));

        // Resize sources_ once before querying contentWidth() so Retina DPI never clips it;
        // add 14 px leading gutter so Mod 1's left wired-route dot is never clipped.
        sources_.setBounds(0.0f, topY, w, px(28.0f));
        const float sw = sources_.contentWidth() + px(14.0f);
        sources_.setBounds(w - padX - sw, topY, sw, px(28.0f));

        const float heroW = w - 2.0f * padX;
        const float heroY = px(kHeroTop);
        const float heroH = px(kHeroH);
        const float gap = px(10.0f);
        const float sideW = px(316.0f);
        const float radarW = heroW - sideW - gap;

        radar_.setBounds(padX, heroY, radarW, heroH);
        dragOut_.setBounds(padX + radarW - px(164.0f), heroY + px(5.0f), px(152.0f), px(22.0f));

        const float phaseH = std::floor((heroH - gap) * 0.56f);
        const float peerH = heroH - gap - phaseH;
        phaseRadar_.setBounds(padX + radarW + gap, heroY, sideW, phaseH);
        peerMatrix_.setBounds(padX + radarW + gap, heroY + phaseH + gap, sideW, peerH);

        const float dockY = px(kDockTop);
        const float dockH = px(kDockH);
        const float dockGap = px(8.0f);
        const int n = static_cast<int>(stations_.size());
        const float plateW = (heroW - dockGap * static_cast<float>(n - 1)) / static_cast<float>(n);
        for (int i = 0; i < n; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(padX + static_cast<float>(i) * (plateW + dockGap), dockY,
                                                              plateW, dockH);
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    hba::kit::Chooser trigChooser_;
    hba::kit::Chooser auditionChooser_;
    hba::kit::Toggle monitorToggle_;
    hba::kit::Toggle deltaToggle_;
    hba::kit::SourceStrip sources_;
    ForceFieldRadar radar_;
    PhaseRadarPanel phaseRadar_;
    PeerBusMatrix peerMatrix_;
    hba::kit::DragOut dragOut_;
    std::vector<std::unique_ptr<StationPlate>> stations_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace cd::ui
