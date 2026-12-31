// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"
#include "tile.h"

#include <hba/kit/controls.h>
#include <hba/kit/mod.h>

namespace tl::ui {
namespace {
using Button = hba::kit::TextButton;
using hba::kit::percent;
using hba::kit::Route;

std::string title(const Model& m, int source) {
    const auto info = m.source(source);
    if (info.macro >= 0) {
        const auto name = m.macroName(info.macro);
        if (!name.empty())
            return std::to_string(info.macro + 1) + "  " + name;
    }
    return std::string(info.name);
}

void showSourceMenu(Context& ctx, visage::Frame& anchor) {
    auto& m = ctx.model;
    const int current = ctx.selectedSource;
    visage::PopupMenu menu;
    const auto add = [&](visage::PopupMenu& group, int s) {
        const int n = ctx.targets(s).count;
        group.addOption(s, title(m, s) + (n ? "   ·   " + std::to_string(n) : "")).select(s == current);
    };
    if (ctx.sourceStation(current) || ctx.sourcePage(current) < kMatrixTab)
        menu.addOption(0, "Show " + title(m, current));
    for (std::size_t i = 0; i < kTraceCount; ++i)
        add(menu, static_cast<int>(kTraceFirst + i));
    menu.addBreak();
    visage::PopupMenu motion("Motion"), macros("Macros"), playing("Performance");
    for (int s = 1; s < m.sourceCount(); ++s)
        if (!isTrace(static_cast<ModSource>(s)))
            add(m.isMacro(s) ? macros : ctx.sourcePage(s) < kMatrixTab ? motion : playing, s);
    menu.addSubMenu(std::move(motion));
    menu.addSubMenu(std::move(macros));
    menu.addSubMenu(std::move(playing));
    menu.addOption(m.sourceCount(), "Matrix");
    menu.onSelection() = [&ctx, current](int id) {
        if (id == 0)
            ctx.openSource(current);
        else if (id == ctx.model.sourceCount())
            ctx.showMatrix();
        else if (id > 0 && id < ctx.model.sourceCount())
            ctx.selectLink(id);
    };
    ctx.showMenu(menu, anchor);
}

void visit(Context& ctx, int dest) {
    const auto id = static_cast<ParamId>(dest);
    if (id == ParamId::bodyShift)
        ctx.timeAxis = 1;
    if (id == ParamId::hitLead || id == ParamId::hitTail)
        ctx.gateAxis = 1;
    if (id == ParamId::airEdge || id == ParamId::airReturn)
        ctx.toneAxis = 1;
    ctx.turnTo = "Controls";
    switch (Model::destSection(id)) {
    case Section::time:
        return ctx.openStation(Focus::time);
    case Section::bands:
        return ctx.openStation(Focus::bands);
    case Section::gate:
        return ctx.openStation(Focus::gate);
    case Section::tone:
        return ctx.openStation(Focus::tone);
    case Section::splice:
        return ctx.openStation(Focus::splice);
    case Section::traces:
        return ctx.openStation(Focus::traces);
    case Section::motion:
        if (id != ParamId::motion)
            ctx.turnTo = "Time";
        for (int lane = 0; lane < kModCount; ++lane)
            for (int field = 0; field < kModFieldCount; ++field)
                if (modParam(lane, static_cast<ModField>(field)) == id)
                    return ctx.openMotion(lane);
        return ctx.showMatrix();
    default:
        ctx.turnTo = hba::kit::kVoiceGroup;
        return ctx.openStation(Focus::output);
    }
}

bool stillLinked(Model& m, int slot, Route& expected) {
    const auto current = m.route(slot);
    if (m.hostHoldsDepth(slot))
        expected.amount = current.amount;
    return current == expected;
}

void showTargets(Context& ctx, visage::Frame& anchor) {
    ctx.finishLinkDepth();
    auto& m = ctx.model;
    const int source = ctx.selectedSource;
    const int slot = ctx.linkedSlot(source);
    if (slot < 0)
        return addLink(ctx, anchor, source);
    auto held = m.route(slot);
    std::array<Route, kModSlotCount> routes{};
    visage::PopupMenu menu;
    for (int i = 0; i < m.routeSlots(); ++i) {
        const auto r = m.route(i);
        if (r.source != source || r.dest < 0)
            continue;
        routes[static_cast<std::size_t>(i)] = r;
        const auto via = r.via ? "  via " + title(m, r.via) : std::string{};
        menu.addOption(i, m.destName(r.dest) + "   " + percent(r.amount) + via).select(slot == i);
    }
    menu.addBreak();
    enum { go = kModSlotCount, curve, reverse, remove };
    menu.addOption(go, "Show " + std::string(m.destGroup(held.dest)) + "   ·   " + m.destName(held.dest));
    menu.addOption(curve, "Edit response");
    menu.addOption(reverse, "Invert depth");
    menu.addOption(remove, "Remove link to " + m.destName(held.dest));
    menu.onSelection() = [&ctx, source, slot, held, routes](int id) mutable {
        auto& model = ctx.model;
        if (ctx.selectedSource != source || id < 0)
            return;
        if (id < kModSlotCount) {
            auto saved = routes[static_cast<std::size_t>(id)];
            if (saved.source == source && stillLinked(model, id, saved))
                ctx.selectLink(source, id);
            return;
        }
        if (!stillLinked(model, slot, held))
            return;
        if (id == go)
            visit(ctx, held.dest);
        else if (id == curve)
            ctx.openMapping(source, slot);
        else if (id == remove || id == reverse) {
            auto r = held;
            r.amount = -r.amount;
            model.beginMatrixEdit();
            model.setRoute(slot, id == remove ? Route{} : r);
            model.endMatrixEdit();
        }
    };
    ctx.showMenu(menu, anchor);
}

class LinkSource final : public SourceTile {
  public:
    explicit LinkSource(Context& ctx)
        : SourceTile(
              ctx, [&ctx] { return ctx.selectedSource; },
              [&ctx] { return "Link source " + title(ctx.model, ctx.selectedSource); },
              [this] { showSourceMenu(ctx_, *this); }) {}
    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float p = ctx_.px(5), h = height(), w = width();
        canvas.setColor(t.accentA(hover_ ? 0.20f : 0.105f));
        canvas.roundedRectangle(0, 0, w, h, p);
        const auto info = ctx_.model.source(ctx_.selectedSource);
        const auto label =
            ctx_.narrow && info.macro < 0 ? std::string(info.tag) : title(ctx_.model, ctx_.selectedSource);
        const float mid = h * 0.5f;
        if (!ctx_.narrow) {
            canvas.setColor(t.accentA(0.65f));
            for (int i = -1; i <= 1; ++i) {
                canvas.circle(p * 1.7f, mid + static_cast<float>(i) * p - 1, 2);
                canvas.circle(p * 2.5f, mid + static_cast<float>(i) * p - 1, 2);
            }
        }
        const float start = ctx_.narrow ? p : 4 * p;
        const float space = w - start - 4 * p;
        text(canvas, ctx_, hba::kit::fitText(ctx_, label, space, 12, Weight::medium), start, 0, space, h, 12, 1,
             Weight::medium, visage::Font::kCenter, t.accent);
        canvas.setColor(t.accent);
        canvas.segment(w - 3 * p, mid - 0.35f * p, w - 2.35f * p, mid + 0.35f * p, 1.2f, true);
        canvas.segment(w - 2.35f * p, mid + 0.35f * p, w - 1.7f * p, mid - 0.35f * p, 1.2f, true);
        Hotspot::draw(canvas);
    }
};

class LinkDepth final : public Tile {
  public:
    explicit LinkDepth(Context& ctx)
        : Tile(
              ctx,
              [&ctx] {
                  const int slot = ctx.linkedSlot(ctx.selectedSource);
                  return slot < 0 ? std::string("Link depth") : "Link depth " + percent(ctx.model.route(slot).amount);
              },
              [this] { showTargets(ctx_, *this); }) {
        ctx.finishLinkDepth = [this] { finish(); };
    }
    ~LinkDepth() override {
        finish();
        ctx_.finishLinkDepth = [] {};
    }
    bool keyPress(const visage::KeyEvent& key) override {
        using K = visage::KeyCode;
        const auto code = key.keyCode();
        const int step = code == K::Up || code == K::Right ? 1 : code == K::Down || code == K::Left ? -1 : 0;
        if (key.isMainModifier() || !step || slot_ >= 0)
            return Tile::keyPress(key);
        const int slot = ctx_.linkedSlot(ctx_.selectedSource);
        if (slot < 0)
            return false;
        auto& m = ctx_.model;
        auto r = m.route(slot);
        r.amount = std::clamp(r.amount + static_cast<float>(step) * (key.isShiftDown() ? 0.001f : 0.01f), -1.0f, 1.0f);
        m.beginMatrixEdit();
        m.setRoute(slot, r);
        m.endMatrixEdit();
        return true;
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (slot_ >= 0 || ctx_.dragSource)
            return;
        if (e.shouldTriggerPopup())
            return activate();
        if (!e.isLeftButton())
            return;
        focusChanged(true, true);
        slot_ = ctx_.linkedSlot(ctx_.selectedSource);
        if (slot_ < 0)
            return;
        held_ = ctx_.model.route(slot_);
        last_ = e.position;
        press_.hold(e);
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (slot_ < 0 ||
            (!editing_ &&
             (ctx_.touch ? !press_.pull(e) : std::hypot(e.position.x - last_.x, e.position.y - last_.y) < ctx_.px(2))))
            return;
        auto& m = ctx_.model;
        if (ctx_.linkedSlot(ctx_.selectedSource) != slot_ || !stillLinked(m, slot_, held_))
            return finish();
        const auto delta = e.position - last_;
        if (!editing_) {
            horizontal_ = std::abs(delta.x) > std::abs(delta.y);
            editing_ = true;
            m.beginMatrixEdit();
        }
        last_ = e.position;
        const float distance = horizontal_ ? delta.x : -delta.y;
        held_.amount =
            std::clamp(held_.amount + distance * (e.isShiftDown() ? 0.1f : 1.0f) / ctx_.px(100), -1.0f, 1.0f);
        m.setRoute(slot_, held_);
        held_ = m.route(slot_);
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (slot_ < 0 || (!e.isCancelled() && e.button_id != visage::kMouseButtonLeft))
            return;
        const bool open = !editing_ && press_.lift(*this, e) && slot_ == ctx_.linkedSlot(ctx_.selectedSource) &&
                          stillLinked(ctx_.model, slot_, held_);
        finish();
        if (open)
            activate();
    }
    void finish() {
        press_.drop();
        slot_ = -1;
        if (std::exchange(editing_, false))
            ctx_.model.endMatrixEdit();
    }
    void draw(visage::Canvas& canvas) override {
        const int slot = ctx_.linkedSlot(ctx_.selectedSource);
        if (slot < 0)
            return;
        const auto amount = ctx_.model.route(slot).amount;
        const float w = width(), h = height(), mid = w * 0.5f;
        const auto& t = ctx_.theme;
        text(canvas, ctx_, percent(amount), 0, 0, w, h - ctx_.px(3), 12, 1, Weight::medium, visage::Font::kCenter);
        hline(canvas, 0, h - 3, w, 1, t.inkA(0.25f));
        hline(canvas, mid + mid * std::min(0.0f, amount), h - 3, mid * std::abs(amount), 2, t.accent);
        vline(canvas, mid, h - 6, 5, 1, t.inkA(0.8f));
        Hotspot::draw(canvas);
    }

