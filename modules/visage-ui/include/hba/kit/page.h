// SPDX-License-Identifier: GPL-3.0-or-later
// A deck page. Every product's pages follow one grammar, in the studio's 1280-wide deck: an eyebrow and a
// title with the page's choices down the left; the picture in the centre, which is the control
// (display(): a Graph with handles); the values it moves compact on the right, two columns of four
// (valueAt()). Pages whose scale is itself the information (a modulator's rate in note values) stack
// engraved tapes in the centre instead (tape()), and envelopeZone() puts an envelope where it is asked.
// In a narrow window (Context::narrow) the same parts are turned in leaves (narrow.h): the picture stays and the rest
// comes in the groups the page names as it adds them (group()), each group's rows in one order: what is placed, the
// values, the tapes, then the choices.
#pragma once

#include "controls.h"
#include "graph.h"
#include "narrow.h"
#include "pads.h"

#include <hba/ui/accessible_controls.h>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace hba::kit {

// The deck's columns, in design pixels.
inline constexpr float kLeftX = 60.0f, kLeftW = 284.0f;
inline constexpr float kCentreX = 372.0f, kCentreW = 488.0f;
inline constexpr float kRightX = 924.0f, kRightW = 296.0f;
// The picture's place in the 281-high deck, and the compact values' two columns of four beside it.
inline constexpr float kDeckH = 281.0f, kPlotTop = 14.0f, kPlotH = 256.0f;
inline constexpr float kValueW = 136.0f, kValueGap = 24.0f, kValueTop = 17.0f, kValuePitch = 58.0f;

class Page : public Panel, public hba::ui::DescribedGroup {
  public:
    Context& context() { return context_; }
    Page(Context& ctx, std::string eyebrow, std::function<std::string()> title)
        : Panel(ctx), eyebrow_(std::move(eyebrow)), title_(std::move(title)) {}

    // In a narrow window, what is added from here on stands in this group, under this name. Groups come in the order
    // they are first named, and one can be named again to add to it.
    void group(const std::string& name);
    // The page's picture there, which stays while its leaves turn, and its leaf's name where it needs one of its own.
    // display() makes its graph the picture.
    void picture(visage::Frame& frame, std::string name);
    // A frame only the design has room for: what it does, another part of the narrow page does.
    void wideOnly(visage::Frame& frame);
    // A frame only a narrow window shows, in the group being added to: made the first time one does, so a desktop
    // never has it. As tall as `height`, in design pixels.
    void narrowOnly(std::function<std::unique_ptr<visage::Frame>()> make, Span height);
    // A frame over the whole page that draws some of its groups itself: each a row whose bounds, in the frame, it is
    // told, and nothing while the row's leaf is not showing. The first is the page's picture where `picture` names it.
    struct DrawnRow {
        std::string group;
        std::function<Span(float width)> height; // the window's pixels
        std::function<void(std::optional<visage::Bounds>)> place;
    };
    void drawn(visage::Frame& frame, std::vector<DrawnRow> rows, std::string picture = {});
    // Shows or hides one of the page's frames for the page's own reasons (a mode that has no use for it), whichever
    // leaf shows.
    void setShown(visage::Frame& frame, bool shown);

    Tape& tape(int id, const char* label = nullptr, bool right = false) {
        auto& t = add<Tape>(context_, id, label ? std::string(label) : std::string());
        (right ? tapesRight_ : tapes_).push_back(&t);
        tapeGroups_.push_back({&t, group_});
        twoColumn_ = twoColumn_ || right;
        return t;
    }

    TokenRow& tokens(int id, const char* caption = nullptr, float size = 12.0f, float gap = 14.0f) {
        auto& row = add<TokenRow>(context_, id, size, gap, size + 12.0f);
        addLeft({&row, &row, caption ? std::string(caption) : std::string(), 0.0f}).line = size + 10.0f;
        return row;
    }

    // Choices that are not a parameter, down the left with the page's other choices (kit ChoiceRow).
    ChoiceRow& choices(std::function<std::vector<std::string>()> items, std::function<int()> selected,
                       std::function<void(int)> pick, const char* caption = nullptr, float size = 12.0f,
                       float gap = 14.0f) {
        auto& row =
            add<ChoiceRow>(context_, std::move(items), std::move(selected), std::move(pick), size, gap, size + 12.0f);
        auto& item = addLeft({&row, nullptr, caption ? std::string(caption) : std::string(), 0.0f});
        item.preferred = [&row](float w) { return row.preferredHeight(w); };
        item.line = size + 10.0f;
        return row;
    }
    // Any frame down the left, `height` design pixels tall (a row of buttons).
    void leftFrame(visage::Frame& frame, float height, const char* caption = nullptr, float w = 0.0f) {
        addLeft({&frame, nullptr, caption ? std::string(caption) : std::string(), height, w});
    }

