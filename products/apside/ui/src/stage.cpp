// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Apside Hero Stage:
//   Left (x=24..632, y=12..354): Live 4D Limit-Cycle Phase Portrait ((x1, x2) primary orbit in Molten Copper
//     over (x3, x4) shadow plane in Orbital Ice-Blue; drag X Pinch, Y Bifurcate, Shift+X Torus, wheel Species;
//     inline Touch Play / Hold / WAV Bounce-Drag hotspots).
//   Right Top (x=648..1256, y=12..226): Live Curved Jawari Contact Bridge (exact Signorini parabolic surface
//     aps::jawariBridgeSurfaceY, live vibrating waveform grazing & wrapping along the bridge, 3-mode bouncing
//     barrier deflection + periapsis impact flare; drag X Curve, Y Press, Shift+X Recoil, wheel Recoil Hz).
//   Right Bottom (x=648..1256, y=236..354): Live 48-bin output spectrum overlaid with the exact bilinear
//     Tone Filter response and LR4 Mono Below crossover; drag X Tone Cutoff, Y Tone Res.
//   Bottom Strip (y=362..404): 5 clickable station tabs on left + canonical hba::kit::SourceStrip on right.
#include "panels.h"

#include "aps/engine.h"
#include "aps/filter_law.h"

#include <hba/dsp/picture_grid.h>
#include <hba/kit/controls.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/touch.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace aps::ui {

