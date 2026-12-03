// SPDX-License-Identifier: AGPL-3.0-or-later
// Compose's editors: the step pattern and the kit's four slots. Both edit the pattern, which is session state
// rather than host parameters; each setPattern is coalesced by the model into one undo step per gesture.
#include "widgets.h"

#include <hba/kit/text.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace dt::ui {

namespace {

constexpr std::array<char, kKitSlots> kLetters{'A', 'B', 'C', 'D'};

int activeSlot(const Context& ctx) {
    return std::clamp(static_cast<int>(std::lround(ctx.model.get(ParamId::activeSlot))), 0, kKitSlots - 1);
}

// ---------------------------------------------------------------------------------------------
// The steps.

class StepGrid final : public visage::Frame, public Live {
  public:
    explicit StepGrid(Context& ctx) : ctx_(ctx) {
        setName("Steps");
        ctx_.live.push_back(this);
    }
    ~StepGrid() override {
        if (painting_)
            ctx_.model.endPatternEdit();
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (!isDrawing())
            return;
        const int steps = ctx_.model.get(ParamId::seqSteps) >= 0.5f ? 32 : 16;
        const int now = ctx_.model.visuals().currentSeqStep;
        const auto pat = ctx_.model.pattern();
        const int active = activeSlot(ctx_);
        if (steps != steps_ || now != playhead_ || !(pat == pattern_) || active != active_ ||
            hover_.step(ctx_.dt, 0.05f)) {
            steps_ = steps;
            playhead_ = now;
            pattern_ = pat;
            active_ = active;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float cell = width() / static_cast<float>(steps_);
        const float gap = ctx_.px(steps_ > 16 ? 2.0f : 4.0f);
        const float barH = barHeight(), tagY = barH + ctx_.px(6.0f), tagH = height() - tagY;
        for (int i = 0; i < steps_; ++i) {
            const auto& st = pattern_.steps[static_cast<std::size_t>(i)];
            const float x = static_cast<float>(i) * cell + gap * 0.5f, w = cell - gap;
            const bool beat = i % 4 == 0, now = i == playhead_;
            canvas.setColor(now ? t.accentA(0.22f) : t.inkA(beat ? 0.07f : 0.04f));
            canvas.roundedRectangle(x, 0.0f, w, barH, ctx_.px(2.0f));
            if (st.velocity > 0) {
                const float h = std::max(ctx_.px(3.0f), barH * static_cast<float>(st.velocity) / 127.0f);
                canvas.setColor(st.slot == active_ ? t.accentA(now ? 1.0f : 0.85f) : t.inkA(now ? 0.95f : 0.7f));
                canvas.roundedRectangle(x, barH - h, w, h, ctx_.px(2.0f));
                for (int r = 1; r < st.ratchet; ++r) { // a ratchet's extra hits, as notches
                    canvas.setColor(t.bg);
                    canvas.rectangle(x, barH - h + static_cast<float>(r) * ctx_.px(4.0f), w, ctx_.px(1.5f));
                }
            }
            const std::string tag = st.velocity > 0 ? std::string(1, kLetters[st.slot & 3u]) : std::to_string(i + 1);
            text(canvas, ctx_, tag, x, tagY, w, tagH, steps_ > 16 ? 9.0f : 10.5f,
                 st.velocity > 0 ? 0.85f : (beat ? 0.4f : 0.22f), st.velocity > 0 ? Weight::medium : Weight::regular,
                 visage::Font::kCenter);
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int i = stepAt(e.position.x);
        if (i < 0 || painting_) // a second button mid-paint changes nothing
            return;
        auto pat = ctx_.model.pattern();
        auto& st = pat.steps[static_cast<std::size_t>(i)];
        if (e.shouldTriggerPopup()) { // a ratchet: 1, 2, 3 hits in the step
            if (st.velocity == 0) {
                st.velocity = 110;
                st.slot = static_cast<std::uint8_t>(activeSlot(ctx_));
                st.ratchet = 2;
            } else {
                st.ratchet = static_cast<std::uint8_t>(st.ratchet % 3 + 1);
            }
            commitOnce(pat);
            return;
        }
        if (e.position.y > barHeight()) { // the letter: the next slot
            st.slot = static_cast<std::uint8_t>((st.slot + 1) % kKitSlots);
            if (st.velocity == 0)
                st.velocity = 112;
            commitOnce(pat);
            return;
        }
        if (e.repeatClickCount() >= 2) { // clears the step the first click painted: that click's undo step
            st.velocity = 0;
            ctx_.model.beginJoinedPatternEdit();
            commit(pat);
            ctx_.model.endPatternEdit();
            return;
        }
        painting_ = true; // one undo step for the whole stroke
        button_ = e.button_id;
        ctx_.model.beginPatternEdit();
        paint(i, e.position.y);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!painting_)
            return;
        const int i = stepAt(e.position.x);
        if (i >= 0)
            paint(i, e.position.y);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!painting_ || (e.button_id != button_ && !e.isCancelled()))
            return;
        painting_ = false;
        ctx_.model.endPatternEdit();
    }
    void mouseEnter(const visage::MouseEvent&) override { hover_.target = 1.0f; }
    void mouseExit(const visage::MouseEvent&) override { hover_.target = 0.0f; }