    Chooser& chooser(int id, const char* caption) {
        auto& c = add<Chooser>(context_, id, caption);
        addLeft({&c, nullptr, {}, 22.0f}).shares = kNarrowChooserW;
        return c;
    }

    Toggle& toggle(int id, const char* label) {
        auto& t = add<Toggle>(context_, id, label);
        addLeft({&t, nullptr, {}, 20.0f}).shares = kNarrowToggleW;
        return t;
    }

    template <ParamEnum E> Tape& tape(E id, const char* label = nullptr, bool right = false) {
        return tape(static_cast<int>(id), label, right);
    }
    template <ParamEnum E>
    TokenRow& tokens(E id, const char* caption = nullptr, float size = 12.0f, float gap = 14.0f) {
        return tokens(static_cast<int>(id), caption, size, gap);
    }
    template <ParamEnum E> Chooser& chooser(E id, const char* caption) {
        return chooser(static_cast<int>(id), caption);
    }
    template <ParamEnum E> Toggle& toggle(E id, const char* label) { return toggle(static_cast<int>(id), label); }

    // Lays a frame out with the page, in design pixels. Chains onto onLayout, so a page that calls
    // envelopeZone (which sets onLayout) calls it first. In a narrow window it is a row of its group, beside the frames
    // placed at the same top, with `over` left free above it for a caption the page draws. Frames that take turns at
    // one place (setShown) share one there too.
    void place(visage::Frame& frame, float x, float y, float w, float h, float over = 0.0f) {
        placeWide(frame, x, y, w, h);
        blocks_.push_back({&frame, x, y, w, h, over, group_});
    }
    // A frame opened over the page (a browser), at its place in the deck; over the whole page in a narrow window.
    void cover(visage::Frame& frame, float x, float y, float w, float h) {
        placeWide(frame, x, y, w, h);
        covers_.push_back(&frame);
    }
    // Frames the page lays out itself in the deck (its own onLayout), in a narrow window side by side in a row of their
    // group, `height` design pixels tall, after its choices.
    void narrowRow(std::vector<visage::Frame*> frames, float height) {
        narrowRows_.push_back({std::move(frames), height, group_});
    }

    // A value beside the picture, read, typed, stepped, right-clicked and dropped on: label, number and
    // the rail with its modulation, and a dot where the routes play it (for those the product reports).
    Tape& value(int id, const char* label, float x, float y, float w = kValueW) {
        auto& t = add<Tape>(context_, id, label ? std::string(label) : std::string());
        t.setCompact(true);
        if (context_.model.reportsPlayed(id))
            t.setLive([&model = context_.model, id] { return model.played(id); });
        placeWide(t, x, y, w, 46.0f);
        values_.push_back({&t, x, y, w, group_});
        return t;
    }
    // ... in the right-hand zone's two columns (0, 1) and four rows (0..3).
    Tape& valueAt(int id, const char* label, int column, int row, float top = kValueTop) {
        return value(id, label, kRightX + static_cast<float>(column) * (kValueW + kValueGap),
                     top + static_cast<float>(row) * kValuePitch);
    }
    // ... down the left with the page's choices, below them (so a role line moves it down with them).
    Tape& leftValue(int id, const char* label, float w = 200.0f) {
        auto& t = add<Tape>(context_, id, label ? std::string(label) : std::string());
        t.setCompact(true);
        if (context_.model.reportsPlayed(id))
            t.setLive([&model = context_.model, id] { return model.played(id); });
        addLeft({&t, nullptr, {}, 46.0f, w}).value = true;
        return t;
    }
    template <ParamEnum E> Tape& leftValue(E id, const char* label, float w = 200.0f) {
        return leftValue(static_cast<int>(id), label, w);
    }
    template <ParamEnum E> Tape& value(E id, const char* label, float x, float y, float w = kValueW) {
        return value(static_cast<int>(id), label, x, y, w);
    }
    template <ParamEnum E> Tape& valueAt(E id, const char* label, int column, int row, float top = kValueTop) {
        return valueAt(static_cast<int>(id), label, column, row, top);
    }