namespace {

using TouchChip = hba::kit::TouchAudition::Chip;

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

int choiceOf(const Context& ctx, ParamId id) {
    const auto& s = spec(id);
    return std::clamp(static_cast<int>(std::lround(ctx.model.get(id))), 0,
                      std::max(0, static_cast<int>(s.choices.size()) - 1));
}

bool flagOf(const Context& ctx, ParamId id) { return ctx.model.get(id) >= 0.5f; }

float freqToUnit(float hz) { return std::clamp(kFreqAxis.unit(std::clamp(hz, kLowHz, kHighHz)), 0.0f, 1.0f); }
float unitToFreq(float u) { return kFreqAxis.value(std::clamp(u, 0.0f, 1.0f)); }

float dbToY(float db, float gy, float gh) {
    const float u = std::clamp((db - kFloorDb) / (kCeilingDb - kFloorDb), 0.0f, 1.0f);
    return gy + (1.0f - u) * gh;
}

// ============================================================================
// 1. LIVE 4D LIMIT-CYCLE PHASE PORTRAIT HERO CANVAS
// ============================================================================
class LimitCyclePhaseCanvas final : public visage::Frame, public Live {
  public:
    explicit LimitCyclePhaseCanvas(Context& ctx)
        : ctx_(ctx), touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = 4, .chord = 1},
                            [this](bool on, int chord) { ctx_.model.setTouchPlay(on, 48, chord); }),
          speciesWheel_(*this) {
        ctx_.live.push_back(this);
        for (int ci = 0; ci < 3; ++ci) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, ci]() -> std::string {
                    static constexpr const char* kChordNames[4] = {"Note", "Min 7", "Maj 7", "9th"};
                    if (ci == 0)
                        return std::string("Touch Play, ") + (touch_.enabled() ? "on, " : "off, ") +
                               kChordNames[touch_.chord()];
                    if (ci == 1)
                        return touch_.held() ? "Hold audition chord, on" : "Hold audition chord, off";
                    return ctx_.model.bounceState() == BounceState::failed ? "WAV failed. Retry bounce"
                                                                           : "Bounce and drag WAV stem";
                },
                [this, ci]() { activateChip(ci); });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(ci)] = std::move(spot);
        }
    }

    ~LimitCyclePhaseCanvas() override {
        if (dragging_) {
            dragging_ = false;
            const ParamId xParam = shiftDrag_ ? ParamId::torus : ParamId::pinch;
            ctx_.model.endPair(xParam, ParamId::bifurcate);
        }
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        layoutChips();
        for (std::size_t i = 0; i < chipSpots_.size(); ++i) {
            const auto& c = chips_[i];
            if (chipSpots_[i])
                chipSpots_[i]->setBounds(c.x, c.y, c.w, c.h);
        }
    }

    void tick() override {
        touch_.sync();
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::oscSpecies));
        k.add(ctx_.model.get(ParamId::pinch));
        k.add(ctx_.model.get(ParamId::bifurcate));
        k.add(ctx_.model.get(ParamId::torus));
        k.add(ctx_.model.get(ParamId::catchAmt));
        k.add(ctx_.model.get(ParamId::unisonVoices));
        k.add(ctx_.model.get(ParamId::touchPlay));
        k.add(static_cast<float>(ctx_.model.bounceState()));
        k.add(static_cast<float>(hoverChip_));
        k.add(touch_.held() ? 1.0f : 0.0f);
        k.add(static_cast<float>(touch_.chord()));
        if (snap.active) {
            k.add(snap.effectivePinch);
            k.add(snap.effectiveBifurcate);
            k.add(snap.effectiveTorus);
            k.add(snap.effectiveCatch);
            k.add(static_cast<float>(snap.activeVoices));
            k.add(snap.peakL + snap.peakR);
        }
        const float keyNow = k.asFloat();
        if (keyNow != drawnKey_ || snap.active) {
            drawnKey_ = keyNow;
            for (auto& spot : chipSpots_)
                if (spot)
                    spot->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const float w = width();
        const float h = height();
        const float r = ctx_.px(8.0f);
        const auto& t = ctx_.theme;
        const auto& snap = ctx_.model.visuals();
        const bool sounding = snap.active;

        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const Params played = ctx_.model.playedParams();
        const int spIdx = played.choice(ParamId::oscSpecies);
        const float pinch = sounding ? snap.effectivePinch : std::clamp(played[ParamId::pinch], 0.0f, 1.0f);
        const float bif = sounding ? snap.effectiveBifurcate : std::clamp(played[ParamId::bifurcate], 0.0f, 1.0f);
        const float tor = sounding ? snap.effectiveTorus : std::clamp(played[ParamId::torus], 0.0f, 1.0f);
        const float catchVal = std::clamp(played[ParamId::catchAmt], 0.0f, 1.0f);
        const float energy = sounding ? std::clamp(snap.ampEnvPeak * 0.85f + snap.peakL * 0.35f, 0.0f, 1.0f) : 0.0f;

        const visage::Bounds p = plot();
        const float cx = p.x() + p.width() * 0.5f;
        const float cy = p.y() + p.height() * 0.51f;
        const float rad = std::min(p.width(), p.height()) * 0.42f;

        // Subtle polar reference reticle (unit attractor + outer catch ring)
        canvas.setColor(t.inkA(0.055f));
        hline(canvas, p.x() + p.width() * 0.08f, cy, p.width() * 0.84f, ctx_.px(0.85f), t.inkA(0.055f));
        vline(canvas, cx, p.y() + p.height() * 0.06f, p.height() * 0.88f, ctx_.px(0.85f), t.inkA(0.055f));
        for (float ringMul : {0.55f, 1.0f}) {
            const float rr = rad * ringMul;
            visage::Path circle;
            for (int i = 0; i <= 48; ++i) {
                const float a = 6.2831853f * static_cast<float>(i) / 48.0f;
                const float px = cx + rr * std::cos(a);
                const float py = cy + rr * std::sin(a);
                if (i == 0)
                    circle.moveTo(px, py);
                else
                    circle.lineTo(px, py);
            }
            circle.close();
            canvas.setColor(t.inkA(ringMul > 0.8f ? 0.08f : 0.045f));
            canvas.stroke(circle, 0.0f, 0.0f, w, h, ctx_.px(0.9f), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        }

        // Warm copper focal aura around periapsis
        for (int ring = 0; ring < 3; ++ring) {
            const float rr = rad * (0.48f + 0.24f * static_cast<float>(ring));
            const float a = (0.045f - 0.012f * static_cast<float>(ring)) * (1.0f + 0.9f * energy);
            canvas.setColor(hba::ui::colour::withAlpha(ring == 2 ? iceLight() : copperLight(), a));
            canvas.circle(cx - rr, cy - rr, 2.0f * rr);
        }

        // Refresh cached resting orbit only when species or parameters change
        const std::array<float, 4> restKey{static_cast<float>(spIdx), std::round(pinch * 200.0f),
                                           std::round(bif * 200.0f), std::round(tor * 200.0f)};
        if (!sounding && restKey != cachedRestKey_) {
            cachedRestKey_ = restKey;
            Engine::sampleRestingOrbit(spIdx, pinch, bif, tor, restX1_, restX2_, restX3_, restX4_);
        }

        const auto& ox1 = sounding ? snap.orbitX1 : restX1_;
        const auto& ox2 = sounding ? snap.orbitX2 : restX2_;
        const auto& ox3 = sounding ? snap.orbitX3 : restX3_;
        const auto& ox4 = sounding ? snap.orbitX4 : restX4_;

        const float scale = rad * 0.62f;

        // 1. Draw (x3, x4) shadow plane in Orbital Ice-Blue (visualizes Bifurcate & Torus!)
        {
            const float shadowVis = std::clamp(0.18f + 0.55f * (bif + tor) + 0.25f * pinch, 0.18f, 0.85f);
            for (int i = 0; i + 1 < kTelemetryOrbitPts; ++i) {
                const auto i0 = static_cast<std::size_t>(i);
                const auto i1 = static_cast<std::size_t>(i + 1);
                const float x0 = cx + ox3[i0] * scale;
                const float y0 = cy - ox4[i0] * scale;
                const float x1 = cx + ox3[i1] * scale;
                const float y1 = cy - ox4[i1] * scale;
                const float trail = static_cast<float>(i + 1) / static_cast<float>(kTelemetryOrbitPts);
                canvas.setColor(hba::ui::colour::withAlpha(iceLight(), shadowVis * (0.28f + 0.72f * trail)));
                canvas.segment(x0, y0, x1, y1, ctx_.px(1.45f), true);
            }
        }

        // 2. Draw primary (x1, x2) 4D limit-cycle attractor in Molten Solar Copper (velocity-weighted!)
        {
            for (int i = 0; i + 1 < kTelemetryOrbitPts; ++i) {
                const auto i0 = static_cast<std::size_t>(i);
                const auto i1 = static_cast<std::size_t>(i + 1);
                const float x0 = cx + ox1[i0] * scale;
                const float y0 = cy - ox2[i0] * scale;
                const float x1 = cx + ox1[i1] * scale;
                const float y1 = cy - ox2[i1] * scale;
                const float speed = std::hypot(ox1[i1] - ox1[i0], ox2[i1] - ox2[i0]);
                // Saddle-node constriction slows velocity -> luminous hot copper flare at the Pinch!
                const float pinchGlow = std::clamp(1.0f - speed * 2.2f, 0.0f, 1.0f);
                const float trail = static_cast<float>(i + 1) / static_cast<float>(kTelemetryOrbitPts);
                const unsigned segCol = (pinchGlow > 0.55f && pinch > 0.15f) ? sparkLight() : copperLight();
                const float alpha = (0.35f + 0.65f * trail) * (0.72f + 0.28f * pinchGlow);
                canvas.setColor(hba::ui::colour::withAlpha(segCol, alpha));
                canvas.segment(x0, y0, x1, y1, ctx_.px(1.8f + 1.1f * pinchGlow * pinch), true);
            }
            // Live orbiting head dot
            const auto last = static_cast<std::size_t>(kTelemetryOrbitPts - 1);
            const float hx = cx + ox1[last] * scale;
            const float hy = cy - ox2[last] * scale;
            const float dotR = ctx_.px(3.6f + 1.8f * energy);
            canvas.setColor(hba::ui::colour::withAlpha(sparkLight(), 0.28f));
            canvas.circle(hx - dotR * 2.2f, hy - dotR * 2.2f, dotR * 4.4f);
            canvas.setColor(sparkLight());
            canvas.circle(hx - dotR, hy - dotR, dotR * 2.0f);
        }

        // Interactive Pinch / Bifurcate crosshair indicator inside plot
        {
            const float handleX = p.x() + p.width() * (0.08f + 0.84f * pinch);
            const float handleY = p.y() + p.height() * (0.90f - 0.80f * bif);
            const float hr = ctx_.px(4.5f);
            canvas.setColor(hba::ui::colour::withAlpha(copperLight(), 0.24f));
            canvas.circle(handleX - hr * 2.1f, handleY - hr * 2.1f, hr * 4.2f);
            canvas.setColor(copperLight());
            canvas.ring(handleX - hr, handleY - hr, hr * 2.0f, ctx_.px(1.5f));
        }

        // Top HUD: Eyebrow, Species Name, active voice constellation dots
        const float padX = ctx_.px(14.0f);
        const float topY = ctx_.px(11.0f);
        const float dotsLeft = w - padX - ctx_.px(6.0f + static_cast<float>(kMaxVoices - 1) * 9.0f);
        caps(canvas, ctx_, ctx_.narrow ? "4D ORBIT" : "4D LIMIT-CYCLE ORBIT", padX, topY, ctx_.px(11.0f), 0.50f, 8.2f);
        const std::string spName = upper(choices::species[static_cast<std::size_t>(spIdx)]);
        const float spX = padX + ctx_.px(ctx_.narrow ? 68.0f : 148.0f);
        const float spMaxW = std::max(ctx_.px(40.0f), std::min(ctx_.px(180.0f), dotsLeft - spX - ctx_.px(8.0f)));
        caps(canvas, ctx_, spName.c_str(), spX, topY, ctx_.px(11.0f), 0.92f, 8.4f, visage::Font::kLeft, spMaxW,
             copperLight());

        // Voice dots at top-right
        for (int vi = 0; vi < kMaxVoices; ++vi) {
            const float dx = w - padX - ctx_.px(6.0f + static_cast<float>(kMaxVoices - 1 - vi) * 9.0f);
            const float dy = topY + ctx_.px(2.5f);
            const bool on = snap.voices[static_cast<std::size_t>(vi)].active;
            canvas.setColor(on ? copperLight() : t.inkA(0.14f));
            canvas.circle(dx, dy, ctx_.px(on ? 5.0f : 3.5f));
        }

        // Bottom HUD: live Pinch / Bifurcate / Torus / Catch readout on left + Touch/Hold/WAV chips on right
        char readout[128];
        if (ctx_.narrow) {
            std::snprintf(readout, sizeof readout, "P %.0f%%  B %.0f%%", static_cast<double>(pinch * 100.0f),
                          static_cast<double>(bif * 100.0f));
        } else {
            std::snprintf(readout, sizeof readout, "PINCH %.0f%%   BIF %.0f%%   TORUS %.0f%%   CATCH %.0f%%",
                          static_cast<double>(pinch * 100.0f), static_cast<double>(bif * 100.0f),
                          static_cast<double>(tor * 100.0f), static_cast<double>(catchVal * 100.0f));
        }
        caps(canvas, ctx_, readout, padX, h - ctx_.px(22.0f), ctx_.px(11.0f), 0.58f, 8.0f, visage::Font::kLeft,
             ctx_.narrow ? ctx_.px(130.0f) : ctx_.px(340.0f));

        layoutChips();
        drawChips(canvas);

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, 1.0f);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip != hoverChip_) {
            hoverChip_ = chip;
            redraw();
        }
        if (chip == 0)
            ctx_.hoverTip(*this, static_cast<int>(ParamId::touchPlay),
                          "Touch Play: press canvas to audition. Shift-click or wheel changes chord.");
        else if (chip == 1)
            ctx_.hoverTip(*this, -1, "Latch audition chord hands-free while shaping the orbit and bridge.");
        else if (chip == 2)
            ctx_.hoverTip(*this, -1, "Render and drag a stereo WAV stem straight into your DAW.");
        else
            ctx_.hoverTip(*this, static_cast<int>(ParamId::pinch),
                          "Drag X Pinch, Y Bifurcate, Shift+X Torus. Wheel steps Species.");
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hoverChip_ != -1) {
            hoverChip_ = -1;
            redraw();
        }
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip == 0 || chip == 1) {
            touch_.chipDown(chip == 0 ? TouchChip::play : TouchChip::hold, e, ctx_, *this);
            return;
        }
        if (chip == 2) {
            if (e.isLeftButton()) {
                ctx_.model.startWavDrag();
                redraw();
            }
            return;
        }
        if (e.shouldTriggerPopup()) {
            hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::pinch), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        if (dragging_) {
            dragging_ = false;
            ctx_.model.endPair(shiftDrag_ ? ParamId::torus : ParamId::pinch, ParamId::bifurcate);
        }
        ctx_.openStation(Focus::orbit);
        touch_.press();
        shiftDrag_ = e.isShiftDown();
        dragging_ = true;
        const ParamId xParam = shiftDrag_ ? ParamId::torus : ParamId::pinch;
        ctx_.model.beginPair(xParam, ParamId::bifurcate);
        applyDrag(e.position);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        applyDrag(e.position);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        touch_.mouseUp(e);
        if (!dragging_)
            return;
        dragging_ = false;
        const ParamId xParam = shiftDrag_ ? ParamId::torus : ParamId::pinch;
        ctx_.model.endPair(xParam, ParamId::bifurcate);
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const float turn = hba::kit::WheelSteps::notches(e);
        if (turn == 0.0f)
            return false;
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip == 0 || chip == 1) {
            if (touch_.wheel(turn))
                redraw();
            return true;
        }
        const int step = speciesWheel_.step(e);
        if (step == 0)
            return true;
        const int cur = choiceOf(ctx_, ParamId::oscSpecies);
        const int next = (cur + (step > 0 ? 1 : -1) + kSpeciesCount) % kSpeciesCount;
        ctx_.model.beginNudge(ParamId::oscSpecies);
        ctx_.model.set(ParamId::oscSpecies, static_cast<float>(next));
        ctx_.model.end(ParamId::oscSpecies);
        redraw();
        return true;
    }

  private:
    struct ChipRect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    visage::Bounds plot() const {
        const float top = ctx_.px(30.0f);
        const float bot = ctx_.px(34.0f);
        return {ctx_.px(14.0f), top, std::max(10.0f, width() - ctx_.px(28.0f)), std::max(10.0f, height() - top - bot)};
    }

    void layoutChips() {
        const float h = ctx_.touch ? std::max(ctx_.px(24.0f), hba::ui::TouchRouter::kSquare * 0.56f) : ctx_.px(21.0f);
        const float y = height() - h - ctx_.px(8.0f);
        const float gap = ctx_.px(5.0f);
        const float wWav = ctx_.px(48.0f);
        const float wHold = ctx_.px(50.0f);
        const float wPlay = ctx_.px(54.0f);
        float rx = width() - ctx_.px(12.0f);
        chips_[2] = {rx - wWav, y, wWav, h};
        rx -= wWav + gap;
        chips_[1] = {rx - wHold, y, wHold, h};
        rx -= wHold + gap;
        chips_[0] = {rx - wPlay, y, wPlay, h};
    }

    int chipAt(float x, float y) const {
        for (int i = 0; i < 3; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (x >= c.x && x <= c.x + c.w && y >= c.y && y <= c.y + c.h)
                return i;
        }
        return -1;
    }

    void activateChip(int ci) {
        if (ci == 0)
            touch_.togglePlay();
        else if (ci == 1)
            touch_.toggleHold();
        else
            ctx_.model.startWavDrag();
        redraw();
    }

    void drawChips(visage::Canvas& canvas) {
        const auto& t = ctx_.theme;
        const BounceState bs = ctx_.model.bounceState();
        const char* labels[3] = {"PLAY", "HOLD",
                                 bs == BounceState::rendering ? "..." : (bs == BounceState::ready ? "DRAG" : "WAV")};
        const bool active[3] = {touch_.enabled(), touch_.held(), bs == BounceState::ready};
        for (int i = 0; i < 3; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            const bool hov = hoverChip_ == i;
            const unsigned accent = (i == 2) ? iceLight() : copperLight();
            canvas.setColor(active[i] ? hba::ui::colour::withAlpha(accent, 0.22f)
                                      : (hov ? t.inkA(0.10f) : t.inkA(0.05f)));
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(active[i] ? hba::ui::colour::withAlpha(accent, 0.72f) : t.inkA(hov ? 0.22f : 0.11f));
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), 1.0f);
            caps(canvas, ctx_, labels[i], c.x, c.y + (c.h - ctx_.px(10.0f)) * 0.5f, ctx_.px(10.0f),
                 active[i] ? 0.98f : 0.68f, 7.6f, visage::Font::kCenter, c.w, active[i] ? accent : 0u);
        }
    }

    void applyDrag(visage::Point pos) {
        const visage::Bounds p = plot();
        const float ux =
            std::clamp((pos.x - (p.x() + p.width() * 0.08f)) / std::max(1.0f, p.width() * 0.84f), 0.0f, 1.0f);
        const float uy =
            std::clamp(1.0f - (pos.y - (p.y() + p.height() * 0.10f)) / std::max(1.0f, p.height() * 0.80f), 0.0f, 1.0f);
        const ParamId xParam = shiftDrag_ ? ParamId::torus : ParamId::pinch;
        ctx_.model.set(xParam, ctx_.model.throughRoutes(xParam, ux));
        ctx_.model.set(ParamId::bifurcate, ctx_.model.throughRoutes(ParamId::bifurcate, uy));
        redraw();
    }

    Context& ctx_;
    hba::kit::TouchAudition touch_;
    hba::kit::WheelSteps speciesWheel_;
    std::array<ChipRect, 3> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 3> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    std::array<float, kTelemetryOrbitPts> restX1_{};
    std::array<float, kTelemetryOrbitPts> restX2_{};
    std::array<float, kTelemetryOrbitPts> restX3_{};
    std::array<float, kTelemetryOrbitPts> restX4_{};
    std::array<float, 4> cachedRestKey_{-1.0f, -1.0f, -1.0f, -1.0f};
    int hoverChip_ = -1;
    bool dragging_ = false;
    bool shiftDrag_ = false;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 2. LIVE CURVED JAWARI CONTACT BRIDGE HERO CANVAS
