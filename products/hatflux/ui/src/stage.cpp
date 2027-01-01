// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hatflux Hero Stage (1280x411):
//   Left (x=24..640, y=12..354): 3D Spinning Lathed Bronze Cymbal, a ring to each band
//   Right Top-Left (x=654..840, y=12..214): Foot-Clutch Pedestal & PhISEM Granular Particle Chamber
//   Right Top-Right (x=850..1256, y=12..214): 48-Band High-End Spectrum & Analytical Metal BP / Tone Filter
//   Right Bottom (x=654..1256, y=224..354): Live 4-Lane Polymetric Micro-Groove Top-Loop Ribbon
//   Bottom Strip (y=364..404): 6 station tabs on left + canonical hba::kit::SourceStrip on right.
#include "panels.h"

#include "ss/dsp_law.h"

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

namespace ss::ui {

namespace {

constexpr float kPi = 3.14159265f;
constexpr unsigned kCardBg = 0xff0f0f13u;

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

float freqToUnit(float hz) {
    const float lo = std::log2(200.0f);
    const float hi = std::log2(20000.0f);
    return std::clamp((std::log2(std::clamp(hz, 200.0f, 20000.0f)) - lo) / (hi - lo), 0.0f, 1.0f);
}

float unitToFreq(float u) { return 200.0f * std::pow(20000.0f / 200.0f, std::clamp(u, 0.0f, 1.0f)); }

float dbToY(float db, float gy, float gh) {
    const float u = std::clamp((db - (-24.0f)) / (18.0f - (-24.0f)), 0.0f, 1.0f);
    return gy + (1.0f - u) * gh;
}

struct StageDepthDrag {
    int slot = -1;
    int expectedSource = hba::kit::kNoSource;
    int expectedDest = -1;
    float startY = 0.0f;
    float startAmt = 0.0f;
    bool fresh = false;

    bool active() const noexcept { return slot >= 0; }

    bool begin(Context& ctx, ParamId pid, float py) {
        if (slot >= 0 || ctx.selectedSource == hba::kit::kNoSource)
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
// 1. 3D SPINNING LATHED BRONZE CYMBAL
// ============================================================================
class CymbalDiscStage final : public visage::Frame, public Live {
  public:
    explicit CymbalDiscStage(Context& ctx)
        : ctx_(ctx),
          touch_(ctx.model,
                 {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = 1, .chord = 0, .follows = true},
                 [this](bool on, int) {
                     ctx_.model.setTouchPlay(on, ctx_.model.get(ParamId::plateStrike),
                                             ctx_.model.get(ParamId::clutchOpen));
                 }) {
        ctx_.live.push_back(this);
        for (int i = 0; i < 7; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    if (i == 0)
                        return std::string("MPE, ") + (mpeOn() ? "on" : "off") +
                               ". Press to damp each hit, slide to change strike colour and bend its tuning.";
                    if (i == 1)
                        return std::string("Touch Play, ") + (touch_.enabled() ? "on" : "off");
                    if (i == 2)
                        return touch_.held() ? "Hold audition, on" : "Hold audition, off";
                    if (i == 3)
                        return "Hit bronze cymbal audition";
                    if (i == 4)
                        return std::string("Micro-Groove loop mode, ") +
                               std::string(
                                   choices::grooveMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::grooveMode))]);
                    if (i == 5)
                        return ctx_.model.bounceState() == BounceState::failed ? "WAV failed. Retry bounce"
                                                                               : "Export rendered WAV top-loop or hit";
                    return "Export 4-lane GM MIDI clip";
                },
                [this, i]() { activateChip(i); });
            addChild(spot.get());
            chipRow_.push_back(spot.get());
            chipSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
        for (auto* spot : chipRow_)
            spot->setRow(&chipRow_);
    }

    ~CymbalDiscStage() override {
        auto& list = ctx_.live;
        list.erase(std::remove(list.begin(), list.end(), this), list.end());
    }

