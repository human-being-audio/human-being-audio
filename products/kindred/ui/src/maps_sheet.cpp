// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The maps sheet over the map, and the notice bar under it (map.h).
#include "map.h"

#include <hba/kit/controls.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace kd::ui {

namespace {

using Look = hba::kit::TextButton::Look;

constexpr float kInset = 14.0f, kHeadH = 36.0f, kRowH = 48.0f, kFootH = 48.0f;
constexpr float kNoticeH = 30.0f, kNoticeGap = 10.0f; // the notice bar, and its gap above the box's edge
constexpr float kCountW = 120.0f;                     // a row's right column: its sounds, or its mapping's progress

std::string countWords(int n) {
    std::string s = std::to_string(n);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3)
        s.insert(static_cast<std::size_t>(i), ",");
    return s + (n == 1 ? " sound" : " sounds");
}

std::string joined(const std::vector<std::string>& folders) {
    std::string out;
    for (const auto& f : folders)
        out += (out.empty() ? "" : "  \xc2\xb7  ") + f;
    return out;
}

class MapsSheet final : public visage::Frame, public Live {
  public:
    MapsSheet(Context& ctx, std::function<void()> close)
        : ctx_(ctx), close_(std::move(close)), done_(
                                                   ctx, "Done", [this] { close_(); }, 11.0f),
          add_(
              ctx, "Map a Folder…", [&ctx] { ctx.model.chooseFolder(); }, 11.5f),
          stop_(ctx, "Stop Mapping", [&ctx] { ctx.model.cancelScan(); }, 11.0f) {
        setName("Maps");
        setAcceptsKeystrokes(true);
        done_.setLook(Look::framed);
        add_.setLook(Look::primary);
        stop_.setLook(Look::framed);
        addChild(&done_);
        addChild(&add_);
        addChild(&stop_);
        stop_.setVisible(false);
        ctx_.live.push_back(this);
    }
    ~MapsSheet() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isVisible())
            return;
        const bool scanning = ctx_.model.scan().scanning;
        if (stop_.isVisible() != scanning)
            stop_.setVisible(scanning);
        add_.setEnabled(!scanning);
        if (footerY() != laidFooter_)
            resized();
        if (drawKey() != drawn_)
            redraw();
    }

    void resized() override {
        laidFooter_ = footerY();
        const float by = laidFooter_ + (px(kFootH) - px(28.0f)) * 0.5f;
        done_.setBounds(width() - px(kInset) - px(64.0f), px(7.0f), px(64.0f), px(22.0f));
        add_.setBounds(px(kInset), by, px(150.0f), px(28.0f));
        stop_.setBounds(width() - px(kInset) - px(110.0f), by, px(110.0f), px(28.0f));
    }

    void draw(visage::Canvas& canvas) override {
        drawn_ = drawKey();
        const auto& t = ctx_.theme;
        const auto& m = ctx_.model;
        const float w = width(), r = px(6.0f), th = std::max(1.0f, px(1.0f));
        canvas.setColor(0xff0e0e10u);
        canvas.roundedRectangle(0.0f, 0.0f, w, height(), r);
        canvas.setColor(t.accentA(0.55f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, height(), r, th);
        caps(canvas, ctx_, "Maps", px(kInset), px(8.0f), px(20.0f), 1.0f, 9.0f, visage::Font::kLeft, 0.0f, t.accent);
        caps(canvas, ctx_, "Each map holds the sounds of its folders, placed by how they sound", px(kInset + 48.0f),
             px(8.0f), px(20.0f), 0.36f, 8.5f);
        hline(canvas, px(kInset), px(kHeadH), w - 2.0f * px(kInset), th, t.inkA(0.07f));

        const auto list = m.maps();
        const auto scan = m.scan();
        if (list.empty()) {
            text(canvas, ctx_, "No maps yet. Map a folder: every sound in it is heard and placed by how it sounds.",
                 px(kInset), px(kHeadH + 14.0f), w - 2.0f * px(kInset), px(20.0f), 11.5f, 0.55f);
        }
        canvas.saveState();
        canvas.trimClampBounds(0.0f, px(kHeadH), w, footerY() - px(kHeadH));
        for (std::size_t i = 0; i < list.size(); ++i)
            drawRow(canvas, list[i], static_cast<int>(i), scan);
        canvas.restoreState();
        hline(canvas, px(kInset), footerY(), w - 2.0f * px(kInset), th, t.inkA(0.07f));
        if (focusCue_.visible)
            hba::ui::drawKeyboardFocus(canvas, *this, ctx_.scale);
    }

    void mouseMove(const visage::MouseEvent& e) override { hoverAt(e.position); }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        action_ = Action::none;
        confirm_.clear();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        hoverAt(e.position);
        const auto list = ctx_.model.maps();
        if (hover_ < 0 || hover_ >= static_cast<int>(list.size()))
            return;
        const MapEntry& map = list[static_cast<std::size_t>(hover_)];
        selected_ = hover_;
        switch (action_) {
        case Action::again:
            ctx_.model.refreshMap(map.id);
            return;
        case Action::forget:
            if (confirm_ == map.id) {
                ctx_.model.removeMap(map.id);
                confirm_.clear();
                selected_ = -1;
            } else {
                confirm_ = map.id;
            }
            return;
        case Action::none:
            open(map);
            return;
        }
    }
    bool mouseWheel(const visage::MouseEvent& e) override {
        const float most =
            std::max(0.0f, static_cast<float>(ctx_.model.maps().size()) * px(kRowH) - (footerY() - px(kHeadH)));
        const bool precise = e.precise_wheel_delta_y != e.wheel_delta_y;
        const float rows = precise ? e.precise_wheel_delta_y * 4.0f : e.wheel_delta_y;
        scroll_ = std::clamp(scroll_ - rows * px(kRowH), 0.0f, most);
        return true;
    }

    // Up and Down step through the maps, Return opens the one picked, Escape closes the sheet.
    bool keyPress(const visage::KeyEvent& key) override {
        using visage::KeyCode;
        const auto list = ctx_.model.maps();
        switch (key.keyCode()) {
        case KeyCode::Up:
        case KeyCode::Down: {
            if (list.empty())
                return true;
            focusCue_.keyboardUsed();
            const int at = selected_ < 0 ? openIndex(list) : selected_;
            selected_ = std::clamp(at + (key.keyCode() == KeyCode::Up ? -1 : 1), 0, static_cast<int>(list.size()) - 1);
            return true;
        }
        case KeyCode::Return:
            if (selected_ < 0 || selected_ >= static_cast<int>(list.size()))
                return false;
            open(list[static_cast<std::size_t>(selected_)]);
            return true;
        case KeyCode::Escape:
            close_();
            return true;
        default:
            return false;
        }
    }
    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }

  private:
    enum class Action { none, again, forget };
    struct RowBoxes {
        float y = 0.0f;
        visage::Bounds again, forget;
    };

    float px(float v) const { return ctx_.px(v); }

    // Above the notice bar while one shows, so the two never overlap.
    float footerY() const {
        const float notice = ctx_.model.scan().notice.empty() ? 0.0f : px(kNoticeH + kNoticeGap);
        return height() - px(kFootH) - notice;
    }

    static int openIndex(const std::vector<MapEntry>& list) {
        for (std::size_t i = 0; i < list.size(); ++i)
            if (list[i].open)
                return static_cast<int>(i);
        return 0;
    }

    RowBoxes boxes(int row) const {
        RowBoxes b;
        b.y = px(kHeadH) + static_cast<float>(row) * px(kRowH) - scroll_;
        const float right = width() - px(kInset) - px(kCountW) - px(16.0f);
        const float fw = hba::kit::capsWidth(ctx_, "Forget it?", 9.0f) + px(12.0f);
        const float aw = hba::kit::capsWidth(ctx_, "Map again", 9.0f) + px(12.0f);
        b.forget = {right - fw, b.y + px(12.0f), fw, px(24.0f)};
        b.again = {right - fw - px(8.0f) - aw, b.y + px(12.0f), aw, px(24.0f)};
        return b;
    }

    void hoverAt(visage::Point p) {
        const auto list = ctx_.model.maps();
        int row = -1;
        if (p.y >= px(kHeadH) && p.y < footerY())
            row = static_cast<int>(std::floor((p.y - px(kHeadH) + scroll_) / px(kRowH)));
        if (row >= static_cast<int>(list.size()))
            row = -1;
        Action action = Action::none;
        if (row >= 0) {
            const auto b = boxes(row);
            const auto& map = list[static_cast<std::size_t>(row)];
            const bool busy = ctx_.model.scan().scanning;
            if (!busy && b.again.contains(p))
                action = Action::again;
            else if (!busy && !map.open && b.forget.contains(p))
                action = Action::forget;
            if (map.id != confirm_)
                confirm_.clear();
        }
        if (row != hover_ || action != action_) {
            hover_ = row;
            action_ = action;
            setCursorStyle(row >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        }
    }

    void open(const MapEntry& map) {
        if (map.sounds == 0)
            return;
        ctx_.model.openMap(map.id);
        close_();
    }

    void drawRow(visage::Canvas& canvas, const MapEntry& map, int row, const ScanStatus& scan) const {
        const auto& t = ctx_.theme;
        const auto b = boxes(row);
        const float w = width(), x = px(kInset), th = std::max(1.0f, px(1.0f));
        const bool hot = row == hover_, picked = row == selected_ && focusCue_.visible;
        const bool mapping = scan.scanning && scan.map == map.id;
        if (hot || picked) {
            canvas.setColor(t.inkA(hot ? 0.04f : 0.06f));
            canvas.roundedRectangle(x - px(6.0f), b.y + px(3.0f), w - 2.0f * x + px(12.0f), px(kRowH - 6.0f), px(4.0f));
        }
        if (map.open) {
            canvas.setColor(t.accent);
            canvas.rectangle(x - px(6.0f), b.y + px(3.0f), px(2.0f), px(kRowH - 6.0f));
        }
        const float right = w - x - px(kCountW);
        const float nameRight = hot && !mapping && !scan.scanning ? b.again.x() - px(10.0f) : right - px(16.0f);
        const float nameW = std::min(textWidth(ctx_, map.name, 12.5f, Weight::medium), nameRight - x - px(60.0f));
        text(canvas, ctx_, hba::kit::fitText(ctx_, map.name, nameW, 12.5f, Weight::medium), x + px(6.0f),
             b.y + px(7.0f), nameW, px(18.0f), 12.5f, map.open ? 1.0f : 0.85f, Weight::medium);
        if (map.open)
            caps(canvas, ctx_, "Open", x + px(14.0f) + nameW, b.y + px(7.0f), px(18.0f), 0.9f, 8.5f,
                 visage::Font::kLeft, 0.0f, t.accent);
        const std::string folders = joined(map.folders);
        text(canvas, ctx_, hba::kit::fitText(ctx_, folders, nameRight - x - px(6.0f), 10.5f), x + px(6.0f),
             b.y + px(25.0f), nameRight - x - px(6.0f), px(16.0f), 10.5f, 0.45f);
        if (mapping) {
            const float bw = px(kCountW), by = b.y + px(28.0f);
            caps(canvas, ctx_, scan.stage, right, b.y + px(9.0f), px(14.0f), 0.6f, 8.5f);
            tabular(canvas, ctx_, std::to_string(std::lround(scan.done * 100.0f)) + "%", right, b.y + px(9.0f),
                    px(14.0f), 10.5f, 0.6f, Weight::regular, visage::Font::kRight, bw);
            canvas.setColor(t.inkA(0.08f));
            canvas.roundedRectangle(right, by, bw, px(4.0f), px(2.0f));
            canvas.setColor(t.accent);
            canvas.roundedRectangle(right, by, std::max(px(4.0f), bw * scan.done), px(4.0f), px(2.0f));
        } else {
            const std::string count = map.sounds > 0 ? countWords(map.sounds) : "Not mapped yet";
            if (map.offline > 0 || map.checking) {
                const bool all = static_cast<std::size_t>(map.offline) == map.folders.size();
                caps(canvas, ctx_,
                     map.checking ? "Checking folders"
                     : all        ? "Offline"
                                  : "Partly offline",
                     right, b.y + px(6.0f), px(18.0f), 1.0f, 9.5f, visage::Font::kRight, px(kCountW), t.alert);
            }
            text(canvas, ctx_, count, right, b.y + (map.offline || map.checking ? px(9.0f) : 0.0f), px(kCountW),
                 px(kRowH), 11.0f, 0.5f, Weight::regular, visage::Font::kRight);
        }
        if (hot && !scan.scanning) {
            drawAction(canvas, b.again, "Map again", action_ == Action::again, false);
            if (!map.open) {
                const bool asking = confirm_ == map.id;
                drawAction(canvas, b.forget, asking ? "Forget it?" : "Forget", action_ == Action::forget, asking);
            }
        }
        if (row > 0)
            hline(canvas, x, b.y, w - 2.0f * x, th, t.inkA(0.045f));
    }

    void drawAction(visage::Canvas& canvas, const visage::Bounds& b, const char* label, bool hot, bool alert) const {
        const auto& t = ctx_.theme;
        const unsigned colour = alert ? t.alert : hba::kit::kInk;
        canvas.setColor(hba::ui::colour::withAlpha(colour, hot ? 0.45f : 0.2f));
        canvas.roundedRectangleBorder(b.x(), b.y(), b.width(), b.height(), px(4.0f), std::max(1.0f, px(1.0f)));
        caps(canvas, ctx_, label, b.x(), b.y(), b.height(), hot || alert ? 0.95f : 0.65f, 9.0f, visage::Font::kCenter,
             b.width(), colour);
    }

    std::uint64_t drawKey() const {
        const auto& m = ctx_.model;
        Key k;
        for (const auto& map : m.maps()) {
            k(map.id)(map.name)(map.sounds)(map.open)(map.offline)(map.checking);
            for (const auto& f : map.folders)
                k(f);
        }
        const auto scan = m.scan();
        k(scan.scanning)(std::lround(scan.done * 100.0f))(scan.stage)(scan.map)(scan.notice.empty());
        k(hover_)(static_cast<int>(action_))(confirm_)(selected_)(scroll_)(focusCue_.visible);
        k(width())(height())(ctx_.scale)(ctx_.displayScale());
        return k.value();
    }

    Context& ctx_;
    std::function<void()> close_;
    hba::kit::TextButton done_, add_, stop_;
    int hover_ = -1, selected_ = -1;
    Action action_ = Action::none;
    std::string confirm_; // the map whose Forget was pressed once
    float scroll_ = 0.0f, laidFooter_ = -1.0f;
    hba::ui::FocusVisibility focusCue_;
    std::uint64_t drawn_ = 0;
};

