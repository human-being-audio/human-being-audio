// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "gallery.h"
#include "pictures.h"

#include <embedded/dp_brand.h>
#include <hba/dsp/picture_grid.h>
#include <hba/kit/hotspot.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace dp::ui {

void Context::browse(int filter) {
    browsing = browsing == filter ? -1 : filter;
    bank = voice(*this, filter).source;
    setFocus(filter == 0 ? Focus::filter1 : Focus::filter2);
}

// The arrows walk the tiles in reading order. The host keeps its original, interleaved indices.
void stepVoice(Context& ctx, int filter, int direction) {
    static constexpr auto order = [] {
        std::array<FilterChoice, kVoices.size()> choices{};
        std::size_t n = 0;
        for (std::size_t bank = 0; bank < kBrands.size(); ++bank)
            for (std::size_t i = 0; i < kVoices.size(); ++i)
                if (static_cast<std::size_t>(kVoices[i].source) == bank)
                    choices[n++] = {static_cast<int>(i)};
        return choices;
    }();
    const auto current = std::find(order.begin(), order.end(), selected(ctx, filter)) - order.begin();
    constexpr auto count = static_cast<int>(order.size());
    selectVoice(ctx, filter, order[static_cast<std::size_t>((current + direction + count) % count)]);
}

void selectVoice(Context& ctx, int filter, FilterChoice choice) {
    if (ctx.browsing == filter)
        ctx.bank = voice(choice).source;
    auto& model = ctx.model;
    const auto instrument = instrumentParam(filter);
    const auto studio = filterParam(filter, FilterField::model);
    const bool setStudio = !choice.instrument() && choice.index != choiceOf(ctx, studio);
    const bool setInstrument = choice.instrument() != choiceOf(ctx, instrument);
    if (!setStudio && !setInstrument)
        return;
    if (setStudio)
        ctx.settle(studio);
    if (setInstrument)
        ctx.settle(instrument);
    if (setStudio && setInstrument)
        model.beginPair(studio, instrument);
    else
        model.begin(setStudio ? studio : instrument);
    if (setStudio)
        model.set(studio, static_cast<float>(choice.index));
    if (setInstrument)
        model.set(instrument, static_cast<float>(choice.instrument()));
    if (setStudio && setInstrument)
        model.endPair(studio, instrument);
    else
        model.end(setStudio ? studio : instrument);
}