  private:
    float barHeight() const { return height() - ctx_.px(22.0f); }

    int stepAt(float x) const {
        if (x < 0.0f || x >= width())
            return -1;
        return std::clamp(static_cast<int>(x / width() * static_cast<float>(steps_)), 0, steps_ - 1);
    }

    // The height under the pointer is the velocity; the bottom eighth clears the step.
    void paint(int i, float y) {
        auto pat = ctx_.model.pattern();
        auto& st = pat.steps[static_cast<std::size_t>(i)];
        const float v = std::clamp(1.0f - y / barHeight(), 0.0f, 1.0f);
        if (v < 0.08f) {
            st.velocity = 0;
        } else {
            if (st.velocity == 0)
                st.slot = static_cast<std::uint8_t>(activeSlot(ctx_));
            st.velocity = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(v * 127.0f)), 16, 127));
        }
        commit(pat);
    }

    void commit(const ComposePattern& pat) {
        if (pat == ctx_.model.pattern())
            return;
        ctx_.model.setPattern(pat);
        pattern_ = pat;
        redraw();
    }
    // A click's change, as its own undo step.
    void commitOnce(const ComposePattern& pat) {
        ctx_.model.beginPatternEdit();
        commit(pat);
        ctx_.model.endPatternEdit();
    }

    Context& ctx_;
    ComposePattern pattern_{};
    Smooth hover_;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    int steps_ = 16, playhead_ = -1, active_ = 0;
    bool painting_ = false;
};

// ---------------------------------------------------------------------------------------------
// The kit's slots.

struct Field {
    const char* name;
    float lo, hi;
    float KitSlot::* member;
};
constexpr std::array<Field, 5> kFields{{
    {"Tune", -12.0f, 12.0f, &KitSlot::tuneOffsetSt},
    {"Length", 0.35f, 2.0f, &KitSlot::lengthScale},
    {"Click", 0.0f, 1.6f, &KitSlot::clickScale},
    {"Drive", 0.0f, 1.6f, &KitSlot::driveScale},
    {"Level", 0.2f, 1.25f, &KitSlot::levelScale},
}};

std::string fieldText(int row, float v) {
    char buf[24];
    if (row == 0)
        std::snprintf(buf, sizeof buf, "%+.1f st", static_cast<double>(v));
    else
        std::snprintf(buf, sizeof buf, "\xc3\x97%.2f", static_cast<double>(v));
    return buf;
}