class NoticeBar final : public visage::Frame, public Live {
  public:
    explicit NoticeBar(Context& ctx)
        : ctx_(ctx), action_(
                         ctx, "Rebuild",
                         [&ctx] {
                             if (ctx.model.scan().retry)
                                 ctx.model.retrySamples();
                             else
                                 ctx.model.rebuildMap();
                         },
                         11.0f),
          dismiss_(ctx, "Dismiss", [&ctx] { ctx.model.dismissNotice(); }, 11.0f) {
        setName("Notice");
        action_.setLook(Look::primary);
        dismiss_.setLook(Look::framed);
        addChild(&action_);
        action_.setVisible(false);
        addChild(&dismiss_);
        ctx_.live.push_back(this);
    }
    ~NoticeBar() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        const auto scan = ctx_.model.scan();
        if (isVisible() != !scan.notice.empty())
            setVisible(!scan.notice.empty());
        const bool action = scan.rebuild || scan.retry;
        const bool offered = action_.isVisible() != action;
        action_.setLabel(scan.retry ? "Retry" : "Rebuild");
        if (offered)
            action_.setVisible(action);
        if ((offered || scan.notice != drawn_) && isVisible())
            redraw();
    }
    void resized() override {
        const float w = ctx_.px(76.0f), y = ctx_.px(4.0f), h = height() - ctx_.px(8.0f);
        dismiss_.setBounds(width() - ctx_.px(6.0f) - w, y, w, h);
        action_.setBounds(dismiss_.x() - ctx_.px(8.0f) - w, y, w, h);
    }
    void draw(visage::Canvas& canvas) override {
        drawn_ = ctx_.model.scan().notice;
        const auto& t = ctx_.theme;
        const float r = ctx_.px(5.0f);
        canvas.setColor(0xf2121215u);
        canvas.roundedRectangle(0.0f, 0.0f, width(), height(), r);
        canvas.setColor(hba::ui::colour::withAlpha(t.alert, 0.6f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, width(), height(), r, std::max(1.0f, ctx_.px(1.0f)));
        canvas.setColor(t.alert);
        const float d = ctx_.px(6.0f);
        canvas.circle(ctx_.px(12.0f), (height() - d) * 0.5f, d);
        const auto& first = action_.isVisible() ? action_ : dismiss_;
        const float tx = ctx_.px(26.0f), tw = first.x() - tx - ctx_.px(8.0f);
        text(canvas, ctx_, hba::kit::fitText(ctx_, drawn_, tw, 11.0f), tx, 0.0f, tw, height(), 11.0f, 0.9f);
    }

  private:
    Context& ctx_;
    hba::kit::TextButton action_, dismiss_;
    std::string drawn_;
};

} // namespace

std::unique_ptr<visage::Frame> makeMapsSheet(Context& context, std::function<void()> close) {
    return std::make_unique<MapsSheet>(context, std::move(close));
}

std::unique_ptr<visage::Frame> makeNoticeBar(Context& context) { return std::make_unique<NoticeBar>(context); }

float noticeBarHeight() { return kNoticeH; }
float noticeBarGap() { return kNoticeGap; }

} // namespace kd::ui
