// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"
#include "pictures.h"
#include "tl/splice.h"

#include <hba/dsp/curve_ops.h>
#include <hba/kit/controls.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/narrow.h>
#include <hba/kit/page.h>
#include <hba/ui/held_press.h>
#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace tl::ui {

namespace {

using hba::kit::Hotspot;
using hba::kit::TextButton;
using hba::ui::colour::withAlpha;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kHeroY = 48.0f, kHeroH = 286.0f;
constexpr float kCanvasW = 836.0f;
constexpr float kPadX = kMarginX + kCanvasW + 18.0f;
constexpr float kPadW = kMarginX + kStageW - kPadX;
constexpr float kMiniY = 344.0f;
constexpr float kStationLine = 368.0f, kStationH = 40.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Shapes", Focus::shapes},
    {"Splice", Focus::splice},
    {"Traces", Focus::traces},
    {"Time", Focus::time},
    {"Bands", Focus::bands},
    {"Gate", Focus::gate},
    {"Tone", Focus::tone},
    {"Output", Focus::output},
}};

constexpr std::array<const char*, kSlotCount> kMidiHints{{
    "C3",
    "C#3",
    "D3",
    "D#3",
    "E3",
    "F3",
    "F#3",
    "G3",
    "G#3",
    "A3",
    "A#3",
    "B3",
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::shapes:
        return std::string(bankName(ctx.gateLayer, ctx.shapeBank)) + (ctx.paired      ? "  /  Pair"
                                                                      : ctx.gateLayer ? "  /  Gate"
                                                                                      : "  /  Time");
    case Focus::traces:
        return m.format(ParamId::traceHead, m.get(ParamId::traceHead)) + "  /  " +
               std::string(kModSources[kTraceFirst + static_cast<std::size_t>(ctx.traceLane)].tag);
    case Focus::splice:
        return "Pad " + scanLabel(scanPosition(ctx)) + "   " + pct(m.effective(ParamId::spliceAmount)) + "  /  " +
               pct(m.effective(ParamId::spliceGate));
    case Focus::time:
        return hba::kit::choiceName(ctx, static_cast<int>(ParamId::readMode)) + "  " +
               pct(m.effective(ParamId::timeDepth));
    case Focus::bands:
        return m.get(ParamId::multiband) >= 0.5f ? m.format(ParamId::lowSplit, m.effective(ParamId::lowSplit)) + " / " +
                                                       m.format(ParamId::highSplit, m.effective(ParamId::highSplit))
                                                 : std::string("Full  Slip ") + pct(m.effective(ParamId::stereoSlip));
    case Focus::gate:
        if (ctx.gateAxis == 1)
            return "Hit  " + std::to_string(std::lround(m.effective(ParamId::hitLead))) + " / " +
                   std::to_string(std::lround(m.effective(ParamId::hitTail))) + " ms";
        return "Depth  " + pct(m.effective(ParamId::gateDepth));
    case Focus::tone:
        if (m.effective(ParamId::airReturn) > 0.0f)
            return "Air " + pct(m.effective(ParamId::airReturn)) + "   " +
                   m.format(ParamId::airEdge, m.effective(ParamId::airEdge));
        return m.get(ParamId::filterOn) >= 0.5f
                   ? hba::kit::choiceName(ctx, static_cast<int>(ParamId::filterModel)) + "  " +
                         m.format(ParamId::filterCutoff, m.effective(ParamId::filterCutoff))
                   : std::string("Drive ") + pct(m.effective(ParamId::drive));
    case Focus::output:
        return pct(m.effective(ParamId::mix)) + " mix  " +
               m.format(ParamId::outputGain, m.effective(ParamId::outputGain));
    default:
        return {};
    }
}

// Interactive hero Time & Gate curve canvas with live scrolling waveform, beat/swing grid, diagonal freeze guides,
// full breakpoint/tension editing and dual L/R playhead beads.
class SlipCanvas final : public Panel {
  public:
    explicit SlipCanvas(Context& ctx) : Panel(ctx) {
        setName("Time and Gate Canvas");
        gesture_.setValueDivisions(8);
        gesture_.setSnapDivisions(16);
    }

    ~SlipCanvas() override { finishEdit(); }

    void setEditingGate(bool gate) {
        context_.gateLayer = gate;
        if (editingGate_ != gate) {
            finishEdit();
            editingGate_ = gate;
            redraw();
        }
    }

    void applyWholeOp(int op) {
        if (context_.model.slotEditing())
            return;
        const int idx = activeSlotIndex();
        SlotData slot = context_.model.slotData(idx);
        auto& curve = editingGate_ ? slot.gateCurve : slot.timeCurve;
        bool ok = true;
        if (op == 0)
            curve = hba::dsp::curve_ops::invert(curve);
        else if (op == 1)
            ok = hba::dsp::curve_ops::reverse(curve);
        else if (op == 2)
            ok = hba::dsp::curve_ops::mirror(curve);
        else if (op == 3)
            ok = hba::dsp::curve_ops::repeat(curve, 2);
        else if (op == 4)
            curve = editingGate_ ? makeGateMove(GateMove::open) : makeTimeMove(TimeMove::clean);
        if (ok) {
            context_.model.beginSlotEdit();
            context_.model.setSlotData(idx, slot);
            context_.model.endSlotEdit();
            redraw();
        }
    }

