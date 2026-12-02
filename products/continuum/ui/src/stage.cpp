// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum Stage (411 px): adaptive hero optical chamber for all 4 modes:
//  - Transport / Cascade: Live dual A/B spectrum + real-time Optimal Transport geodesic arcs & gliding beads
//  - Corpus: Interactive 6x6 perceptual map (Brightness x Roughness) + live feature tether + kernel scope
//  - Sculpt: Giant-FFT Time-Sculpture spectrogram heatmap + group-delay displacement arrows + bar-locked playhead
// Plus top-right SourceStrip, mode/action bar, bottom-right DragOut WAV corner, and 5 station plates.
#include "panels.h"

#include "cn/dsp_law.h"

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

namespace cn::ui {

namespace {

constexpr float kPadX = 24.0f;
constexpr float kTopY = 12.0f;
constexpr float kHeroTop = 52.0f;
constexpr float kHeroH = 294.0f;
constexpr float kDockTop = 356.0f;
constexpr float kDockH = 44.0f;

int choiceInt(const Model& m, ParamId id) { return static_cast<int>(std::lround(m.get(id))); }

float logHzToNorm(float hz, double sr) {
    const double minL = std::log2(32.0);
    const double maxL = std::log2(std::min(18000.0, 0.48 * std::max(sr, 8000.0)));
    return static_cast<float>(
        std::clamp((std::log2(std::max(20.0, static_cast<double>(hz))) - minL) / (maxL - minL), 0.0, 1.0));
}

// Interactive Hero Chamber: renders real engine telemetry AND acts directly as a 2-axis DragPad control!
class HeroCanvas final : public Panel {
  public:
    explicit HeroCanvas(Context& ctx)
        : Panel(ctx), pad_(
                          ctx, [this]() -> std::optional<int> { return static_cast<int>(xParam()); },
                          [this]() -> std::optional<int> { return static_cast<int>(yParam()); }) {
        addChild(&pad_);
        pad_.setCursor(visage::MouseCursor::Pointing);
        pad_.setAbsoluteX([this](float u) {
            const ParamId pid = xParam();
            const auto& s = spec(pid);
            return fromNormalised(s, std::clamp(u, 0.0f, 1.0f));
        });
    }

    void resized() override { layoutPad(); }

    void tick() override {
        const auto& v = context_.model.visuals();
        const int view = activeView();
        if (view != lastPadView_) {
            lastPadView_ = view;
            layoutPad();
        }
        // Cheap repaint key so an idle, silent editor NEVER repaints every tick,
        // while every mode/selector/parameter edit refreshes immediately!
        const float key =
            static_cast<float>(view) * 31.0f + context_.model.get(ParamId::morph) * 17.0f +
            context_.model.get(ParamId::transportShift) * 0.7f + context_.model.get(ParamId::targetSource) * 43.0f +
            context_.model.get(ParamId::targetBank) * 53.0f + context_.model.get(ParamId::corpusWorld) * 59.0f +
            context_.model.get(ParamId::corpusX) * 13.0f + context_.model.get(ParamId::corpusY) * 19.0f +
            context_.model.get(ParamId::corpusFollow) * 61.0f + context_.model.get(ParamId::kernelLen) * 0.11f +
            context_.model.get(ParamId::sculptMode) * 67.0f + context_.model.get(ParamId::captureBars) * 71.0f +
            context_.model.get(ParamId::delayWarp) * 11.0f + context_.model.get(ParamId::sculptSpread) * 7.0f +
            context_.model.get(ParamId::subSplit) * 0.03f + context_.model.get(ParamId::subShield) * 5.0f +
            (context_.model.hasUserCorpus() ? 73.0f : 0.0f) +
            static_cast<float>(context_.model.sculptRevision()) * 3.0f +
            (v.sounding ? (v.playheadNorm * 23.0f + v.rms * 41.0f + v.corpusEffX * 29.0f) : 0.0f);
        if (std::abs(key - lastKey_) > 1.0e-4f || v.sounding != lastSounding_) {
            lastKey_ = key;
            lastSounding_ = v.sounding;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float w = width();
        const float h = height();
        const float r = context_.px(6.0f);

        // Obsidian optical chamber surface
        canvas.setColor(0xff0b0b0eu);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, std::max(1.0f, context_.px(1.0f)));

        const int view = activeView();
        if (view == 1)
            drawCorpusView(canvas, w, h);
        else if (view == 2)
            drawSculptView(canvas, w, h);
        else
            drawTransportView(canvas, w, h, view == 3);
    }

