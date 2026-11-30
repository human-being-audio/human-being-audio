// SPDX-License-Identifier: AGPL-3.0-or-later
// Motion editors: the drawable LFO curve and the eight-route matrix.
#include "panels.h"

#include <hba/dsp/curve.h>
#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace vl::ui {

namespace {

hba::dsp::Curve presetCurve(int which) {
    using hba::dsp::addPoint;
    using hba::dsp::Segment;
    hba::dsp::Curve c{};
    switch (which) {
    case 0: // Pump
        addPoint(c, {0.0f, -0.85f, -0.45f, Segment::line});
        addPoint(c, {0.22f, 1.0f, 0.35f, Segment::line});
        addPoint(c, {0.58f, -0.15f, -0.35f, Segment::line});
        addPoint(c, {0.78f, 0.72f, 0.45f, Segment::line});
        break;
    case 1: // Wob
        addPoint(c, {0.0f, -1.0f, 0.0f, Segment::smooth});
        addPoint(c, {0.25f, 1.0f, 0.0f, Segment::smooth});
        addPoint(c, {0.50f, -1.0f, 0.0f, Segment::smooth});
        addPoint(c, {0.75f, 0.65f, 0.0f, Segment::smooth});
        break;
    case 2: // Step
        addPoint(c, {0.0f, 0.95f, 0.40f, Segment::line});
        addPoint(c, {0.31f, -0.90f, 0.0f, Segment::hold});
        addPoint(c, {0.375f, 0.78f, 0.45f, Segment::line});
        addPoint(c, {0.68f, -0.90f, 0.0f, Segment::hold});
        addPoint(c, {0.75f, 0.55f, 0.35f, Segment::line});
        break;
    default: // Gate
        addPoint(c, {0.0f, 1.0f, 0.0f, Segment::hold});
        addPoint(c, {0.18f, -1.0f, 0.0f, Segment::hold});
        addPoint(c, {0.25f, 0.85f, 0.0f, Segment::hold});
        addPoint(c, {0.43f, -1.0f, 0.0f, Segment::hold});
        addPoint(c, {0.50f, 1.0f, 0.0f, Segment::hold});
        addPoint(c, {0.68f, -1.0f, 0.0f, Segment::hold});
        addPoint(c, {0.75f, 0.72f, 0.0f, Segment::hold});
        addPoint(c, {0.90f, -1.0f, 0.0f, Segment::hold});
        break;
    }
    return c;
}

class CurveEditor final : public Panel {
  public:
    CurveEditor(Context& ctx, int lane)
        : Panel(ctx), lane_(std::clamp(lane, 0, kLfoLaneCount - 1)),
          shapes_(add<TabRow>(
              ctx, std::vector<std::string>{"Pump", "Wob", "Step", "Gate"}, [] { return -1; },
              [this](int i) { applyQuick(i); }, 11.5f, 14.0f)) {
        shapes_.setRightAligned(true);
    }

    void resized() override { shapes_.setBounds(width() - px(190.0f), 0.0f, px(190.0f), px(20.0f)); }

