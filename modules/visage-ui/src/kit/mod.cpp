// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/controls.h>
#include <hba/kit/learn.h>
#include <hba/kit/mod.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace hba::kit {

namespace {

bool shown(const visage::Frame* frame) {
    for (const visage::Frame* f = frame; f != nullptr; f = f->parent()) {
        if (!f->isVisible())
            return false;
    }
    return true;
}

// The control under a window position that a carried source could land on, or -1.
int targetAt(const Context& ctx, visage::Point at) {
    for (std::size_t i = 0; i < ctx.modTargets.size(); ++i) {
        const auto& target = ctx.modTargets[i];
        if (target.frame == nullptr || !shown(target.frame))
            continue;
        const visage::Point local = at - target.frame->positionInWindow();
        if (local.x < 0.0f || local.y < 0.0f || local.x > target.frame->width() || local.y > target.frame->height())
            continue;
        if (!target.contains || target.contains(local.x, local.y))
            return static_cast<int>(i);
    }
    return -1;
}

std::string tagOf(const Model& model, int source) {
    return source == kNoSource ? std::string("Matrix") : std::string(model.source(source).tag);
}

// Menu ids.
constexpr int kRouteBase = 1000; // + slot * 16 + action
constexpr int kAddBase = 2000;   // + source
constexpr int kReset = 3000;
constexpr int kShowMatrix = 3001;
constexpr int kRename = 3002;
constexpr int kMapping = 3003;
constexpr int kEditValue = 3004;
constexpr int kHostMenu = 3005;
constexpr int kOpenPage = 4000; // + source
constexpr int kRemove = 0, kInvert = 1, kFirstDepth = 2, kResponse = 10;
constexpr std::array<float, 8> kDepths{0.25f, 0.5f, 0.75f, 1.0f, -0.25f, -0.5f, -0.75f, -1.0f};

// `name` and the route's depth, over what may be done to the route.
void addRouteSubmenu(visage::PopupMenu& menu, const std::string& name, int slot, float amount, bool response) {
    const std::string now = percent(amount);
    visage::PopupMenu sub(name + "   " + now);
    for (std::size_t d = 0; d < kDepths.size(); ++d) {
        const std::string depth = percent(kDepths[d]);
        sub.addOption(kRouteBase + slot * 16 + kFirstDepth + static_cast<int>(d), depth).select(depth == now);
    }
    sub.addBreak();
    if (response)
        sub.addOption(kRouteBase + slot * 16 + kResponse, "Response\xe2\x80\xa6");
    sub.addOption(kRouteBase + slot * 16 + kInvert, "Invert");
    sub.addOption(kRouteBase + slot * 16 + kRemove, "Remove");
    menu.addSubMenu(std::move(sub));
}

// Applies a route submenu's action to `slot`, if it still holds `expected` (a preset or an undo may
// have replaced the matrix while the menu was open). Returns the source left in the slot.
int applyRouteAction(Model& m, int slot, int action, const Route& expected) {
    Route r = m.route(slot);
    if (r.source != expected.source || r.dest != expected.dest)
        return kNoSource;
    if (action == kRemove)
        r = Route{};
    else if (action == kInvert)
        r.amount = -r.amount;
    else if (action - kFirstDepth < static_cast<int>(kDepths.size()))
        r.amount = kDepths[static_cast<std::size_t>(action - kFirstDepth)];
    if (r == m.route(slot))
        return r.source;
    m.beginMatrixEdit();
    m.setRoute(slot, r);
    m.endMatrixEdit();
    return r.source;
}

void editValue(Context& ctx, visage::Frame& anchor, int param, visage::Point at) {
    if (auto* tape = dynamic_cast<Tape*>(&anchor); tape && tape->id() == param)
        return tape->typeValue();
    const float w = std::min(anchor.width(), ctx.px(116.0f));
    const float h = std::min(anchor.height(), ctx.px(26.0f));
    ctx.editText(anchor, std::clamp(at.x - w * 0.5f, 0.0f, anchor.width() - w),
                 std::clamp(at.y - h * 0.5f, 0.0f, anchor.height() - h), w, h,
                 ctx.model.format(param, ctx.model.get(param)), 15.0f, [&ctx, param](const std::string& typed) {
                     if (const auto real = ctx.model.parse(param, typed)) {
                         ctx.settle(param);
                         ctx.model.begin(param);
                         ctx.model.set(param, *real);
                         ctx.model.end(param);
                     }
                 });
}

auto parameterActions(Context& ctx, visage::PopupMenu& menu, visage::Frame& anchor, int param, visage::Point at) {
    Model::HostMenu host;
    if (param >= 0) {
        const auto& info = ctx.model.param(param);
        if (ctx.editText && info.kind == Kind::continuous)
            menu.addOption(kEditValue, "Edit value…");
        menu.addOption(kReset, "Reset to default");
        addLearnOptions(ctx, menu, param);
        if (ctx.model.hostParameterMenu)
            host = ctx.model.hostParameterMenu(info.key);
        if (host)
            menu.addOption(kHostMenu, "Host menu…");
    }
    return [&ctx, &anchor, alive = anchor.aliveToken(), param, at, host = std::move(host),
            learnAt = learnPlace(ctx, anchor, at)](int option) {
        if (alive.expired())
            return true;
        if (option == kHostMenu && host)
            host();
        else if (option == kEditValue && ctx.editText)
            editValue(ctx, anchor, param, at);
        else if (option == kReset) {
            ctx.settle(param);
            ctx.model.begin(param);
            ctx.model.set(param, ctx.model.param(param).def);
            ctx.model.end(param);
        } else
            return takeLearnOption(ctx, param, option, learnAt);
        return true;
    };
}

} // namespace

