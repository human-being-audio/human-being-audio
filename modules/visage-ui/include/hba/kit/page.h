// SPDX-License-Identifier: GPL-3.0-or-later
// A deck page. Every product's pages follow one grammar, in the studio's 1280-wide deck: an eyebrow and a
// title with the page's choices down the left; the picture in the centre, which is the control
// (display(): a Graph with handles); the values it moves compact on the right, two columns of four
// (valueAt()). Pages whose scale is itself the information (a modulator's rate in note values) stack
// engraved tapes in the centre instead (tape()), and envelopeZone() puts an envelope where it is asked.
// In a narrow column (Context::narrow) the same parts stand one under another across it: the tabs or eyebrow and the
// title, then what is placed (the picture first), each row of the deck a row here, then the values in the deck's
// columns and rows, the tapes, and the choices.
#pragma once

#include "controls.h"
#include "graph.h"
#include "pads.h"

#include <hba/ui/accessible_controls.h>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hba::kit {

// The deck's columns, in design pixels.
inline constexpr float kLeftX = 60.0f, kLeftW = 284.0f;
inline constexpr float kCentreX = 372.0f, kCentreW = 488.0f;
inline constexpr float kRightX = 924.0f, kRightW = 296.0f;
// The picture's place in the 281-high deck, and the compact values' two columns of four beside it.
inline constexpr float kPlotTop = 14.0f, kPlotH = 256.0f;
inline constexpr float kValueW = 136.0f, kValueGap = 24.0f, kValueTop = 17.0f, kValuePitch = 58.0f;

class Page : public Panel, public hba::ui::DescribedGroup {
  public:
    Context& context() { return context_; }
    Page(Context& ctx, std::string eyebrow, std::function<std::string()> title)
        : Panel(ctx), eyebrow_(std::move(eyebrow)), title_(std::move(title)) {}

    Tape& tape(int id, const char* label = nullptr, bool right = false) {
        auto& t = add<Tape>(context_, id, label ? std::string(label) : std::string());
        (right ? tapesRight_ : tapes_).push_back(&t);
        twoColumn_ = twoColumn_ || right;
        return t;
    }

    TokenRow& tokens(int id, const char* caption = nullptr, float size = 12.0f, float gap = 14.0f) {
        auto& row = add<TokenRow>(context_, id, size, gap, size + 12.0f);
        left_.push_back({&row, &row, caption ? std::string(caption) : std::string(), 0.0f});
        left_.back().line = size + 10.0f;
        return row;
    }

    // Choices that are not a parameter, down the left with the page's other choices (kit ChoiceRow).
    ChoiceRow& choices(std::function<std::vector<std::string>()> items, std::function<int()> selected,
                       std::function<void(int)> pick, const char* caption = nullptr, float size = 12.0f,
                       float gap = 14.0f) {
        auto& row =
            add<ChoiceRow>(context_, std::move(items), std::move(selected), std::move(pick), size, gap, size + 12.0f);
        left_.push_back({&row, nullptr, caption ? std::string(caption) : std::string(), 0.0f});
        left_.back().preferred = [&row](float w) { return row.preferredHeight(w); };
        left_.back().line = size + 10.0f;
        return row;
    }
    // Any frame down the left, `height` design pixels tall (a row of buttons).
    void leftFrame(visage::Frame& frame, float height, const char* caption = nullptr, float w = 0.0f) {
        left_.push_back({&frame, nullptr, caption ? std::string(caption) : std::string(), height, w});
    }

    Chooser& chooser(int id, const char* caption) {
        auto& c = add<Chooser>(context_, id, caption);
        left_.push_back({&c, nullptr, {}, 22.0f});
        return c;
    }

