// SPDX-License-Identifier: AGPL-3.0-or-later
#include "mod.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace vl::ui {

namespace {

int choice(Model& model, ParamId id) { return static_cast<int>(std::lround(model.get(id))); }

// The controls each LFO's own destination moves (its page sets these, not the matrix).
std::vector<ParamId> lfo1Targets(Model& model) {
    switch (static_cast<Lfo1Dest>(choice(model, ParamId::lfo1Dest))) {
    case Lfo1Dest::cutoff1:
        return {ParamId::cutoff1};
    case Lfo1Dest::cutoffBoth:
        return {ParamId::cutoff1, ParamId::cutoff2};
    case Lfo1Dest::wtMorph:
        return {ParamId::wtMorph};
    case Lfo1Dest::hyperDetune:
        return {ParamId::hyperDetune};
    case Lfo1Dest::shapePw:
        return {ParamId::osc1Shape};
    case Lfo1Dest::filterBalance:
        return {ParamId::filterBalance};
    case Lfo1Dest::drive:
        return {ParamId::drive};
    default:
        return {};
    }
}

std::vector<ParamId> lfo2Targets(Model& model) {
    switch (static_cast<Lfo2Dest>(choice(model, ParamId::lfo2Dest))) {
    case Lfo2Dest::wtMorph:
        return {ParamId::wtMorph};
    case Lfo2Dest::cutoff2:
        return {ParamId::cutoff2};
    case Lfo2Dest::osc2Pitch:
        return {ParamId::osc2Semi};
    case Lfo2Dest::shapePw:
        return {ParamId::osc1Shape};
    case Lfo2Dest::fmAmount:
        return {ParamId::fmAmount};
    case Lfo2Dest::res1:
        return {ParamId::res1};
    default:
        return {};
    }
}

bool contains(const std::vector<ParamId>& list, ParamId id) {
    return std::find(list.begin(), list.end(), id) != list.end();
}

// Some LFO destinations hand the LFO's depth control to the filter envelope instead.
bool lfo1FeedsEnvelope(Model& model) {
    const auto dest = static_cast<Lfo1Dest>(choice(model, ParamId::lfo1Dest));
    return dest == Lfo1Dest::envMorph || dest == Lfo1Dest::envDrive;
}

bool lfo2FeedsEnvelope(Model& model) {
    const auto dest = static_cast<Lfo2Dest>(choice(model, ParamId::lfo2Dest));
    return dest == Lfo2Dest::envFm || dest == Lfo2Dest::envSync || dest == Lfo2Dest::envPitch;
}

// Sources wired in by their own pages.
void fixedRoutes(Model& model, ParamId id, std::vector<Route>& out) {
    const float a1 = model.get(ParamId::lfo1Amt), a2 = model.get(ParamId::lfo2Amt);
    float envelope = 0.0f;
    if (id == ParamId::cutoff1 || id == ParamId::cutoff2)
        envelope = model.get(ParamId::filtEnvAmt);
    const auto d1 = static_cast<Lfo1Dest>(choice(model, ParamId::lfo1Dest));
    const auto d2 = static_cast<Lfo2Dest>(choice(model, ParamId::lfo2Dest));
    if ((id == ParamId::wtMorph && d1 == Lfo1Dest::envMorph) || (id == ParamId::drive && d1 == Lfo1Dest::envDrive))
        envelope = a1;
    if ((id == ParamId::fmAmount && d2 == Lfo2Dest::envFm) || (id == ParamId::syncAmount && d2 == Lfo2Dest::envSync))
        envelope = a2;
    if (std::abs(envelope) > 0.005f)
        out.push_back({ModSource::envFilt, std::clamp(envelope, -1.0f, 1.0f), -1});
    if (std::abs(a1) > 0.005f && contains(lfo1Targets(model), id))
        out.push_back({ModSource::lfo1, std::clamp(a1, -1.0f, 1.0f), -1});
    if (std::abs(a2) > 0.005f && contains(lfo2Targets(model), id))
        out.push_back({ModSource::lfo2, std::clamp(a2, -1.0f, 1.0f), -1});
}

std::string percent(float amount) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%+d%%", static_cast<int>(std::lround(amount * 100.0f)));
    return buf;
}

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

