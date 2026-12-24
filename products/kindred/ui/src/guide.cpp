// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The first steps, over an empty map (map.h).
#include "map.h"

#include <hba/kit/controls.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>

namespace kd::ui {

namespace {

using Look = hba::kit::TextButton::Look;

constexpr float kInset = 28.0f, kStepsY = 112.0f, kStepGap = 24.0f, kLineH = 16.0f, kBodySize = 11.0f;
constexpr float kButtonsH = 32.0f;

struct Step {
    const char* title;
    const char* body;
};

constexpr std::array<Step, 3> kSteps{{
    {"Map a folder", "Choose a folder of your samples. Each sound is heard on this computer and placed by how it "
                     "sounds; the files stay where they are."},
    {"Listen across the map", "Press a dot to hear it. Sounds that sound alike lie close together: pin one and the "
                              "list beside it shows its nearest kin."},
    {"Build the kit", "Drag a sound onto a pad, or press New Kit to fill every unlocked pad from the map by its "
                      "family. The pattern plays them."},
}};

// `s` broken into lines no wider than `width` at the size it is drawn at, a word too long for a line on its own.
std::vector<std::string> wrapped(const Context& ctx, const std::string& s, float width, float size) {
    std::vector<std::string> lines;
    std::istringstream in(s);
    std::string line;
    for (std::string word; in >> word;) {
        const std::string longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && textWidth(ctx, longer, size) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = longer;
        }
    }
    if (!line.empty())
        lines.push_back(line);
    return lines;
}

class Guide final : public visage::Frame, public Live {
  public:
    Guide(Context& ctx, std::function<bool()> covered)
        : ctx_(ctx), covered_(std::move(covered)),
          map_(
              ctx, "Map a Folder…", [&ctx] { ctx.model.chooseFolder(); }, 12.0f),
          later_(ctx, "Not Now", [this] { dismiss(); }, 11.5f) {
        setName("First steps");
        setAcceptsKeystrokes(true);
        map_.setLook(Look::primary);
        later_.setLook(Look::framed);
        addChild(&map_);
        addChild(&later_);
        ctx_.live.push_back(this);
    }
    ~Guide() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        const bool show = !dismissed_ && ctx_.model.map().sounds.empty() && !covered_();
        if (isVisible() != show)
            setVisible(show);
        if (!show)
            return;
        const bool scanning = ctx_.model.scan().scanning;
        if (map_.isVisible() == scanning)
            map_.setVisible(!scanning);
        if (buttonsY() != laidButtons_)
            resized();
        if (drawKey() != drawn_)
            redraw();
    }

    void resized() override {
        const float y = laidButtons_ = buttonsY();
        map_.setBounds(px(kInset), y, px(170.0f), px(kButtonsH));
        later_.setBounds(px(kInset) + px(180.0f), y, px(96.0f), px(kButtonsH));
    }

    void draw(visage::Canvas& canvas) override {
        drawn_ = drawKey();
        const auto& t = ctx_.theme;
        const float w = width(), x = px(kInset), r = px(6.0f), th = std::max(1.0f, px(1.0f));
        canvas.setColor(0xff0e0e10u);
        canvas.roundedRectangle(0.0f, 0.0f, w, height(), r);
        canvas.setColor(t.inkA(0.1f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, height(), r, th);

        caps(canvas, ctx_, "First steps", x, px(20.0f), px(16.0f), 1.0f, 9.0f, visage::Font::kLeft, 0.0f, t.accent);
        text(canvas, ctx_, "Your sounds, placed by how they sound", x, px(40.0f), w - 2.0f * x, px(28.0f), 19.0f, 0.95f,
             Weight::medium);
        text(canvas, ctx_, "Kindred brings no sounds of its own: it maps yours, and builds kits from them.", x,
             px(70.0f), w - 2.0f * x, px(18.0f), 11.5f, 0.5f);

        const float colW = (w - 2.0f * x - 2.0f * px(kStepGap)) / 3.0f;
        for (std::size_t i = 0; i < kSteps.size(); ++i) {
            const float cx = x + static_cast<float>(i) * (colW + px(kStepGap));
            drawStep(canvas, kSteps[i], static_cast<int>(i) + 1, cx, px(kStepsY), colW);
        }

        const auto scan = ctx_.model.scan();
        if (scan.scanning) {
            const float y = buttonsY(), bw = px(170.0f);
            const std::string pct = std::to_string(std::lround(scan.done * 100.0f)) + "%";
            caps(canvas, ctx_, scan.stage, x, y, px(16.0f), 0.65f, 9.0f);
            tabular(canvas, ctx_, pct, x, y, px(16.0f), 11.0f, 0.65f, Weight::regular, visage::Font::kRight, bw);
            canvas.setColor(t.inkA(0.08f));
            canvas.roundedRectangle(x, y + px(22.0f), bw, px(4.0f), px(2.0f));
            canvas.setColor(t.accent);
            canvas.roundedRectangle(x, y + px(22.0f), std::max(px(4.0f), bw * scan.done), px(4.0f), px(2.0f));
        }
    }

    // Return maps a folder; Escape puts the guide away.
    bool keyPress(const visage::KeyEvent& key) override {
        if (key.keyCode() == visage::KeyCode::Return && !ctx_.model.scan().scanning) {
            ctx_.model.chooseFolder();
            return true;
        }
        if (key.keyCode() == visage::KeyCode::Escape) {
            dismiss();
            return true;
        }
        return false;
    }

  private:
    float px(float v) const { return ctx_.px(v); }

    // Above the notice bar while one shows, as the maps sheet's are.
    float buttonsY() const {
        const float notice = ctx_.model.scan().notice.empty() ? 0.0f : px(noticeBarHeight() + noticeBarGap());
        return height() - px(kInset) - px(kButtonsH) - notice;
    }

    void dismiss() {
        dismissed_ = true;
        setVisible(false);
    }

    void drawStep(visage::Canvas& canvas, const Step& step, int number, float x, float y, float w) const {
        const auto& t = ctx_.theme;
        const float d = px(22.0f), th = std::max(1.0f, px(1.0f));
        canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.7f));
        canvas.ring(x, y, d, th);
        tabular(canvas, ctx_, std::to_string(number), x, y, d, 11.0f, 1.0f, Weight::medium, visage::Font::kCenter, d,
                t.accent);
        text(canvas, ctx_, step.title, x + d + px(10.0f), y, w - d - px(10.0f), d, 13.0f, 0.95f, Weight::medium);
        float ly = y + d + px(12.0f);
        for (const auto& line : wrapped(ctx_, step.body, w, kBodySize)) {
            text(canvas, ctx_, line, x, ly, w, px(kLineH), kBodySize, 0.6f);
            ly += px(kLineH);
        }
    }

    std::uint64_t drawKey() const {
        const auto scan = ctx_.model.scan();
        Key k;
        k(scan.scanning)(std::lround(scan.done * 100.0f))(scan.stage)(scan.notice.empty());
        k(width())(height())(ctx_.scale)(ctx_.displayScale());
        return k.value();
    }

    Context& ctx_;
    std::function<bool()> covered_;
    hba::kit::TextButton map_, later_;
    bool dismissed_ = false;
    float laidButtons_ = -1.0f;
    std::uint64_t drawn_ = 0;
};

} // namespace

std::unique_ptr<visage::Frame> makeGuide(Context& context, std::function<bool()> covered) {
    return std::make_unique<Guide>(context, std::move(covered));
}

} // namespace kd::ui