namespace {
using hba::kit::Hotspot;
using hba::ui::colour::withAlpha;
constexpr int kSources = static_cast<int>(kBrands.size());
constexpr int kCells = 16;

constexpr int kDone = kSources + kCells;
constexpr auto kCounts = [] {
    std::array<int, kSources> counts{};
    for (const auto& v : kVoices)
        ++counts[static_cast<std::size_t>(v.source)];
    return counts;
}();
static_assert(std::ranges::all_of(kCounts, [](int n) { return n > 0 && n <= kCells; }),
              "Each bank needs enough tiles for its filters");

unsigned tint(Source source) {
    constexpr std::array<float, kSources> hues{12.0f, 194.0f, kHue, 278.0f, 250.0f};
    return hba::kit::oklchArgb(hues[static_cast<std::size_t>(source)], 0.8f, 0.15f);
}

struct Marks {
    std::array<visage::Svg, kSources> svg{
        visage::Svg(brand::hba_2x9_mark_on_dark_svg), visage::Svg(brand::tract_form_mark_on_dark_svg),
        visage::Svg(brand::diptych_mark_on_dark_svg), visage::Svg(brand::nitride_mark_on_dark_svg),
        visage::Svg(brand::kymogram_mark_on_dark_svg)};
    void draw(visage::Canvas& canvas, Source source, float x, float y, float size) {
        auto& mark = svg[static_cast<std::size_t>(source)];
        const int side = static_cast<int>(std::round(size));
        if (mark.width() != static_cast<float>(side))
            mark.setDimensions(side, side, 1.0f);
        canvas.svg(mark, x, y, size, size);
    }
};

// The slot colour follows the signal through the circuit. The instrument mark stays with the model.
class Selectors final : public Panel {
  public:
    explicit Selectors(Context& ctx) : Panel(ctx) {
        for (int f = 0; f < kFilterCount; ++f) {
            auto& spot = add<Hotspot>(
                ctx,
                [&ctx, f] {
                    const auto& v = voice(ctx, f);
                    return std::string(ctx.browsing == f ? "Close" : "Browse") + " Filter " + std::to_string(f + 1) +
                           ", " + std::string(brandName(v.source)) + " " + std::string(v.title);
                },
                [&ctx, f] { ctx.browse(f); });
            buttons_.push_back(&spot);
            spot.setRow(&buttons_);
        }
    }
    void resized() override {
        across_ = 0.5f * (std::round(width() / context_.scale) - kGap);
        for (int f = 0; f < 2; ++f)
            buttons_[static_cast<std::size_t>(f)]->setBounds(px(left(f)), 0, px(across_), height());
    }
    void tick() override {
        Key key;
        key(context_.browsing);
        for (int f = 0; f < 2; ++f)
            key(selected(context_, f).index)(context_.model.get(filterParam(f, FilterField::on)));
        if (key.value() == key_)
            return;
        key_ = key.value();
        for (auto* button : buttons_)
            button->sync();
        redraw();
    }
    void mouseMove(const visage::MouseEvent& e) override {
        const int hover = at(e.position.x);
        if (hover_ != hover) {
            hover_ = hover;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        const int f = at(e.position.x);
        if (e.isLeftButton() && f >= 0)
            context_.browse(f);
    }
    void draw(visage::Canvas& canvas) override {
        for (int f = 0; f < 2; ++f) {
            const float x = px(left(f)), w = px(across_), h = height();
            const auto& v = voice(context_, f);
            const auto light = filterColour(f);
            const bool open = context_.browsing == f;
            const bool on = flagOf(context_, filterParam(f, FilterField::on));
            canvas.setColor(withAlpha(light, open ? 0.15f : hover_ == f ? 0.11f : 0.048f));
            canvas.roundedRectangle(x, 0, w, h, px(5));
            canvas.setColor(withAlpha(light, open ? 0.8f : hover_ == f ? 0.5f : 0.2f));
            canvas.roundedRectangleBorder(x, 0, w, h, px(5), std::max(1.0f, px(1)));
            marks_.draw(canvas, v.source, x + px(10), px(8), px(22));
            caps(canvas, context_,
                 std::to_string(f + 1) + "  /  " + std::string(brandName(v.source)) + (on ? "" : "  ·  OFF"),
                 x + px(43), px(4), px(11), 0.95f, 8.2f, visage::Font::kLeft, 0, light);
            text(canvas, context_, std::string(v.title), x + px(43), px(15), px(across_ - 70.0f), px(19), 13.5f,
                 on ? 1.0f : 0.6f, Weight::semibold);
            canvas.setColor(withAlpha(light, 0.87f));
            const float cy = h / 2.0f, cx = x + w - px(17), dy = px(open ? -2.0f : 2.0f);
            for (float d : {-4.0f, 4.0f})
                canvas.segment(cx + px(d), cy - dy, cx, cy + dy, px(1.5f), true);
        }
    }

  private:
    static constexpr float kGap = 10.0f; // between the two buttons
    float left(int f) const { return static_cast<float>(f) * (across_ + kGap); }
    int at(float x) const { return x < px(across_) ? 0 : (x >= px(left(1)) ? 1 : -1); }
    float across_ = 0.0f; // each button's width
    std::vector<Hotspot*> buttons_;
    Marks marks_;
    int hover_ = -1;
    std::uint64_t key_ = 0;
};

struct Box {
    float x, y, w, h;
    bool contains(float a, float b) const { return a >= x && b >= y && a < x + w && b < y + h; }
};

// One panel in place of the two graphs, or over the page in a narrow window. The deck below keeps sounding, drawing and
// editing the selected model. With fingers the banks stand along the top, and the filters share what is under them.
class Gallery final : public Panel {
  public:
    explicit Gallery(Context& ctx) : Panel(ctx) {
        setName("Filter browser");
        setAcceptsKeystrokes(true);
        for (int i = 0; i <= kDone; ++i) {
            auto& spot = add<Hotspot>(ctx, [this, i] { return label(i); }, [this, i] { pick(i); });
            spots_[static_cast<std::size_t>(i)] = &spot;
            spot.setRow(&row_);
        }
    }