  private:
    void layoutPad() {
        const float w = width();
        const float h = height();
        const float pad = context_.px(18.0f);
        const float top = context_.px(34.0f);
        const float bot = context_.px(24.0f);
        const int view = activeView();
        if (view == 1) {
            const float mapW = std::max(10.0f, (w - pad * 3.0f) * 0.66f);
            pad_.setBounds(pad, top, mapW, std::max(10.0f, h - top - bot));
        } else {
            pad_.setBounds(pad, top, std::max(10.0f, w - 2.0f * pad), std::max(10.0f, h - top - bot));
        }
    }

    int activeView() const {
        // Follows focused deck page when user inspects Corpus or Sculpt, otherwise follows Engine Mode!
        if (context_.focus == Focus::corpus)
            return 1;
        if (context_.focus == Focus::sculpt)
            return 2;
        return std::clamp(choiceInt(context_.model, ParamId::engineMode), 0, 3);
    }

    ParamId xParam() const {
        const int v = activeView();
        if (v == 1)
            return ParamId::corpusX;
        if (v == 2)
            return ParamId::delayWarp;
        return ParamId::morph;
    }

    ParamId yParam() const {
        const int v = activeView();
        if (v == 1)
            return ParamId::corpusY;
        if (v == 2)
            return ParamId::sculptSpread;
        return ParamId::transportShift;
    }

