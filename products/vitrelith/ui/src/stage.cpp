// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Vitrelith Hero Stage (1280x411):
//   Left (x=24..594, y=12..358): Interactive 3D Vitrelith Waveguide & Chladni Nodal Plate Resonance Chamber
//     (drag X Strike Pos, Y Force, Shift+X Dispersion, wheel Waveguide Model; inline PLAY/HOLD/REC/WAV + MORPH rail).
//   Right Top (x=610..1256, y=12..218): Live 3-Band Formant Skirt & Post-Filter Spectrum Chamber
//     (48-bin live spectrum, analytical Formant/Filter/Composite curves, draggable F & P orbs,
//     Series/Parallel/Coupled/Split).
//   Right Bottom Left (x=610..926, y=228..358): 16-Mode Eigenmode Material Card (drag Morph x Inharmonicity, wheel
//   Material). Right Bottom Right (x=940..1256, y=228..358): Spatial Acoustic Chamber Stereo Bloom Vectorscope &
//   12-Voice Lattice. Bottom Strip (y=366..404): 6 station tabs on left + canonical hba::kit::SourceStrip on right.
#include "panels.h"

#include "vt/formant_law.h"
#include "vt/resonator_law.h"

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

namespace vt::ui {

namespace {

using TouchChip = hba::kit::TouchAudition::Chip;

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

float freqToUnit(float hz) {
    const float lo = std::log2(20.0f);
    const float hi = std::log2(20000.0f);
    return std::clamp((std::log2(std::clamp(hz, 20.0f, 20000.0f)) - lo) / (hi - lo), 0.0f, 1.0f);
}

float unitToFreq(float u) { return 20.0f * std::pow(20000.0f / 20.0f, std::clamp(u, 0.0f, 1.0f)); }

// Shared Alt-drag modulation depth helper matching hba::kit::Tape for stage interactive controls.
struct StageDepthDrag {
    int slot = -1;
    int param = -1;
    float startY = 0.0f;
    float startAmt = 0.0f;
    bool fresh = false;

    bool active() const noexcept { return slot >= 0; }

    bool begin(Context& ctx, ParamId pid, float py) {
        if (ctx.selectedSource == hba::kit::kNoSource)
            return false;
        const int id = static_cast<int>(pid);
        if (ctx.model.reach(id) <= 0.0f)
            return false;
        slot = ctx.model.findRoute(ctx.selectedSource, id);
        fresh = (slot < 0);
        if (fresh) {
            for (int i = 0; i < ctx.model.routeSlots(); ++i) {
                if (ctx.model.route(i).source == hba::kit::kNoSource) {
                    slot = i;
                    break;
                }
            }
        }
        if (slot < 0)
            return false;
        param = id;
        startY = py;
        ctx.model.beginMatrixEdit();
        if (fresh)
            ctx.model.setRoute(slot, hba::kit::Route{ctx.selectedSource, id, 0.0f});
        startAmt = ctx.model.route(slot).amount;
        return true;
    }

    void drag(Context& ctx, float py, bool fine) {
        if (slot < 0)
            return;
        auto rt = ctx.model.route(slot);
        const float sens = fine ? 0.0018f : 0.0065f;
        rt.amount = std::clamp(startAmt + (startY - py) * sens, -1.0f, 1.0f);
        ctx.model.setRoute(slot, rt);
    }

    void end(Context& ctx, bool cancelled) {
        if (slot < 0)
            return;
        if (cancelled) {
            if (fresh)
                ctx.model.setRoute(slot, hba::kit::Route{});
            else {
                auto rt = ctx.model.route(slot);
                rt.amount = startAmt;
                ctx.model.setRoute(slot, rt);
            }
        } else if (std::abs(ctx.model.route(slot).amount) < 0.005f) {
            ctx.model.setRoute(slot, hba::kit::Route{});
        }
        ctx.model.endMatrixEdit();
        slot = -1;
        param = -1;
    }
};

// Where a card draws its picture, and where a press may start a drag in it: a drag's value stops at the plot's edges,
// so one begun on the card's title would throw it there.
struct Plot {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;

