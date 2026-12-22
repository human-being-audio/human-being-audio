// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The kick's drawn curves over its length: the pitch curve (how the sweep falls, in Kick Stencil's light) and the
// amplitude curve (in ink), each an hba::dsp::EnvelopeCurve the engine plays stretched to the hit. The time axis
// is read in milliseconds of the hit as it plays.
#include "played.h"
#include "widgets.h"

#include <hba/kit/text.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace dt::ui {

namespace {

class EnvelopeEditor final : public visage::Frame, public Live {
  public:
    explicit EnvelopeEditor(Context& ctx) : ctx_(ctx) {
        setName("Pitch and amplitude curves");
        ctx_.live.push_back(this);
    }
    ~EnvelopeEditor() override {
        if (drag_.kind != Kind::none)
            ctx_.model.endEnvelopeEdit();
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (!isDrawing())
            return;
        const auto pitch = ctx_.model.pitchCurve(), amp = ctx_.model.ampCurve();
        const float length = static_cast<float>(restHit(ctx_).lengthSec);
        if (!(pitch == pitch_) || !(amp == amp_) || length != length_) {
            pitch_ = pitch;
            amp_ = amp;
            length_ = length;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const Box b = box();
        // Time in milliseconds of the hit as it plays (the curves stretch to its length).
        const float line = std::max(1.0f, ctx_.px(1.0f));
        for (int i = 0; i <= 4; ++i) {
            const float x = b.x + b.w * static_cast<float>(i) / 4.0f;
            vline(canvas, x, b.y, b.h, line, t.inkA(i == 0 || i == 4 ? 0.1f : 0.05f));
            char ms[24];
            std::snprintf(ms, sizeof ms, i == 4 ? "%.0f ms" : "%.0f", static_cast<double>(length_) * 250.0 * i);
            const bool last = i == 4;
            text(canvas, ctx_, ms, x - ctx_.px(last ? 60.0f : 30.0f), b.y + b.h + ctx_.px(3.0f), ctx_.px(60.0f),
                 ctx_.px(13.0f), 9.5f, 0.42f, Weight::regular, last ? visage::Font::kRight : visage::Font::kCenter);
        }
        hline(canvas, b.x, b.y + b.h, b.w, line, t.inkA(0.1f));
        drawCurve(canvas, amp_, true);
        drawCurve(canvas, pitch_, false);
        caps(canvas, ctx_, "Pitch", b.x, ctx_.px(2.0f), ctx_.px(12.0f), 0.6f, 9.5f, visage::Font::kLeft, 0.0f,
             t.accent);
        caps(canvas, ctx_, "Level", b.x + ctx_.px(48.0f), ctx_.px(2.0f), ctx_.px(12.0f), 0.6f);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const Hit h = hitAt(e.position.x, e.position.y);
        if (h.kind != hover_.kind || h.amp != hover_.amp || h.index != hover_.index) {
            hover_ = h;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = {};
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (drag_.kind != Kind::none)
            return;
        pitch_ = ctx_.model.pitchCurve(); // what an undo or a preset load may have changed since the last tick
        amp_ = ctx_.model.ampCurve();
        const Hit h = hitAt(e.position.x, e.position.y);
        const Box b = box();
        if (e.shouldTriggerPopup()) {
            if (h.kind != Kind::node)
                return;
            auto c = curve(h.amp);
            if (h.index > 0 && h.index < c.count - 1) {
                hba::dsp::removeEnvelopeNode(c, h.index);
            } else if (h.index == 0) { // the first segment's shape (the last point starts none)
                auto& seg = c.nodes[0].seg;
                seg = static_cast<hba::dsp::EnvSegment>((static_cast<int>(seg) + 1) % 3);
            }
            commitOnce(h.amp, c);
            return;
        }
        if (e.repeatClickCount() >= 2) {
            if (h.kind == Kind::node) {
                auto c = curve(h.amp);
                if (h.index > 0 && h.index < c.count - 1 && hba::dsp::removeEnvelopeNode(c, h.index))
                    commitOnce(h.amp, c);
                return;
            }
            const float u = std::clamp((e.position.x - b.x) / b.w, 0.005f, 0.995f);
            const float v = std::clamp(1.0f - (e.position.y - b.y) / b.h, 0.0f, 1.0f);
            const float py = static_cast<float>(hba::dsp::evaluateEnvelope(pitch_, u));
            const float ay = static_cast<float>(hba::dsp::evaluateEnvelope(amp_, u));
            const bool amp = std::abs(ay - v) < std::abs(py - v);
            auto c = curve(amp);
            const int at = hba::dsp::insertEnvelopeNode(c, u, v, amp ? -0.15f : -0.45f,
                                                        amp ? hba::dsp::EnvSegment::smooth : hba::dsp::EnvSegment::exp);
            if (at >= 0)
                commitOnce(amp, c);
            return;
        }
        if (h.kind == Kind::none)
            return;
        ctx_.model.beginEnvelopeEdit(); // one undo step for the whole drag
        drag_ = h;
        button_ = e.button_id;
        startY_ = e.position.y;
        const auto c = curve(h.amp);
        startTension_ = c.nodes[static_cast<std::size_t>(std::clamp(h.index, 0, hba::dsp::kMaxEnvNodes - 1))].tension;
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (drag_.kind == Kind::none)
            return;
        const Box b = box();
        auto c = drag_.amp ? ctx_.model.ampCurve() : ctx_.model.pitchCurve();
        if (drag_.kind == Kind::node && drag_.index < c.count) {
            const float u = std::clamp((e.position.x - b.x) / b.w, 0.0f, 1.0f);
            const float v = std::clamp(1.0f - (e.position.y - b.y) / b.h, 0.0f, 1.0f);
            hba::dsp::moveEnvelopeNode(c, drag_.index, u, v);
        } else if (drag_.kind == Kind::segment && drag_.index < c.count - 1) {
            // Dragging a line bends it: up toward its higher end makes it rise sooner.
            const float dy = (e.position.y - startY_) / std::max(ctx_.px(24.0f), b.h * 0.45f);
            const auto& a = c.nodes[static_cast<std::size_t>(drag_.index)];
            const auto& n = c.nodes[static_cast<std::size_t>(drag_.index + 1)];
            const float sign = n.y < a.y ? -1.0f : 1.0f;
            c.nodes[static_cast<std::size_t>(drag_.index)].tension = std::clamp(startTension_ + sign * dy, -1.0f, 1.0f);
        }
        commit(drag_.amp, c);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (drag_.kind == Kind::none || (e.button_id != button_ && !e.isCancelled()))
            return;
        drag_ = {};
        ctx_.model.endEnvelopeEdit();
        redraw();
    }

  private:
    enum class Kind { none, node, segment };
    struct Hit {
        Kind kind = Kind::none;
        bool amp = false;
        int index = -1;
    };
    struct Box {
        float x, y, w, h;
    };

    Box box() const {
        const float l = ctx_.px(10.0f), top = ctx_.px(22.0f), bottom = ctx_.px(20.0f);
        return {l, top, std::max(1.0f, width() - 2.0f * l), std::max(1.0f, height() - top - bottom)};
    }

    hba::dsp::EnvelopeCurve curve(bool amp) const { return amp ? amp_ : pitch_; }

    // A click's change, as its own undo step.
    void commitOnce(bool amp, const hba::dsp::EnvelopeCurve& c) {
        ctx_.model.beginEnvelopeEdit();
        commit(amp, c);
        ctx_.model.endEnvelopeEdit();
    }

    void commit(bool amp, const hba::dsp::EnvelopeCurve& c) {
        if (amp) {
            if (c == ctx_.model.ampCurve())
                return;
            ctx_.model.setAmpCurve(c);
            amp_ = c;
        } else {
            if (c == ctx_.model.pitchCurve())
                return;
            ctx_.model.setPitchCurve(c);
            pitch_ = c;
        }
        redraw();
    }

    Hit hitAt(float x, float y) const {
        const Box b = box();
        const float nodeReach = ctx_.px(10.0f), lineReach = ctx_.px(8.0f);
        const auto test = [&](bool amp, const hba::dsp::EnvelopeCurve& c) -> Hit {
            for (int i = 0; i < c.count; ++i) {
                const auto& n = c.nodes[static_cast<std::size_t>(i)];
                if (std::hypot(x - (b.x + n.t * b.w), y - (b.y + (1.0f - n.y) * b.h)) <= nodeReach)
                    return {Kind::node, amp, i};
            }
            for (int i = 0; i + 1 < c.count; ++i) {
                const float mid =
                    0.5f * (c.nodes[static_cast<std::size_t>(i)].t + c.nodes[static_cast<std::size_t>(i + 1)].t);
                const float my = static_cast<float>(hba::dsp::evaluateEnvelope(c, mid));
                if (std::hypot(x - (b.x + mid * b.w), y - (b.y + (1.0f - my) * b.h)) <= lineReach)
                    return {Kind::segment, amp, i};
            }
            return {};
        };
        if (const Hit h = test(false, pitch_); h.kind != Kind::none)
            return h;
        return test(true, amp_);
    }

    void drawCurve(visage::Canvas& canvas, const hba::dsp::EnvelopeCurve& c, bool amp) const {
        const auto& t = ctx_.theme;
        const Box b = box();
        const unsigned colour = amp ? t.inkA(0.75f) : t.accent;
        constexpr int kSteps = 120;
        float px0 = b.x, py0 = b.y + (1.0f - static_cast<float>(hba::dsp::evaluateEnvelope(c, 0.0))) * b.h;
        canvas.setColor(colour);
        for (int i = 1; i <= kSteps; ++i) {
            const float u = static_cast<float>(i) / kSteps;
            const float x = b.x + u * b.w,
                        y = b.y + (1.0f - static_cast<float>(hba::dsp::evaluateEnvelope(c, u))) * b.h;
            canvas.segment(px0, py0, x, y, ctx_.px(amp ? 1.4f : 1.8f), true);
            px0 = x;
            py0 = y;
        }
        for (int i = 0; i < c.count; ++i) {
            const auto& n = c.nodes[static_cast<std::size_t>(i)];
            const bool lit = (hover_.kind == Kind::node && hover_.amp == amp && hover_.index == i) ||
                             (drag_.kind == Kind::node && drag_.amp == amp && drag_.index == i);
            const float r = ctx_.px(lit ? 5.5f : 4.0f), x = b.x + n.t * b.w, y = b.y + (1.0f - n.y) * b.h;
            canvas.setColor(t.bg);
            canvas.circle(x - r, y - r, 2.0f * r);
            canvas.setColor(colour);
            canvas.ring(x - r, y - r, 2.0f * r, ctx_.px(1.3f));
        }
    }

    Context& ctx_;
    hba::dsp::EnvelopeCurve pitch_{}, amp_{};
    float length_ = 0.0f;
    Hit hover_{}, drag_{};
    visage::MouseButton button_ = visage::kMouseButtonNone;
    float startY_ = 0.0f, startTension_ = 0.0f;
};

} // namespace

std::unique_ptr<visage::Frame> makeEnvelopeEditor(Context& context) {
    return std::make_unique<EnvelopeEditor>(context);
}

} // namespace dt::ui
