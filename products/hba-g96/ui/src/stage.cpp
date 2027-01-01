// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBAG96's Hero Stage:
//   Left/Centre (x=24..852, y=14..358): Interactive 2D Voronoi Timbre-Terrain canvas (96 inset translucent facets,
//     smooth MapMode vertex morphing, live Orbit trajectory, Spatial Radius ring, firing cell tendrils, mouse Touch
//     play, right-click Freeze lock, wheel Grain Size, Shift+wheel Radius, Load Sample & WAV drag-out).
//   Right Top (x=872..1256, y=14..158): Live zoomed Extrema-Locked Grain & adaptive Window Prism.
//   Right Bottom (x=872..1256, y=170..358): 2D CUTOFF x WARMTH Performance Sculpt Pad over live 32-band spectrum,
//     exact 23-model FilterResponse curve, and SUB MONO correlation meter.
//   Bottom Strip (x=24..1256, y=368..404): Clickable Station tabs with live summaries.
#include "panels.h"

#include <hba/dsp/extrema_ola.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/picture_grid.h>
#include <hba/host/audio_files.h>
#include <hba/kit/controls.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/touch.h>
#include <hba/ui/accessible_controls.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace ts::ui {

namespace {

using TouchChip = hba::kit::TouchAudition::Chip;

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

float freqToUnit(float hz) {
    const float lo = std::log2(24.0f);
    const float hi = std::log2(18000.0f);
    return std::clamp((std::log2(std::clamp(hz, 24.0f, 18000.0f)) - lo) / (hi - lo), 0.0f, 1.0f);
}

float unitToFreq(float u) { return 24.0f * std::pow(18000.0f / 24.0f, std::clamp(u, 0.0f, 1.0f)); }

// ============================================================================
// 1. 2D VORONOI TIMBRE-TERRAIN HERO CANVAS
// ============================================================================
class VoronoiCanvas final : public visage::Frame, public Live {
  public:
    explicit VoronoiCanvas(Context& ctx)
        : ctx_(ctx),
          touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = 4, .follows = true},
                 [this](bool on, int chord) {
                     ctx_.model.setTouchPlay(on, ctx_.model.get(ParamId::cursorX), ctx_.model.get(ParamId::cursorY),
                                             activeTouchNote(), chord);
                 }) {
        setAcceptsKeystrokes(true);
        ctx_.live.push_back(this);
        syncTargetPolys(true);
        addChipHotspots();
    }

    ~VoronoiCanvas() override {
        if (dragging_) {
            dragging_ = false;
            ctx_.model.endPair(ParamId::cursorX, ParamId::cursorY);
        }
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        layoutChips();
        for (std::size_t i = 0; i < chipHotspots_.size(); ++i) {
            const auto& c = chips_[i];
            chipHotspots_[i]->setBounds(c.x, c.y, c.w, c.h);
        }
    }

    void tick() override {
        touch_.sync();
        const auto& snap = ctx_.model.visuals();
        const auto& terrain = ctx_.model.activeTerrain();
        const int mapIdx = choiceOf(ctx_, ParamId::mapMode);
        const std::uint64_t gen = ctx_.model.terrainGeneration();

        bool dirty = false;
        if (gen != lastGen_ || mapIdx != lastMapIdx_ || terrain.cellCount != cellCount_) {
            lastGen_ = gen;
            lastMapIdx_ = mapIdx;
            syncTargetPolys(cellCount_ == 0 || terrain.cellCount != cellCount_);
            dirty = true;
        }

        // Smooth animated polygon morphing when switching Timbre / Pitch / Time or loading a sample.
        if (morphActive_) {
            const float a = 1.0f - std::exp(-ctx_.dt / 0.065f);
            float maxErr = 0.0f;
            for (int i = 0; i < cellCount_; ++i) {
                auto& cur = curPolys_[static_cast<std::size_t>(i)];
                const auto& tgt = tgtPolys_[static_cast<std::size_t>(i)];
                cur.cx += a * (tgt.cx - cur.cx);
                cur.cy += a * (tgt.cy - cur.cy);
                maxErr = std::max(maxErr, std::abs(tgt.cx - cur.cx) + std::abs(tgt.cy - cur.cy));
                const int n = std::min(cur.count, tgt.count);
                for (int k = 0; k < n; ++k) {
                    cur.vx[static_cast<std::size_t>(k)] +=
                        a * (tgt.vx[static_cast<std::size_t>(k)] - cur.vx[static_cast<std::size_t>(k)]);
                    cur.vy[static_cast<std::size_t>(k)] +=
                        a * (tgt.vy[static_cast<std::size_t>(k)] - cur.vy[static_cast<std::size_t>(k)]);
                    maxErr = std::max(
                        maxErr, std::abs(tgt.vx[static_cast<std::size_t>(k)] - cur.vx[static_cast<std::size_t>(k)]));
                }
            }
            if (maxErr < 0.0008f) {
                curPolys_ = tgtPolys_;
                morphActive_ = false;
            }
            dirty = true;
        }

        // Smooth decay of active grain cell glow (only repaints while active or fading to zero).
        float maxGlow = 0.0f;
        const float decay = std::exp(-ctx_.dt / 0.11f);
        for (int i = 0; i < cellCount_; ++i) {
            auto& g = cellGlow_[static_cast<std::size_t>(i)];
            g *= decay;
            if (g < 0.004f)
                g = 0.0f;
            maxGlow = std::max(maxGlow, g);
        }
        if (snap.active) {
            for (int gi = 0; gi < snap.activeGrainCount; ++gi) {
                const auto& gd = snap.grains[static_cast<std::size_t>(gi)];
                if (gd.cellIndex >= 0 && gd.cellIndex < cellCount_) {
                    auto& g = cellGlow_[static_cast<std::size_t>(gd.cellIndex)];
                    g = std::max(g, std::clamp(gd.amp * 1.15f, 0.0f, 1.0f));
                    maxGlow = std::max(maxGlow, g);
                }
            }
        }
        if (maxGlow > 0.0f || hadGlow_) {
            dirty = true;
            hadGlow_ = (maxGlow > 0.0f);
        }

        for (auto* hs : chipHotspotRow_)
            hs->sync();

        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::cursorX));
        k.add(ctx_.model.get(ParamId::cursorY));
        k.add(ctx_.model.get(ParamId::radius));
        k.add(ctx_.model.get(ParamId::orbitShape));
        k.add(ctx_.model.get(ParamId::orbitDepth));
        k.add(ctx_.model.get(ParamId::grainSizeMs));
        k.add(ctx_.model.get(ParamId::freeze));
        k.add(ctx_.model.get(ParamId::touchPlay));
        k.add(ctx_.model.get(ParamId::source));
        k.add(static_cast<float>(ctx_.model.bounceState()));
        k.add(ctx_.model.isDraggingFileOver() ? 1.0f : 0.0f);
        k.add(static_cast<float>(hoveredCell_));
        k.add(static_cast<float>(hoverChip_));
        k.add(touch_.held() ? 1.0f : 0.0f);
        k.add(static_cast<float>(touch_.chord()));
        if (snap.active) {
            k.add(snap.orbitPhase);
            k.add(snap.cursorX);
            k.add(snap.cursorY);
            k.add(static_cast<float>(snap.activeGrainCount));
        }
        const float keyNow = k.asFloat();
        if (dirty || keyNow != drawnKey_ || snap.active) {
            drawnKey_ = keyNow;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const float w = width();
        const float h = height();
        const float r = ctx_.px(8.0f);
        const auto& t = ctx_.theme;
        const auto& terrain = ctx_.model.activeTerrain();
        const auto& snap = ctx_.model.visuals();
        const bool sounding = snap.active;

        // Obsidian recessed well.
        canvas.setColor(0xff0b0d10u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const float topHud = ctx_.px(kTopH);
        const float stripH = ctx_.px(kStripH);
        const float botHud = ctx_.px(kFootH);
        const visage::Bounds map = plot();
        const float mapX = map.x(), mapY = map.y(), mapW = map.width(), mapH = map.height();
        const float stripY = mapY + mapH;

        const auto toPxX = [&](float u) { return mapX + std::clamp(u, 0.0f, 1.0f) * mapW; };
        const auto toPxY = [&](float v) { return mapY + (1.0f - std::clamp(v, 0.0f, 1.0f)) * mapH; };

        const float curX = sounding ? snap.cursorX : ctx_.model.restParams()[ParamId::cursorX];
        const float curY = sounding ? snap.cursorY : ctx_.model.restParams()[ParamId::cursorY];
        const float rad = std::clamp(ctx_.model.played(static_cast<int>(ParamId::radius)), 0.02f, 0.60f);
        const bool frozen = flagOf(ctx_, ParamId::freeze);
        const int freezeIdx = (frozen && snap.frozenCell >= 0)
                                  ? snap.frozenCell
                                  : (frozen ? terrain.nearestCell(curX, curY, static_cast<MapMode>(lastMapIdx_)) : -1);

        // 1. Render all 96 inset Voronoi crystal polygons with directional glacial-glass facet shading!
        const float insetPx = ctx_.px(0.95f);
        constexpr float kLightX = -0.62f;
        constexpr float kLightY = -0.78f;
        for (int i = 0; i < cellCount_; ++i) {
            const auto& poly = curPolys_[static_cast<std::size_t>(i)];
            if (poly.count < 3)
                continue;
            const auto& cell = terrain.cells[static_cast<std::size_t>(i)];
            const float dx = poly.cx - curX;
            const float dy = poly.cy - curY;
            const float dist = std::sqrt(dx * dx + dy * dy);
            const float inRad = std::clamp(1.0f - dist / std::max(0.04f, rad * 1.15f), 0.0f, 1.0f);
            const float glow = cellGlow_[static_cast<std::size_t>(i)];
            const bool isHovered = (i == hoveredCell_);
            const bool isFrozenCell = (i == freezeIdx);

            const float cxPx = toPxX(poly.cx);
            const float cyPx = toPxY(poly.cy);

            std::array<float, kMaxPolyVerts> pxVerts{};
            std::array<float, kMaxPolyVerts> pyVerts{};
            for (int k = 0; k < poly.count; ++k) {
                const float vx = toPxX(poly.vx[static_cast<std::size_t>(k)]);
                const float vy = toPxY(poly.vy[static_cast<std::size_t>(k)]);
                const float ex = vx - cxPx;
                const float ey = vy - cyPx;
                const float len = std::sqrt(ex * ex + ey * ey);
                const float shrink = (len > insetPx * 2.0f) ? ((len - insetPx) / len) : 0.85f;
                pxVerts[static_cast<std::size_t>(k)] = cxPx + ex * shrink;
                pyVerts[static_cast<std::size_t>(k)] = cyPx + ey * shrink;
            }

            const float boostGlow = std::max(glow, isHovered ? 0.22f : (isFrozenCell ? 0.34f : 0.0f));
            for (int k = 0; k < poly.count; ++k) {
                const int kn = (k + 1) % poly.count;
                const float x1 = pxVerts[static_cast<std::size_t>(k)];
                const float y1 = pyVerts[static_cast<std::size_t>(k)];
                const float x2 = pxVerts[static_cast<std::size_t>(kn)];
                const float y2 = pyVerts[static_cast<std::size_t>(kn)];
                const float mx = 0.5f * (x1 + x2) - cxPx;
                const float my = 0.5f * (y1 + y2) - cyPx;
                const float mLen = std::max(1.0f, std::sqrt(mx * mx + my * my));
                const float facetLight = (mx / mLen) * kLightX + (my / mLen) * kLightY;
                canvas.setColor(voronoiCellArgb(cell.brightness, cell.energyNorm, cell.transientness, inRad, boostGlow,
                                                facetLight));
                canvas.triangle(cxPx, cyPx, x1, y1, x2, y2);
            }

            // Crisp crystalline hairline rim — glows brighter inside Spatial Radius or when firing!
            const unsigned rimCol =
                (isFrozenCell)   ? hba::ui::colour::withAlpha(warmLight(), 0.85f)
                : (glow > 0.12f) ? hba::ui::colour::withAlpha(iceLight(), 0.35f + 0.55f * glow)
                                 : (inRad > 0.05f ? hba::ui::colour::withAlpha(t.accent, 0.14f + 0.32f * inRad)
                                                  : hba::ui::colour::withAlpha(t.ink, isHovered ? 0.28f : 0.075f));
            const float rimW = ctx_.px((isFrozenCell || glow > 0.25f) ? 1.35f : 0.85f);
            canvas.setColor(rimCol);
            for (int k = 0; k < poly.count; ++k) {
                const int kn = (k + 1) % poly.count;
                canvas.segment(pxVerts[static_cast<std::size_t>(k)], pyVerts[static_cast<std::size_t>(k)],
                               pxVerts[static_cast<std::size_t>(kn)], pyVerts[static_cast<std::size_t>(kn)], rimW,
                               false);
            }

            // Subtle Lloyd seed core dot (reflects pitch lock confidence & acoustic energy).
            const float dotR = ctx_.px(1.25f + 0.9f * cell.energyNorm + 1.2f * glow);
            canvas.setColor(glow > 0.15f ? hba::ui::colour::withAlpha(iceLight(), 0.45f + 0.55f * glow)
                                         : hba::ui::colour::withAlpha(t.ink, 0.14f + 0.18f * inRad));
            canvas.circle(cxPx - dotR, cyPx - dotR, 2.0f * dotR);
        }

        // 2. Parametric Orbit Trajectory Path Preview + luminous Fading Comet Trail when sounding!
        const double orbDepth = static_cast<double>(ctx_.model.played(static_cast<int>(ParamId::orbitDepth)));
        const auto orbShape = static_cast<OrbitShape>(choiceOf(ctx_, ParamId::orbitShape));
        const float restX = ctx_.model.restParams()[ParamId::cursorX];
        const float restY = ctx_.model.restParams()[ParamId::cursorY];
        if (orbDepth > 0.015) {
            constexpr int kOrbSteps = 64;
            canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.26f));
            float prevX = 0.0f, prevY = 0.0f;
            for (int s = 0; s <= kOrbSteps; ++s) {
                const double ph = static_cast<double>(s) / static_cast<double>(kOrbSteps);
                const auto pt = evaluateOrbit(orbShape, ph, orbDepth);
                const float px = toPxX(static_cast<float>(std::clamp(static_cast<double>(restX) + pt.dx, 0.01, 0.99)));
                const float py = toPxY(static_cast<float>(std::clamp(static_cast<double>(restY) + pt.dy, 0.01, 0.99)));
                if (s > 0)
                    canvas.segment(prevX, prevY, px, py, ctx_.px(1.05f), true);
                prevX = px;
                prevY = py;
            }
            if (sounding) {
                constexpr int kTrailSteps = 22;
                float trPrevX = 0.0f, trPrevY = 0.0f;
                for (int s = 0; s <= kTrailSteps; ++s) {
                    const float frac = static_cast<float>(s) / static_cast<float>(kTrailSteps);
                    const double ph =
                        hba::dsp::frac(static_cast<double>(snap.orbitPhase) - (1.0 - static_cast<double>(frac)) * 0.30);
                    const auto pt = evaluateOrbit(orbShape, ph, orbDepth);
                    const float px =
                        toPxX(static_cast<float>(std::clamp(static_cast<double>(curX) + pt.dx, 0.01, 0.99)));
                    const float py =
                        toPxY(static_cast<float>(std::clamp(static_cast<double>(curY) + pt.dy, 0.01, 0.99)));
                    if (s > 0) {
                        canvas.setColor(hba::ui::colour::withAlpha(iceLight(), 0.08f + 0.72f * frac * frac));
                        canvas.segment(trPrevX, trPrevY, px, py, ctx_.px(1.0f + 1.3f * frac), true);
                    }
                    trPrevX = px;
                    trPrevY = py;
                }
                const float headR = ctx_.px(2.4f);
                canvas.setColor(iceLight());
                canvas.circle(trPrevX - headR, trPrevY - headR, 2.0f * headR);
            }
        }

        // 3. Spatial Radius Halo Ring around cursor.
        const float curPxX = toPxX(curX);
        const float curPxY = toPxY(curY);
        const float radPxX = rad * mapW;
        const float radPxY = rad * mapH;
        const float radAvg = 0.5f * (radPxX + radPxY);
        if (radAvg > ctx_.px(6.0f)) {
            canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.055f));
            canvas.circle(curPxX - radAvg, curPxY - radAvg, 2.0f * radAvg);
            canvas.setColor(hba::ui::colour::withAlpha(t.accent, dragging_ ? 0.58f : 0.32f));
            canvas.ring(curPxX - radAvg, curPxY - radAvg, 2.0f * radAvg, ctx_.px(1.15f));
        }

        // 4. Glowing Bezier Tendrils connecting live voice cursor to every active firing grain cell!
        if (sounding && snap.activeGrainCount > 0) {
            for (int gi = 0; gi < snap.activeGrainCount; ++gi) {
                const auto& gd = snap.grains[static_cast<std::size_t>(gi)];
                const float gx = toPxX(gd.x);
                const float gy = toPxY(gd.y);
                const unsigned col = gd.shimmer ? warmLight() : iceLight();
                const float alpha = std::clamp(gd.amp * 0.72f, 0.08f, 0.78f);

                // Gentle curved Bezier filament from cursor -> firing tile.
                const float mx = 0.5f * (curPxX + gx) + (gy - curPxY) * 0.10f;
                const float my = 0.5f * (curPxY + gy) - (gx - curPxX) * 0.10f;
                visage::Path tendril;
                tendril.moveTo(curPxX, curPxY);
                tendril.quadraticTo(mx, my, gx, gy);
                canvas.setColor(hba::ui::colour::withAlpha(col, alpha * 0.65f));
                canvas.stroke(tendril, 0.0f, 0.0f, w, h, ctx_.px(1.25f));

                const float gr = ctx_.px(2.6f + 2.4f * gd.amp);
                canvas.setColor(hba::ui::colour::withAlpha(col, alpha));
                canvas.circle(gx - gr, gy - gr, 2.0f * gr);
            }
        }

        // 5. Polyphonic voice orbs with crisp outward note pills & luminous Primary Cursor Handle.
        if (sounding) {
            int activeIdx = 0;
            for (int vi = 0; vi < kTelemetryMaxVoices; ++vi) {
                const auto& vo = snap.voices[static_cast<std::size_t>(vi)];
                if (!vo.active)
                    continue;
                // Spread stacked chord voices delicately around the cursor so each note pill stays crisp and separate.
                const float ang = static_cast<float>(activeIdx) * 1.5707963f + 0.55f;
                const float dxNorm = std::cos(ang);
                const float dyNorm = std::sin(ang);
                const float spreadR = (snap.activeVoices > 1) ? ctx_.px(14.0f) : 0.0f;
                const float vx = toPxX(vo.x) + spreadR * dxNorm;
                const float vy = toPxY(vo.y) + spreadR * dyNorm;
                const float orR = ctx_.px(4.0f + 2.4f * vo.env);
                canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.24f * vo.env));
                canvas.circle(vx - orR * 1.8f, vy - orR * 1.8f, orR * 3.6f);
                canvas.setColor(hba::ui::colour::withAlpha(t.ink, 0.84f));
                canvas.ring(vx - orR, vy - orR, 2.0f * orR, ctx_.px(1.35f));
                if (activeIdx < 6 && vo.env > 0.08f) {
                    const std::string lbl = midiNoteName(vo.midiNote);
                    const float pw = ctx_.px(22.0f);
                    const float ph = ctx_.px(12.0f);
                    const bool goLeft = (snap.activeVoices > 1 && dxNorm < 0.0f);
                    const float px = goLeft ? (vx - orR - ctx_.px(3.0f) - pw) : (vx + orR + ctx_.px(3.0f));
                    const float py = vy - ph * 0.5f;
                    canvas.setColor(0xc80b0d10u);
                    canvas.roundedRectangle(px, py, pw, ph, ctx_.px(3.0f));
                    canvas.setColor(hba::ui::colour::withAlpha(iceLight(), 0.35f));
                    canvas.roundedRectangleBorder(px, py, pw, ph, ctx_.px(3.0f), ctx_.px(0.8f));
                    caps(canvas, ctx_, lbl, px, py + ctx_.px(2.0f), ctx_.px(9.0f), 0.70f + 0.30f * vo.env, 7.5f,
                         visage::Font::kCenter, pw, iceLight());
                }
                ++activeIdx;
            }
        }

        // Primary cursor orb (rest position ring + live modulated core).
        const float restPxX = toPxX(restX);
        const float restPxY = toPxY(restY);
        const float ringR = ctx_.px(kCursorR);
        canvas.setColor(hba::ui::colour::withAlpha(frozen ? warmLight() : t.accent, 0.22f));
        canvas.circle(curPxX - ctx_.px(15.0f), curPxY - ctx_.px(15.0f), ctx_.px(30.0f));
        canvas.setColor(hba::ui::colour::withAlpha(t.ink, 0.90f));
        canvas.ring(restPxX - ringR, restPxY - ringR, 2.0f * ringR, ctx_.px(1.6f));
        const float coreR = ctx_.px(3.6f);
        canvas.setColor(frozen ? warmLight() : iceLight());
        canvas.circle(curPxX - coreR, curPxY - coreR, 2.0f * coreR);

        // 6. Crisp Top HUD Bar inside Terrain frame: Source Name | Map Pills | Touch / Hold / Freeze | Load / WAV.
        canvas.setColor(0xd80b0d10u);
        canvas.roundedRectangle(0.0f, 0.0f, w, topHud, r);
        hline(canvas, 0.0f, topHud, w, ctx_.px(1.0f), t.inkA(0.08f));

        std::string srcTitle = terrain.name.empty() ? "GLASS CHOIR" : upper(terrain.name);
        if (srcTitle.size() > 18u)
            srcTitle = srcTitle.substr(0u, 17u) + "\xe2\x80\xa6";
        char metaBuf[64];
        std::snprintf(metaBuf, sizeof metaBuf, "%d CELLS  ·  %.0f HZ", cellCount_,
                      static_cast<double>(terrain.medianF0Hz));
        const float titleW = textWidth(ctx_, srcTitle, 11.0f, Weight::semibold);
        text(canvas, ctx_, srcTitle, ctx_.px(14.0f), ctx_.px(8.0f), titleW + ctx_.px(8.0f), ctx_.px(18.0f), 11.0f,
             0.96f, Weight::semibold);
        caps(canvas, ctx_, metaBuf, ctx_.px(22.0f) + titleW, ctx_.px(11.5f), ctx_.px(12.0f), 0.44f, 8.2f);

        // Interactive inline glass chips (computed in layoutChips).
        layoutChips();
        const int curMap = choiceOf(ctx_, ParamId::mapMode);
        const bool touchOn = touch_.enabled();
        const auto bState = ctx_.model.bounceState();
        static constexpr const char* kTouchLabels[4] = {"TOUCH", "TOUCH 5", "TOUCH m9", "TOUCH M7"};

        for (int ci = 0; ci < static_cast<int>(chips_.size()); ++ci) {
            const auto& c = chips_[static_cast<std::size_t>(ci)];
            bool active = false;
            unsigned activeCol = t.accent;
            std::string label = c.label;
            if (ci < 3) {
                active = (curMap == ci);
            } else if (ci == 3) {
                active = touchOn;
                label = kTouchLabels[touch_.chord()];
            } else if (ci == 4) {
                active = touch_.held();
                activeCol = iceLight();
            } else if (ci == 5) {
                active = frozen;
                activeCol = warmLight();
            } else if (ci == 7) {
                if (bState == BounceState::rendering) {
                    label = "BOUNCING…";
                    active = true;
                } else if (bState == BounceState::failed) {
                    label = "RETRY WAV";
                } else if (bState == BounceState::ready) {
                    label = "DRAG WAV ↗";
                    active = true;
                }
            }
            const bool hov = (hoverChip_ == ci);
            const unsigned bg =
                active ? hba::ui::colour::withAlpha(activeCol, 0.20f) : (hov ? t.inkA(0.10f) : t.inkA(0.04f));
            const unsigned bd =
                active ? hba::ui::colour::withAlpha(activeCol, 0.65f) : (hov ? t.inkA(0.28f) : t.inkA(0.10f));
            canvas.setColor(bg);
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(bd);
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), ctx_.px(1.0f));
            caps(canvas, ctx_, label, c.x, c.y + ctx_.px(5.0f), ctx_.px(10.0f), active ? 0.98f : (hov ? 0.86f : 0.62f),
                 8.2f, visage::Font::kCenter, c.w, active ? activeCol : t.ink);
        }

        // 7. Live Sample Timeline Mini-Strip (bridges 2D Voronoi tiles back to physical audio sample time!).
        canvas.setColor(0xe0090b0eu);
        canvas.rectangle(0.0f, stripY, w, stripH);
        hline(canvas, 0.0f, stripY, w, ctx_.px(1.0f), t.inkA(0.07f));
        {
            const float midS = stripY + stripH * 0.5f;
            const float halfS = stripH * 0.40f;
            const float stepW = mapW / static_cast<float>(kOverviewPoints);
            float maxPk = 0.05f;
            for (float v : terrain.waveOverview)
                maxPk = std::max(maxPk, v);
            for (std::size_t b = 0u; b < kOverviewPoints; ++b) {
                const float norm = std::clamp(terrain.waveOverview[b] / maxPk, 0.04f, 1.0f);
                const float bh = std::max(ctx_.px(1.0f), norm * halfS);
                canvas.setColor(hba::ui::colour::withAlpha(t.accent, sounding ? 0.26f : 0.16f));
                canvas.rectangle(mapX + static_cast<float>(b) * stepW, midS - bh, std::max(1.0f, stepW - ctx_.px(0.8f)),
                                 bh * 2.0f);
            }
            if (hoveredCell_ >= 0 && hoveredCell_ < cellCount_) {
                const float hx = mapX + terrain.cells[static_cast<std::size_t>(hoveredCell_)].timeNorm * mapW;
                canvas.setColor(t.inkA(0.55f));
                canvas.rectangle(hx - ctx_.px(0.75f), stripY + ctx_.px(1.0f), ctx_.px(1.5f), stripH - ctx_.px(2.0f));
            }
            if (freezeIdx >= 0 && freezeIdx < cellCount_) {
                const float fx = mapX + terrain.cells[static_cast<std::size_t>(freezeIdx)].timeNorm * mapW;
                canvas.setColor(warmLight());
                canvas.rectangle(fx - ctx_.px(1.0f), stripY + ctx_.px(1.0f), ctx_.px(2.0f), stripH - ctx_.px(2.0f));
            }
            if (sounding && snap.activeGrainCount > 0) {
                for (int gi = 0; gi < snap.activeGrainCount; ++gi) {
                    const auto& gd = snap.grains[static_cast<std::size_t>(gi)];
                    const float gx = mapX + std::clamp(gd.timeNorm, 0.0f, 1.0f) * mapW;
                    const unsigned col = gd.shimmer ? warmLight() : iceLight();
                    canvas.setColor(hba::ui::colour::withAlpha(col, std::clamp(0.35f + 0.65f * gd.amp, 0.2f, 0.95f)));
                    canvas.rectangle(gx - ctx_.px(0.9f), stripY + ctx_.px(2.0f), ctx_.px(1.8f), stripH - ctx_.px(4.0f));
                }
            }
        }

        // 8. Bottom Axis Legend / Hovered Tile Acoustic Inspector + Live Cursor Telemetry Strip.
        canvas.setColor(0xea0b0d10u);
        canvas.rectangle(0.0f, h - botHud, w, botHud);
        hline(canvas, 0.0f, h - botHud, w, ctx_.px(1.0f), t.inkA(0.07f));

        if (hoveredCell_ >= 0 && hoveredCell_ < cellCount_) {
            const auto& hc = terrain.cells[static_cast<std::size_t>(hoveredCell_)];
            char cellBuf[96];
            std::snprintf(cellBuf, sizeof cellBuf, "TILE #%02d  ·  %s (%.0f HZ)  ·  BRIGHT %.0f%%  ·  TRANS %.0f%%",
                          hoveredCell_ + 1, hzToNoteName(hc.f0Hz).c_str(), static_cast<double>(hc.f0Hz),
                          static_cast<double>(hc.brightness * 100.0f), static_cast<double>(hc.transientness * 100.0f));
            caps(canvas, ctx_, cellBuf, ctx_.px(14.0f), h - botHud + ctx_.px(6.5f), ctx_.px(10.0f), 0.72f, 8.0f,
                 visage::Font::kLeft, 0.0f, iceLight());
        } else {
            const char* axisLabel =
                (curMap == 0) ? "X BRIGHTNESS   ·   Y TEXTURE"
                              : (curMap == 1 ? "X PITCH REGISTER   ·   Y BRIGHTNESS" : "X TIMELINE   ·   Y BRIGHTNESS");
            caps(canvas, ctx_, axisLabel, ctx_.px(14.0f), h - botHud + ctx_.px(6.5f), ctx_.px(10.0f), 0.44f, 8.0f);
        }

        char hudBuf[128];
        const float sizeMs = ctx_.model.played(static_cast<int>(ParamId::grainSizeMs));
        std::snprintf(hudBuf, sizeof hudBuf,
                      "X %.0f%%  ·  Y %.0f%%  ·  RADIUS %.0f%%  ·  SIZE %.0f MS  ·  WHEEL: SIZE / SHIFT: RADIUS",
                      static_cast<double>(curX * 100.0f), static_cast<double>(curY * 100.0f),
                      static_cast<double>(rad * 100.0f), static_cast<double>(sizeMs));
        caps(canvas, ctx_, hudBuf, ctx_.px(14.0f), h - botHud + ctx_.px(6.5f), ctx_.px(10.0f), 0.56f, 8.0f,
             visage::Font::kRight, w - ctx_.px(28.0f));

        // 8. Luminous Drag-and-Drop Audio Sample Overlay Scrim!
        if (ctx_.model.isDraggingFileOver()) {
            canvas.setColor(0xd0091216u);
            canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
            canvas.setColor(hba::ui::colour::withAlpha(iceLight(), 0.90f));
            canvas.roundedRectangleBorder(ctx_.px(8.0f), ctx_.px(8.0f), w - ctx_.px(16.0f), h - ctx_.px(16.0f), r,
                                          ctx_.px(2.0f));
            text(canvas, ctx_, "DROP AN AUDIO FILE TO TESSELLATE", 0.0f, h * 0.44f, w, ctx_.px(28.0f), 16.0f, 0.96f,
                 Weight::semibold, visage::Font::kCenter, iceLight());
            caps(canvas, ctx_, hba::host::audioFileTypes() + " — ANALYZED INTO 2D VORONOI CELLS", 0.0f,
                 h * 0.44f + ctx_.px(30.0f), ctx_.px(14.0f), 0.62f, 9.0f, visage::Font::kCenter, w);
        }

        // Subtle outer border.
        canvas.setColor(t.inkA(0.11f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverChip_ = chipAt(e.position.x, e.position.y);
        if (hoverChip_ == 7 && ctx_.model.bounceState() == BounceState::idle)
            ctx_.model.prepareWavBounce(false);
        if (hoverChip_ >= 0) {
            hoveredCell_ = -1;
            const std::string loadTip = "Load Audio: browse for an audio file (" + hba::host::audioFileTypes() +
                                        ") to tessellate into Voronoi cells.";
            const std::string_view tips[] = {
                "Timbre Map: arranges cells by spectral brightness and surface texture.",
                "Pitch Map: arranges cells by YIN pitch register and spectral brightness.",
                "Time Map: arranges cells along the sample timeline by brightness.",
                "Touch Play: on, a press on the terrain plays it; Shift-click or the wheel picks the chord.",
                "Hold Latch: latches the Touch note or chord hands-free while you sculpt, whatever Touch Play says.",
                "Freeze: locks grain spawning onto the current Voronoi cell (or right-click any tile).",
                loadTip,
                "WAV Drag-Out: renders a stereo stem of the current terrain and drags it into your DAW.",
            };
            ctx_.hoverTip(*this, hoverChip_ == 3 ? static_cast<int>(ParamId::touchPlay) : -1, tips[hoverChip_]);
            return;
        }
        const auto [u, v] = pixelToMap(e.position.x, e.position.y);
        const auto& terrain = ctx_.model.activeTerrain();
        hoveredCell_ = terrain.nearestCell(u, v, static_cast<MapMode>(lastMapIdx_));
        ctx_.hoverTip(
            *this, -1,
            "Drag to explore the terrain. Right-click a tile to freeze it. Shift-right-click opens the X and Y menus. "
            "Scroll for Grain Size or Shift-scroll for Spatial Radius.");
    }

    void mouseExit(const visage::MouseEvent&) override {
        hoverChip_ = -1;
        hoveredCell_ = -1;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        const int ci = chipAt(e.position.x, e.position.y);
        if (ci >= 0) {
            if (ci < 3) {
                if (e.shouldTriggerPopup())
                    return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::mapMode), e.position);
                if (!e.isLeftButton())
                    return;
                ctx_.model.begin(ParamId::mapMode);
                ctx_.model.set(ParamId::mapMode, static_cast<float>(ci));
                ctx_.model.end(ParamId::mapMode);
            } else if (ci == 3 || ci == 4) {
                touch_.chipDown(ci == 3 ? TouchChip::play : TouchChip::hold, e, ctx_, *this);
                return;
            } else if (ci == 5) {
                if (e.shouldTriggerPopup())
                    return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::freeze), e.position);
                if (!e.isLeftButton())
                    return;
                ctx_.model.begin(ParamId::freeze);
                ctx_.model.set(ParamId::freeze, flagOf(ctx_, ParamId::freeze) ? 0.0f : 1.0f);
                ctx_.model.end(ParamId::freeze);
            } else if (ci == 6) {
                if (!e.isLeftButton())
                    return;
                ctx_.model.openSampleBrowser();
            } else if (ci == 7) {
                if (!e.isLeftButton())
                    return;
                wavPressed_ = true;
                wavDragged_ = false;
                wavPressPos_ = e.position;
                if (ctx_.model.bounceState() == BounceState::idle)
                    ctx_.model.prepareWavBounce(false);
            }
            redraw();
            return;
        }

        if (!takesPress(e.position)) {
            if (e.isLeftButton())
                ctx_.setFocus(Focus::terrain);
            return;
        }

        if (dragging_)
            return;
        if (e.shouldTriggerPopup() && e.isShiftDown())
            return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(ParamId::cursorX),
                                          static_cast<int>(ParamId::cursorY), e.position);
        if (e.shouldTriggerPopup()) {
            const auto [u, v] = pixelToMap(e.position.x, e.position.y);
            ctx_.model.beginPair(ParamId::cursorX, ParamId::cursorY);
            ctx_.model.beginJoined(ParamId::freeze);
            setCursor(u, v);
            ctx_.model.set(ParamId::freeze, flagOf(ctx_, ParamId::freeze) ? 0.0f : 1.0f);
            ctx_.model.end(ParamId::freeze);
            ctx_.model.endPair(ParamId::cursorX, ParamId::cursorY);
            redraw();
            return;
        }

        if (!e.isLeftButton())
            return;

        if (e.repeat_click_count >= 2) {
            ctx_.model.beginPair(ParamId::cursorX, ParamId::cursorY);
            ctx_.model.set(ParamId::cursorX, spec(ParamId::cursorX).def);
            ctx_.model.set(ParamId::cursorY, spec(ParamId::cursorY).def);
            ctx_.model.endPair(ParamId::cursorX, ParamId::cursorY);
            redraw();
            return;
        }

        dragging_ = true;
        ctx_.setFocus(Focus::terrain);
        ctx_.model.beginPair(ParamId::cursorX, ParamId::cursorY);
        applyDragAt(e.position.x, e.position.y);
        touch_.press();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (wavPressed_ && !wavDragged_) {
            if (ctx_.model.bounceState() == BounceState::ready &&
                std::hypot(e.position.x - wavPressPos_.x, e.position.y - wavPressPos_.y) >= ctx_.px(5.0f)) {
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
        if (!dragging_)
            return;
        applyDragAt(e.position.x, e.position.y);
        touch_.drag();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (wavPressed_) {
            const bool click = !wavDragged_ && !e.isCancelled() && chipAt(e.position.x, e.position.y) == 7;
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
        ctx_.model.endPair(ParamId::cursorX, ParamId::cursorY);
        touch_.release();
        redraw();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        const float turn = hba::kit::WheelSteps::notches(e);
        if (const int chip = chipAt(e.position.x, e.position.y); chip == 3 || chip == 4) {
            if (touch_.wheel(e.wheel_delta_y))
                redraw();
            return true;
        }
        if (e.isShiftDown()) {
            const float cur = ctx_.model.get(ParamId::radius);
            ctx_.model.beginNudge(ParamId::radius);
            ctx_.model.set(ParamId::radius, std::clamp(cur + turn * 0.03f, 0.02f, 0.60f));
            ctx_.model.end(ParamId::radius);
        } else {
            const float cur = ctx_.model.get(ParamId::grainSizeMs);
            const float factor = std::pow(1.10f, turn);
            ctx_.model.beginNudge(ParamId::grainSizeMs);
            ctx_.model.set(ParamId::grainSizeMs, std::clamp(cur * factor, 18.0f, 360.0f));
            ctx_.model.end(ParamId::grainSizeMs);
        }
        redraw();
        return true;
    }

  private:
    struct PolyState {
        float cx = 0.5f;
        float cy = 0.5f;
        int count = 0;
        std::array<float, kMaxPolyVerts> vx{};
        std::array<float, kMaxPolyVerts> vy{};
    };

    struct Chip {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        const char* label = "";
    };

    void syncTargetPolys(bool snapImmediate) {
        const auto& terrain = ctx_.model.activeTerrain();
        const int mapIdx = std::clamp(choiceOf(ctx_, ParamId::mapMode), 0, 2);
        cellCount_ = std::clamp(terrain.cellCount, 0, static_cast<int>(kMaxCells));
        for (int i = 0; i < cellCount_; ++i) {
            const auto& site = terrain.cells[static_cast<std::size_t>(i)].maps[static_cast<std::size_t>(mapIdx)];
            auto& dst = tgtPolys_[static_cast<std::size_t>(i)];
            dst.cx = site.x;
            dst.cy = site.y;
            dst.count = std::clamp<int>(site.count, 0, static_cast<int>(kMaxPolyVerts));
            dst.vx = site.vx;
            dst.vy = site.vy;
            if (snapImmediate || curPolys_[static_cast<std::size_t>(i)].count != dst.count)
                curPolys_[static_cast<std::size_t>(i)] = dst;
        }
        morphActive_ = !snapImmediate;
    }

    void layoutChips() {
        const float y = ctx_.px(7.0f);
        const float h = ctx_.px(20.0f);
        const float gap = ctx_.px(4.5f);
        const float wRight = width() - ctx_.px(10.0f);

        // Right-aligned: [TIMBRE] [PITCH] [TIME]  |  [TOUCH] [HOLD] [FREEZE]  |  [LOAD] [WAV ↗]
        const float wWav = ctx_.px(72.0f);
        const float wLoad = ctx_.px(44.0f);
        const float wFreeze = ctx_.px(50.0f);
        const float wHold = ctx_.px(44.0f);
        const float wTouch = ctx_.px(58.0f);
        const float wTime = ctx_.px(38.0f);
        const float wPitch = ctx_.px(44.0f);
        const float wTimbre = ctx_.px(50.0f);

        float rx = wRight;
        rx -= wWav;
        chips_[7] = {rx, y, wWav, h, "WAV \xe2\x86\x97"};
        rx -= gap + wLoad;
        chips_[6] = {rx, y, wLoad, h, "LOAD"};
        rx -= gap * 2.0f + wFreeze;
        chips_[5] = {rx, y, wFreeze, h, "FREEZE"};
        rx -= gap + wHold;
        chips_[4] = {rx, y, wHold, h, "HOLD"};
        rx -= gap + wTouch;
        chips_[3] = {rx, y, wTouch, h, "TOUCH"};
        rx -= gap * 2.0f + wTime;
        chips_[2] = {rx, y, wTime, h, "TIME"};
        rx -= gap + wPitch;
        chips_[1] = {rx, y, wPitch, h, "PITCH"};
        rx -= gap + wTimbre;
        chips_[0] = {rx, y, wTimbre, h, "TIMBRE"};
    }

    int chipAt(float px, float py) {
        layoutChips();
        for (int i = 0; i < static_cast<int>(chips_.size()); ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (px >= c.x && px <= c.x + c.w && py >= c.y && py <= c.y + c.h)
                return i;
        }
        return -1;
    }

    static constexpr float kPadX = 10.0f, kTopH = 34.0f, kStripH = 16.0f, kFootH = 22.0f, kCursorR = 8.5f;

    visage::Bounds plot() const {
        const float x = ctx_.px(kPadX), y = ctx_.px(kTopH);
        return {x, y, std::max(16.0f, width() - 2.0f * x),
                std::max(16.0f, height() - y - ctx_.px(kStripH) - ctx_.px(kFootH))};
    }

    // On the terrain, or on the part of the cursor's ring drawn past its edge.
    bool takesPress(visage::Point at) const {
        const visage::Bounds map = plot();
        const Params& rest = ctx_.model.restParams();
        const float x = map.x() + std::clamp(rest[ParamId::cursorX], 0.0f, 1.0f) * map.width();
        const float y = map.y() + (1.0f - std::clamp(rest[ParamId::cursorY], 0.0f, 1.0f)) * map.height();
        return map.contains(at) || std::hypot(at.x - x, at.y - y) <= ctx_.px(kCursorR);
    }

    std::pair<float, float> pixelToMap(float px, float py) const {
        const visage::Bounds map = plot();
        const float u = std::clamp((px - map.x()) / map.width(), 0.01f, 0.99f);
        const float v = std::clamp(1.0f - (py - map.y()) / map.height(), 0.01f, 0.99f);
        return {u, v};
    }

    int activeTouchNote() const {
        const int last = ctx_.model.visuals().lastMidiNote;
        return (last >= 24 && last <= 96) ? last : 48;
    }

    void applyDragAt(float px, float py) {
        const auto [u, v] = pixelToMap(px, py);
        setCursor(u, v);
        redraw();
    }

    // Puts the cursor's ring at (u, v), whatever the routes add to it at rest.
    void setCursor(float u, float v) {
        ctx_.model.set(ParamId::cursorX, ctx_.model.throughRoutes(ParamId::cursorX, u));
        ctx_.model.set(ParamId::cursorY, ctx_.model.throughRoutes(ParamId::cursorY, v));
    }

    void addChipHotspots() {
        static constexpr std::array<const char*, 3> kMapNames{"Timbre map", "Pitch map", "Time map"};
        chipHotspotRow_.reserve(8);
        for (int i = 0; i < 8; ++i) {
            auto nameFn = [this, i]() -> std::string {
                if (i < 3)
                    return std::string(kMapNames[static_cast<std::size_t>(i)]) +
                           (choiceOf(ctx_, ParamId::mapMode) == i ? ", active" : "");
                if (i == 3)
                    return std::string("Touch play, ") + (touch_.enabled() ? "on" : "off");
                if (i == 4)
                    return std::string("Hold latch, ") + (touch_.held() ? "on" : "off");
                if (i == 5)
                    return std::string("Freeze cell, ") + (flagOf(ctx_, ParamId::freeze) ? "on" : "off");
                if (i == 6)
                    return "Load audio sample";
                if (ctx_.model.bounceState() == BounceState::failed)
                    return "WAV failed. Retry bounce";
                return ctx_.model.bounceState() == BounceState::ready ? "WAV stem, ready" : "Render WAV stem";
            };
            auto pressFn = [this, i] {
                if (i < 3) {
                    ctx_.model.begin(ParamId::mapMode);
                    ctx_.model.set(ParamId::mapMode, static_cast<float>(i));
                    ctx_.model.end(ParamId::mapMode);
                } else if (i == 3) {
                    touch_.togglePlay();
                } else if (i == 4) {
                    touch_.toggleHold();
                } else if (i == 5) {
                    ctx_.model.begin(ParamId::freeze);
                    ctx_.model.set(ParamId::freeze, flagOf(ctx_, ParamId::freeze) ? 0.0f : 1.0f);
                    ctx_.model.end(ParamId::freeze);
                } else if (i == 6) {
                    ctx_.model.openSampleBrowser();
                } else {
                    ctx_.model.prepareWavBounce(true);
                }
                redraw();
            };
            auto hs = std::make_unique<hba::kit::Hotspot>(ctx_, std::move(nameFn), std::move(pressFn));
            hs->setRow(&chipHotspotRow_);
            chipHotspotRow_.push_back(hs.get());
            addChild(hs.get());
            chipHotspots_[static_cast<std::size_t>(i)] = std::move(hs);
        }
    }

    Context& ctx_;
    hba::kit::TouchAudition touch_;
    std::array<PolyState, kMaxCells> curPolys_{};
    std::array<PolyState, kMaxCells> tgtPolys_{};
    std::array<float, kMaxCells> cellGlow_{};
    std::array<Chip, 8> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 8> chipHotspots_{};
    std::vector<hba::kit::Hotspot*> chipHotspotRow_;
    int cellCount_ = 0;
    std::uint64_t lastGen_ = 0u;
    int lastMapIdx_ = -1;
    bool morphActive_ = false;
    bool hadGlow_ = false;
    bool dragging_ = false;
    bool wavPressed_ = false;
    bool wavDragged_ = false;
    visage::Point wavPressPos_{};
    int hoveredCell_ = -1;
    int hoverChip_ = -1;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 2. RIGHT-TOP: EXTREMA-LOCKED GRAIN & WINDOW PRISM CARD
// ============================================================================
class GrainPrismCard final : public visage::Frame, public Live {
  public:
    explicit GrainPrismCard(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr std::array<const char*, 3> kNames{"Silk grain mode", "Cloud grain mode", "Prism grain mode"};
        modeHotspotRow_.reserve(3);
        for (int i = 0; i < 3; ++i) {
            auto hs = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    return std::string(kNames[static_cast<std::size_t>(i)]) +
                           (choiceOf(ctx_, ParamId::grainMode) == i ? ", active" : "");
                },
                [this, i] {
                    ctx_.model.begin(ParamId::grainMode);
                    ctx_.model.set(ParamId::grainMode, static_cast<float>(i));
                    ctx_.model.end(ParamId::grainMode);
                    redraw();
                });
            hs->setRow(&modeHotspotRow_);
            modeHotspotRow_.push_back(hs.get());
            addChild(hs.get());
            modeHotspots_[static_cast<std::size_t>(i)] = std::move(hs);
        }
    }
    ~GrainPrismCard() override {
        if (dragging_) {
            dragging_ = false;
            ctx_.model.endPair(ParamId::grainSizeMs, ParamId::smoothness);
        }
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        const float pillW = ctx_.px(50.0f);
        const float pillH = ctx_.px(18.0f);
        const float gap = ctx_.px(4.0f);
        const float rx = width() - ctx_.px(10.0f) - 3.0f * pillW - 2.0f * gap;
        const float py = ctx_.px(7.0f);
        for (int i = 0; i < 3; ++i)
            modeHotspots_[static_cast<std::size_t>(i)]->setBounds(rx + static_cast<float>(i) * (pillW + gap), py, pillW,
                                                                  pillH);
    }

    void tick() override {
        for (auto* hs : modeHotspotRow_)
            hs->sync();
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::grainMode));
        k.add(ctx_.model.get(ParamId::grainSizeMs));
        k.add(ctx_.model.get(ParamId::density));
        k.add(ctx_.model.get(ParamId::smoothness));
        k.add(ctx_.model.get(ParamId::pitchLock));
        k.add(ctx_.model.get(ParamId::shimmer));
        k.add(static_cast<float>(hoverMode_));
        if (snap.active) {
            k.add(snap.grainWave[24]);
            k.add(static_cast<float>(snap.activeGrainCount));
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

        canvas.setColor(0xff0b0d10u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        // Header + clickable Grain Mode pills (SILK | CLOUD | PRISM).
        caps(canvas, ctx_, "GRAIN PRISM", ctx_.px(12.0f), ctx_.px(11.0f), ctx_.px(11.0f), 0.55f, 8.5f);
        const int curMode = choiceOf(ctx_, ParamId::grainMode);
        const char* names[3] = {"SILK", "CLOUD", "PRISM"};
        const float pillW = ctx_.px(50.0f);
        const float pillH = ctx_.px(18.0f);
        const float gap = ctx_.px(4.0f);
        float rx = w - ctx_.px(10.0f) - 3.0f * pillW - 2.0f * gap;
        for (int i = 0; i < 3; ++i) {
            const float px = rx + static_cast<float>(i) * (pillW + gap);
            const float py = ctx_.px(7.0f);
            const bool act = (curMode == i);
            const bool hov = (hoverMode_ == i);
            canvas.setColor(act ? hba::ui::colour::withAlpha(t.accent, 0.22f) : (hov ? t.inkA(0.09f) : t.inkA(0.03f)));
            canvas.roundedRectangle(px, py, pillW, pillH, ctx_.px(4.0f));
            canvas.setColor(act ? hba::ui::colour::withAlpha(t.accent, 0.65f) : t.inkA(hov ? 0.24f : 0.08f));
            canvas.roundedRectangleBorder(px, py, pillW, pillH, ctx_.px(4.0f), ctx_.px(1.0f));
            caps(canvas, ctx_, names[i], px, py + ctx_.px(4.5f), ctx_.px(10.0f), act ? 0.98f : 0.60f, 8.2f,
                 visage::Font::kCenter, pillW, act ? t.accent : t.ink);
        }

        // Waveform & Adaptive Grain Window plot.
        const visage::Bounds graph = plot();
        const float gx = graph.x(), gy = graph.y(), gw = graph.width(), gh = graph.height();
        const float midY = gy + gh * 0.54f;

        hline(canvas, gx, midY, gw, ctx_.px(1.0f), t.inkA(0.08f));

        const float smooth = ctx_.model.played(static_cast<int>(ParamId::smoothness));
        const float dens = ctx_.model.played(static_cast<int>(ParamId::density));
        const float sizeMs = ctx_.model.played(static_cast<int>(ParamId::grainSizeMs));

        // Draw faint overlapping ghost windows to visualize Density COLA overlap intuitively!
        const int ghostCount = std::clamp(static_cast<int>(std::round(dens)), 1, 6);
        for (int g = 0; g < ghostCount; ++g) {
            const float shift = (static_cast<float>(g) - 0.5f * static_cast<float>(ghostCount - 1)) * 0.14f;
            float prevX = 0.0f, prevY = 0.0f;
            canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.12f));
            for (int i = 0; i < 48; ++i) {
                const float u = static_cast<float>(i) / 47.0f;
                const float wv = static_cast<float>(hba::dsp::adaptiveGrainWindow(u, smooth, 0.15));
                const float x = gx + std::clamp(u + shift, 0.0f, 1.0f) * gw;
                const float y = gy + gh - wv * gh * 0.85f;
                if (i > 0)
                    canvas.segment(prevX, prevY, x, y, ctx_.px(1.0f), true);
                prevX = x;
                prevY = y;
            }
        }

        // Draw real live zoomed grain waveform (or gentle idle harmonic preview).
        {
            float prevX = 0.0f, prevY = midY;
            canvas.setColor(hba::ui::colour::withAlpha(t.ink, snap.active ? 0.65f : 0.24f));
            for (int i = 0; i < kTelemetryWavePts; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kTelemetryWavePts - 1);
                const float win = static_cast<float>(hba::dsp::adaptiveGrainWindow(u, smooth, 0.15));
                const float raw = snap.active ? snap.grainWave[static_cast<std::size_t>(i)]
                                              : (0.45f * std::sin(u * 26.0f) + 0.22f * std::sin(u * 52.0f)) * win;
                const float x = gx + u * gw;
                const float y = midY - std::clamp(raw, -1.0f, 1.0f) * gh * 0.42f;
                if (i > 0)
                    canvas.segment(prevX, prevY, x, y, ctx_.px(1.2f), true);
                prevX = x;
                prevY = y;
            }
        }

        // Draw primary glowing adaptive window envelope!
        {
            float prevX = 0.0f, prevY = 0.0f;
            canvas.setColor(iceLight());
            for (int i = 0; i < kTelemetryWavePts; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kTelemetryWavePts - 1);
                const float wv = snap.active ? snap.grainWindow[static_cast<std::size_t>(i)]
                                             : static_cast<float>(hba::dsp::adaptiveGrainWindow(u, smooth, 0.15));
                const float x = gx + u * gw;
                const float y = gy + gh - wv * gh * 0.88f;
                if (i > 0)
                    canvas.segment(prevX, prevY, x, y, ctx_.px(1.75f), true);
                prevX = x;
                prevY = y;
            }
        }

        // Luminous interactive window-sculpt handle (X = Grain Size, Y = Smoothness).
        {
            const auto [hx, hy] = handleAt(sizeMs, smooth);
            canvas.setColor(hba::ui::colour::withAlpha(iceLight(), dragging_ ? 0.30f : 0.16f));
            canvas.circle(hx - ctx_.px(10.0f), hy - ctx_.px(10.0f), ctx_.px(20.0f));
            canvas.setColor(t.inkA(0.88f));
            canvas.ring(hx - ctx_.px(kHandleR), hy - ctx_.px(kHandleR), ctx_.px(2.0f * kHandleR), ctx_.px(1.35f));
            canvas.setColor(iceLight());
            canvas.circle(hx - ctx_.px(2.2f), hy - ctx_.px(2.2f), ctx_.px(4.4f));
        }

        // Footer telemetry: Size · Density (Wheel) · Smoothness · Live Grains.
        char foot[96];
        std::snprintf(foot, sizeof foot, "%.0f MS  ·  %.1fX (WHEEL)  ·  SMOOTH %.0f%%  ·  %d GRAINS",
                      static_cast<double>(sizeMs), static_cast<double>(dens), static_cast<double>(smooth * 100.0f),
                      snap.activeGrainCount);
        caps(canvas, ctx_, foot, ctx_.px(12.0f), h - ctx_.px(18.0f), ctx_.px(10.0f), 0.52f, 8.0f);

        canvas.setColor(t.inkA(0.11f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverMode_ = modeAt(e.position.x, e.position.y);
        ctx_.hoverTip(*this, -1,
                      "Interactive Grain Prism: drag X for Grain Size, Y to morph C2 Smoothness (Tukey -> Hann -> "
                      "Hann^2). Wheel sets Density; double-click resets.");
    }

    void mouseExit(const visage::MouseEvent&) override {
        hoverMode_ = -1;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragging_)
            return;
        ctx_.hideTip();
        const int m = modeAt(e.position.x, e.position.y);
        if (e.shouldTriggerPopup()) {
            if (m >= 0)
                return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::grainMode), e.position);
            if (takesPress(e.position))
                return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(ParamId::grainSizeMs),
                                              static_cast<int>(ParamId::smoothness), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        if (m >= 0) {
            ctx_.model.begin(ParamId::grainMode);
            ctx_.model.set(ParamId::grainMode, static_cast<float>(m));
            ctx_.model.end(ParamId::grainMode);
            redraw();
            return;
        }
        ctx_.setFocus(Focus::grain);
        if (!takesPress(e.position))
            return;
        if (e.repeat_click_count >= 2) {
            ctx_.model.beginPair(ParamId::grainSizeMs, ParamId::smoothness);
            ctx_.model.set(ParamId::grainSizeMs, spec(ParamId::grainSizeMs).def);
            ctx_.model.set(ParamId::smoothness, spec(ParamId::smoothness).def);
            ctx_.model.endPair(ParamId::grainSizeMs, ParamId::smoothness);
            redraw();
            return;
        }
        dragging_ = true;
        ctx_.model.beginPair(ParamId::grainSizeMs, ParamId::smoothness);
        applyPrismAt(e.position.x, e.position.y);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_)
            applyPrismAt(e.position.x, e.position.y);
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (!dragging_)
            return;
        dragging_ = false;
        ctx_.model.endPair(ParamId::grainSizeMs, ParamId::smoothness);
        redraw();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        const float turn = hba::kit::WheelSteps::notches(e);
        const float cur = ctx_.model.get(ParamId::density);
        ctx_.model.beginNudge(ParamId::density);
        ctx_.model.set(ParamId::density, std::clamp(cur + turn * 0.35f, 1.0f, 8.0f));
        ctx_.model.end(ParamId::density);
        redraw();
        return true;
    }

  private:
    static constexpr float kHandleR = 5.0f;

    visage::Bounds plot() const {
        return {ctx_.px(12.0f), ctx_.px(34.0f), std::max(16.0f, width() - ctx_.px(24.0f)),
                std::max(16.0f, height() - ctx_.px(58.0f))};
    }

    visage::Point handleAt(float sizeMs, float smooth) const {
        const visage::Bounds graph = plot();
        const float sizeU =
            std::clamp(std::log(std::clamp(sizeMs, 18.0f, 360.0f) / 18.0f) / std::log(20.0f), 0.0f, 1.0f);
        return {graph.x() + sizeU * graph.width(),
                graph.y() + (1.0f - std::clamp(smooth, 0.0f, 1.0f)) * graph.height() * 0.86f + graph.height() * 0.06f};
    }

    // On the plot, or on the part of the handle drawn past its edge.
    bool takesPress(visage::Point at) const {
        const auto [x, y] = handleAt(ctx_.model.played(static_cast<int>(ParamId::grainSizeMs)),
                                     ctx_.model.played(static_cast<int>(ParamId::smoothness)));
        return plot().contains(at) || std::hypot(at.x - x, at.y - y) <= ctx_.px(kHandleR);
    }

    void applyPrismAt(float px, float py) {
        const visage::Bounds graph = plot();
        const float u = std::clamp((px - graph.x()) / graph.width(), 0.0f, 1.0f);
        const float v = std::clamp(1.0f - (py - graph.y()) / graph.height(), 0.0f, 1.0f);
        const float ms = 18.0f * std::pow(20.0f, u);
        ctx_.model.set(ParamId::grainSizeMs, ctx_.model.throughRoutes(ParamId::grainSizeMs, ms));
        ctx_.model.set(ParamId::smoothness, ctx_.model.throughRoutes(ParamId::smoothness, v));
        redraw();
    }

    int modeAt(float px, float py) const {
        const float pillW = ctx_.px(50.0f);
        const float pillH = ctx_.px(18.0f);
        const float gap = ctx_.px(4.0f);
        const float rx = width() - ctx_.px(10.0f) - 3.0f * pillW - 2.0f * gap;
        const float top = ctx_.px(7.0f);
        if (py < top || py > top + pillH)
            return -1;
        for (int i = 0; i < 3; ++i) {
            const float x0 = rx + static_cast<float>(i) * (pillW + gap);
            if (px >= x0 && px <= x0 + pillW)
                return i;
        }
        return -1;
    }

    Context& ctx_;
    std::array<std::unique_ptr<hba::kit::Hotspot>, 3> modeHotspots_{};
    std::vector<hba::kit::Hotspot*> modeHotspotRow_;
    int hoverMode_ = -1;
    bool dragging_ = false;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 3. RIGHT-BOTTOM: 2D CUTOFF x WARMTH PERFORMANCE SCULPT PAD + SUB LOCK METER