std::string percent(float amount) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%+d%%", static_cast<int>(std::lround(amount * 100.0f)));
    return buf;
}

namespace {
visage::PopupMenu controlMenu(Context& ctx, visage::Frame& anchor, int param, visage::Point at, bool nested) {
    Model& model = ctx.model;
    const bool isDest = model.reach(param) > 0.0f;
    const auto routes = model.routesTo(param);
    visage::PopupMenu menu;
    if (!nested)
        menu.addOption(-2, std::string(model.param(param).name)).enable(false);

    for (const RouteView& r : routes) {
        const std::string name = tagOf(model, r.source);
        if (r.slot < 0) { // wired in by the source's own page
            menu.addOption(kOpenPage + r.source, name + "   " + percent(r.amount) + "   on its page");
            continue;
        }
        addRouteSubmenu(menu, name, r.slot, r.amount, static_cast<bool>(ctx.openMapping));
    }

    if (isDest) {
        bool free = false;
        for (int slot = 0; slot < model.routeSlots(); ++slot)
            free = free || model.route(slot).source == kNoSource;
        visage::PopupMenu macros("Assign to Macro");
        visage::PopupMenu add("Modulate with");
        for (int s = 1; s < model.sourceCount(); ++s) {
            const bool taken = std::any_of(routes.begin(), routes.end(),
                                           [s](const RouteView& r) { return r.slot >= 0 && r.source == s; });
            const int macro = model.source(s).macro;
            if (macro >= 0) {
                std::string label = "Macro " + std::to_string(macro + 1);
                if (const auto name = model.macroName(macro); !name.empty())
                    label += " · " + name;
                macros.addOption(kAddBase + s, label).select(taken).enable(free && !taken);
            } else
                add.addOption(kAddBase + s, tagOf(model, s)).select(taken).enable(free && !taken);
        }
        if (macros.hasOptions())
            menu.addSubMenu(std::move(macros));
        if (add.hasOptions())
            menu.addSubMenu(std::move(add));
        if (!free)
            menu.addOption(-3, "Modulation matrix full").enable(false);
        if (!routes.empty() && !ctx.touch) // a finger has no Alt: its depths are in each route's row above
            menu.addOption(-3, "Alt-drag the control to set depth").enable(false);
    }
    if (menu.hasOptions())
        menu.addBreak();
    auto parameter = parameterActions(ctx, menu, anchor, param, at);
    if (model.routeSlots() > 0 && ctx.showMatrix)
        menu.addOption(kShowMatrix, "Show the matrix");

    menu.onSelection() = [&ctx, param, isDest, routes, parameter = std::move(parameter)](int option) {
        if (parameter(option))
            return;
        Model& m = ctx.model;
        if (option == kShowMatrix) {
            if (ctx.showMatrix)
                ctx.showMatrix();
        } else if (option >= kOpenPage) {
            if (ctx.openSource)
                ctx.openSource(option - kOpenPage);
        } else if (option >= kAddBase && option < kAddBase + m.sourceCount() && isDest) {
            const int source = option - kAddBase;
            if (m.ensureRoute(source, param) >= 0)
                ctx.selectedSource = source;
        } else if (option >= kRouteBase && option < kRouteBase + m.routeSlots() * 16) {
            const int slot = (option - kRouteBase) / 16, action = (option - kRouteBase) % 16;
            const RouteView* view = nullptr;
            for (const RouteView& r : routes)
                view = r.slot == slot ? &r : view;
            if (view == nullptr)
                return;
            if (action == kResponse) {
                if (ctx.openMapping)
                    ctx.openMapping(view->source, slot);
                return;
            }
            const int left = applyRouteAction(m, slot, action, Route{view->source, param, view->amount});
            if (left != kNoSource)
                ctx.selectedSource = left;
        }
    };
    return menu;
}

// Visage sends selections from every submenu to the root by id.
constexpr int kYAxis = 100000;
void appendYAxis(visage::PopupMenu& target, const visage::PopupMenu& source) {
    for (const auto& item : source.options()) {
        if (item.isBreak())
            target.addBreak();
        else if (item.hasOptions()) {
            visage::PopupMenu sub(item.name());
            appendYAxis(sub, item);
            target.addSubMenu(std::move(sub));
        } else
            target.addOption(kYAxis + item.id(), item.name()).select(item.selected()).enable(item.enabled());
    }
}
} // namespace