    // VIEW A: Reassigned 1D Optimal Transport Geodesic Field (+ Cascade badge)
    void drawTransportView(visage::Canvas& canvas, float w, float h, bool isCascade) {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const float padL = context_.px(18.0f);
        const float padR = context_.px(18.0f);
        const float padT = context_.px(34.0f);
        const float padB = context_.px(26.0f);
        const float pw = std::max(10.0f, w - padL - padR);
        const float ph = std::max(10.0f, h - padT - padB);

        const float morph = context_.model.effective(ParamId::morph);
        const float shiftSt = context_.model.effective(ParamId::transportShift);
        const float subSplit = context_.model.effective(ParamId::subSplit);
        const bool subOn = context_.model.get(ParamId::subShield) >= 0.5f;

        // Subtle vertical log-frequency grid lines & labels
        static constexpr std::array<float, 6> kGridHz{50.0f, 120.0f, 400.0f, 1000.0f, 4000.0f, 12000.0f};
        static constexpr std::array<const char*, 6> kGridLbl{"50", "120", "400", "1k", "4k", "12k"};
        for (std::size_t i = 0; i < kGridHz.size(); ++i) {
            const float gx = padL + logHzToNorm(kGridHz[i], v.sampleRate) * pw;
            vline(canvas, gx, padT, ph, 1.0f, t.inkA(0.055f));
            caps(canvas, context_, kGridLbl[i], gx - context_.px(12.0f), padT + ph + context_.px(6.0f),
                 context_.px(10.0f), 0.34f);
        }

        // Protected LR4 Mono Sub Shield zone
        if (subOn) {
            const float sx = padL + logHzToNorm(subSplit, v.sampleRate) * pw;
            canvas.setColor(t.inkA(0.035f));
            canvas.rectangle(padL, padT, std::max(0.0f, sx - padL), ph);
            vline(canvas, sx, padT, ph, std::max(1.0f, context_.px(1.0f)), t.inkA(0.24f));
            caps(canvas, context_, "MONO SUB", padL + context_.px(6.0f), padT + context_.px(4.0f), context_.px(9.5f),
                 0.42f);
        }

        // Draw Source A (ink hairline), Target B (stepped-back contour), and Morphed Output (luminous citrine)
        const auto drawSpectrumCurve = [&](const std::array<float, TelemetrySnapshot::kSpecBins>& spec,
                                           unsigned strokeCol, unsigned fillCol, float strokeW, bool fill) {
            visage::Path path;
            for (int i = 0; i < TelemetrySnapshot::kSpecBins; ++i) {
                const float x =
                    padL + (static_cast<float>(i) / static_cast<float>(TelemetrySnapshot::kSpecBins - 1)) * pw;
                const float y = padT + ph - std::clamp(spec[static_cast<std::size_t>(i)], 0.0f, 1.0f) * ph * 0.72f;
                if (i == 0)
                    path.moveTo(x, y);
                else
                    path.lineTo(x, y);
            }
            if (fill) {
                visage::Path area = path;
                area.lineTo(padL + pw, padT + ph);
                area.lineTo(padL, padT + ph);
                area.close();
                canvas.setColor(fillCol);
                canvas.fill(area, 0.0f, 0.0f, w, h);
            }
            canvas.setColor(strokeCol);
            canvas.stroke(path, 0.0f, 0.0f, w, h, context_.px(strokeW), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        };

        drawSpectrumCurve(v.specTarget, t.inkA(0.22f), t.inkA(0.03f), 1.1f, true);
        drawSpectrumCurve(v.specIn, t.inkA(0.48f), t.inkA(0.05f), 1.25f, true);
        drawSpectrumCurve(v.specOut, t.accentA(0.92f), t.accentA(0.11f), 1.9f, true);

        // Draw real-time Optimal Transport Geodesic Arcs curving between Source A & Target B peaks!
        const float ySrc = padT + ph * 0.88f;
        const float yDst = padT + ph * 0.22f;
        const float yCur = lerp(ySrc, yDst, morph);
        const auto cubic = [](float a, float b, float c, float d, float u) {
            const float r = 1.0f - u;
            return r * r * r * a + 3.0f * r * r * u * b + 3.0f * r * u * u * c + u * u * u * d;
        };

        for (int a = 0; a < v.arcCount; ++a) {
            const auto& arc = v.arcs[static_cast<std::size_t>(a)];
            const float x0 = padL + arc.srcNorm * pw;
            const float x1 = padL + arc.dstNorm * pw;
            const float xc = padL + arc.curNorm * pw;
            const float alpha = 0.14f + 0.56f * arc.mass;

            visage::Path p;
            p.moveTo(x0, ySrc);
            constexpr int kSeg = 14;
            for (int s = 1; s <= kSeg; ++s) {
                const float u = static_cast<float>(s) / static_cast<float>(kSeg);
                const float px = cubic(x0, x0, x1, x1, u);
                const float py = cubic(ySrc, lerp(ySrc, yDst, 0.55f), lerp(ySrc, yDst, 0.45f), yDst, u);
                p.lineTo(px, py);
            }
            canvas.setColor(t.accentA(alpha * 0.65f));
            canvas.stroke(p, 0.0f, 0.0f, w, h, context_.px(0.9f + 1.1f * arc.mass), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);

            // Gliding mass bead riding the geodesic at exact morph position!
            const float rad = context_.px(2.4f + 2.8f * arc.mass);
            canvas.setColor(t.accentA(0.22f * arc.mass));
            canvas.circle(xc - rad * 2.2f, yCur - rad * 2.2f, rad * 4.4f);
            canvas.setColor(t.accentA(0.88f));
            canvas.circle(xc - rad, yCur - rad, rad * 2.0f);
        }

        // Interactive crosshair showing draggable (Morph x Pitch Shift) position
        const float handleX = padL + std::clamp(morph, 0.0f, 1.0f) * pw;
        const float handleY = padT + (1.0f - (shiftSt + 24.0f) / 48.0f) * ph;
        vline(canvas, handleX, padT, ph, 1.0f, t.accentA(0.28f));
        hline(canvas, padL, handleY, pw, 1.0f, t.inkA(0.10f));
        const float hr = context_.px(6.5f);
        canvas.setColor(0xff0b0b0eu);
        canvas.circle(handleX - hr, handleY - hr, hr * 2.0f);
        canvas.setColor(t.accentA(0.96f));
        canvas.ring(handleX - hr, handleY - hr, hr * 2.0f, context_.px(2.0f));

        // Clean top telemetry header inside chamber
        const int srcIdx = std::clamp(choiceInt(context_.model, ParamId::targetSource), 0, 3);
        const std::string srcName = std::string(kTargetSourceChoices[static_cast<std::size_t>(srcIdx)]);
        const std::string bankName = std::string(kTargetBankChoices[static_cast<std::size_t>(
            std::clamp(choiceInt(context_.model, ParamId::targetBank), 0, 9))]);
        char hdr[128];
        if (srcIdx == 0) {
            std::snprintf(hdr, sizeof hdr, "%s  \xc2\xb7  %s  \xc2\xb7  MORPH %.0f%%  \xc2\xb7  SHIFT %+.1f st",
                          isCascade ? "CASCADE  [OT \xe2\x86\x92 CORPUS]" : "OPTIMAL TRANSPORT", bankName.c_str(),
                          morph * 100.0f, shiftSt);
        } else {
            std::snprintf(hdr, sizeof hdr, "%s  \xc2\xb7  %s  \xc2\xb7  MORPH %.0f%%  \xc2\xb7  SHIFT %+.1f st",
                          isCascade ? "CASCADE  [OT \xe2\x86\x92 CORPUS]" : "OPTIMAL TRANSPORT", srcName.c_str(),
                          morph * 100.0f, shiftSt);
        }
        caps(canvas, context_, hdr, padL, context_.px(10.0f), context_.px(11.0f), 0.72f);
    }

    // VIEW B: Concatenation-Driven Live Convolution 6x6 Perceptual Map + Kernel Scope
    void drawCorpusView(visage::Canvas& canvas, float w, float h) {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const float pad = context_.px(18.0f);
        const float top = context_.px(34.0f);
        const float bot = context_.px(24.0f);
        const float mapW = (w - pad * 3.0f) * 0.66f;
        const float mapH = std::max(10.0f, h - top - bot);
        const float sideX = pad + mapW + pad;
        const float sideW = std::max(10.0f, w - sideX - pad);

        // 6x6 perceptual grid lines
        for (int i = 0; i < kCorpusGridSize; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kCorpusGridSize - 1);
            const float x = pad + u * mapW;
            const float y = top + (1.0f - u) * mapH;
            vline(canvas, x, top, mapH, 1.0f, t.inkA(0.06f));
            hline(canvas, pad, y, mapW, 1.0f, t.inkA(0.06f));
        }

        // Draw all 36 minimum-phase corpus nodes; active 2x2 bilinear neighborhood glows in citrine!
        for (int gy = 0; gy < kCorpusGridSize; ++gy) {
            const float ny = static_cast<float>(gy) / static_cast<float>(kCorpusGridSize - 1);
            const float py = top + (1.0f - ny) * mapH;
            for (int gx = 0; gx < kCorpusGridSize; ++gx) {
                const float nx = static_cast<float>(gx) / static_cast<float>(kCorpusGridSize - 1);
                const float px = pad + nx * mapW;
                const float wt = v.cellWeights[static_cast<std::size_t>(gy * kCorpusGridSize + gx)];
                const float rad = context_.px(4.2f + 7.0f * wt);
                if (wt > 0.02f) {
                    canvas.setColor(t.accentA(0.18f * wt));
                    canvas.circle(px - rad * 2.4f, py - rad * 2.4f, rad * 4.8f);
                    canvas.setColor(t.accentA(0.45f + 0.55f * wt));
                    canvas.circle(px - rad, py - rad, rad * 2.0f);
                } else {
                    canvas.setColor(t.inkA(0.24f));
                    canvas.ring(px - rad, py - rad, rad * 2.0f, context_.px(1.1f));
                }
            }
        }

        // Manual cursor, live tracked input feature halo, and effective convolution position tether
        const float mx = pad + v.corpusManualX * mapW;
        const float my = top + (1.0f - v.corpusManualY) * mapH;
        const float tx = pad + v.corpusTrackedX * mapW;
        const float ty = top + (1.0f - v.corpusTrackedY) * mapH;
        const float ex = pad + v.corpusEffX * mapW;
        const float ey = top + (1.0f - v.corpusEffY) * mapH;

        if (v.sounding && context_.model.get(ParamId::corpusFollow) > 0.01f) {
            canvas.setColor(t.inkA(0.28f));
            canvas.segment(mx, my, tx, ty, context_.px(1.2f), true);
            const float tr = context_.px(5.5f);
            canvas.setColor(t.inkA(0.65f));
            canvas.ring(tx - tr, ty - tr, tr * 2.0f, context_.px(1.3f));
        }

        const float er = context_.px(8.0f);
        canvas.setColor(0xff0b0b0eu);
        canvas.circle(ex - er, ey - er, er * 2.0f);
        canvas.setColor(t.accentA(0.98f));
        canvas.ring(ex - er, ey - er, er * 2.0f, context_.px(2.2f));

        // Axis captions
        caps(canvas, context_, "BRIGHTNESS  (CENTROID)  \xe2\x86\x92", pad, top + mapH + context_.px(6.0f),
             context_.px(10.0f), 0.42f);
        caps(canvas, context_, "ROUGHNESS", pad + mapW - context_.px(68.0f), top + context_.px(4.0f), context_.px(9.5f),
             0.42f);

        // Right sub-panel: Active Minimum-Phase Kernel Waveform & Magnitude Spectrum
        const float waveH = mapH * 0.46f;
        const float magTop = top + waveH + context_.px(14.0f);
        const float magH = mapH - waveH - context_.px(14.0f);

        canvas.setColor(0xff101015u);
        canvas.roundedRectangle(sideX, top, sideW, waveH, context_.px(4.0f));
        canvas.roundedRectangle(sideX, magTop, sideW, magH, context_.px(4.0f));
        hline(canvas, sideX, top + waveH * 0.5f, sideW, 1.0f, t.inkA(0.08f));

        visage::Path wp;
        for (int i = 0; i < kCorpusWavePreview; ++i) {
            const float x =
                sideX + context_.px(8.0f) +
                (static_cast<float>(i) / static_cast<float>(kCorpusWavePreview - 1)) * (sideW - context_.px(16.0f));
            const float y = top + waveH * 0.5f - v.kernelWave[static_cast<std::size_t>(i)] * waveH * 0.42f;
            if (i == 0)
                wp.moveTo(x, y);
            else
                wp.lineTo(x, y);
        }
        canvas.setColor(t.accentA(0.90f));
        canvas.stroke(wp, 0.0f, 0.0f, w, h, context_.px(1.5f), visage::Path::Join::Round, visage::Path::EndCap::Round);
        caps(canvas, context_, "MIN-PHASE KERNEL IR", sideX + context_.px(8.0f), top + context_.px(6.0f),
             context_.px(9.5f), 0.48f);

        visage::Path mp;
        for (int i = 0; i < TelemetrySnapshot::kSpecBins; ++i) {
            const float x = sideX + context_.px(8.0f) +
                            (static_cast<float>(i) / static_cast<float>(TelemetrySnapshot::kSpecBins - 1)) *
                                (sideW - context_.px(16.0f));
            const float y = magTop + magH - context_.px(8.0f) -
                            v.kernelMag[static_cast<std::size_t>(i)] * (magH - context_.px(24.0f));
            if (i == 0)
                mp.moveTo(x, y);
            else
                mp.lineTo(x, y);
        }
        canvas.setColor(t.inkA(0.75f));
        canvas.stroke(mp, 0.0f, 0.0f, w, h, context_.px(1.4f), visage::Path::Join::Round, visage::Path::EndCap::Round);
        caps(canvas, context_, "KERNEL RESPONSE", sideX + context_.px(8.0f), magTop + context_.px(6.0f),
             context_.px(9.5f), 0.48f);

        char hdr[128];
        std::snprintf(hdr, sizeof hdr,
                      "CONCATENATIVE CORPUS  \xc2\xb7  %s  \xc2\xb7  LEN %.0f ms  \xc2\xb7  TRACK %.0f%%",
                      context_.model.corpusLabel().c_str(), context_.model.effective(ParamId::kernelLen),
                      context_.model.effective(ParamId::corpusFollow) * 100.0f);
        caps(canvas, context_, hdr, pad, context_.px(10.0f), context_.px(11.0f), 0.72f);
    }