// ============================================================================
class SculptPadCard final : public visage::Frame, public Live {
  public:
    explicit SculptPadCard(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~SculptPadCard() override {
        if (dragging_) {
            dragging_ = false;
            const ParamId yParam = shiftDrag_ ? ParamId::filterRes : ParamId::warmth;
            ctx_.model.endPair(ParamId::filterCutoff, yParam);
        }
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::filterModel));
        k.add(ctx_.model.get(ParamId::filterCutoff));
        k.add(ctx_.model.get(ParamId::filterRes));
        k.add(ctx_.model.get(ParamId::filterShape));
        k.add(ctx_.model.get(ParamId::warmth));
        k.add(ctx_.model.get(ParamId::subLevel));
        k.add(ctx_.model.get(ParamId::subLock));
        if (snap.active) {
            k.add(snap.spectrum[8]);
            k.add(snap.subCorrelation);
            k.add(snap.effectiveCutoffHz);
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
        const Params p = ctx_.model.playedParams();

        canvas.setColor(0xff0b0d10u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);

        const auto fm = filterModelAt(p.choice(ParamId::filterModel));
        const auto& finfo = hba::dsp::filterInfo(fm);
        caps(canvas, ctx_, "SCULPT  ·  " + upper(finfo.name), ctx_.px(12.0f), ctx_.px(11.0f), ctx_.px(11.0f), 0.62f,
             8.5f);

        // SUB MONO correlation pill top-right!
        const bool subOn = flagOf(ctx_, ParamId::subLock);
        const float subCorr = std::clamp(snap.subCorrelation, 0.0f, 1.0f);
        char subBuf[32];
        std::snprintf(subBuf, sizeof subBuf, subOn ? "SUB MONO %.2f" : "SUB FREE", static_cast<double>(subCorr));
        caps(canvas, ctx_, subBuf, ctx_.px(12.0f), ctx_.px(11.0f), ctx_.px(11.0f), subOn ? 0.90f : 0.44f, 8.2f,
             visage::Font::kRight, w - ctx_.px(24.0f), subOn ? t.accent : t.ink);

        const visage::Bounds graph = plot();
        const float gx = graph.x(), gy = graph.y(), gw = graph.width(), gh = graph.height();
        const auto heightOf = [](float db) { return std::clamp((db + 28.0f) / 42.0f, 0.0f, 1.0f); };
        const float zeroY = gy + (1.0f - heightOf(0.0f)) * gh;

        // Subtle dB reference grid.
        hline(canvas, gx, zeroY, gw, ctx_.px(1.0f), t.inkA(0.08f));

        // 1. Live 32-band logarithmic output spectrum softly behind the filter curve.
        if (snap.active) {
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float x0 = gx + freqToUnit(static_cast<float>(spectrumBandHz(b - 0.5))) * gw;
                const float x1 = gx + freqToUnit(static_cast<float>(spectrumBandHz(b + 0.5))) * gw;
                const float lvl = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                const float bh = lvl * gh * 0.82f;
                canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.14f + 0.18f * lvl));
                canvas.rectangle(x0, gy + gh - bh, std::max(1.0f, x1 - x0 - 1.5f), bh);
            }
        }

        // 2. Exact 23-model FilterResponse curve!
        {
            std::array<float, hba::dsp::kPicturePoints> db{};
            ctx_.model.filterCurve(ctx_.model.playedFilter(), unitToFreq(0.0f), unitToFreq(1.0f), db);
            // The box runs past the plot, so that a line along its edge keeps its width.
            const float pad = ctx_.px(4.0f), tall = gh + 2.0f * pad;
            if (curve_.numPoints() != hba::dsp::kPicturePoints)
                curve_.setNumPoints(hba::dsp::kPicturePoints);
            for (int i = 0; i < hba::dsp::kPicturePoints; ++i)
                curve_[i] = (pad + (1.0f - heightOf(db[static_cast<std::size_t>(i)])) * gh) / tall;
            canvas.setColor(t.accent);
            canvas.graphLine(curve_, gx, gy - pad, gw, tall, ctx_.px(1.75f));
        }

        // 3. Draggable 2D CUTOFF (X) x WARMTH (Y) performance handle!
        const float cutHz = p[ParamId::filterCutoff];
        const float warmth = std::clamp(p[ParamId::warmth], 0.0f, 1.0f);
        const auto [hx, hy] = handleAt(p);

        const unsigned hCol = hba::ui::colour::lerpArgb(iceLight(), warmLight(), warmth);
        canvas.setColor(hba::ui::colour::withAlpha(hCol, 0.22f));
        canvas.circle(hx - ctx_.px(12.0f), hy - ctx_.px(12.0f), ctx_.px(24.0f));
        canvas.setColor(t.inkA(0.92f));
        canvas.ring(hx - ctx_.px(kHandleR), hy - ctx_.px(kHandleR), ctx_.px(2.0f * kHandleR), ctx_.px(1.5f));
        canvas.setColor(hCol);
        canvas.circle(hx - ctx_.px(2.8f), hy - ctx_.px(2.8f), ctx_.px(5.6f));

        // Footer: Cutoff · Warmth · Sub Level.
        char foot[96];
        const float subLvl = ctx_.model.played(static_cast<int>(ParamId::subLevel)) * 100.0f;
        std::snprintf(foot, sizeof foot, "CUT %s  ·  WARM %.0f%%  ·  SUB %.0f%% (WHEEL)",
                      ctx_.model.format(ParamId::filterCutoff, cutHz).c_str(), static_cast<double>(warmth * 100.0f),
                      static_cast<double>(subLvl));
        caps(canvas, ctx_, foot, ctx_.px(12.0f), h - ctx_.px(18.0f), ctx_.px(10.0f), 0.54f, 8.2f);

        canvas.setColor(t.inkA(0.11f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent&) override {
        ctx_.hoverTip(*this, -1,
                      "2D Sculpt Pad: drag X for Filter Cutoff, Y for ADAA2 Warmth (Shift+drag for Resonance). Wheel "
                      "sets Mono Sub Anchor.");
    }
    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragging_)
            return;
        ctx_.hideTip();
        const ParamId yParam = e.isShiftDown() ? ParamId::filterRes : ParamId::warmth;
        if (e.shouldTriggerPopup()) {
            if (takesPress(e.position))
                return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(ParamId::filterCutoff),
                                              static_cast<int>(yParam), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        ctx_.setFocus(Focus::filter);
        if (!takesPress(e.position))
            return;
        dragging_ = true;
        shiftDrag_ = e.isShiftDown();
        ctx_.model.beginPair(ParamId::filterCutoff, yParam);
        applyAt(e.position.x, e.position.y);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_)
            applyAt(e.position.x, e.position.y);
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (!dragging_)
            return;
        dragging_ = false;
        const ParamId yParam = shiftDrag_ ? ParamId::filterRes : ParamId::warmth;
        ctx_.model.endPair(ParamId::filterCutoff, yParam);
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (std::abs(e.wheel_delta_y) < 1.0e-5f)
            return false;
        const float turn = hba::kit::WheelSteps::notches(e);
        const float cur = ctx_.model.get(ParamId::subLevel);
        ctx_.model.beginNudge(ParamId::subLevel);
        ctx_.model.set(ParamId::subLevel, std::clamp(cur + turn * 0.05f, 0.0f, 1.0f));
        ctx_.model.end(ParamId::subLevel);
        redraw();
        return true;
    }

  private:
    static constexpr float kHandleR = 6.5f;

    visage::Bounds plot() const {
        return {ctx_.px(12.0f), ctx_.px(30.0f), std::max(16.0f, width() - ctx_.px(24.0f)),
                std::max(16.0f, height() - ctx_.px(56.0f))};
    }

    visage::Point handleAt(const Params& p) const {
        const visage::Bounds graph = plot();
        return {graph.x() + freqToUnit(p[ParamId::filterCutoff]) * graph.width(),
                graph.y() + (1.0f - std::clamp(p[ParamId::warmth], 0.0f, 1.0f)) * graph.height()};
    }

    // On the plot, or on the part of the handle drawn past its edge.
    bool takesPress(visage::Point at) const {
        const auto [x, y] = handleAt(ctx_.model.playedParams());
        return plot().contains(at) || std::hypot(at.x - x, at.y - y) <= ctx_.px(kHandleR);
    }

    void applyAt(float px, float py) {
        const visage::Bounds graph = plot();
        const float u = std::clamp((px - graph.x()) / graph.width(), 0.0f, 1.0f);
        const float v = std::clamp(1.0f - (py - graph.y()) / graph.height(), 0.0f, 1.0f);
        const ParamId yParam = shiftDrag_ ? ParamId::filterRes : ParamId::warmth;
        ctx_.model.set(ParamId::filterCutoff, ctx_.model.throughRoutes(ParamId::filterCutoff, unitToFreq(u)));
        ctx_.model.set(yParam, ctx_.model.throughRoutes(yParam, v));
        redraw();
    }

    Context& ctx_;
    bool dragging_ = false;
    bool shiftDrag_ = false;
    float drawnKey_ = -1.0f;
    visage::GraphData curve_;
};