    // reach: how far a handle at the plot's edge is drawn past it.
    bool takes(visage::Point at, float reach = 0.0f) const {
        return at.x >= x - reach && at.x <= x + w + reach && at.y >= y - reach && at.y <= y + h + reach;
    }
};

float dbToY(float db, float gy, float gh) {
    const float u = std::clamp((db - (-24.0f)) / (18.0f - (-24.0f)), 0.0f, 1.0f);
    return gy + (1.0f - u) * gh;
}

// ============================================================================
// 1. 3D VITRELITH WAVEGUIDE & CHLADNI NODAL PLATE HERO CHAMBER
// ============================================================================
class ResonanceChamberCanvas final : public visage::Frame, public Live {
  public:
    explicit ResonanceChamberCanvas(Context& ctx)
        : ctx_(ctx), touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = 6, .chord = 1},
                            [this](bool on, int chord) { ctx_.model.setTouchPlay(on, 48, chord); }) {
        ctx_.live.push_back(this);
        for (int ci = 0; ci < 4; ++ci) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, ci]() -> std::string {
                    static constexpr const char* kChords[6] = {"Note", "Min 7", "Min 9", "Sus 2", "Fifth", "Triad"};
                    if (ci == 0)
                        return std::string("Touch Play, ") + (touch_.enabled() ? "on, " : "off, ") +
                               kChords[touch_.chord()];
                    if (ci == 1)
                        return touch_.held() ? "Hold audition chord, on" : "Hold audition chord, off";
                    if (ci == 2)
                        return recArmed_ ? "Record Free EG gesture, armed" : "Record Free EG gesture, off";
                    return ctx_.model.bounceState() == BounceState::failed ? "WAV failed. Retry bounce"
                                                                           : "Bounce and drag WAV stem";
                },
                [this, ci]() { activateChip(ci); });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(ci)] = std::move(spot);
        }
        ctx_.modTargets.push_back(
            {this, static_cast<int>(ParamId::morph), [this](float, float y) { return isInMorphRail(y); }});
        ctx_.modTargets.push_back({this, static_cast<int>(ParamId::excPos),
                                   [this](float, float y) { return !isInMorphRail(y) && y > ctx_.px(kTopH); }});
    }

    ~ResonanceChamberCanvas() override {
        endActiveDrag(true);
        ctx_.eraseModTargets(this);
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
        k.add(ctx_.model.get(ParamId::wgModel));
        k.add(ctx_.model.get(ParamId::excModel));
        k.add(ctx_.model.get(ParamId::excPos));
        k.add(ctx_.model.get(ParamId::excForce));
        k.add(ctx_.model.get(ParamId::wgDispersion));
        k.add(ctx_.model.get(ParamId::wgNonlin));
        k.add(ctx_.model.get(ParamId::bodyMaterial));
        k.add(ctx_.model.get(ParamId::bodyMorph));
        k.add(ctx_.model.get(ParamId::bodyInharm));
        k.add(ctx_.model.get(ParamId::morph));
        k.add(ctx_.model.get(ParamId::freeEgMode));
        k.add(ctx_.model.get(ParamId::touchPlay));
        k.add(static_cast<float>(ctx_.model.bounceState()));
        k.add(static_cast<float>(hoverChip_));
        k.add(touch_.held() ? 1.0f : 0.0f);
        k.add(recArmed_ ? 1.0f : 0.0f);
        k.add(static_cast<float>(touch_.chord()));
        if (snap.active) {
            k.add(snap.effectivePos);
            k.add(snap.effectiveForce);
            k.add(snap.effectiveDispersion);
            k.add(snap.wgEnergy);
            k.add(snap.bodyEnergy);
            k.add(snap.peakL + snap.peakR);
            animPhase_ += 0.055f;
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

        // Recessed Studio Obsidian Acoustic Chamber
        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const float topHud = ctx_.px(kTopH);
        const float morphH = ctx_.px(kRailH);
        const auto [plotX, plotY, plotW, plotH] = plot();

        const Params played = ctx_.model.playedParams();
        const Params& rest = ctx_.model.restParams();
        const auto wgModel = static_cast<WaveguideModel>(choiceOf(ctx_, ParamId::wgModel));
        const auto excModel = static_cast<ExciterModel>(choiceOf(ctx_, ParamId::excModel));
        const auto bodyMat = static_cast<BodyMaterial>(choiceOf(ctx_, ParamId::bodyMaterial));

        const float mSweep =
            std::clamp(played[ParamId::morph], 0.0f, 1.0f) * std::clamp(played[ParamId::morphDepth], 0.0f, 1.0f);
        const float pos =
            std::clamp(sounding ? snap.effectivePos : (played[ParamId::excPos] + 0.18f * mSweep), 0.05f, 0.95f);
        const float force =
            std::clamp(sounding ? snap.effectiveForce : (played[ParamId::excForce] + 0.14f * mSweep), 0.0f, 1.0f);
        const float disp = std::clamp(
            sounding ? snap.effectiveDispersion : (played[ParamId::wgDispersion] + 0.28f * mSweep), 0.0f, 1.0f);
        const float nonlin = std::clamp(played[ParamId::wgNonlin] + 0.18f * mSweep, 0.0f, 1.0f);
        const float bodyMorph =
            std::clamp(sounding ? snap.effectiveBodyMorph : (played[ParamId::bodyMorph] + 0.55f * mSweep), 0.0f, 1.0f);
        const float morphVal = std::clamp(played[ParamId::morph], 0.0f, 1.0f);

        const float wgEnergy = sounding ? std::clamp(snap.wgEnergy * 1.1f + snap.peakL * 0.35f, 0.0f, 1.0f) : 0.0f;
        const float bodyEnergy = sounding ? std::clamp(snap.bodyEnergy * 1.25f, 0.0f, 1.0f) : 0.0f;

        // ------------------------------------------------------------------
        // 1. 3D ISOMETRIC CHLADNI NODAL PLATE FLOOR
        // ------------------------------------------------------------------
        const float plateTopY = plotY + plotH * 0.44f;
        const float plateBotY = plotY + plotH * 0.95f;
        const float backL = plotX + plotW * 0.14f;
        const float backR = plotX + plotW * 0.86f;
        const float frontL = plotX + plotW * 0.03f;
        const float frontR = plotX + plotW * 0.97f;

        auto platePt = [&](float u, float v, float& ox, float& oy) {
            const float x0 = lerp(backL, frontL, v);
            const float x1 = lerp(backR, frontR, v);
            ox = lerp(x0, x1, u);
            oy = lerp(plateTopY, plateBotY, v);
        };

        // Dark tinted resonant plate quad + crisp beveled border
        canvas.setColor(0xff0e1018u);
        canvas.triangle(backL, plateTopY, backR, plateTopY, frontL, plateBotY);
        canvas.triangle(backR, plateTopY, frontR, plateBotY, frontL, plateBotY);

        // Glowing Chladni radial aura centered under active strike position
        {
            float ax = 0.0f, ay = 0.0f;
            platePt(pos, 0.52f, ax, ay);
            for (int ring = 0; ring < 3; ++ring) {
                const float rr = ctx_.px(34.0f + 28.0f * static_cast<float>(ring));
                const float alpha =
                    (0.050f - 0.013f * static_cast<float>(ring)) * (1.0f + 1.1f * (wgEnergy + bodyEnergy));
                canvas.setColor(hba::ui::colour::withAlpha(ring == 1 ? tealLight() : ceriseLight(), alpha));
                canvas.circle(ax - rr, ay - rr * 0.65f, 2.0f * rr);
            }
        }

        // Subtle perspective Chladni plate surface mesh lines
        canvas.setColor(hba::ui::colour::withAlpha(tealLight(), 0.07f));
        for (int g = 1; g < 6; ++g) {
            const float u = static_cast<float>(g) / 6.0f;
            float bx = 0.0f, by = 0.0f, fx = 0.0f, fy = 0.0f;
            platePt(u, 0.0f, bx, by);
            platePt(u, 1.0f, fx, fy);
            canvas.segment(bx, by, fx, fy, ctx_.px(0.75f), false);
        }
        for (int g = 1; g < 4; ++g) {
            const float v = static_cast<float>(g) / 4.0f;
            float lx = 0.0f, ly = 0.0f, rx = 0.0f, ry = 0.0f;
            platePt(0.0f, v, lx, ly);
            platePt(1.0f, v, rx, ry);
            canvas.segment(lx, ly, rx, ry, ctx_.px(0.75f), false);
        }

        // Animated 2D Chladni nodal contour field across 24x12 isometric mesh with connected glowing nodal ridges!
        constexpr int kCols = 24;
        constexpr int kRows = 12;
        const float phase = animPhase_ + morphVal * 1.4f;
        std::array<std::array<float, kCols>, kRows> field{};
        for (int gy = 0; gy < kRows; ++gy) {
            const float v = (static_cast<float>(gy) + 0.5f) / static_cast<float>(kRows);
            for (int gx = 0; gx < kCols; ++gx) {
                const float u = (static_cast<float>(gx) + 0.5f) / static_cast<float>(kCols);
                field[static_cast<std::size_t>(gy)][static_cast<std::size_t>(gx)] =
                    chladniField(u * 2.0f - 1.0f, v * 2.0f - 1.0f, bodyMat, bodyMorph, phase);
            }
        }
        for (int gy = 0; gy < kRows; ++gy) {
            const float v = (static_cast<float>(gy) + 0.5f) / static_cast<float>(kRows);
            for (int gx = 0; gx < kCols; ++gx) {
                const float u = (static_cast<float>(gx) + 0.5f) / static_cast<float>(kCols);
                const float val = field[static_cast<std::size_t>(gy)][static_cast<std::size_t>(gx)];
                const float absV = std::abs(val);
                const float nodal = std::clamp(1.0f - absV * 3.8f, 0.0f, 1.0f);
                const float anti = std::clamp((absV - 0.30f) * 1.7f, 0.0f, 1.0f);
                float px = 0.0f, py = 0.0f;
                platePt(u, v, px, py);

                // Connect zero-crossing nodal contours smoothly between neighbors
                if (gx + 1 < kCols) {
                    const float vr = field[static_cast<std::size_t>(gy)][static_cast<std::size_t>(gx + 1)];
                    if ((val <= 0.0f && vr >= 0.0f) || (val >= 0.0f && vr <= 0.0f)) {
                        float rx = 0.0f, ry = 0.0f;
                        platePt((static_cast<float>(gx) + 1.5f) / static_cast<float>(kCols), v, rx, ry);
                        canvas.setColor(hba::ui::colour::withAlpha(tealLight(), 0.24f + 0.28f * bodyEnergy));
                        canvas.segment(px, py, rx, ry, ctx_.px(1.25f), true);
                    }
                }
                if (gy + 1 < kRows) {
                    const float vb = field[static_cast<std::size_t>(gy + 1)][static_cast<std::size_t>(gx)];
                    if ((val <= 0.0f && vb >= 0.0f) || (val >= 0.0f && vb <= 0.0f)) {
                        float bx = 0.0f, by = 0.0f;
                        platePt(u, (static_cast<float>(gy) + 1.5f) / static_cast<float>(kRows), bx, by);
                        canvas.setColor(hba::ui::colour::withAlpha(tealLight(), 0.22f + 0.26f * bodyEnergy));
                        canvas.segment(px, py, bx, by, ctx_.px(1.25f), true);
                    }
                }

                if (nodal > 0.22f) {
                    const float dotR = ctx_.px((1.25f + 1.55f * nodal) * (0.78f + 0.28f * v));
                    const float a = (0.18f + 0.40f * nodal) * (0.75f + 0.65f * bodyEnergy);
                    canvas.setColor(hba::ui::colour::withAlpha(tealLight(), a));
                    canvas.circle(px - dotR, py - dotR * 0.72f, 2.0f * dotR);
                } else if (anti > 0.15f && (wgEnergy > 0.02f || bodyEnergy > 0.02f)) {
                    const float dotR = ctx_.px(1.3f + 1.3f * anti);
                    const float a = 0.16f * anti * (0.45f + 0.90f * bodyEnergy);
                    canvas.setColor(hba::ui::colour::withAlpha(ceriseLight(), a));
                    canvas.circle(px - dotR, py - dotR * 0.72f, 2.0f * dotR);
                }
            }
        }

        // Plate perimeter frame lines
        canvas.setColor(hba::ui::colour::withAlpha(tealLight(), 0.26f));
        canvas.segment(backL, plateTopY, backR, plateTopY, ctx_.px(1.0f), true);
        canvas.segment(frontL, plateBotY, frontR, plateBotY, ctx_.px(1.1f), true);
        canvas.setColor(hba::ui::colour::withAlpha(ceriseLight(), 0.24f));
        canvas.segment(backL, plateTopY, frontL, plateBotY, ctx_.px(1.0f), true);
        canvas.segment(backR, plateTopY, frontR, plateBotY, ctx_.px(1.0f), true);

        // ------------------------------------------------------------------
        // 2. 16 LIVE MODAL ENERGY FILAMENTS ALONG BACK HORIZON OF CHLADNI PLATE
        // ------------------------------------------------------------------
        const float maxFilH = plotH * 0.26f;
        for (int k = 0; k < kModalCount; ++k) {
            const float u = (static_cast<float>(k) + 0.5f) / static_cast<float>(kModalCount);
            const float bx = lerp(backL + ctx_.px(8.0f), backR - ctx_.px(8.0f), u);
            // Perceptual power curve compresses mode-0 dominance so all 16 modal overtones glow musically!
            const float rawE = sounding ? snap.modalEnergies[static_cast<std::size_t>(k)] : 0.0f;
            const float mEnergy =
                sounding ? std::clamp(std::pow(std::clamp(rawE * (1.4f + 2.8f * u), 0.0f, 1.0f), 0.52f), 0.10f, 0.96f)
                         : (0.18f + 0.28f * std::pow(1.0f - u, 1.15f));
            const float filH = std::max(ctx_.px(4.0f), maxFilH * mEnergy);
            const unsigned col = modalFilamentArgb(u, mEnergy);
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.18f + 0.16f * mEnergy));
            canvas.roundedRectangle(bx - ctx_.px(3.4f), plateTopY - filH, ctx_.px(6.8f), filH, ctx_.px(2.5f));
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.50f + 0.48f * mEnergy));
            canvas.roundedRectangle(bx - ctx_.px(1.2f), plateTopY - filH, ctx_.px(2.4f), filH, ctx_.px(1.2f));
        }

        // ------------------------------------------------------------------
        // 3. SUSPENDED 3D VITRELITH WAVEGUIDE STRINGS & ANCHOR PILLARS
        // ------------------------------------------------------------------
        const float anchorL = plotX + plotW * 0.06f;
        const float anchorR = plotX + plotW * 0.94f;
        const float anchorY = plotY + plotH * 0.24f;
        const float sagDepth = plotH * (0.16f + 0.10f * force);

        // Twin machined suspension anchor posts
        canvas.setColor(t.inkA(0.18f));
        canvas.segment(anchorL, anchorY - ctx_.px(12.0f), anchorL, plateBotY - ctx_.px(10.0f), ctx_.px(1.4f), true);
        canvas.segment(anchorR, anchorY - ctx_.px(12.0f), anchorR, plateBotY - ctx_.px(10.0f), ctx_.px(1.4f), true);

        // Subtle harmonic node ticks along baseline (1/2, 1/3, 1/4, 2/3, 3/4)
        for (float nf : {0.25f, 0.333f, 0.5f, 0.667f, 0.75f}) {
            const float nx = lerp(anchorL, anchorR, nf);
            canvas.setColor(t.inkA(0.14f));
            canvas.segment(nx, anchorY - ctx_.px(4.0f), nx, anchorY + ctx_.px(4.0f), ctx_.px(0.9f), false);
        }

        // Compute resting string sag + live standing-wave displacement
        const float kCat = 1.65f;
        const float catDenom = std::cosh(kCat) - 1.0f;
        auto restingY = [&](float u01) {
            const float s = u01 * 2.0f - 1.0f;
            return anchorY + sagDepth * (1.0f - (std::cosh(kCat * s) - 1.0f) / catDenom);
        };

        std::array<float, kTelemetryStringPts> sx{};
        std::array<float, kTelemetryStringPts> sy{};
        std::array<float, kTelemetryStringPts> syGhostA{};
        std::array<float, kTelemetryStringPts> syGhostB{};

        const float waveAmp = plotH * (0.15f + 0.14f * force) * (sounding ? (0.45f + 0.85f * wgEnergy) : 0.38f);
        for (int i = 0; i < kTelemetryStringPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kTelemetryStringPts - 1);
            const float envWin = std::sin(3.14159265f * u);
            const float baseY = restingY(u);
            float dispSample = 0.0f;
            if (sounding) {
                dispSample = snap.stringWave[static_cast<std::size_t>(i)];
            } else {
                // Resting static standing-wave preview shaped by Exciter Position & Dispersion!
                const float pHarm = 1.0f + 2.0f * (1.0f - std::abs(pos - 0.5f) * 2.0f);
                dispSample = 0.58f * std::sin(3.14159265f * pHarm * u) * envWin +
                             0.28f * disp * std::sin(3.14159265f * (5.0f + 3.0f * disp) * u) * envWin;
            }
            // Dispersion harmonic overtone ghosting
            const float overtone =
                (0.32f + 0.55f * disp) * std::sin(3.14159265f * (3.0f + 4.0f * disp) * u + animPhase_ * 1.4f) * envWin;
            const float nlWarp = nonlin * 0.22f * std::sin(3.14159265f * 6.0f * u - animPhase_ * 1.8f) * envWin;

            sx[static_cast<std::size_t>(i)] = lerp(anchorL, anchorR, u);
            sy[static_cast<std::size_t>(i)] = baseY - dispSample * waveAmp;
            syGhostA[static_cast<std::size_t>(i)] = baseY - (dispSample * 0.65f + overtone * 0.55f) * waveAmp;
            syGhostB[static_cast<std::size_t>(i)] = baseY - (dispSample * 0.55f - overtone * 0.45f + nlWarp) * waveAmp;
        }

        auto drawStrand = [&](const std::array<float, kTelemetryStringPts>& ys, unsigned col, float thick) {
            canvas.setColor(col);
            for (int i = 0; i + 1 < kTelemetryStringPts; ++i) {
                canvas.segment(sx[static_cast<std::size_t>(i)], ys[static_cast<std::size_t>(i)],
                               sx[static_cast<std::size_t>(i + 1)], ys[static_cast<std::size_t>(i + 1)], ctx_.px(thick),
                               true);
            }
        };

        // Ghost dispersive & nonlinear strands (Ice-Teal & Amber)
        drawStrand(syGhostA, hba::ui::colour::withAlpha(tealLight(), 0.30f + 0.35f * disp), 1.35f);
        drawStrand(syGhostB, hba::ui::colour::withAlpha(amberLight(), 0.24f + 0.32f * nonlin), 1.25f);
        // Primary glowing Cerise-to-Pearl suspended string (3-layer optical bloom!)
        drawStrand(sy, hba::ui::colour::withAlpha(ceriseLight(), 0.24f + 0.26f * wgEnergy), 6.2f);
        drawStrand(sy, hba::ui::colour::withAlpha(ceriseLight(), 0.92f), 2.5f);
        drawStrand(sy, hba::ui::colour::withAlpha(0xfffff2f7u, 0.86f), 1.05f);

        // Anchor node dots at suspension towers
        const float ancR = ctx_.px(3.6f);
        canvas.setColor(ceriseLight());
        canvas.circle(anchorL - ancR, anchorY - ancR, 2.0f * ancR);
        canvas.circle(anchorR - ancR, anchorY - ancR, 2.0f * ancR);

        // Live Excitation Strike/Bow Orb + drop hairline to Chladni plate
        {
            const float orbX = lerp(anchorL, anchorR, pos);
            const float orbY = lerp(plotY + plotH * 0.62f, plotY + plotH * 0.14f, force);
            const float restPos = std::clamp(rest[ParamId::excPos], 0.05f, 0.95f);
            const float restForce = std::clamp(rest[ParamId::excForce], 0.0f, 1.0f);
            const float rx = lerp(anchorL, anchorR, restPos);
            const float ry = lerp(plotY + plotH * 0.62f, plotY + plotH * 0.14f, restForce);

            // Vertical laser pluck line connecting Orb -> String -> Chladni plate
            float projX = 0.0f, projY = 0.0f;
            platePt(pos, 0.55f, projX, projY);
            canvas.setColor(hba::ui::colour::withAlpha(ceriseLight(), 0.28f));
            canvas.segment(orbX, orbY, projX, projY, ctx_.px(1.0f), true);

            const float haloR = ctx_.px(dragging_ ? 16.0f : 12.0f);
            canvas.setColor(
                hba::ui::colour::withAlpha(recArmed_ ? amberLight() : ceriseLight(), dragging_ ? 0.34f : 0.20f));
            canvas.circle(orbX - haloR, orbY - haloR, 2.0f * haloR);

            const float ringR = ctx_.px(7.4f);
            canvas.setColor(hba::ui::colour::withAlpha(t.ink, 0.88f));
            canvas.ring(rx - ringR, ry - ringR, 2.0f * ringR, ctx_.px(1.4f));

            const float coreR = ctx_.px(4.8f);
            canvas.setColor(recArmed_ ? amberLight() : ceriseLight());
            canvas.circle(orbX - coreR, orbY - coreR, 2.0f * coreR);
        }

        // ------------------------------------------------------------------
        // 4. TOP HUD BAR (MODEL BADGE + PLAY / HOLD / REC / WAV PILLS)
        // ------------------------------------------------------------------
        canvas.setColor(0xdc0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, topHud, r);
        hline(canvas, 0.0f, topHud, w, ctx_.px(1.0f), t.inkA(0.08f));

        const std::string titleStr = upper(choices::wgModel[static_cast<std::size_t>(wgModel)]) + "  ·  " +
                                     upper(choices::excModel[static_cast<std::size_t>(excModel)]);
        caps(canvas, ctx_, titleStr, ctx_.px(12.0f), ctx_.px(11.0f), ctx_.px(12.0f), 0.94f, 8.6f, visage::Font::kLeft,
             0.0f, ceriseLight());

        layoutChips();
        static constexpr const char* kChords[6] = {"NOTE", "MIN7", "MIN9", "SUS2", "5TH", "TRIAD"};
        for (int i = 0; i < 4; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            const bool hov = (hoverChip_ == i);
            bool active = false;
            unsigned ac = ceriseLight();
            std::string lbl = c.label;
            if (i == 0) {
                active = touch_.enabled();
                lbl = active ? (std::string("PLAY · ") + kChords[touch_.chord()]) : "TOUCH OFF";
            } else if (i == 1) {
                active = touch_.held();
            } else if (i == 2) {
                active = recArmed_;
                ac = amberLight();
            } else if (i == 3) {
                const auto bs = ctx_.model.bounceState();
                active = (bs == BounceState::ready);
                ac = (bs == BounceState::rendering) ? amberLight() : tealLight();
                lbl = bs == BounceState::rendering ? "WAIT"
                      : bs == BounceState::failed  ? "RETRY"
                      : bs == BounceState::ready   ? "WAV ↗"
                                                   : "WAV";
            }
            canvas.setColor(active ? hba::ui::colour::withAlpha(ac, 0.22f) : (hov ? t.inkA(0.10f) : t.inkA(0.04f)));
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(active ? hba::ui::colour::withAlpha(ac, 0.62f) : t.inkA(hov ? 0.22f : 0.09f));
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), ctx_.px(0.9f));
            caps(canvas, ctx_, lbl, c.x, c.y + ctx_.px(5.2f), ctx_.px(10.0f), active ? 0.98f : (hov ? 0.88f : 0.58f),
                 7.0f, visage::Font::kCenter, c.w, active ? ac : t.ink);
        }

        // ------------------------------------------------------------------
        // 5. BOTTOM EMBEDDED 1-GESTURE MORPH RAIL
        // ------------------------------------------------------------------
        const float railY = h - morphH;
        canvas.setColor(0xdc0b0c11u);
        canvas.roundedRectangle(0.0f, railY, w, morphH, r);
        hline(canvas, 0.0f, railY, w, ctx_.px(1.0f), t.inkA(0.08f));

        const float barX = railX();
        const float barW = railW();
        const float barY = railY + ctx_.px(11.0f);
        const float barH = ctx_.px(6.0f);

        caps(canvas, ctx_, "MORPH", ctx_.px(12.0f), railY + ctx_.px(9.0f), ctx_.px(10.0f), 0.88f, 8.2f,
             visage::Font::kLeft, 0.0f, amberLight());

        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangle(barX, barY, barW, barH, ctx_.px(3.0f));
        const float fillW = std::max(ctx_.px(3.0f), barW * morphVal);
        canvas.setColor(hba::ui::colour::withAlpha(amberLight(), 0.85f));
        canvas.roundedRectangle(barX, barY, fillW, barH, ctx_.px(3.0f));
        const float thumbX = barX + barW * morphVal;
        canvas.setColor(0xfffff8e8u);
        canvas.circle(thumbX - ctx_.px(4.5f), barY + barH * 0.5f - ctx_.px(4.5f), ctx_.px(9.0f));

        char mBuf[16];
        std::snprintf(mBuf, sizeof mBuf, "%.0f%%", static_cast<double>(morphVal * 100.0f));
        tabular(canvas, ctx_, mBuf, w - ctx_.px(52.0f), railY + ctx_.px(7.5f), ctx_.px(13.0f), 9.6f, 0.86f,
                Weight::medium, visage::Font::kRight, ctx_.px(40.0f));

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int prevChip = hoverChip_;
        const bool prevMorph = hoverMorph_;
        hoverChip_ = chipAt(e.position.x, e.position.y);
        hoverMorph_ = (hoverChip_ < 0) && isInMorphRail(e.position.y);
        if (hoverChip_ != prevChip || hoverMorph_ != prevMorph)
            ctx_.leaveTip(*this);
        if (hoverChip_ == 0) {
            ctx_.hoverTip(
                *this, static_cast<int>(ParamId::touchPlay),
                "Toggle Touch Play: when on, dragging XY auditions notes. Wheel or Shift+click cycles chord.");
        } else if (hoverChip_ == 1) {
            ctx_.hoverTip(
                *this, -1,
                "Latch audition chord hands-free while sculpting the XY chamber (independent of Touch Play).");
        } else if (hoverChip_ == 2) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::freeEgMode),
                          "Arm live Free EG recording: drag across the Chamber to capture Lanes 1-2 (Pos & Force).");
        } else if (hoverChip_ == 3) {
            ctx_.hoverTip(*this, -1, "Click to bounce a stereo WAV stem, then drag WAV directly into your DAW.");
        } else if (hoverMorph_) {
            ctx_.hoverTip(
                *this, static_cast<int>(ParamId::morph),
                "1-gesture physical Morph sweeping dispersion, body material, VPM bite, and formant geometry.");
        } else {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::excPos),
                          "XY Performance Pad: drag X = Strike Pos, Y = Force, Shift+X = Dispersion. Enable TOUCH to "
                          "play notes.");
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hoverChip_ = -1;
        hoverMorph_ = false;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragging_ || draggingMorph_ || wavPressed_ || depthDrag_.active())
            return;
        ctx_.hideTip();

        const int chip = chipAt(e.position.x, e.position.y);
        if (chip >= 0) {
            if (chip == 0 || chip == 1) {
                touch_.chipDown(chip == 0 ? TouchChip::play : TouchChip::hold, e, ctx_, *this);
                return;
            }
            if (!e.isLeftButton())
                return;
            if (chip == 3) {
                wavPressed_ = true;
                wavDragged_ = false;
                wavPressAt_ = e.position;
                return;
            }
            activateChip(chip);
            return;
        }

        if (isInMorphRail(e.position.y)) {
            if (e.shouldTriggerPopup()) {
                hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::morph), e.position);
                return;
            }
            if (!e.isLeftButton())
                return;
            if (!isOnMorphBar(e.position.x)) {
                ctx_.setFocus(Focus::gestures);
                prevMorphChanged_ = false;
                return;
            }
            if (e.isAltDown() && depthDrag_.begin(ctx_, ParamId::morph, e.position.y))
                return;
            ctx_.setFocus(Focus::gestures);
            if (e.repeat_click_count >= 2) {
                if (prevMorphChanged_)
                    ctx_.model.beginJoined(ParamId::morph);
                else
                    ctx_.model.begin(ParamId::morph);
                ctx_.model.set(ParamId::morph, specOf(ParamId::morph).def);
                ctx_.model.end(ParamId::morph);
                prevMorphChanged_ = false;
                redraw();
                return;
            }
            morphStartVal_ = ctx_.model.get(ParamId::morph);
            draggingMorph_ = true;
            ctx_.model.begin(ParamId::morph);
            applyMorphDrag(e.position.x);
            return;
        }

        const ParamId xParam = e.isShiftDown() ? ParamId::wgDispersion : ParamId::excPos;
        if (e.shouldTriggerPopup())
            return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(xParam), static_cast<int>(ParamId::excForce),
                                          e.position);
        if (!e.isLeftButton())
            return;
        if (!plot().takes(e.position)) {
            ctx_.setFocus(Focus::exciter);
            prevChamberChanged_ = false;
            return;
        }
        if (e.isAltDown() && depthDrag_.begin(ctx_, ParamId::excPos, e.position.y))
            return;

        ctx_.setFocus(Focus::exciter);
        if (e.repeat_click_count >= 2) {
            if (prevChamberChanged_) {
                ctx_.model.beginJoined(xParam);
                ctx_.model.beginJoined(ParamId::excForce);
            } else {
                ctx_.model.beginPair(xParam, ParamId::excForce);
            }
            ctx_.model.set(xParam, specOf(xParam).def);
            ctx_.model.set(ParamId::excForce, specOf(ParamId::excForce).def);
            ctx_.model.endPair(xParam, ParamId::excForce);
            prevChamberChanged_ = false;
            redraw();
            return;
        }

        dragging_ = true;
        shiftDrag_ = e.isShiftDown();
        chamberStartX_ = ctx_.model.get(xParam);
        chamberStartY_ = ctx_.model.get(ParamId::excForce);
        ctx_.model.beginPair(xParam, ParamId::excForce);

        if (recArmed_) {
            recX_.clear();
            recY_.clear();
        }
        applyChamberDrag(e.position.x, e.position.y);
        touch_.press();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (depthDrag_.active()) {
            depthDrag_.drag(ctx_, e.position.y, e.isShiftDown());
            redraw();
            return;
        }
        if (wavPressed_) {
            if (!wavDragged_ && ctx_.model.bounceState() == BounceState::ready &&
                std::hypot(e.position.x - wavPressAt_.x, e.position.y - wavPressAt_.y) >= ctx_.px(5.0f)) {
                wavDragged_ = true;
                wavPressed_ = false;
                redraw();
#if defined(__linux__)
                hba::ui::releasePointerForFileDrag(*this, e);
#endif
                ctx_.model.startWavDrag();
            }
            return;
        }
        if (draggingMorph_) {
            applyMorphDrag(e.position.x);
            return;
        }
        if (dragging_)
            applyChamberDrag(e.position.x, e.position.y);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        touch_.mouseUp(e);
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (depthDrag_.active()) {
            depthDrag_.end(ctx_, e.isCancelled());
            redraw();
            return;
        }
        if (wavPressed_) {
            const bool click = !wavDragged_ && !e.isCancelled() && chipAt(e.position.x, e.position.y) == 3;
            wavPressed_ = false;
            wavDragged_ = false;
            if (click)
                ctx_.model.prepareWavBounce(true);
            redraw();
            return;
        }
        if (draggingMorph_) {
            prevMorphChanged_ = std::abs(ctx_.model.get(ParamId::morph) - morphStartVal_) > 1.0e-5f;
            draggingMorph_ = false;
            ctx_.model.end(ParamId::morph);
            return;
        }
        if (!dragging_)
            return;

        // Commit recorded Lanes 1 & 2 inside the active gesture BEFORE closing it so REC is one single Undo step!
        if (recArmed_) {
            if (!e.isCancelled() && recX_.size() >= 3)
                commitRecordedGesture();
            recArmed_ = false;
            redraw();
        }
        const ParamId xParam = shiftDrag_ ? ParamId::wgDispersion : ParamId::excPos;
        prevChamberChanged_ = (std::abs(ctx_.model.get(xParam) - chamberStartX_) > 1.0e-5f) ||
                              (std::abs(ctx_.model.get(ParamId::excForce) - chamberStartY_) > 1.0e-5f);
        endActiveDrag(e.isCancelled());
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (dragging_ || draggingMorph_ || depthDrag_.active())
            return true;
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        const float fine = e.isShiftDown() ? 0.25f : 1.0f;
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip == 0 || chip == 1) {
            touch_.wheel(e.wheel_delta_y);
        } else if (isInMorphRail(e.position.y)) {
            const float cur = ctx_.model.get(ParamId::morph);
            ctx_.model.beginNudge(ParamId::morph);
            ctx_.model.set(ParamId::morph, std::clamp(cur + e.wheel_delta_y * 0.04f * fine, 0.0f, 1.0f));
            ctx_.model.end(ParamId::morph);
        } else if (e.isShiftDown()) {
            const float cur = ctx_.model.get(ParamId::wgDispersion);
            ctx_.model.beginNudge(ParamId::wgDispersion);
            ctx_.model.set(ParamId::wgDispersion, std::clamp(cur + e.wheel_delta_y * 0.04f, 0.0f, 1.0f));
            ctx_.model.end(ParamId::wgDispersion);
        } else {
            wheelAccum_ += e.wheel_delta_y;
            const int steps = static_cast<int>(std::trunc(wheelAccum_));
            if (steps != 0) {
                wheelAccum_ -= static_cast<float>(steps);
                const int cur = choiceOf(ctx_, ParamId::wgModel);
                const int next = std::clamp(cur + steps, 0, static_cast<int>(WaveguideModel::count) - 1);
                if (next != cur) {
                    ctx_.model.beginNudge(ParamId::wgModel);
                    ctx_.model.set(ParamId::wgModel, static_cast<float>(next));
                    ctx_.model.end(ParamId::wgModel);
                }
            }
        }
        redraw();
        return true;
    }

  private:
    struct Chip {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        const char* label = "";
    };

    void endActiveDrag(bool cancelled) {
        if (depthDrag_.active())
            depthDrag_.end(ctx_, cancelled);
        if (draggingMorph_) {
            draggingMorph_ = false;
            ctx_.model.end(ParamId::morph);
        }
        if (dragging_) {
            dragging_ = false;
            const ParamId xParam = shiftDrag_ ? ParamId::wgDispersion : ParamId::excPos;
            ctx_.model.endPair(xParam, ParamId::excForce);
        }
    }

    static constexpr float kTopH = 34.0f, kRailH = 28.0f;

    Plot plot() const {
        const float x = ctx_.px(14.0f), y = ctx_.px(kTopH) + ctx_.px(6.0f);
        return {x, y, std::max(32.0f, width() - 2.0f * x),
                std::max(32.0f, height() - ctx_.px(kTopH) - ctx_.px(kRailH) - ctx_.px(12.0f))};
    }

    float railX() const { return ctx_.px(68.0f); }
    float railW() const { return std::max(40.0f, width() - ctx_.px(126.0f)); }

    bool isInMorphRail(float py) const { return py >= height() - ctx_.px(kRailH); }

    // The bar and the room about its ends, short of the MORPH before it and the percentage after it.
    bool isOnMorphBar(float px) const {
        const float reach = ctx_.px(14.0f);
        return px >= railX() - reach && px <= railX() + railW() + reach;
    }

    void layoutChips() {
        const float ch = ctx_.px(20.0f);
        const float cy = ctx_.px(7.0f);
        const float gap = ctx_.px(4.5f);
        float rx = width() - ctx_.px(10.0f);
        const float wWav = ctx_.px(58.0f);
        const float wRec = ctx_.px(42.0f);
        const float wHold = ctx_.px(48.0f);
        const float wPlay = ctx_.px(90.0f);
        rx -= wWav;
        chips_[3] = {rx, cy, wWav, ch, "WAV"};
        rx -= (gap + wRec);
        chips_[2] = {rx, cy, wRec, ch, "REC"};
        rx -= (gap + wHold);
        chips_[1] = {rx, cy, wHold, ch, "HOLD"};
        rx -= (gap + wPlay);
        chips_[0] = {rx, cy, wPlay, ch, "PLAY"};
    }

    int chipAt(float px, float py) {
        layoutChips();
        for (int i = 0; i < 4; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (px >= c.x && px <= c.x + c.w && py >= c.y && py <= c.y + c.h)
                return i;
        }
        return -1;
    }

    void activateChip(int chip) {
        if (chip == 0) {
            touch_.togglePlay();
            redraw();
        } else if (chip == 1) {
            touch_.toggleHold();
            redraw();
        } else if (chip == 2) {
            recArmed_ = !recArmed_;
            if (recArmed_)
                ctx_.setFocus(Focus::gestures);
            redraw();
        } else if (chip == 3) {
            ctx_.model.prepareWavBounce(true);
        }
    }

    void applyMorphDrag(float px) {
        const float u = std::clamp((px - railX()) / railW(), 0.0f, 1.0f);
        ctx_.model.set(ParamId::morph, ctx_.model.throughRoutes(ParamId::morph, u));
        redraw();
    }

    void applyChamberDrag(float px, float py) {
        // Exact coordinate match with draw(): orbX in [anchorL, anchorR] (0.06..0.94), orbY in [0.62..0.14] of plotH!
        const auto [plotX, plotY, plotW, plotH] = plot();
        const float anchorL = plotX + plotW * 0.06f;
        const float anchorR = plotX + plotW * 0.94f;
        const float yBot = plotY + plotH * 0.62f;
        const float yTop = plotY + plotH * 0.14f;

        const float posNorm = std::clamp((px - anchorL) / std::max(16.0f, anchorR - anchorL), 0.0f, 1.0f);
        const float uy = std::clamp((yBot - py) / std::max(16.0f, yBot - yTop), 0.0f, 1.0f);

        if (shiftDrag_) {
            ctx_.model.set(ParamId::wgDispersion, ctx_.model.throughRoutes(ParamId::wgDispersion, posNorm));
        } else {
            ctx_.model.set(ParamId::excPos,
                           ctx_.model.throughRoutes(ParamId::excPos, std::clamp(posNorm, 0.05f, 0.95f)));
        }
        ctx_.model.set(ParamId::excForce, ctx_.model.throughRoutes(ParamId::excForce, uy));

        if (recArmed_ && recX_.size() < 256) {
            recX_.push_back(posNorm * 2.0f - 1.0f);
            recY_.push_back(uy * 2.0f - 1.0f);
        }
        redraw();
    }

    void commitRecordedGesture() {
        auto resampleToCurve = [](const std::vector<float>& src) {
            hba::dsp::Curve c{};
            constexpr int kOutPts = 24;
            c.count = kOutPts;
            for (int i = 0; i < kOutPts; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kOutPts - 1);
                const float fIdx = t * static_cast<float>(src.size() - 1u);
                const std::size_t i0 = static_cast<std::size_t>(fIdx);
                const std::size_t i1 = std::min(src.size() - 1u, i0 + 1u);
                const float fr = fIdx - static_cast<float>(i0);
                const float val = std::clamp(src[i0] + (src[i1] - src[i0]) * fr, -1.0f, 1.0f);
                c.points[static_cast<std::size_t>(i)] = {t * 0.999f, val, 0.0f, hba::dsp::Segment::smooth};
            }
            return c;
        };
        // Only write Lanes 1 & 2 (Strike Pos & Force) so Lanes 3 & 4 (Morph & Formant) are never clobbered!
        // Runs inside the active chamber drag gesture so the entire REC capture is one single Undo step.
        ctx_.model.setFreeCurve(0, resampleToCurve(recX_));
        ctx_.model.setFreeCurve(1, resampleToCurve(recY_));
        if (choiceOf(ctx_, ParamId::freeEgMode) == 0) {
            ctx_.model.beginJoined(ParamId::freeEgMode);
            ctx_.model.set(ParamId::freeEgMode, static_cast<float>(FreeEgMode::loop));
            ctx_.model.end(ParamId::freeEgMode);
        }
    }

    Context& ctx_;
    hba::kit::TouchAudition touch_;
    std::array<Chip, 4> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 4> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    int hoverChip_ = -1;
    bool hoverMorph_ = false;
    bool recArmed_ = false;
    bool dragging_ = false;
    bool draggingMorph_ = false;
    bool shiftDrag_ = false;
    bool prevMorphChanged_ = false;
    bool prevChamberChanged_ = false;
    float morphStartVal_ = 0.0f;
    float chamberStartX_ = 0.0f;
    float chamberStartY_ = 0.0f;
    bool wavPressed_ = false;
    bool wavDragged_ = false;
    visage::Point wavPressAt_{};
    StageDepthDrag depthDrag_{};
    float wheelAccum_ = 0.0f;
    std::vector<float> recX_, recY_;
    float animPhase_ = 0.0f;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 2. FORMANT SKIRT & POST-FILTER SPECTRUM CHAMBER (DRAGGABLE F & P ORBS)
