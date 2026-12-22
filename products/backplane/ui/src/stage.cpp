// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Backplane's stage: the hero chamber (live tri-lane analyzer with the performance XY puck, over the 3-lane
// bus matrix), the top strip, and the bottom dock of station plates.
#include "panels.h"

#include "bn/dsp_law.h"

#include <hba/core/hash.h>
#include <hba/kit/controls.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/pads.h>
#include <hba/kit/play.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace bn::ui {

namespace {

using hba::kit::Hotspot;

constexpr float kPadX = 24.0f;
constexpr float kTopY = 12.0f;
constexpr float kHeroTop = 52.0f;
constexpr float kHeroH = 294.0f;
constexpr float kDockTop = 356.0f;
constexpr float kDockH = 44.0f;

int choiceInt(const Model& m, ParamId id) { return static_cast<int>(std::lround(m.get(id))); }

float logHzToNorm(float hz, double sr) {
    const double minL = std::log2(law::kSpectrumLowHz);
    const double maxL = std::log2(law::spectrumHighHz(sr));
    return static_cast<float>(
        std::clamp((std::log2(std::max(20.0, static_cast<double>(hz))) - minL) / (maxL - minL), 0.0, 1.0));
}

// Distinct cohesive colors for the 3 structural lanes inside the optical chamber:
// Lane A (Sines/Low/Sub): Blueprint Cobalt accent (238°)
// Lane B (Transients/Mid): Crisp warm studio ink
// Lane C (Noise/High/Side): Luminous cool cyan-slate (198°)
unsigned laneAccent(const Context& ctx, int lane, float alpha) {
    if (lane == 0)
        return ctx.theme.accentA(alpha);
    if (lane == 1)
        return ctx.theme.inkA(alpha);
    const unsigned base = hba::kit::oklchArgb(198.0f, 0.72f, 0.11f);
    const auto a = static_cast<unsigned>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    return (a << 24u) | (base & 0x00ffffffu);
}

Focus laneFocus(int lane) { return static_cast<Focus>(static_cast<int>(Focus::laneA) + lane); }

std::string laneName(int lane) { return std::string("Lane ") + static_cast<char>('A' + lane); }

std::string laneModules(const Context& ctx, int lane) {
    const auto module = [&](int slot) {
        const auto kind = static_cast<std::size_t>(std::clamp(choiceInt(ctx.model, laneModParam(lane, slot)), 0, 11));
        return std::string(kModuleChoices[kind]);
    };
    return module(0) + ", " + module(1);
}

// Its three places, the row (its lane's page), M and S, step with the arrow keys.
class LaneBusRow final : public Panel {
  public:
    LaneBusRow(Context& ctx, int lane) : Panel(ctx), lane_(lane) {
        const auto spot = [&](auto name, auto press) {
            spots_.push_back(&add<Hotspot>(ctx, std::move(name), std::move(press)));
            spots_.back()->setRow(&spots_);
        };
        spot(
            [this] {
                const auto mode =
                    static_cast<SplitMode>(std::clamp(choiceInt(context_.model, ParamId::splitMode), 0, 3));
                return laneName(lane_) + " row" + (context_.focus == laneFocus(lane_) ? ", open" : "") + ", " +
                       std::string(laneRoleName(mode, lane_)) + ", " + laneModules(context_, lane_) + ", " +
                       valueOf(laneGainParam(lane_)) + ", width " + valueOf(laneWidthParam(lane_));
            },
            [this] { open(); });
        spot([this] { return "Mute " + laneName(lane_) + (isOn(laneMuteParam(lane_)) ? ", on" : ", off"); },
             [this] { toggle(laneMuteParam(lane_)); });
        spot([this] { return "Solo " + laneName(lane_) + (isOn(laneSoloParam(lane_)) ? ", on" : ", off"); },
             [this] { toggle(laneSoloParam(lane_)); });
    }

    void resized() override {
        const auto b = buttons();
        spots_[0]->setBounds(0.0f, 0.0f, std::max(0.0f, b.muteX - context_.px(5.0f)), height());
        spots_[1]->setBounds(b.muteX, b.y, b.w, b.h);
        spots_[2]->setBounds(b.soloX, b.y, b.w, b.h);
    }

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
        const float x = e.position.x;
        const auto b = buttons();
        if (x >= b.muteX && x <= b.muteX + b.w)
            toggle(laneMuteParam(lane_));
        else if (x >= b.soloX && x <= b.soloX + b.w)
            toggle(laneSoloParam(lane_));
        else
            open();
    }