class SlotTable final : public visage::Frame, public Live {
  public:
    explicit SlotTable(Context& ctx) : ctx_(ctx) {
        setName("Kit slots");
        ctx_.live.push_back(this);
    }
    ~SlotTable() override {
        if (dragRow_ >= 0)
            ctx_.model.endPatternEdit();
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (!isDrawing())
            return;
        const auto pat = ctx_.model.pattern();
        const int active = activeSlot(ctx_);
        const int playing = ctx_.model.visuals().sounding ? ctx_.model.visuals().hit.slot : -1;
        if (!(pat.slots == slots_) || active != active_ || playing != playing_) {
            slots_ = pat.slots;
            active_ = active;
            playing_ = playing;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float labelW = ctx_.px(64.0f), colW = (width() - labelW) / static_cast<float>(kKitSlots);
        const float rowH = rowHeight();
        for (int s = 0; s < kKitSlots; ++s) {
            const float x = labelW + static_cast<float>(s) * colW;
            const bool on = s == active_;
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(x + ctx_.px(4.0f), rowH - ctx_.px(3.0f), colW - ctx_.px(12.0f), ctx_.px(2.0f));
            }
            if (s == playing_) {
                canvas.setColor(t.accentA(0.9f));
                canvas.circle(x + colW - ctx_.px(16.0f), rowH * 0.5f - ctx_.px(3.0f), ctx_.px(6.0f));
            }
            text(canvas, ctx_, std::string(choices::activeSlot[static_cast<std::size_t>(s)]), x + ctx_.px(4.0f), 0.0f,
                 colW, rowH, 11.5f, on ? 1.0f : 0.6f, on ? Weight::medium : Weight::regular);
        }
        for (std::size_t r = 0; r < kFields.size(); ++r) {
            const float y = rowH * static_cast<float>(r + 1);
            caps(canvas, ctx_, kFields[r].name, 0.0f, y + ctx_.px(2.0f), rowH, 0.42f);
            for (int s = 0; s < kKitSlots; ++s) {
                const float x = labelW + static_cast<float>(s) * colW;
                const float v = slots_[static_cast<std::size_t>(s)].*kFields[r].member;
                const bool held = dragRow_ == static_cast<int>(r) && dragSlot_ == s;
                tabular(canvas, ctx_, fieldText(static_cast<int>(r), v), x + ctx_.px(4.0f), y, rowH - ctx_.px(4.0f),
                        11.0f, held ? 1.0f : 0.8f);
                // Where it sits in its range, from its neutral value (0 st, x1).
                const auto& f = kFields[r];
                const float origin = r == 0 ? 0.0f : 1.0f;
                const auto unit = [&f](float value) { return std::clamp((value - f.lo) / (f.hi - f.lo), 0.0f, 1.0f); };
                const float a = unit(std::min(origin, v)), b = unit(std::max(origin, v));
                const float lineY = y + rowH - ctx_.px(4.0f), lineW = colW - ctx_.px(16.0f);
                hline(canvas, x + ctx_.px(4.0f), lineY, lineW, std::max(1.0f, ctx_.px(1.0f)), t.inkA(0.12f));
                canvas.setColor(s == active_ ? t.accentA(0.9f) : t.inkA(0.6f));
                canvas.rectangle(x + ctx_.px(4.0f) + lineW * a, lineY - ctx_.px(1.0f),
                                 std::max(ctx_.px(1.0f), lineW * (b - a)), ctx_.px(2.0f));
            }
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int s = slotAt(e.position.x), r = rowAt(e.position.y);
        if (s < 0 || dragRow_ >= 0) // a second button mid-drag changes nothing
            return;
        if (r < 0) { // the slot's name: make it the active one, and hear it
            ctx_.settle(ParamId::activeSlot);
            ctx_.model.begin(ParamId::activeSlot);
            ctx_.model.set(ParamId::activeSlot, static_cast<float>(s));
            ctx_.model.end(ParamId::activeSlot);
            ctx_.model.triggerAudition(s, kFullVelocity);
            return;
        }
        if (e.repeatClickCount() >= 2) { // the default back, in the undo step the first click's drag made (if any)
            auto pat = ctx_.model.pattern();
            pat.slots[static_cast<std::size_t>(s)].*kFields[static_cast<std::size_t>(r)].member =
                defaultKitSlots()[static_cast<std::size_t>(s)].*kFields[static_cast<std::size_t>(r)].member;
            ctx_.model.beginJoinedPatternEdit();
            commit(pat);
            ctx_.model.endPatternEdit();
            return;
        }
        dragRow_ = r; // one undo step for the whole drag
        dragSlot_ = s;
        button_ = e.button_id;
        lastY_ = e.position.y;
        ctx_.model.beginPatternEdit();
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragRow_ < 0)
            return;
        const float dy = lastY_ - e.position.y;
        lastY_ = e.position.y;
        const auto& f = kFields[static_cast<std::size_t>(dragRow_)];
        const float perPx = (f.hi - f.lo) / ctx_.px(160.0f) * (e.isShiftDown() ? 0.1f : 1.0f);
        nudge(dragSlot_, dragRow_, dy * perPx);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (dragRow_ < 0 || (e.button_id != button_ && !e.isCancelled()))
            return;
        const int s = dragSlot_;
        dragRow_ = dragSlot_ = -1;
        ctx_.model.endPatternEdit();
        if (!e.isCancelled())
            ctx_.model.triggerAudition(s, kFullVelocity); // hear what the drag made
        redraw();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const int s = slotAt(e.position.x), r = rowAt(e.position.y);
        if (s < 0 || r < 0 || e.wheel_delta_y == 0.0f || dragRow_ >= 0)
            return dragRow_ >= 0;
        const auto& f = kFields[static_cast<std::size_t>(r)];
        const float step = r == 0 ? 1.0f : 0.05f;
        nudge(s, r, (e.wheel_delta_y > 0.0f ? step : -step) * (e.isShiftDown() ? 0.1f : 1.0f));
        (void)f;
        return true;
    }

  private:
    float rowHeight() const { return height() / static_cast<float>(kFields.size() + 1); }
    int slotAt(float x) const {
        const float labelW = ctx_.px(64.0f);
        if (x < labelW || x >= width())
            return -1;
        return std::clamp(static_cast<int>((x - labelW) / ((width() - labelW) / kKitSlots)), 0, kKitSlots - 1);
    }
    int rowAt(float y) const { return std::clamp(static_cast<int>(y / rowHeight()), 0, 5) - 1; }

    void nudge(int s, int r, float delta) {
        auto pat = ctx_.model.pattern();
        const auto& f = kFields[static_cast<std::size_t>(r)];
        float& v = pat.slots[static_cast<std::size_t>(s)].*f.member;
        v = std::clamp(v + delta, f.lo, f.hi);
        commit(pat);
    }

    void commit(const ComposePattern& pat) {
        if (pat == ctx_.model.pattern())
            return;
        ctx_.model.setPattern(pat);
        slots_ = pat.slots;
        redraw();
    }

    Context& ctx_;
    std::array<KitSlot, kKitSlots> slots_{};
    int active_ = 0, playing_ = -1, dragRow_ = -1, dragSlot_ = -1;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    float lastY_ = 0.0f;
};

} // namespace

std::unique_ptr<visage::Frame> makeStepGrid(Context& context) { return std::make_unique<StepGrid>(context); }
std::unique_ptr<visage::Frame> makeSlotTable(Context& context) { return std::make_unique<SlotTable>(context); }

} // namespace dt::ui