    void tick() override {
        touch_.sync();
        const float dt = ctx_.dt;
        const auto& v = ctx_.model.visuals();
        const bool active = v.activeVoices > 0 || v.shimmerGlow > 0.01f || v.chokeFlash > 0.01f || touch_.sounding();
        if (active) {
            spinPhase_ += dt * (0.45f + 0.95f * v.shimmerGlow);
            if (spinPhase_ > 2.0f * kPi)
                spinPhase_ -= 2.0f * kPi;
        }

        glow_.target = std::clamp(std::max(v.shimmerGlow, (v.peakL + v.peakR) * 0.65f), 0.0f, 1.0f);
        chokeGlow_.target = std::clamp(v.chokeFlash, 0.0f, 1.0f);
        clutchVis_.target = v.active ? v.clutchGap : ctx_.model.restParams()[ParamId::clutchOpen];

        const bool movedGlow = glow_.step(dt, 0.055f);
        const bool movedChoke = chokeGlow_.step(dt, 0.045f);
        const bool movedClutch = clutchVis_.step(dt, 0.040f);

        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::plateAlloy));
        k.add(ctx_.model.get(ParamId::plateStrike));
        k.add(ctx_.model.get(ParamId::clutchOpen));
        k.add(ctx_.model.get(ParamId::platePitch));
        k.add(ctx_.model.get(ParamId::plateShimmer));
        k.add(ctx_.model.get(ParamId::plateRivets));
        k.add(ctx_.model.get(ParamId::metalLogic));
        k.add(ctx_.model.get(ParamId::grooveMode));
        k.add(mpeOn() ? 1.f : 0.f);
        k.add(ctx_.model.get(ParamId::touchPlay));
        k.add(static_cast<float>(ctx_.model.bounceState()));
        k.add(touch_.held() ? 1.0f : 0.0f);
        k.add(touch_.touching() ? 1.0f : 0.0f);
        k.add(static_cast<float>(hoverChip_));
        k.add(dragging_ ? 1.0f : 0.0f);
        const float key = k.asFloat();
        if (active || key != drawnKey_ || movedGlow || movedChoke || movedClutch) {
            drawnKey_ = key;
            for (auto* spot : chipRow_)
                spot->sync();
            redraw();
        }
    }

    void resized() override {
        layoutChips();
        for (int i = 0; i < 7; ++i) {
            const auto& r = chips_[static_cast<std::size_t>(i)];
            chipSpots_[static_cast<std::size_t>(i)]->setBounds(r.x, r.y, r.w, r.h);
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const float w = width();
        const float h = height();
        const float r = ctx_.px(8.0f);
        layoutChips();

        canvas.setColor(kCardBg);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, ctx_.px(1.0f));

        const Params played = ctx_.model.playedParams();
        const auto alloy = static_cast<PlateAlloy>(choiceOf(ctx_, ParamId::plateAlloy));
        const auto logic = static_cast<MetalLogic>(choiceOf(ctx_, ParamId::metalLogic));
        const float strike = std::clamp(played[ParamId::plateStrike], 0.0f, 1.0f);
        const float clutch = std::clamp(clutchVis_.value, 0.0f, 1.0f);
        const float shimmer = std::clamp(played[ParamId::plateShimmer], 0.0f, 1.0f);
        const float rivets = std::clamp(played[ParamId::plateRivets], 0.0f, 1.0f);
        const float energy = std::clamp(glow_.value, 0.0f, 1.0f);
        const float chokeF = std::clamp(chokeGlow_.value, 0.0f, 1.0f);

        const float cx = w * 0.5f;
        const float cyBase = h * 0.545f;
        const float rx = std::min(w * 0.405f, ctx_.px(236.0f));
        const float ry = rx * 0.365f;

        // Ambient radial molten bronze aura beneath the twin hi-hat plates
        const unsigned baseAlloyCol = alloyColor(alloy, energy);
        for (int ring = 3; ring >= 1; --ring) {
            const float rr = rx * (0.62f + 0.18f * static_cast<float>(ring));
            const float rry = rr * 0.42f;
            const float alpha = (0.028f + 0.072f * energy + 0.032f * shimmer) / static_cast<float>(ring);
            canvas.setColor(hba::ui::colour::withAlpha(baseAlloyCol, alpha));
            canvas.roundedRectangle(cx - rr, cyBase - rry, 2.0f * rr, 2.0f * rry, rry);
        }

        // Physical vertical separation between bottom & top hi-hat plates driven by Foot Clutch
        const float maxGapPx = ctx_.px(34.0f);
        const float minGapPx = ctx_.px(4.5f);
        const float gapPx = lerp(minGapPx, maxGapPx, smoothstep(clutch));
        const float bottomCy = cyBase + gapPx * 0.55f;
        const float topCy = cyBase - gapPx * 0.55f;

        // Lower hi-hat stand tube
        canvas.setColor(t.inkA(0.14f));
        canvas.roundedRectangle(cx - ctx_.px(2.5f), bottomCy + ry * 0.65f, ctx_.px(5.0f), ctx_.px(50.0f),
                                ctx_.px(2.0f));

        auto drawPlate = [&](float plateCy, bool isTop, float wobbleAngle) {
            constexpr int kRimPts = 84;
            const float bevelDy = ctx_.px(isTop ? 3.5f : 4.5f);
            {
                visage::Path bevel;
                for (int i = 0; i <= kRimPts; ++i) {
                    const float a = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(kRimPts);
                    const float ripple =
                        isTop ? (std::sin(a * 4.0f + spinPhase_ * 2.2f) * ctx_.px(1.8f) * energy) : 0.0f;
                    const float x = cx + rx * std::cos(a);
                    const float y =
                        plateCy + bevelDy + ry * std::sin(a) + ripple + wobbleAngle * std::cos(a) * ctx_.px(5.0f);
                    if (i == 0)
                        bevel.moveTo(x, y);
                    else
                        bevel.lineTo(x, y);
                }
                canvas.setColor(hba::ui::colour::withAlpha(alloyColor(alloy, 0.14f), isTop ? 0.55f : 0.40f));
                canvas.stroke(bevel, 0.0f, 0.0f, w, h, ctx_.px(isTop ? 3.8f : 3.2f), visage::Path::Join::Round,
                              visage::Path::EndCap::Round);
            }

            // The top plate has a groove for each band of the sound, the lowest at the bell, rippling as it rings.
            const int numGrooves = isTop ? law::kPlateBands : 5;
            for (int g = 0; g < numGrooves; ++g) {
                const float u = 0.25f + 0.75f * static_cast<float>(g + 1) / static_cast<float>(numGrooves);
                const float grx = rx * u;
                const float gry = ry * u;
                const float level =
                    isTop ? std::clamp(v.plateBands[static_cast<std::size_t>(g)] * 1.4f, 0.0f, 1.0f) : (energy * 0.22f);
                const float ripples = static_cast<float>(1 + g / 2);
                const float lift = ctx_.px(5.5f) * level * (0.35f + 0.65f * u);

                visage::Path ring;
                for (int i = 0; i <= kRimPts; ++i) {
                    const float a = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(kRimPts);
                    const float ripple = std::sin(ripples * a + spinPhase_ * (1.2f + 0.3f * u)) * lift;
                    const float x = cx + grx * std::cos(a);
                    const float y =
                        plateCy + gry * std::sin(a) + ripple + wobbleAngle * std::cos(a) * ctx_.px(6.5f) * u;
                    if (i == 0)
                        ring.moveTo(x, y);
                    else
                        ring.lineTo(x, y);
                }
                const float alpha = isTop ? (0.18f + 0.42f * level + (g == numGrooves - 1 ? 0.36f : 0.0f))
                                          : (0.12f + (g == numGrooves - 1 ? 0.24f : 0.0f));
                const unsigned col = alloyColor(alloy, std::clamp(energy * 0.7f + level * 0.55f, 0.0f, 1.0f));
                canvas.setColor(hba::ui::colour::withAlpha(col, std::min(0.95f, alpha)));
                canvas.stroke(ring, 0.0f, 0.0f, w, h, ctx_.px(g == numGrooves - 1 ? 2.1f : 1.15f),
                              visage::Path::Join::Round, visage::Path::EndCap::Round);
            }

            if (!isTop)
                return;

            // Specular rotating studio spotlight wedges gleaming across the lathed bronze top surface!
            for (int wIdx = 0; wIdx < 2; ++wIdx) {
                const float a0 = spinPhase_ * 0.65f + (wIdx == 0 ? 0.35f : (kPi + 0.35f));
                const float span = 0.48f;
                for (int s = 0; s < 5; ++s) {
                    const float a = a0 + (static_cast<float>(s) / 4.0f - 0.5f) * span;
                    const float rIn = rx * 0.23f;
                    const float rOut = rx * 0.96f;
                    const float x1 = cx + rIn * std::cos(a);
                    const float y1 = plateCy + (rIn * 0.365f) * std::sin(a);
                    const float x2 = cx + rOut * std::cos(a);
                    const float y2 = plateCy + (rOut * 0.365f) * std::sin(a);
                    const float glintA =
                        (0.08f + 0.14f * energy) * (1.0f - std::abs(static_cast<float>(s) - 2.0f) * 0.32f);
                    canvas.setColor(hba::ui::colour::withAlpha(brassLight(), glintA));
                    canvas.segment(x1, y1, x2, y2, ctx_.px(1.6f), true);
                }
            }

            // Raised central 3D Bell Dome
            const float bellRx = rx * 0.235f;
            const float bellRy = ry * 0.27f;
            const float bellLift = ctx_.px(11.0f);
            for (int b = 0; b < 4; ++b) {
                const float frac = 1.0f - static_cast<float>(b) * 0.24f;
                const float by = plateCy - bellLift * (1.0f - frac * 0.85f);
                visage::Path dome;
                for (int i = 0; i <= 40; ++i) {
                    const float a = 2.0f * kPi * static_cast<float>(i) / 40.0f;
                    const float x = cx + bellRx * frac * std::cos(a);
                    const float y = by + bellRy * frac * std::sin(a);
                    if (i == 0)
                        dome.moveTo(x, y);
                    else
                        dome.lineTo(x, y);
                }
                canvas.setColor(
                    hba::ui::colour::withAlpha(brassLight(), 0.24f + 0.18f * static_cast<float>(b) + 0.25f * energy));
                canvas.stroke(dome, 0.0f, 0.0f, w, h, ctx_.px(b == 0 ? 1.8f : 1.25f), visage::Path::Join::Round,
                              visage::Path::EndCap::Round);
            }

            // Center clutch spindle rod & chrome wingnut
            canvas.setColor(t.inkA(0.45f));
            canvas.roundedRectangle(cx - ctx_.px(2.0f), plateCy - bellLift - ctx_.px(24.0f), ctx_.px(4.0f),
                                    ctx_.px(24.0f), ctx_.px(1.5f));
            canvas.setColor(hba::ui::colour::withAlpha(titaniumLight(), 0.65f));
            canvas.roundedRectangle(cx - ctx_.px(7.0f), plateCy - bellLift - ctx_.px(14.0f), ctx_.px(14.0f),
                                    ctx_.px(5.0f), ctx_.px(2.0f));
        };

        drawPlate(bottomCy, false, 0.0f);

        const float slosh = static_cast<float>(law::clutchSloshFactor(clutch));
        if (slosh > 0.05f && energy > 0.02f) {
            canvas.setColor(hba::ui::colour::withAlpha(brassLight(), std::min(0.65f, slosh * energy * 0.72f)));
            canvas.segment(cx - rx * 0.94f, cyBase, cx + rx * 0.94f, cyBase, ctx_.px(2.6f), true);
        }

        const float wobble = std::sin(spinPhase_ * 4.5f) * energy * (0.25f + 0.75f * clutch);
        drawPlate(topCy, true, wobble);

        // Glowing Sizzle Rivet Sparks dancing around the outer bow
        if (rivets > 0.02f) {
            const float sparkEnergy = std::max(v.rivetSpark, energy * rivets * 0.6f);
            for (int rv = 0; rv < 6; ++rv) {
                const float ang = static_cast<float>(rv) * (kPi / 3.0f) + 0.38f + spinPhase_ * 0.15f;
                const float rPos = rx * 0.74f;
                const float sx = cx + rPos * std::cos(ang);
                const float sy = topCy + (rPos * 0.365f) * std::sin(ang);
                const float pulse = 0.5f + 0.5f * std::sin(spinPhase_ * 9.0f + static_cast<float>(rv) * 1.9f);
                const float rad = ctx_.px(2.0f + 2.8f * sparkEnergy * pulse);
                canvas.setColor(hba::ui::colour::withAlpha(brassLight(), 0.25f + 0.72f * sparkEnergy * pulse));
                canvas.circle(sx - rad, sy - rad, 2.0f * rad);
            }
        }

        if (chokeF > 0.04f) {
            visage::Path clampRing;
            for (int i = 0; i <= 64; ++i) {
                const float a = 2.0f * kPi * static_cast<float>(i) / 64.0f;
                const float x = cx + (rx * 1.03f) * std::cos(a);
                const float y = cyBase + (ry * 1.03f) * std::sin(a);
                if (i == 0)
                    clampRing.moveTo(x, y);
                else
                    clampRing.lineTo(x, y);
            }
            canvas.setColor(hba::ui::colour::withAlpha(copperLight(), chokeF * 0.75f));
            canvas.stroke(clampRing, 0.0f, 0.0f, w, h, ctx_.px(2.4f), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        }

        // Interactive Stick Impact Reticle moving radially from Bell (0%) to Rim Edge (100%)
        {
            const float radFrac = 0.16f + 0.80f * strike;
            const float reticleAng = 0.52f;
            const float sx = cx + rx * radFrac * std::cos(reticleAng);
            const float sy = topCy + ry * radFrac * std::sin(reticleAng) - (1.0f - strike) * ctx_.px(6.0f);
            const float outerR = ctx_.px(8.5f + 4.0f * energy);
            canvas.setColor(hba::ui::colour::withAlpha(bronzeLight(), 0.22f + 0.30f * energy));
            canvas.circle(sx - outerR, sy - outerR, 2.0f * outerR);
            const float innerR = ctx_.px(4.2f);
            canvas.setColor(dragging_ ? brassLight() : bronzeLight());
            canvas.circle(sx - innerR, sy - innerR, 2.0f * innerR);
            canvas.setColor(t.bg);
            canvas.circle(sx - ctx_.px(1.8f), sy - ctx_.px(1.8f), ctx_.px(3.6f));
        }

        // Top-left title
        caps(canvas, ctx_, "BRONZE PLATE", ctx_.px(14.0f), ctx_.px(10.0f), ctx_.px(18.0f), 0.72f, 9.2f,
             visage::Font::kLeft, ctx_.px(210.0f));

        // Header interactive chips: MPE | PLAY | HOLD | HIT | LOOP | WAV | MIDI
        const int gMode = choiceOf(ctx_, ParamId::grooveMode);
        const auto bState = ctx_.model.bounceState();
        const std::array<std::string, 7> chipLabels{
            "MPE",
            "PLAY",
            "HOLD",
            "HIT",
            gMode == 0 ? "LOOP" : (gMode == 1 ? "LOOP ON" : "LATCH"),
            bState == BounceState::rendering ? "WAV..."
            : bState == BounceState::failed  ? "RETRY"
                                             : "WAV",
            "MIDI",
        };
        const std::array<bool, 7> chipLit{
            mpeOn(), touch_.enabled(), touch_.held(), energy > 0.25f, gMode > 0, bState == BounceState::ready, false,
        };
        for (int i = 0; i < 7; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const auto& c = chips_[ui];
            const bool lit = chipLit[ui];
            const bool hov = (hoverChip_ == i);
            const unsigned accent = (i == 4) ? brassLight() : ((i == 5 || i == 6) ? titaniumLight() : bronzeLight());
            canvas.setColor(lit ? hba::ui::colour::withAlpha(accent, 0.20f) : t.inkA(hov ? 0.11f : 0.055f));
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(lit ? hba::ui::colour::withAlpha(accent, 0.72f) : t.inkA(hov ? 0.28f : 0.14f));
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), ctx_.px(1.0f));
            caps(canvas, ctx_, chipLabels[ui], c.x, c.y, c.h, lit ? 1.0f : (hov ? 0.92f : 0.68f), 8.6f,
                 visage::Font::kCenter, c.w, lit ? accent : hba::kit::kInk);
        }

        // Bottom HUD status readout pill
        char hud[128];
        std::snprintf(hud, sizeof hud, "%s  ×  %s  ·  CLUTCH %.0f%%  ·  STRIKE %.0f%%",
                      upper(choices::plateAlloy[static_cast<std::size_t>(alloy)]).c_str(),
                      upper(choices::metalLogic[static_cast<std::size_t>(logic)]).c_str(), clutch * 100.0f,
                      strike * 100.0f);
        const float hudW = ctx_.px(396.0f);
        const float hudH = ctx_.px(22.0f);
        const float hudX = (w - hudW) * 0.5f;
        const float hudY = h - hudH - ctx_.px(10.0f);
        canvas.setColor(hba::ui::colour::withAlpha(t.bg, 0.78f));
        canvas.roundedRectangle(hudX, hudY, hudW, hudH, ctx_.px(11.0f));
        canvas.setColor(t.inkA(0.14f));
        canvas.roundedRectangleBorder(hudX, hudY, hudW, hudH, ctx_.px(11.0f), ctx_.px(1.0f));
        tabular(canvas, ctx_, hud, hudX, hudY, hudH, 9.0f, 0.84f, Weight::medium, visage::Font::kCenter, hudW);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = chipAt(e.position.x, e.position.y);
        if (h != hoverChip_) {
            hoverChip_ = h;
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hoverChip_ != -1) {
            hoverChip_ = -1;
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragging_ || depthDrag_.active())
            return;
        if (e.shouldTriggerPopup()) {
            const int c = chipAt(e.position.x, e.position.y);
            if (c >= 0 && c != 1 && c != 4)
                return;
            if (c == 1) {
                hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::touchPlay), e.position);
                return;
            }
            if (c == 4) {
                hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::grooveMode), e.position);
                return;
            }
            if (e.isShiftDown())
                return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::platePitch), e.position);
            return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(ParamId::plateStrike),
                                          static_cast<int>(ParamId::clutchOpen), e.position);
        }
        if (!e.isLeftButton())
            return;

        const int c = chipAt(e.position.x, e.position.y);
        if (c >= 0) {
            activateChip(c);
            return;
        }

        if (!plot().contains(e.position))
            return;

        if (e.isAltDown()) {
            if (depthDrag_.begin(ctx_, ParamId::clutchOpen, e.position.y)) {
                redraw();
                return;
            }
        }

        dragShift_ = e.isShiftDown();
        dragging_ = true;
        dragStartY_ = e.position.y;
        dragStartPitch_ = ctx_.model.get(ParamId::platePitch);
        if (dragShift_) {
            ctx_.model.begin(ParamId::platePitch);
        } else {
            ctx_.model.beginPair(ParamId::plateStrike, ParamId::clutchOpen);
            applySurfacePos(e.position.x, e.position.y);
            touch_.press();
        }
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (depthDrag_.active()) {
            depthDrag_.drag(ctx_, e.position.y, e.isShiftDown());
            redraw();
            return;
        }
        if (!dragging_)
            return;
        if (dragShift_) {
            const float delta = (dragStartY_ - e.position.y) * (2.5f / std::max(1.0f, ctx_.px(1.0f)));
            ctx_.model.set(ParamId::platePitch, std::clamp(dragStartPitch_ + delta, 120.0f, 1600.0f));
        } else {
            applySurfacePos(e.position.x, e.position.y);
            touch_.drag();
        }
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (depthDrag_.active()) {
            depthDrag_.end(ctx_, e.isCancelled());
            redraw();
            return;
        }
        if (!dragging_) {
            touch_.mouseUp(e);
            return;
        }
        dragging_ = false;
        if (dragShift_) {
            ctx_.model.end(ParamId::platePitch);
        } else {
            touch_.mouseUp(e);
            ctx_.model.endPair(ParamId::plateStrike, ParamId::clutchOpen);
        }
        redraw();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (hba::kit::WheelSteps::notches(e) == 0.0f)
            return false;
        if (chipAt(e.position.x, e.position.y) == 0 && ctx_.model.setMpe) {
            ctx_.model.setMpe(hba::kit::WheelSteps::notches(e) > 0.0f);
            redraw();
            return true;
        }
        const int by = wheelSteps_.step(e);
        if (by == 0)
            return true;
        const int next = (choiceOf(ctx_, ParamId::plateAlloy) - by + 5) % 5;
        ctx_.model.beginNudge(ParamId::plateAlloy);
        ctx_.model.set(ParamId::plateAlloy, static_cast<float>(next));
        ctx_.model.end(ParamId::plateAlloy);
        redraw();
        return true;
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
    struct ChipRect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    bool mpeOn() const { return ctx_.model.mpe && ctx_.model.mpe(); }

    void layoutChips() {
        const float y = ctx_.px(9.0f);
        const float h = ctx_.px(20.0f);
        const float gap = ctx_.px(4.5f);
        const std::array<float, 7> ws{ctx_.px(40.0f), ctx_.px(42.0f), ctx_.px(44.0f), ctx_.px(34.0f),
                                      ctx_.px(62.0f), ctx_.px(38.0f), ctx_.px(40.0f)};
        float total = gap * 6.0f;
        for (float cw : ws)
            total += cw;
        float x = width() - ctx_.px(12.0f) - total;
        for (int i = 0; i < 7; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            chips_[ui] = {x, y, ws[ui], h};
            x += ws[ui] + gap;
        }
    }

    int chipAt(float px, float py) {
        layoutChips();
        for (int i = 0; i < 7; ++i) {
            const auto& r = chips_[static_cast<std::size_t>(i)];
            if (px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h)
                return i;
        }
        return -1;
    }

    void activateChip(int idx) {
        if (idx == 0) {
            if (ctx_.model.setMpe)
                ctx_.model.setMpe(!mpeOn());
        } else if (idx == 1) {
            touch_.togglePlay();
        } else if (idx == 2) {
            touch_.toggleHold();
        } else if (idx == 3) {
            ctx_.model.triggerHit(0, 0.92f, ctx_.model.get(ParamId::clutchOpen));
        } else if (idx == 4) {
            const int next = (choiceOf(ctx_, ParamId::grooveMode) + 1) % 3;
            ctx_.model.begin(ParamId::grooveMode);
            ctx_.model.set(ParamId::grooveMode, static_cast<float>(next));
            ctx_.model.end(ParamId::grooveMode);
        } else if (idx == 5) {
            if (ctx_.model.bounceState() == BounceState::ready)
                ctx_.model.startWavDrag();
            else
                ctx_.model.prepareWavBounce(true);
        } else if (idx == 6) {
            ctx_.model.startMidiDrag();
        }
        redraw();
    }

    // Strike across and Clutch up: the plate and its strike point stay inside it.
    visage::Bounds plot() const {
        const float x = ctx_.px(46.0f), y = ctx_.px(44.0f);
        return {x, y, std::max(1.0f, width() - 2.0f * x), std::max(1.0f, height() - y - ctx_.px(46.0f))};
    }

    void applySurfacePos(float mx, float my) {
        const visage::Bounds plate = plot();
        const float u = std::clamp((mx - plate.x()) / plate.width(), 0.0f, 1.0f);
        const float v = std::clamp(1.0f - (my - plate.y()) / plate.height(), 0.0f, 1.0f);
        ctx_.model.set(ParamId::plateStrike, ctx_.model.throughRoutes(ParamId::plateStrike, u));
        ctx_.model.set(ParamId::clutchOpen, ctx_.model.throughRoutes(ParamId::clutchOpen, v));
    }

    Context& ctx_;
    std::array<ChipRect, 7> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 7> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    Smooth glow_{0.0f, 0.0f};
    Smooth chokeGlow_{0.0f, 0.0f};
    Smooth clutchVis_{0.18f, 0.18f};
    float spinPhase_ = 0.0f;
    float drawnKey_ = -1.0f;
    int hoverChip_ = -1;
    bool dragging_ = false;
    bool dragShift_ = false;
    float dragStartY_ = 0.0f;
    float dragStartPitch_ = 420.0f;
    StageDepthDrag depthDrag_{};
    hba::kit::TouchAudition touch_;
};