// ============================================================================
class JawariBridgeCanvas final : public visage::Frame, public Live {
  public:
    explicit JawariBridgeCanvas(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        subSpot_ = std::make_unique<hba::kit::Hotspot>(
            ctx_,
            [this]() {
                return flagOf(ctx_, ParamId::subToBridge) ? "Sub Anchor routed into Jawari bridge"
                                                          : "Sub Anchor bypasses Jawari bridge";
            },
            [this]() { toggleSubRoute(); });
        addChild(subSpot_.get());
    }

    ~JawariBridgeCanvas() override {
        if (dragging_) {
            dragging_ = false;
            const ParamId xParam = shiftDrag_ ? ParamId::jawariRecoil : ParamId::jawariCurve;
            ctx_.model.endPair(xParam, ParamId::jawariPress);
        }
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        layoutSubChip();
        if (subSpot_)
            subSpot_->setBounds(subChip_.x, subChip_.y, subChip_.w, subChip_.h);
    }

    void tick() override {
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::jawariPress));
        k.add(ctx_.model.get(ParamId::jawariCurve));
        k.add(ctx_.model.get(ParamId::jawariYield));
        k.add(ctx_.model.get(ParamId::jawariRecoil));
        k.add(ctx_.model.get(ParamId::jawariHz));
        k.add(ctx_.model.get(ParamId::jawariSpan));
        k.add(ctx_.model.get(ParamId::jawariMix));
        k.add(ctx_.model.get(ParamId::extInput));
        k.add(ctx_.model.get(ParamId::subToBridge));
        k.add(hoverSub_ ? 1.0f : 0.0f);
        if (snap.active) {
            k.add(snap.effectivePress);
            k.add(snap.effectiveRecoilHz);
            k.add(snap.bridgePosL);
            k.add(snap.bridgeImpact);
        }
        const float keyNow = k.asFloat();
        if (keyNow != drawnKey_ || snap.active) {
            drawnKey_ = keyNow;
            if (subSpot_)
                subSpot_->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const float w = width();
        const float h = height();
        const float r = ctx_.px(8.0f);
        const auto& t = ctx_.theme;
        const auto& snap = ctx_.model.visuals();
        const bool sounding = snap.active;

        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const Params played = ctx_.model.playedParams();
        const float press = sounding ? snap.effectivePress : std::clamp(played[ParamId::jawariPress], 0.0f, 1.0f);
        const float curve = std::clamp(played[ParamId::jawariCurve], 0.0f, 1.0f);
        const float yield = std::clamp(played[ParamId::jawariYield], 0.0f, 1.0f);
        const float recoil = std::clamp(played[ParamId::jawariRecoil], 0.0f, 1.0f);
        const float span01 = std::clamp(played[ParamId::jawariSpan], 0.0f, 1.0f);
        const float recoilHz = sounding ? snap.effectiveRecoilHz : played[ParamId::jawariHz];
        const float bPos = sounding ? 0.5f * (snap.bridgePosL + snap.bridgePosR) : 0.0f;
        const float impact = sounding ? std::clamp(snap.bridgeImpact, 0.0f, 1.0f) : 0.0f;

        const float px0 = ctx_.px(16.0f);
        const float py0 = ctx_.px(32.0f);
        const float pw = std::max(10.0f, w - ctx_.px(32.0f));
        const float ph = std::max(10.0f, h - ctx_.px(60.0f));
        const float midY = py0 + ph * 0.44f;
        const float ampY = ph * 0.36f;

        hline(canvas, px0, midY, pw, ctx_.px(0.85f), t.inkA(0.06f));

        // 1. Draw curved Jawari solid bridge surface using exact core equation jawariBridgeSurfaceY()
        constexpr int kPts = 72;
        std::array<float, kPts> bx{};
        std::array<float, kPts> by{};
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            const float surf = jawariBridgeSurfaceY(press, curve, span01, bPos * 0.65f, u);
            bx[static_cast<std::size_t>(i)] = px0 + u * pw;
            by[static_cast<std::size_t>(i)] =
                std::clamp(midY - surf * ampY, py0 + ctx_.px(4.0f), py0 + ph - ctx_.px(2.0f));
        }

        // Recessed solid bridge body fill beneath the curved barrier
        const float botY = py0 + ph;
        for (int i = 0; i + 1 < kPts; ++i) {
            const auto i0 = static_cast<std::size_t>(i);
            const float x0 = bx[i0];
            const float colW = (bx[i0 + 1] - x0) + 0.6f;
            const float topCol = by[i0];
            const float bodyH = std::max(0.0f, botY - topCol);
            const float graz = std::max(0.0f, 1.0f - static_cast<float>(i) / 36.0f);
            canvas.setColor(hba::ui::colour::withAlpha(iceLight(), 0.055f + 0.065f * graz + 0.08f * impact * graz));
            canvas.rectangle(x0, topCol, colW, bodyH);
        }

        // Glowing curved bridge surface edge (flares copper/amber at grazing impact!)
        for (int i = 0; i + 1 < kPts; ++i) {
            const auto i0 = static_cast<std::size_t>(i);
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            const float hot = std::clamp((1.0f - u * 1.4f) * (0.25f + 0.75f * impact), 0.0f, 1.0f);
            const unsigned col = hot > 0.45f ? sparkLight() : iceLight();
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.55f + 0.45f * (1.0f - 0.5f * u)));
            canvas.segment(bx[i0], by[i0], bx[i0 + 1], by[i0 + 1], ctx_.px(2.0f + 0.8f * hot), true);
        }

        // 2. Draw vibrating string / waveform grazing along the curved bridge
        {
            const int wN = kTelemetryWavePts;
            for (int i = 0; i + 1 < wN; ++i) {
                const float u0 = static_cast<float>(i) / static_cast<float>(wN - 1);
                const float u1 = static_cast<float>(i + 1) / static_cast<float>(wN - 1);
                const float x0 = px0 + u0 * pw;
                const float x1 = px0 + u1 * pw;
                float v0 = 0.0f, v1 = 0.0f;
                if (sounding) {
                    v0 = std::clamp(snap.bridgeWaveOut[static_cast<std::size_t>(i)] * 1.8f, -1.1f, 1.1f);
                    v1 = std::clamp(snap.bridgeWaveOut[static_cast<std::size_t>(i + 1)] * 1.8f, -1.1f, 1.1f);
                } else {
                    // Clean analytical preview wave showing grazing deflection against the bridge curve
                    const float s0 = 0.52f * std::sin(6.2831853f * 2.0f * u0);
                    const float s1 = 0.52f * std::sin(6.2831853f * 2.0f * u1);
                    const float br0 = jawariBridgeSurfaceY(press, curve, span01, 0.0f, u0);
                    const float br1 = jawariBridgeSurfaceY(press, curve, span01, 0.0f, u1);
                    v0 = std::max(s0, br0 + 0.05f * (1.0f - yield) * std::max(0.0f, br0 - s0));
                    v1 = std::max(s1, br1 + 0.05f * (1.0f - yield) * std::max(0.0f, br1 - s1));
                }
                const float y0 = std::clamp(midY - v0 * ampY, py0, py0 + ph);
                const float y1 = std::clamp(midY - v1 * ampY, py0, py0 + ph);
                const float surfY = by[static_cast<std::size_t>(u0 * static_cast<float>(kPts - 1))];
                const bool grazing = (y0 >= surfY - ctx_.px(3.5f)) && press > 0.02f;
                canvas.setColor(
                    hba::ui::colour::withAlpha(grazing ? sparkLight() : copperLight(), sounding ? 0.92f : 0.72f));
                canvas.segment(x0, y0, x1, y1, ctx_.px(grazing ? 2.1f : 1.55f), true);
            }
        }

        // Draggable (Curve, Press) contact point ring
        {
            const float hx = px0 + pw * curve;
            const float hy = py0 + ph * (1.0f - press);
            const float hr = ctx_.px(4.5f);
            canvas.setColor(hba::ui::colour::withAlpha(iceLight(), 0.25f));
            canvas.circle(hx - hr * 2.1f, hy - hr * 2.1f, hr * 4.2f);
            canvas.setColor(iceLight());
            canvas.ring(hx - hr, hy - hr, hr * 2.0f, ctx_.px(1.5f));
        }

        // Top HUD
        const float padX = ctx_.px(14.0f);
        const float topY = ctx_.px(11.0f);
        caps(canvas, ctx_, ctx_.narrow ? "JAWARI BRIDGE" : "NEURAL JAWARI BRIDGE", padX, topY, ctx_.px(11.0f), 0.50f,
             8.2f);
        char hzStr[48];
        if (ctx_.narrow)
            std::snprintf(hzStr, sizeof hzStr, "%.0f HZ", static_cast<double>(recoilHz));
        else
            std::snprintf(hzStr, sizeof hzStr, "RECOIL %.0f HZ  ·  Q %.0f%%", static_cast<double>(recoilHz),
                          static_cast<double>(recoil * 100.0f));
        caps(canvas, ctx_, hzStr, padX + ctx_.px(ctx_.narrow ? 124.0f : 164.0f), topY, ctx_.px(11.0f), 0.88f, 8.2f,
             visage::Font::kLeft, ctx_.px(ctx_.narrow ? 96.0f : 190.0f), iceLight());

        // Sub -> Bridge routing chip at top right (+ External Sidechain Feed badge when active)
        layoutSubChip();
        const float extVal = std::clamp(played[ParamId::extInput], 0.0f, 1.0f);
        if (!ctx_.narrow && extVal > 0.01f) {
            const float ew = ctx_.px(62.0f);
            const float ex = subChip_.x - ew - ctx_.px(6.0f);
            canvas.setColor(hba::ui::colour::withAlpha(sparkLight(), 0.16f));
            canvas.roundedRectangle(ex, subChip_.y, ew, subChip_.h, ctx_.px(4.0f));
            canvas.setColor(hba::ui::colour::withAlpha(sparkLight(), 0.62f));
            canvas.roundedRectangleBorder(ex, subChip_.y, ew, subChip_.h, ctx_.px(4.0f), 1.0f);
            char extLbl[24];
            std::snprintf(extLbl, sizeof extLbl, "EXT %.0f%%", static_cast<double>(extVal * 100.0f));
            caps(canvas, ctx_, extLbl, ex, subChip_.y + (subChip_.h - ctx_.px(10.0f)) * 0.5f, ctx_.px(10.0f), 0.94f,
                 7.2f, visage::Font::kCenter, ew, sparkLight());
        }
        const bool subIn = flagOf(ctx_, ParamId::subToBridge);
        canvas.setColor(subIn ? hba::ui::colour::withAlpha(copperLight(), 0.22f)
                              : (hoverSub_ ? t.inkA(0.10f) : t.inkA(0.05f)));
        canvas.roundedRectangle(subChip_.x, subChip_.y, subChip_.w, subChip_.h, ctx_.px(4.0f));
        canvas.setColor(subIn ? hba::ui::colour::withAlpha(copperLight(), 0.70f) : t.inkA(0.12f));
        canvas.roundedRectangleBorder(subChip_.x, subChip_.y, subChip_.w, subChip_.h, ctx_.px(4.0f), 1.0f);
        caps(canvas, ctx_, subIn ? "SUB -> BRIDGE" : "SUB CLEAN", subChip_.x,
             subChip_.y + (subChip_.h - ctx_.px(10.0f)) * 0.5f, ctx_.px(10.0f), subIn ? 0.96f : 0.62f, 7.4f,
             visage::Font::kCenter, subChip_.w, subIn ? copperLight() : 0u);

        // Bottom HUD
        char bot[128];
        if (ctx_.narrow) {
            std::snprintf(bot, sizeof bot, "P %.0f%%  C %.0f%%  Y %.0f%%  %.1f MS", static_cast<double>(press * 100.0f),
                          static_cast<double>(curve * 100.0f), static_cast<double>(yield * 100.0f),
                          static_cast<double>(jawariSpanMs(span01)));
        } else {
            std::snprintf(bot, sizeof bot, "PRESS %.0f%%   CURVE %.0f%%   YIELD %.0f%%   SPAN %.2f MS",
                          static_cast<double>(press * 100.0f), static_cast<double>(curve * 100.0f),
                          static_cast<double>(yield * 100.0f), static_cast<double>(jawariSpanMs(span01)));
        }
        caps(canvas, ctx_, bot, padX, h - ctx_.px(20.0f), ctx_.px(11.0f), 0.56f, 8.0f, visage::Font::kLeft,
             std::max(0.0f, std::min(ctx_.px(390.0f), w - 2.0f * padX)));

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, 1.0f);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const bool over = inSubChip(e.position.x, e.position.y);
        if (over != hoverSub_) {
            hoverSub_ = over;
            redraw();
        }
        if (over)
            ctx_.hoverTip(*this, static_cast<int>(ParamId::subToBridge),
                          "Toggle whether the Sub Anchor feeds through the Jawari curved bridge or stays clean.");
        else
            ctx_.hoverTip(*this, static_cast<int>(ParamId::jawariPress),
                          "Drag X Curve, Y Press, Shift+X Recoil. Wheel tunes Bridge Recoil Hz.");
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hoverSub_) {
            hoverSub_ = false;
            redraw();
        }
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        if (inSubChip(e.position.x, e.position.y)) {
            if (e.shouldTriggerPopup())
                hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::subToBridge), e.position);
            else if (e.isLeftButton())
                toggleSubRoute();
            return;
        }
        if (e.shouldTriggerPopup()) {
            hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::jawariPress), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        if (dragging_) {
            dragging_ = false;
            ctx_.model.endPair(shiftDrag_ ? ParamId::jawariRecoil : ParamId::jawariCurve, ParamId::jawariPress);
        }
        ctx_.openStation(Focus::bridge);
        shiftDrag_ = e.isShiftDown();
        dragging_ = true;
        const ParamId xParam = shiftDrag_ ? ParamId::jawariRecoil : ParamId::jawariCurve;
        ctx_.model.beginPair(xParam, ParamId::jawariPress);
        applyDrag(e.position);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_)
            applyDrag(e.position);
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (!dragging_)
            return;
        dragging_ = false;
        const ParamId xParam = shiftDrag_ ? ParamId::jawariRecoil : ParamId::jawariCurve;
        ctx_.model.endPair(xParam, ParamId::jawariPress);
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const float turn = hba::kit::WheelSteps::notches(e);
        if (turn == 0.0f)
            return false;
        const float cur = ctx_.model.get(ParamId::jawariHz);
        const float next =
            std::clamp(cur * std::exp2(turn * 0.08f), spec(ParamId::jawariHz).min, spec(ParamId::jawariHz).max);
        ctx_.model.beginNudge(ParamId::jawariHz);
        ctx_.model.set(ParamId::jawariHz, next);
        ctx_.model.end(ParamId::jawariHz);
        redraw();
        return true;
    }

  private:
    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    void layoutSubChip() {
        const float ch = ctx_.px(20.0f);
        const float cw = ctx_.px(96.0f);
        subChip_ = {width() - cw - ctx_.px(12.0f), ctx_.px(7.0f), cw, ch};
    }

    bool inSubChip(float x, float y) const {
        return x >= subChip_.x && x <= subChip_.x + subChip_.w && y >= subChip_.y && y <= subChip_.y + subChip_.h;
    }

    void toggleSubRoute() {
        const bool next = !flagOf(ctx_, ParamId::subToBridge);
        ctx_.model.begin(ParamId::subToBridge);
        ctx_.model.set(ParamId::subToBridge, next ? 1.0f : 0.0f);
        ctx_.model.end(ParamId::subToBridge);
        redraw();
    }

    void applyDrag(visage::Point pos) {
        const float px0 = ctx_.px(16.0f);
        const float py0 = ctx_.px(32.0f);
        const float pw = std::max(10.0f, width() - ctx_.px(32.0f));
        const float ph = std::max(10.0f, height() - ctx_.px(60.0f));
        const float ux = std::clamp((pos.x - px0) / pw, 0.0f, 1.0f);
        const float uy = std::clamp(1.0f - (pos.y - py0) / ph, 0.0f, 1.0f);
        const ParamId xParam = shiftDrag_ ? ParamId::jawariRecoil : ParamId::jawariCurve;
        ctx_.model.set(xParam, ctx_.model.throughRoutes(xParam, ux));
        ctx_.model.set(ParamId::jawariPress, ctx_.model.throughRoutes(ParamId::jawariPress, uy));
        redraw();
    }

    Context& ctx_;
    Rect subChip_{};
    std::unique_ptr<hba::kit::Hotspot> subSpot_;
    bool hoverSub_ = false;
    bool dragging_ = false;
    bool shiftDrag_ = false;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 3. LIVE SPECTRUM + BILINEAR TONE FILTER + LR4 MONO CROSSOVER CARD