    void tick() override {
        const auto& v = context_.model.visuals();
        const bool sel = context_.focus == laneFocus(lane_);
        const bool anySolo = context_.model.get(ParamId::laneASolo) >= 0.5f ||
                             context_.model.get(ParamId::laneBSolo) >= 0.5f ||
                             context_.model.get(ParamId::laneCSolo) >= 0.5f;
        auto q = [](float x) { return static_cast<int>(std::lround(x * 1000.0f)); };
        hba::core::Fnv1a h;
        h(sel)(choiceInt(context_.model, ParamId::splitMode))(choiceInt(context_.model, laneModParam(lane_, 0)))(
            choiceInt(context_.model, laneModParam(lane_, 1)))(q(context_.model.effective(laneAmtParam(lane_, 0))))(
            q(context_.model.effective(laneAmtParam(lane_, 1))))(q(context_.model.get(laneGainParam(lane_))))(
            q(context_.model.get(laneWidthParam(lane_))))(context_.model.get(laneMuteParam(lane_)) >= 0.5f)(
            context_.model.get(laneSoloParam(lane_)) >= 0.5f)(anySolo)(v.sounding);
        if (v.sounding)
            h(q(v.laneLevel[static_cast<std::size_t>(lane_)]));
        const std::uint64_t key = h.value();
        if (!hasKey_ || key != lastKey_) {
            hasKey_ = true;
            lastKey_ = key;
            for (auto* spot : spots_)
                spot->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const float w = width();
        const float h = height();
        const float r = context_.px(4.0f);
        const bool sel = context_.focus == laneFocus(lane_);
        const bool muted = context_.model.get(laneMuteParam(lane_)) >= 0.5f;
        const bool soloed = context_.model.get(laneSoloParam(lane_)) >= 0.5f;
        const bool anySolo = context_.model.get(ParamId::laneASolo) >= 0.5f ||
                             context_.model.get(ParamId::laneBSolo) >= 0.5f ||
                             context_.model.get(ParamId::laneCSolo) >= 0.5f;
        const bool dimmed = muted || (anySolo && !soloed);
        const float dimMul = dimmed ? 0.38f : 1.0f;

        canvas.setColor(sel ? t.inkA(0.065f) : (hovered_ ? t.inkA(0.042f) : t.inkA(0.024f)));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(sel ? laneAccent(context_, lane_, 0.65f) : t.inkA(hovered_ ? 0.16f : 0.08f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, std::max(1.0f, context_.px(1.0f)));

        canvas.setColor(laneAccent(context_, lane_, (sel ? 0.95f : 0.62f) * dimMul));
        canvas.roundedRectangle(context_.px(5.0f), context_.px(5.0f), context_.px(3.0f), h - context_.px(10.0f),
                                context_.px(1.5f));

        // Lane label ("A · SINES", "B · TRANSIENTS", "C · NOISE")
        const auto splitMode = static_cast<SplitMode>(std::clamp(choiceInt(context_.model, ParamId::splitMode), 0, 3));
        const char letter = static_cast<char>('A' + lane_);
        std::string role = std::string(1, letter) + " \xc2\xb7 " + std::string(laneRoleName(splitMode, lane_));
        caps(canvas, context_, role, context_.px(16.0f), (h - context_.px(11.0f)) * 0.5f, context_.px(11.0f),
             (sel ? 0.95f : 0.72f) * dimMul, 9.5f);

        const float meterX = context_.px(138.0f);
        const float meterW = context_.px(64.0f);
        const float meterH = context_.px(5.0f);
        const float meterY = (h - meterH) * 0.5f;
        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangle(meterX, meterY, meterW, meterH, meterH * 0.5f);
        const float lvl =
            v.sounding ? std::clamp(v.laneLevel[static_cast<std::size_t>(lane_)] * 1.35f, 0.0f, 1.0f) : 0.0f;
        if (lvl > 0.01f && !dimmed) {
            canvas.setColor(laneAccent(context_, lane_, 0.88f));
            canvas.roundedRectangle(meterX, meterY, meterW * lvl, meterH, meterH * 0.5f);
        }

        const float slot1X = context_.px(222.0f);
        const float slotW = context_.px(310.0f);
        const float slotGap = context_.px(36.0f);
        const float slot2X = slot1X + slotW + slotGap;
        const float cardY = context_.px(4.0f);
        const float cardH = h - context_.px(8.0f);

        const float wireY = h * 0.5f;
        hline(canvas, meterX + meterW + context_.px(4.0f), wireY, slot1X - (meterX + meterW) - context_.px(8.0f),
              context_.px(1.0f), laneAccent(context_, lane_, 0.35f * dimMul));
        hline(canvas, slot1X + slotW + context_.px(4.0f), wireY, slotGap - context_.px(8.0f), context_.px(1.0f),
              laneAccent(context_, lane_, 0.45f * dimMul));

        for (int s = 0; s < kSlotsPerLane; ++s) {
            const float cx = (s == 0) ? slot1X : slot2X;
            const int modIdx = std::clamp(choiceInt(context_.model, laneModParam(lane_, s)), 0,
                                          static_cast<int>(kModuleChoices.size()) - 1);
            const auto kind = static_cast<ModuleKind>(modIdx);
            const bool active = kind != ModuleKind::bypass;
            const float amt = context_.model.effective(laneAmtParam(lane_, s));
            const auto labels = moduleLabels(kind);

            canvas.setColor(active ? t.inkA(0.055f * dimMul) : t.inkA(0.018f));
            canvas.roundedRectangle(cx, cardY, slotW, cardH, context_.px(3.5f));
            canvas.setColor(active ? laneAccent(context_, lane_, 0.28f * dimMul) : t.inkA(0.06f));
            canvas.roundedRectangleBorder(cx + 0.5f, cardY + 0.5f, slotW - 1.0f, cardH - 1.0f, context_.px(3.5f), 1.0f);

            if (active && amt > 0.005f) {
                canvas.setColor(laneAccent(context_, lane_, 0.72f * dimMul));
                canvas.rectangle(cx + context_.px(2.0f), cardY + cardH - context_.px(2.0f),
                                 (slotW - context_.px(4.0f)) * std::clamp(amt, 0.0f, 1.0f), context_.px(2.0f));
            }

            std::string slotTag = s == 0 ? "1" : "2";
            caps(canvas, context_, slotTag, cx + context_.px(8.0f), cardY + (cardH - context_.px(10.0f)) * 0.5f,
                 context_.px(10.0f), active ? 0.45f * dimMul : 0.22f, 8.5f);

            std::string modName(kModuleChoices[static_cast<std::size_t>(modIdx)]);
            text(canvas, context_, modName, cx + context_.px(22.0f), cardY + (cardH - context_.px(14.0f)) * 0.5f,
                 context_.px(150.0f), context_.px(14.0f), 11.2f, active ? 0.92f * dimMul : 0.34f,
                 active ? Weight::medium : Weight::regular);

            if (active) {
                char info[48];
                std::snprintf(info, sizeof info, "%.*s %.0f%%", static_cast<int>(labels.amt.size()), labels.amt.data(),
                              amt * 100.0f);
                tabular(canvas, context_, info, cx + slotW - context_.px(118.0f),
                        cardY + (cardH - context_.px(13.0f)) * 0.5f, context_.px(13.0f), 10.2f, 0.62f * dimMul,
                        Weight::regular, visage::Font::kRight, context_.px(108.0f));
            }
        }

        const auto [muteX, soloX, btnY, btnW, btnH] = buttons();

        const std::string gainTxt = formatValue(spec(laneGainParam(lane_)), context_.model.get(laneGainParam(lane_)));
        const std::string widthTxt =
            "W " + formatValue(spec(laneWidthParam(lane_)), context_.model.get(laneWidthParam(lane_)));
        tabular(canvas, context_, gainTxt + "  \xc2\xb7  " + widthTxt, slot2X + slotW + context_.px(14.0f),
                (h - context_.px(13.0f)) * 0.5f, context_.px(13.0f), 10.2f, 0.68f * dimMul, Weight::regular,
                visage::Font::kRight, std::max(10.0f, muteX - (slot2X + slotW) - context_.px(24.0f)));

        canvas.setColor(muted ? 0xd0e05656u : t.inkA(0.06f));
        canvas.roundedRectangle(muteX, btnY, btnW, btnH, context_.px(3.0f));
        text(canvas, context_, "M", muteX, btnY + context_.px(3.0f), btnW, btnH - context_.px(4.0f), 9.5f,
             muted ? 0.98f : 0.55f, Weight::medium, visage::Font::kCenter);

        canvas.setColor(soloed ? laneAccent(context_, lane_, 0.90f) : t.inkA(0.06f));
        canvas.roundedRectangle(soloX, btnY, btnW, btnH, context_.px(3.0f));
        text(canvas, context_, "S", soloX, btnY + context_.px(3.0f), btnW, btnH - context_.px(4.0f), 9.5f,
             soloed ? 0.98f : 0.55f, Weight::medium, visage::Font::kCenter);
    }

  private:
    struct Buttons {
        float muteX, soloX, y, w, h;
    };
    Buttons buttons() const {
        const float w = context_.px(22.0f);
        const float h = context_.px(19.0f);
        const float soloX = width() - context_.px(10.0f) - w;
        return {soloX - context_.px(5.0f) - w, soloX, (height() - h) * 0.5f, w, h};
    }

    bool isOn(ParamId id) const { return context_.model.get(id) >= 0.5f; }
    std::string valueOf(ParamId id) const { return formatValue(spec(id), context_.model.get(id)); }

    void toggle(ParamId id) {
        context_.model.begin(id);
        context_.model.set(id, isOn(id) ? 0.0f : 1.0f);
        context_.model.end(id);
        redraw();
    }

    void open() {
        context_.setFocus(laneFocus(lane_));
        redraw();
    }

    int lane_;
    std::vector<Hotspot*> spots_;
    bool hovered_ = false;
    bool hasKey_ = false;
    std::uint64_t lastKey_ = 0;
};

class WorkbenchHero final : public Panel {
  public:
    explicit WorkbenchHero(Context& ctx)
        : Panel(ctx), pad_(
                          ctx, []() -> std::optional<int> { return static_cast<int>(ParamId::perfX); },
                          []() -> std::optional<int> { return static_cast<int>(ParamId::perfY); }) {
        addChild(&pad_);
        pad_.setCursor(visage::MouseCursor::Pointing);
        for (int i = 0; i < kLaneCount; ++i) {
            rows_[static_cast<std::size_t>(i)] = std::make_unique<LaneBusRow>(ctx, i);
            addChild(rows_[static_cast<std::size_t>(i)].get());
        }
    }

    void resized() override {
        const float w = width();
        const float h = height();
        const float padX = context_.px(16.0f);
        const float topY = context_.px(30.0f);
        const float specH = context_.px(122.0f);
        pad_.setBounds(padX, topY, std::max(10.0f, w - 2.0f * padX), specH);

        const float busTop = topY + specH + context_.px(22.0f);
        const float rowGap = context_.px(6.0f);
        const float rowH = std::max(24.0f, (h - busTop - context_.px(10.0f) - 2.0f * rowGap) / 3.0f);
        for (int i = 0; i < kLaneCount; ++i) {
            rows_[static_cast<std::size_t>(i)]->setBounds(padX, busTop + static_cast<float>(i) * (rowH + rowGap),
                                                          std::max(10.0f, w - 2.0f * padX), rowH);
        }
    }

    void tick() override {
        const auto& v = context_.model.visuals();
        auto q = [](float x) { return static_cast<int>(std::lround(x * 1000.0f)); };
        hba::core::Fnv1a h;
        h(choiceInt(context_.model, ParamId::splitMode))(q(context_.model.effective(ParamId::splitLowHz)))(
            q(context_.model.effective(ParamId::splitHighHz)))(q(context_.model.get(ParamId::splitFocus)))(
            q(context_.model.effective(ParamId::perfX)))(q(context_.model.effective(ParamId::perfY)))(
            context_.model.get(ParamId::subShield) >= 0.5f)(q(context_.model.effective(ParamId::subSplit)))(
            q(context_.model.effective(ParamId::busFeedback)))(q(static_cast<float>(v.sampleRate)))(v.sounding);
        if (v.sounding) {
            h(q(v.rms))(q(v.laneLevel[0]))(q(v.laneLevel[1]))(q(v.laneLevel[2]));
            for (int i = 0; i < kSpectrumBins; ++i) {
                const auto idx = static_cast<std::size_t>(i);
                h(q(v.specA[idx]))(q(v.specB[idx]))(q(v.specC[idx]));
            }
        }
        const std::uint64_t key = h.value();
        if (!hasKey_ || key != lastKey_) {
            hasKey_ = true;
            lastKey_ = key;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const float w = width();
        const float h = height();
        const float r = context_.px(6.0f);

        canvas.setColor(0xff0b0b0eu);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, std::max(1.0f, context_.px(1.0f)));

        const float padL = context_.px(16.0f);
        const float padR = context_.px(16.0f);
        const float padT = context_.px(30.0f);
        const float specH = context_.px(122.0f);
        const float pw = std::max(10.0f, w - padL - padR);

        const auto splitMode = static_cast<SplitMode>(std::clamp(choiceInt(context_.model, ParamId::splitMode), 0, 3));
        const float lowHz = context_.model.effective(ParamId::splitLowHz);
        const float highHz = context_.model.effective(ParamId::splitHighHz);
        const float subSplit = context_.model.effective(ParamId::subSplit);
        const bool subOn = context_.model.get(ParamId::subShield) >= 0.5f;
        const float perfX = context_.model.effective(ParamId::perfX);
        const float perfY = context_.model.effective(ParamId::perfY);
        const float fb = context_.model.effective(ParamId::busFeedback);

        const std::string pxTxt = formatValue(spec(ParamId::perfX), perfX);
        const std::string pyTxt = formatValue(spec(ParamId::perfY), perfY);
        char hdr[128];
        std::snprintf(hdr, sizeof hdr, "STRUCTURAL WORKBENCH  \xc2\xb7  %.*s  \xc2\xb7  MORPH X %s  Y %s",
                      static_cast<int>(kSplitModeChoices[static_cast<std::size_t>(splitMode)].size()),
                      kSplitModeChoices[static_cast<std::size_t>(splitMode)].data(), pxTxt.c_str(), pyTxt.c_str());
        caps(canvas, context_, hdr, padL, context_.px(9.0f), context_.px(11.0f), 0.72f, 9.2f);

        const float legY = context_.px(9.0f);
        const float legStartX = padL + context_.px(500.0f);
        for (int lane = 0; lane < kLaneCount; ++lane) {
            const float lx = legStartX + static_cast<float>(lane) * context_.px(118.0f);
            canvas.setColor(laneAccent(context_, lane, 0.90f));
            canvas.circle(lx, legY + context_.px(2.5f), context_.px(6.0f));
            caps(canvas, context_, std::string(laneRoleName(splitMode, lane)), lx + context_.px(10.0f), legY,
                 context_.px(11.0f), 0.56f, 8.8f);
        }

        static constexpr std::array<float, 6> kGridHz{50.0f, 120.0f, 400.0f, 1000.0f, 4000.0f, 12000.0f};
        static constexpr std::array<const char*, 6> kGridLbl{"50", "120", "400", "1k", "4k", "12k"};
        for (std::size_t i = 0; i < kGridHz.size(); ++i) {
            const float gx = padL + logHzToNorm(kGridHz[i], v.sampleRate) * pw;
            vline(canvas, gx, padT, specH, 1.0f, t.inkA(0.055f));
            caps(canvas, context_, kGridLbl[i], gx - context_.px(10.0f), padT + specH + context_.px(4.0f),
                 context_.px(9.5f), 0.34f, 8.5f);
        }

        if (subOn) {
            const float sx = padL + logHzToNorm(subSplit, v.sampleRate) * pw;
            canvas.setColor(t.inkA(0.032f));
            canvas.rectangle(padL, padT, std::max(0.0f, sx - padL), specH);
            vline(canvas, sx, padT, specH, 1.0f, t.inkA(0.22f));
            caps(canvas, context_, "MONO SUB", padL + context_.px(5.0f), padT + context_.px(4.0f), context_.px(9.5f),
                 0.38f, 8.2f);
        }

        if (splitMode == SplitMode::threeBand || splitMode == SplitMode::msSub) {
            const float xLo = padL + logHzToNorm(lowHz, v.sampleRate) * pw;
            vline(canvas, xLo, padT, specH, context_.px(1.25f), laneAccent(context_, 0, 0.55f));
            if (splitMode == SplitMode::threeBand) {
                const float xHi = padL + logHzToNorm(highHz, v.sampleRate) * pw;
                vline(canvas, xHi, padT, specH, context_.px(1.25f), laneAccent(context_, 2, 0.55f));
            }
        }

        // Draw 3 live structural spectrum contours (Lane C back, Lane B mid, Lane A cobalt front)
        const auto drawSpec = [&](const std::array<float, kSpectrumBins>& spec, unsigned strokeCol, unsigned fillCol,
                                  float strokeW) {
            visage::Path path;
            for (int i = 0; i < kSpectrumBins; ++i) {
                const float x = padL + (static_cast<float>(i) / static_cast<float>(kSpectrumBins - 1)) * pw;
                const float y =
                    padT + specH - std::clamp(spec[static_cast<std::size_t>(i)], 0.0f, 1.0f) * specH * 0.88f;
                if (i == 0)
                    path.moveTo(x, y);
                else
                    path.lineTo(x, y);
            }
            visage::Path area = path;
            area.lineTo(padL + pw, padT + specH);
            area.lineTo(padL, padT + specH);
            area.close();
            canvas.setColor(fillCol);
            canvas.fill(area, 0.0f, 0.0f, w, h);
            canvas.setColor(strokeCol);
            canvas.stroke(path, 0.0f, 0.0f, w, h, context_.px(strokeW), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        };

        drawSpec(v.specC, laneAccent(context_, 2, 0.78f), laneAccent(context_, 2, 0.07f), 1.4f);
        drawSpec(v.specB, laneAccent(context_, 1, 0.76f), laneAccent(context_, 1, 0.06f), 1.5f);
        drawSpec(v.specA, laneAccent(context_, 0, 0.94f), laneAccent(context_, 0, 0.12f), 1.85f);

        hline(canvas, padL, padT + specH, pw, 1.0f, t.inkA(0.11f));

        const float pxPos = padL + (0.5f + 0.5f * std::clamp(perfX, -1.0f, 1.0f)) * pw;
        const float pyPos = padT + (0.5f - 0.5f * std::clamp(perfY, -1.0f, 1.0f)) * specH;
        hline(canvas, padL, pyPos, pw, 1.0f, t.accentA(0.11f));
        vline(canvas, pxPos, padT, specH, 1.0f, t.accentA(0.11f));
        const float puckR = context_.px(7.5f);
        canvas.setColor(t.accentA(0.24f));
        canvas.circle(pxPos - puckR * 1.75f, pyPos - puckR * 1.75f, puckR * 3.5f);
        canvas.setColor(0xff0b0b0eu);
        canvas.circle(pxPos - puckR, pyPos - puckR, puckR * 2.0f);
        canvas.setColor(t.accentA(0.98f));
        canvas.ring(pxPos - puckR, pyPos - puckR, puckR * 2.0f, context_.px(2.0f));
        canvas.setColor(t.inkA(0.95f));
        canvas.circle(pxPos - context_.px(2.2f), pyPos - context_.px(2.2f), context_.px(4.4f));

        if (fb > 0.01f) {
            char fbTxt[48];
            std::snprintf(fbTxt, sizeof fbTxt, "CROSS-LANE FB %.0f%%", fb * 100.0f);
            caps(canvas, context_, fbTxt, padL + pw - context_.px(138.0f), padT + specH + context_.px(4.0f),
                 context_.px(9.5f), 0.72f, 8.5f);
        }
    }

  private:
    hba::kit::DragPad pad_;
    std::array<std::unique_ptr<LaneBusRow>, kLaneCount> rows_{};
    bool hasKey_ = false;
    std::uint64_t lastKey_ = 0;
};

class StationPlate final : public Panel {
  public:
    StationPlate(Context& ctx, Focus target, std::string title, std::function<std::string()> detail,
                 std::function<bool()> activeDot)
        : Panel(ctx), target_(target), title_(std::move(title)), detail_(std::move(detail)),
          activeDot_(std::move(activeDot)),
          spot_(add<Hotspot>(
              ctx,
              [this] {
                  const int lane = static_cast<int>(target_) - static_cast<int>(Focus::laneA);
                  return title_ + " page" + (context_.focus == target_ ? ", open" : "") + ", " +
                         (lane >= 0 && lane < kLaneCount ? laneModules(context_, lane) : detail_());
              },
              [this] { open(); })) {}

    Hotspot& spot() { return spot_; }

    void resized() override { spot_.setBounds(0.0f, 0.0f, width(), height()); }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.isLeftButton())
            open();
    }

    void tick() override {
        const bool sel = context_.focus == target_;
        const bool act = activeDot_ ? activeDot_() : false;
        const std::string det = detail_ ? detail_() : std::string{};
        if (sel != lastSel_ || act != lastAct_ || det != lastDet_) {
            lastSel_ = sel;
            lastAct_ = act;
            lastDet_ = det;
            spot_.sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float w = width();
        const float h = height();
        const float r = context_.px(5.0f);
        const bool sel = context_.focus == target_;
        const bool act = activeDot_ ? activeDot_() : false;
        const std::string det = detail_ ? detail_() : std::string{};

        canvas.setColor(sel ? t.inkA(0.08f) : (hovered_ ? t.inkA(0.045f) : t.inkA(0.022f)));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        canvas.setColor(sel ? t.accentA(0.75f) : t.inkA(hovered_ ? 0.16f : 0.08f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, std::max(1.0f, context_.px(1.0f)));

        if (sel) {
            canvas.setColor(t.accentA(0.95f));
            canvas.rectangle(context_.px(8.0f), 0.5f, w - context_.px(16.0f), context_.px(2.0f));
        }
        if (act) {
            const float d = context_.px(5.0f);
            canvas.setColor(t.accentA(0.92f));
            canvas.circle(w - context_.px(13.0f), context_.px(9.0f), d);
        }

        caps(canvas, context_, title_, context_.px(10.0f), context_.px(7.0f), context_.px(11.0f), sel ? 0.96f : 0.60f,
             8.8f);
        text(canvas, context_, det, context_.px(10.0f), context_.px(21.0f), w - context_.px(18.0f), context_.px(16.0f),
             10.6f, sel ? 0.90f : 0.56f, Weight::regular);
    }

  private:
    void open() {
        if (target_ == Focus::motion)
            context_.setMotion(context_.motionTab);
        else
            context_.setFocus(target_);
        redraw();
    }

    Focus target_;
    std::string title_;
    std::function<std::string()> detail_;
    std::function<bool()> activeDot_;
    Hotspot& spot_;
    bool hovered_ = false;
    bool lastSel_ = false;
    bool lastAct_ = false;
    std::string lastDet_;
};

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), splitTokens_(ctx, ParamId::splitMode), auditionChooser_(ctx, ParamId::auditionLoop, "AUD"),
          sources_(ctx,
                   {static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                    static_cast<int>(ModSource::mod5), static_cast<int>(ModSource::mod6),
                    static_cast<int>(ModSource::envA), static_cast<int>(ModSource::envB),
                    static_cast<int>(ModSource::envC), static_cast<int>(ModSource::sideEnv),
                    static_cast<int>(ModSource::centroid), static_cast<int>(ModSource::flux), hba::kit::kNoSource}),
          hero_(ctx),
          dragOut_(
              ctx, "DRAG WAV",
              [this]() -> hba::kit::DragOut::Status {
                  const auto st = context_.model.exportState();
                  return {st == ExportState::ready, st == ExportState::rendering, st == ExportState::failed, "2 bars"};
              },
              [this] { context_.model.bounceExport(); }, [this] { context_.model.dragExportedFile(); }) {
        addChild(&splitTokens_);
        addChild(&auditionChooser_);
        addChild(&sources_);
        addChild(&hero_);
        addChild(&dragOut_);

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::split, "Split",
            [this] {
                const int sm = std::clamp(choiceInt(context_.model, ParamId::splitMode), 0, 3);
                return std::string(kSplitModeChoices[static_cast<std::size_t>(sm)]) + " \xc2\xb7 " +
                       formatValue(spec(ParamId::splitFocus), context_.model.get(ParamId::splitFocus));
            },
            [] { return true; }));