// ============================================================================
class FormantFilterCanvas final : public visage::Frame, public Live {
  public:
    explicit FormantFilterCanvas(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr const char* kRouteNames[4] = {"Series", "Parallel", "Coupled", "Split"};
        for (int i = 0; i < 4; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    const bool active = (choiceOf(ctx_, ParamId::resRouting) == i);
                    return std::string("Resonator routing, ") + kRouteNames[i] + (active ? ", active" : "");
                },
                [this, i]() {
                    ctx_.model.begin(ParamId::resRouting);
                    ctx_.model.set(ParamId::resRouting, static_cast<float>(i));
                    ctx_.model.end(ParamId::resRouting);
                    ctx_.setFocus(Focus::resonator);
                    redraw();
                });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
        ctx_.modTargets.push_back({this, static_cast<int>(ParamId::formantVowel),
                                   [this](float x, float y) { return y > ctx_.px(kTopH) && nearestOrb(x, y) == 0; }});
        ctx_.modTargets.push_back({this, static_cast<int>(ParamId::filtCutoff),
                                   [this](float x, float y) { return y > ctx_.px(kTopH) && nearestOrb(x, y) == 1; }});
    }

    ~FormantFilterCanvas() override {
        endActiveDrag(true);
        ctx_.eraseModTargets(this);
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
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::formantMix));
        k.add(ctx_.model.get(ParamId::formantVowel));
        k.add(ctx_.model.get(ParamId::formantShift));
        k.add(ctx_.model.get(ParamId::formantSkirt));
        k.add(ctx_.model.get(ParamId::filtModel));
        k.add(ctx_.model.get(ParamId::filtCutoff));
        k.add(ctx_.model.get(ParamId::filtRes));
        k.add(ctx_.model.get(ParamId::filtDrive));
        k.add(ctx_.model.get(ParamId::resRouting));
        k.add(ctx_.model.get(ParamId::morph));
        k.add(static_cast<float>(hoverChip_));
        k.add(static_cast<float>(hoverOrb_));
        if (snap.active) {
            k.add(snap.effectiveVowel);
            k.add(snap.effectiveFiltHz);
            k.add(snap.peakL + snap.peakR);
        }
        const float now = k.asFloat();
        if (now != drawnKey_ || snap.active) {
            drawnKey_ = now;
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
        const Params played = ctx_.model.playedParams();
        const Params& rest = ctx_.model.restParams();

        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const float topHud = ctx_.px(kTopH);
        const auto [gx, gy, gw, gh] = plot();

        // Frequency decade grid + 0 dB line
        for (float f : {100.0f, 400.0f, 1000.0f, 4000.0f, 10000.0f}) {
            const float x = gx + freqToUnit(f) * gw;
            vline(canvas, x, gy, gh, ctx_.px(0.8f), t.inkA(0.055f));
        }
        hline(canvas, gx, dbToY(0.0f, gy, gh), gw, ctx_.px(0.9f), t.inkA(0.11f));
        hline(canvas, gx, dbToY(-12.0f, gy, gh), gw, ctx_.px(0.75f), t.inkA(0.05f));
        hline(canvas, gx, dbToY(+12.0f, gy, gh), gw, ctx_.px(0.75f), t.inkA(0.05f));

        // Live 48-bin spectrum shade behind analytical curves
        if (snap.active) {
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float lvl = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                if (lvl < 0.01f)
                    continue;
                const float bh = lvl * gh * 0.92f;
                const float x0 = gx + freqToUnit(static_cast<float>(spectrumBandHz(b - 0.5))) * gw;
                const float x1 = gx + freqToUnit(static_cast<float>(spectrumBandHz(b + 0.5))) * gw;
                const unsigned col = hba::ui::colour::lerpArgb(
                    ceriseLight(), tealLight(), static_cast<float>(b) / static_cast<float>(kTelemetrySpecBins));
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.16f + 0.14f * lvl));
                canvas.rectangle(x0, gy + gh - bh, std::max(ctx_.px(1.5f), x1 - x0 - ctx_.px(1.0f)), bh);
            }
        }

        // Exact analytical Formant Skirt (Teal), Post-Filter (Cerise), and Composite (Pearl) curves!
        constexpr int kN = 128;
        std::array<float, kN> yForm{}, yFilt{}, yBoth{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz = static_cast<double>(unitToFreq(u));
            yForm[static_cast<std::size_t>(i)] =
                dbToY(static_cast<float>(ctx_.model.probeFormantDb(played, hz)), gy, gh);
            yFilt[static_cast<std::size_t>(i)] =
                dbToY(static_cast<float>(ctx_.model.probeFilterDb(played, hz)), gy, gh);
            yBoth[static_cast<std::size_t>(i)] =
                dbToY(static_cast<float>(ctx_.model.probeCombinedPostDb(played, hz)), gy, gh);
        }

        auto drawCurve = [&](const std::array<float, kN>& ys, unsigned col, float widthPx, float fillAlpha) {
            if (fillAlpha > 0.001f) {
                const float bot = gy + gh;
                canvas.setColor(hba::ui::colour::withAlpha(col, fillAlpha));
                for (int i = 0; i + 1 < kN; ++i) {
                    const float x0 = gx + (static_cast<float>(i) / static_cast<float>(kN - 1)) * gw;
                    const float x1 = gx + (static_cast<float>(i + 1) / static_cast<float>(kN - 1)) * gw;
                    canvas.triangle(x0, ys[static_cast<std::size_t>(i)], x1, ys[static_cast<std::size_t>(i + 1)], x0,
                                    bot);
                    canvas.triangle(x1, ys[static_cast<std::size_t>(i + 1)], x1, bot, x0, bot);
                }
            }
            canvas.setColor(col);
            for (int i = 0; i + 1 < kN; ++i) {
                const float x0 = gx + (static_cast<float>(i) / static_cast<float>(kN - 1)) * gw;
                const float x1 = gx + (static_cast<float>(i + 1) / static_cast<float>(kN - 1)) * gw;
                canvas.segment(x0, ys[static_cast<std::size_t>(i)], x1, ys[static_cast<std::size_t>(i + 1)],
                               ctx_.px(widthPx), true);
            }
        };

        const bool formOn = played[ParamId::formantMix] > 0.01f;
        const bool filtOn = static_cast<FilterModel>(played.choice(ParamId::filtModel)) != FilterModel::bypass;
        if (formOn)
            drawCurve(yForm, hba::ui::colour::withAlpha(tealLight(), 0.78f), 1.5f, 0.08f);
        if (filtOn)
            drawCurve(yFilt, hba::ui::colour::withAlpha(ceriseLight(), 0.80f), 1.5f, 0.07f);
        drawCurve(yBoth, hba::ui::colour::withAlpha(t.ink, 0.94f), 2.0f, 0.04f);

        // Draggable Orbs: Formant (F, Teal) & Post-Filter (P, Cerise)
        auto drawOrb = [&](float ux, float uy, float rxU, float ryU, unsigned col, const char* tag, bool lit) {
            const float ox = gx + std::clamp(ux, 0.0f, 1.0f) * gw;
            const float oy = gy + (1.0f - std::clamp(uy, 0.0f, 1.0f)) * gh;
            const float rx = gx + std::clamp(rxU, 0.0f, 1.0f) * gw;
            const float ry = gy + (1.0f - std::clamp(ryU, 0.0f, 1.0f)) * gh;

            vline(canvas, ox, oy, gy + gh - oy, ctx_.px(0.9f), hba::ui::colour::withAlpha(col, 0.25f));
            if (std::hypot(ox - rx, oy - ry) > ctx_.px(3.0f)) {
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.45f));
                canvas.segment(rx, ry, ox, oy, ctx_.px(1.1f), true);
            }
            const float haloR = ctx_.px(lit ? 14.0f : 10.5f);
            canvas.setColor(hba::ui::colour::withAlpha(col, lit ? 0.30f : 0.18f));
            canvas.circle(ox - haloR, oy - haloR, 2.0f * haloR);

            const float ringR = ctx_.px(lit ? 7.8f : 6.8f);
            canvas.setColor(hba::ui::colour::withAlpha(t.ink, 0.86f));
            canvas.ring(rx - ringR, ry - ringR, 2.0f * ringR, ctx_.px(1.4f));

            const float coreR = ctx_.px(5.0f);
            canvas.setColor(col);
            canvas.circle(ox - coreR, oy - coreR, 2.0f * coreR);
            caps(canvas, ctx_, tag, ox - ctx_.px(6.0f), oy - ctx_.px(4.2f), ctx_.px(9.0f), 0.98f, 7.2f,
                 visage::Font::kCenter, ctx_.px(12.0f), 0xff09090bu);
        };

        const float mSweep =
            std::clamp(played[ParamId::morph], 0.0f, 1.0f) * std::clamp(played[ParamId::morphDepth], 0.0f, 1.0f);
        const float effVowel = std::clamp(
            snap.active ? snap.effectiveVowel : (played[ParamId::formantVowel] + 0.34f * mSweep), 0.0f, 1.0f);
        const float effSkirt = std::clamp(
            snap.active ? snap.effectiveSkirt : (played[ParamId::formantSkirt] + 0.16f * mSweep), 0.0f, 1.0f);
        const float effFiltHz = snap.active ? std::clamp(snap.effectiveFiltHz, 20.0f, 20000.0f)
                                            : std::clamp(played[ParamId::filtCutoff], 20.0f, 20000.0f);

        drawOrb(effVowel, effSkirt, rest[ParamId::formantVowel], rest[ParamId::formantSkirt], tealLight(), "F",
                hoverOrb_ == 0 || dragOrb_ == 0);
        if (filtOn) {
            drawOrb(freqToUnit(effFiltHz), played[ParamId::filtRes], freqToUnit(rest[ParamId::filtCutoff]),
                    rest[ParamId::filtRes], ceriseLight(), "P", hoverOrb_ == 1 || dragOrb_ == 1);
        }

        // Top HUD Bar: Formant & Filter labels + 4 clickable Routing pills
        canvas.setColor(0xdc0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, topHud, r);
        hline(canvas, 0.0f, topHud, w, ctx_.px(1.0f), t.inkA(0.08f));

        const int filtIdx = choiceOf(ctx_, ParamId::filtModel);
        const int routeIdx = choiceOf(ctx_, ParamId::resRouting);
        caps(canvas, ctx_, "FORMANT SKIRT", ctx_.px(12.0f), ctx_.px(9.5f), ctx_.px(11.0f), formOn ? 0.95f : 0.42f, 8.4f,
             visage::Font::kLeft, 0.0f, tealLight());
        caps(canvas, ctx_, upper(choices::filtModel[static_cast<std::size_t>(filtIdx)]), ctx_.px(136.0f), ctx_.px(9.5f),
             ctx_.px(11.0f), filtOn ? 0.92f : 0.40f, 8.4f, visage::Font::kLeft, 0.0f, ceriseLight());

        layoutChips();
        for (int i = 0; i < 4; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            const bool active = (routeIdx == i);
            const bool hov = (hoverChip_ == i);
            const unsigned ac = (i == 2) ? amberLight() : ((i == 3) ? tealLight() : ceriseLight());
            canvas.setColor(active ? hba::ui::colour::withAlpha(ac, 0.22f) : (hov ? t.inkA(0.10f) : t.inkA(0.04f)));
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(active ? hba::ui::colour::withAlpha(ac, 0.60f) : t.inkA(hov ? 0.20f : 0.08f));
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), ctx_.px(0.9f));
            caps(canvas, ctx_, c.label, c.x, c.y + ctx_.px(4.8f), ctx_.px(10.0f),
                 active ? 0.98f : (hov ? 0.85f : 0.56f), 7.1f, visage::Font::kCenter, c.w, active ? ac : t.ink);
        }

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverChip_ = chipAt(e.position.x, e.position.y);
        hoverOrb_ = (hoverChip_ < 0) ? nearestOrb(e.position.x, e.position.y) : -1;
        if (hoverChip_ >= 0) {
            ctx_.hoverTip(
                *this, static_cast<int>(ParamId::resRouting),
                "Switch dual resonator topology: Series, Parallel, Coupled bidirectional scattering, or Split.");
        } else if (hoverOrb_ == 0) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::formantVowel),
                          "Drag Formant orb (F): X = Vowel Morph, Y = Skirt sharpness. Wheel adjusts Formant Shift.");
        } else {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::filtCutoff),
                          "Drag Filter orb (P): X = Cutoff Hz, Y = Resonance. Wheel adjusts ADAA2 Stage Drive.");
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hoverChip_ = -1;
        hoverOrb_ = -1;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragOrb_ >= 0 || depthDrag_.active())
            return;
        ctx_.hideTip();
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip >= 0) {
            if (e.shouldTriggerPopup()) {
                hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::resRouting), e.position);
                return;
            }
            if (!e.isLeftButton())
                return;
            ctx_.model.begin(ParamId::resRouting);
            ctx_.model.set(ParamId::resRouting, static_cast<float>(chip));
            ctx_.model.end(ParamId::resRouting);
            ctx_.setFocus(Focus::resonator);
            redraw();
            return;
        }
        const int orb = nearestOrb(e.position.x, e.position.y);
        const ParamId xId = (orb == 0) ? ParamId::formantVowel : ParamId::filtCutoff;
        const ParamId yId = (orb == 0) ? ParamId::formantSkirt : ParamId::filtRes;
        if (e.shouldTriggerPopup())
            return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(xId), static_cast<int>(yId), e.position);
        if (!e.isLeftButton())
            return;
        if (!plot().takes(e.position, ctx_.px(kOrbReach))) {
            ctx_.setFocus(Focus::bodyForm);
            prevOrbChanged_ = false;
            return;
        }
        if (e.isAltDown() && depthDrag_.begin(ctx_, xId, e.position.y))
            return;
        ctx_.setFocus(Focus::bodyForm);
        if (e.repeat_click_count >= 2) {
            if (prevOrbChanged_ && prevOrbId_ == orb) {
                ctx_.model.beginJoined(xId);
                ctx_.model.beginJoined(yId);
            } else {
                ctx_.model.beginPair(xId, yId);
            }
            ctx_.model.set(xId, specOf(xId).def);
            ctx_.model.set(yId, specOf(yId).def);
            ctx_.model.endPair(xId, yId);
            prevOrbChanged_ = false;
            redraw();
            return;
        }
        dragOrb_ = orb;
        prevOrbId_ = orb;
        orbStartX_ = ctx_.model.get(xId);
        orbStartY_ = ctx_.model.get(yId);
        ctx_.model.beginPair(xId, yId);
        applyDrag(e.position.x, e.position.y);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (depthDrag_.active()) {
            depthDrag_.drag(ctx_, e.position.y, e.isShiftDown());
            redraw();
            return;
        }
        if (dragOrb_ >= 0)
            applyDrag(e.position.x, e.position.y);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (depthDrag_.active()) {
            depthDrag_.end(ctx_, e.isCancelled());
            redraw();
            return;
        }
        if (dragOrb_ < 0)
            return;
        const ParamId xId = (dragOrb_ == 0) ? ParamId::formantVowel : ParamId::filtCutoff;
        const ParamId yId = (dragOrb_ == 0) ? ParamId::formantSkirt : ParamId::filtRes;
        prevOrbChanged_ = (std::abs(ctx_.model.get(xId) - orbStartX_) > 1.0e-5f) ||
                          (std::abs(ctx_.model.get(yId) - orbStartY_) > 1.0e-5f);
        endActiveDrag(e.isCancelled());
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (dragOrb_ >= 0 || depthDrag_.active())
            return true;
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        const int orb = nearestOrb(e.position.x, e.position.y);
        const float fine = e.isShiftDown() ? 0.25f : 1.0f;
        if (orb == 0) {
            const float cur = ctx_.model.get(ParamId::formantShift);
            ctx_.model.beginNudge(ParamId::formantShift);
            ctx_.model.set(ParamId::formantShift, std::clamp(cur + e.wheel_delta_y * 1.0f * fine, -24.0f, 24.0f));
            ctx_.model.end(ParamId::formantShift);
        } else {
            const float cur = ctx_.model.get(ParamId::filtDrive);
            ctx_.model.beginNudge(ParamId::filtDrive);
            ctx_.model.set(ParamId::filtDrive, std::clamp(cur + e.wheel_delta_y * 0.04f * fine, 0.0f, 1.0f));
            ctx_.model.end(ParamId::filtDrive);
        }
        redraw();
        return true;
    }

  private:
    struct Chip {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        const char* label = "";
    };

    void endActiveDrag(bool cancelled) {
        if (depthDrag_.active())
            depthDrag_.end(ctx_, cancelled);
        if (dragOrb_ < 0)
            return;
        const ParamId xId = (dragOrb_ == 0) ? ParamId::formantVowel : ParamId::filtCutoff;
        const ParamId yId = (dragOrb_ == 0) ? ParamId::formantSkirt : ParamId::filtRes;
        dragOrb_ = -1;
        ctx_.model.endPair(xId, yId);
    }

    void layoutChips() {
        const float ch = ctx_.px(19.0f);
        const float cy = ctx_.px(5.5f);
        const float gap = ctx_.px(4.5f);
        static constexpr std::array<const char*, 4> kLbl{"SERIES", "PARALLEL", "COUPLED", "SPLIT"};
        static constexpr std::array<float, 4> kW{62.0f, 78.0f, 74.0f, 52.0f};
        float rx = width() - ctx_.px(10.0f);
        for (int i = 3; i >= 0; --i) {
            const float cw = ctx_.px(kW[static_cast<std::size_t>(i)]);
            rx -= cw;
            chips_[static_cast<std::size_t>(i)] = {rx, cy, cw, ch, kLbl[static_cast<std::size_t>(i)]};
            rx -= gap;
        }
    }

    int chipAt(float px, float py) {
        layoutChips();
        for (int i = 0; i < 4; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (px >= c.x && px <= c.x + c.w && py >= c.y && py <= c.y + c.h)
                return i;
        }
        return -1;
    }

    static constexpr float kTopH = 30.0f, kOrbReach = 8.0f;

    Plot plot() const {
        const float topHud = ctx_.px(kTopH);
        return {ctx_.px(12.0f), topHud + ctx_.px(kOrbReach), std::max(32.0f, width() - ctx_.px(24.0f)),
                std::max(32.0f, height() - topHud - ctx_.px(20.0f))};
    }

    int nearestOrb(float px, float py) const {
        const auto [gx, gy, gw, gh] = plot();
        const Params played = ctx_.model.playedParams();
        const bool filtOn = static_cast<FilterModel>(played.choice(ParamId::filtModel)) != FilterModel::bypass;
        if (!filtOn)
            return 0;
        const float fx = gx + std::clamp(played[ParamId::formantVowel], 0.0f, 1.0f) * gw;
        const float fy = gy + (1.0f - std::clamp(played[ParamId::formantSkirt], 0.0f, 1.0f)) * gh;
        const float cx = gx + freqToUnit(played[ParamId::filtCutoff]) * gw;
        const float cy = gy + (1.0f - std::clamp(played[ParamId::filtRes], 0.0f, 1.0f)) * gh;
        return (std::hypot(px - fx, py - fy) <= std::hypot(px - cx, py - cy)) ? 0 : 1;
    }

    void applyDrag(float px, float py) {
        const auto [gx, gy, gw, gh] = plot();
        const float ux = std::clamp((px - gx) / gw, 0.0f, 1.0f);
        const float uy = std::clamp(1.0f - (py - gy) / gh, 0.0f, 1.0f);
        if (dragOrb_ == 0) {
            ctx_.model.set(ParamId::formantVowel, ctx_.model.throughRoutes(ParamId::formantVowel, ux));
            ctx_.model.set(ParamId::formantSkirt, ctx_.model.throughRoutes(ParamId::formantSkirt, uy));
        } else {
            ctx_.model.set(ParamId::filtCutoff, ctx_.model.throughRoutes(ParamId::filtCutoff, unitToFreq(ux)));
            ctx_.model.set(ParamId::filtRes, ctx_.model.throughRoutes(ParamId::filtRes, uy));
        }
        redraw();
    }

    Context& ctx_;
    std::array<Chip, 4> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 4> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    int hoverChip_ = -1;
    int hoverOrb_ = -1;
    int dragOrb_ = -1;
    int prevOrbId_ = -1;
    bool prevOrbChanged_ = false;
    float orbStartX_ = 0.0f;
    float orbStartY_ = 0.0f;
    StageDepthDrag depthDrag_{};
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 3. 16-MODE EIGENMODE MATERIAL CARD (DRAG BODY MORPH x INHARMONICITY)
// ============================================================================
class ModalMaterialCard final : public visage::Frame, public Live {
  public:
    explicit ModalMaterialCard(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        ctx_.modTargets.push_back({this, static_cast<int>(ParamId::bodyMorph), {}});
    }
    ~ModalMaterialCard() override {
        if (depthDrag_.active())
            depthDrag_.end(ctx_, true);
        if (dragging_) {
            dragging_ = false;
            ctx_.model.endPair(ParamId::bodyMorph, ParamId::bodyInharm);
        }
        ctx_.eraseModTargets(this);
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::bodyMaterial));
        k.add(ctx_.model.get(ParamId::bodyMorph));
        k.add(ctx_.model.get(ParamId::bodyInharm));
        k.add(ctx_.model.get(ParamId::bodyTilt));
        k.add(ctx_.model.get(ParamId::bodyLevel));
        k.add(ctx_.model.get(ParamId::morph));
        if (snap.active) {
            k.add(snap.bodyEnergy);
            k.add(snap.effectiveBodyMorph);
        }
        const float now = k.asFloat();
        if (now != drawnKey_ || snap.active) {
            drawnKey_ = now;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const float w = width();
        const float h = height();
        const float r = ctx_.px(8.0f);
        const auto& t = ctx_.theme;
        const auto& snap = ctx_.model.visuals();
        const Params played = ctx_.model.playedParams();

        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const int matIdx = choiceOf(ctx_, ParamId::bodyMaterial);
        const float mSweep =
            std::clamp(played[ParamId::morph], 0.0f, 1.0f) * std::clamp(played[ParamId::morphDepth], 0.0f, 1.0f);
        const float bMorph = std::clamp(
            snap.active ? snap.effectiveBodyMorph : (played[ParamId::bodyMorph] + 0.55f * mSweep), 0.0f, 1.0f);
        const float bInh = std::clamp(
            snap.active ? snap.effectiveBodyInharm : (played[ParamId::bodyInharm] + 0.22f * mSweep), -1.0f, 1.0f);
        const double noteHz = snap.active ? std::clamp(static_cast<double>(snap.effectiveNoteHz), 55.0, 1200.0) : 260.0;

        caps(canvas, ctx_, "16-MODE BODY", ctx_.px(10.0f), ctx_.px(8.0f), ctx_.px(10.0f), 0.72f, 8.0f,
             visage::Font::kLeft, 0.0f, tealLight());
        caps(canvas, ctx_, upper(choices::bodyMaterial[static_cast<std::size_t>(matIdx)]), ctx_.px(104.0f),
             ctx_.px(8.0f), ctx_.px(10.0f), 0.92f, 8.0f, visage::Font::kRight, w - ctx_.px(114.0f), t.ink);

        const auto [px0, py0, pw, ph] = plot();

        hline(canvas, px0, py0 + ph, pw, ctx_.px(1.0f), t.inkA(0.10f));

        const ModalSpec ms{static_cast<BodyMaterial>(matIdx),
                           bMorph,
                           bInh,
                           static_cast<double>(played[ParamId::bodyDecay]) * 0.001,
                           std::clamp(static_cast<double>(played[ParamId::bodyTilt]) + 0.18 * mSweep, -1.0, 1.0),
                           played[ParamId::bodyTune],
                           noteHz,
                           std::clamp(static_cast<double>(played[ParamId::excPos]) + 0.18 * mSweep, 0.05, 0.95)};
        const auto bank = resolveModalBank(ms, ctx_.model.engineRate());

        // Normalize visual bar heights relative to mode 0 so all 16 modal overtones read clearly across every material!
        double maxGain = 1.0e-5;
        for (int k = 0; k < kModalCount; ++k)
            maxGain = std::max(maxGain, bank[static_cast<std::size_t>(k)].gain);

        for (int k = 0; k < kModalCount; ++k) {
            const auto& m = bank[static_cast<std::size_t>(k)];
            const float uFreq = freqToUnit(static_cast<float>(m.freqHz));
            const float x = px0 + uFreq * pw;
            const float uIdx = static_cast<float>(k) / static_cast<float>(kModalCount - 1);
            const float liveE =
                snap.active
                    ? std::pow(std::clamp(snap.modalEnergies[static_cast<std::size_t>(k)] * (1.4f + 2.6f * uIdx), 0.0f,
                                          1.0f),
                               0.55f)
                    : 0.0f;
            const float relGain = static_cast<float>(m.gain / maxGain);
            const float baseH = std::clamp(std::pow(relGain, 0.52f) * 0.84f, 0.14f, 0.90f);
            const float barH = ph * std::clamp(baseH * (0.62f + 0.48f * liveE), 0.12f, 0.96f);
            const unsigned col = modalFilamentArgb(uIdx, std::max(liveE, baseH * 0.65f));
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.24f));
            canvas.roundedRectangle(x - ctx_.px(2.8f), py0 + ph - barH, ctx_.px(5.6f), barH, ctx_.px(2.0f));
            canvas.setColor(col);
            canvas.roundedRectangle(x - ctx_.px(1.2f), py0 + ph - barH, ctx_.px(2.4f), barH, ctx_.px(1.1f));
        }

        // Morph x Inharmonicity: the ring as set, the dot as it plays
        const Params& rest = ctx_.model.restParams();
        const float ringR = ctx_.px(6.4f);
        const float ringX = px0 + std::clamp(rest[ParamId::bodyMorph], 0.0f, 1.0f) * pw;
        const float ringY = py0 + (0.5f - 0.5f * std::clamp(rest[ParamId::bodyInharm], -1.0f, 1.0f)) * ph;
        canvas.setColor(hba::ui::colour::withAlpha(t.ink, 0.88f));
        canvas.ring(ringX - ringR, ringY - ringR, 2.0f * ringR, ctx_.px(1.3f));
        const float dx = px0 + bMorph * pw;
        const float dy = py0 + (1.0f - (bInh * 0.5f + 0.5f)) * ph;
        canvas.setColor(hba::ui::colour::withAlpha(amberLight(), 0.26f));
        canvas.circle(dx - ctx_.px(8.0f), dy - ctx_.px(8.0f), ctx_.px(16.0f));
        canvas.setColor(amberLight());
        canvas.circle(dx - ctx_.px(kDotR), dy - ctx_.px(kDotR), ctx_.px(2.0f * kDotR));

        char footer[64];
        std::snprintf(footer, sizeof footer, "MORPH %.0f%%  ·  INHARM %+.0f%%", static_cast<double>(bMorph * 100.0f),
                      static_cast<double>(bInh * 100.0f));
        caps(canvas, ctx_, footer, px0, h - ctx_.px(14.5f), ctx_.px(10.0f), 0.58f, 7.6f, visage::Font::kLeft, pw,
             t.ink);

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent&) override {
        ctx_.hoverTip(*this, static_cast<int>(ParamId::bodyMorph),
                      "16-Mode Modal Body: drag X = Material Morph, Y = Inharmonicity. Wheel cycles body material.");
    }
    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragging_ || depthDrag_.active())
            return;
        ctx_.hideTip();
        if (e.shouldTriggerPopup())
            return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(ParamId::bodyMorph),
                                          static_cast<int>(ParamId::bodyInharm), e.position);
        if (!e.isLeftButton())
            return;
        if (!plot().takes(e.position, ctx_.px(kDotR))) {
            ctx_.setFocus(Focus::bodyForm);
            prevModalChanged_ = false;
            return;
        }
        if (e.isAltDown() && depthDrag_.begin(ctx_, ParamId::bodyMorph, e.position.y))
            return;
        ctx_.setFocus(Focus::bodyForm);
        if (e.repeat_click_count >= 2) {
            if (prevModalChanged_) {
                ctx_.model.beginJoined(ParamId::bodyMorph);
                ctx_.model.beginJoined(ParamId::bodyInharm);
            } else {
                ctx_.model.beginPair(ParamId::bodyMorph, ParamId::bodyInharm);
            }
            ctx_.model.set(ParamId::bodyMorph, specOf(ParamId::bodyMorph).def);
            ctx_.model.set(ParamId::bodyInharm, specOf(ParamId::bodyInharm).def);
            ctx_.model.endPair(ParamId::bodyMorph, ParamId::bodyInharm);
            prevModalChanged_ = false;
            redraw();
            return;
        }
        dragging_ = true;
        modalStartX_ = ctx_.model.get(ParamId::bodyMorph);
        modalStartY_ = ctx_.model.get(ParamId::bodyInharm);
        ctx_.model.beginPair(ParamId::bodyMorph, ParamId::bodyInharm);
        applyDrag(e.position.x, e.position.y);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (depthDrag_.active()) {
            depthDrag_.drag(ctx_, e.position.y, e.isShiftDown());
            redraw();
            return;
        }
        if (dragging_)
            applyDrag(e.position.x, e.position.y);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (depthDrag_.active()) {
            depthDrag_.end(ctx_, e.isCancelled());
            redraw();
            return;
        }
        if (!dragging_)
            return;
        prevModalChanged_ = (std::abs(ctx_.model.get(ParamId::bodyMorph) - modalStartX_) > 1.0e-5f) ||
                            (std::abs(ctx_.model.get(ParamId::bodyInharm) - modalStartY_) > 1.0e-5f);
        dragging_ = false;
        ctx_.model.endPair(ParamId::bodyMorph, ParamId::bodyInharm);
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (dragging_ || depthDrag_.active())
            return true;
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        wheelAccum_ += e.wheel_delta_y;
        const int steps = static_cast<int>(std::trunc(wheelAccum_));
        if (steps != 0) {
            wheelAccum_ -= static_cast<float>(steps);
            const int cur = choiceOf(ctx_, ParamId::bodyMaterial);
            const int next = std::clamp(cur + steps, 0, static_cast<int>(BodyMaterial::count) - 1);
            if (next != cur) {
                ctx_.model.beginNudge(ParamId::bodyMaterial);
                ctx_.model.set(ParamId::bodyMaterial, static_cast<float>(next));
                ctx_.model.end(ParamId::bodyMaterial);
                redraw();
            }
        }
        return true;
    }

  private:
    static constexpr float kDotR = 3.5f;

    Plot plot() const {
        return {ctx_.px(12.0f), ctx_.px(26.0f), std::max(32.0f, width() - ctx_.px(24.0f)),
                std::max(24.0f, height() - ctx_.px(44.0f))};
    }

    void applyDrag(float px, float py) {
        const auto [x, y, w, h] = plot();
        const float u = std::clamp((px - x) / w, 0.0f, 1.0f);
        const float v = std::clamp(1.0f - (py - y) / h, 0.0f, 1.0f);
        ctx_.model.set(ParamId::bodyMorph, ctx_.model.throughRoutes(ParamId::bodyMorph, u));
        ctx_.model.set(ParamId::bodyInharm, ctx_.model.throughRoutes(ParamId::bodyInharm, v * 2.0f - 1.0f));
        redraw();
    }

    Context& ctx_;
    bool dragging_ = false;
    bool prevModalChanged_ = false;
    float modalStartX_ = 0.0f;
    float modalStartY_ = 0.0f;
    StageDepthDrag depthDrag_{};
    float wheelAccum_ = 0.0f;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 4. ACOUSTIC CHAMBER STEREO BLOOM VECTORSCOPE & 12-VOICE LATTICE
