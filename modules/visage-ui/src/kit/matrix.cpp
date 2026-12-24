// SPDX-License-Identifier: GPL-3.0-or-later
// The matrix: sixteen routes a page, each as source, destination and a bipolar amount you drag, with a live
// dot while it sounds and a glyph that opens its response. Where the product's routes can be scaled by a second
// source (Model::routesVia), each row also names it ("x Whl"): click to choose one, right-click to clear it.
#include <hba/kit/anim.h>
#include <hba/kit/controls.h>
#include <hba/kit/finger_row.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/text.h>
#include <hba/ui/touch_router.h>

#include <hba/core/modulation.h>
#include <hba/dsp/curve.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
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
          via_(ctx.model.routesVia()) {
        const int widePages = (slots_ + kMatrixPageSlots - 1) / kMatrixPageSlots;
        for (int pg = 0; widePages > 1 && pg < widePages; ++pg) {
            auto spot = std::make_unique<RowHotspot>(
                ctx,
                [this, pg] {
                    return "Routes " + std::to_string(pg * kMatrixPageSlots + 1) + " to " +
                           std::to_string(std::min(slots_, (pg + 1) * kMatrixPageSlots)) +
                           (pg == page() ? ", shown" : "");
                },
                [this, pg] { showPage(pg); });
            spot->setVisible(false);
            spot->setRow(&spotRow_);
            addChild(spot.get());
            spotRow_.push_back(spot.get());
            spots_.push_back(std::move(spot));
        }
        for (int by : {-1, 1}) {
            auto spot = std::make_unique<RowHotspot>(
                ctx, [by] { return std::string(by < 0 ? "Previous routes" : "Next routes"); },
                [this, by] { turn(by); });
            spot->setVisible(false);
            spot->setRow(&turnRow_);
            addChild(spot.get());
            turnRow_.push_back(spot.get());
            turnSpots_.push_back(std::move(spot));
        }
        for (int at = 0; at < std::min(slots_, kMatrixPageSlots); ++at) {
            auto spot = std::make_unique<BarHotspot>(
                ctx, [this, at] { return depthName(first() + at); }, [this, at] { openResponse(first() + at); });
            spot->setVisible(false);
            addChild(spot.get());
            depthSpots_.push_back(std::move(spot));
        }
    }

    ~MatrixEditor() override {
        if (dragSlot_ >= 0)
            context_.model.endMatrixEdit();
    }

    void resized() override {
        placeSpots();
        placeDepthSpots();
    }

    void tick() override {
        if (!spots_.empty() && spots_.front()->isVisible() != (context_.touch && !context_.narrow))
            placeSpots();
        placeDepthSpots();
        if (!isDrawing()) {
            if (dragSlot_ >= 0) {
                dragSlot_ = -1;
                context_.model.endMatrixEdit();
            }
            lifted_ = {};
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
        if (context_.narrow && pages() > 1) {
            const Turner turner = turnerAt();
            const float half = 0.5f * hba::ui::TouchRouter::kSquare;
            for (const float reach : {-1.0f, 1.0f}) {
                const visage::Point& at = reach < 0.0f ? turner.back : turner.on;
                const float cx = at.x + half, middle = at.y + half;
                canvas.setColor(t.inkA(0.7f));
                canvas.segment(cx - reach * px(2.5f), middle - px(5.0f), cx + reach * px(2.5f), middle, px(1.4f), true);
                canvas.segment(cx + reach * px(2.5f), middle, cx - reach * px(2.5f), middle + px(5.0f), px(1.4f), true);
            }
            text(canvas, context_, turnerLabel(page()), turner.label.x, turner.label.y - px(8.0f), turner.labelW,
                 px(16.0f), 11.0f, 0.8f, Weight::medium, visage::Font::kCenter);
        } else if (pages() > 1) { // more slots than fit: pages of sixteen
            const float y = context_.touch ? (pagerHeight() - px(14.0f)) * 0.5f : 0.0f;
            for (const PageTab& tab : pageTabs()) {
                text(canvas, context_, pageLabel(tab.page), tab.x, y, tab.w + px(4.0f), px(14.0f), 10.5f,
                     tab.page == page() ? 1.0f : 0.4f, tab.page == page() ? Weight::medium : Weight::regular);
                if (tab.page == page()) {
                    canvas.setColor(t.accent);
                    canvas.rectangle(tab.x, y + px(16.0f), tab.w, std::max(1.0f, px(1.2f)));
                }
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
            auto* depths = m.depthControls();
            const int assigned = depths ? depths->find(m.depthKey(i)) : -1;
            const auto value = static_cast<int>(std::lround(slot.amount * 100.0f));
            if (assigned >= 0)
                std::snprintf(buf, sizeof buf, "%d·%+d%%", assigned + 1, value);
            else
                std::snprintf(buf, sizeof buf, "%+d%%", value);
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
        if (context_.narrow && pages() > 1 && (e.position.y < pagerHeight() || e.position.x >= rowsRight())) {
            constexpr float kFinger = hba::ui::TouchRouter::kSquare;
            const Turner turner = turnerAt();
            for (const auto& [at, by] : {std::pair{turner.back, -1}, std::pair{turner.on, 1}})
                if (e.position.x >= at.x && e.position.x < at.x + kFinger && e.position.y >= at.y &&
                    e.position.y < at.y + kFinger)
                    turn(by);
            return;
        }
        if (e.position.y < pagerHeight()) {
            for (const PageTab& tab : pageTabs())
                if (e.position.x >= tab.left && e.position.x <= tab.right)
                    showPage(tab.page);
            return;
        }
        const Hit h = hit(e.position.x, e.position.y);
        if (h.slot < 0)
            return;
        Route s = context_.model.route(h.slot);
        if (h.zone == 2 && e.isRightButton() && context_.model.depthControls()) {
            automationMenu(h.slot);
            return;
        }
        if (context_.narrow) { // a row's words are tapped, so they pick as the finger lifts, and its depth is dragged
            const bool depth = h.zone == 2 && s.source != kNoSource;
            if (!depth && (e.isRightButton() || !lifted_.keep(context_, e)))
                pick(h);
            if (!depth || e.isRightButton())
                return;
        }
        // A held finger comes back as a right-click, which must open the list a tap opens and not step the route back.
        if (context_.touch && (h.zone < 2 || (h.zone == 4 && s.source != kNoSource))) {
            if (e.isRightButton() || !lifted_.keep(context_, e))
                pick(h);
            return;
        }
        if (h.zone == 3) {
            openResponse(h.slot);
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
            dragRoute_ = s;
        }
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragSlot_ < 0)
            return;
        Route s = context_.model.route(dragSlot_);
        if (context_.model.hostHoldsDepth(dragSlot_))
            dragRoute_.amount = s.amount; // the host may move it meanwhile: the bar goes on from there
        if (!(s == dragRoute_)) {
            dragSlot_ = -1; // the matrix was replaced underneath (a preset, an undo): let go
            button_ = visage::kMouseButtonNone;
            context_.model.endMatrixEdit();
            return;
        }
        const Row r = row(dragSlot_);
        const float delta = (e.position.x - lastX_) / (r.amtW * 0.5f) * (e.isShiftDown() ? 0.1f : 1.0f);
        if (delta == 0.0f)
            return;
        lastX_ = e.position.x;
        if (s.source == kNoSource) {
            s.source = 1; // a bar dragged on an empty slot gives it the first source
            withDest(s);
        }
        s.amount = std::clamp(s.amount + delta, -1.0f, 1.0f);
        context_.model.setRoute(dragSlot_, s);
        dragRoute_ = context_.model.route(dragSlot_);
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (const auto pressed = lifted_.lift(*this, e)) {
            const Hit on = hit(pressed->position.x, pressed->position.y), off = hit(e.position.x, e.position.y);
            const bool still = std::hypot(e.position.x - pressed->position.x, e.position.y - pressed->position.y) <=
                               hba::ui::TouchRouter::kSlop;
            if (still || (on.slot == off.slot && on.zone == off.zone)) // one that slid on to another chooses neither
                pick(on, pressed->repeat_click_count);
        }
        if (dragSlot_ < 0 || (e.button_id != button_ && !e.isCancelled()))
            return;
        dragSlot_ = -1;
        button_ = visage::kMouseButtonNone;
        context_.model.endMatrixEdit(); // a bar clicked but not moved leaves no undo step
    }

  private:
    void openResponse(int slot) {
        const int source = context_.model.route(slot).source;
        if (source != kNoSource && context_.openMapping)
            context_.openMapping(source, slot);
    }

    // An empty slot given a source takes the first destination, if it has none yet.
    void withDest(Route& s) const {
        if (s.dest < 0) {
            const auto dests = context_.model.destinations();
            if (!dests.empty())
                s.dest = dests.front();
        }
    }

    void automationMenu(int slot) {
        const Model& model = context_.model;
        auto& controls = *model.depthControls();
        const auto key = model.depthKey(slot);
        const int assigned = controls.find(key);
        visage::PopupMenu menu;
        if (assigned >= 0)
            menu.addOption(assigned, "Remove from Route Depth " + std::to_string(assigned + 1));
        visage::PopupMenu missing("Missing targets");
        bool anyMissing = false;
        for (int i = 0; i < hba::core::kDepthSlots; ++i) {
            const auto target = controls.target(i);
            const std::string title = "Route Depth " + std::to_string(i + 1);
            if (!target) {
                if (key && assigned < 0)
                    menu.addOption(i, "Assign to " + title);
                continue;
            }
            const auto row = static_cast<int>(target & 0xffff);
            if (row >= slots_ || model.depthKey(row) != target) {
                missing.addOption(i, "Clear " + title + "   " + controls.label(i));
                anyMissing = true;
            }
        }
        if (anyMissing)
            menu.addSubMenu(std::move(missing));
        if (assigned < 0 && key)
            menu.addOption(100, "Reset depth");
        else if (!key && !anyMissing)
            return;
        std::array<hba::core::DepthTarget, hba::core::kDepthSlots> before{};
        for (int i = 0; i < hba::core::kDepthSlots; ++i)
            before[static_cast<std::size_t>(i)] = controls.target(i);
        menu.onSelection() = [this, slot, key, before](int i) {
            auto& m = context_.model;
            auto& depths = *m.depthControls();
            if (m.depthKey(slot) != key)
                return;
            auto route = m.route(slot);
            if (i == 100 && key) {
                route.amount = 0.0f;
                m.beginMatrixEdit();
                m.setRoute(slot, route);
                m.endMatrixEdit();
            } else if (i >= 0 && i < hba::core::kDepthSlots &&
                       depths.target(i) == before[static_cast<std::size_t>(i)]) {
                if (depths.target(i))
                    depths.assign(i, 0, {}, 0.0f);
                else if (key)
                    depths.assign(i, key, std::string(m.source(route.source).name) + " → " + m.destName(route.dest),
                                  route.amount);
            }
            redraw();
        };
        const Row r = row(slot);
        context_.showMenu(menu, *this, {r.x + r.w - px(140.0f), r.y + r.h});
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
        int zone = 0; // 0 source, 1 destination, 2 amount, 3 response, 4 what scales it (via), 5 a narrow row's value
    };

    // What a finger's tap picks in a narrow window's row. An empty one has only a source and a destination to give.
    void pick(const Hit& h, int taps = 1) {
        if (h.slot < 0)
            return;
        Route s = context_.model.route(h.slot);
        if (h.zone == 1)
            chooseFrom(h.slot, false, s);
        else if (h.zone == 0 || s.source == kNoSource)
            chooseFrom(h.slot, true, s);
        else if (h.zone == 3)
            openResponse(h.slot);
        else if (h.zone == 4)
            chooseVia(h.slot, s);
        else if (h.zone == 5 && taps >= 2) {
            s.amount = 0.0f;
            context_.model.beginMatrixEdit();
            context_.model.setRoute(h.slot, s);
            context_.model.endMatrixEdit();
            redraw();
        }
    }

    static constexpr float kPager = 22.0f; // design px reserved for the page switch
    // A narrow window turns pages of as many whole rows as it has the height for.
    int perPage() const {
        if (!context_.narrow)
            return kMatrixPageSlots;
        const float pitch = rowPitch();
        if (slots_ <= kMatrixPageSlots && height() >= static_cast<float>(slots_) * pitch)
            return slots_;
        const float over = broad(width()) ? 0.0f : hba::ui::TouchRouter::kSquare;
        return std::clamp(static_cast<int>((height() - over) / pitch), 1, kMatrixPageSlots);
    }
    // A narrow window with width to spare (a phone on its side) has little height: the arrows stand beside the rows.
    bool broad(float across) const { return context_.narrow && across >= px(600.0f); }
    float rowsRight() const { return broad(width()) && pages() > 1 ? width() - px(96.0f) : width(); }
    int pages() const { return (slots_ + perPage() - 1) / perPage(); }
    int page() const { return top_ / perPage(); }
    int first() const { return page() * perPage(); }
    int last() const { return std::min(slots_, first() + perPage()); }
    void turn(int by) { showPage((page() + by + pages()) % pages()); }
    // In a narrow window, the arrows that turn the page stand still at either side of the routes' numbers: over the
    // rows, at the right, or one over the other beside them.
    struct Turner {
        visage::Point back, label, on; // the arrows' corners, and the left of the numbers' middle
        float labelW;
    };
    std::string turnerLabel(int pg) const {
        return std::to_string(pg * perPage() + 1) + "\xe2\x80\x93" +
               std::to_string(std::min(slots_, (pg + 1) * perPage())) + " of " + std::to_string(slots_);
    }
    Turner turnerAt() const {
        constexpr float kFinger = hba::ui::TouchRouter::kSquare;
        const std::string widest = "88\xe2\x80\x93"
                                   "88 of " +
                                   std::to_string(slots_);
        const float labelW = textWidth(context_, widest, 11.0f, Weight::medium) + px(4.0f);
        if (broad(width())) {
            const float middle = 0.5f * height(), centre = width() - 0.5f * std::max(labelW, kFinger);
            const float reach = px(10.0f);
            return {{centre - 0.5f * kFinger, middle - reach - kFinger},
                    {centre - 0.5f * labelW, middle},
                    {centre - 0.5f * kFinger, middle + reach},
                    labelW};
        }
        const float on = width() - kFinger, label = on - labelW;
        return {{label - kFinger, 0.0f}, {label, 0.5f * kFinger}, {on, 0.0f}, labelW};
    }
    std::string pageLabel(int pg) const {
        return std::to_string(pg * kMatrixPageSlots + 1) + "\xe2\x80\x93" +
               std::to_string(std::min(slots_, (pg + 1) * kMatrixPageSlots));
    }
    void showPage(int pg) {
        if (pg == page())
            return;
        // Another finger's press is on a route that no longer shows.
        lifted_ = {};
        if (dragSlot_ >= 0) {
            dragSlot_ = -1;
            button_ = visage::kMouseButtonNone;
            context_.model.endMatrixEdit();
        }
        top_ = pg * perPage();
        hover_ = {};
        for (auto& spot : spots_)
            spot->sync();
        redraw();
    }

    // The page switch's row: a finger's square tall with fingers, none where one page holds every route.
    float pagerHeight() const {
        if (pages() <= 1 || broad(width()))
            return 0.0f;
        return context_.touch ? std::max(px(kPager), hba::ui::TouchRouter::kSquare) : px(kPager);
    }
    // The page switch at the right end: where each page's word stands, and what answers for it.
    struct PageTab {
        int page;
        float x, w, left, right;
    };
    std::vector<PageTab> pageTabs() const {
        std::vector<float> words;
        for (int pg = 0; pg < pages(); ++pg)
            words.push_back(textWidth(context_, pageLabel(pg), 10.5f, Weight::medium));
        const float gap = px(16.0f);
        const auto cells = FingerRow{.gap = gap}.cells(words, context_.touch ? hba::ui::TouchRouter::kSquare : 0.0f);
        // A pointer's last word ends at the edge; a finger's keeps its square inside it.
        const float shift = width() - (context_.touch ? cells.back().right : cells.back().x + words.back());
        std::vector<PageTab> tabs;
        for (std::size_t i = 0; i < cells.size(); ++i)
            tabs.push_back(
                {static_cast<int>(i), cells[i].x + shift, words[i], cells[i].left + shift, cells[i].right + shift});
        return tabs;
    }
    // With fingers each page's square is a control of its own, which the router aims at and touchTargets counts.
    void placeSpots() {
        const auto show = [](Hotspot& spot, bool shown) {
            if (spot.isVisible() != shown)
                spot.setVisible(shown);
        };
        const bool turns = context_.narrow && pages() > 1;
        for (auto& spot : turnSpots_)
            show(*spot, turns);
        if (turns) {
            const Turner turner = turnerAt();
            constexpr float kFinger = hba::ui::TouchRouter::kSquare;
            turnSpots_[0]->setBounds(turner.back.x, turner.back.y, kFinger, kFinger);
            turnSpots_[1]->setBounds(turner.on.x, turner.on.y, kFinger, kFinger);
        }
        for (auto& spot : spots_)
            show(*spot, context_.touch && !context_.narrow);
        if (spots_.empty() || context_.narrow)
            return;
        const auto tabs = pageTabs();
        for (std::size_t i = 0; i < spots_.size(); ++i)
            spots_[i]->setBounds(tabs[i].left, 0.0f, tabs[i].right - tabs[i].left, pagerHeight());
    }

    std::string depthName(int slot) const {
        const Model& m = context_.model;
        if (slot >= slots_ || m.route(slot).source == kNoSource)
            return "Off";
        const Route s = m.route(slot);
        return "Depth of " + std::string(m.source(s.source).name) + " to " +
               (s.dest >= 0 ? m.destName(s.dest) : std::string("nothing")) + ", " +
               std::to_string(static_cast<int>(std::lround(s.amount * 100.0f))) + "%";
    }
    // In a narrow window each route's depth is a control of its own, for the router to aim at and touchTargets to
    // count. An empty slot has none.
    void placeDepthSpots() {
        for (std::size_t at = 0; at < depthSpots_.size(); ++at) {
            const int slot = first() + static_cast<int>(at);
            Hotspot& spot = *depthSpots_[at];
            const bool shown = context_.narrow && slot < last() && context_.model.route(slot).source != kNoSource;
            if (spot.isVisible() != shown)
                spot.setVisible(shown);
            if (!shown)
                continue;
            const Row r = row(slot);
            const float left = r.x + r.amtX - px(6.0f);
            spot.setBounds(left, r.y, r.x + r.mapX - px(4.0f) - left, r.h + px(4.0f));
            spot.sync();
        }
    }

    // In a narrow window, one route a row, a finger apart: a few rows at least, and a page of them at most.
    Span narrowHeight(float across) const override {
        const auto rows = [this](int most) { return static_cast<float>(std::min(slots_, most)) * rowPitch(); };
        const float pager = broad(px(across)) ? 0.0f : hba::ui::TouchRouter::kSquare;
        return {(pager + rows(3)) / context_.scale, (pager + 1.1f * rows(kMatrixPageSlots)) / context_.scale};
    }

    // A row and the room under it, where the page has it.
    float rowPitch() const { return context_.touch ? std::max(px(40.0f), hba::ui::TouchRouter::kSquare) : px(40.0f); }

    Row row(int i) const {
        const int shownSlots = std::min(slots_, perPage());
        const int columns = context_.narrow ? 1 : 2;
        const int kPerColumn = std::max(1, (shownSlots + columns - 1) / columns);
        const int local = i - first();
        const float top = pagerHeight();
        const float gap = px(56.0f);
        const float w = columns == 1 ? rowsRight() : (width() - gap) * 0.5f;
        const float room = (height() - top) / static_cast<float>(kPerColumn);
        const float h = context_.narrow ? std::min(1.2f * rowPitch(), room) : std::min(rowPitch(), room);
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
            if (context_.narrow && lx > r.mapX)
                return {i, 5};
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
    int top_ = 0;       // a slot of the page that shows
    std::vector<std::unique_ptr<Hotspot>> spots_; // one a page
    std::vector<std::unique_ptr<Hotspot>> turnSpots_;
    std::vector<Hotspot*> turnRow_;
    std::vector<Hotspot*> spotRow_;
    std::vector<std::unique_ptr<Hotspot>> depthSpots_; // one a row of a narrow window
    LiftedPress lifted_; // on anything in such a row but its depth, and on a wide row's names
    float lastX_ = 0.0f;
    bool primed_ = false, wasLive_ = false;
    bool via_ = false; // the product's routes can be scaled by a second source
};

} // namespace

std::unique_ptr<Panel> makeMatrixEditor(Context& context) { return std::make_unique<MatrixEditor>(context); }

} // namespace hba::kit