// ============================================================================
// 2. FOOT-CLUTCH PEDESTAL & PhISEM GRANULAR PARTICLE CHAMBER
// ============================================================================
class ClutchShakerCard final : public visage::Frame, public Live {
  public:
    explicit ClutchShakerCard(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        chickSpot_ = std::make_unique<hba::kit::Hotspot>(
            ctx_, []() { return std::string("Trigger Foot-Pedal Chick and choke open cymbal"); },
            [this]() {
                ctx_.model.triggerPedalChick(0.92f);
                redraw();
            });
        addChild(chickSpot_.get());
    }

    ~ClutchShakerCard() override {
        auto& list = ctx_.live;
        list.erase(std::remove(list.begin(), list.end(), this), list.end());
    }

    void tick() override {
        const auto& v = ctx_.model.visuals();
        const bool active = v.activeVoices > 0 || v.shakerEnergy > 0.01f || v.chokeFlash > 0.01f;
        shakerGlow_.target = std::clamp(v.shakerEnergy, 0.0f, 1.0f);
        clutchSmooth_.target = v.active ? v.clutchGap : ctx_.model.restParams()[ParamId::clutchOpen];
        const bool mS = shakerGlow_.step(ctx_.dt, 0.05f);
        const bool mC = clutchSmooth_.step(ctx_.dt, 0.04f);

        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::clutchOpen));
        k.add(ctx_.model.get(ParamId::shakerModel));
        k.add(ctx_.model.get(ParamId::shakerDensity));
        k.add(ctx_.model.get(ParamId::shakerTone));
        k.add(ctx_.model.get(ParamId::shakerLevel));
        k.add(hoverChick_ ? 1.0f : 0.0f);
        const float key = k.asFloat();
        if (active || key != drawnKey_ || mS || mC) {
            drawnKey_ = key;
            redraw();
        }
    }

    void resized() override {
        chickRect_ = {width() - ctx_.px(58.0f), ctx_.px(9.0f), ctx_.px(48.0f), ctx_.px(18.0f)};
        chickSpot_->setBounds(chickRect_.x, chickRect_.y, chickRect_.w, chickRect_.h);
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const float w = width();
        const float h = height();
        const float r = ctx_.px(8.0f);

        canvas.setColor(kCardBg);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, ctx_.px(1.0f));

        caps(canvas, ctx_, "CLUTCH", ctx_.px(11.0f), ctx_.px(10.0f), ctx_.px(16.0f), 0.72f, 8.8f, visage::Font::kLeft,
             ctx_.px(100.0f));

        const bool chokeLit = v.chokeFlash > 0.08f;
        canvas.setColor(chokeLit ? hba::ui::colour::withAlpha(copperLight(), 0.28f)
                                 : t.inkA(hoverChick_ ? 0.14f : 0.06f));
        canvas.roundedRectangle(chickRect_.x, chickRect_.y, chickRect_.w, chickRect_.h, ctx_.px(4.0f));
        canvas.setColor(chokeLit ? copperLight() : t.inkA(hoverChick_ ? 0.34f : 0.16f));
        canvas.roundedRectangleBorder(chickRect_.x, chickRect_.y, chickRect_.w, chickRect_.h, ctx_.px(4.0f),
                                      ctx_.px(1.0f));
        caps(canvas, ctx_, "CHICK", chickRect_.x, chickRect_.y, chickRect_.h, chokeLit ? 1.0f : 0.84f, 8.0f,
             visage::Font::kCenter, chickRect_.w, chokeLit ? copperLight() : hba::kit::kInk);

        // Left Sub-Zone: Vertical Foot-Clutch Pedestal Gauge
        const float clutch = std::clamp(clutchSmooth_.value, 0.0f, 1.0f);
        const visage::Bounds pedal = pedalPlot();
        const float lx = pedal.x(), ly = pedal.y(), lw = pedal.width(), lh = pedal.height();
        const float lcx = lx + lw * 0.5f;

        canvas.setColor(hba::ui::colour::withAlpha(t.bg, 0.72f));
        canvas.roundedRectangle(lx, ly, lw, lh, ctx_.px(6.0f));
        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(lx, ly, lw, lh, ctx_.px(6.0f), ctx_.px(1.0f));

        const float sloshTop = ly + lh * (1.0f - 0.55f);
        const float sloshH = lh * 0.30f;
        canvas.setColor(hba::ui::colour::withAlpha(brassLight(), 0.11f));
        canvas.rectangle(lx + ctx_.px(3.0f), sloshTop, lw - ctx_.px(6.0f), sloshH);

        canvas.setColor(t.inkA(0.24f));
        canvas.roundedRectangle(lcx - ctx_.px(1.5f), ly + ctx_.px(8.0f), ctx_.px(3.0f), lh - ctx_.px(16.0f),
                                ctx_.px(1.5f));

        const float botY = ly + lh - ctx_.px(18.0f);
        const float topY = lerp(botY - ctx_.px(6.0f), ly + ctx_.px(18.0f), clutch);
        canvas.setColor(hba::ui::colour::withAlpha(bronzeLight(), 0.55f));
        canvas.roundedRectangle(lx + ctx_.px(8.0f), botY, lw - ctx_.px(16.0f), ctx_.px(4.5f), ctx_.px(2.0f));
        canvas.setColor(bronzeLight());
        canvas.roundedRectangle(lx + ctx_.px(6.0f), topY, lw - ctx_.px(12.0f), ctx_.px(5.0f), ctx_.px(2.2f));
        if (clutch > 0.18f && clutch < 0.65f) {
            canvas.setColor(hba::ui::colour::withAlpha(brassLight(), 0.25f));
            canvas.rectangle(lx + ctx_.px(12.0f), topY + ctx_.px(5.0f), lw - ctx_.px(24.0f),
                             std::max(1.0f, botY - topY - ctx_.px(5.0f)));
        }

        char cBuf[24];
        std::snprintf(cBuf, sizeof cBuf, "%.0f%%", clutch * 100.0f);
        tabular(canvas, ctx_, cBuf, lx, ly + lh + ctx_.px(4.0f), ctx_.px(16.0f), 8.8f, 0.78f, Weight::medium,
                visage::Font::kCenter, lw);

        // Right Sub-Zone: Live PhISEM 24-Particle Shaker Chamber
        const visage::Bounds chamber = shakerPlot();
        const float rx = chamber.x(), ry = chamber.y(), rw = chamber.width(), rh = chamber.height();
        canvas.setColor(hba::ui::colour::withAlpha(t.bg, 0.80f));
        canvas.roundedRectangle(rx, ry, rw, rh, ctx_.px(6.0f));
        const float shkE = shakerGlow_.value;
        canvas.setColor(hba::ui::colour::withAlpha(titaniumLight(), 0.14f + 0.42f * shkE));
        canvas.roundedRectangleBorder(rx, ry, rw, rh, ctx_.px(6.0f), ctx_.px(1.0f));

        const float dens = std::clamp(ctx_.model.playedParams()[ParamId::shakerDensity], 0.0f, 1.0f);
        const int visCount = std::clamp(6 + static_cast<int>(dens * 18.0f), 6, kTelemetryParticles);
        for (int i = 0; i < visCount; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const float px = rx + ctx_.px(6.0f) + std::clamp(v.particleX[ui], 0.02f, 0.98f) * (rw - ctx_.px(12.0f));
            const float py = ry + ctx_.px(6.0f) + std::clamp(v.particleY[ui], 0.02f, 0.98f) * (rh - ctx_.px(12.0f));
            const float amp = std::max(0.18f, v.particleAmp[ui]);
            const float rad = ctx_.px(1.6f + 2.2f * amp);
            canvas.setColor(hba::ui::colour::withAlpha(titaniumLight(), 0.24f + 0.72f * amp));
            canvas.circle(px - rad, py - rad, 2.0f * rad);
        }

        const int sModel = choiceOf(ctx_, ParamId::shakerModel);
        caps(canvas, ctx_, upper(choices::shakerModel[static_cast<std::size_t>(sModel)]), rx, ry + rh + ctx_.px(4.0f),
             ctx_.px(16.0f), 0.90f, 8.0f, visage::Font::kCenter, rw, titaniumLight());
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const bool hc = inRect(e.position.x, e.position.y, chickRect_);
        if (hc != hoverChick_) {
            hoverChick_ = hc;
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hoverChick_) {
            hoverChick_ = false;
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragMode_ != 0)
            return;
        if (e.shouldTriggerPopup()) {
            if (pedalPlot().contains(e.position))
                return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::clutchOpen), e.position);
            if (shakerPlot().contains(e.position))
                return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(ParamId::shakerDensity),
                                              static_cast<int>(ParamId::shakerTone), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        if (inRect(e.position.x, e.position.y, chickRect_)) {
            ctx_.model.triggerPedalChick(0.92f);
            redraw();
            return;
        }
        if (pedalPlot().contains(e.position)) {
            dragMode_ = 1;
            ctx_.model.begin(ParamId::clutchOpen);
            applyClutchY(e.position.y);
            ctx_.model.triggerHit(0, 0.82f, ctx_.model.get(ParamId::clutchOpen));
        } else if (shakerPlot().contains(e.position)) {
            dragMode_ = 2;
            ctx_.model.beginPair(ParamId::shakerDensity, ParamId::shakerTone);
            applyShakerXY(e.position.x, e.position.y);
            ctx_.model.triggerHit(1, 0.88f);
        }
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragMode_ == 1)
            applyClutchY(e.position.y);
        else if (dragMode_ == 2)
            applyShakerXY(e.position.x, e.position.y);
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (dragMode_ == 1)
            ctx_.model.end(ParamId::clutchOpen);
        else if (dragMode_ == 2) {
            ctx_.model.endPair(ParamId::shakerDensity, ParamId::shakerTone);
        }
        dragMode_ = 0;
        redraw();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (hba::kit::WheelSteps::notches(e) == 0.0f)
            return false;
        const int by = wheelSteps_.step(e);
        if (by == 0)
            return true;
        const int next = (choiceOf(ctx_, ParamId::shakerModel) - by + 6) % 6;
        ctx_.model.beginNudge(ParamId::shakerModel);
        ctx_.model.set(ParamId::shakerModel, static_cast<float>(next));
        ctx_.model.end(ParamId::shakerModel);
        redraw();
        return true;
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };
    static bool inRect(float px, float py, const Rect& r) {
        return px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h;
    }

    visage::Bounds pedalPlot() const {
        return {ctx_.px(12.0f), ctx_.px(34.0f), ctx_.px(62.0f), std::max(1.0f, height() - ctx_.px(62.0f))};
    }

    visage::Bounds shakerPlot() const {
        const visage::Bounds pedal = pedalPlot();
        const float x = pedal.right() + ctx_.px(8.0f);
        return {x, pedal.y(), std::max(1.0f, width() - x - ctx_.px(10.0f)), pedal.height()};
    }

    void applyClutchY(float py) {
        const visage::Bounds pedal = pedalPlot();
        const float u = std::clamp(1.0f - (py - pedal.y()) / pedal.height(), 0.0f, 1.0f);
        ctx_.model.set(ParamId::clutchOpen, ctx_.model.throughRoutes(ParamId::clutchOpen, u));
    }

    void applyShakerXY(float px, float py) {
        const visage::Bounds chamber = shakerPlot();
        const float u = std::clamp((px - chamber.x()) / chamber.width(), 0.0f, 1.0f);
        const float v = std::clamp(1.0f - (py - chamber.y()) / chamber.height(), 0.0f, 1.0f);
        ctx_.model.set(ParamId::shakerDensity, ctx_.model.throughRoutes(ParamId::shakerDensity, u));
        constexpr const ParamSpec& toneSpec = spec(ParamId::shakerTone);
        const float tone = toneSpec.min * std::pow(toneSpec.max / toneSpec.min, v);
        ctx_.model.set(ParamId::shakerTone, ctx_.model.throughRoutes(ParamId::shakerTone, tone));
    }

    Context& ctx_;
    Rect chickRect_{};
    std::unique_ptr<hba::kit::Hotspot> chickSpot_;
    Smooth shakerGlow_{0.0f, 0.0f};
    Smooth clutchSmooth_{0.18f, 0.18f};
    float drawnKey_ = -1.0f;
    bool hoverChick_ = false;
    int dragMode_ = 0;
};