// ============================================================================
class ToneSpectrumCard final : public visage::Frame, public Live {
  public:
    explicit ToneSpectrumCard(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }

    ~ToneSpectrumCard() override {
        if (dragging_) {
            dragging_ = false;
            ctx_.model.endPair(ParamId::toneCutoff, ParamId::toneRes);
        }
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::toneModel));
        k.add(ctx_.model.get(ParamId::toneCutoff));
        k.add(ctx_.model.get(ParamId::toneRes));
        k.add(ctx_.model.get(ParamId::monoBelow));
        if (snap.active) {
            k.add(snap.effectiveToneHz);
            k.add(snap.peakL + snap.peakR);
        }
        const float keyNow = k.asFloat();
        if (keyNow != drawnKey_ || snap.active) {
            drawnKey_ = keyNow;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const float w = width();
        const float h = height();
        const float r = ctx_.px(8.0f);
        const auto& t = ctx_.theme;
        const auto& snap = ctx_.model.visuals();

        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const float px0 = ctx_.px(14.0f);
        const float py0 = ctx_.px(26.0f);
        const float pw = std::max(10.0f, w - ctx_.px(28.0f));
        const float ph = std::max(10.0f, h - ctx_.px(36.0f));

        hline(canvas, px0, dbToY(0.0f, py0, ph), pw, ctx_.px(0.85f), t.inkA(0.08f));

        // 1. Live 48-bin output spectrum bars
        if (snap.active) {
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float hz0 = spectrumBinHz(static_cast<float>(b) - 0.5f);
                const float hz1 = spectrumBinHz(static_cast<float>(b) + 0.5f);
                const float x0 = px0 + freqToUnit(hz0) * pw;
                const float x1 = px0 + freqToUnit(hz1) * pw;
                const float mag = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                if (mag <= 0.01f)
                    continue;
                const float bh = mag * ph * 0.92f;
                canvas.setColor(hba::ui::colour::withAlpha(iceLight(), 0.14f + 0.24f * mag));
                canvas.rectangle(x0, py0 + ph - bh, std::max(1.0f, x1 - x0 - 0.8f), bh);
            }
        }

        // 2. LR4 Mono Below vertical boundary
        const Params played = ctx_.model.playedTone();
        const float monoHz = std::clamp(played[ParamId::monoBelow], 20.0f, 300.0f);
        const float mx = px0 + freqToUnit(monoHz) * pw;
        canvas.setColor(hba::ui::colour::withAlpha(iceLight(), 0.07f));
        canvas.rectangle(px0, py0, std::max(0.0f, mx - px0), ph);
        vline(canvas, mx, py0, ph, ctx_.px(1.1f), hba::ui::colour::withAlpha(iceLight(), 0.55f));

        // 3. Exact bilinear Tone Filter response curve
        constexpr int kCurvePts = 96;
        float prevX = 0.0f, prevY = 0.0f;
        for (int i = 0; i < kCurvePts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCurvePts - 1);
            const float hz = unitToFreq(u);
            const float db = static_cast<float>(ctx_.model.probeToneDb(played, static_cast<double>(hz)));
            const float cx = px0 + u * pw;
            const float cy = dbToY(db, py0, ph);
            if (i > 0) {
                canvas.setColor(hba::ui::colour::withAlpha(copperLight(), 0.88f));
                canvas.segment(prevX, prevY, cx, cy, ctx_.px(1.75f), true);
            }
            prevX = cx;
            prevY = cy;
        }

        // Tone cutoff handle dot
        const float cutX = px0 + freqToUnit(played[ParamId::toneCutoff]) * pw;
        const float cutY = py0 + ph * (1.0f - std::clamp(played[ParamId::toneRes], 0.0f, 1.0f));
        const float hr = ctx_.px(4.0f);
        canvas.setColor(copperLight());
        canvas.ring(cutX - hr, cutY - hr, hr * 2.0f, ctx_.px(1.4f));

        // Header (+ live stereo correlation readout on wide stage when sounding)
        const auto mName = upper(choices::toneModel[static_cast<std::size_t>(played.choice(ParamId::toneModel))]);
        char hdr[96];
        std::snprintf(hdr, sizeof hdr, "TONE %s  ·  %s  ·  MONO < %.0f HZ", mName.c_str(),
                      ctx_.model.format(ParamId::toneCutoff, played[ParamId::toneCutoff]).c_str(),
                      static_cast<double>(monoHz));
        caps(canvas, ctx_, hdr, ctx_.px(14.0f), ctx_.px(9.0f), ctx_.px(11.0f), 0.62f, 8.0f, visage::Font::kLeft,
             ctx_.narrow ? pw : std::max(0.0f, pw - ctx_.px(92.0f)));
        if (snap.active && !ctx_.narrow) {
            char corr[32];
            std::snprintf(corr, sizeof corr, "CORR %+.2f", static_cast<double>(snap.stereoCorr));
            const unsigned corrCol = snap.stereoCorr < 0.0f ? sparkLight() : iceLight();
            caps(canvas, ctx_, corr, px0 + pw - ctx_.px(86.0f), ctx_.px(9.0f), ctx_.px(11.0f), 0.72f, 7.8f,
                 visage::Font::kRight, ctx_.px(86.0f), corrCol);
        }

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, 1.0f);
    }

    void mouseMove(const visage::MouseEvent&) override {
        ctx_.hoverTip(*this, static_cast<int>(ParamId::toneCutoff),
                      "Drag X Tone Filter Cutoff, Y Resonance over live output spectrum.");
    }

    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }

    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        if (e.shouldTriggerPopup()) {
            hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::toneCutoff), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        if (dragging_) {
            dragging_ = false;
            ctx_.model.endPair(ParamId::toneCutoff, ParamId::toneRes);
        }
        ctx_.openStation(Focus::tone);
        dragging_ = true;
        ctx_.model.beginPair(ParamId::toneCutoff, ParamId::toneRes);
        applyDrag(e.position);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_)
            applyDrag(e.position);
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (!dragging_)
            return;
        dragging_ = false;
        ctx_.model.endPair(ParamId::toneCutoff, ParamId::toneRes);
    }

  private:
    void applyDrag(visage::Point pos) {
        const float px0 = ctx_.px(14.0f);
        const float py0 = ctx_.px(26.0f);
        const float pw = std::max(10.0f, width() - ctx_.px(28.0f));
        const float ph = std::max(10.0f, height() - ctx_.px(36.0f));
        const float ux = std::clamp((pos.x - px0) / pw, 0.0f, 1.0f);
        const float uy = std::clamp(1.0f - (pos.y - py0) / ph, 0.0f, 1.0f);
        ctx_.model.set(ParamId::toneCutoff, ctx_.model.throughRoutes(ParamId::toneCutoff, unitToFreq(ux)));
        ctx_.model.set(ParamId::toneRes, ctx_.model.throughRoutes(ParamId::toneRes, uy));
        redraw();
    }

    Context& ctx_;
    bool dragging_ = false;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 4. STATION TABS STRIP