    // The page's picture. While a note sounds, modulation moves what it draws (often through parameters
    // it has no handle for), so it redraws every frame then; silent, only when something it watches
    // changes.
    Graph& display(float x = kCentreX, float y = kPlotTop, float w = kCentreW, float h = kPlotH) {
        auto& g = add<Graph>(context_);
        place(g, x, y, w, h);
        picture(g, "Curve");
        if (y == kPlotTop && h == kPlotH)
            toFoot(g);
        g.animate = [&model = context_.model] { return model.sounding(); };
        return g;
    }

    // A placed frame that reaches as far from the deck's foot as the design has it: a deck grown for fingers gives it
    // the room.
    void toFoot(visage::Frame& frame) {
        onLayout = [this, &frame, before = std::move(onLayout)] {
            if (before)
                before();
            if (context_.touch)
                frame.setBounds(
                    frame.x(), frame.y(), frame.width(),
                    std::max(frame.height(), height() - frame.y() - context_.footPx(kDeckH - kPlotTop - kPlotH)));
        };
    }

    // `name` is what a screen reader calls the row: what its tabs choose.
    void setTabs(std::vector<std::string> items, std::function<int()> selected, std::function<void(int)> onSelect,
                 std::string name = {}) {
        tabs_ = &add<TabRow>(context_, std::move(items), std::move(selected), std::move(onSelect), 9.8f, 16.0f);
        tabs_->setName(std::move(name));
    }
    // Tabs a page has in a narrow window alone, where nothing else that shows leads to the pages beside it (the
    // sources are on a leaf of their own); the design keeps its eyebrow.
    void setNarrowTabs(std::vector<std::string> items, std::function<int()> selected, std::function<void(int)> onSelect,
                       std::string name = {}) {
        setTabs(std::move(items), std::move(selected), std::move(onSelect), std::move(name));
        narrowTabs_ = true;
        setShown(*tabs_, false);
    }

    void setNote(std::string note) { note_ = std::move(note); }
    // What this page is for, in one plain sentence under the title, wrapped once to the column; the choices move
    // down to make room. A screen reader reads it as the page's description.
    void setRole(std::string role) { role_ = std::move(role); }

    std::string groupTitle() const override {
        if (!title_)
            return eyebrow_;
        return drawnTitle_.empty() ? title_() : drawnTitle_;
    }
    std::string_view groupDescription() const override { return role_; }

    // Hooks for the right-hand zone.
    std::function<void(visage::Canvas&)> onDraw;
    std::function<void()> onLayout;
    std::function<bool()> onTick; // return true to repaint

    float leftBottom() const { return leftBottom_; }

    // For NarrowLayout, `width` across in the window's pixels. Its own tabs' row, 0 where it has none; its picture; its
    // groups; and whether something opened over the page has the whole of it.
    float narrowTabsHeight() const;
    std::optional<NarrowPicture> narrowPicture(float width) const;
    std::vector<NarrowGroup> narrowGroups(float width);
    bool covered() const;
    // What stands where, in the page: its tabs and picture, the names over its groups (`captions`, their left end and
    // top), and the frames of the leaf that shows. Every other frame is put away.
    struct NarrowPlace {
        std::optional<visage::Bounds> tabs, picture;
        std::vector<std::pair<std::string, visage::Point>> captions;
        std::vector<visage::Frame*> shown;
    };
    void placeNarrow(NarrowPlace place);
    // The names of the page's frames that no group, picture or wideOnly holds.
    std::vector<std::string> strays() const;

    // Where a row `height` tall placed after the left column goes: just below it, or with fingers a finger's square
    // below its last row.
    float rowAfter(float height) const {
        const float y = leftBottom_ + px(2.0f);
        return context_.touch ? std::max(y, lastCentre_ + hba::ui::TouchRouter::kTarget + 1.0f - height * 0.5f) : y;
    }

