// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor Hero Stage (1280x411):
//   Left (x=24..640, y=12..354): 3D Perspective Wavefolder Pleat Manifold & Plasma Lissajous Chamber
//     (16-slice 3D GPU folded manifold reacting to live voice waveform, Fold Depth, Fold Bias, FM Index,
//      Vactrol glow & Accent surge; drag X=Fold Depth, Y=FM Index, Shift+X=Bias, wheel=Fold Model;
//      inline PLAY / HOLD / PING / SEQ / WAV / MIDI controls).
//   Right Top-Left (x=654..840, y=12..214): Glowing CdS Vactrol 292e Photocell Halo Ring
//     (dual-exponential fast flash + slow trap persistence glow; click to PING, drag Y=CdS Decay, wheel=LPG Mode).
//   Right Top-Right (x=850..1256, y=12..214): Live 48-Band Spectrum & Analytical Diode-Acid + LPG Response
//     (draggable A=Acid Cutoff/Res & L=LPG Offset/Bloom orbs, clickable Circuit Route & Acid Model).
//   Right Bottom (x=654..1256, y=224..354): Live Interactive 16/32-Step Polymetric Groove Ribbon
//     (dual chartreuse pitch playhead + cyan lock playhead; click toggles gate, drag Y=pitch, right-click cycles
//     Accent/Slide/Ratchet).
//   Bottom Strip (y=364..404): 6 station tabs on left + canonical hba::kit::SourceStrip on right.
#include "panels.h"

#include "vr/dsp_law.h"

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

namespace vr::ui {

namespace {

constexpr float kPi = 3.14159265f;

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

float dbToY(float db, float gy, float gh) {
    const float u = std::clamp((db - (-24.0f)) / (18.0f - (-24.0f)), 0.0f, 1.0f);
    return gy + (1.0f - u) * gh;
}

using TouchChip = hba::kit::TouchAudition::Chip;

struct StageDepthDrag {
    int slot = -1;
    int expectedSource = hba::kit::kNoSource;
    int expectedDest = -1;
    float startY = 0.0f;
    float startAmt = 0.0f;
    bool fresh = false;

    bool active() const noexcept { return slot >= 0; }

    bool begin(Context& ctx, ParamId pid, float py) {
        if (slot >= 0)
            return false;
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
        expectedSource = ctx.selectedSource;
        expectedDest = id;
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
        if (rt.source != expectedSource || rt.dest != expectedDest)
            return;
        const float sens = fine ? 0.0018f : 0.0065f;
        rt.amount = std::clamp(startAmt + (startY - py) * sens, -1.0f, 1.0f);
        ctx.model.setRoute(slot, rt);
    }