void showControlMenu(Context& ctx, visage::Frame& anchor, int param, visage::Point at) {
    auto menu = controlMenu(ctx, anchor, param, at, false);
    ctx.showMenu(menu, anchor, at);
}

void showAxesMenu(Context& ctx, visage::Frame& anchor, int x, int y, visage::Point at) {
    if (x < 0 && y < 0)
        return;
    if (x < 0 || y < 0 || x == y)
        return showControlMenu(ctx, anchor, x >= 0 ? x : y, at);
    auto horizontal = controlMenu(ctx, anchor, x, at, true);
    auto vertical = controlMenu(ctx, anchor, y, at, true);
    visage::PopupMenu menu;
    menu.addSubMenu({"X · " + std::string(ctx.model.param(x).name), -1, horizontal.options()});
    visage::PopupMenu sub("Y · " + std::string(ctx.model.param(y).name));
    appendYAxis(sub, vertical);
    menu.addSubMenu(std::move(sub));
    menu.onSelection() = [xAction = horizontal.onSelection(), yAction = vertical.onSelection()](int option) {
        if (option >= kYAxis)
            yAction.callback(option - kYAxis);
        else
            xAction.callback(option);
    };
    ctx.showMenu(menu, anchor, at);
}

void showMacroMenu(Context& ctx, visage::Frame& anchor, int macroSource, visage::Point at,
                   std::function<void()> rename) {
    Model& model = ctx.model;
    struct Held {
        int slot;
        Route route;
    };
    std::vector<Held> routes;
    for (int i = 0; i < model.routeSlots(); ++i) {
        const Route r = model.route(i);
        if (r.source == macroSource)
            routes.push_back({i, r});
    }
    visage::PopupMenu menu;
    menu.addOption(-2, std::string(model.source(macroSource).name)).enable(false);
    for (const Held& h : routes)
        addRouteSubmenu(menu, model.destName(h.route.dest), h.slot, h.route.amount, static_cast<bool>(ctx.openMapping));
    menu.addOption(-3, routes.empty() ? "Drag the number onto a control to assign" : "Drag the number to add a target")
        .enable(false);
    menu.addBreak();
    if (ctx.openMapping && !routes.empty())
        menu.addOption(kMapping, "Edit responses\xe2\x80\xa6");
    menu.addOption(kRename, "Rename");
    const int macro = model.source(macroSource).macro;
    const int param = macro >= 0 ? model.macroParam(macro) : -1;
    auto parameter = parameterActions(ctx, menu, anchor, param, at);
    if (ctx.showMatrix)
        menu.addOption(kShowMatrix, "Show the matrix");
    menu.onSelection() = [&ctx, macroSource, routes, rename = std::move(rename),
                          parameter = std::move(parameter)](int option) {
        if (parameter(option))
            return;
        Model& m = ctx.model;
        if (option == kRename) {
            if (rename)
                rename();
        } else if (option == kShowMatrix) {
            if (ctx.showMatrix)
                ctx.showMatrix();
        } else if (option == kMapping) {
            if (ctx.openMapping)
                ctx.openMapping(macroSource, -1);
        } else if (option >= kRouteBase && option < kRouteBase + m.routeSlots() * 16) {
            const int slot = (option - kRouteBase) / 16, action = (option - kRouteBase) % 16;
            if (action == kResponse) {
                if (ctx.openMapping)
                    ctx.openMapping(macroSource, slot);
                return;
            }
            for (const Held& h : routes) {
                if (h.slot == slot) {
                    applyRouteAction(m, slot, action, h.route);
                    break;
                }
            }
        }
    };
    ctx.showMenu(menu, anchor, at);
}