    void resized() override {
        if (context_.narrow)
            return; // NarrowLayout places its frames
        leaveNarrow();
        if (tabs_)
            tabs_->setBounds(px(kLeftX), px(21.0f), px(kLeftW), px(20.0f));
        // With fingers the rows sit a finger's square apart, and the description gives them its room where there are
        // any.
        const bool touch = context_.touch;
        float y = px(title_ ? (touch ? 90.0f : 98.0f) : 52.0f);
        roleLines_.clear();
        if (!role_.empty() && title_ && (!touch || left_.empty())) { // wrapped to the column, as it is drawn
            std::string line;
            std::size_t at = 0;
            while (at <= role_.size()) {
                const std::size_t space = std::min(role_.find(' ', at), role_.size());
                const std::string word = role_.substr(at, space - at);
                const std::string trial = line.empty() ? word : line + " " + word;
                if (!line.empty() && textWidth(context_, trial, 11.5f) > px(kLeftW + 20.0f) && roleLines_.empty()) {
                    roleLines_.push_back(line);
                    line = word;
                } else {
                    line = trial;
                }
                at = space + 1;
            }
            if (!line.empty())
                roleLines_.push_back(line);
            y += px(17.0f * static_cast<float>(roleLines_.size()) + 4.0f);
        }
        layLeft(px(kLeftX), px(kLeftW), y, true);

        const auto stack = [&](std::vector<Tape*>& list, float x, float width_) {
            const auto n = list.size();
            const float pitch = n <= 4 ? 64.0f : (n == 5 ? 52.0f : 44.0f);
            for (std::size_t i = 0; i < n; ++i)
                list[i]->setBounds(px(x), px(17.0f + pitch * static_cast<float>(i)), px(width_), px(46.0f));
        };
        if (twoColumn_) {
            for (auto* list : {&tapes_, &tapesRight_})
                for (Tape* t : *list)
                    t->setLabelWidth(128.0f);
        }
        if (tapesRight_.empty()) {
            stack(tapes_, kCentreX, kCentreW);
        } else { // two equal columns of scales
            const float colW = (kRightX + kRightW - kCentreX - 44.0f) * 0.5f;
            stack(tapes_, kCentreX, colW);
            stack(tapesRight_, kCentreX + colW + 44.0f, colW);
        }
        if (onLayout)
            onLayout();
    }

    void tick() override {
        if (!isDrawing()) // a page that is not showing measures and animates nothing
            return;
        bool dirty = false;
        if (title_) {
            auto t = title_();
            if (t != drawnTitle_) {
                drawnTitle_ = std::move(t);
                dirty = true;
            }
        }
        if (onTick && onTick())
            dirty = true;
        if (dirty)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        if (context_.narrow) {
            drawNarrow(canvas);
            return;
        }
        if (!tabs_ || narrowTabs_)
            caps(canvas, context_, eyebrow_, px(kLeftX), px(24.0f), px(12.0f), 0.5f);
        if (title_)
            text(canvas, context_, drawnTitle_.empty() ? title_() : drawnTitle_, px(kLeftX - 1.0f), px(44.0f),
                 px(kLeftW + 20.0f), px(40.0f), 31.0f, 1.0f, Weight::semibold);
        for (std::size_t i = 0; i < roleLines_.size(); ++i)
            text(canvas, context_, roleLines_[i], px(kLeftX), px(88.0f + 17.0f * static_cast<float>(i)),
                 px(kLeftW + 20.0f), px(17.0f), 11.5f, 0.5f);
        for (const auto& item : left_) {
            if (!item.caption.empty())
                caps(canvas, context_, item.caption, px(kLeftX), item.frame->y() - px(15.0f), px(12.0f), 0.42f, 8.5f);
        }
        float noteY = leftBottom_ + px(2.0f);
        for (std::size_t start = 0; start <= note_.size() && !note_.empty();) {
            const auto end = std::min(note_.find('\n', start), note_.size());
            text(canvas, context_, note_.substr(start, end - start), px(kLeftX), noteY, px(kLeftW + 20.0f), px(16.0f),
                 11.0f, 0.4f);
            noteY += px(16.0f);
            start = end + 1;
        }
        if (onDraw)
            onDraw(canvas);
    }

    using Panel::px;
    template <class Child, class... Args> Child& own(Args&&... args) { return add<Child>(std::forward<Args>(args)...); }
    visage::Frame* adopt(std::unique_ptr<visage::Frame> panel) {
        auto* raw = panel.get();
        addChild(raw);
        adopted_.push_back(std::move(panel));
        return raw;
    }

  private:
    // In design pixels, the least each is given across in a narrow window, its words read whole: a value, a toggle and
    // a chooser.
    static constexpr float kNarrowValueW = 110.0f, kNarrowToggleW = 176.0f, kNarrowChooserW = 236.0f;