    void end(Context& ctx, bool cancelled) {
        if (slot < 0)
            return;
        auto rt = ctx.model.route(slot);
        const bool matches = (rt.source == expectedSource && rt.dest == expectedDest);
        if (matches) {
            if (cancelled) {
                if (fresh)
                    ctx.model.setRoute(slot, hba::kit::Route{});
                else {
                    rt.amount = startAmt;
                    ctx.model.setRoute(slot, rt);
                }
            } else if (std::abs(rt.amount) < 0.005f) {
                ctx.model.setRoute(slot, hba::kit::Route{});
            }
        }
        ctx.model.endMatrixEdit();
        slot = -1;
        expectedSource = hba::kit::kNoSource;
        expectedDest = -1;
    }
};

// ============================================================================
// 1. 3D PERSPECTIVE WAVEFOLDER PLEAT MANIFOLD & PLASMA LISSAJOUS STAGE
// ============================================================================
class PleatManifoldCanvas final : public visage::Frame, public Live {
  public:
    explicit PleatManifoldCanvas(Context& ctx)
        : ctx_(ctx), touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = 4, .chord = 2},
                            [this](bool on, int chord) { ctx_.model.setTouchPlay(on, 48, chord); }) {
        ctx_.live.push_back(this);
        for (int i = 0; i < 6; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    static constexpr const char* kChords[4] = {"Note", "Fifth", "Min 7", "Maj 7"};
                    if (i == 0)
                        return std::string("Touch Play, ") + (touch_.enabled() ? "on, " : "off, ") +
                               kChords[touch_.chord()];
                    if (i == 1)
                        return touch_.held() ? "Hold audition, on" : "Hold audition, off";
                    if (i == 2)
                        return "Ping Vactrol LPG";
                    if (i == 3)
                        return std::string("Sequencer mode, ") +
                               std::string(
                                   choices::seqMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::seqMode))]);
                    if (i == 4 && ctx_.model.bounceState() == BounceState::failed)
                        return "WAV failed. Retry bounce";
                    if (i == 4)
                        return ctx_.model.bounceState() == BounceState::ready ? "Drag WAV loop, ready"
                                                                              : "Bounce WAV loop";
                    return "Drag sequence MIDI clip";
                },
                [this, i]() { activateChipFromKeyboard(i); });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
        ctx_.modTargets.push_back(
            {this, static_cast<int>(ParamId::foldAmount), [this](float, float y) { return y > ctx_.px(34.0f); }});
    }

    ~PleatManifoldCanvas() override {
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
        if (pingFlash_ > 0.002f)
            pingFlash_ *= std::exp(-ctx_.dt * 9.0f);
        else
            pingFlash_ = 0.0f;

        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::foldModel));
        k.add(ctx_.model.get(ParamId::foldAmount));
        k.add(ctx_.model.get(ParamId::foldSym));
        k.add(ctx_.model.get(ParamId::fmIndex));
        k.add(ctx_.model.get(ParamId::xmodMode));
        k.add(ctx_.model.get(ParamId::oscShape));
        k.add(ctx_.model.get(ParamId::modRatio));
        k.add(ctx_.model.get(ParamId::modFine));
        k.add(ctx_.model.get(ParamId::modRatioLock));
        k.add(ctx_.model.get(ParamId::seqMode));
        k.add(ctx_.model.get(ParamId::touchPlay));
        k.add(static_cast<float>(ctx_.model.bounceState()));
        k.add(waitsForMidi() ? 1.0f : 0.0f);
        k.add(touch_.held() ? 1.0f : 0.0f);
        k.add(static_cast<float>(touch_.chord()));
        k.add(pingFlash_);
        if (snap.active) {
            k.add(snap.phaseSpin);
            k.add(snap.vactrolGlow);
            k.add(snap.accentSurge);
            k.add(snap.foldEnergy);
            k.add(static_cast<float>(snap.activeVoices));
        }
        const float now = k.asFloat();
        if (now != drawnKey_ || snap.active || pingFlash_ > 0.005f) {
            drawnKey_ = now;
            for (auto& sp : chipSpots_)
                if (sp)
                    sp->sync();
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

        // Deep obsidian studio bay with subtle top-lit radial glow
        canvas.setColor(0xff0a0b0fu);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const visage::Point unit = playedUnit();
        const float foldAmt = unit.x, fmIdx = unit.y;
        const float foldSym = snap.active ? std::clamp(snap.effectiveFoldSym, -1.0f, 1.0f)
                                          : std::clamp(played[ParamId::foldSym], -1.0f, 1.0f);
        const auto foldModel = static_cast<FoldModel>(played.choice(ParamId::foldModel));
        const float glow = std::clamp(std::max(snap.vactrolGlow, pingFlash_), 0.0f, 1.0f);
        const float acc = std::clamp(snap.accentSurge + pingFlash_ * 0.65f, 0.0f, 1.0f);
        const float energy = snap.active ? std::clamp(snap.foldEnergy, 0.0f, 1.0f) : 0.18f;
        const float spin = snap.active ? snap.phaseSpin : 0.0f;

        // Multi-layered soft volumetric photoluminescence behind the 3D manifold (zero hard disc border!)
        const float cx = w * 0.49f;
        const float cy = h * 0.56f;
        const float maxR = std::min(w, h) * (0.44f + 0.14f * glow);
        const unsigned auraCol = hba::ui::colour::lerpArgb(acidLight(), goldLight(), acc * 0.55f);
        for (int ring = 0; ring < 5; ++ring) {
            const float f = 1.0f - static_cast<float>(ring) * 0.17f;
            const float rr = maxR * f;
            const float a = (0.011f + 0.016f * glow) * (1.0f + 0.25f * static_cast<float>(ring));
            canvas.setColor(hba::ui::colour::withAlpha(auraCol, a));
            canvas.circle(cx - rr, cy - rr * 0.82f, rr * 2.0f);
        }
        for (int ring = 0; ring < 3; ++ring) {
            const float f = 0.62f - static_cast<float>(ring) * 0.16f;
            const float rr = maxR * f;
            const float a = (0.010f + 0.014f * foldAmt) * (1.0f + 0.2f * static_cast<float>(ring));
            canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), a));
            canvas.circle(cx - rr * 1.12f, cy - rr * 0.68f, rr * 2.0f);
        }

        // Header bar (32 px): model title + inline interactive chips
        const float headH = ctx_.px(kHeadH);
        hline(canvas, 0.0f, headH, w, ctx_.px(1.0f), t.inkA(0.08f));
        const std::string title =
            "3D PLEAT MANIFOLD  ·  " + upper(choices::foldModel[static_cast<std::size_t>(foldModel)]);
        caps(canvas, ctx_, title, ctx_.px(12.0f), ctx_.px(11.0f), ctx_.px(11.0f), 0.90f, 8.2f, visage::Font::kLeft,
             0.0f, acidLight());

        // Draw inline top-right action chips: PLAY / HOLD / PING / SEQ / WAV / MIDI
        layoutChips();
        const auto seqMode = static_cast<SeqMode>(choiceOf(ctx_, ParamId::seqMode));
        const auto bState = ctx_.model.bounceState();
        const std::array<std::string, 6> chipText{
            "PLAY",
            "HOLD",
            "PING",
            seqMode == SeqMode::off ? "SEQ"
                                    : (seqMode == SeqMode::seq ? "SEQ" : (seqMode == SeqMode::arp ? "ARP" : "LOCK")),
            bState == BounceState::rendering ? "..."
            : bState == BounceState::failed  ? "RETRY"
                                             : "WAV",
            waitsForMidi() ? "..." : "MIDI",
        };
        const std::array<bool, 6> chipOn{
            touch_.enabled(),
            touch_.held(),
            pingFlash_ > 0.08f,
            seqMode != SeqMode::off,
            bState == BounceState::ready,
            false,
        };
        const std::array<unsigned, 6> chipAccent{
            acidLight(), acidLight(), goldLight(), cyanLight(), acidLight(), cyanLight(),
        };
        for (int i = 0; i < 6; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            const bool on = chipOn[static_cast<std::size_t>(i)];
            const bool hov = (hoveredChip_ == i);
            const unsigned col = chipAccent[static_cast<std::size_t>(i)];
            canvas.setColor(on ? hba::ui::colour::withAlpha(col, 0.22f) : (hov ? t.inkA(0.10f) : t.inkA(0.045f)));
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(on ? hba::ui::colour::withAlpha(col, 0.72f) : t.inkA(hov ? 0.22f : 0.11f));
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), ctx_.px(0.85f));
            caps(canvas, ctx_, chipText[static_cast<std::size_t>(i)], c.x, c.y + ctx_.px(4.5f), ctx_.px(10.0f),
                 on ? 0.98f : (hov ? 0.88f : 0.68f), 7.2f, visage::Font::kCenter, c.w, on ? col : t.ink);
        }

        // 3D Projection Geometry inside the viewport (leaves clean margin above footer legend)
        const visage::Bounds graph = plot();
        const float vx = graph.x(), vy = graph.y(), vw = graph.width(), vh = graph.height();
        const float centerX = vx + vw * 0.50f;
        const float horizonY = vy + vh * 0.17f;
        const float floorSpanY = vh * 0.66f;
        const float camShear = foldSym * 0.11f;

        auto project = [&](float u, float yVal, float z01) -> visage::Point {
            // z01: 0 = far back, 1 = front hero crest; subtle 3D camera shear responds to Fold Bias!
            const float persp = 0.54f + 0.50f * z01;
            const float sx = centerX + (u + camShear * (1.0f - z01)) * (vw * 0.45f) * persp;
            const float baseY = horizonY + std::pow(z01, 1.15f) * floorSpanY;
            const float sy = baseY - yVal * (vh * 0.21f) * (0.56f + 0.46f * z01);
            return {sx, std::clamp(sy, vy + ctx_.px(2.0f), vy + vh - ctx_.px(2.0f))};
        };

        // Subtle top-left live harmonic status pill (Osc/X-Mod/Ratio/Voices) inside viewport
        {
            const auto oscSh = static_cast<OscShape>(played.choice(ParamId::oscShape));
            const auto xm = static_cast<XModMode>(played.choice(ParamId::xmodMode));
            const double mRatio = modFreqMultiplier(played[ParamId::modRatio], played[ParamId::modFine],
                                                    played.on(ParamId::modRatioLock));
            char hud[96];
            if (snap.active && snap.activeVoices > 0) {
                std::snprintf(hud, sizeof hud, "%s × %s %.2f×  ·  %dV",
                              upper(choices::oscShape[static_cast<std::size_t>(oscSh)]).c_str(),
                              upper(choices::xmodMode[static_cast<std::size_t>(xm)]).c_str(), mRatio,
                              snap.activeVoices);
            } else {
                std::snprintf(hud, sizeof hud, "%s × %s %.2f×",
                              upper(choices::oscShape[static_cast<std::size_t>(oscSh)]).c_str(),
                              upper(choices::xmodMode[static_cast<std::size_t>(xm)]).c_str(), mRatio);
            }
            const float pillW = ctx_.px(snap.active && snap.activeVoices > 0 ? 182.0f : 152.0f);
            const float pillH = ctx_.px(17.0f);
            const float pillX = ctx_.px(12.0f);
            const float pillY = headH + ctx_.px(8.0f);
            canvas.setColor(0xa60a0b0fu);
            canvas.roundedRectangle(pillX, pillY, pillW, pillH, ctx_.px(4.0f));
            canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.22f + 0.22f * glow));
            canvas.roundedRectangleBorder(pillX, pillY, pillW, pillH, ctx_.px(4.0f), ctx_.px(0.8f));
            caps(canvas, ctx_, hud, pillX + ctx_.px(6.0f), pillY + ctx_.px(3.5f), ctx_.px(9.5f), 0.84f, 6.8f,
                 visage::Font::kLeft, pillW - ctx_.px(12.0f), cyanLight());
        }

        // Perspective architectural grid floor beneath the 3D manifold
        for (int gx = -4; gx <= 4; ++gx) {
            const float u = static_cast<float>(gx) * 0.25f;
            const auto pBack = project(u, -0.82f, 0.02f);
            const auto pFront = project(u, -0.82f, 1.0f);
            canvas.setColor(t.inkA(gx == 0 ? 0.10f : 0.055f));
            canvas.segment(pBack.x, pBack.y, pFront.x, pFront.y, ctx_.px(0.8f), true);
        }
        for (int gz = 0; gz < 5; ++gz) {
            const float z = static_cast<float>(gz) / 4.0f;
            const auto pL = project(-1.0f, -0.82f, z);
            const auto pR = project(+1.0f, -0.82f, z);
            canvas.setColor(t.inkA(0.045f + 0.045f * z));
            canvas.segment(pL.x, pL.y, pR.x, pR.y, ctx_.px(0.8f), true);
        }

        // Compute 16 depth slices x 56 horizontal points of the true analytical ADAA2 wavefolder manifold!
        constexpr int kSlices = 15;
        constexpr int kCols = 56;
        std::array<std::array<visage::Point, kCols>, kSlices> mesh{};

        const double baseDrive = law::foldDriveGain(foldAmt);
        const double baseBias = law::foldBiasOffset(foldSym);
        const double biasLevel = law::foldTransfer(foldModel, baseBias);

        for (int s = 0; s < kSlices; ++s) {
            const float z = static_cast<float>(s) / static_cast<float>(kSlices - 1);
            // Depth axis sweeps local fold intensity & FM phase ripple so the 3D topology physically pleats!
            const double sliceDrive = baseDrive * (0.42 + 0.72 * static_cast<double>(z));
            const double slicePhase = static_cast<double>(spin) * (0.7 + 0.5 * z) + static_cast<double>(z) * 1.45;
            for (int c = 0; c < kCols; ++c) {
                const float colT = static_cast<float>(c) / static_cast<float>(kCols - 1);
                const float u = colT * 2.0f - 1.0f;
                const double theta = static_cast<double>(colT) * 2.0 * law::kPi;
                // FM phase modulation ripples the carrier surface
                const double fmRipple = std::sin(theta * 2.0 + slicePhase) * static_cast<double>(fmIdx) * 1.65;
                const double carrier = std::sin(theta + fmRipple);
                double folded = law::foldTransfer(foldModel, carrier * sliceDrive + baseBias) - biasLevel;

                // Blend live post-wavefolder audio waveform directly onto the front slices!
                if (snap.active) {
                    const int wIdx = static_cast<int>(colT * static_cast<float>(kTelemetryWavePts - 1));
                    const double liveW = static_cast<double>(snap.foldWave[static_cast<std::size_t>(wIdx)]);
                    const double liveBlend =
                        (0.18 + 0.62 * static_cast<double>(z)) * (0.35 + 0.65 * static_cast<double>(glow));
                    folded = folded * (1.0 - liveBlend * 0.55) + liveW * liveBlend * 0.95;
                }
                // Soft Hann window taper at outer X edges so the 3D manifold floats cleanly in space
                const float edgeEnv = 0.25f + 0.75f * std::sin(kPi * colT);
                const float yVal =
                    static_cast<float>(std::clamp(folded, -1.45, 1.45)) * edgeEnv * (0.72f + 0.35f * energy);
                mesh[static_cast<std::size_t>(s)][static_cast<std::size_t>(c)] = project(u, yVal, z);
            }
        }

        // Draw subtle longitudinal 3D wireframe ribs connecting slices (gives immediate spatial depth!)
        for (int c = 2; c < kCols - 2; c += 5) {
            for (int s = 0; s < kSlices - 1; ++s) {
                const float z = static_cast<float>(s) / static_cast<float>(kSlices - 1);
                const auto p0 = mesh[static_cast<std::size_t>(s)][static_cast<std::size_t>(c)];
                const auto p1 = mesh[static_cast<std::size_t>(s + 1)][static_cast<std::size_t>(c)];
                const unsigned ribCol = pleatColor(z, energy, acc * 0.4f);
                canvas.setColor(hba::ui::colour::withAlpha(ribCol, 0.08f + 0.16f * z));
                canvas.segment(p0.x, p0.y, p1.x, p1.y, ctx_.px(0.85f), true);
            }
        }

        // Draw all 15 depth slices back-to-front with volumetric glow on front crests
        for (int s = 0; s < kSlices; ++s) {
            const float z = static_cast<float>(s) / static_cast<float>(kSlices - 1);
            const bool isHero = (s == kSlices - 1);
            const unsigned col = pleatColor(z, energy + glow * 0.45f, acc);

            // Multi-pass bloom under front 4 slices!
            if (s >= kSlices - 4) {
                const float bloomW = ctx_.px(isHero ? (6.8f + 3.5f * glow) : 3.6f);
                const float bloomA = isHero ? (0.18f + 0.22f * glow) : (0.07f + 0.08f * glow);
                canvas.setColor(hba::ui::colour::withAlpha(col, bloomA));
                for (int c = 0; c < kCols - 1; ++c) {
                    const auto p0 = mesh[static_cast<std::size_t>(s)][static_cast<std::size_t>(c)];
                    const auto p1 = mesh[static_cast<std::size_t>(s)][static_cast<std::size_t>(c + 1)];
                    canvas.segment(p0.x, p0.y, p1.x, p1.y, bloomW, true);
                }
            }

            // Crisp core filament line
            const float strokeW = ctx_.px(isHero ? 2.15f : (0.85f + 0.80f * z));
            const float alpha = isHero ? 0.98f : (0.16f + 0.68f * std::pow(z, 1.35f));
            canvas.setColor(hba::ui::colour::withAlpha(col, alpha));
            for (int c = 0; c < kCols - 1; ++c) {
                const auto p0 = mesh[static_cast<std::size_t>(s)][static_cast<std::size_t>(c)];
                const auto p1 = mesh[static_cast<std::size_t>(s)][static_cast<std::size_t>(c + 1)];
                canvas.segment(p0.x, p0.y, p1.x, p1.y, strokeW, true);
            }

            // White-hot incandescent highlight along the very front ridge when vactrol is glowing
            if (isHero && glow > 0.15f) {
                canvas.setColor(hba::ui::colour::withAlpha(0xffffffffu, 0.28f + 0.45f * glow));
                for (int c = 0; c < kCols - 1; ++c) {
                    const auto p0 = mesh[static_cast<std::size_t>(s)][static_cast<std::size_t>(c)];
                    const auto p1 = mesh[static_cast<std::size_t>(s)][static_cast<std::size_t>(c + 1)];
                    canvas.segment(p0.x, p0.y, p1.x, p1.y, ctx_.px(0.95f), true);
                }
            }
        }

        // Floating Harmonic Phase-Portrait Lissajous Orbit in top-right of the 3D bay
        {
            const float lx = w - ctx_.px(50.0f);
            const float ly = headH + ctx_.px(42.0f);
            const float lr = ctx_.px(25.0f);
            canvas.setColor(0xb00a0b0fu);
            canvas.circle(lx - lr, ly - lr, lr * 2.0f);
            canvas.setColor(t.inkA(0.10f));
            canvas.ring(lx - lr, ly - lr, lr * 2.0f, ctx_.px(0.9f));
            const unsigned lCol = hba::ui::colour::lerpArgb(cyanLight(), acidLight(), 0.35f + 0.35f * glow);
            float ox = lx, oy = ly;
            constexpr int kLiss = 56;
            for (int pass = 0; pass < 2; ++pass) {
                canvas.setColor(hba::ui::colour::withAlpha(lCol, pass == 0 ? (snap.active ? 0.26f : 0.12f)
                                                                           : (snap.active ? 0.88f : 0.36f)));
                const float lw = ctx_.px(pass == 0 ? 3.2f : 1.3f);
                for (int i = 0; i < kLiss; ++i) {
                    const float frac = static_cast<float>(i) / static_cast<float>(kLiss - 1);
                    float pxPt = 0.0f, pyPt = 0.0f;
                    if (snap.active) {
                        const int idx = (i * (kTelemetryWavePts - 1)) / (kLiss - 1);
                        const int qIdx = (idx + kTelemetryWavePts / 4) % kTelemetryWavePts;
                        const float f0 = snap.foldWave[static_cast<std::size_t>(idx)];
                        const float fq = snap.foldWave[static_cast<std::size_t>(qIdx)];
                        const float sDiff = (snap.outWaveL[static_cast<std::size_t>(idx)] -
                                             snap.outWaveR[static_cast<std::size_t>(idx)]);
                        const float rx = std::clamp(f0 * 0.78f + sDiff * 0.35f, -1.0f, 1.0f);
                        const float ry =
                            std::clamp(fq * 0.78f + snap.outWaveL[static_cast<std::size_t>(idx)] * 0.25f, -1.0f, 1.0f);
                        pxPt = lx + rx * lr * 0.86f;
                        pyPt = ly - ry * lr * 0.86f;
                    } else {
                        const float ang = frac * 2.0f * kPi;
                        pxPt = lx + std::sin(ang * (1.0f + foldAmt * 2.0f)) * lr * 0.68f;
                        pyPt = ly - std::cos(ang * (2.0f + fmIdx * 2.0f)) * lr * 0.68f;
                    }
                    if (i > 0)
                        canvas.segment(ox, oy, pxPt, pyPt, lw, true);
                    ox = pxPt;
                    oy = pyPt;
                }
            }
        }

        // Interactive Draggable Crosshair Orb (X = Fold Depth, Y = FM Index)
        {
            const float orbX = vx + foldAmt * vw;
            const float orbY = vy + (1.0f - fmIdx) * vh;
            const float outerR = ctx_.px(12.0f + 5.0f * glow);
            const float coreR = ctx_.px(4.8f);
            const unsigned orbCol = touch_.enabled() ? goldLight() : acidLight();
            canvas.setColor(hba::ui::colour::withAlpha(orbCol, 0.16f + 0.14f * glow));
            canvas.circle(orbX - outerR, orbY - outerR, outerR * 2.0f);
            canvas.setColor(hba::ui::colour::withAlpha(orbCol, 0.75f));
            canvas.ring(orbX - ctx_.px(kOrbR), orbY - ctx_.px(kOrbR), ctx_.px(2.0f * kOrbR), ctx_.px(1.2f));
            canvas.setColor(0xffffffffu);
            canvas.circle(orbX - coreR, orbY - coreR, coreR * 2.0f);
        }

        // Clean bottom telemetry footer bar with frosted dark scrim (zero overlap!)
        const float footH = ctx_.px(24.0f);
        canvas.setColor(0xd80a0b0fu);
        canvas.rectangle(ctx_.px(1.0f), h - footH, w - ctx_.px(2.0f), footH - ctx_.px(1.0f));
        hline(canvas, 0.0f, h - footH, w, ctx_.px(0.8f), t.inkA(0.06f));
        const float footY = h - ctx_.px(17.0f);
        char footer[128];
        std::snprintf(footer, sizeof footer, "FOLD %.0f%%  ·  FM %.0f%%  ·  BIAS %+.0f%%  ·  %s",
                      static_cast<double>(foldAmt * 100.0f), static_cast<double>(fmIdx * 100.0f),
                      static_cast<double>(foldSym * 100.0f),
                      touch_.enabled() ? "TOUCH PLAY ON · DRAG FOLD × FM · WHEEL PLAY FOR CHORD"
                                       : "DRAG FOLD × FM · SHIFT BIAS · WHEEL MODEL");
        caps(canvas, ctx_, footer, ctx_.px(12.0f), footY, ctx_.px(10.0f), 0.68f, 7.2f, visage::Font::kLeft,
             w - ctx_.px(24.0f), t.ink);

        // Crisp obsidian frame border
        canvas.setColor(hba::ui::colour::withAlpha(acidLight(), 0.14f + 0.20f * glow));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        layoutChips();
        const int hit = chipAt(e.position.x, e.position.y);
        if (hit != hoveredChip_) {
            hoveredChip_ = hit;
            ctx_.leaveTip(*this);
            if (hit == 4 && ctx_.model.bounceState() == BounceState::idle) {
                ctx_.model.prepareWavBounce(false);
            }
            redraw();
        }
        if (hit >= 0) {
            static constexpr std::array<std::string_view, 6> kTips{
                "Toggle Touch Play to audition while dragging Fold Depth and FM Index; Shift-click or scroll for "
                "chord.",
                "Latch and hold an audition chord while sculpting parameters; Shift-click or scroll for chord.",
                "Trigger a manual West Coast LED strike into the CdS vactrol cell.",
                "Cycle Sequencer mode: Off, 32-Step Seq, Arp, or Arp+Lock.",
                "Click to bounce or drag a tempo-locked stereo WAV loop into your DAW.",
                "Drag the live 32-step polymetric pattern as a MIDI clip into your DAW.",
            };
            ctx_.hoverTip(*this, -1, kTips[static_cast<std::size_t>(hit)]);
        } else if (e.position.y > ctx_.px(34.0f)) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::foldAmount),
                          "Drag X for Fold Depth, Y for FM Index, Shift+X for Bias, or scroll to change Fold Model.");
        } else {
            ctx_.leaveTip(*this);
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hoveredChip_ != -1) {
            hoveredChip_ = -1;
            redraw();
        }
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        if (dragging_ || depthDrag_.active() || wavPressed_ || midiPressed_)
            return;
        layoutChips();
        const int hit = chipAt(e.position.x, e.position.y);
        if (hit >= 0) {
            if (hit == 0 || hit == 1) {
                touch_.chipDown(hit == 0 ? TouchChip::play : TouchChip::hold, e, ctx_, *this);
                return;
            }
            if (!e.isLeftButton())
                return;
            if (hit == 4) {
                wavPressed_ = true;
                wavDragged_ = false;
                filePressAt_ = e.position;
                if (ctx_.model.bounceState() == BounceState::idle)
                    ctx_.model.prepareWavBounce(false);
                redraw();
                return;
            }
            if (hit == 5) {
                midiPressed_ = true;
                midiDragged_ = false;
                filePressAt_ = e.position;
                ctx_.model.prepareMidi();
                redraw();
                return;
            }
            activateChipFromKeyboard(hit);
            return;
        }

        if (e.shouldTriggerPopup()) {
            if (e.isShiftDown())
                return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::foldSym), e.position);
            return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(ParamId::foldAmount),
                                          static_cast<int>(ParamId::fmIndex), e.position);
        }
        if (!e.isLeftButton())
            return;
        if (!takesPress(e.position))
            return;

        if (e.isAltDown()) {
            depthDrag_.begin(ctx_, ParamId::foldAmount, e.position.y);
            return;
        }

        dragShift_ = e.isShiftDown();
        dragging_ = true;
        if (dragShift_) {
            startValA_ = ctx_.model.get(ParamId::foldSym);
            ctx_.model.begin(ParamId::foldSym);
        } else {
            startValA_ = ctx_.model.get(ParamId::foldAmount);
            startValB_ = ctx_.model.get(ParamId::fmIndex);
            ctx_.model.beginPair(ParamId::foldAmount, ParamId::fmIndex);
        }
        applyDrag(e.position.x, e.position.y);
        touch_.press();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (wavPressed_) {
            if (!wavDragged_ && ctx_.model.bounceState() == BounceState::ready &&
                std::hypot(e.position.x - filePressAt_.x, e.position.y - filePressAt_.y) >= ctx_.px(4.5f)) {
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
        if (midiPressed_) {
            if (!midiDragged_ && ctx_.model.midiReady() &&
                std::hypot(e.position.x - filePressAt_.x, e.position.y - filePressAt_.y) >= ctx_.px(4.5f)) {
                midiDragged_ = true;
                midiPressed_ = false;
                redraw();
#if defined(__linux__)
                hba::ui::releasePointerForFileDrag(*this, e);
#endif
                ctx_.model.startMidiDrag();
            }
            return;
        }
        if (depthDrag_.active()) {
            depthDrag_.drag(ctx_, e.position.y, e.isShiftDown());
            return;
        }
        if (dragging_)
            applyDrag(e.position.x, e.position.y);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        touch_.mouseUp(e);
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (wavPressed_) {
            const bool click = !wavDragged_ && !e.isCancelled() && chipAt(e.position.x, e.position.y) == 4;
            wavPressed_ = false;
            wavDragged_ = false;
            if (click)
                ctx_.model.prepareWavBounce(true);
            redraw();
            return;
        }
        if (midiPressed_) {
            midiPressed_ = false;
            midiDragged_ = false;
            redraw();
            return;
        }
        endActiveDrag(e.isCancelled());
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (dragging_ || depthDrag_.active())
            return true;
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        layoutChips();
        if (const int chip = chipAt(e.position.x, e.position.y); chip == 0 || chip == 1) {
            if (touch_.wheel(e.wheel_delta_y))
                redraw();
            return true;
        }
        wheelAccum_ += e.wheel_delta_y;
        const int steps = static_cast<int>(std::trunc(wheelAccum_));
        if (steps == 0)
            return true;
        wheelAccum_ -= static_cast<float>(steps);
        const int cur = choiceOf(ctx_, ParamId::foldModel);
        const int count = static_cast<int>(choices::foldModel.size());
        const int next = ((cur - steps) % count + count) % count;
        if (next != cur) {
            ctx_.model.beginNudge(ParamId::foldModel);
            ctx_.model.set(ParamId::foldModel, static_cast<float>(next));
            ctx_.model.end(ParamId::foldModel);
        }
        return true;
    }

  private:
    struct Chip {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    bool waitsForMidi() const { return midiPressed_ && !ctx_.model.midiReady(); }

    void layoutChips() {
        const float ch = ctx_.px(20.0f);
        const float cy = ctx_.px(6.0f);
        const float gap = ctx_.px(4.0f);
        const std::array<float, 6> widths{42.0f, 44.0f, 42.0f, 42.0f, 40.0f, 42.0f};
        float right = width() - ctx_.px(8.0f);
        for (int i = 5; i >= 0; --i) {
            const float cw = ctx_.px(widths[static_cast<std::size_t>(i)]);
            right -= cw;
            chips_[static_cast<std::size_t>(i)] = {right, cy, cw, ch};
            right -= gap;
        }
    }

    int chipAt(float px, float py) const {
        for (int i = 0; i < 6; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (px >= c.x && px <= c.x + c.w && py >= c.y && py <= c.y + c.h)
                return i;
        }
        return -1;
    }

    void activateChipFromKeyboard(int idx) {
        if (idx == 0) {
            touch_.togglePlay();
        } else if (idx == 1) {
            touch_.toggleHold();
        } else if (idx == 2) {
            pingFlash_ = 1.0f;
            ctx_.model.triggerPing(1.0f);
        } else if (idx == 3) {
            const int cur = choiceOf(ctx_, ParamId::seqMode);
            const int next = (cur + 1) % static_cast<int>(choices::seqMode.size());
            ctx_.model.begin(ParamId::seqMode);
            ctx_.model.set(ParamId::seqMode, static_cast<float>(next));
            ctx_.model.end(ParamId::seqMode);
        } else if (idx == 4) {
            ctx_.model.prepareWavBounce(true);
        }
        // Chip 5 (MIDI) is a pointer drag-out control only; keyboard activation never starts an OS drag.
        redraw();
    }

    static constexpr float kHeadH = 32.0f, kOrbR = 8.5f;

    visage::Bounds plot() const {
        const float headH = ctx_.px(kHeadH);
        return {ctx_.px(16.0f), headH + ctx_.px(10.0f), std::max(1.0f, width() - ctx_.px(32.0f)),
                std::max(1.0f, height() - headH - ctx_.px(42.0f))};
    }

    // Fold and FM as they play: what the orb shows.
    visage::Point playedUnit() const {
        const auto& snap = ctx_.model.visuals();
        const Params played = ctx_.model.playedParams();
        return {std::clamp(snap.active ? snap.effectiveFoldAmount : played[ParamId::foldAmount], 0.0f, 1.0f),
                std::clamp(snap.active ? snap.effectiveFmIndex : played[ParamId::fmIndex], 0.0f, 1.0f)};
    }

    // In the plot, or on the part of the orb drawn past its edge.
    bool takesPress(visage::Point at) const {
        const visage::Bounds graph = plot();
        const visage::Point unit = playedUnit();
        const float x = graph.x() + unit.x * graph.width(), y = graph.y() + (1.0f - unit.y) * graph.height();
        return graph.contains(at) || std::hypot(at.x - x, at.y - y) <= ctx_.px(kOrbR);
    }

    void applyDrag(float px, float py) {
        const visage::Bounds graph = plot();
        const float ux = std::clamp((px - graph.x()) / graph.width(), 0.0f, 1.0f);
        const float uy = std::clamp(1.0f - (py - graph.y()) / graph.height(), 0.0f, 1.0f);
        if (dragShift_) {
            ctx_.model.set(ParamId::foldSym, ctx_.model.throughRoutes(ParamId::foldSym, ux * 2.0f - 1.0f));
        } else {
            ctx_.model.set(ParamId::foldAmount, ctx_.model.throughRoutes(ParamId::foldAmount, ux));
            ctx_.model.set(ParamId::fmIndex, ctx_.model.throughRoutes(ParamId::fmIndex, uy));
        }
    }

    void endActiveDrag(bool cancelled) {
        if (depthDrag_.active())
            depthDrag_.end(ctx_, cancelled);
        wavPressed_ = false;
        wavDragged_ = false;
        midiPressed_ = false;
        midiDragged_ = false;
        if (dragging_) {
            dragging_ = false;
            if (dragShift_) {
                if (cancelled)
                    ctx_.model.set(ParamId::foldSym, startValA_);
                ctx_.model.end(ParamId::foldSym);
            } else {
                if (cancelled) {
                    ctx_.model.set(ParamId::foldAmount, startValA_);
                    ctx_.model.set(ParamId::fmIndex, startValB_);
                }
                ctx_.model.endPair(ParamId::foldAmount, ParamId::fmIndex);
            }
        }
    }

    Context& ctx_;
    hba::kit::TouchAudition touch_;
    std::array<Chip, 6> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 6> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    StageDepthDrag depthDrag_{};
    int hoveredChip_ = -1;
    bool dragging_ = false;
    bool dragShift_ = false;
    bool wavPressed_ = false;
    bool wavDragged_ = false;
    bool midiPressed_ = false;
    bool midiDragged_ = false;
    visage::Point filePressAt_{};
    float startValA_ = 0.0f;
    float startValB_ = 0.0f;
    float wheelAccum_ = 0.0f;
    float pingFlash_ = 0.0f;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 2. GLOWING CdS VACTROL 292e PHOTOCELL HALO RING (CLICK TO PING!)
// ============================================================================
class VactrolHaloCard final : public visage::Frame, public Live {
  public:
    explicit VactrolHaloCard(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        ctx_.modTargets.push_back({this, static_cast<int>(ParamId::lpgDecay), [](float, float) { return true; }});
    }

    ~VactrolHaloCard() override {
        endDrag(true);
        ctx_.eraseModTargets(this);
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (shockwave_ > 0.001f) {
            shockwave_ += ctx_.dt * 3.9f;
            if (shockwave_ >= 1.0f)
                shockwave_ = 0.0f;
        }
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::lpgMode));
        k.add(ctx_.model.get(ParamId::lpgCutoff));
        k.add(ctx_.model.get(ParamId::lpgDecay));
        k.add(ctx_.model.get(ParamId::lpgRes));
        k.add(ctx_.model.get(ParamId::lpgDamp));
        k.add(shockwave_);
        if (snap.active) {
            k.add(snap.vactrolGlow);
            k.add(snap.vactrolFast);
            k.add(snap.vactrolSlow);
        }
        const float now = k.asFloat();
        if (now != drawnKey_ || snap.active || shockwave_ > 0.001f) {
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

        canvas.setColor(0xff0a0b0fu);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const auto mode = static_cast<LpgMode>(played.choice(ParamId::lpgMode));
        const float gFast = snap.active ? std::clamp(snap.vactrolFast, 0.0f, 1.0f) : 0.25f;
        const float gSlow = snap.active ? std::clamp(snap.vactrolSlow, 0.0f, 1.0f) : 0.35f;
        const float glow =
            std::clamp(std::max(snap.vactrolGlow, (shockwave_ > 0.0f ? (1.0f - shockwave_) : 0.0f)), 0.0f, 1.0f);
        const float lpgHz = snap.active ? snap.effectiveLpgHz : played[ParamId::lpgCutoff];

        // Header + clickable LPG Mode pill
        caps(canvas, ctx_, "CdS VACTROL", ctx_.px(10.0f), ctx_.px(9.0f), ctx_.px(10.0f), 0.78f, 7.6f,
             visage::Font::kLeft, 0.0f, acidLight());
        layoutModeRect();
        canvas.setColor(t.inkA(0.06f));
        canvas.roundedRectangle(modeRect_.x, modeRect_.y, modeRect_.w, modeRect_.h, ctx_.px(3.5f));
        canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.44f));
        canvas.roundedRectangleBorder(modeRect_.x, modeRect_.y, modeRect_.w, modeRect_.h, ctx_.px(3.5f), ctx_.px(0.8f));
        caps(canvas, ctx_, upper(choices::lpgMode[static_cast<std::size_t>(mode)]), modeRect_.x,
             modeRect_.y + ctx_.px(3.5f), ctx_.px(9.5f), 0.92f, 6.8f, visage::Font::kCenter, modeRect_.w, cyanLight());

        // Photocell center
        const float cx = w * 0.5f;
        const float cy = h * 0.52f;
        const float baseR = std::min(w, h) * 0.31f;

        // Subtle optical bezel graduation ticks (12 radial marks around the photocell housing)
        for (int ti = 0; ti < 12; ++ti) {
            const float ang = static_cast<float>(ti) * (2.0f * kPi / 12.0f);
            const float r0 = baseR * 1.18f;
            const float r1 = baseR * ((ti % 3 == 0) ? 1.30f : 1.25f);
            canvas.setColor(t.inkA(ti % 3 == 0 ? 0.16f : 0.08f));
            canvas.segment(cx + std::cos(ang) * r0, cy + std::sin(ang) * r0, cx + std::cos(ang) * r1,
                           cy + std::sin(ang) * r1, ctx_.px(0.9f), true);
        }

        // 1. Expanding optical shockwave on manual PING!
        if (shockwave_ > 0.001f) {
            const float swR = baseR * (0.70f + 0.95f * shockwave_);
            canvas.setColor(hba::ui::colour::withAlpha(acidLight(), (1.0f - shockwave_) * 0.65f));
            canvas.ring(cx - swR, cy - swR, swR * 2.0f, ctx_.px(2.4f * (1.0f - shockwave_ * 0.6f)));
        }

        // 2. Slow-trap CdS persistence outer aura (warm photoluminescent amber-gold!)
        const float slowR = baseR * (1.06f + 0.22f * gSlow);
        canvas.setColor(hba::ui::colour::withAlpha(goldLight(), 0.05f + 0.20f * gSlow));
        canvas.circle(cx - slowR, cy - slowR, slowR * 2.0f);
        canvas.setColor(hba::ui::colour::withAlpha(goldLight(), 0.24f + 0.58f * gSlow));
        canvas.ring(cx - baseR * 1.05f, cy - baseR * 1.05f, baseR * 2.10f, ctx_.px(1.6f + 1.6f * gSlow));

        // 3. Fast LED strike halo ring (incandescent acid chartreuse)
        const float fastR = baseR * (0.82f + 0.14f * gFast);
        canvas.setColor(hba::ui::colour::withAlpha(acidLight(), 0.10f + 0.34f * gFast));
        canvas.circle(cx - fastR, cy - fastR, fastR * 2.0f);
        canvas.setColor(hba::ui::colour::withAlpha(acidLight(), 0.38f + 0.60f * glow));
        canvas.ring(cx - baseR * 0.80f, cy - baseR * 0.80f, baseR * 1.60f, ctx_.px(2.6f + 2.2f * gFast));

        // 4. Cadmium-Sulfide serpentine photoresistor trace inside the optical cell!
        const float cellR = baseR * 0.56f;
        canvas.setColor(0xff08090cu);
        canvas.circle(cx - cellR, cy - cellR, cellR * 2.0f);
        const unsigned serpCol = hba::ui::colour::lerpArgb(acidLight(), 0xffffffffu, glow * 0.55f);
        canvas.setColor(hba::ui::colour::withAlpha(serpCol, 0.35f + 0.62f * glow));
        constexpr int kZig = 6;
        for (int i = 0; i < kZig; ++i) {
            const float f0 = (static_cast<float>(i) / static_cast<float>(kZig - 1)) * 2.0f - 1.0f;
            const float y = cy + f0 * cellR * 0.62f;
            const float halfX = std::sqrt(std::max(0.05f, 1.0f - f0 * f0 * 0.65f)) * cellR * 0.72f;
            canvas.segment(cx - halfX, y, cx + halfX, y, ctx_.px(1.75f), true);
            if (i + 1 < kZig) {
                const float f1 = (static_cast<float>(i + 1) / static_cast<float>(kZig - 1)) * 2.0f - 1.0f;
                const float yNext = cy + f1 * cellR * 0.62f;
                const float sideX = (i & 1) ? (cx - halfX) : (cx + halfX);
                canvas.segment(sideX, y, sideX, yNext, ctx_.px(1.5f), true);
            }
        }

        // Bottom live telemetry readout
        char sub[64];
        if (lpgHz >= 1000.0f)
            std::snprintf(sub, sizeof sub, "%.1f kHz  ·  %.0f ms", static_cast<double>(lpgHz * 0.001f),
                          static_cast<double>(played[ParamId::lpgDecay]));
        else
            std::snprintf(sub, sizeof sub, "%.0f Hz  ·  %.0f ms", static_cast<double>(lpgHz),
                          static_cast<double>(played[ParamId::lpgDecay]));
        tabular(canvas, ctx_, sub, ctx_.px(8.0f), h - ctx_.px(29.0f), ctx_.px(12.0f), 9.4f, 0.85f, Weight::regular,
                visage::Font::kCenter, w - ctx_.px(16.0f));
        caps(canvas, ctx_, "CLICK PING · DRAG DECAY", ctx_.px(6.0f), h - ctx_.px(14.0f), ctx_.px(9.5f), 0.48f, 6.6f,
             visage::Font::kCenter, w - ctx_.px(12.0f), t.ink);

        canvas.setColor(hba::ui::colour::withAlpha(acidLight(), 0.14f + 0.30f * glow));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent&) override {
        ctx_.hoverTip(*this, static_cast<int>(ParamId::lpgDecay),
                      "Click to PING the CdS vactrol cell, drag vertically for decay time, or scroll for LPG mode.");
    }

    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }

    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        if (pressed_)
            return;
        layoutModeRect();
        const bool mode = e.position.x >= modeRect_.x && e.position.x <= modeRect_.x + modeRect_.w &&
                          e.position.y >= modeRect_.y && e.position.y <= modeRect_.y + modeRect_.h;
        if (e.shouldTriggerPopup())
            return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(mode ? ParamId::lpgMode : ParamId::lpgDecay),
                                             e.position);
        if (!e.isLeftButton())
            return;
        if (mode) {
            const int cur = choiceOf(ctx_, ParamId::lpgMode);
            const int next = (cur + 1) % static_cast<int>(choices::lpgMode.size());
            ctx_.model.begin(ParamId::lpgMode);
            ctx_.model.set(ParamId::lpgMode, static_cast<float>(next));
            ctx_.model.end(ParamId::lpgMode);
            return;
        }
        shockwave_ = 0.02f;
        ctx_.model.triggerPing(1.0f);
        pressed_ = true;
        dragging_ = false;
        startY_ = e.position.y;
        startNorm_ = toNormalized(spec(ParamId::lpgDecay), ctx_.model.get(ParamId::lpgDecay));
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!pressed_)
            return;
        const float dyPx = startY_ - e.position.y;
        if (!dragging_) {
            if (std::abs(dyPx) < ctx_.px(3.0f))
                return;
            dragging_ = true;
            ctx_.model.begin(ParamId::lpgDecay);
        }
        const float spanPx = std::max(1.0f, ctx_.px(e.isShiftDown() ? 660.0f : 220.0f));
        const float n = std::clamp(startNorm_ + dyPx / spanPx, 0.0f, 1.0f);
        ctx_.model.set(ParamId::lpgDecay, fromNormalized(spec(ParamId::lpgDecay), n));
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        endDrag(e.isCancelled());
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (dragging_)
            return true;
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        wheelAccum_ += e.wheel_delta_y;
        const int steps = static_cast<int>(std::trunc(wheelAccum_));
        if (steps == 0)
            return true;
        wheelAccum_ -= static_cast<float>(steps);
        const int cur = choiceOf(ctx_, ParamId::lpgMode);
        const int count = static_cast<int>(choices::lpgMode.size());
        const int next = ((cur - steps) % count + count) % count;
        if (next != cur) {
            ctx_.model.beginNudge(ParamId::lpgMode);
            ctx_.model.set(ParamId::lpgMode, static_cast<float>(next));
            ctx_.model.end(ParamId::lpgMode);
        }
        return true;
    }

  private:
    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    void layoutModeRect() {
        const float mw = ctx_.px(48.0f);
        const float mh = ctx_.px(16.0f);
        modeRect_ = {width() - mw - ctx_.px(8.0f), ctx_.px(5.5f), mw, mh};
    }

    void endDrag(bool cancelled) {
        pressed_ = false;
        if (dragging_) {
            dragging_ = false;
            if (cancelled)
                ctx_.model.set(ParamId::lpgDecay, fromNormalized(spec(ParamId::lpgDecay), startNorm_));
            ctx_.model.end(ParamId::lpgDecay);
        }
    }

    Context& ctx_;
    Rect modeRect_{};
    bool pressed_ = false;
    bool dragging_ = false;
    float startY_ = 0.0f;
    float startNorm_ = 0.5f;
    float wheelAccum_ = 0.0f;
    float shockwave_ = 0.0f;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 3. LIVE 48-BAND SPECTRUM + DIODE-ACID & LPG ANALYTICAL RESPONSE CHAMBER