bool carryStart(Context& ctx, int source, visage::Point from) {
    if (ctx.dragSource != kNoSource)
        return false;
    ctx.dragSource = source;
    ctx.hoverSource = source;
    ctx.dragFrom = from;
    ctx.dragAt = from;
    ctx.dropTarget = -1;
    return true;
}

void carryMove(Context& ctx, visage::Point at) {
    ctx.dragAt = at;
    ctx.dropTarget = targetAt(ctx, at);
}

bool carryDrop(Context& ctx) {
    const int source = ctx.dragSource;
    const auto* target = ctx.landingTarget();
    bool routed = false;
    if (source != kNoSource && target != nullptr) {
        const int param = target->param;
        if (ctx.model.reach(param) > 0.0f) {
            routed = ctx.model.ensureRoute(source, param) >= 0;
            if (routed)
                ctx.selectedSource = source;
        }
    }
    carryCancel(ctx);
    return routed;
}

void carryCancel(Context& ctx) {
    ctx.dragSource = kNoSource;
    ctx.dropTarget = -1;
}

namespace {
constexpr float kSourceGap = 17.0f;    // design px between two sources
constexpr float kColumnMargin = 16.0f; // what a narrow window keeps at its edge, where a finger can still land
} // namespace

SourceStrip::SourceStrip(Context& context, std::vector<int> sources) : context_(context) {
    for (int source : sources) {
        Chip chip;
        chip.source = source;
        chip.label = tagOf(context_.model, source);
        chip.spot = std::make_unique<RowHotspot>(
            context_,
            [this, source] {
                const std::string name = source == kNoSource ? std::string("Modulation matrix")
                                                             : std::string(context_.model.source(source).name);
                return context_.isSourceOpen && context_.isSourceOpen(source) ? name + ", open" : name;
            },
            [this, source] { open(source); });
        chip.spot->setVisible(false);
        chip.spot->setRow(&row_);
        addChild(chip.spot.get());
        row_.push_back(chip.spot.get());
        chips_.push_back(std::move(chip));
    }
    setName("Modulation sources");
    context_.live.push_back(this);
}

SourceStrip::~SourceStrip() {
    endCarry();
    std::erase(context_.live, static_cast<Live*>(this));
}

// The chips in rows `width` across in a narrow window (one row elsewhere), each row's from the left, and how many
// rows: one row stands at the right end.
int SourceStrip::flow(float width) {
    if (context_.touch)
        return flowForFingers(width);
    const float gap = context_.px(kSourceGap);
    float x = 0.0f;
    int row = 0;
    for (auto& chip : chips_) {
        chip.w = textWidth(context_, chip.label, 11.5f, Weight::regular) + context_.px(2.0f);
        if (context_.narrow && x > 0.0f && x + chip.w > width) {
            ++row;
            x = 0.0f;
        }
        chip.x = x;
        chip.row = row;
        x += chip.w + gap;
    }
    if (row == 0) {
        const float shift = std::max(0.0f, width - (x - gap));
        for (auto& chip : chips_)
            chip.x += shift;
    }
    return row + 1;
}