// ============================================================================
class StationStrip final : public visage::Frame, public Live {
  public:
    explicit StationStrip(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr const char* kNames[kStationCount] = {"Orbit", "Bridge", "Tone", "Envelopes & Voicing",
                                                              "Space"};
        for (int i = 0; i < kStationCount; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_, [this, i]() { return std::string(kNames[i]) + ", " + summaryFor(i); },
                [this, i]() {
                    ctx_.openStation(static_cast<Focus>(i));
                    redraw();
                });
            spot->setRow(&tabRow_);
            tabRow_.push_back(spot.get());
            addChild(spot.get());
            tabSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
    }

    ~StationStrip() override {
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        layoutTabs();
        for (int i = 0; i < kStationCount; ++i) {
            const auto& tab = tabs_[static_cast<std::size_t>(i)];
            if (tabSpots_[static_cast<std::size_t>(i)])
                tabSpots_[static_cast<std::size_t>(i)]->setBounds(tab.x, 0.0f, tab.w, height());
        }
    }

    void tick() override {
        Key k;
        k.add(static_cast<float>(ctx_.focus));
        k.add(ctx_.model.get(ParamId::oscSpecies));
        k.add(ctx_.model.get(ParamId::jawariPress));
        k.add(ctx_.model.get(ParamId::toneModel));
        k.add(ctx_.model.get(ParamId::voiceMode));
        k.add(ctx_.model.get(ParamId::echoMix));
        k.add(static_cast<float>(hovered_));
        const float keyNow = k.asFloat();
        if (keyNow != drawnKey_) {
            drawnKey_ = keyNow;
            for (auto& spot : tabSpots_)
                if (spot)
                    spot->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        layoutTabs();
        const float h = height();
        const auto& t = ctx_.theme;
        const float r = ctx_.px(6.0f);
        const unsigned accent = copperLight();

        for (int i = 0; i < kStationCount; ++i) {
            const auto& tab = tabs_[static_cast<std::size_t>(i)];
            const bool active = ctx_.focus == static_cast<Focus>(i);
            const bool hov = hovered_ == i;

            canvas.setColor(active ? hba::ui::colour::withAlpha(accent, 0.14f) : (hov ? t.inkA(0.06f) : t.inkA(0.03f)));
            canvas.roundedRectangle(tab.x, 0.0f, tab.w, h, r);
            canvas.setColor(active ? hba::ui::colour::withAlpha(accent, 0.50f) : t.inkA(hov ? 0.16f : 0.08f));
            canvas.roundedRectangleBorder(tab.x, 0.0f, tab.w, h, r, 1.0f);

            const float pad = ctx_.px(8.0f);
            caps(canvas, ctx_, tab.title, tab.x + pad, ctx_.px(6.0f), ctx_.px(10.0f), active ? 0.96f : 0.66f, 8.2f,
                 visage::Font::kLeft, tab.w - 2.0f * pad, active ? accent : 0u);
            const std::string sub = summaryFor(i);
            caps(canvas, ctx_, sub.c_str(), tab.x + pad, h - ctx_.px(16.0f), ctx_.px(10.0f), active ? 0.78f : 0.42f,
                 7.4f, visage::Font::kLeft, tab.w - 2.0f * pad);

            if (active) {
                canvas.setColor(accent);
                canvas.rectangle(tab.x + ctx_.px(6.0f), h - ctx_.px(2.5f), tab.w - ctx_.px(12.0f), ctx_.px(2.0f));
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hovered_ = tabAt(e.position.x);
        if (hovered_ >= 0)
            ctx_.hoverTip(*this, -1,
                          "Click to open the " + std::string(tabs_[static_cast<std::size_t>(hovered_)].title) +
                              " deck page.");
    }

    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = -1;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        const int idx = tabAt(e.position.x);
        if (idx >= 0 && idx < kStationCount) {
            ctx_.openStation(static_cast<Focus>(idx));
            redraw();
        }
    }

  private:
    struct Tab {
        float x = 0.0f, w = 0.0f;
        const char* title = "";
    };

    void layoutTabs() {
        const float w = width();
        const float gap = ctx_.px(6.0f);
        const float tabW = (w - static_cast<float>(kStationCount - 1) * gap) / static_cast<float>(kStationCount);
        static constexpr const char* kTitles[kStationCount] = {"ORBIT", "BRIDGE", "TONE", "ENV", "SPACE"};
        float x = 0.0f;
        for (int i = 0; i < kStationCount; ++i) {
            tabs_[static_cast<std::size_t>(i)] = {x, tabW, kTitles[i]};
            x += tabW + gap;
        }
    }

    int tabAt(float px) {
        layoutTabs();
        for (int i = 0; i < kStationCount; ++i)
            if (px >= tabs_[static_cast<std::size_t>(i)].x &&
                px <= tabs_[static_cast<std::size_t>(i)].x + tabs_[static_cast<std::size_t>(i)].w)
                return i;
        return -1;
    }

    std::string summaryFor(int i) const {
        if (i == 0) {
            const auto sp = static_cast<std::size_t>(choiceOf(ctx_, ParamId::oscSpecies));
            if (ctx_.narrow) {
                static constexpr std::array<const char*, kSpeciesCount> kShort{
                    "Fracture", "Siren", "Torus", "Fold", "Brass", "Reed", "Sync", "Turbine",
                };
                return kShort[std::min(sp, kShort.size() - 1u)];
            }
            return std::string(choices::species[sp]);
        }
        if (i == 1) {
            char buf[32];
            std::snprintf(buf, sizeof buf, ctx_.narrow ? "%.0f%%" : "Press %.0f%%",
                          static_cast<double>(ctx_.model.get(ParamId::jawariPress) * 100.0f));
            return buf;
        }
        if (i == 2)
            return std::string(choices::toneModel[static_cast<std::size_t>(choiceOf(ctx_, ParamId::toneModel))]);
        if (i == 3)
            return std::string(choices::voiceMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::voiceMode))]);
        return ctx_.model.format(ParamId::echoMix, ctx_.model.get(ParamId::echoMix));
    }

    Context& ctx_;
    std::array<Tab, kStationCount> tabs_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, kStationCount> tabSpots_{};
    std::vector<hba::kit::Hotspot*> tabRow_{};
    int hovered_ = -1;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// STAGE CONTAINER PANEL
