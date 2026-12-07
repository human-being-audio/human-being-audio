// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/controls.h>
#include <hba/kit/learn.h>
#include <hba/kit/tip.h>

#include <hba/core/midi_learn.h>

#include <algorithm>
#include <limits>

namespace hba::kit {

namespace {
using hba::core::MidiLearn;

constexpr int kLearn = 5000, kForget = 5001, kCancel = 5002;
constexpr double kSaid = 2.5; // seconds a result stays in view
constexpr double kFade = 0.3; // ... the last of them fading
constexpr double kLost = 0.3; // the table stopped waiting with no report: something else cancelled it
constexpr double kUntilDone = std::numeric_limits<double>::infinity();

std::string ccName(int cc) { return "CC " + std::to_string(cc); }

std::string nameOfIndex(const Context& ctx, const MidiLearn& table, int index) {
    const auto key = table.key(index);
    for (int i = 0; i < ctx.model.paramCount(); ++i)
        if (ctx.model.param(i).key == key)
            return std::string(ctx.model.param(i).name);
    return std::string(key);
}

void say(Context& ctx, std::string text, visage::Bounds at, double until) {
    ctx.learning.notice = std::move(text);
    ctx.learning.noticeAt = at;
    ctx.learning.noticeUntil = until;
}

void stopWaiting(Context& ctx) {
    auto& l = ctx.learning;
    if (l.param < 0)
        return;
    if (auto* table = ctx.model.midiLearn(); table != nullptr && table->armed() == l.index)
        table->cancel();
    l.param = l.index = -1;
    l.notice.clear();
    if (l.changed)
        l.changed();
}

class LearnOverlay final : public Panel {
  public:
    explicit LearnOverlay(Context& ctx) : Panel(ctx) {
        setIgnoresMouseEvents(true, false);
        setAcceptsKeystrokes(true);
        if (const auto* table = ctx.model.midiLearn())
            ctx.learning.serial = table->report().serial;
        ctx.learning.changed = [this] { sync(); };
    }
    // An editor that closes leaves no parameter waiting for a controller no one will see it take.
    ~LearnOverlay() override {
        context_.learning.changed = nullptr;
        stopWaiting(context_);
    }

    void tick() override {
        auto& l = context_.learning;
        if (auto* table = context_.model.midiLearn())
            read(*table);
        sync();
        const bool waiting = l.param >= 0;
        const double left = l.noticeUntil - context_.now;
        const float alpha = l.notice.empty() || left <= 0.0 ? 0.0f : static_cast<float>(std::min(1.0, left / kFade));
        if (waiting != drawnWaiting_ || alpha != drawnAlpha_ || l.notice != drawnNotice_)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& l = context_.learning;
        drawnWaiting_ = l.param >= 0;
        drawnNotice_ = l.notice;
        const double left = l.noticeUntil - context_.now;
        drawnAlpha_ = l.notice.empty() || left <= 0.0 ? 0.0f : static_cast<float>(std::min(1.0, left / kFade));
        if (drawnWaiting_) {
            const auto& b = l.at;
            canvas.setColor(context_.theme.accent);
            canvas.roundedRectangleBorder(b.x() - px(3.0f), b.y() - px(3.0f), b.width() + px(6.0f),
                                          b.height() + px(6.0f), px(5.0f), std::max(1.0f, px(1.2f)));
        }
        if (drawnAlpha_ > 0.0f)
            drawPlate(canvas, context_, placePlate(context_, l.noticeAt, l.notice, width(), height()), drawnAlpha_);
    }

    // Anything clicked while a control waits for a controller only stops the waiting.
    void mouseDown(const visage::MouseEvent&) override { stopWaiting(context_); }
    bool keyPress(const visage::KeyEvent& key) override {
        if (context_.learning.param < 0 || key.keyCode() != visage::KeyCode::Escape)
            return false;
        stopWaiting(context_);
        return true;
    }

  private:
    // While a control waits, the overlay takes every click and the keyboard.
    void sync() {
        const bool waiting = context_.learning.param >= 0;
        setIgnoresMouseEvents(!waiting, false);
        if (waiting && !focusAsked_)
            requestKeyboardFocus();
        focusAsked_ = waiting;
    }