// ============================================================================
class ChamberBloomCard final : public visage::Frame, public Live {
  public:
    explicit ChamberBloomCard(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~ChamberBloomCard() override {
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::roomMix));
        k.add(ctx_.model.get(ParamId::tankMix));
        k.add(ctx_.model.get(ParamId::tankGlide));
        k.add(ctx_.model.get(ParamId::stereoWidth));
        k.add(ctx_.model.get(ParamId::voiceMode));
        if (snap.active) {
            k.add(snap.stereoCorr);
            k.add(static_cast<float>(snap.activeVoices));
            k.add(snap.peakL + snap.peakR);
        }
        const float now = k.asFloat();
        if (now != drawnKey_ || snap.active) {
            drawnKey_ = now;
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

        caps(canvas, ctx_, "CHAMBER BLOOM", ctx_.px(10.0f), ctx_.px(8.0f), ctx_.px(10.0f), 0.72f, 8.0f,
             visage::Font::kLeft, 0.0f, ceriseLight());
        char vBuf[24];
        std::snprintf(vBuf, sizeof vBuf, "%d / %d VOICES", snap.activeVoices, kMaxVoices);
        caps(canvas, ctx_, vBuf, ctx_.px(130.0f), ctx_.px(8.0f), ctx_.px(10.0f), snap.activeVoices > 0 ? 0.90f : 0.48f,
             8.0f, visage::Font::kRight, w - ctx_.px(140.0f), t.ink);

        // Stereo Lissajous Scope (left half of card)
        const float scCx = ctx_.px(72.0f);
        const float scCy = ctx_.px(72.0f);
        const float scR = ctx_.px(42.0f);

        canvas.setColor(t.inkA(0.07f));
        canvas.ring(scCx - scR, scCy - scR, 2.0f * scR, ctx_.px(1.0f));
        canvas.ring(scCx - scR * 0.52f, scCy - scR * 0.52f, scR * 1.04f, ctx_.px(0.8f));
        canvas.segment(scCx - scR, scCy, scCx + scR, scCy, ctx_.px(0.75f), false);
        canvas.segment(scCx, scCy - scR, scCx, scCy + scR, ctx_.px(0.75f), false);

        const Params played = ctx_.model.playedParams();
        const float chamberGlow =
            std::clamp(played[ParamId::roomMix] * 0.5f + played[ParamId::tankMix] * 0.7f, 0.0f, 1.0f);
        if (chamberGlow > 0.04f) {
            const float haloR = scR * (0.62f + 0.34f * chamberGlow);
            canvas.setColor(hba::ui::colour::withAlpha(tealLight(), 0.09f * chamberGlow));
            canvas.circle(scCx - haloR, scCy - haloR, 2.0f * haloR);
        }

        if (snap.active) {
            float prevX = scCx, prevY = scCy;
            for (int i = 0; i < kTelemetryWavePts; ++i) {
                const float l = snap.outWaveL[static_cast<std::size_t>(i)];
                const float rr = snap.outWaveR[static_cast<std::size_t>(i)];
                const float mid = (l + rr) * 0.707f;
                const float side = (l - rr) * 0.707f;
                const float x = scCx + std::clamp(side * 2.4f, -1.0f, 1.0f) * scR * 0.92f;
                const float y = scCy - std::clamp(mid * 1.45f, -1.0f, 1.0f) * scR * 0.92f;
                if (i > 0) {
                    const float age = static_cast<float>(i) / static_cast<float>(kTelemetryWavePts - 1);
                    const unsigned col = hba::ui::colour::lerpArgb(tealLight(), ceriseLight(), age);
                    canvas.setColor(hba::ui::colour::withAlpha(col, 0.16f + 0.78f * age));
                    canvas.segment(prevX, prevY, x, y, ctx_.px(1.45f), true);
                }
                prevX = x;
                prevY = y;
            }
        } else {
            // Subtle idle chamber halo
            canvas.setColor(hba::ui::colour::withAlpha(tealLight(), 0.24f));
            canvas.circle(scCx - ctx_.px(3.0f), scCy - ctx_.px(3.0f), ctx_.px(6.0f));
        }

        // Right half: 12-Voice Constellation (4x3 grid) + Stereo Correlation bar
        const float vx0 = ctx_.px(136.0f);
        const float vw = std::max(40.0f, w - vx0 - ctx_.px(12.0f));
        const float vy0 = ctx_.px(32.0f);
        const float colStep = vw / 4.0f;
        const float rowStep = ctx_.px(21.0f);
        for (int vi = 0; vi < kMaxVoices; ++vi) {
            const auto& v = snap.voices[static_cast<std::size_t>(vi)];
            const float cx = vx0 + (static_cast<float>(vi % 4) + 0.5f) * colStep;
            const float cy = vy0 + static_cast<float>(vi / 4) * rowStep + ctx_.px(6.0f);
            const float env = v.active ? std::clamp(v.ampEnv, 0.0f, 1.0f) : 0.0f;
            if (env > 0.01f) {
                const float gr = ctx_.px(7.5f);
                canvas.setColor(hba::ui::colour::withAlpha(ceriseLight(), 0.28f * env));
                canvas.circle(cx - gr, cy - gr, 2.0f * gr);
            }
            const float dr = ctx_.px(3.4f);
            canvas.setColor(v.active ? hba::ui::colour::lerpArgb(tealLight(), ceriseLight(), env) : t.inkA(0.14f));
            canvas.circle(cx - dr, cy - dr, 2.0f * dr);
        }

        // Stereo Correlation bar at bottom right
        const float barY = h - ctx_.px(20.0f);
        caps(canvas, ctx_, "PHASE", vx0, barY - ctx_.px(12.0f), ctx_.px(9.0f), 0.50f, 7.2f);
        canvas.setColor(t.inkA(0.10f));
        canvas.roundedRectangle(vx0, barY, vw, ctx_.px(4.0f), ctx_.px(2.0f));
        const float corr = snap.active ? std::clamp(snap.stereoCorr, -1.0f, 1.0f) : 1.0f;
        const float corrU = 0.5f * (corr + 1.0f);
        const float dotX = vx0 + corrU * vw;
        canvas.setColor(corr >= 0.0f ? tealLight() : amberLight());
        canvas.circle(dotX - ctx_.px(3.0f), barY - ctx_.px(1.0f), ctx_.px(6.0f));

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent&) override {
        ctx_.hoverTip(*this, static_cast<int>(ParamId::tankMix),
                      "Live M/S stereo chamber bloom vectorscope and 12-voice polyphony lattice. Click to open Space.");
    }
    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        ctx_.hideTip();
        ctx_.setFocus(Focus::space);
    }

  private:
    Context& ctx_;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 5. 6-STATION NAVIGATION STRIP
