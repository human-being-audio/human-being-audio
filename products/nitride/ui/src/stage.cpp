// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Nitride's Optical Prism Hero Stage:
//   Left (x=24..574, y=12..358): Interactive 16-slice 3D Wavetable Crystal Ribbon & Thru-Zero FM live wave
//     (drag Y for Wave Pos, X for Warp, Shift+X for FM Depth, wheel for Wavetable bank, inline Touch/Hold/WAV).
//   Right Top (x=590..1256, y=12..224): Dual-Filter Optical Refraction Chamber over live 48-bin output spectrum
//     (exact Filter 1 amethyst curve, Filter 2 cyan curve, Composite pearl curve, draggable F1 & F2 pole orbs,
//     clickable Series / Parallel / Split / Cross-FB routing chips).
//   Right Bottom Left (x=590..916, y=234..358): Inter-Stage ADAA1 Shaper transfer curve & Filter FM pad
//     (clickable Clean / Quartic / Cubic / WaveWrap / SineClip chips, drag X Drive, Y Audio-Rate Filter FM).
//   Right Bottom Right (x=930..1256, y=234..358): Stereo Bloom Lissajous phase figure & 12-voice constellation.
//   Bottom Strip (y=366..404): 6 clickable station tabs on left + canonical hba::kit::SourceStrip on right.
#include "panels.h"