// ============================================================================
class AcidSpectrumCard final : public visage::Frame, public Live {
  public:
    explicit AcidSpectrumCard(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        ctx_.modTargets.push_back(
            {this, static_cast<int>(ParamId::acidCutoff), [this](float, float y) { return y > ctx_.px(26.0f); }});
    }

    ~AcidSpectrumCard() override {
        endDrag(true);
        ctx_.eraseModTargets(this);
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override { layoutRouteRect(); }

    void tick() override {
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::acidModel));
        k.add(ctx_.model.get(ParamId::acidCutoff));
        k.add(ctx_.model.get(ParamId::acidRes));
        k.add(ctx_.model.get(ParamId::acidAccent));
        k.add(ctx_.model.get(ParamId::acidDrive));
        k.add(ctx_.model.get(ParamId::acidMix));
        k.add(ctx_.model.get(ParamId::lpgMode));
        k.add(ctx_.model.get(ParamId::lpgCutoff));
        k.add(ctx_.model.get(ParamId::lpgRes));
        k.add(ctx_.model.get(ParamId::circuitRoute));
        if (snap.active) {
            k.add(snap.effectiveAcidHz);
            k.add(snap.effectiveLpgHz);
            k.add(snap.vactrolGlow);
            k.add(snap.peakL);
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

        canvas.setColor(0xff0a0b0fu);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const auto acidModel = static_cast<AcidModel>(played.choice(ParamId::acidModel));
        const auto route = static_cast<CircuitRoute>(played.choice(ParamId::circuitRoute));
        const float headH = ctx_.px(kHeadH);
        hline(canvas, 0.0f, headH, w, ctx_.px(1.0f), t.inkA(0.07f));

        const std::string title = "DIODE-ACID  ·  " + upper(choices::acidModel[static_cast<std::size_t>(acidModel)]);
        caps(canvas, ctx_, title, ctx_.px(10.0f), ctx_.px(8.5f), ctx_.px(10.0f), 0.88f, 7.6f, visage::Font::kLeft, 0.0f,
             acidLight());

        // Clickable Circuit Route pill on top right
        layoutRouteRect();
        canvas.setColor(t.inkA(0.06f));
        canvas.roundedRectangle(routeRect_.x, routeRect_.y, routeRect_.w, routeRect_.h, ctx_.px(3.5f));
        canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.42f));
        canvas.roundedRectangleBorder(routeRect_.x, routeRect_.y, routeRect_.w, routeRect_.h, ctx_.px(3.5f),
                                      ctx_.px(0.8f));
        caps(canvas, ctx_, upper(choices::circuitRoute[static_cast<std::size_t>(route)]), routeRect_.x,
             routeRect_.y + ctx_.px(4.0f), ctx_.px(10.0f), 0.90f, 6.8f, visage::Font::kCenter, routeRect_.w,
             cyanLight());

        const visage::Bounds graph = plot();
        const float gx = graph.x(), gy = graph.y(), gw = graph.width(), gh = graph.height();

        // Subtle log-frequency grid lines + 0 dB reference
        for (float hz : {100.0f, 500.0f, 2000.0f, 8000.0f}) {
            const float x = gx + freqToUnit(hz) * gw;
            vline(canvas, x, gy, gh, ctx_.px(0.75f), t.inkA(0.055f));
        }
        const float zeroY = dbToY(0.0f, gy, gh);
        hline(canvas, gx, zeroY, gw, ctx_.px(0.85f), t.inkA(0.11f));

        // 48-Band Live Glowing Log Spectrum behind analytical curves (true unclipped harmonic contour!)
        const float barW = gw / static_cast<float>(kTelemetrySpecBins);
        for (int b = 0; b < kTelemetrySpecBins; ++b) {
            const float frac = static_cast<float>(b) / static_cast<float>(kTelemetrySpecBins - 1);
            const float raw = snap.active ? std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f) : 0.0f;
            const float mag = std::pow(raw, 1.18f);
            if (mag > 0.015f) {
                const float bh = mag * gh * 0.86f;
                const float bx = gx + static_cast<float>(b) * barW + ctx_.px(0.6f);
                const float bw = std::max(1.2f, barW - ctx_.px(1.2f));
                const float by = gy + gh - bh;
                const unsigned col = hba::ui::colour::lerpArgb(cyanLight(), acidLight(), frac);
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.16f + 0.24f * mag));
                canvas.roundedRectangle(bx, by, bw, bh, ctx_.px(1.0f));
                // Incandescent crest cap on each harmonic bin
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.55f + 0.35f * mag));
                canvas.rectangle(bx, by, bw, ctx_.px(1.6f));
            }
        }

        // Exact Analytical Bode Curves (LPG Cyan + Acid Chartreuse + Composite Crisp Ink)
        constexpr int kPts = 96;
        auto drawCurve = [&](auto&& evalDb, unsigned col, float strokePx, float alpha) {
            float ox = 0.0f, oy = 0.0f;
            canvas.setColor(hba::ui::colour::withAlpha(col, alpha));
            for (int i = 0; i < kPts; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
                const float hz = unitToFreq(u);
                const float db = static_cast<float>(evalDb(hz));
                const float x = gx + u * gw;
                const float y = dbToY(db, gy, gh);
                if (i > 0)
                    canvas.segment(ox, oy, x, y, ctx_.px(strokePx), true);
                ox = x;
                oy = y;
            }
        };

        drawCurve([&](double hz) { return ctx_.model.probeLpgDb(played, hz); }, cyanLight(), 1.35f, 0.65f);
        if (acidModel != AcidModel::bypass) {
            drawCurve([&](double hz) { return ctx_.model.probeAcidDb(played, hz); }, acidLight(), 4.2f, 0.18f);
            drawCurve([&](double hz) { return ctx_.model.probeAcidDb(played, hz); }, acidLight(), 1.95f, 0.92f);
        }
        drawCurve([&](double hz) { return ctx_.model.probeCombinedDb(played, hz); }, t.ink, 1.15f, 0.65f);

        updateOrbs();

        // Draggable Acid Cutoff x Res Orb ('A')
        if (acidModel != AcidModel::bypass) {
            const float oR = ctx_.px(9.5f);
            canvas.setColor(hba::ui::colour::withAlpha(acidLight(), 0.24f));
            canvas.circle(acidOrb_.x - oR, acidOrb_.y - oR, oR * 2.0f);
            canvas.setColor(acidLight());
            canvas.ring(acidOrb_.x - ctx_.px(kAcidOrbR), acidOrb_.y - ctx_.px(kAcidOrbR), ctx_.px(2.0f * kAcidOrbR),
                        ctx_.px(1.5f));
            canvas.setColor(0xffffffffu);
            canvas.circle(acidOrb_.x - ctx_.px(2.8f), acidOrb_.y - ctx_.px(2.8f), ctx_.px(5.6f));
        }

        // Draggable LPG Offset x Bloom Orb ('L')
        canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.22f));
        canvas.circle(lpgOrb_.x - ctx_.px(kLpgOrbR), lpgOrb_.y - ctx_.px(kLpgOrbR), ctx_.px(2.0f * kLpgOrbR));
        canvas.setColor(cyanLight());
        canvas.circle(lpgOrb_.x - ctx_.px(3.2f), lpgOrb_.y - ctx_.px(3.2f), ctx_.px(6.4f));

        // Footer readout
        const float acidHz = snap.active ? snap.effectiveAcidHz : played[ParamId::acidCutoff];
        const float acidRes = snap.active ? snap.effectiveAcidRes : played[ParamId::acidRes];
        char info[96];
        std::snprintf(info, sizeof info, "CUT %.0f Hz  ·  RES %.0f%%  ·  ACCENT %.0f%%  ·  DRIVE %.0f%%",
                      static_cast<double>(acidHz), static_cast<double>(acidRes * 100.0f),
                      static_cast<double>(played[ParamId::acidAccent] * 100.0f),
                      static_cast<double>(played[ParamId::acidDrive] * 100.0f));
        caps(canvas, ctx_, info, ctx_.px(10.0f), h - ctx_.px(12.5f), ctx_.px(9.5f), 0.56f, 6.8f, visage::Font::kLeft,
             w - ctx_.px(20.0f), t.ink);

        canvas.setColor(t.inkA(0.10f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        layoutRouteRect();
        if (e.position.x >= routeRect_.x && e.position.x <= routeRect_.x + routeRect_.w &&
            e.position.y >= routeRect_.y && e.position.y <= routeRect_.y + routeRect_.h) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::circuitRoute),
                          "Click to cycle LPG and Acid filter signal routing.");
        } else if (e.position.y > ctx_.px(26.0f)) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::acidCutoff),
                          "Drag A for Acid Cutoff/Resonance, L for Vactrol Cutoff/Bloom, or scroll for Filter Model.");
        } else {
            ctx_.leaveTip(*this);
        }
    }

    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }

    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        if (dragTarget_ >= 0)
            return;
        if (!e.isLeftButton() && !e.shouldTriggerPopup())
            return;
        layoutRouteRect();
        if (e.position.x >= routeRect_.x && e.position.x <= routeRect_.x + routeRect_.w &&
            e.position.y >= routeRect_.y && e.position.y <= routeRect_.y + routeRect_.h) {
            if (e.shouldTriggerPopup())
                return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::circuitRoute), e.position);
            const int cur = choiceOf(ctx_, ParamId::circuitRoute);
            const int next = (cur + 1) % static_cast<int>(choices::circuitRoute.size());
            ctx_.model.begin(ParamId::circuitRoute);
            ctx_.model.set(ParamId::circuitRoute, static_cast<float>(next));
            ctx_.model.end(ParamId::circuitRoute);
            return;
        }
        updateOrbs();
        // Pick closest visible orb (skip hidden Acid orb when AcidModel::bypass)
        const bool acidBypass = (static_cast<AcidModel>(choiceOf(ctx_, ParamId::acidModel)) == AcidModel::bypass);
        const float dA = std::hypot(e.position.x - acidOrb_.x, e.position.y - acidOrb_.y);
        const float dL = std::hypot(e.position.x - lpgOrb_.x, e.position.y - lpgOrb_.y);
        // In the plot, or on the part of an orb drawn past its edge.
        const bool onOrb = (!acidBypass && dA <= ctx_.px(kAcidOrbR)) || dL <= ctx_.px(kLpgOrbR);
        if (!plot().contains(e.position) && !onOrb)
            return;
        const bool lpg = acidBypass || (dL < dA && dL < ctx_.px(22.0f));
        if (e.shouldTriggerPopup())
            return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(lpg ? ParamId::lpgCutoff : ParamId::acidCutoff),
                                          static_cast<int>(lpg ? ParamId::lpgRes : ParamId::acidRes), e.position);
        dragTarget_ = lpg ? 1 : 0;
        if (dragTarget_ == 0) {
            startValA_ = ctx_.model.get(ParamId::acidCutoff);
            startValB_ = ctx_.model.get(ParamId::acidRes);
            ctx_.model.beginPair(ParamId::acidCutoff, ParamId::acidRes);
        } else {
            startValA_ = ctx_.model.get(ParamId::lpgCutoff);
            startValB_ = ctx_.model.get(ParamId::lpgRes);
            ctx_.model.beginPair(ParamId::lpgCutoff, ParamId::lpgRes);
        }
        applyDrag(e.position.x, e.position.y);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragTarget_ >= 0)
            applyDrag(e.position.x, e.position.y);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        endDrag(e.isCancelled());
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (dragTarget_ >= 0)
            return true;
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        wheelAccum_ += e.wheel_delta_y;
        const int steps = static_cast<int>(std::trunc(wheelAccum_));
        if (steps == 0)
            return true;
        wheelAccum_ -= static_cast<float>(steps);
        const int cur = choiceOf(ctx_, ParamId::acidModel);
        const int count = static_cast<int>(choices::acidModel.size());
        const int next = ((cur - steps) % count + count) % count;
        if (next != cur) {
            ctx_.model.beginNudge(ParamId::acidModel);
            ctx_.model.set(ParamId::acidModel, static_cast<float>(next));
            ctx_.model.end(ParamId::acidModel);
        }
        return true;
    }

  private:
    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    void layoutRouteRect() { routeRect_ = {width() - ctx_.px(102.0f), ctx_.px(4.0f), ctx_.px(94.0f), ctx_.px(18.0f)}; }

    static constexpr float kHeadH = 26.0f, kAcidOrbR = 6.5f, kLpgOrbR = 7.5f;

    visage::Bounds plot() const {
        const float headH = ctx_.px(kHeadH);
        return {ctx_.px(12.0f), headH + ctx_.px(10.0f), std::max(32.0f, width() - ctx_.px(24.0f)),
                std::max(32.0f, height() - headH - ctx_.px(24.0f))};
    }

    // Where a drag puts them: a sounding note's sweep moves the curves, and a handle that followed it would store it.
    void updateOrbs() {
        const visage::Bounds graph = plot();
        const float gx = graph.x(), gy = graph.y(), gw = graph.width(), gh = graph.height();
        const Params played = ctx_.model.playedParams();
        const auto at = [&](ParamId hz, ParamId res) {
            return visage::Point{gx + freqToUnit(played[hz]) * gw,
                                 gy + (1.0f - std::clamp(played[res], 0.0f, 1.0f)) * gh};
        };
        acidOrb_ = at(ParamId::acidCutoff, ParamId::acidRes);
        lpgOrb_ = at(ParamId::lpgCutoff, ParamId::lpgRes);
    }

    void applyDrag(float px, float py) {
        const visage::Bounds graph = plot();
        const float ux = std::clamp((px - graph.x()) / graph.width(), 0.0f, 1.0f);
        const float uy = std::clamp(1.0f - (py - graph.y()) / graph.height(), 0.0f, 1.0f);
        if (dragTarget_ == 0) {
            ctx_.model.set(ParamId::acidCutoff, ctx_.model.throughRoutes(ParamId::acidCutoff, unitToFreq(ux)));
            ctx_.model.set(ParamId::acidRes, ctx_.model.throughRoutes(ParamId::acidRes, uy));
        } else if (dragTarget_ == 1) {
            ctx_.model.set(ParamId::lpgCutoff,
                           ctx_.model.throughRoutes(ParamId::lpgCutoff, std::clamp(unitToFreq(ux), 30.0f, 20000.0f)));
            ctx_.model.set(ParamId::lpgRes, ctx_.model.throughRoutes(ParamId::lpgRes, uy));
        }
    }

    void endDrag(bool cancelled) {
        if (dragTarget_ == 0) {
            if (cancelled) {
                ctx_.model.set(ParamId::acidCutoff, startValA_);
                ctx_.model.set(ParamId::acidRes, startValB_);
            }
            ctx_.model.endPair(ParamId::acidCutoff, ParamId::acidRes);
        } else if (dragTarget_ == 1) {
            if (cancelled) {
                ctx_.model.set(ParamId::lpgCutoff, startValA_);
                ctx_.model.set(ParamId::lpgRes, startValB_);
            }
            ctx_.model.endPair(ParamId::lpgCutoff, ParamId::lpgRes);
        }
        dragTarget_ = -1;
    }

    Context& ctx_;
    Rect routeRect_{};
    visage::Point acidOrb_{};
    visage::Point lpgOrb_{};
    int dragTarget_ = -1;
    float startValA_ = 0.0f;
    float startValB_ = 0.0f;
    float wheelAccum_ = 0.0f;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 4. INTERACTIVE LIVE 16/32-STEP POLYMETRIC GROOVE RIBBON ON STAGE