    void read(MidiLearn& table) {
        auto& l = context_.learning;
        const auto report = table.report();
        if (report.serial != l.serial) {
            l.serial = report.serial;
            if (l.param >= 0 && report.param == l.index) {
                const std::string cc = ccName(report.cc);
                if (report.refused) {
                    say(context_, cc + " " + std::string(table.whyNot(report.cc)) + ". Move another, or press Esc.",
                        l.at, kUntilDone);
                } else {
                    std::string done = cc + " learned";
                    if (report.previous >= 0 && report.previous != report.param)
                        done += ", taken from " + nameOfIndex(context_, table, report.previous);
                    say(context_, done + ".", l.at, context_.now + kSaid);
                    l.param = l.index = -1;
                }
            }
        }
        if (l.param < 0)
            return;
        // Waiting ends without a report when the host loads a session, or a resize moves the control.
        if (table.armed() == l.index && context_.scale == l.scale) {
            l.lostSince = -1.0;
        } else if (l.lostSince < 0.0) {
            l.lostSince = context_.now;
        } else if (context_.now - l.lostSince > kLost) {
            stopWaiting(context_);
        }
    }

    bool focusAsked_ = false;
    bool drawnWaiting_ = false;
    float drawnAlpha_ = 0.0f;
    std::string drawnNotice_;
};
} // namespace

int learnIndex(const Context& ctx, int param) {
    const auto* table = ctx.model.midiLearn();
    if (table == nullptr || param < 0 || param >= ctx.model.paramCount())
        return -1;
    return table->indexOf(ctx.model.param(param).key);
}

bool learnWaiting(const Context& ctx, int param) {
    const int index = learnIndex(ctx, param);
    return index >= 0 && ctx.model.midiLearn()->armed() == index;
}

std::string learnMark(const Context& ctx, int param) {
    const int index = learnIndex(ctx, param);
    if (index < 0)
        return {};
    const auto* table = ctx.model.midiLearn();
    if (table->armed() == index)
        return "MIDI";
    const int cc = table->ccOf(index);
    return cc >= 0 ? ccName(cc) : std::string();
}

float learnMarkWidth(const Context& ctx, int param) {
    const std::string mark = learnMark(ctx, param);
    return mark.empty() ? 0.0f : capsWidth(ctx, mark, 8.0f);
}

float drawLearnMark(visage::Canvas& canvas, const Context& ctx, int param, float x, float y, float h,
                    visage::Font::Justification just, float w) {
    const std::string mark = learnMark(ctx, param);
    if (mark.empty())
        return 0.0f;
    const bool waiting = learnWaiting(ctx, param);
    return caps(canvas, ctx, mark, x, y, h, waiting ? 1.0f : 0.5f, 8.0f, just, w,
                waiting ? ctx.theme.accent : ctx.theme.ink);
}

std::uint64_t learnKey(const Context& ctx) {
    const auto* table = ctx.model.midiLearn();
    if (table == nullptr)
        return 0;
    return (static_cast<std::uint64_t>(table->changes()) << 32) | static_cast<std::uint32_t>(table->armed() + 1);
}

visage::Bounds learnBounds(const Context& ctx, const visage::Frame& anchor, visage::Point at) {
    const auto origin = anchor.positionInWindow();
    if (dynamic_cast<const ParamFrame*>(&anchor) != nullptr)
        return {origin.x, origin.y, anchor.width(), anchor.height()};
    // A display holding several controls: the place that was clicked stands for the one asked about.
    const float r = ctx.px(14.0f);
    return {origin.x + at.x - r, origin.y + at.y - r, 2.0f * r, 2.0f * r};
}

void addLearnOptions(const Context& ctx, visage::PopupMenu& menu, int param) {
    const int index = learnIndex(ctx, param);
    if (index < 0)
        return;
    const auto* table = ctx.model.midiLearn();
    if (table->armed() == index)
        menu.addOption(kCancel, "Cancel MIDI learn");
    else
        menu.addOption(kLearn, "Learn MIDI CC");
    if (const int cc = table->ccOf(index); cc >= 0)
        menu.addOption(kForget, "Forget MIDI " + ccName(cc));
}

bool takeLearnOption(Context& ctx, int param, int option, visage::Bounds at) {
    if (option != kLearn && option != kForget && option != kCancel)
        return false;
    auto* table = ctx.model.midiLearn();
    const int index = learnIndex(ctx, param);
    if (table == nullptr || index < 0)
        return true;
    if (option == kForget) {
        table->forget(index);
        return true;
    }
    stopWaiting(ctx);
    if (option == kCancel)
        return true;
    auto& l = ctx.learning;
    l.serial = table->report().serial; // before arming: whatever the table says next is about this control
    table->arm(index);
    l.param = param;
    l.index = index;
    l.at = at;
    l.scale = ctx.scale;
    l.lostSince = -1.0;
    say(ctx, "Move a MIDI controller to learn it. Esc cancels.", at, kUntilDone);
    ctx.hideTip();
    if (l.changed)
        l.changed();
    return true;
}

std::unique_ptr<Panel> makeLearnOverlay(Context& context) { return std::make_unique<LearnOverlay>(context); }

} // namespace hba::kit
