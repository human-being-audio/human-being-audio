// SPDX-License-Identifier: GPL-3.0-or-later
// The matrix: sixteen routes a page, each as source, destination and a bipolar amount you drag, with a live
// dot while it sounds and a glyph that opens its response. Where the product's routes can be scaled by a second
// source (Model::routesVia), each row also names it ("x Whl"): click to choose one, right-click to clear it.
#include <hba/kit/anim.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/text.h>
#include <hba/ui/touch_router.h>

#include <hba/core/modulation.h>
#include <hba/dsp/curve.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace hba::kit {

namespace {

// Sixteen routes in two columns: source, destination, a bipolar amount you drag.
class MatrixEditor final : public Panel {
  public:
    explicit MatrixEditor(Context& ctx)
        : Panel(ctx), slots_(ctx.model.routeSlots()), shown_(static_cast<std::size_t>(slots_)),
          glow_(static_cast<std::size_t>(slots_)), drawn_(static_cast<std::size_t>(slots_)),
          via_(ctx.model.routesVia()) {}

    ~MatrixEditor() override {
        if (dragSlot_ >= 0)
            context_.model.endMatrixEdit();
    }

    void tick() override {
        if (!isDrawing()) {
            if (dragSlot_ >= 0) {
                dragSlot_ = -1;
                context_.model.endMatrixEdit();
            }
            primed_ = false;
            return;
        }
        bool moving = !primed_, anyLive = false;
        for (int i = 0; i < slots_; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            const Route slot = context_.model.route(i);
            shown_[idx].target = slot.source == kNoSource ? 0.0f : slot.amount;
            if (!primed_)
                shown_[idx].snap(shown_[idx].target);
            if (dragSlot_ == i)
                shown_[idx].snap(shown_[idx].target);
            moving = shown_[idx].step(context_.dt, 0.22f, 0.9f) || moving;
            moving = moving || !(slot == drawn_[idx]);
            float live = 0.0f;
            if (slot.source != kNoSource && std::abs(slot.amount) > 0.004f && liveValue(slot.source, live))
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
        const Theme& t = context_.theme;
        const Model& m = context_.model;
        const float line = std::max(1.0f, px(0.8f));
        for (int i = 0; i < slots_; ++i) // every slot, shown or not: tick compares them all
            drawn_[static_cast<std::size_t>(i)] = m.route(i);
        if (pages() > 1) { // more slots than fit: pages of sixteen
            float x = width();
            for (int pg = pages() - 1; pg >= 0; --pg) {
                const std::string label = pageLabel(pg);
                const float lw = textWidth(context_, label, 10.5f, Weight::medium);
                x -= lw;
                text(canvas, context_, label, x, 0.0f, lw + px(4.0f), px(14.0f), 10.5f, pg == page_ ? 1.0f : 0.4f,
                     pg == page_ ? Weight::medium : Weight::regular);
                if (pg == page_) {
                    canvas.setColor(t.accent);
                    canvas.rectangle(x, px(16.0f), lw, std::max(1.0f, px(1.2f)));
                }
                x -= px(16.0f);
            }
        }
        for (int i = first(); i < last(); ++i) {
            const auto idx = static_cast<std::size_t>(i);
            const Row r = row(i);
            const Route slot = context_.model.route(i);
            drawn_[idx] = slot;
            const bool on = slot.source != kNoSource;
            const float g = glow_[idx].value;
            const float base = on ? 0.95f : 0.36f;

            hline(canvas, r.x, r.y + r.h, r.w, line, t.inkA(0.1f + 0.08f * g));
            text(canvas, context_, std::to_string(i + 1), r.x, r.y, px(14.0f), r.h, 9.5f, 0.3f + 0.3f * g);
            text(canvas, context_, on ? std::string(m.source(slot.source).name) : "Off", r.x + r.srcX, r.y, r.srcW, r.h,
                 12.0f, lerp(base, 1.0f, hover_.slot == i && hover_.zone == 0 ? 1.0f : 0.0f),
                 on ? Weight::medium : Weight::regular);
            if (via_ && on) { // what scales the route, or a faint mark where one can be chosen
                const bool hot = hover_.slot == i && hover_.zone == 4;
                const bool scaled = slot.via > kNoSource && slot.via < m.sourceCount();
                const std::string by = scaled ? "\xc3\x97 " + std::string(m.source(slot.via).tag) : "\xc3\x97";
                text(canvas, context_, by, r.x + r.viaX, r.y, r.viaW, r.h, 10.0f, hot ? 1.0f : (scaled ? 0.8f : 0.22f),
                     scaled ? Weight::medium : Weight::regular);
            } else {
                text(canvas, context_, "\xe2\x86\x92", r.x + r.dstX - px(18.0f), r.y, px(16.0f), r.h, 11.0f,
                     on ? 0.45f : 0.2f);
            }
            text(canvas, context_, slot.dest >= 0 ? m.destName(slot.dest) : std::string("\xe2\x80\x94"), r.x + r.dstX,
                 r.y, r.dstW, r.h, 12.0f,
                 lerp(on ? 0.82f : 0.3f, 1.0f, hover_.slot == i && hover_.zone == 1 ? 1.0f : 0.0f));

            // Bipolar amount
            const float ax = r.x + r.amtX, aw = r.amtW, mid = ax + aw * 0.5f, ay = r.y + r.h * 0.5f;
            hline(canvas, ax, ay, aw, line, t.inkA(0.16f + 0.12f * g));
            vline(canvas, mid, ay - px(5.0f), px(10.0f), line, t.inkA(0.5f));
            const float amt = std::clamp(shown_[idx].value, -1.0f, 1.0f);
            if (std::abs(amt) > 0.004f) {
                canvas.setColor(t.inkA(0.95f));
                canvas.rectangle(std::min(mid, mid + amt * aw * 0.5f), ay - px(1.0f), std::abs(amt) * aw * 0.5f,
                                 px(2.0f));
                canvas.setColor(t.accent);
                canvas.rectangle(mid + amt * aw * 0.5f - px(0.7f), ay - px(6.0f), px(1.4f), px(12.0f));
                float live = 0.0f;
                if (on && liveValue(slot.source, live)) { // how much of that depth is being applied now
                    // Through the route's response, as the engine sends it.
                    float sent = static_cast<float>(
                        hba::dsp::mapSource(slot.map, static_cast<double>(live), m.source(slot.source).bipolar));
                    if (via_ && slot.via > kNoSource && slot.via < m.sourceCount()) // times what its via lets through
                        sent *= static_cast<float>(
                            hba::core::viaGain(static_cast<double>(viaLevel(slot.via)), m.source(slot.via).bipolar));
                    const float lx = mid + amt * std::clamp(sent, -1.0f, 1.0f) * aw * 0.5f;
                    const float dot = px(2.3f);
                    canvas.setColor(t.bg);
                    canvas.circle(lx - dot * 1.6f, ay - dot * 1.6f, 3.2f * dot);
                    canvas.setColor(t.ink);
                    canvas.circle(lx - dot, ay - dot, 2.0f * dot);
                }
            }
            // The route's response: click it to draw it.
            if (on) {
                const bool hot = hover_.slot == i && hover_.zone == 3;
                drawMapGlyph(canvas, context_, slot, m.source(slot.source).bipolar, r.x + r.mapX,
                             r.y + r.h * 0.5f - px(7.0f), r.mapW, px(14.0f), hot ? 1.0f : 0.7f);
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
        if (dragSlot_ >= 0)
            return; // a second button mid-drag must not nest or overwrite an open matrix edit
        if (pages() > 1 && e.position.y < px(kPager)) {
            float x = width();
            for (int pg = pages() - 1; pg >= 0; --pg) {
                const float lw = textWidth(context_, pageLabel(pg), 10.5f, Weight::medium);
                x -= lw;
                if (e.position.x >= x - px(8.0f) && e.position.x <= x + lw + px(8.0f) && pg != page_) {
                    page_ = pg;
                    hover_ = {};
                    redraw();
                }
                x -= px(16.0f);
            }
            return;
        }
        const Hit h = hit(e.position.x, e.position.y);
        if (h.slot < 0)
            return;
        Route s = context_.model.route(h.slot);
        if (h.zone == 3) {
            if (s.source != kNoSource && context_.openMapping)
                context_.openMapping(s.source, h.slot);
            return;
        }
        if (h.zone == 4) {
            if (s.source == kNoSource)
                return;
            if (!(e.isRightButton() || e.isShiftDown())) {
                chooseVia(h.slot, s);
            } else if (s.via != kNoSource) { // the right button clears it
                s.via = kNoSource;
                context_.model.beginMatrixEdit();
                context_.model.setRoute(h.slot, s);
                context_.model.endMatrixEdit();
                redraw();
            }
            return;
        }
        if (h.zone < 2 && !(e.isRightButton() || e.isShiftDown())) {
            chooseFrom(h.slot, h.zone == 0, s);
            return;
        }
        context_.model.beginMatrixEdit();
        if (h.zone == 0) { // shift or the right button steps back one
            const int n = std::max(1, context_.model.sourceCount());
            s.source = (s.source - 1 + n) % n;
            if (s.source != kNoSource && std::abs(s.amount) < 0.01f)
                s.amount = 0.35f;
            withDest(s);
            context_.model.setRoute(h.slot, s);
            context_.model.endMatrixEdit();
        } else if (h.zone == 1) {
            const auto dests = context_.model.destinations();
            if (!dests.empty()) {
                const auto it = std::find(dests.begin(), dests.end(), s.dest);
                const auto at = it == dests.end() ? 0 : static_cast<std::size_t>(it - dests.begin());
                s.dest = dests[(at + dests.size() - 1) % dests.size()];
            }
            context_.model.setRoute(h.slot, s);
            context_.model.endMatrixEdit();
        } else if (e.repeat_click_count >= 2) {
            s.amount = 0.0f;
            context_.model.setRoute(h.slot, s);
            context_.model.endMatrixEdit();
        } else {
            dragSlot_ = h.slot;
            button_ = e.button_id;
            lastX_ = e.position.x;
            if (s.source == kNoSource) {
                s.source = 1; // a bar dragged on an empty slot gives it the first source
                withDest(s);
                context_.model.setRoute(h.slot, s);
            }
            dragRoute_ = context_.model.route(h.slot);
        }
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragSlot_ < 0)
            return;
        Route s = context_.model.route(dragSlot_);
        if (s.source != dragRoute_.source || s.dest != dragRoute_.dest) {
            dragSlot_ = -1; // the matrix was replaced underneath (a preset, an undo): let go
            button_ = visage::kMouseButtonNone;
            context_.model.endMatrixEdit();
            return;
        }
        const Row r = row(dragSlot_);
        const float delta = (e.position.x - lastX_) / (r.amtW * 0.5f) * (e.isShiftDown() ? 0.1f : 1.0f);
        lastX_ = e.position.x;
        s.amount = std::clamp(s.amount + delta, -1.0f, 1.0f);
        context_.model.setRoute(dragSlot_, s);
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (dragSlot_ < 0 || (e.button_id != button_ && !e.isCancelled()))
            return;
        dragSlot_ = -1;
        button_ = visage::kMouseButtonNone;
        context_.model.endMatrixEdit(); // a bar clicked but not moved leaves no undo step
    }

  private:
    // An empty slot given a source takes the first destination, if it has none yet.
    void withDest(Route& s) const {
        if (s.dest < 0) {
            const auto dests = context_.model.destinations();
            if (!dests.empty())
                s.dest = dests.front();
        }
    }

    // The whole list at once, with the current choice marked.
    void chooseFrom(int slot, bool source, const Route& current) {
        const Model& m = context_.model;
        visage::PopupMenu menu;
        if (source) {
            for (int i = 0; i < m.sourceCount(); ++i) {
                const std::string name = i == 0 ? std::string("Off") : std::string(m.source(i).name);
                menu.addOption(i, name).select(i == current.source);
            }
        } else { // one submenu per section of the instrument
            const auto dests = m.destinations();
            for (const std::string& group : m.destGroupOrder()) {
                visage::PopupMenu sub(group);
                for (int p : dests) {
                    if (m.destGroup(p) != group)
                        continue;
                    sub.addOption(p, m.destName(p)).select(p == current.dest);
                    if (p == current.dest)
                        sub.select(true);
                }
                menu.addSubMenu(std::move(sub));
            }
        }
        menu.onSelection() = [this, slot, source, current](int index) {
            Model& model = context_.model;
            Route s = model.route(slot);
            if (s.source != current.source || s.dest != current.dest)
                return; // the matrix was replaced while the menu was open (a preset, an undo)
            if (source) {
                if (index < 0 || index >= model.sourceCount() || index == s.source)
                    return; // nothing chosen, or the same thing: no undo step
                s.source = index;
                if (s.source != kNoSource && std::abs(s.amount) < 0.01f)
                    s.amount = 0.35f; // a route that does nothing reads as broken
                withDest(s);
            } else {
                if (index < 0 || index == s.dest || model.reach(index) <= 0.0f)
                    return;
                s.dest = index;
            }
            model.beginMatrixEdit();
            model.setRoute(slot, s);
            model.endMatrixEdit();
            redraw();
        };
        const Row r = row(slot);
        context_.showMenu(menu, *this, {r.x + (source ? r.srcX : r.dstX) - px(10.0f), r.y + r.h});
    }

    // What scales a route: none, or any source but the route's own.
    void chooseVia(int slot, const Route& current) {
        const Model& m = context_.model;
        visage::PopupMenu menu;
        menu.addOption(0, "Not scaled").select(current.via == kNoSource);
        for (int i = 1; i < m.sourceCount(); ++i)
            if (i != current.source)
                menu.addOption(i, "Scaled by " + std::string(m.source(i).name)).select(i == current.via);
        menu.onSelection() = [this, slot, current](int index) {
            Model& model = context_.model;
            Route s = model.route(slot);
            if (s.source != current.source || s.dest != current.dest || s.via != current.via)
                return; // the matrix was replaced while the menu was open (a preset, an undo)
            if (index < 0 || index >= model.sourceCount() || index == s.via || index == s.source)
                return;
            s.via = index;
            model.beginMatrixEdit();
            model.setRoute(slot, s);
            model.endMatrixEdit();
            redraw();
        };
        const Row r = row(slot);
        context_.showMenu(menu, *this, {r.x + r.viaX - px(10.0f), r.y + r.h});
    }

    // Where a via source stands: a macro where it is set, any other source as the engine reports it (at rest,
    // where a unipolar one closes the route, 0).
    float viaLevel(int source) const {
        const Model& m = context_.model;
        const int macro = m.source(source).macro;
        if (macro >= 0)
            return m.get(m.macroParam(macro));
        float value = 0.0f;
        return m.sourceLevel(source, value) ? value : 0.0f;
    }

    // Where a source stands right now, -1..1, for the sources the engine reports. Macros are left
    // out: a macro's position is on its own control, and drawing it here would repaint every frame.
    bool liveValue(int source, float& value) const { return context_.model.sourceLevel(source, value); }

    struct Row {
        float x, y, w, h, srcX, srcW, dstX, dstW, amtX, amtW, mapX, mapW, viaX, viaW;
    };
    struct Hit {
        int slot = -1;
        int zone = 0; // 0 source, 1 destination, 2 amount, 3 response, 4 what scales it (via)
    };

    static constexpr int kPageSlots = 16;
    static constexpr float kPager = 22.0f; // design px reserved for the page switch
    int pages() const { return (slots_ + kPageSlots - 1) / kPageSlots; }
    int first() const { return page_ * kPageSlots; }
    int last() const { return std::min(slots_, first() + kPageSlots); }
    std::string pageLabel(int pg) const {
        return std::to_string(pg * kPageSlots + 1) + "\xe2\x80\x93" +
               std::to_string(std::min(slots_, (pg + 1) * kPageSlots));
    }

    // In a narrow column, one route a row, a finger apart with fingers: as tall as a page of them.
    float narrowHeight(float) const override {
        return (pages() > 1 ? kPager : 0.0f) +
               static_cast<float>(std::min(slots_, kPageSlots)) * narrowPitch() / context_.scale;
    }

    float narrowPitch() const {
        return context_.touch ? std::max(px(40.0f), hba::ui::TouchRouter::kSquare) : px(40.0f);
    }

    Row row(int i) const {
        const int shownSlots = std::min(slots_, kPageSlots);
        const int columns = context_.narrow ? 1 : 2;
        const int kPerColumn = std::max(1, (shownSlots + columns - 1) / columns);
        const int local = i - first();
        const float top = pages() > 1 ? px(kPager) : 0.0f;
        const float gap = px(56.0f);
        const float w = columns == 1 ? width() : (width() - gap) * 0.5f;
        const float h =
            std::min(context_.narrow ? narrowPitch() : px(40.0f), (height() - top) / static_cast<float>(kPerColumn));
        Row r{};
        r.x = static_cast<float>(local / kPerColumn) * (w + gap);
        r.y = top + static_cast<float>(local % kPerColumn) * h;
        r.w = w;
        r.h = h - px(4.0f);
        r.srcX = px(22.0f);
        r.srcW = px(via_ ? 60.0f : 96.0f);
        r.viaX = px(84.0f);
        r.viaW = px(34.0f);
        r.dstX = px(via_ ? 122.0f : 142.0f);
        r.dstW = px(via_ ? 122.0f : 100.0f);
        r.amtX = px(250.0f);
        r.mapW = px(26.0f);
        r.amtW = std::max(px(60.0f), w - px(250.0f) - px(60.0f) - r.mapW - px(12.0f));
        r.mapX = r.amtX + r.amtW + px(10.0f);
        return r;
    }

    Hit hit(float mx, float my) const {
        for (int i = first(); i < last(); ++i) {
            const Row r = row(i);
            if (mx < r.x || mx > r.x + r.w || my < r.y || my > r.y + r.h + px(4.0f)) // up to the next row
                continue;
            const float lx = mx - r.x;
            if (lx >= r.mapX - px(4.0f) && lx <= r.mapX + r.mapW + px(4.0f))
                return {i, 3};
            if (via_ && lx >= r.viaX - px(4.0f) && lx < r.viaX + r.viaW)
                return {i, 4};
            return {i, lx < r.dstX - px(20.0f) ? 0 : (lx < r.amtX - px(6.0f) ? 1 : 2)};
        }
        return {};
    }

    int slots_;
    std::vector<Spring> shown_;
    std::vector<Smooth> glow_;
    std::vector<Route> drawn_;
    Hit hover_{};
    int dragSlot_ = -1;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    Route dragRoute_{}; // the route being dragged, to notice if the matrix changes underneath
    int page_ = 0;
    float lastX_ = 0.0f;
    bool primed_ = false, wasLive_ = false;
    bool via_ = false; // the product's routes can be scaled by a second source
};

} // namespace

std::unique_ptr<Panel> makeMatrixEditor(Context& context) { return std::make_unique<MatrixEditor>(context); }

} // namespace hba::kit