// ============================================================================
class StageSeqRibbon final : public visage::Frame, public Live {
  public:
    explicit StageSeqRibbon(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~StageSeqRibbon() override {
        endStepDrag(true);
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        const auto& snap = ctx_.model.visuals();
        const std::uint64_t rev = ctx_.model.sequenceRevision();
        Key k;
        k.add(ctx_.model.get(ParamId::seqMode));
        k.add(ctx_.model.get(ParamId::seqRate));
        k.add(ctx_.model.get(ParamId::seqPitchLen));
        k.add(ctx_.model.get(ParamId::seqLockLen));
        k.add(ctx_.model.get(ParamId::seqLatch));
        k.add(static_cast<float>(ctx_.seqPage));
        k.add(static_cast<float>(ctx_.focus));
        k.add(static_cast<float>(snap.seqPitchStep));
        k.add(static_cast<float>(snap.seqLockStep));
        if (rev == 0) {
            const auto seq = ctx_.model.sequence();
            for (int i = 0; i < kSeqMaxSteps; ++i) {
                const auto& st = seq.steps[static_cast<std::size_t>(i)];
                k.add(st.active ? 1.0f : 0.0f);
                k.add(static_cast<float>(st.semi));
                k.add(st.accent ? 2.0f : 0.0f);
                k.add(st.slide ? 4.0f : 0.0f);
                k.add(static_cast<float>(st.ratchet));
                k.add(st.foldLock);
                k.add(st.cutoffLock);
                k.add(st.pingLock);
            }
        }
        const float now = k.asFloat();
        if (now != drawnKey_ || rev != drawnRev_) {
            drawnKey_ = now;
            drawnRev_ = rev;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const float w = width();
        const float h = height();
        const float r = ctx_.px(8.0f);
        const auto& t = ctx_.theme;
        const auto& snap = ctx_.model.visuals();
        const auto seq = ctx_.model.sequence();

        canvas.setColor(0xff0a0b0fu);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const int pitchLen = std::clamp(static_cast<int>(std::lround(ctx_.model.get(ParamId::seqPitchLen))), 1, 32);
        const int lockLen = std::clamp(static_cast<int>(std::lround(ctx_.model.get(ParamId::seqLockLen))), 1, 32);
        const auto mode = static_cast<SeqMode>(choiceOf(ctx_, ParamId::seqMode));
        const bool latch = flagOf(ctx_, ParamId::seqLatch);

        // Top 24 px ribbon header
        const float headH = ctx_.px(24.0f);
        hline(canvas, 0.0f, headH, w, ctx_.px(1.0f), t.inkA(0.07f));
        char title[96];
        std::snprintf(title, sizeof title, "POLYMETRIC SEQ  ·  %d×%d  ·  %s", pitchLen, lockLen,
                      upper(choices::seqRate[static_cast<std::size_t>(choiceOf(ctx_, ParamId::seqRate))]).c_str());
        caps(canvas, ctx_, title, ctx_.px(10.0f), ctx_.px(7.5f), ctx_.px(10.0f), 0.88f, 7.4f, visage::Font::kLeft, 0.0f,
             cyanLight());

        // 4 compact top-right pills: MODE, 1-16/17-32, LATCH, OPEN SEQ
        layoutPills();
        const std::array<std::string, 4> pLbl{
            upper(choices::seqMode[static_cast<std::size_t>(mode)]),
            ctx_.seqPage == 0 ? "1-16" : "17-32",
            "LATCH",
            "EDIT",
        };
        const std::array<bool, 4> pOn{mode != SeqMode::off, ctx_.seqPage == 1, latch, ctx_.focus == Focus::seq};
        const std::array<unsigned, 4> pCol{acidLight(), cyanLight(), goldLight(), acidLight()};
        for (int i = 0; i < 4; ++i) {
            const auto& pr = pills_[static_cast<std::size_t>(i)];
            const bool on = pOn[static_cast<std::size_t>(i)];
            const unsigned col = pCol[static_cast<std::size_t>(i)];
            canvas.setColor(on ? hba::ui::colour::withAlpha(col, 0.22f) : t.inkA(0.05f));
            canvas.roundedRectangle(pr.x, pr.y, pr.w, pr.h, ctx_.px(3.5f));
            canvas.setColor(on ? hba::ui::colour::withAlpha(col, 0.65f) : t.inkA(0.10f));
            canvas.roundedRectangleBorder(pr.x, pr.y, pr.w, pr.h, ctx_.px(3.5f), ctx_.px(0.8f));
            caps(canvas, ctx_, pLbl[static_cast<std::size_t>(i)], pr.x, pr.y + ctx_.px(3.5f), ctx_.px(9.5f),
                 on ? 0.96f : 0.68f, 6.6f, visage::Font::kCenter, pr.w, on ? col : t.ink);
        }

        // 16 Interactive Step Cells
        const float gx = ctx_.px(8.0f);
        const float gy = headH + ctx_.px(6.0f);
        const float gw = w - ctx_.px(16.0f);
        const float gh = h - headH - ctx_.px(14.0f);
        const float gap = ctx_.px(3.0f);
        const float cellW = (gw - 15.0f * gap) / 16.0f;
        const int baseIdx = ctx_.seqPage * 16;

        for (int i = 0; i < 16; ++i) {
            const int stepIdx = baseIdx + i;
            const auto& st = seq.steps[static_cast<std::size_t>(stepIdx)];
            const float cx = gx + static_cast<float>(i) * (cellW + gap);
            const auto marks = seqMarks(seq, stepIdx, pitchLen, lockLen);
            const bool inPitch = (stepIdx < pitchLen);
            const bool isPitchHead = (snap.seqPitchStep == stepIdx);
            const bool isLockHead = (snap.seqLockStep == stepIdx);

            // Cell background (beat-grouped every 4 steps)
            const unsigned bg = isPitchHead ? hba::ui::colour::withAlpha(acidLight(), 0.22f)
                                            : ((i % 4 == 0) ? t.inkA(0.055f) : t.inkA(0.028f));
            canvas.setColor(inPitch ? bg : t.inkA(0.012f));
            canvas.roundedRectangle(cx, gy, cellW, gh, ctx_.px(3.5f));

            // Polymetric Lock Playhead bar across top of step!
            if (isLockHead) {
                canvas.setColor(cyanLight());
                canvas.roundedRectangle(cx + ctx_.px(2.0f), gy + ctx_.px(2.0f), cellW - ctx_.px(4.0f), ctx_.px(3.0f),
                                        ctx_.px(1.5f));
            } else if (marks.locked && (std::abs(st.foldLock) > 0.05f || std::abs(st.cutoffLock) > 0.05f)) {
                canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.35f));
                canvas.rectangle(cx + ctx_.px(3.0f), gy + ctx_.px(2.5f), cellW - ctx_.px(6.0f), ctx_.px(1.8f));
            }

            // The lock lane's hits: one dash per ratchet, gold when accented, tied to the next step by a slide
            const float hitY = gy + ctx_.px(6.4f);
            const float hitH = ctx_.px(2.4f);
            if (marks.accent || marks.ratchet > 1) {
                const float hitGap = ctx_.px(2.0f);
                const auto hits = static_cast<float>(marks.ratchet);
                const float hitW = (cellW - ctx_.px(6.0f) - (hits - 1.0f) * hitGap) / hits;
                canvas.setColor(marks.accent ? goldLight() : cyanLight());
                for (int hit = 0; hit < marks.ratchet; ++hit)
                    canvas.roundedRectangle(cx + ctx_.px(3.0f) + static_cast<float>(hit) * (hitW + hitGap), hitY, hitW,
                                            hitH, ctx_.px(1.2f));
            }
            if (marks.slide) {
                const float from = cx + cellW - ctx_.px(3.0f);
                canvas.setColor(cyanLight());
                canvas.rectangle(from, hitY, (i < 15 ? gap + ctx_.px(6.0f) : ctx_.px(3.0f)), hitH);
            }

            // Pitch bar inside step
            const float barTop = gy + ctx_.px(12.0f);
            const float barBot = gy + gh - ctx_.px(20.0f);
            const float barSpan = std::max(8.0f, barBot - barTop);
            const float semiNorm = std::clamp((static_cast<float>(st.semi) + 24.0f) / 48.0f, 0.08f, 1.0f);
            const float bh = barSpan * semiNorm;

            if (marks.note) {
                const unsigned barCol = marks.accentedNote ? goldLight() : (isPitchHead ? 0xffffffffu : acidLight());
                canvas.setColor(hba::ui::colour::withAlpha(barCol, isPitchHead ? 0.95f : 0.72f));
                canvas.roundedRectangle(cx + ctx_.px(4.0f), barBot - bh, cellW - ctx_.px(8.0f), bh, ctx_.px(2.2f));
            } else if (inPitch) {
                canvas.setColor(t.inkA(0.12f));
                canvas.roundedRectangle(cx + ctx_.px(5.0f), barBot - ctx_.px(3.0f), cellW - ctx_.px(10.0f),
                                        ctx_.px(3.0f), ctx_.px(1.5f));
            }

            char nbuf[8];
            if (marks.note)
                std::snprintf(nbuf, sizeof nbuf, "%+d", static_cast<int>(st.semi));
            else
                std::snprintf(nbuf, sizeof nbuf, "%d", stepIdx + 1);
            tabular(canvas, ctx_, marks.note && st.semi == 0 ? "R" : nbuf, cx, gy + gh - ctx_.px(11.5f), ctx_.px(10.0f),
                    7.6f, marks.note ? 0.86f : 0.36f, Weight::regular, visage::Font::kCenter, cellW);

            if (isPitchHead) {
                canvas.setColor(acidLight());
                canvas.roundedRectangleBorder(cx, gy, cellW, gh, ctx_.px(3.5f), ctx_.px(1.3f));
            }
        }

        canvas.setColor(t.inkA(0.10f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        if (e.position.y >= ctx_.px(28.0f)) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::seqMode),
                          "Click a step to toggle its note, drag vertically for pitch, or right-click to cycle Accent, "
                          "Slide, and Ratchet, which loop on Lock Steps.");
        } else {
            ctx_.leaveTip(*this);
        }
    }

    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }

    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        if (dragStep_ >= 0)
            return;
        layoutPills();
        if (e.isLeftButton()) {
            for (int i = 0; i < 4; ++i) {
                const auto& pr = pills_[static_cast<std::size_t>(i)];
                if (e.position.x >= pr.x && e.position.x <= pr.x + pr.w && e.position.y >= pr.y &&
                    e.position.y <= pr.y + pr.h) {
                    if (i == 0) {
                        const int cur = choiceOf(ctx_, ParamId::seqMode);
                        const int next = (cur + 1) % static_cast<int>(choices::seqMode.size());
                        ctx_.model.begin(ParamId::seqMode);
                        ctx_.model.set(ParamId::seqMode, static_cast<float>(next));
                        ctx_.model.end(ParamId::seqMode);
                    } else if (i == 1) {
                        ctx_.seqPage = 1 - ctx_.seqPage;
                        redraw();
                    } else if (i == 2) {
                        ctx_.model.begin(ParamId::seqLatch);
                        ctx_.model.set(ParamId::seqLatch, flagOf(ctx_, ParamId::seqLatch) ? 0.0f : 1.0f);
                        ctx_.model.end(ParamId::seqLatch);
                    } else if (i == 3) {
                        ctx_.setFocus(Focus::seq);
                    }
                    return;
                }
            }
        }

        const int step = stepAt(e.position.x, e.position.y);
        if (step < 0)
            return;
        auto seq = ctx_.model.sequence();
        auto& st = seq.steps[static_cast<std::size_t>(step)];

        if (e.isRightButton() || (e.isLeftButton() && e.isShiftDown())) {
            // Cycle Accent -> Slide -> Ratchet 2x -> Ratchet 3x -> Ratchet 4x -> Clean!
            ctx_.model.beginSeqEdit();
            if (!st.accent && !st.slide && st.ratchet == 1) {
                // With one length the accent falls on this very note, so a rest is given one to accent.
                st.active |= ctx_.model.get(ParamId::seqPitchLen) == ctx_.model.get(ParamId::seqLockLen);
                st.accent = true;
            } else if (st.accent && !st.slide && st.ratchet == 1) {
                st.slide = true;
            } else if (st.slide && st.ratchet == 1) {
                st.accent = false;
                st.ratchet = 2;
            } else if (st.ratchet == 2) {
                st.ratchet = 3;
            } else if (st.ratchet == 3) {
                st.ratchet = 4;
            } else {
                st.accent = false;
                st.slide = false;
                st.ratchet = 1;
            }
            ctx_.model.setSequence(seq);
            ctx_.model.endSeqEdit();
            redraw();
            return;
        }

        if (e.isLeftButton()) {
            dragStep_ = step;
            dragMoved_ = false;
            dragStartY_ = e.position.y;
            dragStartSemi_ = st.semi;
            dragStartSeq_ = seq;
            ctx_.model.beginSeqEdit();
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragStep_ < 0)
            return;
        const float dy = dragStartY_ - e.position.y;
        if (!dragMoved_ && std::abs(dy) <= ctx_.px(5.0f))
            return;
        dragMoved_ = true;
        auto seq = ctx_.model.sequence();
        auto& st = seq.steps[static_cast<std::size_t>(dragStep_)];
        st.active = true;
        const int delta = static_cast<int>(std::lround(dy / std::max(1.0f, ctx_.px(6.0f))));
        st.semi = static_cast<std::int8_t>(std::clamp(dragStartSemi_ + delta, -24, 24));
        ctx_.model.setSequence(seq);
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (dragStep_ >= 0 && !dragMoved_ && !e.isCancelled()) {
            auto seq = ctx_.model.sequence();
            auto& st = seq.steps[static_cast<std::size_t>(dragStep_)];
            st.active = !st.active;
            ctx_.model.setSequence(seq);
            redraw();
        }
        endStepDrag(e.isCancelled());
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (dragStep_ >= 0)
            return true;
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        const int step = stepAt(e.position.x, e.position.y);
        if (step < 0)
            return false;
        wheelAccum_ += e.wheel_delta_y;
        const int notches = static_cast<int>(std::trunc(wheelAccum_));
        if (notches == 0)
            return true;
        wheelAccum_ -= static_cast<float>(notches);
        const int stride = e.isShiftDown() ? 12 : 1;
        auto seq = ctx_.model.sequence();
        auto& st = seq.steps[static_cast<std::size_t>(step)];
        st.active = true;
        st.semi = static_cast<std::int8_t>(std::clamp(static_cast<int>(st.semi) + notches * stride, -24, 24));
        ctx_.model.beginSeqEdit();
        ctx_.model.setSequence(seq);
        ctx_.model.endSeqEdit();
        redraw();
        return true;
    }

  private:
    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    void layoutPills() {
        const float ph = ctx_.px(17.0f);
        const float py = ctx_.px(3.5f);
        const float gap = ctx_.px(4.0f);
        const std::array<float, 4> ws{58.0f, 40.0f, 44.0f, 38.0f};
        float right = width() - ctx_.px(8.0f);
        for (int i = 3; i >= 0; --i) {
            const float pw = ctx_.px(ws[static_cast<std::size_t>(i)]);
            right -= pw;
            pills_[static_cast<std::size_t>(i)] = {right, py, pw, ph};
            right -= gap;
        }
    }

    int stepAt(float px, float py) const {
        if (py < ctx_.px(28.0f))
            return -1;
        const float gx = ctx_.px(8.0f);
        const float gw = width() - ctx_.px(16.0f);
        const float u = (px - gx) / std::max(1.0f, gw);
        if (u < 0.0f || u >= 1.0f)
            return -1;
        return ctx_.seqPage * 16 + std::clamp(static_cast<int>(u * 16.0f), 0, 15);
    }

    void endStepDrag(bool cancelled) {
        if (dragStep_ >= 0) {
            dragStep_ = -1;
            if (cancelled)
                ctx_.model.setSequence(dragStartSeq_);
            ctx_.model.endSeqEdit();
        }
    }

    Context& ctx_;
    std::array<Rect, 4> pills_{};
    int dragStep_ = -1;
    bool dragMoved_ = false;
    float dragStartY_ = 0.0f;
    int dragStartSemi_ = 0;
    SeqPattern dragStartSeq_{};
    float wheelAccum_ = 0.0f;
    std::uint64_t drawnRev_ = 0;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 5. BOTTOM STATION TAB STRIP (6 KNOB-TWISTER STATIONS)