  private:
    int slot_ = -1;
    Route held_;
    bool editing_ = false, horizontal_ = false;
    visage::Point last_{};
    hba::kit::LiftedPress press_;
};

class Links final : public Panel {
  public:
    explicit Links(Context& c)
        : Panel(c), source_(add<LinkSource>(c)),
          dest_(add<Button>(c, "Destination", [this] { showTargets(context_, dest_); })), depth_(add<LinkDepth>(c)),
          more_(add<Button>(c, "+ Link", [this] { addLink(context_, more_, context_.selectedSource); })),
          curve_(add<Button>(c, "Curve", [&c] { c.openMapping(c.selectedSource, c.linkedSlot(c.selectedSource)); })),
          matrix_(add<Button>(c, "Matrix", [&c] { c.showMatrix(); })) {
        dest_.setMenu(true);
        for (auto* b : {&dest_, &more_, &curve_, &matrix_})
            b->setLook(Button::Look::framed);
        more_.setName("Add link");
    }
    void tick() override {
        auto& ctx = context_;
        if (!isDrawing()) {
            depth_.finish();
            return;
        }
        if (ctx.focus == Focus::motion && ctx.motionTab == kResponsesTab && ctx.mapSource > 0 &&
            (ctx.selectedSource != ctx.mapSource || ctx.linkSlot != ctx.mapSlot))
            ctx.selectLink(ctx.mapSource, ctx.mapSlot);
        const int src = ctx.selectedSource;
        const auto targets = ctx.targets(src);
        const int slot = targets.slot;
        const auto route = slot < 0 ? Route{} : ctx.model.route(slot);
        const auto label = title(ctx.model, src);
        const auto count = targets.count;
        if (slot == slot_ && route == route_ && src == src_ && label == label_ && count == count_)
            return;
        if (slot_ != slot || src_ != src || route_.dest != route.dest)
            depth_.finish();
        src_ = src;
        slot_ = slot;
        route_ = route;
        label_ = label;
        count_ = count;
        source_.sync();
        source_.redraw();
        depth_.sync();
        depth_.redraw();
        resized();
    }
    void resized() override {
        auto& ctx = context_;
        const float w = width(), h = height(), gap = px(5);
        const bool compact = ctx.narrow || w < px(481) || (ctx.touch && w < 500);
        const bool linked = slot_ >= 0;
        const float arrow = compact ? px(15) : px(26);
        const float srcW = compact ? w * 0.26f : w * 0.22f;
        const float moreW = compact ? std::max(44.0f, px(45)) : px(64);
        const float depthW = compact ? std::max(44.0f, px(56)) : px(78);
        const float aux = compact ? 0 : px(64);
        const float end = compact ? w : w - 2 * aux - 2 * gap;
        const float destX = srcW + arrow;
        const float destW = end - destX - (linked ? moreW + depthW + gap * 2 : 0);
        source_.setBounds(0, 0, srcW, h);
        dest_.setBounds(destX, 0, destW, h);
        more_.setVisible(linked);
        depth_.setVisible(linked);
        curve_.setVisible(!compact);
        curve_.setEnabled(linked);
        matrix_.setVisible(!compact);
        if (linked) {
            depth_.setBounds(end - moreW - gap - depthW, 0, depthW, h);
            more_.setBounds(end - moreW, 0, moreW, h);
            more_.setLabel(compact ? "+" : "+ Link");
        }
        if (!compact) {
            curve_.setBounds(w - 2 * aux - gap, 0, aux, h);
            matrix_.setBounds(w - aux, 0, aux, h);
        }
        auto label = linked ? ctx.model.destName(route_.dest) : std::string("Add destination");
        if (linked && !compact) {
            const auto group = std::string(ctx.model.destGroup(route_.dest)) + "  ·  ";
            if (hba::kit::textWidth(ctx, group + label, 11.5f, Weight::medium) < destW - px(36) && count_ < 2 &&
                !route_.via)
                label = group + label;
        }
        if (route_.via > 0)
            label += " via " + std::string(ctx.model.source(route_.via).tag);
        if (count_ > 1)
            label += "  +" + std::to_string(count_ - 1);
        dest_.setName("Destination " + label);
        dest_.setLabel(hba::kit::fitText(ctx, label, destW - px(36), 11.5f, Weight::medium));
        redraw();
    }
    void draw(visage::Canvas& canvas) override {
        const float x = source_.width(), mid = height() * 0.5f;
        const float end = dest_.x() - px(3), tip = px(4);
        canvas.setColor(context_.theme.inkA(0.67f));
        canvas.segment(x + px(3), mid, end, mid, 1.2f, true);
        canvas.segment(end - tip, mid - tip, end, mid, 1.2f, true);
        canvas.segment(end - tip, mid + tip, end, mid, 1.2f, true);
    }