    void placeWide(visage::Frame& frame, float x, float y, float w, float h) {
        auto before = std::move(onLayout);
        onLayout = [this, &frame, before = std::move(before), x, y, w, h] {
            if (before)
                before();
            frame.setBounds(px(x), px(y), px(w), px(h));
        };
    }

    // The choices down a column at `x`, `w` across, from `y`: with fingers a finger's square apart.
    float layLeft(float x, float w, float y, bool apply) {
        const bool touch = context_.touch;
        float centre = -hba::ui::TouchRouter::kTarget;
        for (auto& item : left_) {
            if (!item.caption.empty())
                y += px(15.0f);
            const float h = item.row         ? item.row->preferredHeight(w)
                            : item.preferred ? item.preferred(w)
                                             : px(item.height);
            // Words wrapped onto rows are pressed from the first row's middle to the last one's.
            const float line = item.line > 0.0f ? std::min(h, px(item.line)) : h;
            if (touch)
                y = std::max(y, centre + hba::ui::TouchRouter::kTarget + 1.0f - line * 0.5f);
            const float across = item.width > 0.0f ? px(item.width) : w;
            if (apply)
                item.frame->setBounds(x, y, across, h);
            centre = y + h - line * 0.5f;
            y += h + px(item.row || item.preferred ? 8.0f : 5.0f);
        }
        if (apply) {
            leftBottom_ = y;
            lastCentre_ = centre;
        }
        return y;
    }

    struct Block {
        visage::Frame* frame;
        float x, y, w, h, over;
        int group;
    };
    struct Value {
        Tape* tape;
        float x, y, w;
        int group;
    };
    struct OwnRow {
        std::vector<visage::Frame*> frames;
        float height;
        int group;
    };
    struct LateFrame {
        std::function<std::unique_ptr<visage::Frame>()> make;
        Span height;
        int group;
        visage::Frame* frame = nullptr;
    };
    struct Drawn {
        visage::Frame* frame = nullptr;
        std::vector<DrawnRow> rows;
        std::string picture;
    };

    struct LeftItem {
        visage::Frame* frame;
        TokenRow* row;
        std::string caption;
        float height;
        float width = 0.0f;                         // 0: the column's
        std::function<float(float)> preferred = {}; // a row whose height follows its width (ChoiceRow)
        float line = 0.0f;                          // one row of its words, 0 for a frame that has none
        int group = -1;
        float shares = 0.0f; // narrow: how wide it is at least beside others of its kind, 0 for a row of its own
        bool value = false;  // narrow: it stands with the values
    };
    LeftItem& addLeft(LeftItem item) {
        item.group = group_;
        left_.push_back(std::move(item));
        return left_.back();
    }

    void addBlockRows(NarrowGroup& group, int index, float width);
    void addValueRows(NarrowGroup& group, int index, float width);
    void addChoiceRows(NarrowGroup& group, int index, float width);
    // Every frame a narrow window places or puts away.
    std::vector<visage::Frame*> managed() const;
    void applyShown(visage::Frame& frame);
    void leaveNarrow();
    void drawNarrow(visage::Canvas& canvas);
    std::string eyebrow_;
    std::function<std::string()> title_;
    std::string drawnTitle_, note_, role_;
    float lastCentre_ = 0.0f;
    std::vector<std::string> roleLines_;
    std::vector<LeftItem> left_;
    std::vector<Tape*> tapes_, tapesRight_;
    std::vector<std::unique_ptr<visage::Frame>> adopted_;
    TabRow* tabs_ = nullptr;
    float leftBottom_ = 0.0f;
    bool twoColumn_ = false;
    std::vector<Block> blocks_;
    std::vector<Value> values_;
    std::vector<visage::Frame*> covers_;
    std::vector<OwnRow> narrowRows_;
    std::vector<std::pair<Tape*, int>> tapeGroups_;
    std::vector<LateFrame> late_;
    std::vector<visage::Frame*> wideOnly_;
    Drawn drawn_;
    std::vector<std::string> groups_;
    int group_ = -1; // the one being added to
    visage::Frame* picture_ = nullptr;
    std::string pictureName_;
    std::set<const visage::Frame*> turned_, off_; // not on the leaf that shows, and hidden by the page itself
    std::vector<std::pair<std::string, visage::Point>> captions_;
    bool narrowed_ = false;
    bool narrowTabs_ = false; // tabs_ shows in a narrow window alone
};