    // VIEW C: Giant-FFT Time-Sculpture Spectrogram Heatmap + Group-Delay Arrows + Playhead
    void drawSculptView(visage::Canvas& canvas, float w, float h) {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const float padL = context_.px(18.0f);
        const float padR = context_.px(18.0f);
        const float padT = context_.px(34.0f);
        const float padB = context_.px(24.0f);
        const float pw = std::max(10.0f, w - padL - padR);
        const float ph = std::max(10.0f, h - padT - padB);

        const auto heat = context_.model.sculptHeatmap();
        const float cellW = pw / static_cast<float>(kSculptHeatCols);
        const float cellH = ph / static_cast<float>(kSculptHeatRows);

        // Render 64x40 real measured Giant-FFT spectrogram heat map (obsidian -> ink -> luminous citrine)
        for (int col = 0; col < kSculptHeatCols; ++col) {
            const float x = padL + static_cast<float>(col) * cellW;
            for (int row = 0; row < kSculptHeatRows; ++row) {
                const float val =
                    static_cast<float>(heat[static_cast<std::size_t>(col * kSculptHeatRows + row)]) / 255.0f;
                if (val < 0.04f)
                    continue;
                const float y = padT + ph - static_cast<float>(row + 1) * cellH;
                const unsigned colRgba =
                    val > 0.55f ? t.accentA(0.28f + 0.62f * (val - 0.55f) / 0.45f) : t.inkA(0.06f + 0.30f * val);
                canvas.setColor(colRgba);
                canvas.rectangle(x, y, cellW + 0.6f, cellH + 0.6f);
            }
        }

        // Beat / bar grid overlay matching actual Capture Length (1, 2, or 4 bars)
        const int capChoice = choiceInt(context_.model, ParamId::captureBars);
        const int bars = capChoice == 0 ? 1 : (capChoice == 1 ? 2 : 4);
        const int divs = std::max(4, bars * 4);
        for (int d = 1; d < divs; ++d) {
            const float gx = padL + (static_cast<float>(d) / static_cast<float>(divs)) * pw;
            const bool isBar = (d % 4) == 0;
            vline(canvas, gx, padT, ph, 1.0f, t.inkA(isBar ? 0.18f : 0.06f));
        }

        // Group-delay displacement vectors showing where spectral energy actually moved in time!
        const auto shifts = context_.model.sculptShifts();
        const int sc = context_.model.sculptShiftCount();
        for (int i = 0; i < sc; ++i) {
            const auto& s = shifts[static_cast<std::size_t>(i)];
            const float y = padT + ph * (1.0f - s.freqNorm);
            const float x0 = padL + s.timeNorm * pw;
            const float x1 = std::clamp(x0 + s.shiftNorm * pw, padL + 4.0f, padL + pw - 4.0f);
            canvas.setColor(t.accentA(0.35f + 0.55f * s.strength));
            canvas.segment(x0, y, x1, y, context_.px(1.6f), true);
            const float dr = context_.px(2.8f);
            canvas.circle(x1 - dr, y - dr, dr * 2.0f);
        }

        // Bar-locked engine playhead
        if (v.hasSculpt) {
            const float px = padL + std::clamp(v.playheadNorm, 0.0f, 1.0f) * pw;
            vline(canvas, px, padT, ph, context_.px(1.8f), t.inkA(0.92f));
        }

        const std::string modeName = std::string(kSculptModeChoices[static_cast<std::size_t>(
            std::clamp(choiceInt(context_.model, ParamId::sculptMode), 0, 3))]);
        char hdr[140];
        std::snprintf(hdr, sizeof hdr, "GIANT-FFT TIME SCULPTURE  \xc2\xb7  %s  \xc2\xb7  %s  \xc2\xb7  WARP %+.0f%%",
                      modeName.c_str(), context_.model.sculptLabel().c_str(),
                      context_.model.effective(ParamId::delayWarp) * 100.0f);
        caps(canvas, context_, hdr, padL, context_.px(10.0f), context_.px(11.0f), 0.72f);
        caps(canvas, context_, "DRAG HORIZ: WARP  \xc2\xb7  VERT: DISPERSION  \xc2\xb7  DROP WAV TO IMPORT", padL,
             padT + ph + context_.px(6.0f), context_.px(9.5f), 0.36f);
    }