// Menu ids.
constexpr int kRouteBase = 1000; // + slot * 16 + action
constexpr int kAddBase = 2000;   // + source
constexpr int kReset = 3000;
constexpr int kShowMatrix = 3001;
constexpr int kOpenPage = 3100; // + motion tab
constexpr int kRemove = 0, kInvert = 1, kFirstDepth = 2;
constexpr std::array<float, 8> kDepths{0.25f, 0.5f, 0.75f, 1.0f, -0.25f, -0.5f, -0.75f, -1.0f};

} // namespace

std::optional<ModDest> destFor(ParamId id) { return modDestFor(id); }

// The engine's reach (octaves or units) as a share of the control's whole range.
float destReach(ModDest dest) {
    const auto info = modDestInfo(dest);
    if (info.param == ParamId::count)
        return 0.5f;
    const auto& s = spec(info.param);
    const bool log = s.skew == 0.0f && s.min > 0.0f;
    const double span =
        log ? std::log2(static_cast<double>(s.max) / static_cast<double>(s.min)) : static_cast<double>(s.max - s.min);
    return span > 0.0 ? static_cast<float>(info.reach / span) : 0.0f;
}

const char* destGroup(ModDest dest) {
    switch (dest) {
    case ModDest::hyperDetune:
    case ModDest::hyperDensity:
    case ModDest::hyperSpread:
    case ModDest::wtMorph:
    case ModDest::osc1Shape:
    case ModDest::osc2Pitch:
    case ModDest::osc2Fine:
    case ModDest::fmAmount:
    case ModDest::syncAmount:
    case ModDest::ringMod:
    case ModDest::oscBalance:
    case ModDest::subLevel:
    case ModDest::noiseLevel:
        return "Oscillators";
    case ModDest::cutoff1:
    case ModDest::cutoff2:
    case ModDest::res1:
    case ModDest::res2:
    case ModDest::drive:
    case ModDest::filterBalance:
    case ModDest::keyTrack:
    case ModDest::filtEnvAmt:
        return "Filters";
    case ModDest::ampAttack:
    case ModDest::ampDecay:
    case ModDest::ampSustain:
    case ModDest::ampRelease:
    case ModDest::filtAttack:
    case ModDest::filtDecay:
    case ModDest::filtSustain:
    case ModDest::filtRelease:
        return "Envelopes";
    case ModDest::lfo1Rate:
    case ModDest::lfo1Amt:
    case ModDest::lfo2Rate:
    case ModDest::lfo2Amt:
        return "LFOs";
    case ModDest::phaserMix:
    case ModDest::phaserRate:
    case ModDest::phaserFreq:
    case ModDest::chorusMix:
    case ModDest::delayMix:
    case ModDest::delayTime:
    case ModDest::reverbMix:
    case ModDest::reverbDecay:
        return "Effects";
    default:
        return "Voice";
    }
}

const char* sourceTag(ModSource source) {
    switch (source) {
    case ModSource::velocity:
        return "Vel";
    case ModSource::modWheel:
        return "Wheel";
    case ModSource::aftertouch:
        return "AT";
    case ModSource::timbre:
        return "Slide";
    case ModSource::keyTrack:
        return "Key";
    case ModSource::envAmp:
        return "Env A";
    case ModSource::envFilt:
        return "Env F";
    case ModSource::lfo1:
        return "LFO 1";
    case ModSource::lfo2:
        return "LFO 2";
    case ModSource::macro1:
        return "M1";
    case ModSource::macro2:
        return "M2";
    case ModSource::macro3:
        return "M3";
    case ModSource::macro4:
        return "M4";
    case ModSource::macro5:
        return "M5";
    case ModSource::macro6:
        return "M6";
    case ModSource::macro7:
        return "M7";
    case ModSource::macro8:
        return "M8";
    default:
        return "Matrix";
    }
}

bool isMacro(ModSource source) {
    return static_cast<int>(source) >= static_cast<int>(ModSource::macro1) &&
           static_cast<int>(source) < static_cast<int>(ModSource::macro1) + kMacroCount;
}

ParamId macroParam(ModSource source) {
    const int k = std::clamp(static_cast<int>(source) - static_cast<int>(ModSource::macro1), 0, kMacroCount - 1);
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + k);
}