    void tick() override {
        if (!isDrawing() || context_.browsing < 0) {
            filter_ = -1;
            return;
        }
        const auto now = selected(context_, context_.browsing);
        const bool opening = filter_ != context_.browsing;
        const bool rebuild = opening || source_ != context_.bank || rate_ != context_.model.filterRate();
        const auto other = selected(context_, 1 - context_.browsing);
        if (!rebuild && choice_ == now && other_ == other)
            return;
        filter_ = context_.browsing;
        if (opening) {
            hover_ = -1;
            setAcceptsKeystrokes(!context_.touch); // a finger presses its tiles, never the gaps between them
            if (!context_.touch)
                requestKeyboardFocus();
        }
        choice_ = now;
        other_ = other;
        if (rebuild) {
            rate_ = context_.model.filterRate();
            show(context_.bank);
            return;
        }
        // Host automation must not replace the bank under the pointer.
        for (auto* spot : row_)
            spot->sync();
        redraw();
    }
    void resized() override {
        for (int i = 0; i <= kDone; ++i) {
            const auto b = box(i);
            spots_[static_cast<std::size_t>(i)]->setBounds(px(b.x), px(b.y), px(b.w), px(b.h));
        }
    }
    void mouseMove(const visage::MouseEvent& e) override {
        const int hover = hit(e);
        if (hover != hover_) {
            hover_ = hover;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.isLeftButton())
            pick(hit(e));
    }