#include "hl/filter_law.h"
#include "hl/shaper_law.h"
#include "hl/wavetables.h"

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
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace hl::ui {

namespace {

using TouchChip = hba::kit::TouchAudition::Chip;

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

float freqToUnit(float hz) { return std::clamp(kFreqAxis.unit(std::clamp(hz, kLowHz, kHighHz)), 0.0f, 1.0f); }

float unitToFreq(float u) { return kFreqAxis.value(std::clamp(u, 0.0f, 1.0f)); }

float dbToY(float db, float gy, float gh) {
    const float u = std::clamp((db - kFloorDb) / (kCeilingDb - kFloorDb), 0.0f, 1.0f);
    return gy + (1.0f - u) * gh;
}

// ============================================================================
// 1. 3D WAVETABLE CRYSTAL RIBBON & THRU-ZERO FM HERO CANVAS
// ============================================================================
class WavetablePrismCanvas final : public visage::Frame, public Live {
  public:
    explicit WavetablePrismCanvas(Context& ctx)
        : ctx_(ctx), touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = 4, .chord = 1},
                            [this](bool on, int chord) { ctx_.model.setTouchPlay(on, 48, chord); }) {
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

    ~WavetablePrismCanvas() override {
        if (dragging_) {
            dragging_ = false;
            const ParamId xParam = shiftDrag_ ? ParamId::oscBFmAmt : ParamId::oscAWarp;
            ctx_.model.endPair(xParam, ParamId::oscAPos);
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
        k.add(ctx_.model.get(ParamId::oscABank));
        k.add(ctx_.model.get(ParamId::oscATable));
        k.add(ctx_.model.get(ParamId::oscAPos));
        k.add(ctx_.model.get(ParamId::oscAModMode));
        k.add(ctx_.model.get(ParamId::oscAWarp));
        k.add(ctx_.model.get(ParamId::oscBShape));
        k.add(ctx_.model.get(ParamId::oscBPitch));
        k.add(ctx_.model.get(ParamId::oscBFine));
        k.add(ctx_.model.get(ParamId::oscBRatioMode));
        k.add(ctx_.model.get(ParamId::oscBFmAmt));
        k.add(ctx_.model.get(ParamId::oscBRingAmt));
        k.add(ctx_.model.get(ParamId::oscBFeedback));
        k.add(ctx_.model.get(ParamId::unisonVoices));
        k.add(ctx_.model.get(ParamId::touchPlay));
        k.add(static_cast<float>(ctx_.model.bounceState()));
        k.add(static_cast<float>(hoverChip_));
        k.add(touch_.held() ? 1.0f : 0.0f);
        k.add(static_cast<float>(touch_.chord()));
        if (snap.active) {
            k.add(snap.effectivePos);
            k.add(snap.effectiveWarp);
            k.add(snap.effectiveFm);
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

        // Obsidian optical recessed chamber
        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const float topHud = ctx_.px(kTitleH);
        const float botHud = ctx_.px(kReadoutH);
        const visage::Bounds ribbon = plot();
        const float plotX = ribbon.x(), plotY = ribbon.y(), plotW = ribbon.width(), plotH = ribbon.height();

        const int tableIdx = ctx_.model.restParams().wavetableIndex();
        const auto modMode = static_cast<OscModMode>(choiceOf(ctx_, ParamId::oscAModMode));
        const auto oscBShape = static_cast<OscBShape>(choiceOf(ctx_, ParamId::oscBShape));

        const Params played = ctx_.model.playedParams();
        const float pos = std::clamp(played[ParamId::oscAPos], 0.0f, 1.0f);
        const float warp = std::clamp(played[ParamId::oscAWarp], -1.0f, 1.0f);
        const float fmAmt = std::clamp(played[ParamId::oscBFmAmt], 0.0f, 1.0f);
        const float ringAmt = std::clamp(played[ParamId::oscBRingAmt], 0.0f, 1.0f);
        const float fbAmt = std::clamp(played[ParamId::oscBFeedback], 0.0f, 1.0f);
        const float restPos = std::clamp(ctx_.model.restParams()[ParamId::oscAPos], 0.0f, 1.0f);
        const double oscBRatio = oscBPerOscA(played);
        const float energy = sounding ? std::clamp(snap.ampEnvPeak * 0.9f + snap.peakL * 0.4f, 0.0f, 1.0f) : 0.0f;

        // Subtle perspective crystal floor grid
        {
            const float backL = plotX + plotW * 0.14f;
            const float backR = plotX + plotW * 0.96f;
            const float frontL = plotX + plotW * 0.02f;
            const float frontR = plotX + plotW * 0.86f;
            const float backY = plotY + plotH * 0.14f;
            const float frontY = plotY + plotH * 0.88f;

            canvas.setColor(t.inkA(0.055f));
            for (int g = 0; g <= 4; ++g) {
                const float u = static_cast<float>(g) / 4.0f;
                const float x0 = lerp(backL, backR, u);
                const float x1 = lerp(frontL, frontR, u);
                canvas.segment(x0, backY, x1, frontY, ctx_.px(0.85f), false);
            }
            // Crisp crystalline perspective side rails framing the 16-slice optical stack
            canvas.setColor(hba::ui::colour::withAlpha(prismLight(), 0.22f));
            canvas.segment(frontL, frontY, backL, backY, ctx_.px(1.0f), true);
            canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.20f));
            canvas.segment(frontR, frontY, backR, backY, ctx_.px(1.0f), true);
            // Soft layered ultraviolet-cyan optical aura strictly bounded inside the plot well
            const float glowCx = std::clamp(lerp(frontL + plotW * 0.22f, backR - plotW * 0.22f, pos),
                                            plotX + plotW * 0.25f, plotX + plotW * 0.75f);
            const float glowCy = std::clamp(lerp(frontY - plotH * 0.18f, backY + plotH * 0.18f, pos),
                                            plotY + plotH * 0.28f, plotY + plotH * 0.68f);
            for (int ring = 0; ring < 3; ++ring) {
                const float rr = ctx_.px(42.0f + 26.0f * static_cast<float>(ring));
                const float a = (0.042f - 0.011f * static_cast<float>(ring)) * (1.0f + 0.85f * energy);
                canvas.setColor(hba::ui::colour::withAlpha(ring == 2 ? cyanLight() : prismLight(), a));
                canvas.circle(glowCx - rr, glowCy - rr, 2.0f * rr);
            }
        }

        // 1. Render all 16 wavetable slices in back-to-front isometric perspective!
        const auto& bank = wavetableBank();
        constexpr int kPts = 64;
        const float activeFrameF = pos * static_cast<float>(kWtFrames - 1);

        const auto sliceGeometry = [&](float fNorm, float& xL, float& xR, float& baseY, float& ampH) {
            // fNorm = 0 -> front-left, fNorm = 1 -> back-right
            const float persp = 1.0f - 0.16f * fNorm;
            xL = plotX + lerp(0.02f, 0.14f, fNorm) * plotW;
            xR = plotX + lerp(0.86f, 0.96f, fNorm) * plotW;
            baseY = plotY + lerp(0.82f, 0.22f, fNorm) * plotH;
            ampH = plotH * 0.19f * persp;
        };

        for (int fi = kWtFrames - 1; fi >= 0; --fi) {
            const float fNorm = static_cast<float>(fi) / static_cast<float>(kWtFrames - 1);
            const float dist = std::abs(static_cast<float>(fi) - activeFrameF);
            const float prox = std::clamp(1.0f - dist / 2.2f, 0.0f, 1.0f);

            float xL = 0.0f, xR = 0.0f, baseY = 0.0f, ampH = 0.0f;
            sliceGeometry(fNorm, xL, xR, baseY, ampH);

            const auto& mipData =
                bank.tables[static_cast<std::size_t>(tableIdx)].frames[static_cast<std::size_t>(fi)].mips[2].data;

            std::array<float, kPts> sx{};
            std::array<float, kPts> sy{};
            for (int i = 0; i < kPts; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
                const std::size_t idx = static_cast<std::size_t>(u * static_cast<float>(kWtSamples - 1));
                const float val = std::clamp(mipData[idx], -1.1f, 1.1f);
                sx[static_cast<std::size_t>(i)] = lerp(xL, xR, u);
                sy[static_cast<std::size_t>(i)] = baseY - val * ampH;
            }

            // Subtle dark crystal curtain beneath each slice so stacked waves occlude cleanly
            const float curtainBot = baseY + ampH * 0.95f;
            const unsigned fillCol = hba::ui::colour::withAlpha(0xff0b0c11u, lerp(0.68f, 0.44f, fNorm));
            for (int i = 0; i + 1 < kPts; ++i) {
                const float x0 = sx[static_cast<std::size_t>(i)];
                const float y0 = sy[static_cast<std::size_t>(i)];
                const float x1 = sx[static_cast<std::size_t>(i + 1)];
                const float y1 = sy[static_cast<std::size_t>(i + 1)];
                canvas.setColor(fillCol);
                canvas.triangle(x0, y0, x1, y1, x0, curtainBot);
                canvas.triangle(x1, y1, x1, curtainBot, x0, curtainBot);
            }

            // Luminous crystal slice ridge
            const unsigned col = sliceColorArgb(fNorm, prox * 0.72f, energy * prox);
            const float alpha = std::clamp(0.32f + 0.32f * (1.0f - fNorm) + 0.36f * prox, 0.26f, 0.96f);
            const float lineW = ctx_.px(1.05f + 0.80f * prox);
            canvas.setColor(hba::ui::colour::withAlpha(col, alpha));
            for (int i = 0; i + 1 < kPts; ++i) {
                canvas.segment(sx[static_cast<std::size_t>(i)], sy[static_cast<std::size_t>(i)],
                               sx[static_cast<std::size_t>(i + 1)], sy[static_cast<std::size_t>(i + 1)], lineW, true);
            }
        }

        // 2. Hero Active Modulated Waveform Slice (live Thru-Zero FM + Warp + Ring Mod!)
        {
            float xL = 0.0f, xR = 0.0f, baseY = 0.0f, ampH = 0.0f;
            sliceGeometry(pos, xL, xR, baseY, ampH);
            const float heroAmp = ampH * 1.18f;

            std::array<float, kTelemetryWavePts> liveWave{};
            sampleOscDisplayWave(liveWave, tableIdx, pos, modMode, warp, oscBShape, fmAmt, ringAmt, oscBRatio, fbAmt);

            // Subtle vertical baseline rail at active slice
            canvas.setColor(hba::ui::colour::withAlpha(prismLight(), 0.22f));
            canvas.segment(xL, baseY, xR, baseY, ctx_.px(0.9f), false);

            // Soft amethyst-cyan outer bloom behind the live wave
            const unsigned glowCol =
                (fmAmt > 0.25f) ? hba::ui::colour::lerpArgb(prismLight(), cyanLight(), 0.45f) : prismLight();
            canvas.setColor(hba::ui::colour::withAlpha(glowCol, 0.24f + 0.20f * energy));
            float pxPrev = 0.0f, pyPrev = 0.0f;
            for (int i = 0; i < kTelemetryWavePts; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kTelemetryWavePts - 1);
                const float px = lerp(xL, xR, u);
                const float py = baseY - std::clamp(liveWave[static_cast<std::size_t>(i)], -1.15f, 1.15f) * heroAmp;
                if (i > 0)
                    canvas.segment(pxPrev, pyPrev, px, py, ctx_.px(5.2f), true);
                pxPrev = px;
                pyPrev = py;
            }

            // Razor-sharp incandescent wave core
            const unsigned coreCol = hba::ui::colour::lerpArgb(glowCol, t.ink, 0.58f + 0.25f * energy);
            canvas.setColor(coreCol);
            for (int i = 0; i < kTelemetryWavePts; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kTelemetryWavePts - 1);
                const float px = lerp(xL, xR, u);
                const float py = baseY - std::clamp(liveWave[static_cast<std::size_t>(i)], -1.15f, 1.15f) * heroAmp;
                if (i > 0)
                    canvas.segment(pxPrev, pyPrev, px, py, ctx_.px(1.85f), true);
                pxPrev = px;
                pyPrev = py;
            }

            // Interactive Pos / Warp handle orb anchored on the active slice edge
            float rxL = 0.0f, rxR = 0.0f, rBaseY = 0.0f, rAmpH = 0.0f;
            sliceGeometry(restPos, rxL, rxR, rBaseY, rAmpH);
            const float handleX = lerp(xL, xR, 0.5f + 0.42f * warp);
            const float handleY = baseY;
            const float ringR = ctx_.px(7.5f);
            canvas.setColor(hba::ui::colour::withAlpha(prismLight(), 0.26f));
            canvas.circle(handleX - ctx_.px(13.0f), handleY - ctx_.px(13.0f), ctx_.px(26.0f));
            canvas.setColor(t.inkA(0.92f));
            canvas.ring(lerp(rxL, rxR, 0.5f + 0.42f * ctx_.model.restParams()[ParamId::oscAWarp]) - ringR,
                        rBaseY - ringR, 2.0f * ringR, ctx_.px(1.5f));
            const float coreR = ctx_.px(3.2f);
            canvas.setColor(cyanLight());
            canvas.circle(handleX - coreR, handleY - coreR, 2.0f * coreR);
        }

        // 3. Top HUD Bar: Wavetable title + modifier pill + inline Touch / Hold / Drag WAV chips
        canvas.setColor(0xde0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, topHud, r);
        hline(canvas, 0.0f, topHud, w, ctx_.px(1.0f), t.inkA(0.08f));

        const std::string wtTitle = upper(choices::wavetable[static_cast<std::size_t>(tableIdx % kTablesPerBank)]) +
                                    (tableIdx >= kTablesPerBank ? " II" : "");
        const std::string modStr = upper(choices::oscModMode[static_cast<std::size_t>(modMode)]);
        const float titleW = textWidth(ctx_, wtTitle, 11.2f, Weight::semibold);
        char badgeBuf[64];
        std::snprintf(badgeBuf, sizeof badgeBuf, "%s  ·  FM %.0f%%", modStr.c_str(),
                      static_cast<double>(fmAmt * 100.0f));
        // What would run under the chips (a narrow card) is left out, the badge first: the station tab names the table.
        layoutChips();
        const float room = chips_.front().x - ctx_.px(8.0f);
        if (ctx_.px(14.0f) + titleW <= room)
            text(canvas, ctx_, wtTitle, ctx_.px(14.0f), ctx_.px(8.5f), titleW + ctx_.px(8.0f), ctx_.px(17.0f), 11.2f,
                 0.96f, Weight::semibold);
        if (ctx_.px(20.0f) + titleW + capsWidth(ctx_, badgeBuf, 8.2f) <= room)
            caps(canvas, ctx_, badgeBuf, ctx_.px(20.0f) + titleW, ctx_.px(11.5f), ctx_.px(12.0f), 0.52f, 8.2f,
                 visage::Font::kLeft, 0.0f, fmAmt > 0.05f ? cyanLight() : t.ink);

        const bool touchOn = touch_.enabled();
        const auto bState = ctx_.model.bounceState();
        static constexpr const char* kTouchLabels[4] = {"PLAY", "PLAY MIN7", "PLAY MAJ7", "PLAY 9TH"};

        for (int ci = 0; ci < static_cast<int>(chips_.size()); ++ci) {
            const auto& c = chips_[static_cast<std::size_t>(ci)];
            bool active = false;
            unsigned activeCol = t.accent;
            std::string label = c.label;
            if (ci == 0) {
                active = touchOn;
                label = touchOn ? kTouchLabels[touch_.chord()] : "TOUCH OFF";
            } else if (ci == 1) {
                active = touch_.held();
                activeCol = cyanLight();
            } else if (ci == 2) {
                if (bState == BounceState::rendering) {
                    label = "BOUNCING…";
                    active = true;
                } else if (bState == BounceState::failed) {
                    label = "RETRY WAV";
                } else if (bState == BounceState::ready) {
                    label = "DRAG WAV ↗";
                    active = true;
                    activeCol = goldLight();
                }
            }
            const bool hov = (hoverChip_ == ci);
            const unsigned bg =
                active ? hba::ui::colour::withAlpha(activeCol, 0.22f) : (hov ? t.inkA(0.11f) : t.inkA(0.045f));
            const unsigned bd = active ? hba::ui::colour::withAlpha(activeCol, 0.60f) : t.inkA(hov ? 0.22f : 0.10f);
            canvas.setColor(bg);
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(bd);
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), ctx_.px(1.0f));
            caps(canvas, ctx_, label, c.x, c.y + ctx_.px(5.0f), ctx_.px(10.0f), active ? 0.98f : (hov ? 0.88f : 0.62f),
                 8.0f, visage::Font::kCenter, c.w, active ? activeCol : t.ink);
        }

        // 4. Bottom HUD Bar: Live Pos / Warp / Unison readout & active voice note pills
        const float botY = h - botHud;
        hline(canvas, 0.0f, botY, w, ctx_.px(1.0f), t.inkA(0.06f));
        char botBuf[128];
        const std::string uniStr(
            choices::unisonVoices[static_cast<std::size_t>(choiceOf(ctx_, ParamId::unisonVoices))]);
        if (sounding && snap.activeVoices > 0) {
            std::snprintf(botBuf, sizeof botBuf, "POS %.0f%%   ·   WARP %+.0f%%   ·   UNISON %s×",
                          static_cast<double>(pos * 100.0f), static_cast<double>(warp * 100.0f), uniStr.c_str());
        } else {
            std::snprintf(botBuf, sizeof botBuf,
                          "POS %.0f%%   ·   WARP %+.0f%%   ·   UNISON %s×   ·   DRAG X WARP / Y POS",
                          static_cast<double>(pos * 100.0f), static_cast<double>(warp * 100.0f), uniStr.c_str());
        }
        // The hint goes first where a narrow window has no room for it.
        if (ctx_.px(14.0f) + capsWidth(ctx_, botBuf, 7.8f) > w)
            if (char* hint = std::strstr(botBuf, "   ·   DRAG"))
                *hint = '\0';
        caps(canvas, ctx_, botBuf, ctx_.px(14.0f), botY + ctx_.px(8.0f), ctx_.px(10.0f), 0.48f, 7.8f);

        // Active polyphonic note pills aligned right in bottom HUD
        if (sounding && snap.activeVoices > 0) {
            float pillX = w - ctx_.px(12.0f);
            int shown = 0;
            for (int vi = kMaxVoices - 1; vi >= 0 && shown < 5; --vi) {
                const auto& vo = snap.voices[static_cast<std::size_t>(vi)];
                if (!vo.active || vo.ampEnv < 0.04f)
                    continue;
                const std::string nl = midiNoteName(vo.midiNote);
                const float pw = ctx_.px(26.0f);
                const float ph = ctx_.px(14.0f);
                pillX -= pw;
                canvas.setColor(hba::ui::colour::withAlpha(prismLight(), 0.20f + 0.25f * vo.ampEnv));
                canvas.roundedRectangle(pillX, botY + ctx_.px(6.0f), pw, ph, ctx_.px(3.0f));
                canvas.setColor(hba::ui::colour::withAlpha(prismLight(), 0.55f));
                canvas.roundedRectangleBorder(pillX, botY + ctx_.px(6.0f), pw, ph, ctx_.px(3.0f), ctx_.px(0.8f));
                caps(canvas, ctx_, nl, pillX, botY + ctx_.px(8.5f), ctx_.px(9.0f), 0.92f, 7.5f, visage::Font::kCenter,
                     pw, t.ink);
                pillX -= ctx_.px(4.0f);
                ++shown;
            }
        }

        // Crisp 1px obsidian chamber border
        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverChip_ = chipAt(e.position.x, e.position.y);
        if (hoverChip_ == 0) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::touchPlay),
                          "Touch Play: on, a press on the ribbon plays the chord. Shift-click or the wheel picks it "
                          "(Note / m7 / M7 / 9th).");
        } else if (hoverChip_ == 1) {
            ctx_.hoverTip(*this, -1,
                          "Click to hold or release the audition chord hands-free while sculpting, whatever Touch "
                          "Play says. Shift-click or the wheel picks the chord.");
        } else if (hoverChip_ == 2) {
            if (ctx_.model.bounceState() == BounceState::idle)
                ctx_.model.prepareWavBounce(false);
            ctx_.hoverTip(*this, -1,
                          "Drag out a rendered stereo WAV of the current patch into your DAW. Click to re-render.");
        } else {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::oscAPos),
                          "Drag Y for Wave Pos across the 16 slices, X for Warp (Shift+X for FM Depth). Double-click "
                          "resets. Wheel steps through the selected bank. Change bank on Osc A.");
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hoverChip_ = -1;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragging_)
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
            if (chip == 2) {
                wavPressed_ = true;
                wavDragged_ = false;
                wavPressAt_ = e.position;
                if (ctx_.model.bounceState() == BounceState::idle)
                    ctx_.model.prepareWavBounce(false);
                redraw();
                return;
            }
            activateChip(chip);
            return;
        }

        if (e.shouldTriggerPopup()) {
            const auto x = e.isShiftDown() ? ParamId::oscBFmAmt : ParamId::oscAWarp;
            return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(x), static_cast<int>(ParamId::oscAPos),
                                          e.position);
        }
        if (!e.isLeftButton())
            return;

        ctx_.setFocus(Focus::oscA);
        if (!plot().contains(e.position)) // the title or the readout, not the ribbon
            return;
        if (e.repeat_click_count >= 2) {
            ctx_.model.beginPair(ParamId::oscAPos, ParamId::oscAWarp);
            ctx_.model.set(ParamId::oscAPos, spec(ParamId::oscAPos).def);
            ctx_.model.set(ParamId::oscAWarp, spec(ParamId::oscAWarp).def);
            ctx_.model.endPair(ParamId::oscAPos, ParamId::oscAWarp);
            redraw();
            return;
        }

        dragging_ = true;
        shiftDrag_ = e.isShiftDown();
        const ParamId xParam = shiftDrag_ ? ParamId::oscBFmAmt : ParamId::oscAWarp;
        ctx_.model.beginPair(xParam, ParamId::oscAPos);
        applyDrag(e.position.x, e.position.y);
        touch_.press();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (wavPressed_) {
            if (!wavDragged_ && ctx_.model.bounceState() == BounceState::ready &&
                std::hypot(e.position.x - wavPressAt_.x, e.position.y - wavPressAt_.y) >= ctx_.px(5.0f)) {
                wavDragged_ = true;
                wavPressed_ = false;
                redraw();
#if defined(__linux__)
                hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
                ctx_.model.startWavDrag();
            }
            return;
        }
        if (!dragging_)
            return;
        applyDrag(e.position.x, e.position.y);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        touch_.mouseUp(e);
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (wavPressed_) {
            const bool click = !wavDragged_ && !e.isCancelled() && chipAt(e.position.x, e.position.y) == 2;
            wavPressed_ = false;
            wavDragged_ = false;
            if (click)
                ctx_.model.prepareWavBounce(true);
            redraw();
            return;
        }
        if (!dragging_)
            return;
        dragging_ = false;
        const ParamId xParam = shiftDrag_ ? ParamId::oscBFmAmt : ParamId::oscAWarp;
        ctx_.model.endPair(xParam, ParamId::oscAPos);
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (dragging_)
            return true;
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        if (const int chip = chipAt(e.position.x, e.position.y); chip == 0 || chip == 1) {
            if (touch_.wheel(e.wheel_delta_y))
                redraw();
            return true;
        }
        if (e.isShiftDown()) {
            const float cur = ctx_.model.get(ParamId::oscBFmAmt);
            ctx_.model.beginNudge(ParamId::oscBFmAmt);
            ctx_.model.set(ParamId::oscBFmAmt, std::clamp(cur + hba::kit::WheelSteps::notches(e) * 0.04f, 0.0f, 1.0f));
            ctx_.model.end(ParamId::oscBFmAmt);
        } else {
            const int cur = choiceOf(ctx_, ParamId::oscATable);
            const int next = std::clamp(cur + wheelSteps_.step(e), 0, kTablesPerBank - 1);
            if (next != cur) {
                ctx_.model.beginNudge(ParamId::oscATable);
                ctx_.model.set(ParamId::oscATable, static_cast<float>(next));
                ctx_.model.end(ParamId::oscATable);
            }
        }
        redraw();
        return true;
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
    static constexpr float kTitleH = 34.0f, kReadoutH = 26.0f;

    // The ribbon's room: its handle never reaches the edge.
    visage::Bounds plot() const {
        const float x = ctx_.px(14.0f), y = ctx_.px(kTitleH) + ctx_.px(8.0f);
        return {x, y, std::max(32.0f, width() - 2.0f * x),
                std::max(32.0f, height() - ctx_.px(kTitleH) - ctx_.px(kReadoutH) - ctx_.px(16.0f))};
    }
    struct Chip {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        const char* label = "";
    };

    void layoutChips() {
        const float ch = ctx_.px(20.0f);
        const float cy = ctx_.px(7.0f);
        const float gap = ctx_.px(5.0f);
        float rx = width() - ctx_.px(10.0f);
        // In a narrow window, at least a finger's square across each.
        const auto across = [this](float w) {
            return ctx_.narrow && ctx_.touch ? std::max(ctx_.px(w), hba::ui::TouchRouter::kSquare) : ctx_.px(w);
        };
        const float wWav = across(68.0f);
        const float wHold = across(44.0f);
        const float wPlay = across(80.0f);
        rx -= wWav;
        chips_[2] = {rx, cy, wWav, ch, "WAV"};
        rx -= (gap + wHold);
        chips_[1] = {rx, cy, wHold, ch, "HOLD"};
        rx -= (gap + wPlay);
        chips_[0] = {rx, cy, wPlay, ch, "PLAY"};
    }

    void activateChip(int chip) {
        if (chip == 0) {
            touch_.togglePlay();
            redraw();
        } else if (chip == 1) {
            touch_.toggleHold();
            redraw();
        } else if (chip == 2) {
            ctx_.model.prepareWavBounce(true);
        }
    }

    int chipAt(float x, float y) {
        layoutChips();
        for (int i = 0; i < static_cast<int>(chips_.size()); ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (x >= c.x && x <= c.x + c.w && y >= c.y && y <= c.y + c.h)
                return i;
        }
        return -1;
    }

    void applyDrag(float px, float py) {
        // Exact inverse of sliceGeometry so the glowing orb stays locked 1:1 under the mouse cursor.
        const visage::Bounds ribbon = plot();
        const float plotX = ribbon.x(), plotY = ribbon.y(), plotW = ribbon.width(), plotH = ribbon.height();
        const float frontY = plotY + 0.82f * plotH;
        const float backY = plotY + 0.22f * plotH;
        const float pos = std::clamp((frontY - py) / std::max(16.0f, frontY - backY), 0.0f, 1.0f);
        const float xL = plotX + lerp(0.02f, 0.14f, pos) * plotW;
        const float xR = plotX + lerp(0.86f, 0.96f, pos) * plotW;
        const float xNorm = std::clamp((px - xL) / std::max(16.0f, xR - xL), 0.0f, 1.0f);

        ctx_.model.set(ParamId::oscAPos, ctx_.model.throughRoutes(ParamId::oscAPos, pos));
        if (shiftDrag_)
            ctx_.model.set(ParamId::oscBFmAmt, ctx_.model.throughRoutes(ParamId::oscBFmAmt, xNorm));
        else
            ctx_.model.set(ParamId::oscAWarp, ctx_.model.throughRoutes(
                                                  ParamId::oscAWarp, std::clamp((xNorm - 0.5f) / 0.42f, -1.0f, 1.0f)));
        redraw();
    }

    Context& ctx_;
    hba::kit::TouchAudition touch_;
    std::array<Chip, 3> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 3> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    int hoverChip_ = -1;
    bool dragging_ = false;
    bool shiftDrag_ = false;
    bool wavPressed_ = false;
    bool wavDragged_ = false;
    visage::Point wavPressAt_{};
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 2. DUAL-FILTER OPTICAL REFRACTION CHAMBER (F1 Amethyst + F2 Cyan + Composite)
// ============================================================================
class DualFilterRefractionCanvas final : public visage::Frame, public Live, public hba::ui::TakesFingers {
  public:
    explicit DualFilterRefractionCanvas(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        for (int i = 0; i < 4; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    const bool active = (choiceOf(ctx_, ParamId::filtRouting) == i);
                    return std::string("Filter routing ") +
                           std::string(choices::filtRouting[static_cast<std::size_t>(i)]) +
                           (active ? ", selected" : "");
                },
                [this, i]() {
                    ctx_.model.begin(ParamId::filtRouting);
                    ctx_.model.set(ParamId::filtRouting, static_cast<float>(i));
                    ctx_.model.end(ParamId::filtRouting);
                    ctx_.setFocus(Focus::filter2);
                    redraw();
                });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
    }
    ~DualFilterRefractionCanvas() override {
        for (int orb = 0; orb < 2; ++orb)
            letGo(orb);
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
        k.add(ctx_.model.get(ParamId::filt1Model));
        k.add(ctx_.model.get(ParamId::filt1Cutoff));
        k.add(ctx_.model.get(ParamId::filt1Res));
        k.add(ctx_.model.get(ParamId::filt1Shape));
        k.add(ctx_.model.get(ParamId::filt2Model));
        k.add(ctx_.model.get(ParamId::filt2Cutoff));
        k.add(ctx_.model.get(ParamId::filt2Res));
        k.add(ctx_.model.get(ParamId::filt2Shape));
        k.add(ctx_.model.get(ParamId::filtRouting));
        k.add(ctx_.model.get(ParamId::filtBalance));
        k.add(ctx_.model.get(ParamId::filtGainComp));
        k.add(static_cast<float>(hoverChip_));
        k.add(static_cast<float>(hoverOrb_));
        if (snap.active) {
            k.add(snap.effectiveF1Hz);
            k.add(snap.effectiveF2Hz);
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
        const Params played = ctx_.model.playedFilters();
        const int f1Idx = played.choice(ParamId::filt1Model);
        const int f2Idx = played.choice(ParamId::filt2Model);
        const int routeIdx = played.choice(ParamId::filtRouting);
        const bool f2Active = (filt2ModelAt(f2Idx) != FilterModel::bypass);

        // Obsidian optical chamber
        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const float topHud = ctx_.px(kNamesH);
        const float gx = ctx_.px(30.0f);
        const float gy = topHud + ctx_.px(8.0f);
        const float gw = std::max(32.0f, w - ctx_.px(42.0f));
        const float gh = std::max(32.0f, h - topHud - ctx_.px(26.0f));

        // Frequency & dB subtle hairlines
        static constexpr std::array<float, 5> kGridHz{50.0f, 200.0f, 1000.0f, 5000.0f, 15000.0f};
        static constexpr std::array<const char*, 5> kGridHzLbl{"50", "200", "1k", "5k", "15k"};
        for (std::size_t i = 0; i < kGridHz.size(); ++i) {
            const float x = gx + freqToUnit(kGridHz[i]) * gw;
            vline(canvas, x, gy, gh, ctx_.px(0.85f), t.inkA(0.055f));
            caps(canvas, ctx_, kGridHzLbl[i], x - ctx_.px(14.0f), gy + gh + ctx_.px(4.0f), ctx_.px(10.0f), 0.34f, 7.6f,
                 visage::Font::kCenter, ctx_.px(28.0f));
        }
        for (const float db : {12.0f, 0.0f, -12.0f, -24.0f}) {
            const float y = dbToY(db, gy, gh);
            hline(canvas, gx, y, gw, ctx_.px(db == 0.0f ? 1.0f : 0.8f), t.inkA(db == 0.0f ? 0.11f : 0.05f));
            char b[16];
            std::snprintf(b, sizeof b, "%+.0f", static_cast<double>(db));
            caps(canvas, ctx_, db == 0.0f ? "0" : b, ctx_.px(4.0f), y - ctx_.px(4.5f), ctx_.px(9.0f), 0.34f, 7.4f,
                 visage::Font::kRight, ctx_.px(22.0f));
        }

        // Live 48-bin output spectrum shimmering under the optical curves
        if (snap.active) {
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float lvl = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                const float bh = lvl * gh * 0.90f;
                const float frac = static_cast<float>(b) / static_cast<float>(kTelemetrySpecBins - 1);
                const float x0 = gx + freqToUnit(spectrumBinHz(static_cast<float>(b) - 0.5f)) * gw;
                const float x1 = gx + freqToUnit(spectrumBinHz(static_cast<float>(b) + 0.5f)) * gw;
                const unsigned col = hba::ui::colour::lerpArgb(prismLight(), cyanLight(), frac);
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.12f + 0.20f * lvl));
                canvas.rectangle(x0, gy + gh - bh, std::max(1.0f, x1 - x0 - 1.1f), bh);
            }
        }

        // Evaluate exact analytical Filter 1, Filter 2, and Dual Composite responses!
        constexpr int kN = hba::dsp::kPicturePoints;
        std::array<float, kN> yF1{}, yF2{}, yDual{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz = static_cast<double>(unitToFreq(u));
            yF1[static_cast<std::size_t>(i)] = dbToY(static_cast<float>(ctx_.model.probeFilter1Db(played, hz)), gy, gh);
            if (f2Active) {
                yF2[static_cast<std::size_t>(i)] =
                    dbToY(static_cast<float>(ctx_.model.probeFilter2Db(played, hz)), gy, gh);
                yDual[static_cast<std::size_t>(i)] =
                    dbToY(static_cast<float>(ctx_.model.probeDualFilterDb(played, hz)), gy, gh);
            } else {
                yDual[static_cast<std::size_t>(i)] = yF1[static_cast<std::size_t>(i)];
            }
        }

        const auto drawCurve = [&](visage::GraphData& data, const std::array<float, kN>& ys, unsigned col,
                                   float widthPx, float fillAlpha) {
            // The box runs past the plot, so that a line along its edge keeps its width.
            const float pad = ctx_.px(4.0f), top = gy - pad, tall = gh + 2.0f * pad;
            if (data.numPoints() != kN)
                data.setNumPoints(kN);
            for (int i = 0; i < kN; ++i)
                data[i] = std::clamp((ys[static_cast<std::size_t>(i)] - top) / tall, 0.0f, 1.0f);
            canvas.setColor(hba::ui::colour::withAlpha(col, fillAlpha));
            canvas.graphFill(data, gx, top, gw, tall, (gy + gh - top) / tall);
            canvas.setColor(col);
            canvas.graphLine(data, gx, top, gw, tall, ctx_.px(widthPx));
        };

        // Draw Filter 1 (amethyst), Filter 2 (cyan), and Composite output (incandescent pearl)
        drawCurve(curves_[0], yF1, hba::ui::colour::withAlpha(prismLight(), f2Active ? 0.72f : 0.96f),
                  f2Active ? 1.45f : 2.1f, f2Active ? 0.065f : 0.12f);
        if (f2Active) {
            drawCurve(curves_[1], yF2, hba::ui::colour::withAlpha(cyanLight(), 0.76f), 1.45f, 0.06f);
            drawCurve(curves_[2], yDual, hba::ui::colour::withAlpha(t.ink, 0.95f), 2.0f, 0.045f);
        }

        // Draggable luminous Pole Orbs (F1 Amethyst, F2 Cyan)
        const auto drawOrb = [&](float hz, float res, float restHz, float restRes, unsigned col, const char* num,
                                 bool lit) {
            const float ox = gx + freqToUnit(hz) * gw;
            const float oy = gy + (1.0f - std::clamp(res, 0.0f, 1.0f)) * gh;
            const float rx = gx + freqToUnit(restHz) * gw;
            const float ry = gy + (1.0f - std::clamp(restRes, 0.0f, 1.0f)) * gh;

            // Subtle vertical drop line to cutoff frequency
            vline(canvas, ox, oy, gy + gh - oy, ctx_.px(0.9f), hba::ui::colour::withAlpha(col, 0.25f));

            const float haloR = ctx_.px(lit ? 15.0f : 11.5f);
            canvas.setColor(hba::ui::colour::withAlpha(col, lit ? 0.30f : 0.18f));
            canvas.circle(ox - haloR, oy - haloR, 2.0f * haloR);

            const float ringR = ctx_.px(lit ? 8.2f : 7.0f);
            canvas.setColor(hba::ui::colour::withAlpha(t.ink, 0.88f));
            canvas.ring(rx - ringR, ry - ringR, 2.0f * ringR, ctx_.px(1.45f));

            const float coreR = ctx_.px(5.2f);
            canvas.setColor(col);
            canvas.circle(ox - coreR, oy - coreR, 2.0f * coreR);
            caps(canvas, ctx_, num, ox - ctx_.px(6.0f), oy - ctx_.px(4.2f), ctx_.px(9.0f), 0.98f, 7.2f,
                 visage::Font::kCenter, ctx_.px(12.0f), 0xff09090bu);
        };

        const Params& rest = ctx_.model.restParams();
        drawOrb(played[ParamId::filt1Cutoff], played[ParamId::filt1Res], rest[ParamId::filt1Cutoff],
                rest[ParamId::filt1Res], prismLight(), "1", hoverOrb_ == 0 || held(0));
        if (f2Active) {
            drawOrb(played[ParamId::filt2Cutoff], played[ParamId::filt2Res], rest[ParamId::filt2Cutoff],
                    rest[ParamId::filt2Res], cyanLight(), "2", hoverOrb_ == 1 || held(1));
        }

        // Top HUD Bar: F1 & F2 badges + clickable Routing pills
        canvas.setColor(0xdc0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, topHud, r);
        hline(canvas, 0.0f, topHud, w, ctx_.px(1.0f), t.inkA(0.08f));

        const std::string f1Name = filter1Name(f1Idx);
        const std::string f2Name = "F2  " + upper(choices::filt2Model[static_cast<std::size_t>(f2Idx)]);
        const float f2X = filter2NameX(f1Name);
        // A name that would run under the routing pills (a narrow card) is left to the station tabs, which name both.
        layoutChips();
        const float room = chips_[0].x - ctx_.px(8.0f);
        if (ctx_.px(12.0f) + capsWidth(ctx_, f1Name, 8.8f) <= room)
            caps(canvas, ctx_, f1Name, ctx_.px(12.0f), ctx_.px(10.0f), ctx_.px(12.0f), 0.95f, 8.8f, visage::Font::kLeft,
                 0.0f, prismLight());
        if (f2X + capsWidth(ctx_, f2Name, 8.8f) <= room)
            caps(canvas, ctx_, f2Name, f2X, ctx_.px(10.0f), ctx_.px(12.0f), f2Active ? 0.92f : 0.36f, 8.8f,
                 visage::Font::kLeft, 0.0f, f2Active ? cyanLight() : t.ink);

        for (int i = 0; i < 4; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            const bool active = (routeIdx == i);
            const bool hov = (hoverChip_ == i);
            const unsigned ac = (i == 3) ? goldLight() : t.accent;
            canvas.setColor(active ? hba::ui::colour::withAlpha(ac, 0.22f) : (hov ? t.inkA(0.10f) : t.inkA(0.04f)));
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(active ? hba::ui::colour::withAlpha(ac, 0.58f) : t.inkA(hov ? 0.20f : 0.08f));
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), ctx_.px(0.9f));
            caps(canvas, ctx_, c.label, c.x, c.y + ctx_.px(4.5f), ctx_.px(10.0f),
                 active ? 0.98f : (hov ? 0.85f : 0.56f), 7.8f, visage::Font::kCenter, c.w, active ? ac : t.ink);
        }

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverChip_ = chipAt(e.position.x, e.position.y);
        hoverOrb_ = (hoverChip_ < 0) ? nearestOrb(e.position.x, e.position.y) : -1;
        if (hoverChip_ >= 0) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::filtRouting),
                          "Switch dual-filter signal topology (Series, Parallel, Split, or Cross-Feedback).");
        } else if (hoverOrb_ == 1) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::filt2Cutoff),
                          "Drag Filter 2 orb for Cutoff (X) and Resonance (Y). Wheel adjusts Filter 2 Shape.");
        } else {
            ctx_.hoverTip(
                *this, static_cast<int>(ParamId::filt1Cutoff),
                "Drag Filter 1 or Filter 2 orbs directly for Cutoff (X) and Resonance (Y). Wheel adjusts Shape.");
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hoverChip_ = -1;
        hoverOrb_ = -1;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (orbOf(0) >= 0)
            return;
        press(0, e);
    }

    void mouseDrag(const visage::MouseEvent& e) override { fingerDrag(0, e); }

    void mouseUp(const visage::MouseEvent& e) override {
        if (e.isLeftButton() || e.isCancelled())
            fingerUp(0, e);
    }

    // A finger on each orb moves both at once (the mouse is finger 0).
    bool fingerDown(int finger, const visage::MouseEvent& e) override { return press(finger, e); }

    void fingerDrag(int finger, const visage::MouseEvent& e) override {
        if (const int orb = orbOf(finger); orb >= 0)
            applyDrag(orb, e.position.x, e.position.y);
    }

    void fingerUp(int finger, const visage::MouseEvent&) override {
        if (const int orb = orbOf(finger); orb >= 0)
            letGo(orb);
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (held(0) || held(1))
            return true;
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        const int orb = nearestOrb(e.position.x, e.position.y);
        const ParamId shp = (orb == 1) ? ParamId::filt2Shape : ParamId::filt1Shape;
        const float turn = hba::kit::WheelSteps::notches(e);
        const float cur = ctx_.model.get(shp);
        ctx_.model.beginNudge(shp);
        ctx_.model.set(shp, std::clamp(cur + turn * 0.04f, 0.0f, 1.0f));
        ctx_.model.end(shp);
        redraw();
        return true;
    }

  private:
    static constexpr float kNamesH = 30.0f;
    struct Chip {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        const char* label = "";
    };

    void layoutChips() {
        const float ch = ctx_.px(19.0f);
        const float cy = ctx_.px(5.5f);
        const float gap = ctx_.px(4.0f);
        static constexpr std::array<const char*, 4> kLbl{"SERIES", "PARALLEL", "SPLIT", "CROSS-FB"};
        static constexpr std::array<float, 4> kW{58.0f, 72.0f, 48.0f, 74.0f};
        float rx = width() - ctx_.px(10.0f);
        for (int i = 3; i >= 0; --i) {
            // In a narrow window, at least a finger's square across each.
            const float cw = ctx_.narrow && ctx_.touch
                                 ? std::max(ctx_.px(kW[static_cast<std::size_t>(i)]), hba::ui::TouchRouter::kSquare)
                                 : ctx_.px(kW[static_cast<std::size_t>(i)]);
            rx -= cw;
            chips_[static_cast<std::size_t>(i)] = {rx, cy, cw, ch, kLbl[static_cast<std::size_t>(i)]};
            rx -= gap;
        }
    }

    int chipAt(float x, float y) {
        layoutChips();
        for (int i = 0; i < 4; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (x >= c.x && x <= c.x + c.w && y >= c.y && y <= c.y + c.h)
                return i;
        }
        return -1;
    }

    int nearestOrb(float px, float py) const {
        const bool f2Active = (filt2ModelAt(choiceOf(ctx_, ParamId::filt2Model)) != FilterModel::bypass);
        if (!f2Active)
            return 0;
        const float topHud = ctx_.px(kNamesH);
        const float gx = ctx_.px(30.0f);
        const float gy = topHud + ctx_.px(8.0f);
        const float gw = std::max(32.0f, width() - ctx_.px(42.0f));
        const float gh = std::max(32.0f, height() - topHud - ctx_.px(26.0f));
        const Params& rest = ctx_.model.restParams();
        const float x1 = gx + freqToUnit(rest[ParamId::filt1Cutoff]) * gw;
        const float y1 = gy + (1.0f - std::clamp(rest[ParamId::filt1Res], 0.0f, 1.0f)) * gh;
        const float x2 = gx + freqToUnit(rest[ParamId::filt2Cutoff]) * gw;
        const float y2 = gy + (1.0f - std::clamp(rest[ParamId::filt2Res], 0.0f, 1.0f)) * gh;
        const float d1 = (px - x1) * (px - x1) + (py - y1) * (py - y1);
        const float d2 = (px - x2) * (px - x2) + (py - y2) * (py - y2);
        return (d2 < d1) ? 1 : 0;
    }

    static std::string filter1Name(int model) {
        return "F1  " + upper(choices::filt1Model[static_cast<std::size_t>(model)]);
    }
    float filter2NameX(const std::string& filter1) const {
        return std::max(ctx_.px(148.0f), ctx_.px(34.0f) + textWidth(ctx_, filter1, 9.5f, Weight::semibold) * 1.32f);
    }
    // The filter whose name a press in the names' row is on or after.
    int namedFilter(float x) const {
        return x >= filter2NameX(filter1Name(choiceOf(ctx_, ParamId::filt1Model))) ? 1 : 0;
    }

    static ParamId cutoffOf(int orb) { return orb == 1 ? ParamId::filt2Cutoff : ParamId::filt1Cutoff; }
    static ParamId resonanceOf(int orb) { return orb == 1 ? ParamId::filt2Res : ParamId::filt1Res; }
    bool held(int orb) const { return orbFinger_[static_cast<std::size_t>(orb)] >= 0; }
    int orbOf(int finger) const {
        for (int orb = 0; orb < 2; ++orb)
            if (orbFinger_[static_cast<std::size_t>(orb)] == finger)
                return orb;
        return -1;
    }

    // Whether the finger stays the graph's, holding the nearest orb no other finger holds.
    bool press(int finger, const visage::MouseEvent& e) {
        ctx_.hideTip();
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip >= 0) {
            if (e.shouldTriggerPopup()) {
                hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::filtRouting), e.position);
                return false;
            }
            ctx_.model.begin(ParamId::filtRouting);
            ctx_.model.set(ParamId::filtRouting, static_cast<float>(chip));
            ctx_.model.end(ParamId::filtRouting);
            ctx_.setFocus(Focus::filter2);
            redraw();
            return false;
        }

        // The row of the filters' names is not the graph: a press there opens the page of the filter named, on or off,
        // or its menu, and holds no orb.
        const bool named = e.position.y < ctx_.px(kNamesH);
        int orb = named ? namedFilter(e.position.x) : nearestOrb(e.position.x, e.position.y);
        if (!named) {
            if (held(orb))
                orb = 1 - orb;
            const bool filter2 = filt2ModelAt(choiceOf(ctx_, ParamId::filt2Model)) != FilterModel::bypass;
            if (held(orb) || (orb == 1 && !filter2))
                return false;
        }
        const ParamId cutId = cutoffOf(orb), resId = resonanceOf(orb);

        if (e.shouldTriggerPopup()) {
            hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(cutId), static_cast<int>(resId), e.position);
            return false;
        }
        if (!e.isLeftButton())
            return false;

        if (named) {
            ctx_.openStation(orb == 1 ? Focus::filter2 : Focus::filter1);
            return true; // so that a finger kept there opens the menu
        }
        ctx_.setFocus(orb == 1 ? Focus::filter2 : Focus::filter1);
        if (e.repeat_click_count >= 2) {
            ctx_.model.beginPair(cutId, resId);
            ctx_.model.set(cutId, spec(cutId).def);
            ctx_.model.set(resId, spec(resId).def);
            ctx_.model.endPair(cutId, resId);
            redraw();
            return false;
        }

        orbFinger_[static_cast<std::size_t>(orb)] = finger;
        ctx_.model.beginPair(cutId, resId);
        applyDrag(orb, e.position.x, e.position.y);
        return true;
    }

    void letGo(int orb) {
        if (!held(orb))
            return;
        orbFinger_[static_cast<std::size_t>(orb)] = -1;
        ctx_.model.endPair(cutoffOf(orb), resonanceOf(orb));
        redraw();
    }

    void applyDrag(int orb, float px, float py) {
        const float topHud = ctx_.px(kNamesH);
        const float gx = ctx_.px(30.0f);
        const float gy = topHud + ctx_.px(8.0f);
        const float gw = std::max(32.0f, width() - ctx_.px(42.0f));
        const float gh = std::max(32.0f, height() - topHud - ctx_.px(26.0f));
        const float u = std::clamp((px - gx) / gw, 0.0f, 1.0f);
        const float v = std::clamp(1.0f - (py - gy) / gh, 0.0f, 1.0f);
        const ParamId cutId = cutoffOf(orb), resId = resonanceOf(orb);
        ctx_.model.set(cutId, ctx_.model.throughRoutes(cutId, static_cast<double>(unitToFreq(u))));
        ctx_.model.set(resId, ctx_.model.throughRoutes(resId, v));
        redraw();
    }

    Context& ctx_;
    std::array<Chip, 4> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 4> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    int hoverChip_ = -1;
    int hoverOrb_ = -1;
    std::array<visage::GraphData, 3> curves_{}; // filter 1, filter 2 and both
    std::array<int, 2> orbFinger_{-1, -1}; // the finger holding each orb (the mouse is 0), -1 for none
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 3. INTER-STAGE ADAA1 SHAPER TRANSFER & FILTER FM CARD
// ============================================================================
class ShaperTransferCard final : public visage::Frame, public Live {
  public:
    explicit ShaperTransferCard(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        for (int i = 0; i < kShapers; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    const bool active = (choiceOf(ctx_, ParamId::driveMode) == i);
                    return std::string("Shaper ") + std::string(choices::driveMode[static_cast<std::size_t>(i)]) +
                           (active ? ", selected" : "");
                },
                [this, i]() {
                    ctx_.model.begin(ParamId::driveMode);
                    ctx_.model.set(ParamId::driveMode, static_cast<float>(i));
                    ctx_.model.end(ParamId::driveMode);
                    ctx_.setFocus(Focus::filter1);
                    redraw();
                });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
    }
    ~ShaperTransferCard() override {
        if (dragging_) {
            dragging_ = false;
            ctx_.model.endPair(ParamId::driveAmt, ParamId::filt1FmAmt);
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
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::driveMode));
        k.add(ctx_.model.get(ParamId::driveAmt));
        k.add(ctx_.model.get(ParamId::filt1FmAmt));
        k.add(static_cast<float>(hoverChip_));
        if (snap.active)
            k.add(snap.peakL + snap.strikeActivity);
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
        const Params played = ctx_.model.playedParams();
        const int modeIdx = played.choice(ParamId::driveMode);
        const auto mode = static_cast<DriveMode>(modeIdx);
        const float drive = std::clamp(played[ParamId::driveAmt], 0.0f, 1.0f);
        const float fFm = std::clamp(played[ParamId::filt1FmAmt], 0.0f, 1.0f);

        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const float topH = ctx_.px(kTopH);
        hline(canvas, 0.0f, topH, w, ctx_.px(1.0f), t.inkA(0.07f));
        layoutChips();
        const bool titled = titleEnd() <= chips_.front().x + 1.0f; // a frame's width rounds to a pixel
        if (titled)
            caps(canvas, ctx_, kTitle, ctx_.px(kTitleX), ctx_.px(8.5f), ctx_.px(11.0f), 0.78f, kTitleSize,
                 visage::Font::kLeft, 0.0f, goldLight());

        for (int i = 0; i < kShapers; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            const bool active = (modeIdx == i);
            const bool hov = (hoverChip_ == i);
            canvas.setColor(active ? hba::ui::colour::withAlpha(goldLight(), 0.22f)
                                   : (hov ? t.inkA(0.10f) : t.inkA(0.035f)));
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(3.5f));
            canvas.setColor(active ? hba::ui::colour::withAlpha(goldLight(), 0.55f) : t.inkA(0.08f));
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(3.5f), ctx_.px(0.8f));
            caps(canvas, ctx_, c.label, c.x, c.y + ctx_.px(3.5f), ctx_.px(9.0f), active ? 0.98f : 0.54f, 7.2f,
                 visage::Font::kCenter, c.w, active ? goldLight() : t.ink);
        }

        // Exact analytical ADAA1 transfer curve plot (left square) + Drive / Filter FM readouts (right)
        const float px0 = ctx_.px(kPlotX);
        const float py0 = topH + ctx_.px(kPlotGap);
        const float pw = ctx_.px(kPlotW);
        const float ph = h - topH - ctx_.px(16.0f);
        const float midX = px0 + pw * 0.5f;
        const float midY = py0 + ph * 0.5f;
        const float unit = ph * 0.45f; // full scale, with room above it for what a shaper adds

        hline(canvas, px0, midY, pw, ctx_.px(0.8f), t.inkA(0.08f));
        vline(canvas, midX, py0, ph, ctx_.px(0.8f), t.inkA(0.08f));
        // Unity diagonal reference y = x
        canvas.setColor(t.inkA(0.11f));
        canvas.segment(px0, midY + unit, px0 + pw, midY - unit, ctx_.px(0.9f), false);

        // Exact shaper transfer curve evalShaperTransfer
        constexpr int kSteps = 64;
        float prevX = 0.0f, prevY = 0.0f;
        const unsigned curveCol = (mode == DriveMode::clean) ? t.inkA(0.65f) : goldLight();
        canvas.setColor(curveCol);
        for (int i = 0; i <= kSteps; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kSteps);
            const double xIn = -1.0 + 2.0 * static_cast<double>(u);
            const double yOut = std::clamp(evalShaperTransfer(mode, static_cast<double>(drive), xIn), -1.05, 1.05);
            const float x = px0 + u * pw;
            const float y = midY - static_cast<float>(yOut) * unit;
            if (i > 0)
                canvas.segment(prevX, prevY, x, y, ctx_.px(1.8f), true);
            prevX = x;
            prevY = y;
        }

        // Right-side clean dual gauges for Drive Amt & Audio-Rate Filter FM
        const float rx = gaugeX();
        const float rw = gaugeW();
        const auto drawMiniGauge = [&](float y, const char* lbl, float val, unsigned col, float lblX) {
            char vbuf[16];
            std::snprintf(vbuf, sizeof vbuf, "%.0f%%", static_cast<double>(val * 100.0f));
            caps(canvas, ctx_, lbl, lblX, y, ctx_.px(10.0f), 0.52f, 7.8f);
            text(canvas, ctx_, vbuf, rx, y - ctx_.px(1.0f), rw, ctx_.px(12.0f), 9.5f, 0.90f, Weight::medium,
                 visage::Font::kRight);
            const float barY = y + ctx_.px(15.0f);
            canvas.setColor(t.inkA(0.10f));
            canvas.roundedRectangle(rx, barY, rw, ctx_.px(4.0f), ctx_.px(2.0f));
            canvas.setColor(col);
            canvas.roundedRectangle(rx, barY, rw * std::clamp(val, 0.0f, 1.0f), ctx_.px(4.0f), ctx_.px(2.0f));
        };
        // A title the buttons leave no room for heads the Drive gauge instead: SHAPER DRIVE.
        float driveX = rx;
        if (!titled) {
            caps(canvas, ctx_, kTitle, rx, gaugeY(0), ctx_.px(10.0f), 0.78f, 7.8f, visage::Font::kLeft, 0.0f,
                 goldLight());
            driveX += capsWidth(ctx_, kTitle, 7.8f) + ctx_.px(kTitleGap);
        }
        drawMiniGauge(gaugeY(0), "DRIVE", drive, goldLight(), driveX);
        drawMiniGauge(gaugeY(1), "FILT FM", fFm, cyanLight(), rx);
        if (h - ctx_.px(16.0f) >= gaugeY(1) + ctx_.px(kGaugeH + 9.0f)) // a card shortened for fingers has no room
            caps(canvas, ctx_, "DRAG X DRIVE · Y FM", rx, h - ctx_.px(16.0f), ctx_.px(10.0f), 0.34f, 7.2f);

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverChip_ = chipAt(e.position.x, e.position.y);
        const bool overFm = isOverFiltFm(e.position.x, e.position.y);
        ctx_.hoverTip(*this, static_cast<int>(overFm ? ParamId::filt1FmAmt : ParamId::driveAmt),
                      "Click curve chip to select inter-stage ADAA1 shaper. Drag X for Drive, Y for Filter 1 FM. "
                      "Double-click resets. Wheel nudges Drive (or Filter FM over gauge / with Shift).");
    }
    void mouseExit(const visage::MouseEvent&) override {
        hoverChip_ = -1;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragging_)
            return;
        ctx_.hideTip();
        const int chip = chipAt(e.position.x, e.position.y);
        if (e.shouldTriggerPopup()) {
            if (chip >= 0)
                return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::driveMode), e.position);
            if (e.position.x < gaugeX())
                return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(ParamId::driveAmt),
                                              static_cast<int>(ParamId::filt1FmAmt), e.position);
            const ParamId target = isOverFiltFm(e.position.x, e.position.y) ? ParamId::filt1FmAmt : ParamId::driveAmt;
            return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(target), e.position);
        }
        if (chip >= 0) {
            ctx_.model.begin(ParamId::driveMode);
            ctx_.model.set(ParamId::driveMode, static_cast<float>(chip));
            ctx_.model.end(ParamId::driveMode);
            ctx_.setFocus(Focus::filter1);
            redraw();
            return;
        }
        if (!e.isLeftButton())
            return;
        ctx_.setFocus(Focus::filter1);
        if (e.position.y < ctx_.px(kTopH)) // the title's row, not the graph
            return;
        if (e.repeat_click_count >= 2) {
            ctx_.model.beginPair(ParamId::driveAmt, ParamId::filt1FmAmt);
            ctx_.model.set(ParamId::driveAmt, spec(ParamId::driveAmt).def);
            ctx_.model.set(ParamId::filt1FmAmt, spec(ParamId::filt1FmAmt).def);
            ctx_.model.endPair(ParamId::driveAmt, ParamId::filt1FmAmt);
            redraw();
            return;
        }
        dragging_ = true;
        ctx_.model.beginPair(ParamId::driveAmt, ParamId::filt1FmAmt);
        applyDrag(e.position.x, e.position.y);
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_)
            applyDrag(e.position.x, e.position.y);
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (!dragging_ || (!e.isLeftButton() && !e.isCancelled()))
            return;
        dragging_ = false;
        ctx_.model.endPair(ParamId::driveAmt, ParamId::filt1FmAmt);
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (dragging_)
            return true;
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        const ParamId target =
            (e.isShiftDown() || isOverFiltFm(e.position.x, e.position.y)) ? ParamId::filt1FmAmt : ParamId::driveAmt;
        const float turn = hba::kit::WheelSteps::notches(e);
        const float cur = ctx_.model.get(target);
        ctx_.model.beginNudge(target);
        ctx_.model.set(target, std::clamp(cur + turn * 0.04f, 0.0f, 1.0f));
        ctx_.model.end(target);
        redraw();
        return true;
    }

    // How wide a card its buttons need, with its title before them or without.
    float rowWidth(bool titled) const {
        const float buttons = static_cast<float>(kShapers) * chipWidth() +
                              static_cast<float>(kShapers - 1) * ctx_.px(kChipGap) + ctx_.px(kRowMargin);
        return buttons + (titled ? titleEnd() : ctx_.px(kRowMargin));
    }

  private:
    static constexpr int kShapers = static_cast<int>(DriveMode::count);
    static constexpr const char* kTitle = "SHAPER";
    static constexpr float kTitleX = 10.0f, kTitleSize = 8.2f, kTitleGap = 7.0f, kChipGap = 3.5f, kRowMargin = 8.0f;
    float chipWidth() const { return ctx_.touchPx(34.0f); }
    // Where the first button may start after the title.
    float titleEnd() const { return ctx_.px(kTitleX) + capsWidth(ctx_, kTitle, kTitleSize) + ctx_.px(kTitleGap); }
    // The two gauges beside the transfer curve, Drive above Filter FM: a label and value line with its bar beneath. In
    // a card too short for them where they are designed (a deck grown for fingers) they share its room evenly.
    static constexpr float kTopH = 26.0f, kPlotX = 14.0f, kPlotGap = 8.0f, kPlotW = 144.0f;
    static constexpr float kGaugeH = 19.0f, kGaugePitch = 34.0f;
    float gaugeRoom() const { return (height() / ctx_.scale - kTopH - 2.0f * kGaugeH) / 3.0f; }
    float gaugePitch() const { return std::min(kGaugePitch, kGaugeH + gaugeRoom()); }
    float gaugeX() const { return ctx_.px(kPlotX + kPlotW + 16.0f); }
    float gaugeW() const { return std::max(40.0f, width() - gaugeX() - ctx_.px(12.0f)); }
    float gaugeY(int gauge) const {
        return ctx_.px(kTopH + std::min(kPlotGap + 6.0f, gaugeRoom()) + gaugePitch() * static_cast<float>(gauge));
    }
    // Over the Filter FM gauge: its own lines, out to halfway to the Drive gauge above it and as far below.
    bool isOverFiltFm(float x, float y) const {
        const float reach = ctx_.px(0.5f * (gaugePitch() - kGaugeH));
        return x >= gaugeX() - reach && x <= gaugeX() + gaugeW() + reach && y >= gaugeY(1) - reach &&
               y <= gaugeY(1) + ctx_.px(kGaugeH) + reach;
    }
    struct Chip {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        const char* label = "";
    };
    void layoutChips() {
        static constexpr std::array<const char*, kShapers> kLbl{"CLN", "QRT", "CUB", "WRP", "SIN"};
        const float ch = ctx_.px(16.0f);
        const float cy = ctx_.px(5.0f);
        const float cw = chipWidth();
        const float gap = ctx_.px(kChipGap);
        float rx = width() - ctx_.px(kRowMargin);
        for (int i = kShapers - 1; i >= 0; --i) {
            rx -= cw;
            chips_[static_cast<std::size_t>(i)] = {rx, cy, cw, ch, kLbl[static_cast<std::size_t>(i)]};
            rx -= gap;
        }
    }
    int chipAt(float x, float y) {
        layoutChips();
        for (int i = 0; i < kShapers; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (x >= c.x && x <= c.x + c.w && y >= c.y && y <= c.y + c.h)
                return i;
        }
        return -1;
    }
    void applyDrag(float px, float py) {
        const float u = std::clamp((px - ctx_.px(12.0f)) / std::max(16.0f, width() - ctx_.px(24.0f)), 0.0f, 1.0f);
        const float v =
            std::clamp(1.0f - (py - ctx_.px(28.0f)) / std::max(16.0f, height() - ctx_.px(38.0f)), 0.0f, 1.0f);
        ctx_.model.set(ParamId::driveAmt, ctx_.model.throughRoutes(ParamId::driveAmt, u));
        ctx_.model.set(ParamId::filt1FmAmt, ctx_.model.throughRoutes(ParamId::filt1FmAmt, v));
        redraw();
    }

    Context& ctx_;
    std::array<Chip, kShapers> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, kShapers> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    int hoverChip_ = -1;
    bool dragging_ = false;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 4. STEREO BLOOM LISSAJOUS & 12-VOICE CONSTELLATION CARD