bool sourceBipolar(ModSource source) {
    return source == ModSource::lfo1 || source == ModSource::lfo2 || source == ModSource::timbre ||
           source == ModSource::keyTrack;
}

int findRoute(Model& model, ModSource source, ModDest dest) {
    for (int i = 0; i < kModSlotCount; ++i) {
        const ModSlot slot = model.modSlot(i);
        if (slot.source == source && slot.dest == dest)
            return i;
    }
    return -1;
}

MotionTab sourcePage(ModSource source) {
    switch (source) {
    case ModSource::envAmp:
        return MotionTab::ampEnv;
    case ModSource::envFilt:
        return MotionTab::filtEnv;
    case ModSource::lfo1:
        return MotionTab::lfo1;
    case ModSource::lfo2:
        return MotionTab::lfo2;
    default:
        return MotionTab::matrix;
    }
}

bool sourceLive(Model& model, ModSource source, float& value) {
    const auto& tel = model.visuals();
    switch (source) {
    case ModSource::lfo1:
        value = tel.lfo1Value;
        return tel.sounding;
    case ModSource::lfo2:
        value = tel.lfo2Value;
        return tel.sounding;
    case ModSource::envAmp:
        value = tel.envAmpValue;
        return tel.sounding;
    case ModSource::envFilt:
        value = tel.envFiltValue;
        return tel.sounding;
    default:
        if (isMacro(source)) { // a macro is where its control is, sounding or not
            value = model.get(macroParam(source));
            return true;
        }
        return false;
    }
}

std::vector<Route> routesTo(Model& model, ParamId id) {
    std::vector<Route> out;
    fixedRoutes(model, id, out);
    if (const auto dest = destFor(id)) {
        for (int i = 0; i < kModSlotCount; ++i) {
            const ModSlot slot = model.modSlot(i);
            if (slot.source != ModSource::off && slot.dest == *dest)
                out.push_back({slot.source, slot.amount, i});
        }
    }
    return out;
}

bool sourceMoves(Model& model, ModSource source, ParamId id) {
    for (const Route& r : routesTo(model, id)) {
        if (r.source == source)
            return true;
    }
    return false;
}

int routeCount(Model& model, ModSource source) {
    int n = 0;
    for (int i = 0; i < kModSlotCount; ++i) {
        const ModSlot slot = model.modSlot(i);
        if (slot.source == source && std::abs(slot.amount) > 0.005f)
            ++n;
    }
    const bool l1 = std::abs(model.get(ParamId::lfo1Amt)) > 0.005f, l2 = std::abs(model.get(ParamId::lfo2Amt)) > 0.005f;
    const bool env1 = lfo1FeedsEnvelope(model), env2 = lfo2FeedsEnvelope(model);
    if (source == ModSource::envFilt)
        n += (std::abs(model.get(ParamId::filtEnvAmt)) > 0.005f ? 1 : 0) + (l1 && env1 ? 1 : 0) + (l2 && env2 ? 1 : 0);
    if (source == ModSource::lfo1 && l1 && !env1)
        ++n;
    if (source == ModSource::lfo2 && l2 && !env2)
        ++n;
    return n;
}

int ensureRoute(Model& model, ModSource source, ModDest dest, float amount) {
    int free = -1;
    for (int i = 0; i < kModSlotCount; ++i) {
        const ModSlot slot = model.modSlot(i);
        if (slot.source == source && slot.dest == dest)
            return i;
        if (free < 0 && slot.source == ModSource::off)
            free = i;
    }
    if (free < 0)
        return -1;
    model.beginMatrixEdit();
    model.setModSlot(free, ModSlot{source, dest, amount});
    return free;
}