    Toggle& toggle(int id, const char* label) {
        auto& t = add<Toggle>(context_, id, label);
        left_.push_back({&t, nullptr, {}, 20.0f});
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
    // envelopeZone (which sets onLayout) calls it first. In a narrow column it stands across it at its height,
    // beside the frames placed at the same top.
    void place(visage::Frame& frame, float x, float y, float w, float h) {
        placeWide(frame, x, y, w, h);
        blocks_.push_back({&frame, x, y, w, h});
    }
    // A frame opened over the page (a browser), at its place in the deck; over the whole page in a narrow column.
    void cover(visage::Frame& frame, float x, float y, float w, float h) {
        placeWide(frame, x, y, w, h);
        covers_.push_back(&frame);
    }
    // Frames the page lays out itself in the deck (its own onLayout), in a narrow column side by side in a row
    // `height` design pixels tall, after its choices.
    void narrowRow(std::vector<visage::Frame*> frames, float height) {
        narrowRows_.push_back({std::move(frames), height});
    }

    // A value beside the picture, read, typed, stepped, right-clicked and dropped on: label, number and
    // the rail with its modulation, and a dot where the routes play it (for those the product reports).
    Tape& value(int id, const char* label, float x, float y, float w = kValueW) {
        auto& t = add<Tape>(context_, id, label ? std::string(label) : std::string());
        t.setCompact(true);
        if (context_.model.reportsPlayed(id))
            t.setLive([&model = context_.model, id] { return model.played(id); });
        placeWide(t, x, y, w, 46.0f);
        values_.push_back({&t, x, y});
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
        left_.push_back({&t, nullptr, {}, 46.0f, w});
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
        g.animate = [&model = context_.model] { return model.sounding(); };
        return g;
    }

    // `name` is what a screen reader calls the row: what its tabs choose.
    void setTabs(std::vector<std::string> items, std::function<int()> selected, std::function<void(int)> onSelect,
                 std::string name = {}) {
        tabs_ = &add<TabRow>(context_, std::move(items), std::move(selected), std::move(onSelect), 9.8f, 16.0f);
        tabs_->setName(std::move(name));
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
    float narrowHeight(float width) const override {
        return const_cast<Page*>(this)->arrangeNarrow(px(width), false) / context_.scale;
    }
    // Where a row `height` tall placed after the left column goes: just below it, or with fingers a finger's square
    // below its last row.
    float rowAfter(float height) const {
        const float y = leftBottom_ + px(2.0f);
        return context_.touch ? std::max(y, lastCentre_ + hba::ui::TouchRouter::kTarget + 1.0f - height * 0.5f) : y;
    }

    void resized() override {
        if (context_.narrow) {
            arrangeNarrow(width(), true);
            return;
        }
        headerX_ = px(kLeftX);
        eyebrowY_ = px(24.0f);
        titleY_ = px(44.0f);
        titleSize_ = 31.0f;
        titleW_ = px(kLeftW + 20.0f);
        if (tabs_)
            tabs_->setBounds(px(kLeftX), px(21.0f), px(kLeftW), px(20.0f));
        // With fingers the rows sit a finger's square apart, and the description gives them its room.
        const bool touch = context_.touch;
        float y = px(title_ ? (touch ? 90.0f : 98.0f) : 52.0f);
        roleLines_.clear();
        if (!role_.empty() && title_ && !touch) { // wrapped to the column, as it is drawn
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
        if (!tabs_)
            caps(canvas, context_, eyebrow_, headerX_, eyebrowY_, px(12.0f), 0.5f);
        if (title_)
            text(canvas, context_, drawnTitle_.empty() ? title_() : drawnTitle_,
                 context_.narrow ? headerX_ - px(1.0f) : px(kLeftX - 1.0f), titleY_, titleW_, px(titleSize_ + 9.0f),
                 titleSize_, 1.0f, Weight::semibold);
        for (std::size_t i = 0; i < roleLines_.size(); ++i)
            text(canvas, context_, roleLines_[i], px(kLeftX), px(88.0f + 17.0f * static_cast<float>(i)),
                 px(kLeftW + 20.0f), px(17.0f), 11.5f, 0.5f);
        for (const auto& item : left_) {
            if (!item.caption.empty())
                caps(canvas, context_, item.caption, context_.narrow ? item.frame->x() : px(kLeftX),
                     item.frame->y() - px(15.0f), px(12.0f), 0.42f, 8.5f);
        }
        float noteY = leftBottom_ + px(2.0f);
        for (std::size_t start = 0; start <= note_.size() && !note_.empty();) {
            const auto end = std::min(note_.find('\n', start), note_.size());
            text(canvas, context_, note_.substr(start, end - start), headerX_, noteY, titleW_, px(16.0f), 11.0f, 0.4f);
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
    // In design pixels: a narrow column's margin and the gap between what stands side by side in it.
    static constexpr float kNarrowMargin = 16.0f, kNarrowGap = 12.0f;
    // The least a value is given across in a narrow column, in design pixels: its name and number read whole.
    static constexpr float kNarrowValueW = 120.0f;
    // The room left over what stands in a narrow column, for the caption a page draws over it.
    static constexpr float kNarrowCaption = 10.0f;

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
                item.frame->setBounds(x, y, context_.narrow ? std::min(across, w) : across, h);
            centre = y + h - line * 0.5f;
            y += h + px(item.row || item.preferred ? 8.0f : 5.0f);
        }
        if (apply) {
            leftBottom_ = y;
            lastCentre_ = centre;
        }
        return y;
    }

    // The page in a narrow column `w` across (in the window's pixels), its frames placed where `apply`: how tall it is.
    float arrangeNarrow(float w, bool apply) {
        const float margin = px(kNarrowMargin), gap = px(kNarrowGap), inner = std::max(0.0f, w - 2.0f * margin);
        // A row a finger presses keeps a finger's square from the next.
        const float fingerRow = context_.touch ? hba::ui::TouchRouter::kSquare + 2.0f : 0.0f;
        float y = px(14.0f);
        if (apply) {
            headerX_ = margin;
            titleSize_ = 22.0f;
            titleW_ = inner;
            roleLines_.clear();
        }
        if (tabs_) {
            // With fingers, tabs that wrap stand a square apart, and what follows gives them the room.
            const float wrapped = context_.touch ? tabs_->preferredHeight(inner) : 0.0f;
            if (apply)
                tabs_->setBounds(margin, y, inner, std::max({px(20.0f), fingerRow - px(4.0f), wrapped}));
            y += std::max({px(28.0f), fingerRow, wrapped + px(4.0f)});
        } else {
            if (apply)
                eyebrowY_ = y;
            y += px(16.0f);
        }
        if (title_) {
            if (apply)
                titleY_ = y;
            y += px(40.0f);
        }

        // What is placed, a row for each top it has in the deck, side by side as there, each with room for a caption
        // over it.
        y += px(kNarrowCaption);
        std::vector<const Block*> blocks;
        for (const auto& b : blocks_)
            blocks.push_back(&b);
        std::stable_sort(blocks.begin(), blocks.end(), [](const Block* a, const Block* b) { return a->y < b->y; });
        for (std::size_t i = 0; i < blocks.size();) {
            std::size_t end = i;
            float across = 0.0f, tall = 0.0f;
            while (end < blocks.size() && blocks[end]->y == blocks[i]->y) {
                across += blocks[end]->w;
                tall = std::max(tall, blocks[end]->h);
                ++end;
            }
            std::stable_sort(blocks.begin() + static_cast<std::ptrdiff_t>(i),
                             blocks.begin() + static_cast<std::ptrdiff_t>(end),
                             [](const Block* a, const Block* b) { return a->x < b->x; });
            const float room = inner - gap * static_cast<float>(end - i - 1);
            // A picture keeps the shape it has in the deck, never taller than its width.
            const float scaleDown = std::min(1.0f, room / px(across));
            float rowH =
                std::max(std::min(px(tall), std::max(px(tall) * scaleDown, room * 0.55f)), fingerRow - px(4.0f));
            float x = margin;
            // A panel alone on its row that lays itself out in a narrow column is as tall as it asks.
            const auto* own = end - i == 1 ? dynamic_cast<const Panel*>(blocks[i]->frame) : nullptr;
            const float asked = own != nullptr ? px(own->narrowHeight(room / context_.scale)) : 0.0f;
            if (asked > 0.0f)
                rowH = asked;
            for (std::size_t k = i; k < end; ++k) {
                const float bw = room * blocks[k]->w / std::max(1.0f, across);
                const float bh =
                    blocks[k]->h == tall ? rowH : std::max(rowH * blocks[k]->h / tall, fingerRow - px(4.0f));
                if (apply)
                    blocks[k]->frame->setBounds(x, y, bw, bh);
                x += bw + gap;
            }
            y += rowH + gap + px(kNarrowCaption);
            i = end;
        }

        // The values, in the deck's columns and rows.
        if (!values_.empty()) {
            std::vector<float> xs, ys;
            for (const auto& v : values_) {
                xs.push_back(v.x);
                ys.push_back(v.y);
            }
            const auto distinct = [](std::vector<float>& list) {
                std::sort(list.begin(), list.end());
                list.erase(std::unique(list.begin(), list.end()), list.end());
            };
            distinct(xs);
            distinct(ys);
            // The deck's own columns where up to three fit across, each kNarrowValueW wide at least; otherwise every
            // value in reading order, two to a row.
            const bool ownColumns = xs.size() <= 3 && inner >= static_cast<float>(xs.size()) * px(kNarrowValueW);
            const float columns = ownColumns ? static_cast<float>(xs.size()) : 2.0f;
            const float columnW = (inner - gap * (columns - 1.0f)) / columns;
            const float pitch = std::max(px(56.0f), fingerRow);
            std::vector<const Value*> order;
            for (const auto& v : values_)
                order.push_back(&v);
            std::stable_sort(order.begin(), order.end(),
                             [](const Value* a, const Value* b) { return a->y != b->y ? a->y < b->y : a->x < b->x; });
            float rows = 0.0f;
            for (std::size_t i = 0; i < order.size(); ++i) {
                const Value& v = *order[i];
                const auto column = ownColumns
                                        ? static_cast<float>(std::lower_bound(xs.begin(), xs.end(), v.x) - xs.begin())
                                        : static_cast<float>(i % 2);
                const auto row = ownColumns
                                     ? static_cast<float>(std::lower_bound(ys.begin(), ys.end(), v.y) - ys.begin())
                                     : static_cast<float>(i / 2);
                rows = std::max(rows, row + 1.0f);
                if (apply)
                    v.tape->setBounds(margin + column * (columnW + gap), y + row * pitch, columnW, px(46.0f));
            }
            y += rows * pitch + px(4.0f);
        }

        for (auto* list : {&tapes_, &tapesRight_})
            for (Tape* t : *list) {
                if (apply)
                    t->setBounds(margin, y, inner, px(46.0f));
                y += std::max(px(56.0f), fingerRow);
            }

        y = layLeft(margin, inner, y + px(6.0f), apply);

        // The page's own rows, each a finger's row clear of what stands above it, its frames centred in it.
        if (!narrowRows_.empty())
            y += fingerRow * 0.5f;
        for (const auto& row : narrowRows_) {
            const float h = px(row.height), tall = std::max(h, fingerRow);
            const auto n = static_cast<float>(row.frames.size());
            const float each = (inner - gap * (n - 1.0f)) / n;
            float x = margin;
            for (auto* frame : row.frames) {
                if (apply)
                    frame->setBounds(x, y + (tall - h) * 0.5f, each, h);
                x += each + gap;
            }
            y += tall + px(8.0f);
        }
        // The last row keeps half a finger's square from what stands under the page.
        y += std::max(px(14.0f), fingerRow * 0.5f);

        if (!covers_.empty())
            y = std::max(y, px(kCoverHeight));
        // A cover showing that lays itself out in the column (the shape browser) is as tall as it needs.
        for (const auto* frame : covers_)
            if (const auto* panel = dynamic_cast<const Panel*>(frame); panel != nullptr && frame->isVisible())
                y = std::max(y, px(panel->narrowHeight(w / context_.scale)));
        if (apply)
            for (auto* frame : covers_)
                frame->setBounds(0.0f, 0.0f, w, std::max(height(), y));
        return y;
    }

    // How tall a narrow page with a frame over it is at least: room for what covers it.
    static constexpr float kCoverHeight = 420.0f;

    struct Block {
        visage::Frame* frame;
        float x, y, w, h;
    };
    struct Value {
        Tape* tape;
        float x, y;
    };
    struct NarrowRow {
        std::vector<visage::Frame*> frames;
        float height;
    };

    struct LeftItem {
        visage::Frame* frame;
        TokenRow* row;
        std::string caption;
        float height;
        float width = 0.0f;                         // 0: the column's
        std::function<float(float)> preferred = {}; // a row whose height follows its width (ChoiceRow)
        float line = 0.0f;                          // one row of its words, 0 for a frame that has none
    };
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
    std::vector<NarrowRow> narrowRows_;
    // Where draw() puts the eyebrow and the title, and the title's size: set in resized().
    float headerX_ = 0.0f, eyebrowY_ = 0.0f, titleY_ = 0.0f, titleW_ = 0.0f, titleSize_ = 31.0f;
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