// ============================================================================
class StagePanel final : public Panel, public hba::kit::NarrowStage {
  public:
    explicit StagePanel(Context& ctx)
        : Panel(ctx), orbit_(add<LimitCyclePhaseCanvas>(ctx)), bridge_(add<JawariBridgeCanvas>(ctx)),
          tone_(add<ToneSpectrumCard>(ctx)), strip_(add<StationStrip>(ctx)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::brgEnv), static_cast<int>(ModSource::modEnv),
                                    static_cast<int>(ModSource::vel), static_cast<int>(ModSource::key),
                                    static_cast<int>(ModSource::wheel), static_cast<int>(ModSource::pressure),
                                    static_cast<int>(ModSource::slide), hba::kit::kNoSource})) {}

    void resized() override {
        if (context_.narrow || width() <= 0.0f || height() <= 0.0f)
            return;
        for (visage::Frame* frame : frames())
            show(*frame, true);
        const float cut = std::max(0.0f, 411.0f - height() / context_.scale);
        const float k = std::max(0.0f, (342.0f - cut) / 342.0f);
        orbit_.setBounds(px(24.0f), px(12.0f), px(608.0f), px(342.0f * k));
        bridge_.setBounds(px(648.0f), px(12.0f), px(608.0f), px(214.0f * k));
        tone_.setBounds(px(648.0f), px(12.0f + 224.0f * k), px(608.0f), px(118.0f * k));
        strip_.setBounds(px(24.0f), px(362.0f - cut), px(608.0f), px(40.0f));
        const float sw = context_.touch ? std::min(px(1256.0f - 648.0f), sources_.touchWidth())
                                        : std::min(px(608.0f), sources_.contentWidth());
        sources_.setBounds(px(1256.0f) - sw, px(370.0f - cut), sw, px(26.0f));
    }

    float stationsHeight() const override { return tabsHeight() + 2.0f * px(kTabsMargin); }

    std::optional<hba::kit::NarrowPicture> narrowPicture(float width) const override {
        const hba::kit::Span height{px(110.0f), 0.62f * width};
        switch (context_.focus) {
        case Focus::orbit:
            return hba::kit::NarrowPicture{"Orbit", height};
        case Focus::bridge:
            return hba::kit::NarrowPicture{"Bridge", height};
        case Focus::tone:
            return hba::kit::NarrowPicture{"Tone", height};
        default:
            return std::nullopt;
        }
    }

    float sourcesHeight(float width) override { return sources_.narrowHeight(width); }

    void placeNarrow(visage::Bounds stations, std::optional<visage::Bounds> picture,
                     std::optional<visage::Bounds> sources) override {
        const auto place = [](visage::Frame& frame, const visage::Bounds& at) {
            frame.setBounds(at.x(), at.y(), at.width(), at.height());
        };
        place(strip_,
              {stations.x() + px(16.0f), stations.y() + px(kTabsMargin), stations.width() - px(32.0f), tabsHeight()});
        visage::Frame* card = !picture                          ? nullptr
                              : context_.focus == Focus::orbit  ? static_cast<visage::Frame*>(&orbit_)
                              : context_.focus == Focus::bridge ? static_cast<visage::Frame*>(&bridge_)
                                                                : static_cast<visage::Frame*>(&tone_);
        if (picture && card != nullptr) {
            const float clear = std::max(0.0f, 0.5f * hba::ui::TouchRouter::kSquare - px(13.0f));
            place(*card, {picture->x(), picture->y() + clear, picture->width(), picture->height() - clear});
        }
        if (sources)
            place(sources_, *sources);
        for (visage::Frame* frame : frames())
            show(*frame, frame == &strip_ || frame == card || (frame == &sources_ && sources));
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    static constexpr float kTabsMargin = 4.0f;
    float tabsHeight() const { return std::max(px(40.0f), hba::ui::TouchRouter::kSquare); }
    std::array<visage::Frame*, 5> frames() { return {&orbit_, &bridge_, &tone_, &strip_, &sources_}; }
    static void show(visage::Frame& frame, bool shown) {
        if (frame.isVisible() != shown)
            frame.setVisible(shown);
    }

    LimitCyclePhaseCanvas& orbit_;
    JawariBridgeCanvas& bridge_;
    ToneSpectrumCard& tone_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace aps::ui