void showControlMenu(Context& ctx, visage::Frame& anchor, ParamId id, visage::Point at) {
    Model& model = ctx.model;
    const auto dest = destFor(id);
    const auto routes = routesTo(model, id);
    visage::PopupMenu menu;
    menu.addOption(-2, std::string(spec(id).name)).enable(false);

    for (const Route& r : routes) {
        const std::string title = std::string(sourceTag(r.source)) + "   " + percent(r.amount);
        if (r.slot < 0) { // wired in by the source's own page
            menu.addOption(kOpenPage + static_cast<int>(sourcePage(r.source)), title + "   on its page");
            continue;
        }
        visage::PopupMenu sub(title);
        for (std::size_t d = 0; d < kDepths.size(); ++d)
            sub.addOption(kRouteBase + r.slot * 16 + kFirstDepth + static_cast<int>(d), percent(kDepths[d]));
        sub.addBreak();
        sub.addOption(kRouteBase + r.slot * 16 + kInvert, "Invert");
        sub.addOption(kRouteBase + r.slot * 16 + kRemove, "Remove");
        menu.addSubMenu(std::move(sub));
    }

    if (dest) {
        visage::PopupMenu add("Modulate with");
        for (int s = 1; s < static_cast<int>(ModSource::count); ++s) {
            const auto source = static_cast<ModSource>(s);
            bool taken = false;
            for (const Route& r : routes)
                taken = taken || (r.slot >= 0 && r.source == source);
            add.addOption(kAddBase + s, sourceTag(source)).enable(!taken);
        }
        menu.addSubMenu(std::move(add));
        if (!routes.empty())
            menu.addOption(-3, "Alt-drag the control to set depth").enable(false);
    } else {
        menu.addOption(-3, "A choice, not a modulation target").enable(false);
    }
    menu.addBreak();
    menu.addOption(kReset, "Reset to default");
    menu.addOption(kShowMatrix, "Show the matrix");

    menu.onSelection() = [&ctx, id, dest, routes](int option) {
        Model& m = ctx.model;
        if (option == kReset) {
            m.begin(id);
            m.set(id, spec(id).def);
            m.end(id);
        } else if (option == kShowMatrix) {
            ctx.setMotion(MotionTab::matrix);
        } else if (option >= kOpenPage && option < kOpenPage + 5) {
            ctx.setMotion(static_cast<MotionTab>(option - kOpenPage));
        } else if (option >= kAddBase && option < kAddBase + static_cast<int>(ModSource::count) && dest) {
            const auto source = static_cast<ModSource>(option - kAddBase);
            if (ensureRoute(m, source, *dest) >= 0)
                ctx.selectedSource = source;
        } else if (option >= kRouteBase && option < kRouteBase + kModSlotCount * 16) {
            const int slot = (option - kRouteBase) / 16, action = (option - kRouteBase) % 16;
            ModSlot s = m.modSlot(slot);
            // The matrix may have been replaced while the menu was open (a preset, an undo).
            bool same = false;
            for (const Route& r : routes)
                same = same || (r.slot == slot && r.source == s.source && dest && s.dest == *dest);
            if (!same)
                return;
            if (action == kRemove)
                s = ModSlot{};
            else if (action == kInvert)
                s.amount = -s.amount;
            else if (action - kFirstDepth < static_cast<int>(kDepths.size()))
                s.amount = kDepths[static_cast<std::size_t>(action - kFirstDepth)];
            if (s == m.modSlot(slot))
                return;
            if (s.source != ModSource::off)
                ctx.selectedSource = s.source;
            m.beginMatrixEdit();
            m.setModSlot(slot, s);
        }
    };
    menu.show(&anchor, at);
}

void carryStart(Context& ctx, ModSource source, visage::Point from) {
    ctx.dragSource = source;
    ctx.hoverSource = source;
    ctx.dragFrom = from;
    ctx.dragAt = from;
    ctx.dropTarget = -1;
}

void carryMove(Context& ctx, visage::Point at) {
    ctx.dragAt = at;
    ctx.dropTarget = targetAt(ctx, at);
}

bool carryDrop(Context& ctx) {
    const ModSource source = ctx.dragSource;
    const int target = ctx.dropTarget;
    bool routed = false;
    if (source != ModSource::off && target >= 0 && target < static_cast<int>(ctx.modTargets.size())) {
        if (const auto dest = destFor(ctx.modTargets[static_cast<std::size_t>(target)].id)) {
            routed = ensureRoute(ctx.model, source, *dest) >= 0;
            if (routed)
                ctx.selectedSource = source;
        }
    }
    carryCancel(ctx);
    return routed;
}

void carryCancel(Context& ctx) {
    ctx.dragSource = ModSource::off;
    ctx.dropTarget = -1;
}