// As flow(), each source in a finger's square: a narrow window wraps them for it, its first at the row's edge; the
// one row elsewhere gives them what `width` lets it.
int SourceStrip::flowForFingers(float width) {
    const auto words = measured();
    const FingerRow fingers = fingerRow();
    int row = 0;
    for (std::size_t first = 0; first < chips_.size(); ++row) {
        std::vector<float> across;
        for (std::size_t i = first; i < chips_.size(); ++i) {
            across.push_back(words[i]);
            if (context_.narrow && across.size() > 1 && fingers.extent(across) > width) {
                across.pop_back();
                break;
            }
        }
        const float room = context_.narrow ? width : width - trail_;
        const auto cells = fingers.fit(across, room);
        const float shift = context_.narrow ? 0.0f : room - cells.back().x - across.back();
        for (const FingerCell& cell : cells) {
            auto& chip = chips_[first];
            chip.w = words[first++];
            chip.x = cell.x + shift;
            chip.left = cell.left + shift;
            chip.right = cell.right + shift;
            chip.row = row;
        }
    }
    return std::max(1, row);
}

FingerRow SourceStrip::fingerRow() const {
    return {.gap = context_.px(kSourceGap),
            .lead = context_.narrow ? context_.px(kColumnMargin) : hba::ui::TouchRouter::kSquare,
            .leadInside = !context_.narrow};
}

std::vector<float> SourceStrip::measured() {
    std::vector<float> words;
    for (const auto& chip : chips_)
        words.push_back(textWidth(context_, chip.label, 11.5f, Weight::regular) + context_.px(2.0f));
    return words;
}

void SourceStrip::layout() {
    rows_ = flow(width());
    laidOut_ = true;
    laidOutTouch_ = context_.touch;
    placeSpots();
}

void SourceStrip::placeSpots() {
    const float h = rowHeight();
    for (auto& chip : chips_) {
        if (chip.spot->isVisible() != context_.touch)
            chip.spot->setVisible(context_.touch);
        const float left = std::max(0.0f, chip.left), right = std::min(width(), chip.right);
        chip.spot->setBounds(left, static_cast<float>(chip.row) * h, std::max(0.0f, right - left), h);
    }
}

int SourceStrip::rowsIn(float width) {
    const int rows = flow(width);
    laidOut_ = false;
    return rows;
}

float SourceStrip::narrowHeight(float width) {
    return std::max(context_.px(26.0f), hba::ui::TouchRouter::kSquare) * static_cast<float>(rowsIn(width));
}

float SourceStrip::rowHeight() const { return height() / static_cast<float>(rows_); }

float SourceStrip::contentWidth() {
    // Asked by whatever is placing the strip, before the strip itself is resized: the scale may have changed since
    // the last layout, so the labels are measured again.
    const bool narrow = std::exchange(context_.narrow, false);
    const bool touch = std::exchange(context_.touch, false);
    flow(width());
    context_.narrow = narrow;
    context_.touch = touch;
    laidOut_ = false;
    return chips_.empty() ? 0.0f : chips_.back().x + chips_.back().w - chips_.front().x;
}

float SourceStrip::touchWidth() { return fingerRow().extent(measured()); }

int SourceStrip::hit(visage::Point at) const {
    const float pad = context_.px(8.0f);
    const int row = std::clamp(static_cast<int>(at.y / std::max(1.0f, rowHeight())), 0, rows_ - 1);
    for (std::size_t i = 0; i < chips_.size(); ++i) {
        if (laidOutTouch_) {
            if (chips_[i].row == row && at.x >= chips_[i].left && at.x < chips_[i].right)
                return static_cast<int>(i);
            continue;
        }
        if (chips_[i].row == row && at.x >= chips_[i].x - pad && at.x <= chips_[i].x + chips_[i].w + pad)
            return static_cast<int>(i);
    }
    return -1;
}

bool SourceStrip::selected(const Chip& chip) const {
    return context_.isSourceOpen && context_.isSourceOpen(chip.source);
}