    void tick() override {
        if (!isVisible())
            return;
        // Repaint only when the playhead, the shape or the curve itself has changed.
        const auto& tel = context_.model.visuals();
        const hba::dsp::Curve curve = activeCurve();
        float key = (lane_ == 0 ? tel.lfo1Phase : tel.lfo2Phase) * 977.0f + context_.model.get(shapeId()) * 13.0f +
                    static_cast<float>(curve.count) * 101.0f + static_cast<float>(gesture_.movingPoint());
        for (int i = 0; i < std::clamp(curve.count, 0, hba::dsp::kMaxCurvePoints); ++i) {
            const auto& pt = curve.points[static_cast<std::size_t>(i)];
            key += (pt.x * 3.1f + pt.y * 7.7f + pt.tension * 1.9f) * static_cast<float>(i + 1);
        }
        if (key != drawnKey_) {
            drawnKey_ = key;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto area = plotArea();
        const auto inner = innerArea(area);
        const float line = std::max(1.0f, px(0.7f));
        const int shape = static_cast<int>(std::lround(context_.model.get(shapeId())));
        const bool custom = isLfoCustom(shape);

        // The narrow layout has room for one caption only; the hint moves into the plot.
        const bool roomy = width() > px(430.0f);
        caps(canvas, context_, custom || !roomy ? "CURVE" : "CURVE  \xc2\xb7  DRAW TO USE IT", 0.0f, px(2.0f),
             px(12.0f), 0.5f);
        if (roomy)
            caps(canvas, context_, "START FROM", width() - px(190.0f) - px(96.0f), px(2.0f), px(12.0f), 0.4f, 8.5f,
                 visage::Font::kRight, px(90.0f));
        else if (!custom)
            text(canvas, context_, "Draw to use it", area.x + px(6.0f), area.y + area.height - px(17.0f), px(120.0f),
                 px(13.0f), 10.0f, 0.36f);

        for (int k = 0; k <= 16; ++k) {
            const bool beat = k % 4 == 0;
            vline(canvas, area.x + area.width * static_cast<float>(k) / 16.0f, area.y, area.height, line,
                  colour::inkA(beat ? 0.16f : 0.06f));
        }
        hline(canvas, area.x, area.y + area.height * 0.5f, area.width, line, colour::inkA(0.12f));
        hline(canvas, area.x, area.y + area.height, area.width, line, colour::inkA(0.25f));
        for (int k = 0; k < 4; ++k)
            text(canvas, context_, std::to_string(k + 1), area.x + area.width * static_cast<float>(k) / 4.0f + px(5.0f),
                 area.y + px(2.0f), px(20.0f), px(12.0f), 8.5f, 0.4f);

        const hba::dsp::Curve curve = activeCurve();
        visage::Path path;
        constexpr int kSamples = 160;
        for (int i = 0; i <= kSamples; ++i) {
            const float ph = static_cast<float>(i) / static_cast<float>(kSamples);
            const float x = hba::ui::edit::toX(inner, ph);
            const float y = hba::ui::edit::toY(inner, hba::dsp::evaluate(curve, static_cast<double>(ph)));
            if (i == 0)
                path.moveTo(x, y);
            else
                path.lineTo(x, y);
        }
        visage::Path fill = path;
        fill.lineTo(inner.x + inner.width, area.y + area.height);
        fill.lineTo(inner.x, area.y + area.height);
        fill.close();
        const float presence = custom ? 1.0f : 0.45f;
        canvas.setColor(visage::Brush::linear(colour::inkA(0.085f * presence), colour::inkA(0.01f), {0.0f, area.y},
                                              {0.0f, area.y + area.height}));
        canvas.fill(fill, 0.0f, 0.0f, width(), height());
        canvas.setColor(colour::inkA(presence));
        canvas.stroke(path, 0.0f, 0.0f, width(), height(), px(1.5f));

        const int n = std::clamp(curve.count, 0, hba::dsp::kMaxCurvePoints);
        for (int i = 0; i < n; ++i) {
            const auto& pt = curve.points[static_cast<std::size_t>(i)];
            const float hx = hba::ui::edit::toX(inner, pt.x), hy = hba::ui::edit::toY(inner, pt.y);
            const bool moving = gesture_.movingPoint() == i;
            const float r = px(moving ? 5.0f : 3.4f);
            canvas.setColor(moving ? colour::ink : colour::bg);
            canvas.circle(hx - r, hy - r, 2.0f * r);
            canvas.setColor(colour::inkA(presence));
            canvas.ring(hx - r, hy - r, 2.0f * r, px(1.3f));
        }

        // Live playhead
        const auto& tel = context_.model.visuals();
        const float ph = std::clamp(lane_ == 0 ? tel.lfo1Phase : tel.lfo2Phase, 0.0f, 1.0f);
        const float xp = hba::ui::edit::toX(inner, ph);
        vline(canvas, xp, area.y - px(3.0f), area.height + px(3.0f), px(1.4f), colour::accent);
        canvas.setColor(colour::accent);
        canvas.triangle(xp - px(4.0f), area.y - px(5.0f), xp + px(4.0f), area.y - px(5.0f), xp, area.y);
        if (custom) {
            const float yp = hba::ui::edit::toY(inner, hba::dsp::evaluate(curve, static_cast<double>(ph)));
            const float d = px(6.0f);
            canvas.circle(xp - d * 0.5f, yp - d * 0.5f, d);
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const auto inner = innerArea(plotArea());
        editCurve_ = context_.model.customLfoCurve(lane_);
        const hba::ui::edit::Reach reach{px(9.0f), px(6.0f), px(3.0f)};
        if (gesture_.press(editCurve_, inner, {e.position.x, e.position.y}, e.repeat_click_count, e.isShiftDown(),
                           reach)) {
            context_.model.beginCurveEdit();
            useCustom();
            context_.model.setCustomLfoCurve(lane_, editCurve_);
            redraw();
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!gesture_.active())
            return;
        if (gesture_.drag(editCurve_, innerArea(plotArea()), {e.position.x, e.position.y}, e.isShiftDown())) {
            context_.model.setCustomLfoCurve(lane_, editCurve_);
            redraw();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!gesture_.active())
            return;
        if (gesture_.release(editCurve_, innerArea(plotArea()), e.isShiftDown()))
            context_.model.setCustomLfoCurve(lane_, editCurve_);
        redraw();
    }

  private:
    ParamId shapeId() const { return lane_ == 0 ? ParamId::lfo1Shape : ParamId::lfo2Shape; }

    // Switches the lane to its drawn shape as part of the curve edit already begun, so one Undo
    // takes back both the curve and the switch.
    void useCustom() {
        const int shape = static_cast<int>(std::lround(context_.model.get(shapeId())));
        if (!isLfoCustom(shape)) {
            context_.model.beginJoined(shapeId());
            context_.model.set(shapeId(), static_cast<float>(LfoShape::syncCustom));
            context_.model.end(shapeId());
        }
    }

    void applyQuick(int which) {
        context_.model.setCustomLfoCurveSingleStep(lane_, presetCurve(which));
        useCustom();
        redraw();
    }

    hba::dsp::Curve activeCurve() const {
        return gesture_.active() ? editCurve_ : context_.model.customLfoCurve(lane_);
    }

    hba::ui::edit::Area plotArea() const {
        const float top = px(26.0f);
        return {0.0f, top, std::max(40.0f, width()), std::max(36.0f, height() - top - px(2.0f))};
    }

    hba::ui::edit::Area innerArea(const hba::ui::edit::Area& a) const {
        const float pad = px(6.0f);
        return {a.x + pad, a.y + pad, std::max(10.0f, a.width - 2.0f * pad), std::max(10.0f, a.height - 2.0f * pad)};
    }

    int lane_;
    TabRow& shapes_;
    hba::ui::edit::Gesture gesture_{};
    hba::dsp::Curve editCurve_{};
    float drawnKey_ = -1.0f;
};

// Eight routes in two columns: source, destination, a bipolar amount you drag.
class MatrixEditor final : public Panel {
  public:
    explicit MatrixEditor(Context& ctx) : Panel(ctx) {}

    void tick() override {
        bool moving = !primed_, anyLive = false;
        for (int i = 0; i < kModSlotCount; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            const ModSlot slot = context_.model.modSlot(i);
            shown_[idx].target = slot.source == ModSource::off ? 0.0f : slot.amount;
            if (!primed_)
                shown_[idx].snap(shown_[idx].target);
            if (dragSlot_ == i)
                shown_[idx].snap(shown_[idx].target);
            moving = shown_[idx].step(context_.dt, 0.22f, 0.9f) || moving;
            moving = moving || !(slot == drawn_[idx]);
            float live = 0.0f;
            if (std::abs(slot.amount) > 0.004f && liveValue(slot.source, live))
                anyLive = true; // the source's position rides the bar while it sounds
            glow_[idx].target = hover_.slot == i ? 1.0f : 0.0f;
            moving = glow_[idx].step(context_.dt, 0.05f) || moving;
        }
        primed_ = true;
        if (moving || anyLive || wasLive_) // once more as the sound stops, so no dot is left behind
            redraw();
        wasLive_ = anyLive;
    }

    void draw(visage::Canvas& canvas) override {
        const float line = std::max(1.0f, px(0.8f));
        for (int i = 0; i < kModSlotCount; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            const Row r = row(i);
            const ModSlot slot = context_.model.modSlot(i);
            drawn_[idx] = slot;
            const bool on = slot.source != ModSource::off;
            const float g = glow_[idx].value;
            const float base = on ? 0.95f : 0.36f;

            hline(canvas, r.x, r.y + r.h, r.w, line, colour::inkA(0.1f + 0.08f * g));
            text(canvas, context_, std::to_string(i + 1), r.x, r.y, px(14.0f), r.h, 9.5f, 0.3f + 0.3f * g);
            text(canvas, context_, on ? std::string(modSourceName(slot.source)) : "Off", r.x + r.srcX, r.y, r.srcW, r.h,
                 12.0f, lerp(base, 1.0f, hover_.slot == i && hover_.zone == 0 ? 1.0f : 0.0f),
                 on ? Weight::medium : Weight::regular);
            text(canvas, context_, "\xe2\x86\x92", r.x + r.dstX - px(18.0f), r.y, px(16.0f), r.h, 11.0f,
                 on ? 0.45f : 0.2f);
            text(canvas, context_, std::string(modDestName(slot.dest)), r.x + r.dstX, r.y, r.dstW, r.h, 12.0f,
                 lerp(on ? 0.82f : 0.3f, 1.0f, hover_.slot == i && hover_.zone == 1 ? 1.0f : 0.0f));

            // Bipolar amount
            const float ax = r.x + r.amtX, aw = r.amtW, mid = ax + aw * 0.5f, ay = r.y + r.h * 0.5f;
            hline(canvas, ax, ay, aw, line, colour::inkA(0.16f + 0.12f * g));
            vline(canvas, mid, ay - px(5.0f), px(10.0f), line, colour::inkA(0.5f));
            const float amt = std::clamp(shown_[idx].value, -1.0f, 1.0f);
            if (std::abs(amt) > 0.004f) {
                canvas.setColor(colour::inkA(0.95f));
                canvas.rectangle(std::min(mid, mid + amt * aw * 0.5f), ay - px(1.0f), std::abs(amt) * aw * 0.5f,
                                 px(2.0f));
                canvas.setColor(colour::accent);
                canvas.rectangle(mid + amt * aw * 0.5f - px(0.7f), ay - px(6.0f), px(1.4f), px(12.0f));
                float live = 0.0f;
                if (liveValue(slot.source, live)) { // how much of that depth is being applied now
                    const float lx = mid + amt * std::clamp(live, -1.0f, 1.0f) * aw * 0.5f;
                    const float dot = px(2.3f);
                    canvas.setColor(colour::bg);
                    canvas.circle(lx - dot * 1.6f, ay - dot * 1.6f, 3.2f * dot);
                    canvas.setColor(colour::ink);
                    canvas.circle(lx - dot, ay - dot, 2.0f * dot);
                }
            }
            char buf[16];
            std::snprintf(buf, sizeof buf, "%+d%%", static_cast<int>(std::lround(slot.amount * 100.0f)));
            text(canvas, context_, on ? buf : "", r.x + r.w - px(52.0f), r.y, px(52.0f), r.h, 11.5f, 0.95f,
                 Weight::regular, visage::Font::kRight);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const Hit h = hit(e.position.x, e.position.y);
        if (h.slot != hover_.slot || h.zone != hover_.zone) {
            hover_ = h;
            setCursorStyle(h.slot < 0
                               ? visage::MouseCursor::Arrow
                               : (h.zone == 2 ? visage::MouseCursor::HorizontalResize : visage::MouseCursor::Pointing));
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hover_ = {};
        setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const Hit h = hit(e.position.x, e.position.y);
        if (h.slot < 0)
            return;
        ModSlot s = context_.model.modSlot(h.slot);
        if (h.zone < 2 && !(e.isRightButton() || e.isShiftDown())) {
            chooseFrom(h.slot, h.zone == 0, s);
            return;
        }
        context_.model.beginMatrixEdit();
        if (h.zone == 0) { // shift or the right button steps back one, as it always has
            constexpr int kN = static_cast<int>(ModSource::count);
            s.source = static_cast<ModSource>((static_cast<int>(s.source) - 1 + kN) % kN);
            if (s.source != ModSource::off && std::abs(s.amount) < 0.01f)
                s.amount = 0.35f;
            context_.model.setModSlot(h.slot, s);
        } else if (h.zone == 1) {
            constexpr int kN = static_cast<int>(ModDest::count);
            s.dest = static_cast<ModDest>((static_cast<int>(s.dest) - 1 + kN) % kN);
            context_.model.setModSlot(h.slot, s);
        } else if (e.repeat_click_count >= 2) {
            s.amount = 0.0f;
            context_.model.setModSlot(h.slot, s);
        } else {
            dragSlot_ = h.slot;
            lastX_ = e.position.x;
            if (s.source == ModSource::off) {
                s.source = ModSource::velocity;
                context_.model.setModSlot(h.slot, s);
            }
        }
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragSlot_ < 0)
            return;
        ModSlot s = context_.model.modSlot(dragSlot_);
        const Row r = row(dragSlot_);
        const float delta = (e.position.x - lastX_) / (r.amtW * 0.5f) * (e.isShiftDown() ? 0.1f : 1.0f);
        lastX_ = e.position.x;
        s.amount = std::clamp(s.amount + delta, -1.0f, 1.0f);
        context_.model.setModSlot(dragSlot_, s);
        redraw();
    }

    void mouseUp(const visage::MouseEvent&) override { dragSlot_ = -1; }

  private:
    // The whole list at once, with the current choice marked.
    void chooseFrom(int slot, bool source, const ModSlot& current) {
        visage::PopupMenu menu;
        const int count = source ? static_cast<int>(ModSource::count) : static_cast<int>(ModDest::count);
        for (int i = 0; i < count; ++i) {
            const auto name = source ? (i == 0 ? std::string_view("Off") : modSourceName(static_cast<ModSource>(i)))
                                     : modDestName(static_cast<ModDest>(i));
            menu.addOption(i, std::string(name))
                .select(i == (source ? static_cast<int>(current.source) : static_cast<int>(current.dest)));
        }
        menu.onSelection() = [this, slot, source](int index) {
            ModSlot s = context_.model.modSlot(slot);
            if (source) {
                if (index < 0 || index >= static_cast<int>(ModSource::count) || index == static_cast<int>(s.source))
                    return; // nothing chosen, or the same thing: no undo step
                s.source = static_cast<ModSource>(index);
                if (s.source != ModSource::off && std::abs(s.amount) < 0.01f)
                    s.amount = 0.35f; // a route that does nothing reads as broken
            } else {
                if (index < 0 || index >= static_cast<int>(ModDest::count) || index == static_cast<int>(s.dest))
                    return;
                s.dest = static_cast<ModDest>(index);
            }
            context_.model.beginMatrixEdit();
            context_.model.setModSlot(slot, s);
            redraw();
        };
        const Row r = row(slot);
        menu.show(this, {r.x + (source ? r.srcX : r.dstX) - px(10.0f), r.y + r.h});
    }

    // Where a source stands right now, -1..1, for the sources the engine reports.
    bool liveValue(ModSource source, float& value) const {
        const auto& tel = context_.model.visuals();
        switch (source) {
        case ModSource::lfo1:
            value = tel.lfo1Value;
            return tel.sounding;
        case ModSource::lfo2:
            value = tel.lfo2Value;
            return tel.sounding;
        case ModSource::envAmp:
            value = tel.envAmpValue;
            return tel.sounding;
        case ModSource::envFilt:
            value = tel.envFiltValue;
            return tel.sounding;
        default:
            return false;
        }
    }

    struct Row {
        float x, y, w, h, srcX, srcW, dstX, dstW, amtX, amtW;
    };
    struct Hit {
        int slot = -1;
        int zone = 0; // 0 source, 1 destination, 2 amount
    };

    Row row(int i) const {
        const float gap = px(56.0f);
        const float w = (width() - gap) * 0.5f;
        const float h = std::min(px(40.0f), height() / 4.0f);
        Row r{};
        r.x = static_cast<float>(i / 4) * (w + gap);
        r.y = static_cast<float>(i % 4) * h;
        r.w = w;
        r.h = h - px(6.0f);
        r.srcX = px(22.0f);
        r.srcW = px(96.0f);
        r.dstX = px(142.0f);
        r.dstW = px(100.0f);
        r.amtX = px(250.0f);
        r.amtW = std::max(px(60.0f), w - px(250.0f) - px(60.0f));
        return r;
    }

    Hit hit(float mx, float my) const {
        for (int i = 0; i < kModSlotCount; ++i) {
            const Row r = row(i);
            if (mx < r.x || mx > r.x + r.w || my < r.y || my > r.y + r.h + px(6.0f))
                continue;
            const float lx = mx - r.x;
            return {i, lx < r.dstX - px(20.0f) ? 0 : (lx < r.amtX - px(6.0f) ? 1 : 2)};
        }
        return {};
    }

    std::array<Spring, kModSlotCount> shown_{};
    std::array<Smooth, kModSlotCount> glow_{};
    std::array<ModSlot, kModSlotCount> drawn_{};
    Hit hover_{};
    int dragSlot_ = -1;
    float lastX_ = 0.0f;
    bool primed_ = false, wasLive_ = false;
};

} // namespace

std::unique_ptr<Panel> makeCurveEditor(Context& context, int lane) {
    return std::make_unique<CurveEditor>(context, lane);
}
std::unique_ptr<Panel> makeMatrixEditor(Context& context) { return std::make_unique<MatrixEditor>(context); }

} // namespace vl::ui