void showMacroMenu(Context& ctx, visage::Frame& anchor, ModSource macro, visage::Point at,
                   std::function<void()> rename) {
    Model& model = ctx.model;
    struct Held {
        int slot;
        ModSlot route;
    };
    std::vector<Held> routes;
    for (int i = 0; i < kModSlotCount; ++i) {
        const ModSlot slot = model.modSlot(i);
        if (slot.source == macro)
            routes.push_back({i, slot});
    }
    visage::PopupMenu menu;
    menu.addOption(-2, std::string(modSourceName(macro))).enable(false);
    for (const Held& h : routes) {
        visage::PopupMenu sub(std::string(modDestName(h.route.dest)) + "   " + percent(h.route.amount));
        for (std::size_t d = 0; d < kDepths.size(); ++d)
            sub.addOption(kRouteBase + h.slot * 16 + kFirstDepth + static_cast<int>(d), percent(kDepths[d]));
        sub.addBreak();
        sub.addOption(kRouteBase + h.slot * 16 + kInvert, "Invert");
        sub.addOption(kRouteBase + h.slot * 16 + kRemove, "Remove");
        menu.addSubMenu(std::move(sub));
    }
    menu.addOption(-3, routes.empty() ? "Drag the number onto a control to assign" : "Drag the number to add a target")
        .enable(false);
    menu.addBreak();
    constexpr int kRename = 3002;
    menu.addOption(kRename, "Rename");
    menu.addOption(kReset, "Set to zero");
    menu.addOption(kShowMatrix, "Show the matrix");
    menu.onSelection() = [&ctx, macro, routes, rename = std::move(rename)](int option) {
        Model& m = ctx.model;
        if (option == kRename) {
            if (rename)
                rename();
        } else if (option == kReset) {
            const ParamId id = macroParam(macro);
            m.begin(id);
            m.set(id, spec(id).def);
            m.end(id);
        } else if (option == kShowMatrix) {
            ctx.setMotion(MotionTab::matrix);
        } else if (option >= kRouteBase && option < kRouteBase + kModSlotCount * 16) {
            const int slot = (option - kRouteBase) / 16, action = (option - kRouteBase) % 16;
            ModSlot s = m.modSlot(slot);
            // Act only if the slot still holds the route the menu was built for.
            bool same = false;
            for (const Held& h : routes)
                same = same || (h.slot == slot && h.route.source == s.source && h.route.dest == s.dest);
            if (!same)
                return;
            if (action == kRemove)
                s = ModSlot{};
            else if (action == kInvert)
                s.amount = -s.amount;
            else if (action - kFirstDepth < static_cast<int>(kDepths.size()))
                s.amount = kDepths[static_cast<std::size_t>(action - kFirstDepth)];
            if (s == m.modSlot(slot))
                return;
            m.beginMatrixEdit();
            m.setModSlot(slot, s);
        }
    };
    menu.show(&anchor, at);
}

// ---------------------------------------------------------------------------------------------
// SourceStrip

SourceStrip::SourceStrip(Context& context) : context_(context) {
    static constexpr ModSource kOrder[] = {
        ModSource::velocity, ModSource::modWheel, ModSource::aftertouch, ModSource::timbre, ModSource::keyTrack,
        ModSource::envAmp,   ModSource::envFilt,  ModSource::lfo1,       ModSource::lfo2,   ModSource::off};
    for (ModSource source : kOrder) {
        Chip chip;
        chip.source = source;
        chip.label = sourceTag(source);
        chips_.push_back(chip);
    }
    setName("Modulation sources");
    context_.live.push_back(this);
}

SourceStrip::~SourceStrip() {
    endCarry();
    std::erase(context_.live, static_cast<Live*>(this));
}

void SourceStrip::layout() {
    const float gap = context_.px(17.0f);
    float x = 0.0f;
    for (auto& chip : chips_) {
        chip.w = textWidth(context_, chip.label, 11.5f, Weight::regular) + context_.px(2.0f);
        chip.x = x;
        x += chip.w + gap;
    }
    const float total = x - gap;
    const float shift = std::max(0.0f, width() - total);
    for (auto& chip : chips_)
        chip.x += shift;
    laidOut_ = true;
}

float SourceStrip::contentWidth() {
    if (!laidOut_)
        layout();
    return chips_.empty() ? 0.0f : chips_.back().x + chips_.back().w - chips_.front().x;
}