// ============================================================================
class StationStrip final : public visage::Frame, public Live {
  public:
    explicit StationStrip(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr const char* kNames[kStationCount] = {
            "Complex Osc station",       "Fold and Vactrol LPG station",  "Acid Filter station",
            "Sequencer and Arp station", "Envelopes and Voicing station", "Space and Drive station"};
        for (int i = 0; i < kStationCount; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    return std::string(kNames[i]) + (static_cast<int>(ctx_.focus) == i ? ", open" : "");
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
        for (int i = 0; i < kStationCount; ++i)
            if (tabSpots_[static_cast<std::size_t>(i)])
                tabSpots_[static_cast<std::size_t>(i)]->setBounds(tabs_[static_cast<std::size_t>(i)].x, 0.0f,
                                                                  tabs_[static_cast<std::size_t>(i)].w, height());
    }

    void tick() override {
        Key k;
        k.add(static_cast<float>(ctx_.focus));
        k.add(ctx_.model.get(ParamId::oscShape));
        k.add(ctx_.model.get(ParamId::foldModel));
        k.add(ctx_.model.get(ParamId::acidModel));
        k.add(ctx_.model.get(ParamId::seqMode));
        k.add(ctx_.model.get(ParamId::voiceMode));
        k.add(ctx_.model.get(ParamId::spaceMix));
        const float now = k.asFloat();
        if (now != drawnKey_) {
            drawnKey_ = now;
            for (auto& sp : tabSpots_)
                if (sp)
                    sp->sync();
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
            const unsigned accent = (i == 3) ? cyanLight() : ((i == 2) ? goldLight() : acidLight());

            if (active || hov) {
                canvas.setColor(active ? hba::ui::colour::withAlpha(accent, 0.14f) : t.inkA(0.05f));
                canvas.roundedRectangle(tab.x, ctx_.px(2.0f), tab.w, h - ctx_.px(4.0f), ctx_.px(5.0f));
            }
            caps(canvas, ctx_, tab.title, tab.x + ctx_.px(7.0f), ctx_.px(7.5f), ctx_.px(10.0f),
                 active ? 0.98f : (hov ? 0.85f : 0.60f), 8.0f, visage::Font::kLeft, 0.0f, active ? accent : t.ink);
            text(canvas, ctx_, sub, tab.x + ctx_.px(7.0f), ctx_.px(19.0f), tab.w - ctx_.px(10.0f), ctx_.px(13.0f), 9.0f,
                 active ? 0.78f : 0.44f);
            if (active) {
                canvas.setColor(accent);
                canvas.rectangle(tab.x + ctx_.px(6.0f), h - ctx_.px(2.5f), tab.w - ctx_.px(12.0f), ctx_.px(2.0f));
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = tabAt(e.position.x);
        if (h != hovered_) {
            hovered_ = h;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        if (hovered_ != -1) {
            hovered_ = -1;
            redraw();
        }
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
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
        static constexpr const char* kTitles[kStationCount] = {"OSC",       "FOLD · LPG", "ACID",
                                                               "SEQ · ARP", "VOICING",    "SPACE"};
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
            return std::string(choices::oscShape[static_cast<std::size_t>(choiceOf(ctx_, ParamId::oscShape))]);
        if (i == 1)
            return std::string(choices::foldModel[static_cast<std::size_t>(choiceOf(ctx_, ParamId::foldModel))]);
        if (i == 2)
            return std::string(choices::acidModel[static_cast<std::size_t>(choiceOf(ctx_, ParamId::acidModel))]);
        if (i == 3)
            return std::string(choices::seqMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::seqMode))]);
        if (i == 4)
            return std::string(choices::voiceMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::voiceMode))]);
        return ctx_.model.format(ParamId::spaceMix, ctx_.model.get(ParamId::spaceMix));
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
        : Panel(ctx), manifold_(add<PleatManifoldCanvas>(ctx)), vactrol_(add<VactrolHaloCard>(ctx)),
          acidSpec_(add<AcidSpectrumCard>(ctx)), seqRibbon_(add<StageSeqRibbon>(ctx)), strip_(add<StationStrip>(ctx)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::vactrol), static_cast<int>(ModSource::seqFold),
                                    static_cast<int>(ModSource::seqCut), static_cast<int>(ModSource::seqAcc),
                                    static_cast<int>(ModSource::modEnv), static_cast<int>(ModSource::vel),
                                    static_cast<int>(ModSource::key), static_cast<int>(ModSource::wheel),
                                    static_cast<int>(ModSource::pressure), static_cast<int>(ModSource::slide),
                                    hba::kit::kNoSource})) {}

    void resized() override {
        manifold_.setBounds(px(24.0f), px(12.0f), px(616.0f), px(342.0f));
        vactrol_.setBounds(px(654.0f), px(12.0f), px(186.0f), px(202.0f));
        acidSpec_.setBounds(px(850.0f), px(12.0f), px(406.0f), px(202.0f));
        seqRibbon_.setBounds(px(654.0f), px(224.0f), px(602.0f), px(130.0f));
        strip_.setBounds(px(24.0f), px(364.0f), px(574.0f), px(38.0f));
        const float sw = std::min(px(646.0f), sources_.contentWidth());
        sources_.setBounds(px(1256.0f) - sw, px(371.0f), sw, px(26.0f));
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    PleatManifoldCanvas& manifold_;
    VactrolHaloCard& vactrol_;
    AcidSpectrumCard& acidSpec_;
    StageSeqRibbon& seqRibbon_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace vr::ui