    hba::kit::DragPad pad_;
    float lastKey_ = -1.0f;
    bool lastSounding_ = false;
    int lastPadView_ = -1;
};

// Bottom Station Plate along the stage dock
class StationPlate final : public Panel {
  public:
    StationPlate(Context& ctx, Focus target, std::string title, std::function<std::string()> detail,
                 std::function<bool()> activeEngine)
        : Panel(ctx), target_(target), title_(std::move(title)), detail_(std::move(detail)),
          activeEngine_(std::move(activeEngine)) {
        lastSel_ = (context_.focus == target_);
        lastEng_ = activeEngine_ && activeEngine_();
        lastDet_ = detail_ ? detail_() : std::string{};
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        setCursorStyle(visage::MouseCursor::Pointing);
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        if (target_ == Focus::motion)
            context_.setMotion(context_.motionTab);
        else
            context_.setFocus(target_);
    }

    void tick() override {
        const bool sel = (context_.focus == target_);
        const bool eng = activeEngine_ && activeEngine_();
        const std::string det = detail_ ? detail_() : std::string{};
        if (sel != lastSel_ || eng != lastEng_ || det != lastDet_) {
            lastSel_ = sel;
            lastEng_ = eng;
            lastDet_ = det;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float w = width();
        const float h = height();
        const bool sel = (context_.focus == target_);
        const bool eng = activeEngine_ && activeEngine_();
        const std::string det = detail_ ? detail_() : lastDet_;

        canvas.setColor(sel ? 0xff16161bu : (hovered_ ? 0xff121217u : 0xff0d0d11u));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, context_.px(5.0f));
        canvas.setColor(sel ? t.accentA(0.75f) : (hovered_ ? t.inkA(0.20f) : t.inkA(0.08f)));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, context_.px(5.0f),
                                      std::max(1.0f, context_.px(1.0f)));