void SourceStrip::tick() {
    if (!laidOut_ || laidOutTouch_ != context_.touch)
        layout();
    if (context_.touch)
        for (auto& chip : chips_)
            chip.spot->sync();
    Model& model = context_.model;
    bool moving = !primed_;
    // Whether anything is sounding is part of the picture: the dots return to full when it stops.
    float key = static_cast<float>(context_.hoverParam) * 3.0f + static_cast<float>(context_.selectedSource) * 17.0f +
                (carrying_ ? 0.5f : 0.0f) + (model.sounding() ? 0.25f : 0.0f);
    int chosen = -1;
    for (std::size_t i = 0; i < chips_.size(); ++i) {
        auto& chip = chips_[i];
        if (selected(chip))
            chosen = static_cast<int>(i);
        const bool points =
            context_.hoverParam >= 0 && chip.source != kNoSource && model.sourceMoves(chip.source, context_.hoverParam);
        chip.glow.target = (hover_ == static_cast<int>(i) || points) ? 1.0f : 0.0f;
        moving = chip.glow.step(context_.dt, 0.05f) || moving;
        if (chip.source != kNoSource) {
            key += static_cast<float>(model.routeCount(chip.source)) * static_cast<float>(i + 1) * 0.37f;
            float live = 0.0f;
            if (model.liveLevel(chip.source, live) && !model.isMacro(chip.source))
                moving = true; // its dot breathes while it sounds
        } else {
            for (int s = 0; s < model.routeSlots(); ++s)
                key += model.route(s).source != kNoSource ? 1.3f : 0.0f;
        }
    }
    if (chosen >= 0) {
        lineX_.target = chips_[static_cast<std::size_t>(chosen)].x;
        lineY_ = static_cast<float>(chips_[static_cast<std::size_t>(chosen)].row) * rowHeight();
        lineW_.target = chips_[static_cast<std::size_t>(chosen)].w;
    } else {
        lineW_.target = 0.0f;
    }
    if (!primed_) {
        lineX_.snap(lineX_.target);
        lineW_.snap(lineW_.target);
        primed_ = true;
    }
    moving = lineX_.step(context_.dt, 0.2f, 0.9f) || moving;
    moving = lineW_.step(context_.dt, 0.2f, 0.9f) || moving;
    if (key != key_) {
        key_ = key;
        moving = true;
    }
    if (moving)
        redraw();
}

void SourceStrip::draw(visage::Canvas& canvas) {
    const auto& ctx = context_;
    const Theme& t = ctx.theme;
    Model& model = ctx.model;
    const float h = rowHeight();
    for (std::size_t i = 0; i < chips_.size(); ++i) {
        const auto& chip = chips_[i];
        const bool isMatrix = chip.source == kNoSource;
        const bool wired = isMatrix ? model.anyRoutes() : model.routeCount(chip.source) > 0;
        const bool points = ctx.hoverParam >= 0 && !isMatrix && model.sourceMoves(chip.source, ctx.hoverParam);
        const float rest = selected(chip) ? 1.0f : (wired ? 0.72f : 0.4f);
        const float top = static_cast<float>(chip.row) * h;
        text(canvas, ctx, chip.label, chip.x, top, chip.w + ctx.px(4.0f), h - ctx.px(6.0f), 11.5f,
             lerp(rest, 1.0f, chip.glow.value), selected(chip) ? Weight::medium : Weight::regular);
        if (wired && !isMatrix) {
            // A dot for a source that is doing something; it follows the source while it sounds.
            float level = 1.0f, live = 0.0f;
            if (!model.isMacro(chip.source) && model.liveLevel(chip.source, live)) {
                const bool bipolar = model.source(chip.source).bipolar;
                level = 0.35f + 0.65f * std::clamp(bipolar ? 0.5f + 0.5f * live : live, 0.0f, 1.0f);
            }
            const float d = ctx.px(3.6f);
            canvas.setColor(points ? t.accent : t.inkA(level));
            canvas.circle(chip.x - d - ctx.px(3.5f), top + (h - ctx.px(6.0f)) * 0.5f - d * 0.5f, d);
        }
        if (!isMatrix && chip.source == ctx.selectedSource) {
            // The source whose depth Alt-drag sets.
            canvas.setColor(t.accent);
            canvas.rectangle(chip.x + chip.w * 0.5f - ctx.px(3.0f), top + h - ctx.px(3.0f), ctx.px(6.0f), ctx.px(1.6f));
        }
    }
    if (lineW_.value > 0.5f) {
        canvas.setColor(t.ink);
        canvas.rectangle(lineX_.value, lineY_ + h - ctx.px(6.5f), lineW_.value, std::max(1.0f, ctx.px(1.5f)));
    }
}