// ============================================================================
// 3. 48-BAND HIGH-END SPECTRUM & ANALYTICAL METAL BP + MASTER TONE CARD
// ============================================================================
class MetalSpectrumCard final : public visage::Frame, public Live {
  public:
    explicit MetalSpectrumCard(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        logicSpot_ = std::make_unique<hba::kit::Hotspot>(
            ctx_,
            [this]() {
                return std::string("Metallic Matrix Logic, ") +
                       std::string(choices::metalLogic[static_cast<std::size_t>(choiceOf(ctx_, ParamId::metalLogic))]);
            },
            [this]() { cycleLogic(); });
        bankSpot_ = std::make_unique<hba::kit::Hotspot>(
            ctx_,
            [this]() {
                return std::string("Metallic Matrix Bank, ") +
                       std::string(choices::metalBank[static_cast<std::size_t>(choiceOf(ctx_, ParamId::metalBank))]);
            },
            [this]() { cycleBank(); });
        addChild(logicSpot_.get());
        addChild(bankSpot_.get());
    }

    ~MetalSpectrumCard() override {
        auto& list = ctx_.live;
        list.erase(std::remove(list.begin(), list.end(), this), list.end());
    }

    void tick() override {
        const auto& v = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::metalBank));
        k.add(ctx_.model.get(ParamId::metalLogic));
        k.add(ctx_.model.get(ParamId::metalBpFreq));
        k.add(ctx_.model.get(ParamId::metalBpQ));
        k.add(ctx_.model.get(ParamId::hpCutoff));
        k.add(ctx_.model.get(ParamId::hpRes));
        k.add(ctx_.model.get(ParamId::toneTilt));
        k.add(static_cast<float>(dragOrb_));
        k.add(static_cast<float>(hoverPill_));
        const float key = k.asFloat();
        if (v.activeVoices > 0 || key != drawnKey_) {
            drawnKey_ = key;
            logicSpot_->sync();
            bankSpot_->sync();
            redraw();
        }
    }

    void resized() override {
        const float y = ctx_.px(9.0f);
        const float h = ctx_.px(18.0f);
        logicRect_ = {width() - ctx_.px(68.0f), y, ctx_.px(58.0f), h};
        bankRect_ = {logicRect_.x - ctx_.px(80.0f), y, ctx_.px(75.0f), h};
        logicSpot_->setBounds(logicRect_.x, logicRect_.y, logicRect_.w, logicRect_.h);
        bankSpot_->setBounds(bankRect_.x, bankRect_.y, bankRect_.w, bankRect_.h);
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const Params played = ctx_.model.playedParams();
        const float w = width();
        const float h = height();
        const float r = ctx_.px(8.0f);

        canvas.setColor(kCardBg);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, ctx_.px(1.0f));

        caps(canvas, ctx_, "SPECTRUM · METAL · TONE", ctx_.px(12.0f), ctx_.px(10.0f), ctx_.px(16.0f), 0.72f, 8.8f,
             visage::Font::kLeft, ctx_.px(190.0f));

        const int bank = choiceOf(ctx_, ParamId::metalBank);
        const int logic = choiceOf(ctx_, ParamId::metalLogic);
        auto drawPill = [&](const Rect& rc, const std::string& label, unsigned col, bool hov) {
            canvas.setColor(hba::ui::colour::withAlpha(col, hov ? 0.24f : 0.14f));
            canvas.roundedRectangle(rc.x, rc.y, rc.w, rc.h, ctx_.px(4.0f));
            canvas.setColor(hba::ui::colour::withAlpha(col, hov ? 0.80f : 0.50f));
            canvas.roundedRectangleBorder(rc.x, rc.y, rc.w, rc.h, ctx_.px(4.0f), ctx_.px(1.0f));
            caps(canvas, ctx_, label, rc.x, rc.y, rc.h, 1.0f, 7.8f, visage::Font::kCenter, rc.w, col);
        };
        drawPill(bankRect_, upper(choices::metalBank[static_cast<std::size_t>(bank)]), bronzeLight(), hoverPill_ == 1);
        drawPill(logicRect_, upper(choices::metalLogic[static_cast<std::size_t>(logic)]), brassLight(),
                 hoverPill_ == 2);

        const visage::Bounds graph = plot();
        const float gx = graph.x(), gy = graph.y(), gw = graph.width(), gh = graph.height();

        hline(canvas, gx, dbToY(0.0f, gy, gh), gw, ctx_.px(1.0f), t.inkA(0.11f));
        hline(canvas, gx, dbToY(-12.0f, gy, gh), gw, ctx_.px(1.0f), t.inkA(0.05f));
        constexpr std::array<float, 4> kGridHz{500.0f, 2000.0f, 6000.0f, 12000.0f};
        constexpr std::array<const char*, 4> kGridLbl{"500", "2k", "6k", "12k"};
        for (int i = 0; i < 4; ++i) {
            const float x = gx + freqToUnit(kGridHz[static_cast<std::size_t>(i)]) * gw;
            vline(canvas, x, gy, gh, ctx_.px(1.0f), t.inkA(0.05f));
            tabular(canvas, ctx_, kGridLbl[static_cast<std::size_t>(i)], x - ctx_.px(16.0f), gy + gh + ctx_.px(2.0f),
                    ctx_.px(14.0f), 7.8f, 0.42f, Weight::medium, visage::Font::kCenter, ctx_.px(32.0f));
        }

        // 48-Band Live High-End Spectrum Bars
        const float barW = gw / static_cast<float>(kTelemetrySpecBins);
        for (int i = 0; i < kTelemetrySpecBins; ++i) {
            const float frac = static_cast<float>(i) / static_cast<float>(kTelemetrySpecBins - 1);
            const float mag = std::clamp(v.spectrum[static_cast<std::size_t>(i)] * 1.15f, 0.0f, 1.0f);
            const float bh = mag * gh * 0.92f;
            if (bh < 1.0f)
                continue;
            const unsigned col = hba::kit::oklchArgb(lerp(kHue, kTitaniumHue, frac), 0.56f + 0.24f * mag, 0.135f);
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.28f + 0.36f * mag));
            canvas.roundedRectangle(gx + static_cast<float>(i) * barW + ctx_.px(0.8f), gy + gh - bh,
                                    std::max(1.0f, barW - ctx_.px(1.6f)), bh, ctx_.px(1.2f));
        }

        // Analytical Curve 1: 6-Osc Metallic Matrix Bandpass (Specular Brass)
        {
            visage::Path bpPath;
            constexpr int kPts = 88;
            for (int i = 0; i <= kPts; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kPts);
                const float hz = unitToFreq(u);
                const float db = static_cast<float>(ctx_.model.probeMetalBpDb(played, hz));
                const float x = gx + u * gw;
                const float y = dbToY(db, gy, gh);
                if (i == 0)
                    bpPath.moveTo(x, y);
                else
                    bpPath.lineTo(x, y);
            }
            canvas.setColor(hba::ui::colour::withAlpha(brassLight(), 0.72f));
            canvas.stroke(bpPath, 0.0f, 0.0f, w, h, ctx_.px(1.5f), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        }

        // Analytical Curve 2: Master HPF + 2.2 kHz Studio Tilt (Molten Burnished Bronze)
        {
            visage::Path tonePath;
            constexpr int kPts = 88;
            for (int i = 0; i <= kPts; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kPts);
                const float hz = unitToFreq(u);
                const float db = static_cast<float>(ctx_.model.probeMasterToneDb(played, hz));
                const float x = gx + u * gw;
                const float y = dbToY(db, gy, gh);
                if (i == 0)
                    tonePath.moveTo(x, y);
                else
                    tonePath.lineTo(x, y);
            }
            canvas.setColor(bronzeLight());
            canvas.stroke(tonePath, 0.0f, 0.0f, w, h, ctx_.px(2.1f), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        }

        // Draggable Orbs: M (Metal BP Freq x Q) & H (HP Cutoff x Res)
        const auto mPt = orbPoint(0, played);
        const auto hPt = orbPoint(1, played);
        auto drawOrb = [&](visage::Point pt, const char* tag, unsigned col, bool active) {
            const float rad = ctx_.px(active ? 8.5f : kOrbR);
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.25f));
            canvas.circle(pt.x - rad - ctx_.px(3.0f), pt.y - rad - ctx_.px(3.0f), 2.0f * (rad + ctx_.px(3.0f)));
            canvas.setColor(col);
            canvas.circle(pt.x - rad, pt.y - rad, 2.0f * rad);
            caps(canvas, ctx_, tag, pt.x - rad, pt.y - rad, 2.0f * rad, 1.0f, 7.6f, visage::Font::kCenter, 2.0f * rad,
                 t.bg);
        };
        drawOrb(mPt, "M", brassLight(), dragOrb_ == 0);
        drawOrb(hPt, "H", bronzeLight(), dragOrb_ == 1);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int p = inRect(e.position.x, e.position.y, bankRect_)
                          ? 1
                          : (inRect(e.position.x, e.position.y, logicRect_) ? 2 : 0);
        if (p != hoverPill_) {
            hoverPill_ = p;
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hoverPill_ != 0) {
            hoverPill_ = 0;
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (dragOrb_ >= 0 || depthDrag_.active() || (!e.isLeftButton() && !e.shouldTriggerPopup()))
            return;
        if (inRect(e.position.x, e.position.y, bankRect_)) {
            if (e.shouldTriggerPopup())
                return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::metalBank), e.position);
            return cycleBank();
        }
        if (inRect(e.position.x, e.position.y, logicRect_)) {
            if (e.shouldTriggerPopup())
                return hba::kit::showControlMenu(ctx_, *this, static_cast<int>(ParamId::metalLogic), e.position);
            return cycleLogic();
        }

        const Params played = ctx_.model.playedParams();
        const auto mPt = orbPoint(0, played);
        const auto hPt = orbPoint(1, played);
        const float dM = std::hypot(e.position.x - mPt.x, e.position.y - mPt.y);
        const float dH = std::hypot(e.position.x - hPt.x, e.position.y - hPt.y);
        const int picked = (dM <= dH) ? 0 : 1;
        // In the plot, or on the part of an orb drawn past its edge.
        if (!plot().contains(e.position) && std::min(dM, dH) > ctx_.px(kOrbR))
            return;

        if (e.shouldTriggerPopup())
            return hba::kit::showAxesMenu(
                ctx_, *this, static_cast<int>(picked == 0 ? ParamId::metalBpFreq : ParamId::hpCutoff),
                static_cast<int>(picked == 0 ? ParamId::metalBpQ : ParamId::hpRes), e.position);
        if (e.isAltDown()) {
            if (depthDrag_.begin(ctx_, picked == 0 ? ParamId::metalBpFreq : ParamId::hpCutoff, e.position.y)) {
                redraw();
                return;
            }
        }
        dragOrb_ = picked;
        if (dragOrb_ == 0) {
            ctx_.model.beginPair(ParamId::metalBpFreq, ParamId::metalBpQ);
        } else {
            ctx_.model.beginPair(ParamId::hpCutoff, ParamId::hpRes);
        }
        applyOrb(e.position.x, e.position.y);
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (depthDrag_.active()) {
            depthDrag_.drag(ctx_, e.position.y, e.isShiftDown());
            redraw();
            return;
        }
        if (dragOrb_ >= 0) {
            applyOrb(e.position.x, e.position.y);
            redraw();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (depthDrag_.active()) {
            depthDrag_.end(ctx_, e.isCancelled());
            redraw();
            return;
        }
        if (dragOrb_ == 0) {
            ctx_.model.endPair(ParamId::metalBpFreq, ParamId::metalBpQ);
        } else if (dragOrb_ == 1) {
            ctx_.model.endPair(ParamId::hpCutoff, ParamId::hpRes);
        }
        dragOrb_ = -1;
        redraw();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (hba::kit::WheelSteps::notches(e) == 0.0f)
            return false;
        if (wheelSteps_.step(e) != 0)
            cycleBank();
        return true;
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };
    static bool inRect(float px, float py, const Rect& r) {
        return px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h;
    }

    void cycleBank() {
        const int next = (choiceOf(ctx_, ParamId::metalBank) + 1) % 5;
        ctx_.model.begin(ParamId::metalBank);
        ctx_.model.set(ParamId::metalBank, static_cast<float>(next));
        ctx_.model.end(ParamId::metalBank);
        redraw();
    }

    void cycleLogic() {
        const int next = (choiceOf(ctx_, ParamId::metalLogic) + 1) % 5;
        ctx_.model.begin(ParamId::metalLogic);
        ctx_.model.set(ParamId::metalLogic, static_cast<float>(next));
        ctx_.model.end(ParamId::metalLogic);
        redraw();
    }

    static constexpr float kOrbR = 7.0f;
    static constexpr float kOrbInset = 0.06f, kOrbTravel = 0.85f; // of the plot's height
    static constexpr const ParamSpec& kQ = spec(ParamId::metalBpQ);

    visage::Bounds plot() const {
        return {ctx_.px(14.0f), ctx_.px(34.0f), std::max(1.0f, width() - ctx_.px(28.0f)),
                std::max(1.0f, height() - ctx_.px(54.0f))};
    }

    visage::Point orbPoint(int idx, const Params& p) const {
        const visage::Bounds graph = plot();
        const float gx = graph.x(), gy = graph.y(), gw = graph.width(), gh = graph.height();
        if (idx == 0) {
            const float x = gx + freqToUnit(p[ParamId::metalBpFreq]) * gw;
            const float qNorm = std::clamp((p[ParamId::metalBpQ] - kQ.min) / (kQ.max - kQ.min), 0.0f, 1.0f);
            return {x, gy + (1.0f - qNorm) * gh * kOrbTravel + gh * kOrbInset};
        }
        const float x = gx + freqToUnit(p[ParamId::hpCutoff]) * gw; // under 200 Hz, at the left edge
        const float rNorm = std::clamp(p[ParamId::hpRes] / 0.85f, 0.0f, 1.0f);
        return {x, gy + (1.0f - rNorm) * gh * kOrbTravel + gh * kOrbInset};
    }

    void applyOrb(float mx, float my) {
        const visage::Bounds graph = plot();
        const float u = std::clamp((mx - graph.x()) / graph.width(), 0.0f, 1.0f);
        const float v = std::clamp(1.0f - ((my - graph.y()) / graph.height() - kOrbInset) / kOrbTravel, 0.0f, 1.0f);
        if (dragOrb_ == 0) {
            const float hz = std::clamp(unitToFreq(u), 600.0f, 18000.0f);
            ctx_.model.set(ParamId::metalBpFreq, ctx_.model.throughRoutes(ParamId::metalBpFreq, hz));
            ctx_.model.set(ParamId::metalBpQ, ctx_.model.throughRoutes(ParamId::metalBpQ, lerp(kQ.min, kQ.max, v)));
        } else if (dragOrb_ == 1) {
            // The left edge stands for every cutoff under the picture's 200 Hz: a drag along it keeps the one set.
            if (u > 0.0f || ctx_.model.restParams()[ParamId::hpCutoff] > unitToFreq(0.0f))
                ctx_.model.set(ParamId::hpCutoff, ctx_.model.throughRoutes(ParamId::hpCutoff, unitToFreq(u)));
            ctx_.model.set(ParamId::hpRes, ctx_.model.throughRoutes(ParamId::hpRes, v * 0.85f));
        }
    }

    Context& ctx_;
    Rect bankRect_{};
    Rect logicRect_{};
    std::unique_ptr<hba::kit::Hotspot> logicSpot_;
    std::unique_ptr<hba::kit::Hotspot> bankSpot_;
    int hoverPill_ = 0;
    int dragOrb_ = -1;
    float drawnKey_ = -1.0f;
    StageDepthDrag depthDrag_{};
};

