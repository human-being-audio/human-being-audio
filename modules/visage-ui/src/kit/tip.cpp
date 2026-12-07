// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/text.h>
#include <hba/kit/tip.h>

#include <algorithm>
#include <array>
#include <string>

namespace hba::kit {

namespace {
constexpr float kSize = 11.5f;     // the role line's voice
constexpr float kMaxText = 300.0f; // design px of text before it wraps
constexpr float kPadX = 9.0f, kPadY = 6.0f, kLine = 16.0f;
constexpr float kGap = 6.0f;    // from the control
constexpr float kMargin = 4.0f; // from the editor's edge

bool overlaps(const visage::Bounds& a, const visage::Bounds& b) {
    return a.x() < b.right() && b.x() < a.right() && a.y() < b.bottom() && b.y() < a.bottom();
}

// A line's width as the canvas draws it. Visage draws a font at round(size x the display's scale), and its glyphs'
// advances are whole pixels at that size, so a width taken at 1x comes out short on a 2x display at some editor
// sizes (80 %, 125 %): the plate, sized to it, then cut off the line's last letters.
float lineWidth(const Context& context, std::string_view line, float dpi) {
    return font(context, kSize)
        .withDpiScale(dpi > 0.0f ? dpi : 1.0f)
        .stringWidth(visage::String::convertToUtf32(std::string(line)));
}

std::vector<std::string> wrap(const Context& context, std::string_view text, float width, float dpi) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t space = std::min(text.find(' ', at), text.size());
        const std::string word(text.substr(at, space - at));
        const std::string trial = line.empty() ? word : line + " " + word;
        if (!line.empty() && lineWidth(context, trial, dpi) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = trial;
        }
        at = space + 1;
    }
    if (!line.empty())
        lines.push_back(line);
    return lines;
}
} // namespace

TipLayout placePlate(const Context& context, visage::Bounds owner, std::string_view text, float width, float height,
                     float dpi) {
    TipLayout out;
    out.owner = owner;
    out.lines = wrap(context, text, context.px(kMaxText), dpi);
    float textW = 0.0f;
    for (const auto& line : out.lines)
        textW = std::max(textW, lineWidth(context, line, dpi));
    const float w = std::min(textW + context.px(2.0f * kPadX), width - context.px(2.0f * kMargin));
    const float h = context.px(kLine * static_cast<float>(out.lines.size()) + 2.0f * kPadY);
    const float gap = context.px(kGap), margin = context.px(kMargin);
    const auto& o = out.owner;
    const auto clampX = [&](float x) { return std::clamp(x, margin, std::max(margin, width - margin - w)); };
    const auto clampY = [&](float y) { return std::clamp(y, margin, std::max(margin, height - margin - h)); };
    // Below, above, then to the right or left of the control, whichever first fits whole without covering it.
    const std::array<visage::Bounds, 4> candidates{
        visage::Bounds(clampX(o.x()), o.bottom() + gap, w, h),
        visage::Bounds(clampX(o.x()), o.y() - gap - h, w, h),
        visage::Bounds(o.right() + gap, clampY(o.y()), w, h),
        visage::Bounds(o.x() - gap - w, clampY(o.y()), w, h),
    };
    for (const auto& box : candidates) {
        const bool inside =
            box.x() >= margin && box.y() >= margin && box.right() <= width - margin && box.bottom() <= height - margin;
        if (inside && !overlaps(box, o)) {
            out.box = box;
            return out;
        }
    }
    out.box = visage::Bounds(clampX(o.x()), clampY(o.bottom() + gap), w, h);
    return out;
}

std::optional<TipLayout> placeTip(const Context& context, float width, float height, float dpi) {
    const auto& tip = context.tip;
    if (!context.tipDue() || !tip.owner->isDrawing())
        return std::nullopt;
    const auto at = tip.owner->positionInWindow();
    auto out = placePlate(context, visage::Bounds(at.x, at.y, tip.owner->width(), tip.owner->height()), tip.text, width,
                          height, dpi);
    out.param = tip.param;
    return out;
}

void drawPlate(visage::Canvas& canvas, const Context& context, const TipLayout& plate, float alpha) {
    const Theme& t = context.theme;
    const auto& b = plate.box;
    canvas.setColor(t.bgA(0.96f * alpha));
    canvas.roundedRectangle(b.x(), b.y(), b.width(), b.height(), context.px(4.0f));
    canvas.setColor(t.inkA(0.16f * alpha));
    canvas.roundedRectangleBorder(b.x(), b.y(), b.width(), b.height(), context.px(4.0f), context.px(1.0f));
    for (std::size_t i = 0; i < plate.lines.size(); ++i)
        text(canvas, context, plate.lines[i], b.x() + context.px(kPadX),
             b.y() + context.px(kPadY + kLine * static_cast<float>(i)), b.width() - context.px(2.0f * kPadX),
             context.px(kLine), kSize, 0.86f * alpha);
}

namespace {
class TipOverlay final : public Panel {
  public:
    explicit TipOverlay(Context& ctx) : Panel(ctx) { setIgnoresMouseEvents(true, false); }

    void tick() override {
        const auto* placed = layout();
        const bool showing = placed != nullptr;
        if (showing != shown_ || (showing && (placed->box.x() != box_.x() || placed->box.y() != box_.y())))
            redraw();
        shown_ = showing;
        if (placed)
            box_ = placed->box;
    }

    void draw(visage::Canvas& canvas) override {
        if (const auto* placed = layout())
            drawPlate(canvas, context_, *placed);
    }

  private:
    // What a plate's layout depends on besides its text.
    struct Key {
        const visage::Frame* owner = nullptr;
        visage::Bounds at;
        int param = -1;
        float width = 0.0f, height = 0.0f, dpi = 0.0f, scale = 0.0f;
        bool operator==(const Key&) const = default;
    };

    // placeTip's plate, wrapped and measured again only when the control, where it sits, its text, the editor's size
    // or the display's scale changes: while a tip shows, a frame costs a comparison.
    const TipLayout* layout() {
        const auto& tip = context_.tip;
        if (!context_.tipDue() || !tip.owner->isDrawing())
            return nullptr;
        const auto at = tip.owner->positionInWindow();
        const visage::Bounds owner(at.x, at.y, tip.owner->width(), tip.owner->height());
        const Key key{tip.owner, owner, tip.param, width(), height(), dpiScale(), context_.scale};
        if (!placed_ || !(key == key_) || tip.text != text_) {
            placed_ = placePlate(context_, key.at, tip.text, key.width, key.height, key.dpi);
            placed_->param = tip.param;
            key_ = key;
            text_ = tip.text;
        }
        return &*placed_;
    }

    bool shown_ = false;
    visage::Bounds box_;
    Key key_;
    std::string text_;
    std::optional<TipLayout> placed_;
};
} // namespace

std::unique_ptr<Panel> makeTipOverlay(Context& context) { return std::make_unique<TipOverlay>(context); }

} // namespace hba::kit