void SourceStrip::mouseMove(const visage::MouseEvent& e) {
    const int at = hit(e.position);
    if (at == hover_)
        return;
    hover_ = at;
    context_.hoverSource = at >= 0 ? chips_[static_cast<std::size_t>(at)].source : kNoSource;
    setCursorStyle(at >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
    redraw();
}

void SourceStrip::mouseExit(const visage::MouseEvent&) {
    hover_ = -1;
    if (!carrying_)
        context_.hoverSource = kNoSource;
    setCursorStyle(visage::MouseCursor::Arrow);
    redraw();
}

void SourceStrip::mouseDown(const visage::MouseEvent& e) {
    if (pressed_ >= 0 || carrying_ || e.shouldTriggerPopup())
        return; // a second button mid-press or mid-carry
    button_ = e.button_id;
    pressed_ = hit(e.position);
    downX_ = e.position.x;
    downY_ = e.position.y;
}

void SourceStrip::mouseDrag(const visage::MouseEvent& e) {
    if (pressed_ < 0)
        return;
    const Chip& chip = chips_[static_cast<std::size_t>(pressed_)];
    if (chip.source == kNoSource)
        return;
    if (!carrying_) {
        // A finger wanders further than a pointer and still taps.
        const float still = context_.touch ? hba::ui::TouchRouter::kSlop : context_.px(5.0f);
        if (std::hypot(e.position.x - downX_, e.position.y - downY_) < still)
            return;
        carrying_ = carryStart(context_, chip.source,
                               positionInWindow() + visage::Point(chip.x + chip.w * 0.5f, height() * 0.5f));
        if (!carrying_)
            return;
    }
    carryMove(context_, positionInWindow() + e.position);
}

void SourceStrip::mouseUp(const visage::MouseEvent& e) {
    if (e.button_id != button_ && !e.isCancelled())
        return; // only the button that started the press ends it
    const int pressed = pressed_;
    pressed_ = -1;
    if (e.isCancelled()) { // the window lost focus mid-press: nothing was chosen
        endCarry();
        return;
    }
    if (pressed < 0)
        return;
    const int source = chips_[static_cast<std::size_t>(pressed)].source;
    if (carrying_) {
        carrying_ = false;
        carryDrop(context_);
        if (hover_ < 0)
            context_.hoverSource = kNoSource;
        return;
    }
    open(source);
}

void SourceStrip::open(int source) {
    if (source != kNoSource)
        context_.selectedSource = source;
    if (context_.openSource)
        context_.openSource(source);
}

void SourceStrip::endCarry() {
    if (!carrying_)
        return;
    carrying_ = false;
    carryCancel(context_);
    if (hover_ < 0)
        context_.hoverSource = kNoSource;
}

namespace {
class ModOverlay final : public Panel {
  public:
    explicit ModOverlay(Context& ctx) : Panel(ctx) { setIgnoresMouseEvents(true, false); }

    void tick() override {
        const bool carrying = context_.dragSource != kNoSource;
        if (carrying || wasCarrying_)
            redraw();
        wasCarrying_ = carrying;
    }

    void draw(visage::Canvas& canvas) override {
        if (context_.dragSource == kNoSource)
            return;
        const Theme& t = context_.theme;
        const auto from = context_.dragFrom, at = context_.dragAt;
        const bool landing = context_.landingTarget() != nullptr;
        canvas.setColor(landing ? t.accent : t.inkA(0.55f));
        canvas.segment(from.x, from.y, at.x, at.y, px(1.3f), true);
        const float r = px(landing ? 5.0f : 3.5f);
        canvas.circle(at.x - r, at.y - r, 2.0f * r);
        const std::string tag = tagOf(context_.model, context_.dragSource);
        const float tw = textWidth(context_, tag, 11.0f, Weight::medium);
        canvas.setColor(t.bgA(0.86f));
        canvas.roundedRectangle(at.x + px(10.0f), at.y - px(22.0f), tw + px(14.0f), px(18.0f), px(4.0f));
        text(canvas, context_, tag, at.x + px(17.0f), at.y - px(22.0f), tw + px(4.0f), px(18.0f), 11.0f, 1.0f,
             Weight::medium);
    }

  private:
    bool wasCarrying_ = false;
};
} // namespace

std::unique_ptr<Panel> makeModOverlay(Context& context) { return std::make_unique<ModOverlay>(context); }

} // namespace hba::kit