// ============================================================================
// 4. LIVE INTERACTIVE 4-LANE POLYMETRIC MICRO-GROOVE TOP-LOOP RIBBON
// ============================================================================
class StageGrooveRibbon final : public visage::Frame, public Live {
  public:
    explicit StageGrooveRibbon(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        lockSpot_ = std::make_unique<hba::kit::Hotspot>(
            ctx_,
            [this]() {
                return std::string("Hold sequence on preset change, ") + (ctx_.model.grooveLocked() ? "on" : "off");
            },
            [this]() {
                ctx_.model.setGrooveLocked(!ctx_.model.grooveLocked());
                redraw();
            });
        addChild(lockSpot_.get());
        editSpot_ = std::make_unique<hba::kit::Hotspot>(
            ctx_, []() { return std::string("Open Micro-Groove full sequencer editor"); },
            [this]() { ctx_.setFocus(Focus::groove); });
        addChild(editSpot_.get());
    }

    ~StageGrooveRibbon() override {
        auto& list = ctx_.live;
        list.erase(std::remove(list.begin(), list.end(), this), list.end());
    }

    void tick() override {
        const auto& v = ctx_.model.visuals();
        Key k;
        k.add(static_cast<float>(ctx_.model.grooveRevision()));
        k.add(static_cast<float>(ctx_.groovePage));
        k.add(ctx_.model.get(ParamId::grooveMode));
        k.add(ctx_.model.grooveLocked() ? 1.0f : 0.0f);
        k.add(ctx_.model.get(ParamId::grooveHatLen));
        k.add(ctx_.model.get(ParamId::grooveShkLen));
        k.add(ctx_.model.get(ParamId::grooveCymLen));
        k.add(ctx_.model.get(ParamId::grooveMetLen));
        for (int l = 0; l < kGrooveLanes; ++l)
            k.add(static_cast<float>(v.stepPos[static_cast<std::size_t>(l)]));
        const float key = k.asFloat();
        if (key != drawnKey_) {
            drawnKey_ = key;
            redraw();
        }
    }

