// SPDX-License-Identifier: AGPL-3.0-or-later
// Lower 2-Card Deck:
//   Left  (58%): ENVELOPES (Amp + Filter ADSR) & DUAL LFOS (16 params + interactive Custom LFO Curve editor)
//   Right (42%): MASTER FX RACK (6-Stage Phaser · Stereo Chorus · Ping-Pong Delay · 4-Line Mod FDN Reverb, 7 params)
#include "panels.h"

#include <hba/dsp/curve.h>
#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace vl::ui {

namespace {

hba::dsp::Curve presetCurve(int which) {
    hba::dsp::Curve c{};
    switch (which) {
    case 0: // Neuro Pump
        hba::dsp::addPoint(c, {0.0f, -0.85f, -0.45f, hba::dsp::Segment::line});
        hba::dsp::addPoint(c, {0.22f, 1.0f, 0.35f, hba::dsp::Segment::line});
        hba::dsp::addPoint(c, {0.58f, -0.15f, -0.35f, hba::dsp::Segment::line});
        hba::dsp::addPoint(c, {0.78f, 0.72f, 0.45f, hba::dsp::Segment::line});
        break;
    case 1: // Dub Wobble
        hba::dsp::addPoint(c, {0.0f, -1.0f, 0.0f, hba::dsp::Segment::smooth});
        hba::dsp::addPoint(c, {0.25f, 1.0f, 0.0f, hba::dsp::Segment::smooth});
        hba::dsp::addPoint(c, {0.50f, -1.0f, 0.0f, hba::dsp::Segment::smooth});
        hba::dsp::addPoint(c, {0.75f, 0.65f, 0.0f, hba::dsp::Segment::smooth});
        break;
    case 2: // 3-Step DnB
        hba::dsp::addPoint(c, {0.0f, 0.95f, 0.40f, hba::dsp::Segment::line});
        hba::dsp::addPoint(c, {0.31f, -0.90f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(c, {0.375f, 0.78f, 0.45f, hba::dsp::Segment::line});
        hba::dsp::addPoint(c, {0.68f, -0.90f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(c, {0.75f, 0.55f, 0.35f, hba::dsp::Segment::line});
        break;
    default: // Trance Gate
        hba::dsp::addPoint(c, {0.0f, 1.0f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(c, {0.18f, -1.0f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(c, {0.25f, 0.85f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(c, {0.43f, -1.0f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(c, {0.50f, 1.0f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(c, {0.68f, -1.0f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(c, {0.75f, 0.72f, 0.0f, hba::dsp::Segment::hold});
        hba::dsp::addPoint(c, {0.90f, -1.0f, 0.0f, hba::dsp::Segment::hold});
        break;
    }
    return c;
}

class CustomCurveEditor final : public Panel {
  public:
    explicit CustomCurveEditor(Context& ctx) : Panel(ctx) {}

    void setLane(int lane) {
        lane_ = std::clamp(lane, 0, kLfoLaneCount - 1);
        redraw();
    }

    int lane() const { return lane_; }

    void tick() override {
        if (isVisible())
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const float sc = context_.scale;
        const unsigned accent = lane_ == 0 ? colour::mod : colour::osc;
        const hba::ui::edit::Area area = plotArea();

        // Plot well
        drawPanel(canvas, context_, area.x, area.y, area.width, area.height, 0xff080b12u, metric::radiusSmall);
        canvas.setColor(colour::withAlpha(accent, 0.32f));
        canvas.roundedRectangleBorder(area.x, area.y, area.width, area.height, metric::radiusSmall * sc, 1.0f * sc);

        // 4-beat vertical grid & center axis
        for (int i = 1; i < 4; ++i) {
            const float gx = area.x + area.width * (static_cast<float>(i) * 0.25f);
            canvas.setColor(colour::withAlpha(colour::edge, 0.45f));
            canvas.rectangle(gx, area.y + px(2.0f), 1.0f * sc, area.height - px(4.0f));
        }
        canvas.setColor(colour::withAlpha(colour::edge, 0.65f));
        canvas.rectangle(area.x + px(2.0f), area.y + area.height * 0.5f, area.width - px(4.0f), 1.0f * sc);

        const hba::dsp::Curve curve = activeCurve();
        std::array<float, 96> samples{};
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const double ph = static_cast<double>(i) / static_cast<double>(samples.size() - 1u);
            samples[i] = hba::dsp::evaluate(curve, ph);
        }
        drawCurve(canvas, context_, samples, area.x + px(3.0f), area.y + px(4.0f), area.width - px(6.0f),
                  area.height - px(8.0f), accent, -1.05f, 1.05f, 0.16f, 0.0f, 1.8f);

        // Live LFO playhead
        const auto& tel = context_.model.visuals();
        const float ph = std::clamp(lane_ == 0 ? tel.lfo1Phase : tel.lfo2Phase, 0.0f, 1.0f);
        const float pxPos = hba::ui::edit::toX(innerArea(area), ph);
        const float pyVal = hba::dsp::evaluate(curve, static_cast<double>(ph));
        const float pyPos = hba::ui::edit::toY(innerArea(area), pyVal);
        canvas.setColor(colour::withAlpha(accent, 0.38f));
        canvas.rectangle(pxPos, area.y + px(2.0f), 1.2f * sc, area.height - px(4.0f));
        canvas.setColor(0xffffffffu);
        canvas.circle(pxPos - 3.0f * sc, pyPos - 3.0f * sc, 6.0f * sc);

        // Breakpoint handles
        const auto inner = innerArea(area);
        const int n = std::clamp(curve.count, 0, hba::dsp::kMaxCurvePoints);
        for (int i = 0; i < n; ++i) {
            const auto& pt = curve.points[static_cast<std::size_t>(i)];
            const float hx = hba::ui::edit::toX(inner, pt.x);
            const float hy = hba::ui::edit::toY(inner, pt.y);
            const bool moving = gesture_.movingPoint() == i;
            const float r = (moving ? 5.0f : 3.8f) * sc;
            canvas.setColor(accent);
            canvas.circle(hx - r, hy - r, 2.0f * r);
            canvas.setColor(0xff0b0f18u);
            canvas.circle(hx - r * 0.45f, hy - r * 0.45f, r * 0.9f);
        }

        // Subtle helper hint
        const int shapeIdx =
            static_cast<int>(std::lround(context_.model.get(lane_ == 0 ? ParamId::lfo1Shape : ParamId::lfo2Shape)));
        const char* hint = isLfoCustom(shapeIdx) ? "Drag pts / segments · Dbl-click add/del"
                                                 : "Select Custom / Sync Custom shape to activate";
        drawLabel(canvas, context_, hint, area.x, height() - px(14.0f), area.width, px(13.0f), colour::textFaint,
                  visage::Font::kCenter, 7.8f, Weight::medium);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const auto inner = innerArea(plotArea());
        editCurve_ = context_.model.customLfoCurve(lane_);
        const hba::ui::edit::Reach reach{px(8.0f), px(6.0f), px(3.0f)};
        const bool freeSnap = e.isShiftDown();
        if (gesture_.press(editCurve_, inner, {e.position.x, e.position.y}, e.repeat_click_count, freeSnap, reach)) {
            context_.model.beginCurveEdit();
            // Auto-switch lane to Sync Custom if currently on a built-in shape so edits are heard immediately!
            const ParamId shapeId = lane_ == 0 ? ParamId::lfo1Shape : ParamId::lfo2Shape;
            const int curShape = static_cast<int>(std::lround(context_.model.get(shapeId)));
            if (!isLfoCustom(curShape)) {
                context_.model.set(
                    shapeId, static_cast<float>(isLfoSynced(curShape) ? LfoShape::syncCustom : LfoShape::syncCustom));
            }
            context_.model.setCustomLfoCurve(lane_, editCurve_);
            redraw();
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!gesture_.active())
            return;
        const auto inner = innerArea(plotArea());
        if (gesture_.drag(editCurve_, inner, {e.position.x, e.position.y}, e.isShiftDown())) {
            context_.model.setCustomLfoCurve(lane_, editCurve_);
            redraw();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!gesture_.active())
            return;
        const auto inner = innerArea(plotArea());
        if (gesture_.release(editCurve_, inner, e.isShiftDown()))
            context_.model.setCustomLfoCurve(lane_, editCurve_);
        redraw();
    }

  private:
    hba::dsp::Curve activeCurve() const {
        return gesture_.active() ? editCurve_ : context_.model.customLfoCurve(lane_);
    }

    hba::ui::edit::Area plotArea() const {
        return {0.0f, 0.0f, std::max(40.0f, width()), std::max(36.0f, height() - px(16.0f))};
    }

    hba::ui::edit::Area innerArea(const hba::ui::edit::Area& a) const {
        const float padX = px(6.0f);
        const float padY = px(6.0f);
        return {a.x + padX, a.y + padY, std::max(10.0f, a.width - 2.0f * padX),
                std::max(10.0f, a.height - 2.0f * padY)};
    }

    int lane_ = 0;
    hba::ui::edit::Gesture gesture_{};
    hba::dsp::Curve editCurve_{};
};

// Interactive 8-slot Modulation Matrix (2 columns x 4 rows: Source cycler · Dest cycler · Bipolar Amount bar)
class ModMatrixEditor final : public Panel {
  public:
    explicit ModMatrixEditor(Context& ctx) : Panel(ctx) {}

    void draw(visage::Canvas& canvas) override {
        const float sc = context_.scale;
        const float colGap = px(8.0f);
        const float rowGap = px(5.0f);
        const float colW = (width() - colGap) * 0.5f;
        const float rowH = std::max(px(20.0f), (height() - 3.0f * rowGap) * 0.25f);

        for (int i = 0; i < kModSlotCount; ++i) {
            const int col = i / 4;
            const int row = i % 4;
            const float rx = static_cast<float>(col) * (colW + colGap);
            const float ry = static_cast<float>(row) * (rowGap + rowH);
            const ModSlot slot = context_.model.modSlot(i);
            const bool active = slot.source != ModSource::off && std::abs(slot.amount) > 0.005f;
            const unsigned accent = active ? (slot.amount >= 0.0f ? colour::filt : colour::osc) : colour::edge;

            drawPanel(canvas, context_, rx, ry, colW, rowH, 0xff090d16u, metric::radiusSmall);
            canvas.setColor(colour::withAlpha(accent, active ? 0.45f : 0.28f));
            canvas.roundedRectangleBorder(rx, ry, colW, rowH, metric::radiusSmall * sc, 1.0f * sc);

            const float pad = px(4.0f);
            const float srcW = std::floor(colW * 0.34f);
            const float dstW = std::floor(colW * 0.33f);
            const float amtX = rx + srcW + dstW + pad;
            const float amtW = std::max(px(24.0f), rx + colW - amtX - pad);

            // Source label
            drawLabel(canvas, context_, std::string(modSourceName(slot.source)), rx + pad, ry, srcW - pad, rowH,
                      slot.source == ModSource::off ? colour::textFaint : colour::mod, visage::Font::kLeft, 8.0f,
                      Weight::semibold);
            // Divider
            canvas.setColor(colour::withAlpha(colour::edge, 0.5f));
            canvas.rectangle(rx + srcW, ry + px(3.0f), 1.0f * sc, rowH - px(6.0f));
            // Dest label
            drawLabel(canvas, context_, std::string(modDestName(slot.dest)), rx + srcW + pad, ry, dstW - pad, rowH,
                      slot.source == ModSource::off ? colour::textFaint : colour::text, visage::Font::kLeft, 8.0f,
                      Weight::medium);
            // Bipolar amount bar
            const float barY = ry + px(4.0f);
            const float barH = std::max(px(6.0f), rowH - px(8.0f));
            canvas.setColor(0xff05080fu);
            canvas.roundedRectangle(amtX, barY, amtW, barH, 3.0f * sc);
            const float midX = amtX + amtW * 0.5f;
            canvas.setColor(colour::withAlpha(colour::edge, 0.65f));
            canvas.rectangle(midX, barY, 1.0f * sc, barH);

            const float fillW = std::abs(slot.amount) * (amtW * 0.5f);
            if (fillW > 0.5f) {
                const float fx = slot.amount >= 0.0f ? midX : (midX - fillW);
                canvas.setColor(colour::withAlpha(active ? accent : colour::textDim, 0.80f));
                canvas.roundedRectangle(fx, barY + 1.0f * sc, fillW, barH - 2.0f * sc, 2.0f * sc);
            }
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const auto hit = hitSlot(e.position.x, e.position.y);
        if (hit.slot < 0)
            return;
        ModSlot s = context_.model.modSlot(hit.slot);
        const int dir = (e.isRightButton() || e.isShiftDown()) ? -1 : 1;
        if (hit.zone == 0) {
            constexpr int kN = static_cast<int>(ModSource::count);
            const int next = (static_cast<int>(s.source) + dir + kN) % kN;
            s.source = static_cast<ModSource>(next);
            if (s.source != ModSource::off && std::abs(s.amount) < 0.01f)
                s.amount = 0.35f;
            context_.model.beginMatrixEdit();
            context_.model.setModSlot(hit.slot, s);
            redraw();
        } else if (hit.zone == 1) {
            constexpr int kN = static_cast<int>(ModDest::count);
            const int next = (static_cast<int>(s.dest) + dir + kN) % kN;
            s.dest = static_cast<ModDest>(next);
            context_.model.beginMatrixEdit();
            context_.model.setModSlot(hit.slot, s);
            redraw();
        } else {
            context_.model.beginMatrixEdit();
            if (e.repeat_click_count >= 2) {
                s.amount = 0.0f;
                context_.model.setModSlot(hit.slot, s);
                dragSlot_ = -1;
            } else {
                dragSlot_ = hit.slot;
                dragStartX_ = e.position.x;
                dragStartAmt_ = s.amount;
                if (s.source == ModSource::off) {
                    s.source = ModSource::velocity;
                    context_.model.setModSlot(hit.slot, s);
                }
            }
            redraw();
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragSlot_ < 0)
            return;
        ModSlot s = context_.model.modSlot(dragSlot_);
        const float scale = e.isShiftDown() ? 0.002f : 0.008f;
        s.amount = std::clamp(dragStartAmt_ + (e.position.x - dragStartX_) * scale / std::max(0.5f, context_.scale),
                              -1.0f, 1.0f);
        context_.model.setModSlot(dragSlot_, s);
        redraw();
    }

    void mouseUp(const visage::MouseEvent&) override { dragSlot_ = -1; }

  private:
    struct Hit {
        int slot = -1;
        int zone = 0; // 0 = source, 1 = dest, 2 = amount
    };

    Hit hitSlot(float mx, float my) const {
        const float colGap = px(8.0f);
        const float rowGap = px(5.0f);
        const float colW = (width() - colGap) * 0.5f;
        const float rowH = std::max(px(20.0f), (height() - 3.0f * rowGap) * 0.25f);
        for (int i = 0; i < kModSlotCount; ++i) {
            const int col = i / 4;
            const int row = i % 4;
            const float rx = static_cast<float>(col) * (colW + colGap);
            const float ry = static_cast<float>(row) * (rowGap + rowH);
            if (mx >= rx && mx <= rx + colW && my >= ry && my <= ry + rowH) {
                const float lx = mx - rx;
                const float srcW = std::floor(colW * 0.34f);
                const float dstW = std::floor(colW * 0.33f);
                const int zone = lx < srcW ? 0 : (lx < srcW + dstW ? 1 : 2);
                return {i, zone};
            }
        }
        return {};
    }

    int dragSlot_ = -1;
    float dragStartX_ = 0.0f;
    float dragStartAmt_ = 0.0f;
};

class ModFxDeck final : public Panel {
  public:
    explicit ModFxDeck(Context& ctx)
        : Panel(ctx),
          // Envelopes
          ampAttack_(add<Row>(ctx, ParamId::ampAttack, colour::mod, "Attack", true)),
          ampDecay_(add<Row>(ctx, ParamId::ampDecay, colour::mod, "Decay", true)),
          ampSustain_(add<Row>(ctx, ParamId::ampSustain, colour::mod, "Sustain", true)),
          ampRelease_(add<Row>(ctx, ParamId::ampRelease, colour::mod, "Release", true)),
          filtAttack_(add<Row>(ctx, ParamId::filtAttack, colour::filt, "Attack", true)),
          filtDecay_(add<Row>(ctx, ParamId::filtDecay, colour::filt, "Decay", true)),
          filtSustain_(add<Row>(ctx, ParamId::filtSustain, colour::filt, "Sustain", true)),
          filtRelease_(add<Row>(ctx, ParamId::filtRelease, colour::filt, "Release", true)),
          // Dual LFOs
          lfo1Shape_(add<Row>(ctx, ParamId::lfo1Shape, colour::mod, "L1")),
          lfo1Dest_(add<Row>(ctx, ParamId::lfo1Dest, colour::mod, "Dest")),
          lfo1Rate_(add<Row>(ctx, ParamId::lfo1Rate, colour::mod, "Rate", true)),
          lfo1Amt_(add<Row>(ctx, ParamId::lfo1Amt, colour::mod, "Depth", true)),
          lfo2Shape_(add<Row>(ctx, ParamId::lfo2Shape, colour::osc, "L2")),
          lfo2Dest_(add<Row>(ctx, ParamId::lfo2Dest, colour::osc, "Dest")),
          lfo2Rate_(add<Row>(ctx, ParamId::lfo2Rate, colour::osc, "Rate", true)),
          lfo2Amt_(add<Row>(ctx, ParamId::lfo2Amt, colour::osc, "Depth", true)),
          // Custom Curve Editor & 8-Slot Mod Matrix Toggles
          curveToggle_(add<PillButton>(ctx, "Curves", [this] { toggleSubView(SubView::curves); })),
          matrixToggle_(add<PillButton>(ctx, "Matrix", [this] { toggleSubView(SubView::matrix); })),
          lane1Btn_(add<PillButton>(ctx, "L1", [this] { selectCurveLane(0); })),
          lane2Btn_(add<PillButton>(ctx, "L2", [this] { selectCurveLane(1); })),
          shapePumpBtn_(add<PillButton>(ctx, "Pump", [this] { applyQuickCurve(0); })),
          shapeWobBtn_(add<PillButton>(ctx, "Wob", [this] { applyQuickCurve(1); })),
          shapeStepBtn_(add<PillButton>(ctx, "Step", [this] { applyQuickCurve(2); })),
          shapeGateBtn_(add<PillButton>(ctx, "Gate", [this] { applyQuickCurve(3); })),
          curveEditor_(add<CustomCurveEditor>(ctx)), matrixEditor_(add<ModMatrixEditor>(ctx)),
          // Master FX Rack
          phaserMix_(add<Knob>(ctx, ParamId::phaserMix, colour::fx)),
          chorusMix_(add<Knob>(ctx, ParamId::chorusMix, colour::fx)),
          delayMix_(add<Knob>(ctx, ParamId::delayMix, colour::fx)),
          reverbMix_(add<Knob>(ctx, ParamId::reverbMix, colour::fx)),
          phaserRate_(add<Row>(ctx, ParamId::phaserRate, colour::fx, "Phaser Hz", true)),
          delayTime_(add<Row>(ctx, ParamId::delayTime, colour::fx, "Tape Time", true)),
          reverbDecay_(add<Row>(ctx, ParamId::reverbDecay, colour::fx, "Reverb Size", true)) {
        curveToggle_.setAccent(colour::osc);
        curveToggle_.setFontSize(8.4f);
        matrixToggle_.setAccent(colour::filt);
        matrixToggle_.setFontSize(8.4f);
        lane1Btn_.setAccent(colour::mod);
        lane1Btn_.setFontSize(8.4f);
        lane2Btn_.setAccent(colour::osc);
        lane2Btn_.setFontSize(8.4f);
        for (PillButton* b : {&shapePumpBtn_, &shapeWobBtn_, &shapeStepBtn_, &shapeGateBtn_}) {
            b->setAccent(colour::textDim);
            b->setFontSize(8.0f);
        }
        // Show musical beat divisions (1 Bar, 1/4, 1/8T, 1/16...) when LFO is in a Sync mode!
        lfo1Rate_.setTextProvider([this](float v) {
            const int shp = static_cast<int>(std::lround(context_.model.get(ParamId::lfo1Shape)));
            return isLfoSynced(shp) ? std::string(formatSyncDivision(v)) : formatValue(spec(ParamId::lfo1Rate), v);
        });
        lfo2Rate_.setTextProvider([this](float v) {
            const int shp = static_cast<int>(std::lround(context_.model.get(ParamId::lfo2Shape)));
            return isLfoSynced(shp) ? std::string(formatSyncDivision(v)) : formatValue(spec(ParamId::lfo2Rate), v);
        });
        updateCurveVisibility();
    }

    void resized() override {
        const float gap = px(10.0f);
        leftW_ = std::floor((width() - gap) * 0.58f);
        rightX_ = leftW_ + gap;
        rightW_ = width() - rightX_;

        const float pad = px(12.0f);
        const float secGap = px(16.0f);
        const float availL = leftW_ - 2.0f * pad - 2.0f * secGap;
        const float envW = std::floor(availL * 0.25f);
        const float lfoW = availL - 2.0f * envW;

        const float xAmp = pad;
        const float xFlt = xAmp + envW + secGap;
        const float xLfo = xFlt + envW + secGap;
        div1X_ = xAmp + envW + secGap * 0.5f;
        div2X_ = xFlt + envW + secGap * 0.5f;

        const float y0 = px(40.0f);
        const float rowH = px(22.0f);
        const float pitch = px(34.0f);

        ampAttack_.setBounds(xAmp, y0 + 0.0f * pitch, envW, rowH);
        ampDecay_.setBounds(xAmp, y0 + 1.0f * pitch, envW, rowH);
        ampSustain_.setBounds(xAmp, y0 + 2.0f * pitch, envW, rowH);
        ampRelease_.setBounds(xAmp, y0 + 3.0f * pitch, envW, rowH);

        filtAttack_.setBounds(xFlt, y0 + 0.0f * pitch, envW, rowH);
        filtDecay_.setBounds(xFlt, y0 + 1.0f * pitch, envW, rowH);
        filtSustain_.setBounds(xFlt, y0 + 2.0f * pitch, envW, rowH);
        filtRelease_.setBounds(xFlt, y0 + 3.0f * pitch, envW, rowH);

        const float lfoColGap = px(12.0f);
        const float lfoHalf = (lfoW - lfoColGap) * 0.5f;
        lfo1Shape_.setBounds(xLfo, y0 + 0.0f * pitch, lfoHalf, rowH);
        lfo1Dest_.setBounds(xLfo + lfoHalf + lfoColGap, y0 + 0.0f * pitch, lfoHalf, rowH);
        lfo1Rate_.setBounds(xLfo, y0 + 1.0f * pitch, lfoHalf, rowH);
        lfo1Amt_.setBounds(xLfo + lfoHalf + lfoColGap, y0 + 1.0f * pitch, lfoHalf, rowH);
        lfo2Shape_.setBounds(xLfo, y0 + 2.0f * pitch, lfoHalf, rowH);
        lfo2Dest_.setBounds(xLfo + lfoHalf + lfoColGap, y0 + 2.0f * pitch, lfoHalf, rowH);
        lfo2Rate_.setBounds(xLfo, y0 + 3.0f * pitch, lfoHalf, rowH);
        lfo2Amt_.setBounds(xLfo + lfoHalf + lfoColGap, y0 + 3.0f * pitch, lfoHalf, rowH);

        // Header Curves + Matrix toggle pills aligned cleanly right inside DUAL LFOS header
        const float pillW = px(52.0f);
        const float pillGap = px(5.0f);
        matrixToggle_.setBounds(leftW_ - pad - pillW, px(6.0f), pillW, px(19.0f));
        curveToggle_.setBounds(leftW_ - pad - 2.0f * pillW - pillGap, px(6.0f), pillW, px(19.0f));

        // Curve editor controls (visible when Curves toggle is active)
        const float btnH = px(19.0f);
        const float btnGap = px(4.0f);
        float bx = xLfo;
        const float wLane = px(28.0f);
        lane1Btn_.setBounds(bx, y0 - px(2.0f), wLane, btnH);
        bx += wLane + btnGap;
        lane2Btn_.setBounds(bx, y0 - px(2.0f), wLane, btnH);
        bx += wLane + px(10.0f);
        const float remW = std::max(80.0f, xLfo + lfoW - bx);
        const float wPreset = (remW - 3.0f * btnGap) * 0.25f;
        shapePumpBtn_.setBounds(bx + 0.0f * (wPreset + btnGap), y0 - px(2.0f), wPreset, btnH);
        shapeWobBtn_.setBounds(bx + 1.0f * (wPreset + btnGap), y0 - px(2.0f), wPreset, btnH);
        shapeStepBtn_.setBounds(bx + 2.0f * (wPreset + btnGap), y0 - px(2.0f), wPreset, btnH);
        shapeGateBtn_.setBounds(bx + 3.0f * (wPreset + btnGap), y0 - px(2.0f), wPreset, btnH);

        curveEditor_.setBounds(xLfo, y0 + px(22.0f), lfoW, height() - (y0 + px(30.0f)));
        matrixEditor_.setBounds(xLfo, y0 - px(2.0f), lfoW, height() - (y0 + px(8.0f)));

        // Right card: 4 FX hero knobs + 3 precision bar rows underneath
        const float innerR = rightW_ - 2.0f * pad;
        const float knobY = px(40.0f);
        const float knobH = px(82.0f);
        const float kGap = px(8.0f);
        const float kW = (innerR - 3.0f * kGap) / 4.0f;
        phaserMix_.setBounds(rightX_ + pad + 0.0f * (kW + kGap), knobY, kW, knobH);
        chorusMix_.setBounds(rightX_ + pad + 1.0f * (kW + kGap), knobY, kW, knobH);
        delayMix_.setBounds(rightX_ + pad + 2.0f * (kW + kGap), knobY, kW, knobH);
        reverbMix_.setBounds(rightX_ + pad + 3.0f * (kW + kGap), knobY, kW, knobH);

        const float fxRowY = px(138.0f);
        const float fxRowGap = px(12.0f);
        const float fxRowW = (innerR - 2.0f * fxRowGap) / 3.0f;
        phaserRate_.setBounds(rightX_ + pad + 0.0f * (fxRowW + fxRowGap), fxRowY, fxRowW, rowH);
        delayTime_.setBounds(rightX_ + pad + 1.0f * (fxRowW + fxRowGap), fxRowY, fxRowW, rowH);
        reverbDecay_.setBounds(rightX_ + pad + 2.0f * (fxRowW + fxRowGap), fxRowY, fxRowW, rowH);
    }

    void draw(visage::Canvas& canvas) override {
        const float sc = context_.scale;

        // Left card chrome
        drawPanel(canvas, context_, 0.0f, 0.0f, leftW_, height(), colour::panel, metric::radius);
        canvas.setColor(colour::withAlpha(colour::mod, 0.78f));
        canvas.rectangle(px(12.0f), px(10.0f), px(3.0f), px(13.0f));
        drawLabel(canvas, context_, "AMP ENV", px(21.0f), px(7.0f), px(140.0f), px(18.0f), colour::mod,
                  visage::Font::kLeft, 9.4f, Weight::semibold);
        drawLabel(canvas, context_, "FILTER ENV", div1X_ + px(8.0f), px(7.0f), px(140.0f), px(18.0f), colour::filt,
                  visage::Font::kLeft, 9.4f, Weight::semibold);
        const char* modTitle = subView_ == SubView::curves   ? "LFO CURVES"
                               : subView_ == SubView::matrix ? "MOD MATRIX (8 SLOTS)"
                                                             : "DUAL LFOS";
        drawLabel(canvas, context_, modTitle, div2X_ + px(8.0f), px(7.0f), px(155.0f), px(18.0f),
                  subView_ == SubView::matrix ? colour::filt : colour::osc, visage::Font::kLeft, 9.4f,
                  Weight::semibold);

        canvas.setColor(colour::withAlpha(colour::edge, 0.75f));
        canvas.rectangle(px(12.0f), px(30.0f), leftW_ - px(24.0f), 1.0f * sc);
        canvas.setColor(colour::withAlpha(colour::edge, 0.50f));
        canvas.rectangle(div1X_, px(36.0f), 1.0f * sc, height() - px(48.0f));
        canvas.rectangle(div2X_, px(36.0f), 1.0f * sc, height() - px(48.0f));

        // Right card chrome
        drawPanel(canvas, context_, rightX_, 0.0f, rightW_, height(), colour::panel, metric::radius);
        canvas.setColor(colour::withAlpha(colour::fx, 0.78f));
        canvas.rectangle(rightX_ + px(12.0f), px(10.0f), px(3.0f), px(13.0f));
        drawLabel(canvas, context_,
                  "MASTER FX \xc2\xb7 12P PHASER \xc2\xb7 CHORUS \xc2\xb7 TAPE DELAY \xc2\xb7 FDN REVERB",
                  rightX_ + px(21.0f), px(7.0f), rightW_ - px(32.0f), px(18.0f), colour::fx, visage::Font::kLeft, 9.4f,
                  Weight::semibold);
        canvas.setColor(colour::withAlpha(colour::edge, 0.75f));
        canvas.rectangle(rightX_ + px(12.0f), px(30.0f), rightW_ - px(24.0f), 1.0f * sc);
        canvas.setColor(colour::withAlpha(colour::edge, 0.45f));
        canvas.rectangle(rightX_ + px(12.0f), px(129.0f), rightW_ - px(24.0f), 1.0f * sc);
    }

  private:
    enum class SubView { lfos, curves, matrix };

    void toggleSubView(SubView target) {
        subView_ = (subView_ == target) ? SubView::lfos : target;
        updateCurveVisibility();
        redraw();
    }

    void selectCurveLane(int lane) {
        curveEditor_.setLane(lane);
        updateCurveVisibility();
    }

    void applyQuickCurve(int presetIdx) {
        const int lane = curveEditor_.lane();
        context_.model.setCustomLfoCurveSingleStep(lane, presetCurve(presetIdx));
        const ParamId shapeId = lane == 0 ? ParamId::lfo1Shape : ParamId::lfo2Shape;
        const int curShape = static_cast<int>(std::lround(context_.model.get(shapeId)));
        if (!isLfoCustom(curShape))
            context_.model.set(shapeId, static_cast<float>(LfoShape::syncCustom));
        curveEditor_.redraw();
    }

    void updateCurveVisibility() {
        const bool showSliders = subView_ == SubView::lfos;
        const bool showCurves = subView_ == SubView::curves;
        const bool showMatrix = subView_ == SubView::matrix;

        lfo1Shape_.setVisible(showSliders);
        lfo1Dest_.setVisible(showSliders);
        lfo1Rate_.setVisible(showSliders);
        lfo1Amt_.setVisible(showSliders);
        lfo2Shape_.setVisible(showSliders);
        lfo2Dest_.setVisible(showSliders);
        lfo2Rate_.setVisible(showSliders);
        lfo2Amt_.setVisible(showSliders);

        lane1Btn_.setVisible(showCurves);
        lane2Btn_.setVisible(showCurves);
        shapePumpBtn_.setVisible(showCurves);
        shapeWobBtn_.setVisible(showCurves);
        shapeStepBtn_.setVisible(showCurves);
        shapeGateBtn_.setVisible(showCurves);
        curveEditor_.setVisible(showCurves);
        matrixEditor_.setVisible(showMatrix);

        curveToggle_.setActive(showCurves);
        matrixToggle_.setActive(showMatrix);
        lane1Btn_.setActive(curveEditor_.lane() == 0);
        lane2Btn_.setActive(curveEditor_.lane() == 1);
    }

    Row &ampAttack_, &ampDecay_, &ampSustain_, &ampRelease_;
    Row &filtAttack_, &filtDecay_, &filtSustain_, &filtRelease_;
    Row &lfo1Shape_, &lfo1Dest_, &lfo1Rate_, &lfo1Amt_;
    Row &lfo2Shape_, &lfo2Dest_, &lfo2Rate_, &lfo2Amt_;
    PillButton &curveToggle_, &matrixToggle_, &lane1Btn_, &lane2Btn_, &shapePumpBtn_, &shapeWobBtn_, &shapeStepBtn_,
        &shapeGateBtn_;
    CustomCurveEditor& curveEditor_;
    ModMatrixEditor& matrixEditor_;
    Knob &phaserMix_, &chorusMix_, &delayMix_, &reverbMix_;
    Row &phaserRate_, &delayTime_, &reverbDecay_;

    SubView subView_ = SubView::lfos;
    float leftW_ = 0.0f;
    float rightX_ = 0.0f;
    float rightW_ = 0.0f;
    float div1X_ = 0.0f;
    float div2X_ = 0.0f;
};
} // namespace

std::unique_ptr<Panel> makeModFxDeck(Context& context) { return std::make_unique<ModFxDeck>(context); }

} // namespace vl::ui