// ============================================================================
class StereoBloomCard final : public visage::Frame, public Live {
  public:
    explicit StereoBloomCard(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~StereoBloomCard() override {
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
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

        const float topH = ctx_.px(26.0f);
        hline(canvas, 0.0f, topH, w, ctx_.px(1.0f), t.inkA(0.07f));
        caps(canvas, ctx_, kTitle, ctx_.px(10.0f), ctx_.px(8.5f), ctx_.px(11.0f), 0.78f, 8.2f, visage::Font::kLeft,
             0.0f, cyanLight());

        // Where the two would meet (a narrow card) the voice mode is left to the ENV station's tab, which names it.
        std::string voices = voicesText(snap.activeVoices, choiceOf(ctx_, ParamId::voiceMode));
        if (headWidth(voices) > w)
            voices = voicesText(snap.activeVoices);
        caps(canvas, ctx_, voices, w - ctx_.px(110.0f), ctx_.px(8.5f), ctx_.px(11.0f), 0.46f, 7.6f,
             visage::Font::kRight, ctx_.px(100.0f));

        // Left: Stereo Lissajous Phase Scope
        const float scSize = h - topH - ctx_.px(16.0f);
        const float cx = ctx_.px(16.0f) + scSize * 0.5f;
        const float cy = topH + ctx_.px(8.0f) + scSize * 0.5f;
        const float rad = scSize * 0.46f;

        canvas.setColor(t.inkA(0.08f));
        canvas.ring(cx - rad, cy - rad, 2.0f * rad, ctx_.px(0.9f));
        canvas.segment(cx - rad * 0.7f, cy - rad * 0.7f, cx + rad * 0.7f, cy + rad * 0.7f, ctx_.px(0.75f), false);
        canvas.segment(cx - rad * 0.7f, cy + rad * 0.7f, cx + rad * 0.7f, cy - rad * 0.7f, ctx_.px(0.75f), false);

        if (snap.active) {
            // Live M/S rotated vectorscope from outWaveL / outWaveR
            float pxPrev = cx, pyPrev = cy;
            for (int i = 0; i < kTelemetryWavePts; ++i) {
                const float l = snap.outWaveL[static_cast<std::size_t>(i)];
                const float rv = snap.outWaveR[static_cast<std::size_t>(i)];
                const float mid = std::clamp(0.707f * (l + rv), -1.0f, 1.0f);
                const float side = std::clamp(0.707f * (l - rv), -1.0f, 1.0f);
                const float px = cx + side * rad * 0.95f;
                const float py = cy - mid * rad * 0.95f;
                if (i > 0) {
                    const float frac = static_cast<float>(i) / static_cast<float>(kTelemetryWavePts - 1);
                    const unsigned col = hba::ui::colour::lerpArgb(prismLight(), cyanLight(), frac);
                    canvas.setColor(hba::ui::colour::withAlpha(col, 0.25f + 0.55f * frac));
                    canvas.segment(pxPrev, pyPrev, px, py, ctx_.px(1.3f), true);
                }
                pxPrev = px;
                pyPrev = py;
            }
        }

        // Right: 12-Voice Crystal Matrix (4x3 cells) + Stereo Correlation Bar. A card too short for three rows over
        // the bar (a deck grown for fingers) shows two of six.
        const float vx0 = ctx_.px(26.0f) + scSize;
        const float vw = std::max(60.0f, w - vx0 - ctx_.px(12.0f));
        const float barY = h - ctx_.px(15.0f);
        constexpr float kRowGap = 4.5f;
        const float room = (barY - topH) / ctx_.scale; // design pixels, as the rows are
        const bool threeRows = room >= 12.0f + 3.0f * (15.0f + kRowGap);
        const int columns = threeRows ? 4 : 6;
        const float cellW = (vw - ctx_.px(4.0f * static_cast<float>(columns - 1))) / static_cast<float>(columns);
        const float tall = threeRows ? 15.0f : std::min(15.0f, (room - 3.0f * kRowGap) * 0.5f);
        const float cellH = ctx_.px(tall);
        const float vy0 = topH + ctx_.px(threeRows ? 12.0f : (room - 2.0f * tall - kRowGap) * 0.5f);

        for (int vi = 0; vi < kMaxVoices; ++vi) {
            const int col = vi % columns;
            const int row = vi / columns;
            const float x = vx0 + static_cast<float>(col) * (cellW + ctx_.px(4.0f));
            const float y = vy0 + static_cast<float>(row) * (cellH + ctx_.px(kRowGap));
            const auto& vo = snap.voices[static_cast<std::size_t>(vi)];
            const float env = vo.active ? std::clamp(vo.ampEnv, 0.0f, 1.0f) : 0.0f;
            const unsigned cellCol =
                vo.active ? hba::ui::colour::lerpArgb(prismLight(), cyanLight(), std::clamp(vo.fltEnv, 0.0f, 1.0f))
                          : t.ink;
            canvas.setColor(vo.active ? hba::ui::colour::withAlpha(cellCol, 0.22f + 0.52f * env) : t.inkA(0.04f));
            canvas.roundedRectangle(x, y, cellW, cellH, ctx_.px(3.0f));
            canvas.setColor(vo.active ? hba::ui::colour::withAlpha(cellCol, 0.72f) : t.inkA(0.08f));
            canvas.roundedRectangleBorder(x, y, cellW, cellH, ctx_.px(3.0f), ctx_.px(0.8f));
            if (vo.active && env > 0.05f) {
                caps(canvas, ctx_, midiNoteName(vo.midiNote), x, y + ctx_.px((tall - 8.0f) * 0.5f), ctx_.px(9.0f),
                     0.94f, 7.0f, visage::Font::kCenter, cellW, t.ink);
            }
        }

        // Stereo correlation meter at bottom right
        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangle(vx0, barY, vw, ctx_.px(4.0f), ctx_.px(2.0f));
        vline(canvas, vx0 + vw * 0.5f, barY - ctx_.px(1.0f), ctx_.px(6.0f), ctx_.px(1.0f), t.inkA(0.24f));
        // The scope and the correlation are of the sound: with nothing sounding there is nothing to draw.
        if (snap.active) {
            const float corr = std::clamp(snap.stereoCorr, -1.0f, 1.0f);
            const float dotX = vx0 + 0.5f * (corr + 1.0f) * vw;
            canvas.setColor(corr >= 0.0f ? cyanLight() : goldLight());
            canvas.circle(dotX - ctx_.px(3.0f), barY - ctx_.px(1.0f), ctx_.px(6.0f));
        }

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent&) override {
        ctx_.hoverTip(*this, static_cast<int>(ParamId::chorusMix),
                      "Live M/S stereo phase bloom and 12-voice polyphony lattice. Click to open Space & Output.");
    }
    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }
    void mouseDown(const visage::MouseEvent&) override {
        ctx_.hideTip();
        ctx_.openStation(Focus::space);
    }