// A page whose context is the product's own (so its code sees its own model and focus).
template <class ProductContext> class PageOf : public Page {
  public:
    PageOf(ProductContext& ctx, std::string eyebrow, std::function<std::string()> title)
        : Page(ctx, std::move(eyebrow), std::move(title)), product_(ctx) {}
    ProductContext& ctx() { return product_; }

  private:
    ProductContext& product_;
};

inline std::string choiceName(const Context& ctx, int id) {
    const auto& s = ctx.model.param(id);
    const auto idx = static_cast<std::size_t>(
        std::clamp(static_cast<int>(std::lround(ctx.model.get(id))), 0, static_cast<int>(s.choices.size()) - 1));
    return std::string(s.choices[idx]);
}

// A small share gauge: label, value, hairline.
inline void gauge(visage::Canvas& canvas, const Context& ctx, float x, float y, float w, const char* label, int value,
                  float fraction) {
    text(canvas, ctx, label, x, y, w, ctx.px(15.0f), 11.5f, 0.9f, Weight::medium);
    text(canvas, ctx, std::to_string(value), x, y, w, ctx.px(15.0f), 11.5f, 0.9f, Weight::regular,
         visage::Font::kRight);
    hline(canvas, x, y + ctx.px(22.0f), w, std::max(1.0f, ctx.px(1.0f)), ctx.theme.inkA(0.16f));
    canvas.setColor(ctx.theme.inkA(0.95f));
    canvas.rectangle(x, y + ctx.px(21.0f), w * std::clamp(fraction, 0.0f, 1.0f), ctx.px(2.0f));
}

// An envelope you drag, with its four times read out under it. By default it fills the right-hand
// zone; a page whose picture is the envelope puts it wherever it likes.
inline void envelopeZone(Page& page, const char* caption, int a, int d, int s, int r, std::function<float()> live,
                         float top = 40.0f, float graphHeight = 108.0f, float left = kRightX, float width = kRightW) {
    Context& ctx = page.context();
    auto& graph = page.own<EnvGraph>(ctx, std::array<int, 4>{a, d, s, r}, std::move(live));
    page.onLayout = [&page, &graph, top, graphHeight, left, width] {
        graph.setBounds(page.px(left - 4.0f), page.px(top), page.px(width + 8.0f), page.px(graphHeight));
    };
    const std::string cap = caption;
    page.onDraw = [&page, &ctx, cap, a, d, s, r, top, graphHeight, left, width](visage::Canvas& canvas) {
        caps(canvas, ctx, cap, page.px(left), page.px(top - 16.0f), page.px(12.0f), 0.5f);
        const std::array<std::pair<const char*, int>, 4> cells{{{"A", a}, {"D", d}, {"S", s}, {"R", r}}};
        const float pitch = std::max(76.0f, width / 4.0f);
        for (std::size_t i = 0; i < cells.size(); ++i) {
            const float x = page.px(left + static_cast<float>(i) * pitch), y = page.px(top + graphHeight + 12.0f);
            const float presence = ctx.model.inPlay(cells[i].second) ? 1.0f : kOutOfPlay;
            caps(canvas, ctx, cells[i].first, x, y + page.px(1.5f), page.px(12.0f), 0.45f * presence);
            text(canvas, ctx, ctx.model.format(cells[i].second, ctx.model.get(cells[i].second)), x + page.px(14.0f), y,
                 page.px(60.0f), page.px(15.0f), 11.0f, 0.85f * presence);
        }
    };
    page.onTick = [&ctx, a, d, s, r, last = 0.0f]() mutable {
        float sum = ctx.model.get(a) + ctx.model.get(d) * 1.3f + ctx.model.get(s) * 1.7f + ctx.model.get(r) * 2.1f;
        for (const int id : {a, d, s, r})
            sum = sum * 1.1f + (ctx.model.inPlay(id) ? 0.0f : 0.37f);
        const bool changed = sum != last;
        last = sum;
        return changed;
    };
}

template <ParamEnum E>
void envelopeZone(Page& page, const char* caption, E a, E d, E s, E r, std::function<float()> live, float top = 40.0f,
                  float graphHeight = 108.0f, float left = kRightX, float width = kRightW) {
    envelopeZone(page, caption, static_cast<int>(a), static_cast<int>(d), static_cast<int>(s), static_cast<int>(r),
                 std::move(live), top, graphHeight, left, width);
}
template <ParamEnum E> std::string choiceName(const Context& ctx, E id) {
    return choiceName(ctx, static_cast<int>(id));
}

} // namespace hba::kit