// ============================================================================
class StationStrip final : public visage::Frame, public Live {
  public:
    explicit StationStrip(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr const char* kNames[kStationCount] = {"Exciter", "Waveguide", "Body & Formant",
                                                              "Space",   "Voicing",   "Morph & Gestures"};
        for (int i = 0; i < kStationCount; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    const bool active = (static_cast<int>(ctx_.focus) == i);
                    return std::string(kNames[i]) + " deck" + (active ? ", open" : "");
                },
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
        const float h = height();
        for (std::size_t i = 0; i < tabSpots_.size(); ++i) {
            const auto& tab = tabs_[i];
            if (tabSpots_[i])
                tabSpots_[i]->setBounds(tab.x, ctx_.px(2.0f), tab.w, h - ctx_.px(4.0f));
        }
    }

    void tick() override {
        Key k;
        k.add(static_cast<float>(ctx_.focus));
        k.add(static_cast<float>(hovered_));
        k.add(ctx_.model.get(ParamId::excModel));
        k.add(ctx_.model.get(ParamId::wgModel));
        k.add(ctx_.model.get(ParamId::bodyMaterial));
        k.add(ctx_.model.get(ParamId::tankMix));
        k.add(ctx_.model.get(ParamId::voiceMode));
        k.add(ctx_.model.get(ParamId::morph));
        k.add(ctx_.model.get(ParamId::freeEgMode));
        const float now = k.asFloat();
        if (now != drawnKey_) {
            drawnKey_ = now;
            for (auto& spot : tabSpots_)
                if (spot)
                    spot->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float h = height();
        layoutTabs();
        for (int i = 0; i < kStationCount; ++i) {
            const auto& tab = tabs_[static_cast<std::size_t>(i)];
            const bool active = (static_cast<int>(ctx_.focus) == i);
            const bool hov = (hovered_ == i);
            const std::string sub = summaryFor(i);
            const unsigned accent = (i == 2) ? tealLight() : ((i == 5) ? amberLight() : ceriseLight());

            if (active || hov) {
                canvas.setColor(active ? hba::ui::colour::withAlpha(accent, 0.13f) : t.inkA(0.05f));
                canvas.roundedRectangle(tab.x, ctx_.px(2.0f), tab.w, h - ctx_.px(4.0f), ctx_.px(5.0f));
            }
            caps(canvas, ctx_, tab.title, tab.x + ctx_.px(7.0f), ctx_.px(7.5f), ctx_.px(10.0f),
                 active ? 0.98f : (hov ? 0.85f : 0.60f), 8.2f, visage::Font::kLeft, 0.0f, active ? accent : t.ink);
            text(canvas, ctx_, sub, tab.x + ctx_.px(7.0f), ctx_.px(19.0f), tab.w - ctx_.px(10.0f), ctx_.px(13.0f), 9.2f,
                 active ? 0.78f : 0.42f);
            if (active) {
                canvas.setColor(accent);
                canvas.rectangle(tab.x + ctx_.px(6.0f), h - ctx_.px(2.5f), tab.w - ctx_.px(12.0f), ctx_.px(2.0f));
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        static constexpr std::array<std::string_view, kStationCount> kTabTips{
            "Click to open the Exciter deck page.",
            "Click to open the Resonator deck page.",
            "Click to open the Body and Formant deck page.",
            "Click to open the Space deck page.",
            "Click to open the Voicing and Envelopes deck page.",
            "Click to open the Morph and Free EG deck page.",
        };
        const int prev = hovered_;
        hovered_ = tabAt(e.position.x);
        if (hovered_ != prev)
            ctx_.leaveTip(*this);
        if (hovered_ >= 0 && hovered_ < kStationCount)
            ctx_.hoverTip(*this, -1, kTabTips[static_cast<std::size_t>(hovered_)]);
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = -1;
        ctx_.leaveTip(*this);
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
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
        const float gap = ctx_.px(4.5f);
        const float tabW = (w - static_cast<float>(kStationCount - 1) * gap) / static_cast<float>(kStationCount);
        static constexpr const char* kTitles[kStationCount] = {"EXCITER", "RESONATOR", "BODY·FORM",
                                                               "SPACE",   "VOICING",   "MORPH·EG"};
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
        if (i == 0)
            return std::string(choices::excModel[static_cast<std::size_t>(choiceOf(ctx_, ParamId::excModel))]);
        if (i == 1)
            return std::string(choices::wgModel[static_cast<std::size_t>(choiceOf(ctx_, ParamId::wgModel))]);
        if (i == 2)
            return std::string(choices::bodyMaterial[static_cast<std::size_t>(choiceOf(ctx_, ParamId::bodyMaterial))]);
        if (i == 3)
            return ctx_.model.format(ParamId::tankMix, ctx_.model.get(ParamId::tankMix));
        if (i == 4)
            return std::string(choices::voiceMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::voiceMode))]);
        char buf[24];
        std::snprintf(buf, sizeof buf, "M %.0f%%", static_cast<double>(ctx_.model.get(ParamId::morph) * 100.0f));
        return buf;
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
class StagePanel final : public Panel {
  public:
    explicit StagePanel(Context& ctx)
        : Panel(ctx), chamber_(add<ResonanceChamberCanvas>(ctx)), formant_(add<FormantFilterCanvas>(ctx)),
          modal_(add<ModalMaterialCard>(ctx)), bloom_(add<ChamberBloomCard>(ctx)), strip_(add<StationStrip>(ctx)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::free1), static_cast<int>(ModSource::free2),
                                    static_cast<int>(ModSource::morph), static_cast<int>(ModSource::modEnv),
                                    static_cast<int>(ModSource::vel), static_cast<int>(ModSource::key),
                                    static_cast<int>(ModSource::wheel), static_cast<int>(ModSource::pressure),
                                    static_cast<int>(ModSource::slide), hba::kit::kNoSource})) {}

    void resized() override {
        chamber_.setBounds(px(24.0f), px(12.0f), px(570.0f), px(346.0f));
        formant_.setBounds(px(610.0f), px(12.0f), px(646.0f), px(206.0f));
        modal_.setBounds(px(610.0f), px(228.0f), px(316.0f), px(130.0f));
        bloom_.setBounds(px(940.0f), px(228.0f), px(316.0f), px(130.0f));
        strip_.setBounds(px(24.0f), px(366.0f), px(604.0f), px(38.0f));
        const float sw = std::min(px(616.0f), sources_.contentWidth());
        sources_.setBounds(px(1256.0f) - sw, px(373.0f), sw, px(26.0f));
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    ResonanceChamberCanvas& chamber_;
    FormantFilterCanvas& formant_;
    ModalMaterialCard& modal_;
    ChamberBloomCard& bloom_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace vt::ui