    void tick() override {
        if (!isDrawing())
            return;
        cancelStaleEdit();
        setEditingGate(context_.gateLayer);
        const float k = pictureKey(context_);
        if (lastFocus_ != context_.focus || lastPair_ != context_.paired || k != drawnKey_ ||
            editingGate_ != drawnGate_ || context_.model.sounding())
            redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (context_.model.slotEditing())
            return;
        setEditingGate(context_.gateLayer);
        if (e.isRightButton()) {
            openContextMenu(e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        const auto area = plotArea();
        const int idx = activeSlotIndex();
        SlotData slot = context_.model.slotData(idx);
        auto& curve = editingGate_ ? slot.gateCurve : slot.timeCurve;
        const bool free = e.isShiftDown();
        const hba::ui::edit::Reach reach{px(9.0f), px(6.0f), px(3.0f)};
        const bool changed =
            gesture_.press(curve, area, {e.position.x, e.position.y}, e.repeatClickCount(), free, reach);
        if (changed || gesture_.active()) {
            if (!editing_) {
                context_.model.beginSlotEdit();
                editing_ = true;
                editSlot_ = idx;
                editGate_ = editingGate_;
            }
            if (changed)
                context_.model.setSlotData(idx, slot);
            editRevision_ = context_.model.slotsRevision();
            redraw();
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        cancelStaleEdit();
        if (!editing_ || !gesture_.active())
            return;
        SlotData slot = context_.model.slotData(editSlot_);
        auto& curve = editGate_ ? slot.gateCurve : slot.timeCurve;
        if (gesture_.drag(curve, plotArea(), {e.position.x, e.position.y}, e.isShiftDown())) {
            context_.model.setSlotData(editSlot_, slot);
            editRevision_ = context_.model.slotsRevision();
            redraw();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        cancelStaleEdit();
        if (!editing_ || (!e.isCancelled() && e.button_id != visage::kMouseButtonLeft))
            return;
        if (!e.isCancelled()) {
            SlotData slot = context_.model.slotData(editSlot_);
            auto& curve = editGate_ ? slot.gateCurve : slot.timeCurve;
            if (gesture_.release(curve, plotArea(), e.isShiftDown()))
                context_.model.setSlotData(editSlot_, slot);
        }
        finishEdit();
        redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = pictureKey(context_);
        drawnGate_ = editingGate_;
        lastFocus_ = context_.focus;
        lastPair_ = context_.paired;
        const auto& t = context_.theme;
        auto& m = context_.model;
        const auto area = plotArea();

        // Subtle recessed inner canvas frame.
        canvas.setColor(0xff0b0c0eu);
        canvas.roundedRectangle(0.0f, 0.0f, width(), height(), px(6.0f));
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, width(), height(), px(6.0f), 1.0f);

        const int idx = activeSlotIndex();
        const SlotData slot = m.slotData(idx);
        const auto& eng = m.visuals().engine;
        const auto playing =
            m.sounding() && eng.activeSlot != idx ? m.slotData(std::clamp(eng.activeSlot, 0, kSlotCount - 1)) : slot;
        const int lenIdx = playing.cycleOverride >= 0 ? playing.cycleOverride
                                                      : static_cast<int>(std::lround(m.get(ParamId::cycleLen)));
        const double cycQ = effectiveCycleQuarters(lenIdx, static_cast<int>(std::lround(m.get(ParamId::cycleFeel))),
                                                   static_cast<double>(m.effective(ParamId::cycleSpeed)));
        const bool countBeats = cycQ >= 1.0 && cycQ <= 16.0 && std::abs(cycQ - std::round(cycQ)) < 1.0e-6;
        const int beats = countBeats ? static_cast<int>(std::lround(cycQ)) : 4;

        using P = ParamId;
        const ScanView scan(context_);
        const auto splice = scan.apply(spliceFrom([&](P id) { return m.effective(id); }));
        const auto& donor = scan.first;
        const bool multi = m.get(P::multiband) >= 0.5f;
        const bool window = splice.amount > 0.0 || splice.gate > 0.0 || context_.focus == Focus::splice;
        const bool gateVisible = editingGate_ || context_.paired || m.effective(P::gateDepth) > 0.0f;
        const unsigned accent = editingGate_ ? gateColour() : t.accent;
        const auto midY = area.y + area.height * 0.5f;
        const float binW = area.width / static_cast<float>(kWaveBins);
        for (int b = 0; b < kWaveBins; ++b) {
            const auto bin = static_cast<std::size_t>(b);
            const float x = area.x + static_cast<float>(b) * binW;
            const auto u = (static_cast<double>(b) + 0.5) / kWaveBins;
            if (window) {
                const float mask = static_cast<float>(splice.weight(u));
                canvas.setColor(withAlpha(bandColour(2), mask * 0.105f));
                canvas.rectangle(x, area.y, binW, area.height);
                canvas.setColor(withAlpha(bandColour(2), mask * 0.93f));
                canvas.rectangle(x, area.y - px(5), binW, px(2.5f));
            }
            if ((editingGate_ || context_.focus == Focus::gate) && m.sounding() && eng.tapeHit[bin] == 1.0f) {
                canvas.setColor(t.accent);
                canvas.rectangle(x, area.y + area.height - px(7), std::max(px(2), binW * 0.5f), px(7));
            }
            const float input = std::clamp(eng.waveIn[bin], 0.0f, 1.0f) * area.height * 0.47f;
            const float output = std::clamp(eng.waveOut[bin], 0.0f, 1.0f) * area.height * 0.47f;
            const float w = std::max(1.0f, binW - 1.0f);
            if (input > 0.5f) {
                canvas.setColor(t.inkA(0.14f));
                canvas.rectangle(x, midY - input, w, input);
                hline(canvas, x, midY - input, w, 1.0f, t.inkA(0.37f));
            }
            if (output > 0.5f) {
                canvas.setColor(withAlpha(accent, 0.24f));
                canvas.rectangle(x, midY, w, output);
                hline(canvas, x, midY + output, w, 1.0f, withAlpha(accent, 0.72f));
            }
        }

        // 2. Beat grid + horizontal time-offset rows + 0x freeze / 0.5x half-time diagonal guides.
        const int subDiv = beats <= 4 ? beats * 4 : beats * 2;
        for (int s = 0; s <= subDiv; ++s) {
            const float frac = static_cast<float>(s) / static_cast<float>(subDiv);
            const float gx = area.x + frac * area.width;
            const bool major = (subDiv % beats == 0) && (s % (subDiv / beats) == 0);
            vline(canvas, gx, area.y, area.height, 1.0f, t.inkA(major ? 0.14f : 0.055f));
            if (major && s < subDiv) {
                const int beatNum = s / (subDiv / beats) + 1;
                char lbl[8];
                if (countBeats)
                    std::snprintf(lbl, sizeof lbl, "%d", beatNum);
                else
                    std::snprintf(lbl, sizeof lbl, "%d%%", (beatNum - 1) * 25);
                caps(canvas, context_, lbl, gx + px(3.0f), area.y + area.height + px(3.0f), px(12.0f), 0.42f, 8.2f);
            }
        }
        for (int r = 0; r <= 4; ++r) {
            const float frac = static_cast<float>(r) * 0.25f;
            const float gy = area.y + frac * area.height;
            hline(canvas, area.x, gy, area.width, 1.0f, t.inkA(r == 0 || r == 4 ? 0.14f : 0.06f));
        }

        if (area.height > px(100)) {
            caps(canvas, context_, "IN", px(6), midY - px(24), px(12), 0.55f, 8.4f, visage::Font::kRight,
                 area.x - px(10));
            caps(canvas, context_, "OUT", px(6), midY + px(12), px(12), 0.85f, 8.4f, visage::Font::kRight,
                 area.x - px(10), accent);
        }

        // Y-axis subtle legends (adapt to Time offset vs Gate level).
        caps(canvas, context_, editingGate_ ? "100%" : "NOW", px(6.0f), area.y - px(2.0f), px(12.0f), 0.48f, 7.6f,
             visage::Font::kRight, area.x - px(10.0f));
        if (area.height > px(50))
            caps(canvas, context_, editingGate_ ? "50%" : "1/2", px(6.0f), area.y + area.height * 0.5f - px(5.0f),
                 px(12.0f), 0.36f, 7.6f, visage::Font::kRight, area.x - px(10.0f));
        caps(canvas, context_, editingGate_ ? "0%" : "-1 CYC", px(6.0f), area.y + area.height - px(9.0f), px(12.0f),
             0.36f, 7.6f, visage::Font::kRight, area.x - px(10.0f));

        // The handles stay on the saved curve. The bright line is the requested path after modulation,
        // before read-head inertia and gate smoothing. The contour lines divide its travel into eighths.
        constexpr int steps = 512;
        const auto path = [&](auto value, unsigned colour, float thickness, bool contours) {
            std::array<float, steps + 1> values;
            for (int i = 0; i <= steps; ++i) {
                const double phase = std::min(0.99999, static_cast<double>(i) / steps);
                values[static_cast<std::size_t>(i)] = static_cast<float>(value(phase));
            }
            const float anchor = editingGate_ ? 1.0f : 0.0f;
            const auto curve = [&](float layer) {
                visage::Path line;
                for (int i = 0; i <= steps; ++i) {
                    const float y = area.y + area.height * lerp(anchor, values[static_cast<std::size_t>(i)], layer);
                    const float x = area.x + area.width * static_cast<float>(i) / steps;
                    if (i == 0)
                        line.moveTo(x, y);
                    else
                        line.lineTo(x, y);
                }
                return line;
            };
            auto line = curve(1.0f);
            if (contours) {
                const float y0 = area.y + area.height * anchor;
                auto fill = curve(1.0f);
                fill.lineTo(area.x + area.width, y0);
                fill.lineTo(area.x, y0);
                fill.close();
                canvas.setColor(withAlpha(colour, 0.085f));
                canvas.fill(fill, 0, 0, width(), height());
                for (int j = 1; j < 8; ++j) {
                    const float f = static_cast<float>(j) / 8;
                    const auto contour = curve(f);
                    canvas.setColor(withAlpha(colour, 0.05f + 0.16f * f * f));
                    canvas.stroke(contour, 0, 0, width(), height(), 1.0f);
                }
                canvas.setColor(withAlpha(colour, 0.11f));
                canvas.stroke(line, 0, 0, width(), height(), px(7.0f), visage::Path::Join::Round);
            }
            canvas.setColor(colour);
            canvas.stroke(line, 0, 0, width(), height(), std::max(1.0f, px(thickness)), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        };
        const auto& edit = editingGate_ ? slot.gateCurve : slot.timeCurve;
        path([&](double u) { return curveYToDelayNorm(hba::dsp::evaluate(edit, u)); }, t.inkA(0.52f), 1.25f, false);
        const auto trajectory = [&](int band, bool gate, unsigned col, bool primary) {
            constexpr std::array scales{P::lowScale, P::midScale, P::highScale};
            constexpr std::array depths{P::lowTime, P::midTime, P::highTime};
            constexpr std::array gates{P::lowGate, P::midGate, P::highGate};
            const auto i = static_cast<std::size_t>(band);
            const auto scale =
                multi ? static_cast<BandScale>(hba::kit::choiceOf(context_, scales[i])) : BandScale::unity;
            const double depth = multi ? m.effective(depths[i]) : 1.0f;
            const double gateDepth = m.effective(P::gateDepth) * (multi ? m.effective(gates[i]) : 1.0f);
            const double master = m.effective(P::timeDepth), scrub = m.effective(P::scrubOffset);
            path(
                [&](double u) {
                    if (gate)
                        return 1.0 - splice.gain(playing, donor, u, gateDepth, band);
                    return splice.delay(playing, donor, u, cycQ, master, depth, scale, scrub, band) / cycQ;
                },
                col, primary ? 2.2f : 1.35f, primary);
        };
        if (gateVisible && !editingGate_)
            trajectory(1, true, withAlpha(gateColour(), 0.62f), false);
        if (multi) {
            trajectory(0, editingGate_, withAlpha(bandColour(0), 0.78f), false);
            trajectory(2, editingGate_, withAlpha(bandColour(2), 0.82f), false);
        }
        trajectory(1, editingGate_, accent, true);

        // Draw editable handles on the active curve.
        const auto& activeCurve = editingGate_ ? slot.gateCurve : slot.timeCurve;
        const unsigned handleCol = editingGate_ ? gateColour() : t.accent;
        const int nPts = std::min(activeCurve.count, hba::dsp::kMaxCurvePoints);
        for (int i = 0; i < nPts; ++i) {
            const auto pos = hba::ui::edit::pointPos(area, activeCurve.points[static_cast<std::size_t>(i)]);
            const bool moving = gesture_.movingPoint() == i;
            const float r = px(moving ? 5.2f : 3.8f);
            canvas.setColor(0xff0b0c0eu);
            canvas.circle(pos.x - r - px(1.0f), pos.y - r - px(1.0f), (r + px(1.0f)) * 2.0f);
            canvas.setColor(moving ? t.ink : handleCol);
            canvas.circle(pos.x - r, pos.y - r, r * 2.0f);
        }

        // 4. Live playhead scanline & dual L/R read-head beads.
        if (m.sounding()) {
            const float headX = area.x + std::clamp(eng.cyclePhase, 0.0f, 1.0f) * area.width;
            vline(canvas, headX, area.y, area.height, std::max(1.0f, px(1.25f)), withAlpha(t.ink, 0.42f));

            if (context_.focus == Focus::traces && eng.traces.count && eng.traces.delayBeats < cycQ) {
                const float pos = area.x + eng.traces.readPhase * area.width;
                vline(canvas, pos, area.y, area.height * 0.5f, px(1.6f), bandColour(0));
                canvas.setColor(bandColour(0));
                canvas.circle(pos - px(3.5f), midY - px(3.5f), px(7));
            }
            const float beadYL =
                area.y + std::clamp(editingGate_ ? 1.0f - eng.gateGain : eng.readDelayNorm, 0.0f, 1.0f) * area.height;
            const float beadYR = area.y + std::clamp(eng.readDelayNormR, 0.0f, 1.0f) * area.height;
            if (!editingGate_ && std::abs(beadYR - beadYL) > px(1.5f)) {
                canvas.setColor(withAlpha(bandColour(2), 0.78f));
                canvas.circle(headX - px(4.0f), beadYR - px(4.0f), px(8.0f));
            }
            canvas.setColor(withAlpha(accent, 0.28f));
            canvas.circle(headX - px(9.0f), beadYL - px(9.0f), px(18.0f));
            canvas.setColor(t.ink);
            canvas.circle(headX - px(4.2f), beadYL - px(4.2f), px(8.4f));
        }

        const bool compact = area.width < px(610.0f);
        std::string slotTag = "PAD " + std::to_string(idx + 1);
        if (!compact) {
            slotTag += "  ·  " + std::string(slot.name.view());
            if (std::abs(slot.pitchOffsetSt) > 0.05f) {
                char pBuf[24];
                std::snprintf(pBuf, sizeof pBuf, "  ·  %+.0f st", static_cast<double>(slot.pitchOffsetSt));
                slotTag += pBuf;
            }
        }
        slotTag += editingGate_ ? "  /  GATE" : "  /  TIME";
        if (m.sounding() && eng.activeSlot != idx)
            slotTag += "   ·   PLAY " + std::to_string(eng.activeSlot + 1);
        if (window) {
            const auto& pos = scan.position;
            slotTag += "   ·   FROM  " + scanLabel(pos);
            if (!compact) {
                if (blending(pos))
                    slotTag +=
                        "    " + pct(static_cast<float>(1 - pos.mix)) + "  /  " + pct(static_cast<float>(pos.mix));
                else
                    slotTag += "   " + std::string((pos.mix >= 0.995 ? scan.second : scan.first).name.view());
            }
        }
        const float labelW = std::max(0.0f, area.width - px(compact ? 130.0f : 168.0f));
        caps(canvas, context_, hba::kit::fitCaps(context_, slotTag, labelW, 9.4f), area.x, px(3), px(16), 0.8f, 9.4f,
             visage::Font::kLeft, labelW, editingGate_ ? gateColour() : t.ink);

        const float vel = m.sounding() ? eng.platterVelocity : 1.0f;
        const auto readMode = static_cast<ReadMode>(std::clamp(
            static_cast<int>(std::lround(m.effective(ParamId::readMode))), 0, static_cast<int>(ReadMode::freezeGrain)));
        const double elasticPitchSt = std::clamp(static_cast<double>(m.effective(ParamId::pitchShift)) +
                                                     static_cast<double>(playing.pitchOffsetSt),
                                                 -24.0, 24.0);
        char velBuf[48];
        if (readMode == ReadMode::syncPitch || readMode == ReadMode::formant) {
            if (std::abs(vel) < 0.05f)
                std::snprintf(velBuf, sizeof velBuf, "0.00x  %+.1f st", elasticPitchSt);
            else
                std::snprintf(velBuf, sizeof velBuf, "%+.2fx  %+.1f st", static_cast<double>(vel), elasticPitchSt);
        } else if (std::abs(vel) < 0.05f) {
            if (readMode == ReadMode::freezeGrain && std::abs(elasticPitchSt) > 0.05)
                std::snprintf(velBuf, sizeof velBuf, "0.00x  GRAIN %+.0f st", elasticPitchSt);
            else
                std::snprintf(velBuf, sizeof velBuf, "0.00x  FREEZE");
        } else if (vel < 0.0f) {
            std::snprintf(velBuf, sizeof velBuf, "%+.2fx  REV", static_cast<double>(vel));
        } else {
            const double st = 12.0 * std::log2(std::max(0.05, static_cast<double>(vel)));
            std::snprintf(velBuf, sizeof velBuf, "+%.2fx  %+.1f st", static_cast<double>(vel), st);
        }
        if (editingGate_ || !m.sounding())
            std::snprintf(velBuf, sizeof velBuf, "%s  %s", editingGate_ ? "GATE" : "DEPTH",
                          pct(m.effective(editingGate_ ? P::gateDepth : P::timeDepth)).c_str());
        tabular(canvas, context_, velBuf, area.x + area.width - px(176.0f), px(6.0f), px(16.0f), 10.0f, 0.85f,
                Weight::medium, visage::Font::kRight, px(176.0f),
                std::abs(vel - 1.0f) > 0.04f ? t.accent : t.inkA(0.65f));
    }

  private:
    int activeSlotIndex() const {
        return std::clamp(static_cast<int>(std::lround(context_.model.get(ParamId::slot))), 0, kSlotCount - 1);
    }

    hba::ui::edit::Area plotArea() const {
        const float left = px(44.0f);
        const float top = std::min(px(34.0f), height() * 0.33f);
        const float right = px(14.0f);
        const float bottom = std::min(px(20.0f), height() * 0.22f);
        return {left, top, std::max(20.0f, width() - left - right), std::max(20.0f, height() - top - bottom)};
    }

    void cancelStaleEdit() {
        if (editing_ && (editSlot_ != activeSlotIndex() || editGate_ != context_.gateLayer ||
                         editRevision_ != context_.model.slotsRevision()))
            finishEdit();
    }

    void finishEdit() {
        if (editing_) {
            context_.model.endSlotEdit();
            editing_ = false;
            gesture_ = {};
            gesture_.setValueDivisions(8);
            gesture_.setSnapDivisions(16);
            redraw();
        }
    }

    void openContextMenu(visage::Point pos) {
        const int idx = activeSlotIndex();
        SlotData slot = context_.model.slotData(idx);
        auto& curve = editingGate_ ? slot.gateCurve : slot.timeCurve;
        const int hit = hba::ui::edit::pickPoint(curve, plotArea(), {pos.x, pos.y}, px(10.0f));

        visage::PopupMenu menu;
        if (hit >= 0) {
            const auto seg = curve.points[static_cast<std::size_t>(hit)].segment;
            menu.addOption(1, "Line").select(seg == hba::dsp::Segment::line);
            menu.addOption(2, "Smooth").select(seg == hba::dsp::Segment::smooth);
            menu.addOption(3, "Hold").select(seg == hba::dsp::Segment::hold);
            if (curve.count > 1)
                menu.addOption(4, "Delete point");
            menu.addBreak();
        }
        menu.addOption(100, "Browse shapes");
        menu.addBreak();
        visage::PopupMenu pMenu("Slot pitch offset");
        constexpr std::array<int, 7> kPitchOpts{{-12, -7, -5, 0, 5, 7, 12}};
        for (std::size_t pi = 0; pi < kPitchOpts.size(); ++pi) {
            const int st = kPitchOpts[pi];
            const std::string lbl = st == 0 ? "0 st (none)" : (st > 0 ? "+" : "") + std::to_string(st) + " st";
            pMenu.addOption(300 + static_cast<int>(pi), lbl).select(std::lround(slot.pitchOffsetSt) == st);
        }
        menu.addSubMenu(pMenu);

        menu.addBreak();
        menu.addOption(10, "Invert");
        menu.addOption(11, "Reverse");
        menu.addOption(12, "Mirror");
        menu.addOption(13, "Repeat 2x");
        menu.addOption(14, "Reset clean");

        menu.onSelection() += [this, idx, hit, gate = editingGate_, rev = context_.model.slotsRevision()](int id) {
            if (context_.model.slotEditing() || rev != context_.model.slotsRevision() || idx != activeSlotIndex() ||
                gate != context_.gateLayer || gate != editingGate_)
                return;
            constexpr std::array<int, 7> kOpts{{-12, -7, -5, 0, 5, 7, 12}};
            if (id >= 1 && id <= 4 && hit >= 0) {
                SlotData s = context_.model.slotData(idx);
                auto& c = editingGate_ ? s.gateCurve : s.timeCurve;
                if (hit < c.count) {
                    if (id == 1)
                        c.points[static_cast<std::size_t>(hit)].segment = hba::dsp::Segment::line;
                    else if (id == 2)
                        c.points[static_cast<std::size_t>(hit)].segment = hba::dsp::Segment::smooth;
                    else if (id == 3)
                        c.points[static_cast<std::size_t>(hit)].segment = hba::dsp::Segment::hold;
                    else if (id == 4)
                        hba::dsp::removePoint(c, hit);
                    context_.model.beginSlotEdit();
                    context_.model.setSlotData(idx, s);
                    context_.model.endSlotEdit();
                    redraw();
                }
            } else if (id == 100) {
                context_.openStation(Focus::shapes);
            } else if (id >= 300 && id < 300 + static_cast<int>(kOpts.size())) {
                SlotData s = context_.model.slotData(idx);
                s.pitchOffsetSt = static_cast<float>(kOpts[static_cast<std::size_t>(id - 300)]);
                context_.model.beginSlotEdit();
                context_.model.setSlotData(idx, s);
                context_.model.endSlotEdit();
                redraw();
            } else if (id >= 10 && id <= 14) {
                applyWholeOp(id - 10);
            }
        };
        context_.showMenu(menu, *this, pos);
    }

    hba::ui::edit::Gesture gesture_;
    bool editingGate_ = false;
    bool editGate_ = false;
    bool editing_ = false;
    int editSlot_ = 0;
    std::uint64_t editRevision_ = 0;
    float drawnKey_ = -1.0f;
    bool drawnGate_ = false;
    bool lastPair_ = false;
    Focus lastFocus_ = Focus::time;
};

// Interactive 3x4 12-Slot Playable Performance Matrix with live mini sparklines, keyboard grid nav & live pad hold.
class SlotMatrix final : public Panel {
  public:
    explicit SlotMatrix(Context& ctx) : Panel(ctx) {
        setName("Performance Slots");
        setAcceptsKeystrokes(true);
    }
    ~SlotMatrix() override {
        releaseKey();
        releasePad();
    }

    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        if (!focused)
            releaseKey();
        redraw();
    }

    void tick() override {
        if (!isDrawing()) {
            releasePad();
            releaseKey();
            return;
        }
        const float k = matrixKey();
        if (k != drawnKey_)
            redraw();
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = padAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            setCursorStyle(h >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hover_ != -1) {
            hover_ = -1;
            setCursorStyle(visage::MouseCursor::Arrow);
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int p = padAt(e.position.x, e.position.y);
        if (p < 0)
            return;
        if (pressed_ || keyboardSlot_ >= 0)
            return;
        if (e.isRightButton()) {
            openPadMenu(p, e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        // Signal TouchRouter that holding a pad performs audio (do not pop up context menu after 0.5 s).
        hba::ui::HeldPress::sounds = true;
        selectAndPress(p);
    }

    bool keyPress(const visage::KeyEvent& key) override {
        if (pressed_ || key.isMainModifier())
            return false;
        using K = visage::KeyCode;
        const auto code = key.keyCode();
        if (keyboardSlot_ >= 0)
            return code == K::Return;
        if (code != K::Return && code != K::Left && code != K::Right && code != K::Up && code != K::Down)
            return false;
        focusCue_.keyboardUsed();
        auto& m = context_.model;
        const int tracing = hba::kit::choiceOf(context_, ParamId::traceHead) - 2;
        const int cur = context_.tracePads && tracing >= 0 ? tracing : hba::kit::choiceOf(context_, ParamId::slot);
        if (code == K::Return && key.isShiftDown()) {
            if (!key.isRepeat()) {
                const auto r = padRect(cur);
                openPadMenu(cur, {r.x + r.w * 0.5f, r.y + r.h * 0.5f});
            }
            return true;
        }
        if (code == K::Return) {
            if (!key.isRepeat()) {
                if (context_.tracePads) {
                    selectAndPress(cur);
                    releasePad();
                    return true;
                }
                keyboardSlot_ = cur;
                m.pressStagePad(cur, true);
                redraw();
            }
            return true;
        }
        int next = cur;
        if (code == K::Left)
            next = (cur + kSlotCount - 1) % kSlotCount;
        else if (code == K::Right)
            next = (cur + 1) % kSlotCount;
        else if (code == K::Up)
            next = (cur + kSlotCount - columns()) % kSlotCount;
        else if (code == K::Down)
            next = (cur + columns()) % kSlotCount;
        const auto target = context_.tracePads ? ParamId::traceHead : ParamId::slot;
        m.begin(target);
        m.set(target, static_cast<float>(next + (context_.tracePads ? 2 : 0)));
        m.end(target);
        redraw();
        return true;
    }

    bool keyRelease(const visage::KeyEvent& key) override {
        if (keyboardSlot_ < 0 || key.keyCode() != visage::KeyCode::Return)
            return false;
        releaseKey();
        return true;
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!pressed_)
            return;
        const int p = padAt(e.position.x, e.position.y);
        if (p >= 0 && p != pressedSlot_)
            selectAndPress(p);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (pressed_ && (e.isCancelled() || e.button_id == visage::kMouseButtonLeft))
            releasePad();
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = matrixKey();
        const auto& t = context_.theme;
        auto& m = context_.model;
        const auto& eng = m.visuals().engine;
        const int paramSlot = std::clamp(static_cast<int>(std::lround(m.get(ParamId::slot))), 0, kSlotCount - 1);
        const int liveSlot = m.sounding() ? std::clamp(eng.activeSlot, 0, kSlotCount - 1) : paramSlot;
        const int queued = eng.queuedSlot;
        const bool showMidi = m.get(ParamId::midiNotes) >= 0.5f;
        const bool gateOn = m.effective(ParamId::gateDepth) > 0.01f || context_.gateLayer || context_.paired;
        const auto scan = scanPosition(context_);
        const bool borrow = context_.focus == Focus::splice || m.effective(ParamId::spliceAmount) > 0.0f ||
                            m.effective(ParamId::spliceGate) > 0.0f;

        for (int i = 0; i < kSlotCount; ++i) {
            const auto r = padRect(i);
            const bool isSelected = (i == paramSlot);
            const bool isLive = (i == liveSlot) && eng.slotEngaged;
            const bool isQueued = (i == queued);
            const bool isHover = (i == hover_);
            const SlotData s = m.slotData(i);

            // Pad body.
            const unsigned fillCol = isLive       ? withAlpha(t.accent, 0.18f)
                                     : isSelected ? withAlpha(t.accent, 0.11f)
                                     : isHover    ? t.inkA(0.065f)
                                                  : t.inkA(0.028f);
            canvas.setColor(fillCol);
            canvas.roundedRectangle(r.x, r.y, r.w, r.h, px(5.0f));

            const bool tracePad =
                context_.focus == Focus::traces && i + 2 == hba::kit::choiceOf(context_, ParamId::traceHead);
            if (tracePad) {
                hline(canvas, r.x + px(5), r.y + r.h - px(2), r.w - px(10), px(2), bandColour(0));
                if (r.w >= px(74) && !borrow)
                    caps(canvas, context_, "READ", r.x, r.y + px(3), px(11), 1, 7.5f, visage::Font::kCenter, r.w,
                         bandColour(0));
            }
            const unsigned borderCol = isQueued     ? bandColour(0)
                                       : isLive     ? t.accent
                                       : isSelected ? withAlpha(t.accent, 0.65f)
                                                    : t.inkA(isHover ? 0.20f : 0.09f);
            canvas.setColor(borderCol);
            canvas.roundedRectangleBorder(r.x, r.y, r.w, r.h, px(5.0f), isSelected || isLive ? 1.5f : 1.0f);

            // Slot number & optional MIDI key hint.
            char numBuf[12];
            std::snprintf(numBuf, sizeof numBuf, "%d", i + 1);
            caps(canvas, context_, numBuf, r.x + px(6.0f), r.y + px(4.0f), px(10.0f), isSelected ? 0.9f : 0.45f, 7.5f,
                 visage::Font::kLeft, px(18.0f), isSelected ? t.accent : t.ink);
            if (showMidi) {
                caps(canvas, context_, kMidiHints[static_cast<std::size_t>(i)], r.x + r.w - px(28.0f), r.y + px(4.0f),
                     px(10.0f), 0.48f, 7.0f, visage::Font::kRight, px(22.0f));
            }

            const float share = borrow ? static_cast<float>(i == scan.first    ? 1.0 - scan.mix
                                                            : i == scan.second ? scan.mix
                                                                               : 0.0)
                                       : 0.0f;
            if (share > 0.005f) {
                hline(canvas, r.x + px(5), r.y, (r.w - px(10)) * share, std::max(1.5f, px(2)), bandColour(2));
                if (r.w >= px(74.0f))
                    caps(canvas, context_, share >= 0.995f ? "FROM" : pct(share), r.x, r.y + px(3), px(11), 1.0f, 7.5f,
                         visage::Font::kCenter, r.w, bandColour(2));
            }
            const float sx = r.x + px(6.0f);
            const float sy = r.y + px(16.0f);
            const float sw = r.w - px(12.0f);
            const float sh = std::max(8.0f, r.h - px(32.0f));
            visage::Path tPath;
            constexpr int kN = 96;
            for (int k = 0; k <= kN; ++k) {
                const float u = static_cast<float>(k) / static_cast<float>(kN);
                const float yVal = hba::dsp::evaluate(s.timeCurve, static_cast<double>(u < 1.0f ? u : 0.999f));
                const float pxX = sx + u * sw;
                const float pxY = sy + (0.5f * (1.0f - yVal)) * sh;
                if (k == 0)
                    tPath.moveTo(pxX, pxY);
                else
                    tPath.lineTo(pxX, pxY);
            }
            if (gateOn) {
                visage::Path gPath;
                for (int k = 0; k <= kN; ++k) {
                    const float u = static_cast<float>(k) / static_cast<float>(kN);
                    const float yVal = hba::dsp::evaluate(s.gateCurve, static_cast<double>(u < 1.0f ? u : 0.999f));
                    const float pxX = sx + u * sw;
                    const float pxY = sy + (0.5f * (1.0f - yVal)) * sh;
                    if (k == 0)
                        gPath.moveTo(pxX, pxY);
                    else
                        gPath.lineTo(pxX, pxY);
                }
                canvas.setColor(withAlpha(gateColour(), isSelected ? 0.55f : 0.30f));
                canvas.stroke(gPath, 0, 0, width(), height(), 1.0f);
            }
            canvas.setColor(isSelected || isLive ? t.accent
                            : share > 0.005f     ? withAlpha(bandColour(2), 0.5f + 0.5f * share)
                                                 : t.inkA(0.68f));
            canvas.stroke(tPath, 0, 0, width(), height(), std::max(1.1f, px(1.35f)), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);

            // Slot name at bottom of pad.
            caps(canvas, context_, hba::kit::fitCaps(context_, s.name.view(), r.w - px(10.0f), 8.6f), r.x + px(5.0f),
                 r.y + r.h - px(14.0f), px(12.0f), isSelected || isLive ? 1.0f : 0.84f, 8.6f, visage::Font::kCenter,
                 r.w - px(10.0f), isSelected || isLive ? t.ink : t.inkA(0.85f));
        }
        if (focusCue_.visible)
            hba::ui::drawKeyboardFocus(canvas, *this, context_.scale);
    }

  private:
    void releaseKey() {
        if (keyboardSlot_ >= 0) {
            context_.model.pressStagePad(keyboardSlot_, false);
            keyboardSlot_ = -1;
            redraw();
        }
    }

    struct Rect {
        float x, y, w, h;
    };

    int columns() const {
        if (context_.narrow)
            return width() < 6 * 44 + 5 * px(5) + 1 ? 4 : 6;
        if (!context_.touch || height() >= 4 * 44 + 3 * px(5))
            return 3;
        return height() >= 2 * 44 + px(5) ? 6 : 12;
    }

    Rect padRect(int index) const {
        const int kCols = columns();
        const int kRows = kSlotCount / kCols;
        const float gap = px(5.0f);
        const float cellW = (width() - gap * static_cast<float>(kCols - 1)) / static_cast<float>(kCols);
        const float cellH = (height() - gap * static_cast<float>(kRows - 1)) / static_cast<float>(kRows);
        const int col = index % kCols;
        const int row = index / kCols;
        return {static_cast<float>(col) * (cellW + gap), static_cast<float>(row) * (cellH + gap), cellW, cellH};
    }

    int padAt(float x, float y) const {
        for (int i = 0; i < kSlotCount; ++i) {
            const auto r = padRect(i);
            if (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h)
                return i;
        }
        return -1;
    }

    void selectAndPress(int slot) {
        auto& m = context_.model;
        if (!pressed_) {
            reading_ = context_.tracePads;
            m.begin(reading_ ? ParamId::traceHead : ParamId::slot);
            pressed_ = true;
        }
        pressedSlot_ = slot;
        if (reading_)
            m.set(ParamId::traceHead, static_cast<float>(slot + 2));
        else {
            m.set(ParamId::slot, static_cast<float>(slot));
            m.pressStagePad(slot, true);
        }
        redraw();
    }

    void releasePad() {
        if (!pressed_)
            return;
        auto& m = context_.model;
        if (!reading_)
            m.pressStagePad(pressedSlot_, false);
        m.end(reading_ ? ParamId::traceHead : ParamId::slot);
        reading_ = false;
        pressed_ = false;
        pressedSlot_ = -1;
        redraw();
    }

    float matrixKey() {
        auto& m = context_.model;
        const auto& eng = m.visuals().engine;
        Key k;
        k(context_.gateLayer ? 1 : 0)(context_.paired ? 1 : 0)(static_cast<int>(context_.focus))(
            m.get(ParamId::spliceSlot));
        k(m.effective(ParamId::spliceAmount))(m.effective(ParamId::spliceGate))(m.effective(ParamId::padScan));
        k(m.get(ParamId::traceHead))(context_.tracePads ? 1 : 0);
        k(m.get(ParamId::slot))(m.get(ParamId::midiNotes))(m.effective(ParamId::gateDepth));
        k(static_cast<int>(m.slotsRevision() & 0xFFFFu));
        k(m.sounding() ? 1 : 0)(eng.activeSlot)(eng.queuedSlot)(eng.slotEngaged ? 1 : 0)(hover_);
        return k.asFloat();
    }

    void openPadMenu(int slot, visage::Point pos) {
        const SlotData cur = context_.model.slotData(slot);
        visage::PopupMenu menu;
        menu.addOption(100, "Start Pad Scan here");
        menu.addOption(101, "Edit shapes on this pad");
        menu.addOption(102, "Read traces from this pad");
        menu.addBreak();
        visage::PopupMenu pMenu("Slot pitch offset");
        constexpr std::array<int, 7> kPitchOpts{{-12, -7, -5, 0, 5, 7, 12}};
        for (std::size_t pi = 0; pi < kPitchOpts.size(); ++pi) {
            const int st = kPitchOpts[pi];
            const std::string lbl = st == 0 ? "0 st (none)" : (st > 0 ? "+" : "") + std::to_string(st) + " st";
            pMenu.addOption(300 + static_cast<int>(pi), lbl).select(std::lround(cur.pitchOffsetSt) == st);
        }
        menu.addSubMenu(pMenu);

        menu.addBreak();
        menu.addOption(1, "Reset slot to Clean");
        menu.onSelection() += [this, slot, rev = context_.model.slotsRevision()](int id) {
            if (pressed_ || context_.model.slotEditing() || rev != context_.model.slotsRevision())
                return;
            constexpr std::array<int, 7> kOpts{{-12, -7, -5, 0, 5, 7, 12}};
            if (id == 1)
                context_.model.resetSlotClean(slot);
            else if (id == 102) {
                auto& model = context_.model;
                if (hba::kit::choiceOf(context_, ParamId::traceHead) != slot + 2) {
                    model.begin(ParamId::traceHead);
                    model.set(ParamId::traceHead, static_cast<float>(slot + 2));
                    model.end(ParamId::traceHead);
                }
                context_.openStation(Focus::traces);
            } else if (id == 100 || id == 101) {
                const auto param = id == 100 ? ParamId::spliceSlot : ParamId::slot;
                auto& m = context_.model;
                if (hba::kit::choiceOf(context_, param) != slot) {
                    m.begin(param);
                    m.set(param, static_cast<float>(slot));
                    m.end(param);
                }
                context_.openStation(id == 100 ? Focus::splice : Focus::shapes);
            } else if (id >= 300 && id < 300 + static_cast<int>(kOpts.size())) {
                SlotData s = context_.model.slotData(slot);
                s.pitchOffsetSt = static_cast<float>(kOpts[static_cast<std::size_t>(id - 300)]);
                context_.model.beginSlotEdit();
                context_.model.setSlotData(slot, s);
                context_.model.endSlotEdit();
            }
            redraw();
        };
        context_.showMenu(menu, *this, pos);
    }

    hba::ui::FocusVisibility focusCue_;
    int keyboardSlot_ = -1;
    bool pressed_ = false, reading_ = false;
    int pressedSlot_ = -1;
    int hover_ = -1;
    float drawnKey_ = -1.0f;
};

class Stage final : public Panel, public hba::kit::NarrowStage {
  public:
    explicit Stage(Context& ctx) : Panel(ctx) {
        setName("Stage");
        readRow_ = &add<hba::kit::TokenRow>(ctx, ParamId::readMode, 11.5f, 13.0f, 24.0f);

        editTimeBtn_ = &add<TextButton>(
            ctx, "TIME",
            [this] {
                context_.paired = false;
                canvas_->setEditingGate(false);
                syncButtons();
            },
            9.2f);
        editTimeBtn_->setLook(TextButton::Look::primary);
        editGateBtn_ = &add<TextButton>(
            ctx, "GATE",
            [this] {
                context_.paired = false;
                canvas_->setEditingGate(true);
                syncButtons();
            },
            9.2f);
        editGateBtn_->setLook(TextButton::Look::framed);

        movesBtn_ = &add<TextButton>(ctx, "EDIT", [this] { openMovesMenu(); }, 10.0f);
        movesBtn_->setMenu(true);
        movesBtn_->setLook(TextButton::Look::framed);

        sources_ = &add<hba::kit::SourceStrip>(
            ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                  static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                  static_cast<int>(ModSource::env), static_cast<int>(ModSource::tapeHit),
                                  static_cast<int>(ModSource::platter), static_cast<int>(ModSource::window),
                                  static_cast<int>(ModSource::brake), static_cast<int>(ModSource::key),
                                  static_cast<int>(ModSource::bend), static_cast<int>(ModSource::wheel),
                                  static_cast<int>(ModSource::slide), static_cast<int>(ModSource::pressure),
                                  hba::kit::kNoSource});

        linkButton_ = &add<TextButton>(ctx, "Links", [&ctx] { ctx.links = !ctx.links; });
        linkButton_->setLook(TextButton::Look::framed);
        links_ = makeLinks(ctx);
        addChild(links_.get());
        canvas_ = &add<SlipCanvas>(ctx);
        slots_ = &add<SlotMatrix>(ctx);

        playRow_ = &add<hba::kit::TokenRow>(ctx, ParamId::playMode, 10.8f, 10.0f, 22.0f);
        midiBtn_ = &add<TextButton>(
            ctx, "MIDI",
            [this] {
                auto& m = context_.model;
                const bool on = m.get(ParamId::midiNotes) < 0.5f;
                m.begin(ParamId::midiNotes);
                m.set(ParamId::midiNotes, on ? 1.0f : 0.0f);
                m.end(ParamId::midiNotes);
                syncButtons();
            },
            9.0f);
        midiBtn_->setLook(TextButton::Look::framed);

        for (std::size_t i = 0; i < kStations.size(); ++i) {
            const auto st = kStations[i];
            touchTabs_[i] = &add<TextButton>(ctx, st.name, [&ctx, st] { ctx.openStation(st.focus); }, 10.0f);
            stations_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, st] {
                    return std::string(st.name) + " page" + (ctx.focus == st.focus ? ", open" : "") + ", " +
                           stationValue(ctx, st.focus);
                },
                [&ctx, st] { ctx.openStation(st.focus); }));
            stations_.back()->setRow(&stations_);
        }
    }

    float rowHeight() const { return std::max(48.0f, px(48.0f)); }
    bool wrapTabs() const { return context_.narrow && width() < 8 * 44; }
    float stationsHeight() const override { return (wrapTabs() ? 3.0f : 2.0f) * rowHeight(); }
    std::optional<hba::kit::NarrowPicture> narrowPicture(float w) const override {
        if (context_.focus != Focus::traces && context_.focus != Focus::shapes)
            return std::nullopt;
        const float h = w < 6 * 44 + 5 * px(5) + 1 ? 3 * 46 + 2 * px(5) : 2 * 46 + px(5);
        return hba::kit::NarrowPicture{"Pads", {h, h}};
    }
    float sourcesHeight(float w) override { return rowHeight() * static_cast<float>(sources_->rowsIn(w)); }

    void placeNarrow(visage::Bounds stations, std::optional<visage::Bounds> picture,
                     std::optional<visage::Bounds> sources) override {
        canvas_->setVisible(false);
        slots_->setVisible(picture.has_value());
        if (picture)
            slots_->setBounds(picture->x(), picture->y(), picture->width(), picture->height());
        readRow_->setVisible(false);
        playRow_->setVisible(false);
        sources_->setVisible(sources.has_value());
        if (sources)
            sources_->setBounds(sources->x(), sources->y(), sources->width(), sources->height());
        touchButtons(stations.x(), stations.y(), stations.width(), false);
    }

    void touchButtons(float x, float y, float w, bool showCanvasButtons = true) {
        const float row = rowHeight();
        if (showCanvasButtons) {
            std::array<TextButton*, 5> topBtns{editTimeBtn_, editGateBtn_, movesBtn_, midiBtn_, linkButton_};
            const float slotW = w / static_cast<float>(topBtns.size());
            for (std::size_t i = 0; i < topBtns.size(); ++i) {
                topBtns[i]->setVisible(true);
                topBtns[i]->setBounds(x + static_cast<float>(i) * slotW + 1.0f, y + 1.0f, slotW - 2.0f, row - 2.0f);
            }
        } else {
            editTimeBtn_->setVisible(false);
            editGateBtn_->setVisible(false);
            std::array<TextButton*, 3> topBtns{linkButton_, movesBtn_, midiBtn_};
            const float slotW = w / static_cast<float>(topBtns.size());
            for (std::size_t i = 0; i < topBtns.size(); ++i) {
                topBtns[i]->setVisible(!context_.links || i == 0);
                topBtns[i]->setBounds(x + static_cast<float>(i) * slotW + 1.0f, y + 1.0f, slotW - 2.0f, row - 2.0f);
            }
            if (context_.links) {
                linkButton_->setBounds(x + 1, y + 1, 48, row - 2);
                links_->setBounds(x + 52, y + 1, w - 54, row - 2);
            }
        }
        y += row;
        const std::size_t cols = wrapTabs() ? 4 : touchTabs_.size();
        const float tabW = w / static_cast<float>(cols);
        for (std::size_t i = 0; i < touchTabs_.size(); ++i)
            touchTabs_[i]->setBounds(x + static_cast<float>(i % cols) * tabW,
                                     y + static_cast<float>(i / cols) * row + 1.0f, tabW, row - 2.0f);
    }

    void touchLayout(float w) {
        const float margin = std::max(14.0f, px(12.0f));
        const float inner = w - 2.0f * margin;
        float y = px(4.0f);
        const float row = rowHeight();
        const float sourceW = std::min(sources_->touchWidth() + 8.0f, inner);
        const float readW = std::max(140.0f, inner - sourceW - 8.0f);
        const bool singleRow = (sources_->rowsIn(sourceW) == 1) && (readRow_->preferredHeight(readW) <= row + 2.0f);
        if (singleRow) {
            readRow_->setBounds(margin, y, readW, row);
            sources_->setBounds(margin + inner - sourceW, y, sourceW, row);
            y += row + 4.0f;
        } else {
            const float sourceH = sourcesHeight(sourceW);
            const float readH = std::max(row, readRow_->preferredHeight(readW));
            readRow_->setBounds(margin, y, readW, readH);
            sources_->setBounds(margin + inner - sourceW, y, sourceW, sourceH);
            y += std::max(readH, sourceH) + 4.0f;
        }
        const float btnsY = std::max(y, height() - stationsHeight() - 2.0f);
        const float bodyH = std::max(0.0f, btnsY - y - 4.0f);
        const bool showBody = bodyH >= 48.0f;
        canvas_->setVisible(showBody);
        slots_->setVisible(showBody);
        if (showBody) {
            const int cols = bodyH >= 4 * 44 + 3 * px(5) ? 3 : bodyH >= 2 * 44 + px(5) ? 6 : 12;
            const float cW =
                inner - std::max(inner * 0.32f, static_cast<float>(cols) * std::max(44.0f + px(5), inner * 0.052f));
            canvas_->setBounds(margin, y, cW - 8.0f, bodyH);
            slots_->setBounds(margin + cW, y, inner - cW, bodyH);
        }
        playRow_->setVisible(false);
        touchButtons(margin, btnsY, inner);
    }

    void resized() override {
        for (std::size_t i = 0; i < stations_.size(); ++i) {
            stations_[i]->setVisible(!context_.touch);
            touchTabs_[i]->setVisible(context_.touch);
        }
        linked_ = context_.links;
        linkButton_->setLabel(linked_ ? (context_.narrow ? "Done" : "Sources") : "Links");
        linkButton_->setActive(linked_);
        links_->setVisible(linked_);
        if (context_.narrow) {
            touchButtons(0, 0, width(), false);
            return;
        }
        canvas_->setVisible(true);
        slots_->setVisible(true);
        readRow_->setVisible(true);
        sources_->setVisible(!linked_);
        editTimeBtn_->setVisible(true);
        editGateBtn_->setVisible(true);
        movesBtn_->setVisible(true);
        midiBtn_->setVisible(true);

        if (context_.touch) {
            touchLayout(width());
            links_->setBounds(sources_->bounds());
            return;
        }
        playRow_->setVisible(true);
        readRow_->setBounds(px(kMarginX), px(12.0f), px(312.0f), px(24.0f));
        editTimeBtn_->setBounds(px(kMarginX + 324.0f), px(12.0f), px(52.0f), px(24.0f));
        editGateBtn_->setBounds(px(kMarginX + 380.0f), px(12.0f), px(52.0f), px(24.0f));
        movesBtn_->setBounds(px(kMarginX + 436.0f), px(12.0f), px(64.0f), px(24.0f));
        linkButton_->setBounds(px(576), px(10), px(64), px(28));
        links_->setBounds(px(648), px(10), px(572), px(28));
        sources_->setBounds(px(643), px(12.0f), px(577), px(26.0f));

        canvas_->setBounds(px(kMarginX), px(kHeroY), px(kCanvasW), px(kHeroH));
        playRow_->setBounds(px(kPadX), px(kHeroY), px(kPadW - 54.0f), px(22.0f));
        midiBtn_->setBounds(px(kPadX + kPadW - 48.0f), px(kHeroY), px(48.0f), px(22.0f));
        slots_->setBounds(px(kPadX), px(kHeroY + 28.0f), px(kPadW), px(kHeroH - 28.0f));

        const float colW = px(kStageW / static_cast<float>(kStations.size()));
        for (std::size_t i = 0; i < stations_.size(); ++i)
            stations_[i]->setBounds(px(kMarginX) + static_cast<float>(i) * colW, px(kMiniY - 4.0f), colW,
                                    px(kStationLine + kStationH - kMiniY + 4.0f));
    }

    void tick() override {
        if (!isDrawing())
            return;
        if (linked_ != context_.links)
            resized();
        followDrag();
        const auto link = linked_ ? context_.targets(context_.selectedSource) : Context::Targets{};
        if (link.dest != linkedDest_) {
            linkedDest_ = link.dest;
            linkedGroup_ = link.dest < 0 ? std::string_view{} : context_.model.destGroup(link.dest);
            linkedName_ = link.dest < 0 ? std::string{} : context_.model.destName(link.dest);
            redraw();
        }
        const float k = drawKey();
        if (k != syncedKey_) {
            syncedKey_ = k;
            syncButtons();
            for (std::size_t i = 0; i < touchTabs_.size(); ++i)
                touchTabs_[i]->setActive(context_.focus == kStations[i].focus);
            for (auto* st : stations_)
                st->sync();
        }
        bool moving = false;
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == (context_.dragSource ? dragTab_ : hover_) ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.06f) || moving;
        }
        if (moving || k != drawnKey_ || context_.model.sounding())
            redraw();
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = stationAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            setCursorStyle(h >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hover_ != -1) {
            hover_ = -1;
            setCursorStyle(visage::MouseCursor::Arrow);
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const int st = stationAt(e.position.x, e.position.y);
        if (st >= 0)
            context_.openStation(kStations[static_cast<std::size_t>(st)].focus);
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = drawKey();
        const auto& t = context_.theme;
        canvas.setColor(t.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        if (context_.touch)
            return;
        drawStations(canvas);
    }

  private:
    void followDrag() {
        int over = -1;
        // A finger on a tile is cancelled when that tile's page closes. Only carry between pages from the stage.
        const bool fromStage = context_.dragFrom.y < touchTabs_.front()->positionInWindow().y;
        if (context_.dragSource > 0 && (!context_.touch || fromStage)) {
            context_.finishLinkDepth();
            for (std::size_t i = 0; i < kStations.size(); ++i) {
                const visage::Frame* tab = context_.touch ? static_cast<visage::Frame*>(touchTabs_[i])
                                                          : static_cast<visage::Frame*>(stations_[i]);
                const auto local = context_.dragAt - tab->positionInWindow();
                if (local.x >= 0 && local.y >= 0 && local.x < tab->width() && local.y < tab->height()) {
                    over = static_cast<int>(i);
                    break;
                }
            }
        }
        if (over != dragTab_) {
            dragTab_ = over;
            dragTime_ = 0;
        }
        if (over < 0 || dragTime_ >= 0.3f)
            return;
        dragTime_ += context_.dt;
        if (dragTime_ >= 0.3f) {
            context_.dropTarget = -1;
            context_.openStation(kStations[static_cast<std::size_t>(over)].focus);
        }
    }

    void syncButtons() {
        const bool gate = context_.gateLayer;
        editTimeBtn_->setLook(!gate ? TextButton::Look::primary : TextButton::Look::framed);
        editTimeBtn_->setActive(!gate);
        editGateBtn_->setLook(gate ? TextButton::Look::primary : TextButton::Look::framed);
        editGateBtn_->setActive(gate);
        const bool midiOn = context_.model.get(ParamId::midiNotes) >= 0.5f;
        midiBtn_->setLook(midiOn ? TextButton::Look::primary : TextButton::Look::framed);
        midiBtn_->setActive(midiOn);
    }

    void openMovesMenu() {
        visage::PopupMenu menu;
        menu.addOption(1, "Browse shapes");
        menu.addBreak();
        menu.addOption(10, "Invert curve");
        menu.addOption(11, "Reverse curve");
        menu.addOption(12, "Mirror palindrome");
        menu.addOption(13, "Repeat 2x");
        menu.addOption(14, "Reset clean");

        menu.onSelection() += [this, idx = hba::kit::choiceOf(context_, ParamId::slot), gate = context_.gateLayer,
                               rev = context_.model.slotsRevision()](int id) {
            if (context_.model.slotEditing() || rev != context_.model.slotsRevision() ||
                idx != hba::kit::choiceOf(context_, ParamId::slot) || gate != context_.gateLayer)
                return;
            if (id == 1)
                context_.openStation(Focus::shapes);
            else if (id >= 10 && id <= 14)
                canvas_->applyWholeOp(id - 10);
            canvas_->redraw();
            slots_->redraw();
        };
        context_.showMenu(menu, *movesBtn_);
    }

    float drawKey() {
        Key k;
        k(static_cast<int>(context_.focus))(pictureKey(context_));
        k(context_.traceLane)(context_.model.get(ParamId::traceHead));
        k(context_.gateLayer ? 1 : 0)(context_.paired ? 1 : 0)(context_.shapeBank);
        return k.asFloat();
    }

    int stationAt(float x, float y) const {
        if (context_.touch || y < px(kMiniY - 4.0f) || y > px(kStationLine + kStationH))
            return -1;
        const float colW = px(kStageW / static_cast<float>(kStations.size()));
        const int i = static_cast<int>(std::floor((x - px(kMarginX)) / colW));
        return i >= 0 && i < kStationCount ? i : -1;
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float colW = px(kStageW / static_cast<float>(kStations.size()));
        hline(canvas, px(kMarginX), px(kStationLine), px(kStageW), 1.0f, t.inkA(0.08f));

        for (std::size_t i = 0; i < kStations.size(); ++i) {
            const auto st = kStations[i];
            const bool on = context_.focus == st.focus;
            const float x = px(kMarginX) + static_cast<float>(i) * colW;
            const bool linked = linked_ && linkedGroup_ == st.name;
            const float lift = std::max(on ? 1.0f : 0.0f, glow_[i].value * 0.65f);
            if (on)
                hline(canvas, x, px(kStationLine), colW - px(24.0f), std::max(1.5f, px(2.0f)), t.accent);
            else if (glow_[i].value > 0.02f)
                hline(canvas, x, px(kStationLine), colW - px(24.0f), 1.0f, t.inkA(0.28f * glow_[i].value));

            caps(canvas, context_, st.name, x, px(kStationLine + 9.0f), px(14.0f), 0.56f + 0.44f * lift, 9.6f,
                 visage::Font::kLeft, colW - px(24.0f), on ? t.accent : t.ink);
            const auto value = linked ? linkedName_ : stationValue(context_, st.focus);
            text(canvas, context_, hba::kit::fitText(context_, value, colW - px(24), 9.6f), x, px(kStationLine + 24.0f),
                 colW - px(24.0f), px(14.0f), 9.6f, linked ? 1.0f : 0.46f + 0.28f * lift, Weight::regular,
                 visage::Font::kLeft, linked ? t.accent : t.ink);
        }
    }

    hba::kit::TokenRow* readRow_ = nullptr;
    hba::kit::TokenRow* playRow_ = nullptr;
    TextButton* editTimeBtn_ = nullptr;
    TextButton* editGateBtn_ = nullptr;
    TextButton* movesBtn_ = nullptr;
    TextButton* midiBtn_ = nullptr;
    int linkedDest_ = -1;
    std::string_view linkedGroup_;
    std::string linkedName_;
    int dragTab_ = -1;
    float dragTime_ = 0;
    bool linked_ = false;
    TextButton* linkButton_ = nullptr;
    std::unique_ptr<Panel> links_;
    hba::kit::SourceStrip* sources_ = nullptr;
    SlipCanvas* canvas_ = nullptr;
    SlotMatrix* slots_ = nullptr;
    std::array<TextButton*, kStationCount> touchTabs_{};
    std::vector<Hotspot*> stations_;
    std::array<Smooth, kStationCount> glow_{};
    int hover_ = -1;
    float drawnKey_ = -1.0f;
    float syncedKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace tl::ui