  private:
    LinkSource& source_;
    Button& dest_;
    LinkDepth& depth_;
    Button &more_, &curve_, &matrix_;
    int src_ = -1, slot_ = -1, count_ = 0;
    Route route_;
    std::string label_;
};
} // namespace

void addLink(Context& ctx, visage::Frame& anchor, int source) {
    auto& m = ctx.model;
    if (source <= 0 || source >= m.sourceCount())
        return;
    ctx.finishLinkDepth();
    ctx.selectLink(source, ctx.linkedSlot(source));
    visage::PopupMenu menu;
    bool free = false;
    for (int i = 0; i < m.routeSlots(); ++i)
        free = free || m.route(i).source == 0;
    if (!free)
        menu.addOption(-1, "Every matrix slot is in use").enable(false);
    else {
        menu.addOption(-1, "Link " + title(m, source) + " to").enable(false);
        const auto dests = m.destinations();
        for (const auto& group : m.destGroupOrder()) {
            visage::PopupMenu sub(group);
            for (int p : dests)
                if (m.destGroup(p) == group)
                    sub.addOption(p, m.destName(p)).enable(m.findRoute(source, p) < 0);
            menu.addSubMenu(std::move(sub));
        }
        menu.onSelection() = [&ctx, source](int p) {
            if (p < 0 || ctx.selectedSource != source || ctx.model.findRoute(source, p) >= 0)
                return;
            const int slot = ctx.model.ensureRoute(source, p);
            if (slot >= 0)
                ctx.selectLink(source, slot);
        };
    }
    ctx.showMenu(menu, anchor);
}

std::unique_ptr<Panel> makeLinks(Context& ctx) { return std::make_unique<Links>(ctx); }
} // namespace tl::ui