    void resized() override {
        const float y = ctx_.px(7.0f);
        const float h = ctx_.px(18.0f);
        editRect_ = {width() - ctx_.px(50.0f), y, ctx_.px(40.0f), h};
        pageRect_ = {editRect_.x - ctx_.px(54.0f), y, ctx_.px(50.0f), h};
        lockRect_ = {pageRect_.x - ctx_.px(52.0f), y, ctx_.px(48.0f), h};
        modeRect_ = {lockRect_.x - ctx_.px(82.0f), y, ctx_.px(78.0f), h};
        lockSpot_->setBounds(lockRect_.x, lockRect_.y, lockRect_.w, lockRect_.h);
        editSpot_->setBounds(editRect_.x, editRect_.y, editRect_.w, editRect_.h);
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const auto pat = ctx_.model.groove();
        const float w = width();
        const float h = height();
        const float r = ctx_.px(8.0f);

        canvas.setColor(kCardBg);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, ctx_.px(1.0f));

        caps(canvas, ctx_, "MICRO-GROOVE  ·  4-LANE POLYMETRY", ctx_.px(12.0f), ctx_.px(8.0f), ctx_.px(16.0f), 0.72f,
             8.6f, visage::Font::kLeft, std::max(ctx_.px(120.0f), modeRect_.x - ctx_.px(18.0f)));