// ============================================================================
// 4. STATION NAVIGATION STRIP (TERRAIN · GRAIN · FILTER · ENVELOPES · HALO)
// ============================================================================
class StationStrip final : public visage::Frame, public Live {
  public:
    explicit StationStrip(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr std::array<const char*, 5> kNames{"Terrain station", "Grain station", "Filter station",
                                                           "Envelopes station", "Halo station"};
        tabHotspotRow_.reserve(5);
        for (int i = 0; i < 5; ++i) {
            auto hs = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    return std::string(kNames[static_cast<std::size_t>(i)]) +
                           (static_cast<int>(ctx_.focus) == i ? ", active" : "");
                },
                [this, i] {
                    ctx_.openStation(static_cast<Focus>(i));
                    redraw();
                });
            hs->setRow(&tabHotspotRow_);
            tabHotspotRow_.push_back(hs.get());
            addChild(hs.get());
            tabHotspots_[static_cast<std::size_t>(i)] = std::move(hs);
        }
    }
    ~StationStrip() override {
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        layoutTabs();
        const float h = height();
        for (int i = 0; i < 5; ++i)
            tabHotspots_[static_cast<std::size_t>(i)]->setBounds(tabs_[static_cast<std::size_t>(i)].x, 0.0f,
                                                                 tabs_[static_cast<std::size_t>(i)].w, h);
    }

    void tick() override {
        for (auto* hs : tabHotspotRow_)
            hs->sync();
        Key k;
        k.add(static_cast<float>(ctx_.focus));
        k.add(static_cast<float>(hovered_));
        k.add(ctx_.model.get(ParamId::source));
        k.add(ctx_.model.get(ParamId::grainMode));
        k.add(ctx_.model.get(ParamId::grainSizeMs));
        k.add(ctx_.model.get(ParamId::filterModel));
        k.add(ctx_.model.get(ParamId::voiceMode));
        k.add(ctx_.model.get(ParamId::haloMix));
        const float now = k.asFloat();
        if (now != drawnKey_) {
            drawnKey_ = now;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float h = height();
        layoutTabs();
        for (int i = 0; i < 5; ++i) {
            const auto& tab = tabs_[static_cast<std::size_t>(i)];
            const bool active = (static_cast<int>(ctx_.focus) == i);
            const bool hov = (hovered_ == i);
            const std::string sub = summaryFor(i);

            if (active || hov) {
                canvas.setColor(active ? hba::ui::colour::withAlpha(t.accent, 0.11f) : t.inkA(0.05f));
                canvas.roundedRectangle(tab.x, ctx_.px(2.0f), tab.w, h - ctx_.px(4.0f), ctx_.px(5.0f));
            }
            caps(canvas, ctx_, tab.title, tab.x + ctx_.px(10.0f), ctx_.px(7.5f), ctx_.px(11.0f),
                 active ? 0.98f : (hov ? 0.85f : 0.60f), 9.0f, visage::Font::kLeft, 0.0f, active ? t.accent : t.ink);
            text(canvas, ctx_, sub, tab.x + ctx_.px(10.0f), ctx_.px(19.0f), tab.w - ctx_.px(16.0f), ctx_.px(13.0f),
                 10.0f, active ? 0.78f : 0.42f);
            if (active) {
                canvas.setColor(t.accent);
                canvas.rectangle(tab.x + ctx_.px(8.0f), h - ctx_.px(2.5f), tab.w - ctx_.px(16.0f), ctx_.px(2.0f));
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hovered_ = tabAt(e.position.x);
        if (hovered_ >= 0)
            ctx_.hoverTip(*this, -1,
                          "Click to open the " + std::string(tabs_[static_cast<std::size_t>(hovered_)].title) +
                              " page.");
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
        if (idx >= 0 && idx < 5) {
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
        const float tabW = (w - 4.0f * gap) / 5.0f;
        const char* titles[5] = {"TERRAIN", "GRAIN", "FILTER", "ENVELOPES", "HALO"};
        float x = 0.0f;
        for (int i = 0; i < 5; ++i) {
            tabs_[static_cast<std::size_t>(i)] = {x, tabW, titles[i]};
            x += tabW + gap;
        }
    }

    int tabAt(float px) {
        layoutTabs();
        for (int i = 0; i < 5; ++i)
            if (px >= tabs_[static_cast<std::size_t>(i)].x &&
                px <= tabs_[static_cast<std::size_t>(i)].x + tabs_[static_cast<std::size_t>(i)].w)
                return i;
        return -1;
    }

    std::string summaryFor(int i) const {
        if (i == 0)
            return ctx_.model.activeTerrain().name;
        if (i == 1) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%s · %.0f ms", hba::kit::choiceName(ctx_, ParamId::grainMode).c_str(),
                          static_cast<double>(ctx_.model.get(ParamId::grainSizeMs)));
            return buf;
        }
        if (i == 2)
            return std::string(hba::dsp::filterInfo(filterModelAt(choiceOf(ctx_, ParamId::filterModel))).name);
        if (i == 3)
            return hba::kit::choiceName(ctx_, ParamId::voiceMode);
        return ctx_.model.format(ParamId::haloMix, ctx_.model.get(ParamId::haloMix));
    }

    Context& ctx_;
    std::array<Tab, 5> tabs_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 5> tabHotspots_{};
    std::vector<hba::kit::Hotspot*> tabHotspotRow_;
    int hovered_ = -1;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// STAGE CONTAINER PANEL
// ============================================================================
class StagePanel final : public Panel {
  public:
    explicit StagePanel(Context& ctx)
        : Panel(ctx), voronoi_(add<VoronoiCanvas>(ctx)), prism_(add<GrainPrismCard>(ctx)),
          sculpt_(add<SculptPadCard>(ctx)), strip_(add<StationStrip>(ctx)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::env), static_cast<int>(ModSource::orbitX),
                                    static_cast<int>(ModSource::orbitY), static_cast<int>(ModSource::vel),
                                    static_cast<int>(ModSource::slide), static_cast<int>(ModSource::pressure),
                                    hba::kit::kNoSource})) {}

    void resized() override {
        voronoi_.setBounds(px(24.0f), px(12.0f), px(828.0f), px(346.0f));
        prism_.setBounds(px(868.0f), px(12.0f), px(388.0f), px(148.0f));
        sculpt_.setBounds(px(868.0f), px(170.0f), px(388.0f), px(188.0f));
        strip_.setBounds(px(24.0f), px(366.0f), px(640.0f), px(38.0f));
        const float sw = std::min(px(576.0f), sources_.contentWidth());
        sources_.setBounds(px(1256.0f) - sw, px(373.0f), sw, px(26.0f));
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    VoronoiCanvas& voronoi_;
    GrainPrismCard& prism_;
    SculptPadCard& sculpt_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace ts::ui