    void draw(visage::Canvas& canvas) override {
        if (filter_ < 0)
            return;
        const auto& t = context_.theme;
        const auto light = tint(source_);
        canvas.setColor(t.bg);
        canvas.rectangle(0, 0, width(), height());
        if (!context_.touch) {
            caps(canvas, context_,
                 "FILTER " + std::to_string(filter_ + 1) + "    /    " + std::to_string(kVoices.size()) + " MODELS",
                 px(12), px(8), px(15), 1.0f, 9.0f, visage::Font::kLeft, 0, filterColour(filter_));
            caps(canvas, context_, std::string(brandName(source_)) + "   /   " + std::to_string(count_), px(211), px(8),
                 px(15), 0.98f, 9.0f, visage::Font::kLeft, 0, light);
            text(canvas, context_, "Reference curves   ·   1 kHz   /   50% resonance   /   35% shape", px(420), px(5),
                 px(540), px(20), 11.0f, 0.76f);
        } else if (!oneRow()) {
            caps(canvas, context_,
                 "FILTER " + std::to_string(filter_ + 1) + "    /    " + std::to_string(kVoices.size()) + " MODELS",
                 0.0f, 0.5f * px(finger()) - px(7.5f), px(15), 1.0f, 9.0f, visage::Font::kLeft, 0,
                 filterColour(filter_));
        }
        for (int i = 0; i <= kDone; ++i) {
            if (!visible(i))
                continue;
            const auto b = box(i);
            const float x = px(b.x), y = px(b.y), w = px(b.w), h = px(b.h);
            const bool over = hover_ == i;
            const bool active = i < kSources ? i == static_cast<int>(source_) : i != kDone && cell(i) == choice_;
            const auto colour = i < kSources ? tint(static_cast<Source>(i)) : light;
            canvas.setColor(active ? withAlpha(colour, 0.16f) : t.inkA(over ? 0.11f : 0.048f));
            canvas.roundedRectangle(x, y, w, h, px(5));
            if (active || over) {
                canvas.setColor(withAlpha(colour, active ? 0.84f : 0.4f));
                canvas.roundedRectangleBorder(x, y, w, h, px(5), std::max(1.0f, px(1.2f)));
            }
            if (i == kDone) {
                text(canvas, context_, label(i), x, y, w, h, 11.5f, 0.95f, Weight::medium, visage::Font::kCenter);
                continue;
            }
            if (i < kSources && context_.touch) {
                drawFingerBank(canvas, i, active);
                continue;
            }
            if (i < kSources) {
                const auto source = static_cast<Source>(i);
                marks_.draw(canvas, source, x + px(10), y + px(8), px(20));
                text(canvas, context_, std::string(brandName(source)), x + px(40), y, w - px(106), h, 13.0f,
                     active ? 1.0f : 0.9f, Weight::semibold, visage::Font::kLeft, active ? colour : t.ink);
                for (int f = 0; f < kFilterCount; ++f) {
                    if (voice(f == filter_ ? choice_ : other_).source != source)
                        continue;
                    const float left = x + px(122.0f + 18.0f * static_cast<float>(f));
                    const auto slot = filterColour(f);
                    canvas.setColor(withAlpha(slot, 0.15f));
                    canvas.circle(left, y + h / 2 - px(8), px(16));
                    text(canvas, context_, std::to_string(f + 1), left, y, px(16), h, 10.0f, 1.0f, Weight::semibold,
                         visage::Font::kCenter, slot);
                }
                tabular(canvas, context_, std::to_string(kCounts[static_cast<std::size_t>(i)]), x + w - px(32), y, h,
                        11.0f, active ? 1.0f : 0.66f, Weight::medium, visage::Font::kRight, px(20), colour);
                continue;
            }
            if (context_.touch) {
                drawFingerCell(canvas, i, active);
                continue;
            }
            const auto& v = voice(cell(i));
            const bool large = count_ <= 6;
            const float indent = px(large ? 16 : 11), mid = y + 0.5f * h;
            text(canvas, context_, std::string(v.title), x + indent, mid - px(large ? 25 : 19), px(149),
                 px(large ? 27 : 20), large ? 16.0f : 12.5f, 1.0f, Weight::semibold, visage::Font::kLeft,
                 active ? light : t.ink);
            text(canvas, context_, std::string(v.detail), x + indent, mid + px(large ? 5 : 1), px(144), px(16),
                 large ? 12.0f : 11.0f, 0.78f);
            if (active) {
                const float cx = x + px(large ? 149 : 137);
                canvas.setColor(filterColour(filter_));
                canvas.segment(cx - px(5), mid, cx - px(2), mid + px(3), px(1.8f), true);
                canvas.segment(cx - px(2), mid + px(3), cx + px(5), mid - px(4), px(1.8f), true);
            }
            const float left = x + px(large ? 164 : 154), top = y + px(large ? 16 : 9);
            drawCurve(canvas, i, {left, top, x + w - left - indent, h - 2 * (top - y)}, active, over,
                      px(large ? 1.9f : 1.6f));
        }
    }

  private:
    // The filter's reference curve over its box, in the window's pixels.
    void drawCurve(visage::Canvas& canvas, int i, const Box& at, bool active, bool over, float line) {
        const auto light = tint(source_);
        hline(canvas, at.x, at.y + at.h / 3, at.w, 1.0f, context_.theme.inkA(0.10f));
        canvas.setColor(withAlpha(light, active || over ? 1.0f : 0.78f));
        if (cell(i).instrument() == 0 && cell(i).studio() == hba::dsp::FilterModel::freqShift) {
            const float fit = std::min(1.0f, at.h / px(24.0f));
            for (float step : {0.0f, 16.0f, 32.0f}) {
                const float x0 = at.x + px(step), x1 = at.x + px(step + 18), top = at.y + px(4) * fit;
                canvas.segment(x0, at.y + px(22) * fit, x1, top, px(1.6f), true);
                canvas.segment(x1, top, x1, at.y + px(12) * fit, px(1.6f), true);
            }
            return;
        }
        auto& curve = curves_[static_cast<std::size_t>(i - kSources)];
        canvas.setColor(withAlpha(light, active ? 0.12f : 0.05f));
        canvas.graphFill(curve, at.x, at.y, at.w, at.h, 1.0f);
        canvas.setColor(withAlpha(light, active || over ? 1.0f : 0.85f));
        canvas.graphLine(curve, at.x, at.y, at.w, at.h, line);
    }