        const int gMode = choiceOf(ctx_, ParamId::grooveMode);
        const bool locked = ctx_.model.grooveLocked();
        auto drawPill = [&](const Rect& rc, const std::string& label, bool lit, unsigned col) {
            canvas.setColor(lit ? hba::ui::colour::withAlpha(col, 0.22f) : t.inkA(0.06f));
            canvas.roundedRectangle(rc.x, rc.y, rc.w, rc.h, ctx_.px(4.0f));
            canvas.setColor(lit ? hba::ui::colour::withAlpha(col, 0.72f) : t.inkA(0.15f));
            canvas.roundedRectangleBorder(rc.x, rc.y, rc.w, rc.h, ctx_.px(4.0f), ctx_.px(1.0f));
            caps(canvas, ctx_, label, rc.x, rc.y, rc.h, lit ? 1.0f : 0.76f, 7.6f, visage::Font::kCenter, rc.w,
                 lit ? col : hba::kit::kInk);
        };
        drawPill(modeRect_, gMode == 0 ? "OFF" : (gMode == 1 ? "TOP-LOOP" : "LATCH"), gMode > 0, brassLight());
        drawPill(lockRect_, "LOCK", locked, bronzeLight());
        drawPill(pageRect_, ctx_.groovePage == 0 ? "1–16" : "17–32", ctx_.groovePage == 1, titaniumLight());
        drawPill(editRect_, "EDIT", ctx_.focus == Focus::groove, bronzeLight());

        const std::array<int, kGrooveLanes> lens{
            std::clamp(static_cast<int>(std::lround(ctx_.model.get(ParamId::grooveHatLen))), 1, kGrooveSteps),
            std::clamp(static_cast<int>(std::lround(ctx_.model.get(ParamId::grooveShkLen))), 1, kGrooveSteps),
            std::clamp(static_cast<int>(std::lround(ctx_.model.get(ParamId::grooveCymLen))), 1, kGrooveSteps),
            std::clamp(static_cast<int>(std::lround(ctx_.model.get(ParamId::grooveMetLen))), 1, kGrooveSteps),
        };
        const float gridX = ctx_.px(46.0f);
        const float gridY = ctx_.px(31.0f);
        const float gridW = w - gridX - ctx_.px(10.0f);
        const float gridH = h - gridY - ctx_.px(8.0f);
        const float rowH = gridH / static_cast<float>(kGrooveLanes);
        const float cellW = gridW / 16.0f;
        const int baseStep = ctx_.groovePage * 16;

        for (int l = 0; l < kGrooveLanes; ++l) {
            const auto ul = static_cast<std::size_t>(l);
            const float ry = gridY + static_cast<float>(l) * rowH;
            const unsigned col = laneColor(l);

            caps(canvas, ctx_, kGrooveLaneNames[ul], ctx_.px(12.0f), ry, rowH, 0.90f, 8.0f, visage::Font::kLeft,
                 ctx_.px(32.0f), col);

            for (int s = 0; s < 16; ++s) {
                const int stepIdx = baseStep + s;
                const bool inLoop = (stepIdx < lens[ul]);
                const bool isPlayhead = (v.stepPos[ul] == stepIdx);
                const auto& st = pat.lanes[ul][static_cast<std::size_t>(stepIdx)];

                const float cx = gridX + static_cast<float>(s) * cellW + ctx_.px(1.5f);
                const float cy = ry + ctx_.px(2.0f);
                const float cw = cellW - ctx_.px(3.0f);
                const float ch = rowH - ctx_.px(4.0f);

                const bool downbeat = (s % 4 == 0);
                canvas.setColor(t.inkA(inLoop ? (downbeat ? 0.085f : 0.045f) : 0.02f));
                canvas.roundedRectangle(cx, cy, cw, ch, ctx_.px(3.0f));

                if (st.active && inLoop) {
                    const float vel01 = std::clamp(static_cast<float>(st.vel) / 127.0f, 0.15f, 1.0f);
                    const float fillH = std::max(ctx_.px(4.0f), ch * vel01);
                    const bool isOpen = (l == 0 && st.open >= 42);
                    const unsigned fillCol = isOpen ? brassLight() : col;
                    canvas.setColor(hba::ui::colour::withAlpha(fillCol, isPlayhead ? 0.96f : (0.42f + 0.42f * vel01)));
                    canvas.roundedRectangle(cx + ctx_.px(1.0f), cy + ch - fillH, cw - ctx_.px(2.0f), fillH,
                                            ctx_.px(2.2f));
                    if (isOpen) {
                        canvas.setColor(brassLight());
                        canvas.roundedRectangle(cx + ctx_.px(2.0f), cy + ctx_.px(1.0f), cw - ctx_.px(4.0f),
                                                ctx_.px(2.2f), ctx_.px(1.0f));
                    }
                    if (st.ratchet > 1) {
                        char rb[4];
                        std::snprintf(rb, sizeof rb, "%u", static_cast<unsigned>(st.ratchet));
                        tabular(canvas, ctx_, rb, cx, cy, ch, 7.4f, 1.0f, Weight::semibold, visage::Font::kCenter, cw,
                                t.bg);
                    }
                }
                if (isPlayhead) {
                    canvas.setColor(t.inkA(0.90f));
                    canvas.roundedRectangleBorder(cx, cy, cw, ch, ctx_.px(3.0f), ctx_.px(1.3f));
                }
            }
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (inRect(e.position.x, e.position.y, editRect_)) {
            ctx_.setFocus(Focus::groove);
            return;
        }
        if (inRect(e.position.x, e.position.y, pageRect_)) {
            ctx_.groovePage = 1 - ctx_.groovePage;
            redraw();
            return;
        }
        if (inRect(e.position.x, e.position.y, lockRect_)) {
            ctx_.model.setGrooveLocked(!ctx_.model.grooveLocked());
            redraw();
            return;
        }
        if (inRect(e.position.x, e.position.y, modeRect_)) {
            const int next = (choiceOf(ctx_, ParamId::grooveMode) + 1) % 3;
            ctx_.model.begin(ParamId::grooveMode);
            ctx_.model.set(ParamId::grooveMode, static_cast<float>(next));
            ctx_.model.end(ParamId::grooveMode);
            redraw();
            return;
        }

        int lane = -1, step = -1;
        if (!cellAt(e.position.x, e.position.y, lane, step))
            return;

        auto pat = ctx_.model.groove();
        auto& st = pat.lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(step)];
        if (e.isRightButton()) {
            ctx_.model.beginGrooveEdit();
            if (!st.active) {
                st.active = true;
                st.open = (lane == 0) ? 78 : 25;
                st.ratchet = 1;
            } else if (lane == 0 && st.open < 42 && st.ratchet == 1) {
                st.open = 82;
            } else if (st.ratchet < 4) {
                st.open = 18;
                st.ratchet = static_cast<std::uint8_t>(st.ratchet + 1);
            } else {
                st.open = 15;
                st.ratchet = 1;
            }
            ctx_.model.setGroove(pat);
            ctx_.model.endGrooveEdit();
            redraw();
            return;
        }
        if (!e.isLeftButton())
            return;