    // How wide a card its head needs, with every voice sounding in the voice mode of the longest name.
    float headWidth() const {
        float widest = 0.0f;
        for (int mode = 0; mode < static_cast<int>(choices::voiceMode.size()); ++mode)
            widest = std::max(widest, headWidth(voicesText(kMaxVoices, mode)));
        return widest;
    }

  private:
    static constexpr const char* kTitle = "STEREO BLOOM";
    static std::string voicesText(int active, int mode = -1) {
        std::string s = std::to_string(active) + "/" + std::to_string(kMaxVoices) + " V";
        if (mode >= 0)
            s += "  ·  " + upper(choices::voiceMode[static_cast<std::size_t>(mode)]);
        return s;
    }
    float headWidth(const std::string& voices) const {
        return ctx_.px(28.0f) + capsWidth(ctx_, kTitle, 8.2f) + capsWidth(ctx_, voices, 7.6f);
    }

    Context& ctx_;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 5. STATION NAVIGATION STRIP (OSC A · OSC B · FILTER 1 · FILTER 2 · ENV · SPACE)
// ============================================================================
class StationStrip final : public visage::Frame, public Live {
  public:
    explicit StationStrip(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr const char* kNames[kStationCount] = {"Osc A",    "Osc B",     "Filter 1",
                                                              "Filter 2", "Envelopes", "Space"};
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
        k.add(ctx_.model.get(ParamId::oscABank));
        k.add(ctx_.model.get(ParamId::oscATable));
        k.add(ctx_.model.get(ParamId::oscBShape));
        k.add(ctx_.model.get(ParamId::oscBFmAmt));
        k.add(ctx_.model.get(ParamId::filt1Model));
        k.add(ctx_.model.get(ParamId::filt2Model));
        k.add(ctx_.model.get(ParamId::voiceMode));
        k.add(ctx_.model.get(ParamId::echoMix));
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
            const unsigned accent = (i == 1 || i == 3) ? cyanLight() : t.accent;

            if (active || hov) {
                canvas.setColor(active ? hba::ui::colour::withAlpha(accent, 0.12f) : t.inkA(0.05f));
                canvas.roundedRectangle(tab.x, ctx_.px(2.0f), tab.w, h - ctx_.px(4.0f), ctx_.px(5.0f));
            }
            caps(canvas, ctx_, tab.title, tab.x + ctx_.px(8.0f), ctx_.px(7.5f), ctx_.px(10.0f),
                 active ? 0.98f : (hov ? 0.85f : 0.60f), 8.6f, visage::Font::kLeft, 0.0f, active ? accent : t.ink);
            const float subW = tab.w - ctx_.px(12.0f);
            text(canvas, ctx_, hba::kit::fitText(ctx_, sub, subW, 9.5f), tab.x + ctx_.px(8.0f), ctx_.px(19.0f), subW,
                 ctx_.px(13.0f), 9.5f, active ? 0.78f : 0.42f);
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
        const float gap = ctx_.px(5.0f);
        const float tabW = (w - static_cast<float>(kStationCount - 1) * gap) / static_cast<float>(kStationCount);
        static constexpr const char* kTitles[kStationCount] = {"OSC A",    "OSC B", "FILTER 1",
                                                               "FILTER 2", "ENV",   "SPACE"};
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
            return std::string(choices::wavetable[static_cast<std::size_t>(choiceOf(ctx_, ParamId::oscATable))]) +
                   (choiceOf(ctx_, ParamId::oscABank) ? " II" : "");
        if (i == 1) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "FM %.0f%%",
                          static_cast<double>(ctx_.model.get(ParamId::oscBFmAmt) * 100.0f));
            return buf;
        }
        if (i == 2)
            return std::string(choices::filt1Model[static_cast<std::size_t>(choiceOf(ctx_, ParamId::filt1Model))]);
        if (i == 3)
            return std::string(choices::filt2Model[static_cast<std::size_t>(choiceOf(ctx_, ParamId::filt2Model))]);
        if (i == 4)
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
        : Panel(ctx), prism_(add<WavetablePrismCanvas>(ctx)), filters_(add<DualFilterRefractionCanvas>(ctx)),
          shaper_(add<ShaperTransferCard>(ctx)), bloom_(add<StereoBloomCard>(ctx)), strip_(add<StationStrip>(ctx)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::fltEnv), static_cast<int>(ModSource::modEnv),
                                    static_cast<int>(ModSource::vel), static_cast<int>(ModSource::key),
                                    static_cast<int>(ModSource::wheel), static_cast<int>(ModSource::pressure),
                                    static_cast<int>(ModSource::slide), hba::kit::kNoSource})) {}

    // Designed 411 tall; shorter (a deck grown for fingers) the cards give up the difference, the strips keep theirs.
    void resized() override {
        if (context_.narrow)
            return; // placeNarrow
        for (visage::Frame* frame : frames())
            show(*frame, true);
        const float cut = std::max(0.0f, 411.0f - height() / context_.scale);
        const float k = (346.0f - cut) / 346.0f;
        prism_.setBounds(px(24.0f), px(12.0f), px(550.0f), px(346.0f * k));
        filters_.setBounds(px(590.0f), px(12.0f), px(666.0f), px(212.0f * k));
        // The shaper's buttons stay a finger wide however small the design is drawn: past half the row, its card takes
        // the room from the bloom beside it, and its title's too while the bloom's head still fits.
        constexpr float kPair = 652.0f;
        float shaperW = 0.5f * kPair;
        if (context_.touch) {
            const float titled = shaper_.rowWidth(true);
            const bool roomForTitle = px(kPair) - titled >= bloom_.headWidth();
            shaperW = std::max(shaperW, (roomForTitle ? titled : shaper_.rowWidth(false)) / context_.scale);
        }
        shaper_.setBounds(px(590.0f), px(12.0f + 222.0f * k), px(shaperW), px(124.0f * k));
        bloom_.setBounds(px(604.0f + shaperW), px(12.0f + 222.0f * k), px(kPair - shaperW), px(124.0f * k));
        strip_.setBounds(px(24.0f), px(366.0f - cut), px(628.0f), px(38.0f));
        // With fingers the sources spread to a finger's square each, as far as the stations' tabs.
        const float sw = context_.touch ? std::min(px(1256.0f - 652.0f), sources_.touchWidth())
                                        : std::min(px(590.0f), sources_.contentWidth());
        sources_.setBounds(px(1256.0f) - sw, px(373.0f - cut), sw, px(26.0f));
    }

    // In a narrow window: the stations' tabs, the picture of the station whose page draws none, and the sources.
    float stationsHeight() const override { return tabsHeight() + 2.0f * px(kTabsMargin); }
    std::optional<hba::kit::NarrowPicture> narrowPicture(float width) const override {
        const hba::kit::Span height{px(104.0f), 0.63f * width};
        switch (context_.focus) {
        case Focus::oscA:
            return hba::kit::NarrowPicture{"Wave", height};
        case Focus::filter1:
        case Focus::filter2:
            return hba::kit::NarrowPicture{"Response", height};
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
        visage::Frame* card = !picture                        ? nullptr
                              : context_.focus == Focus::oscA ? static_cast<visage::Frame*>(&prism_)
                                                              : &filters_;
        if (picture) { // its buttons stand along its top, and keep a finger's square clear of the tabs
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
    float tabsHeight() const { return std::max(px(38.0f), hba::ui::TouchRouter::kSquare); }
    std::array<visage::Frame*, 6> frames() { return {&prism_, &filters_, &shaper_, &bloom_, &strip_, &sources_}; }
    static void show(visage::Frame& frame, bool shown) {
        if (frame.isVisible() != shown)
            frame.setVisible(shown);
    }

    WavetablePrismCanvas& prism_;
    DualFilterRefractionCanvas& filters_;
    ShaperTransferCard& shaper_;
    StereoBloomCard& bloom_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }
std::unique_ptr<visage::Frame> makeShaperCard(Context& context) {
    return std::make_unique<ShaperTransferCard>(context);
}
std::unique_ptr<visage::Frame> makeBloomCard(Context& context) { return std::make_unique<StereoBloomCard>(context); }

} // namespace hl::ui