    // With fingers a bank is its mark over its name, or beside it where its tile has the width, and which of the two
    // filters plays from it.
    void drawFingerBank(visage::Canvas& canvas, int i, bool active) {
        const auto source = static_cast<Source>(i);
        const auto b = box(i);
        const auto colour = active ? tint(source) : context_.theme.ink;
        const std::string name(brandName(source));
        const bool beside = b.w >= 120.0f;
        const float x = px(b.x), y = px(b.y), w = px(b.w), h = px(b.h), mark = px(beside ? 20.0f : 17.0f);
        if (beside) {
            marks_.draw(canvas, source, x + px(10), y + 0.5f * (h - mark), mark);
            text(canvas, context_, name, x + px(38), y, w - px(76), h, 13.0f, active ? 1.0f : 0.9f, Weight::semibold,
                 visage::Font::kLeft, colour);
        } else {
            marks_.draw(canvas, source, x + 0.5f * (w - mark), y + 0.5f * h - px(18), mark);
            text(canvas, context_, hba::kit::fitText(context_, name, w - px(4), 10.0f, Weight::semibold), x,
                 y + 0.5f * h + px(2), w, px(14), 10.0f, active ? 1.0f : 0.8f, Weight::semibold, visage::Font::kCenter,
                 colour);
        }
        float right = x + w - px(beside ? 8.0f : 3.0f);
        for (int f = kFilterCount - 1; f >= 0; --f) {
            if (voice(f == filter_ ? choice_ : other_).source != source)
                continue;
            const float size = px(beside ? 16.0f : 13.0f), top = beside ? y + 0.5f * (h - size) : y + px(3);
            right -= size;
            canvas.setColor(withAlpha(filterColour(f), 0.15f));
            canvas.circle(right, top, size);
            text(canvas, context_, std::to_string(f + 1), right, top, size, size, beside ? 10.0f : 8.5f, 1.0f,
                 Weight::semibold, visage::Font::kCenter, filterColour(f));
            right -= px(2);
        }
    }

    // A filter's tile with fingers: its curve beside its name where the tile is wide enough, else under it, else its
    // name alone, on two lines where it needs them.
    void drawFingerCell(visage::Canvas& canvas, int i, bool active) {
        const auto b = box(i);
        const auto& v = voice(cell(i));
        const auto light = tint(source_);
        const unsigned ink = active ? light : context_.theme.ink;
        const float x = px(b.x), y = px(b.y), w = px(b.w), h = px(b.h);
        const bool beside = b.w >= 165.0f, under = !beside && b.w >= 100.0f && b.h >= 58.0f;
        const float pad = px(b.w >= 100.0f ? 10.0f : 5.0f), size = beside && b.h >= 90.0f ? 15.0f : 12.5f;
        const float room = beside ? px(std::min(150.0f, b.w - 72.0f)) - pad : w - 2.0f * pad;
        const std::string title(v.title), detail(v.detail);
        const auto line = [&](std::string_view words, float top, float points, float alpha, Weight weight,
                              unsigned colour) {
            text(canvas, context_, hba::kit::fitText(context_, words, room, points, weight), x + pad, top, room,
                 px(points + 6.0f), points, alpha, weight, visage::Font::kLeft, colour);
        };
        if (beside || under) {
            const float top = under ? y + px(5) : y + 0.5f * h - px(size + 6.0f);
            line(title, top, size, 1.0f, Weight::semibold, ink);
            line(detail, top + px(size + 6.0f), 10.5f, 0.78f, Weight::regular, context_.theme.ink);
            const float left = beside ? x + pad + room + px(6) : x + pad;
            const float curveTop = beside ? y + px(8) : top + px(size + 6.0f + 17.0f);
            drawCurve(canvas, i, {left, curveTop, x + w - pad - left, y + h - px(beside ? 8.0f : 6.0f) - curveTop},
                      active, false, px(1.6f));
            return;
        }
        const float small = 11.5f, pitch = px(14);
        const std::size_t cut = title.find_first_of(" -");
        if (cut != std::string::npos && hba::kit::textWidth(context_, title, small, Weight::semibold) > room) {
            const std::size_t end = title[cut] == '-' ? cut + 1 : cut;
            line(title.substr(0, end), y + 0.5f * h - pitch - px(1), small, 1.0f, Weight::semibold, ink);
            line(title.substr(cut + 1), y + 0.5f * h - px(1), small, 1.0f, Weight::semibold, ink);
        } else {
            line(title, y + 0.5f * h - px(0.5f * (small + 6.0f)), small, 1.0f, Weight::semibold, ink);
        }
    }