        for (int lane = 0; lane < kLaneCount; ++lane) {
            stations_.push_back(std::make_unique<StationPlate>(
                ctx, laneFocus(lane), laneName(lane),
                [this, lane] {
                    const int m1 = std::clamp(choiceInt(context_.model, laneModParam(lane, 0)), 0, 11);
                    const int m2 = std::clamp(choiceInt(context_.model, laneModParam(lane, 1)), 0, 11);
                    return std::string(kModuleShortNames[static_cast<std::size_t>(m1)]) + " \xe2\x86\x92 " +
                           std::string(kModuleShortNames[static_cast<std::size_t>(m2)]);
                },
                [this, lane] {
                    return choiceInt(context_.model, laneModParam(lane, 0)) != 0 ||
                           choiceInt(context_.model, laneModParam(lane, 1)) != 0;
                }));
        }

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::lutLab, "LUT Lab",
            [this] {
                return "Drive " + formatValue(spec(ParamId::curveDrive), context_.model.get(ParamId::curveDrive));
            },
            [this] {
                for (int lane = 0; lane < kLaneCount; ++lane)
                    for (int s = 0; s < kSlotsPerLane; ++s)
                        if (choiceInt(context_.model, laneModParam(lane, s)) == static_cast<int>(ModuleKind::lutAdaa))
                            return true;
                return false;
            }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::master, "Master",
            [this] {
                static constexpr std::array<const char*, 4> kShort{"LP", "BP", "HP", "Notch"};
                const int fm = std::clamp(choiceInt(context_.model, ParamId::filterMode), 0, 3);
                return std::string(kShort[static_cast<std::size_t>(fm)]) + " " +
                       formatValue(spec(ParamId::filterHz), context_.model.get(ParamId::filterHz));
            },
            [this] { return context_.model.get(ParamId::subShield) >= 0.5f; }));

        stations_.push_back(std::make_unique<StationPlate>(
            ctx, Focus::motion, "Motion",
            [this] {
                int active = 0;
                for (int s = 0; s < kModSlotCount; ++s)
                    if (context_.model.modRoute(s).active())
                        ++active;
                return std::to_string(active) + " routes \xc2\xb7 " +
                       formatValue(spec(ParamId::motion), context_.model.get(ParamId::motion));
            },
            [this] { return context_.model.get(ParamId::motion) > 0.01f; }));

        for (auto& st : stations_) {
            addChild(st.get());
            stationSpots_.push_back(&st->spot());
            st->spot().setRow(&stationSpots_);
        }
    }

    void resized() override {
        const float w = width();
        const float padX = px(kPadX);
        const float topY = px(kTopY);

        splitTokens_.setBounds(padX, topY, px(300.0f), px(28.0f));
        auditionChooser_.setBounds(padX + px(316.0f), topY + px(3.0f), px(160.0f), px(22.0f));

        // Resize sources_ once before querying contentWidth() so DPI scaling never reads stale layout width!
        sources_.setBounds(0.0f, topY, w, px(28.0f));
        const float sw = sources_.contentWidth();
        sources_.setBounds(w - padX - sw, topY, sw, px(28.0f));

        const float heroW = w - 2.0f * padX;
        const float heroY = px(kHeroTop);
        const float heroH = px(kHeroH);
        hero_.setBounds(padX, heroY, heroW, heroH);

        // Top-right header strip WAV export handle (zero overlap with spectrum legend or axis)
        dragOut_.setBounds(padX + heroW - px(164.0f), heroY + px(5.0f), px(152.0f), px(22.0f));

        const float dockY = px(kDockTop);
        const float dockH = px(kDockH);
        const float gap = px(8.0f);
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
    hba::kit::TokenRow splitTokens_;
    hba::kit::Chooser auditionChooser_;
    hba::kit::SourceStrip sources_;
    WorkbenchHero hero_;
    hba::kit::DragOut dragOut_;
    std::vector<std::unique_ptr<StationPlate>> stations_;
    std::vector<Hotspot*> stationSpots_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace bn::ui