int SourceStrip::hit(float x) const {
    const float pad = context_.px(8.0f);
    for (std::size_t i = 0; i < chips_.size(); ++i) {
        if (x >= chips_[i].x - pad && x <= chips_[i].x + chips_[i].w + pad)
            return static_cast<int>(i);
    }
    return -1;
}

bool SourceStrip::selected(const Chip& chip) const {
    if (context_.focus != Focus::motion)
        return false;
    if (chip.source == ModSource::off)
        return context_.motionTab == MotionTab::matrix;
    const MotionTab page = sourcePage(chip.source);
    return page != MotionTab::matrix && page == context_.motionTab;
}

void SourceStrip::tick() {
    if (!laidOut_)
        layout();
    bool moving = !primed_;
    // Whether anything is sounding is part of the picture: the dots return to full when it stops.
    float key = static_cast<float>(context_.hoverParam) * 3.0f + static_cast<float>(context_.selectedSource) * 17.0f +
                (carrying_ ? 0.5f : 0.0f) + (context_.model.visuals().sounding ? 0.25f : 0.0f);
    int chosen = -1;
    for (std::size_t i = 0; i < chips_.size(); ++i) {
        auto& chip = chips_[i];
        if (selected(chip))
            chosen = static_cast<int>(i);
        const bool points = context_.hoverParam >= 0 && chip.source != ModSource::off &&
                            sourceMoves(context_.model, chip.source, static_cast<ParamId>(context_.hoverParam));
        chip.glow.target = (hover_ == static_cast<int>(i) || points) ? 1.0f : 0.0f;
        moving = chip.glow.step(context_.dt, 0.05f) || moving;
        if (chip.source != ModSource::off) {
            key += static_cast<float>(routeCount(context_.model, chip.source)) * static_cast<float>(i + 1) * 0.37f;
            float live = 0.0f;
            if (sourceLive(context_.model, chip.source, live))
                moving = true; // its dot breathes while it sounds
        } else {
            for (int s = 0; s < kModSlotCount; ++s)
                key += context_.model.modSlot(s).source != ModSource::off ? 1.3f : 0.0f;
        }
    }
    if (chosen >= 0) {
        lineX_.target = chips_[static_cast<std::size_t>(chosen)].x;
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
    const float h = height();
    for (std::size_t i = 0; i < chips_.size(); ++i) {
        const auto& chip = chips_[i];
        const bool isMatrix = chip.source == ModSource::off;
        bool wired = false;
        if (isMatrix) {
            for (int s = 0; s < kModSlotCount; ++s)
                wired = wired || ctx.model.modSlot(s).source != ModSource::off;
        } else {
            wired = routeCount(ctx.model, chip.source) > 0;
        }
        const bool points = ctx.hoverParam >= 0 && !isMatrix &&
                            sourceMoves(ctx.model, chip.source, static_cast<ParamId>(ctx.hoverParam));
        const float rest = selected(chip) ? 1.0f : (wired ? 0.72f : 0.4f);
        text(canvas, ctx, chip.label, chip.x, 0.0f, chip.w + ctx.px(4.0f), h - ctx.px(6.0f), 11.5f,
             lerp(rest, 1.0f, chip.glow.value), selected(chip) ? Weight::medium : Weight::regular);
        if (wired && !isMatrix) {
            // A dot for a source that is doing something; it follows the source while it sounds.
            float level = 1.0f, live = 0.0f;
            if (sourceLive(ctx.model, chip.source, live))
                level = 0.35f + 0.65f * std::clamp(chip.source == ModSource::lfo1 || chip.source == ModSource::lfo2
                                                       ? 0.5f + 0.5f * live
                                                       : live,
                                                   0.0f, 1.0f);
            const float d = ctx.px(3.6f);
            canvas.setColor(points ? colour::accent : colour::inkA(level));
            canvas.circle(chip.x - d - ctx.px(3.5f), (h - ctx.px(6.0f)) * 0.5f - d * 0.5f, d);
        }
        if (!isMatrix && chip.source == ctx.selectedSource) {
            // The source whose depth Alt-drag sets.
            canvas.setColor(colour::accent);
            canvas.rectangle(chip.x + chip.w * 0.5f - ctx.px(3.0f), h - ctx.px(3.0f), ctx.px(6.0f), ctx.px(1.6f));
        }
    }
    if (lineW_.value > 0.5f) {
        canvas.setColor(colour::ink);
        canvas.rectangle(lineX_.value, h - ctx.px(6.5f), lineW_.value, std::max(1.0f, ctx.px(1.5f)));
    }
}

void SourceStrip::mouseMove(const visage::MouseEvent& e) {
    const int at = hit(e.position.x);
    if (at == hover_)
        return;
    hover_ = at;
    context_.hoverSource = at >= 0 ? chips_[static_cast<std::size_t>(at)].source : ModSource::off;
    setCursorStyle(at >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
    redraw();
}

void SourceStrip::mouseExit(const visage::MouseEvent&) {
    hover_ = -1;
    if (!carrying_)
        context_.hoverSource = ModSource::off;
    setCursorStyle(visage::MouseCursor::Arrow);
    redraw();
}

void SourceStrip::mouseDown(const visage::MouseEvent& e) {
    if (e.shouldTriggerPopup())
        return;
    pressed_ = hit(e.position.x);
    downX_ = e.position.x;
    downY_ = e.position.y;
}

void SourceStrip::mouseDrag(const visage::MouseEvent& e) {
    if (pressed_ < 0)
        return;
    const Chip& chip = chips_[static_cast<std::size_t>(pressed_)];
    if (chip.source == ModSource::off)
        return;
    if (!carrying_) {
        if (std::hypot(e.position.x - downX_, e.position.y - downY_) < context_.px(5.0f))
            return;
        carrying_ = true;
        carryStart(context_, chip.source, positionInWindow() + visage::Point(chip.x + chip.w * 0.5f, height() * 0.5f));
    }
    carryMove(context_, positionInWindow() + e.position);
}

void SourceStrip::mouseUp(const visage::MouseEvent& e) {
    const int pressed = pressed_;
    pressed_ = -1;
    if (e.isCancelled()) { // the window lost focus mid-press: nothing was chosen
        endCarry();
        return;
    }
    if (pressed < 0)
        return;
    const ModSource source = chips_[static_cast<std::size_t>(pressed)].source;
    if (carrying_) {
        carrying_ = false;
        carryDrop(context_);
        if (hover_ < 0)
            context_.hoverSource = ModSource::off;
        return;
    }
    if (source != ModSource::off)
        context_.selectedSource = source;
    context_.setMotion(sourcePage(source));
}

void SourceStrip::endCarry() {
    if (!carrying_)
        return;
    carrying_ = false;
    carryCancel(context_);
    if (hover_ < 0)
        context_.hoverSource = ModSource::off;
}

// ---------------------------------------------------------------------------------------------
// The line from a source to the pointer while it is carried.

namespace {
class ModOverlay final : public Panel {
  public:
    explicit ModOverlay(Context& ctx) : Panel(ctx) { setIgnoresMouseEvents(true, false); }

    void tick() override {
        const bool carrying = context_.dragSource != ModSource::off;
        if (carrying || wasCarrying_)
            redraw();
        wasCarrying_ = carrying;
    }

    void draw(visage::Canvas& canvas) override {
        if (context_.dragSource == ModSource::off)
            return;
        const auto from = context_.dragFrom, at = context_.dragAt;
        const bool landing = context_.dropTarget >= 0;
        canvas.setColor(landing ? colour::accent : colour::inkA(0.55f));
        canvas.segment(from.x, from.y, at.x, at.y, px(1.3f), true);
        const float r = px(landing ? 5.0f : 3.5f);
        canvas.circle(at.x - r, at.y - r, 2.0f * r);
        const std::string tag = sourceTag(context_.dragSource);
        const float tw = textWidth(context_, tag, 11.0f, Weight::medium);
        canvas.setColor(colour::withAlpha(colour::bg, 0.86f));
        canvas.roundedRectangle(at.x + px(10.0f), at.y - px(22.0f), tw + px(14.0f), px(18.0f), px(4.0f));
        text(canvas, context_, tag, at.x + px(17.0f), at.y - px(22.0f), tw + px(4.0f), px(18.0f), 11.0f, 1.0f,
             Weight::medium);
    }

  private:
    bool wasCarrying_ = false;
};
} // namespace

std::unique_ptr<Panel> makeModOverlay(Context& context) { return std::make_unique<ModOverlay>(context); }

} // namespace vl::ui