        if (sel)
            hline(canvas, context_.px(10.0f), h - context_.px(2.0f), w - context_.px(20.0f), context_.px(2.0f),
                  t.accentA(0.95f));

        // Active engine status dot
        if (eng) {
            const float d = context_.px(5.5f);
            canvas.setColor(t.accentA(0.92f));
            canvas.circle(w - context_.px(14.0f), context_.px(10.0f), d);
        }

        caps(canvas, context_, title_, context_.px(12.0f), context_.px(7.0f), context_.px(11.0f), sel ? 0.96f : 0.60f,
             9.0f);
        text(canvas, context_, det, context_.px(12.0f), context_.px(21.0f), w - context_.px(22.0f), context_.px(16.0f),
             11.2f, sel ? 0.90f : 0.58f, Weight::regular);
    }

  private:
    Focus target_;
    std::string title_;
    std::function<std::string()> detail_;
    std::function<bool()> activeEngine_;
    bool hovered_ = false;
    bool lastSel_ = false;
    bool lastEng_ = false;
    std::string lastDet_;
};

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), modeTokens_(ctx, ParamId::engineMode), captureBtn_(ctx, "Capture", [this] { onCapture(); }),
          loadBtn_(ctx, "Load WAV", [this] { context_.model.browseAudioFile(); }),
          freezeToggle_(ctx, ParamId::freeze, "Freeze"), auditionChooser_(ctx, ParamId::auditionLoop, "AUD"),
          sources_(ctx, {static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                         static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                         static_cast<int>(ModSource::mod5), static_cast<int>(ModSource::mod6),
                         static_cast<int>(ModSource::env), static_cast<int>(ModSource::centroid),
                         static_cast<int>(ModSource::flux), hba::kit::kNoSource}),
          hero_(ctx),
          dragOut_(
              ctx, "DRAG WAV",
              [this]() -> hba::kit::DragOut::Status {
                  const auto st = context_.model.exportState();
                  const auto& v = context_.model.visuals();
                  char d[48];
                  std::snprintf(d, sizeof d, "%.2f s", v.phraseMs * 0.001f);
                  return {st == ExportState::ready, st == ExportState::rendering, st == ExportState::failed, d};
              },
              [this] { context_.model.bounceExport(); }, [this] { context_.model.dragExportedFile(); }) {
        addChild(&modeTokens_);
        addChild(&captureBtn_);
        addChild(&loadBtn_);
        addChild(&freezeToggle_);
        addChild(&auditionChooser_);
        addChild(&sources_);
        addChild(&hero_);
        addChild(&dragOut_);

        // 5 routing stations + Motion
        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::transport, "TRANSPORT",
            [this] {
                const int src = std::clamp(choiceInt(context_.model, ParamId::targetSource), 0, 3);
                const int b = std::clamp(choiceInt(context_.model, ParamId::targetBank), 0, 9);
                const std::string lbl = src == 0 ? std::string(kTargetBankChoices[static_cast<std::size_t>(b)])
                                                 : std::string(kTargetSourceChoices[static_cast<std::size_t>(src)]);
                return lbl + " \xc2\xb7 " + formatValue(spec(ParamId::morph), context_.model.get(ParamId::morph));
            },
            [this] {
                const int m = choiceInt(context_.model, ParamId::engineMode);
                return m == 0 || m == 3;
            }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::corpus, "CORPUS",
            [this] {
                return context_.model.corpusLabel() + " \xc2\xb7 " +
                       formatValue(spec(ParamId::kernelLen), context_.model.get(ParamId::kernelLen));
            },
            [this] {
                const int m = choiceInt(context_.model, ParamId::engineMode);
                return m == 1 || m == 3;
            }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::sculpt, "SCULPT",
            [this] {
                const int sm = std::clamp(choiceInt(context_.model, ParamId::sculptMode), 0, 3);
                return std::string(kSculptModeChoices[static_cast<std::size_t>(sm)]) + " \xc2\xb7 " +
                       formatValue(spec(ParamId::delayWarp), context_.model.get(ParamId::delayWarp));
            },
            [this] {
                return choiceInt(context_.model, ParamId::engineMode) == 2 ||
                       choiceInt(context_.model, ParamId::targetSource) == 3;
            }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::guard, "GUARD",
            [this] {
                const std::string sub =
                    context_.model.get(ParamId::subShield) >= 0.5f
                        ? ("Sub " + formatValue(spec(ParamId::subSplit), context_.model.get(ParamId::subSplit)))
                        : std::string("Sub off");
                return sub + " \xc2\xb7 T " +
                       formatValue(spec(ParamId::transientBypass), context_.model.get(ParamId::transientBypass));
            },
            [this] { return context_.model.get(ParamId::subShield) >= 0.5f; }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::filter, "FILTER",
            [this] {
                static constexpr std::array<const char*, 4> kShort{"LP", "BP", "HP", "Notch"};
                const int fm = std::clamp(choiceInt(context_.model, ParamId::filterMode), 0, 3);
                return std::string(kShort[static_cast<std::size_t>(fm)]) + " " +
                       formatValue(spec(ParamId::filterHz), context_.model.get(ParamId::filterHz)) + " \xc2\xb7 " +
                       formatValue(spec(ParamId::toneTilt), context_.model.get(ParamId::toneTilt));
            },
            [] { return true; }));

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

        modeTokens_.setBounds(padX, topY, px(300.0f), px(28.0f));
        captureBtn_.setBounds(padX + px(312.0f), topY + px(2.0f), px(74.0f), px(24.0f));
        loadBtn_.setBounds(padX + px(394.0f), topY + px(2.0f), px(80.0f), px(24.0f));
        freezeToggle_.setBounds(padX + px(484.0f), topY + px(4.0f), px(76.0f), px(22.0f));
        auditionChooser_.setBounds(padX + px(570.0f), topY + px(3.0f), px(152.0f), px(22.0f));

        // Resize sources_ once before querying contentWidth() so DPI/window scaling never reads stale layout width!
        sources_.setBounds(0.0f, topY, w, px(28.0f));
        const float sw = sources_.contentWidth();
        sources_.setBounds(w - padX - sw, topY, sw, px(28.0f));

        const float heroW = w - 2.0f * padX;
        const float heroY = px(kHeroTop);
        const float heroH = px(kHeroH);
        hero_.setBounds(padX, heroY, heroW, heroH);

        // Top-right header strip WAV export handle (zero collision with 12k axis, kernel scope, or heatmap!)
        dragOut_.setBounds(padX + heroW - px(166.0f), heroY + px(5.0f), px(156.0f), px(23.0f));

        const float dockY = px(kDockTop);
        const float dockH = px(kDockH);
        const float gap = px(10.0f);
        const int n = static_cast<int>(stations_.size());
        const float plateW = (heroW - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
        for (int i = 0; i < n; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(padX + static_cast<float>(i) * (plateW + gap), dockY,
                                                              plateW, dockH);
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    void onCapture() {
        const int mode = choiceInt(context_.model, ParamId::engineMode);
        if (context_.focus == Focus::sculpt || mode == static_cast<int>(EngineMode::sculpt) ||
            choiceInt(context_.model, ParamId::targetSource) == static_cast<int>(TargetSource::sculpt))
            context_.model.triggerCaptureSculpt();
        else
            context_.model.triggerCaptureB();
    }

    hba::kit::TokenRow modeTokens_;
    hba::kit::TextButton captureBtn_;
    hba::kit::TextButton loadBtn_;
    hba::kit::Toggle freezeToggle_;
    hba::kit::Chooser auditionChooser_;
    hba::kit::SourceStrip sources_;
    HeroCanvas hero_;
    hba::kit::DragOut dragOut_;
    std::vector<std::unique_ptr<StationPlate>> stations_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace cn::ui