    // In design pixels: a finger's square, and whether the banks have Done beside them.
    float finger() const { return hba::ui::TouchRouter::kSquare / context_.scale; }
    bool oneRow() const { return width() >= px(620.0f); }
    Box fingerBox(int i) const {
        constexpr float kGap = 6.0f, kDoneW = 124.0f;
        const float w = width() / context_.scale, h = height() / context_.scale, row = finger();
        const float banksY = oneRow() ? 0.0f : row + kGap;
        if (i == kDone)
            return {w - kDoneW, 0.0f, kDoneW, row};
        if (i < kSources) {
            const float pitch = ((oneRow() ? w - kDoneW - kGap : w) + kGap) / static_cast<float>(kSources);
            return {static_cast<float>(i) * pitch, banksY, pitch - kGap, row};
        }
        // The fewest columns whose rows stay a finger tall.
        constexpr float kTallest = 108.0f;
        const float top = banksY + row + 2.0f * kGap, room = h - top + kGap;
        int columns = w >= 900.0f && count_ > 4 ? 3 : 2;
        const auto rows = [this, &columns] { return (count_ + columns - 1) / columns; };
        while (columns < count_ && room / static_cast<float>(rows()) - kGap < row)
            ++columns;
        const float pitchX = (w + kGap) / static_cast<float>(columns),
                    pitchY = std::min(room / static_cast<float>(rows()), kTallest);
        const int n = i - kSources;
        return {static_cast<float>(n % columns) * pitchX, top + static_cast<float>(n / columns) * pitchY, pitchX - kGap,
                pitchY - kGap};
    }
    Box box(int i) const {
        if (context_.touch)
            return fingerBox(i);
        if (i == kDone)
            return {1030, 2, 130, 26};
        if (i < kSources)
            return {0, 34.0f + static_cast<float>(i) * 43.0f, 192, 36};
        const int n = i - kSources;
        const int columns = count_ <= 4 ? 2 : (count_ <= 6 ? 3 : 4);
        const float pitch = 956.0f / static_cast<float>(columns), row = count_ <= 6 ? 108.0f : 54.0f;
        return {210.0f + static_cast<float>(n % columns) * pitch, 34.0f + static_cast<float>(n / columns) * row,
                pitch - 6, row - 6};
    }
    bool visible(int i) const { return i == kDone || (i >= 0 && i < kSources + count_); }
    FilterChoice cell(int i) const { return cells_[static_cast<std::size_t>(i - kSources)]; }
    std::string label(int i) const {
        if (i == kDone)
            return context_.narrow ? "Done" : "Show response";
        if (i < kSources)
            return std::string(brandName(static_cast<Source>(i))) + ", " +
                   std::to_string(kCounts[static_cast<std::size_t>(i)]) + " filters" +
                   (i == static_cast<int>(source_) ? ", open" : "");
        if (!visible(i))
            return {};
        const auto& v = voice(cell(i));
        return std::string(brandName(v.source)) + " " + std::string(v.title) + ", " + std::string(v.detail) +
               (cell(i) == choice_ ? ", selected" : "");
    }
    int hit(const visage::MouseEvent& e) const {
        for (int i = 0; i <= kDone; ++i)
            if (visible(i) && box(i).contains(e.position.x / context_.scale, e.position.y / context_.scale))
                return i;
        return -1;
    }
    void pick(int i) {
        if (!visible(i) || filter_ < 0 || context_.browsing != filter_)
            return;
        if (i == kDone)
            context_.browsing = -1;
        else if (i < kSources) {
            context_.bank = static_cast<Source>(i);
            show(context_.bank);
        } else
            selectVoice(context_, filter_, cell(i));
    }
    void show(Source source) {
        source_ = source;
        count_ = 0;
        Circuit circuit;
        auto& f = circuit.filter[0];
        f.res = 0.5;
        f.shape = 0.35;
        for (std::size_t n = 0; n < kVoices.size(); ++n) {
            if (kVoices[n].source != source)
                continue;
            f.model = {static_cast<int>(n)};
            const auto index = static_cast<std::size_t>(count_++);
            cells_[index] = f.model;
            response_.set(circuit, rate_);
            if (!response_.hasResponse(0))
                continue;
            auto& curve = curves_[index];
            curve.setNumPoints(kCurvePoints);
            const double step =
                hba::dsp::pictureStep(static_cast<double>(kLowHz), static_cast<double>(kHighHz), kCurvePoints);
            for (int j = 0; j < kCurvePoints; ++j) {
                const auto h =
                    response_.filter(0, 0, response_.pictureRead(0, 0, static_cast<double>(gridHz(j)), step).hz);
                const double db = 20.0 * std::log10(std::max(1e-9, std::abs(h)));
                curve[j] = std::clamp(static_cast<float>((18.0 - db) / 54.0), 0.01f, 0.99f);
            }
        }
        resized();
        row_.clear();
        for (int i = 0; i <= kDone; ++i) {
            auto* spot = spots_[static_cast<std::size_t>(i)];
            spot->setVisible(visible(i));
            if (visible(i)) {
                spot->sync();
                row_.push_back(spot);
            }
        }
        redraw();
    }
    int filter_ = -1, hover_ = -1, count_ = 0;
    Source source_ = Source::hba2x9;
    FilterChoice choice_{}, other_{};
    double rate_ = 0.0;
    std::array<Hotspot*, kDone + 1> spots_{};
    std::vector<Hotspot*> row_;
    std::array<FilterChoice, kCells> cells_{};
    std::array<visage::GraphData, kCells> curves_{};
    CircuitResponse response_;
    Marks marks_;
};

// The gallery over a filter's page in a narrow window, made the first time it is opened there.
class GalleryCover final : public Panel {
  public:
    GalleryCover(Context& ctx, int filter) : Panel(ctx), filter_(filter) { setVisible(false); }

    void tick() override {
        const bool open = context_.narrow && context_.browsing == filter_;
        if (open == isVisible())
            return;
        if (open && gallery_ == nullptr) {
            gallery_ = makeGallery(context_);
            addChild(gallery_.get());
        }
        setVisible(open);
        if (context_.relayout)
            context_.relayout();
    }
    void resized() override {
        if (gallery_ != nullptr)
            gallery_->setBounds(px(16.0f), 0.0f, width() - px(32.0f), height() - px(8.0f));
    }

  private:
    int filter_;
    std::unique_ptr<Panel> gallery_;
};
} // namespace

std::unique_ptr<Panel> makeSelectors(Context& ctx) { return std::make_unique<Selectors>(ctx); }
std::unique_ptr<Panel> makeGallery(Context& ctx) { return std::make_unique<Gallery>(ctx); }
std::unique_ptr<visage::Frame> makeGalleryCover(Context& ctx, int filter) {
    return std::make_unique<GalleryCover>(ctx, filter);
}

} // namespace dp::ui