        dragLane_ = lane;
        dragStep_ = step;
        dragStartY_ = e.position.y;
        dragMoved_ = false;
        dragStartVel_ = st.vel;
        dragStartOpen_ = st.open;
        ctx_.model.beginGrooveEdit();
        st.active = !st.active;
        ctx_.model.setGroove(pat);
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragLane_ < 0 || dragStep_ < 0)
            return;
        const float dy = dragStartY_ - e.position.y;
        if (!dragMoved_ && std::abs(dy) < ctx_.px(4.0f))
            return;
        dragMoved_ = true;
        auto pat = ctx_.model.groove();
        auto& st = pat.lanes[static_cast<std::size_t>(dragLane_)][static_cast<std::size_t>(dragStep_)];
        st.active = true;
        const float delta = dy / std::max(1.0f, ctx_.px(0.8f));
        if (e.isShiftDown()) {
            st.open = static_cast<std::uint8_t>(
                std::clamp(static_cast<int>(dragStartOpen_) + static_cast<int>(delta), 0, 100));
        } else {
            st.vel = static_cast<std::uint8_t>(
                std::clamp(static_cast<int>(dragStartVel_) + static_cast<int>(delta), 20, 127));
        }
        ctx_.model.setGroove(pat);
        redraw();
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (dragLane_ >= 0) {
            ctx_.model.endGrooveEdit();
            dragLane_ = -1;
            dragStep_ = -1;
            redraw();
        }
    }

  private:
    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };
    static bool inRect(float px, float py, const Rect& r) {
        return px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h;
    }

    bool cellAt(float mx, float my, int& laneOut, int& stepOut) const {
        const float gridX = ctx_.px(46.0f);
        const float gridY = ctx_.px(31.0f);
        const float gridW = width() - gridX - ctx_.px(10.0f);
        const float gridH = height() - gridY - ctx_.px(8.0f);
        if (mx < gridX || mx >= gridX + gridW || my < gridY || my >= gridY + gridH)
            return false;
        const int col = std::clamp(static_cast<int>((mx - gridX) / (gridW / 16.0f)), 0, 15);
        const int row = std::clamp(static_cast<int>((my - gridY) / (gridH / static_cast<float>(kGrooveLanes))), 0,
                                   kGrooveLanes - 1);
        laneOut = row;
        stepOut = ctx_.groovePage * 16 + col;
        return true;
    }

    Context& ctx_;
    Rect modeRect_{};
    Rect lockRect_{};
    Rect pageRect_{};
    Rect editRect_{};
    std::unique_ptr<hba::kit::Hotspot> lockSpot_;
    std::unique_ptr<hba::kit::Hotspot> editSpot_;
    float drawnKey_ = -1.0f;
    int dragLane_ = -1;
    int dragStep_ = -1;
    float dragStartY_ = 0.0f;
    bool dragMoved_ = false;
    std::uint8_t dragStartVel_ = 100;
    std::uint8_t dragStartOpen_ = 15;
};

// ============================================================================
// 5. STATION TABS STRIP (6 KNOB-TWISTER & AUTOMATION STATIONS)
// ============================================================================
class StationStrip final : public visage::Frame, public Live {
  public:
    explicit StationStrip(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr const char* kNames[kStationCount] = {"Matrix", "Cymbal",    "Shaker",
                                                              "Groove", "Tone · FX", "Voicing"};
        for (int i = 0; i < kStationCount; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() {
                    return std::string(kNames[i]) + " station, " + summaryFor(i) +
                           (static_cast<int>(ctx_.focus) == i ? ", selected" : "");
                },
                [this, i]() {
                    ctx_.openStation(static_cast<Focus>(i));
                    redraw();
                });
            addChild(spot.get());
            tabRow_.push_back(spot.get());
            tabSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
        for (auto* s : tabRow_)
            s->setRow(&tabRow_);
    }

    ~StationStrip() override {
        auto& list = ctx_.live;
        list.erase(std::remove(list.begin(), list.end(), this), list.end());
    }

    void tick() override {
        Key k;
        k.add(static_cast<float>(ctx_.focus));
        k.add(ctx_.model.get(ParamId::metalLogic));
        k.add(ctx_.model.get(ParamId::plateAlloy));
        k.add(ctx_.model.get(ParamId::shakerModel));
        k.add(ctx_.model.get(ParamId::grooveMode));
        k.add(ctx_.model.get(ParamId::drive));
        k.add(ctx_.model.get(ParamId::midiMap));
        k.add(static_cast<float>(hovered_));
        const float key = k.asFloat();
        if (key != drawnKey_) {
            drawnKey_ = key;
            for (auto* s : tabRow_)
                s->sync();
            redraw();
        }
    }

    void resized() override {
        layoutTabs();
        for (int i = 0; i < kStationCount; ++i) {
            const auto& tab = tabs_[static_cast<std::size_t>(i)];
            tabSpots_[static_cast<std::size_t>(i)]->setBounds(tab.x, 0.0f, tab.w, height());
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        layoutTabs();
        const float h = height();
        for (int i = 0; i < kStationCount; ++i) {
            const auto& tab = tabs_[static_cast<std::size_t>(i)];
            const bool active = (static_cast<int>(ctx_.focus) == i);
            const bool hov = (hovered_ == i);
            canvas.setColor(active ? hba::ui::colour::withAlpha(bronzeLight(), 0.16f) : t.inkA(hov ? 0.07f : 0.035f));
            canvas.roundedRectangle(tab.x, 0.0f, tab.w, h, ctx_.px(6.0f));
            canvas.setColor(active ? hba::ui::colour::withAlpha(bronzeLight(), 0.65f) : t.inkA(hov ? 0.20f : 0.09f));
            canvas.roundedRectangleBorder(tab.x, 0.0f, tab.w, h, ctx_.px(6.0f), ctx_.px(1.0f));

            caps(canvas, ctx_, tab.title, tab.x, ctx_.px(4.0f), ctx_.px(14.0f), active ? 1.0f : (hov ? 0.90f : 0.72f),
                 8.4f, visage::Font::kCenter, tab.w, active ? bronzeLight() : hba::kit::kInk);
            text(canvas, ctx_, summaryFor(i), tab.x, ctx_.px(18.0f), tab.w, ctx_.px(14.0f), 8.2f,
                 active ? 0.80f : 0.44f, Weight::regular, visage::Font::kCenter);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int idx = tabAt(e.position.x);
        if (idx != hovered_) {
            hovered_ = idx;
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
        static constexpr const char* kTitles[kStationCount] = {"MATRIX", "CYMBAL",    "SHAKER",
                                                               "GROOVE", "TONE · FX", "VOICING"};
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
            return std::string(choices::metalLogic[static_cast<std::size_t>(choiceOf(ctx_, ParamId::metalLogic))]);
        if (i == 1)
            return std::string(choices::plateAlloy[static_cast<std::size_t>(choiceOf(ctx_, ParamId::plateAlloy))]);
        if (i == 2)
            return std::string(choices::shakerModel[static_cast<std::size_t>(choiceOf(ctx_, ParamId::shakerModel))]);
        if (i == 3)
            return std::string(choices::grooveMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::grooveMode))]);
        if (i == 4)
            return ctx_.model.format(ParamId::drive, ctx_.model.get(ParamId::drive));
        return std::string(choices::midiMap[static_cast<std::size_t>(choiceOf(ctx_, ParamId::midiMap))]);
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
        : Panel(ctx), disc_(add<CymbalDiscStage>(ctx)), clutchShaker_(add<ClutchShakerCard>(ctx)),
          spectrum_(add<MetalSpectrumCard>(ctx)), groove_(add<StageGrooveRibbon>(ctx)), strip_(add<StationStrip>(ctx)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::clutch), static_cast<int>(ModSource::plateEnv),
                                    static_cast<int>(ModSource::shaker), static_cast<int>(ModSource::hitEnv),
                                    static_cast<int>(ModSource::vel), static_cast<int>(ModSource::key),
                                    static_cast<int>(ModSource::wheel), static_cast<int>(ModSource::pressure),
                                    static_cast<int>(ModSource::voiceRnd), hba::kit::kNoSource})) {}

    void resized() override {
        disc_.setBounds(px(24.0f), px(12.0f), px(616.0f), px(342.0f));
        clutchShaker_.setBounds(px(654.0f), px(12.0f), px(186.0f), px(202.0f));
        spectrum_.setBounds(px(850.0f), px(12.0f), px(406.0f), px(202.0f));
        groove_.setBounds(px(654.0f), px(224.0f), px(602.0f), px(130.0f));
        strip_.setBounds(px(24.0f), px(364.0f), px(574.0f), px(38.0f));
        const float sw = std::min(px(646.0f), sources_.contentWidth());
        sources_.setBounds(px(1256.0f) - sw, px(371.0f), sw, px(26.0f));
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    CymbalDiscStage& disc_;
    ClutchShakerCard& clutchShaker_;
    MetalSpectrumCard& spectrum_;
    StageGrooveRibbon& groove_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace ss::ui
