// SPDX-License-Identifier: AGPL-3.0-or-later
#include "stage_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace lg::ui {

namespace {
constexpr std::array<Role, 4> kStageRoles{Role::melody, Role::chords, Role::arp, Role::bass};

constexpr float kTopY = 14.0f;
constexpr float kTopH = 180.0f;
constexpr float kBotY = 206.0f;
constexpr float kBotH = 286.0f;

constexpr float kOrbX = 14.0f;
constexpr float kOrbW = 368.0f;
constexpr float kMixX = 394.0f;
constexpr float kMixW = 488.0f;
constexpr float kCmdX = 894.0f;
constexpr float kCmdW = 312.0f;

std::string moodName(Mode mode, float b) {
    if (mode == Mode::minor) {
        if (b < 0.24f)
            return "Phrygian";
        if (b < 0.58f)
            return "Aeolian";
        if (b < 0.84f)
            return "Dorian";
        return "Mixolydian";
    }
    if (b < 0.22f)
        return "Dorian";
    if (b < 0.44f)
        return "Mixolydian";
    if (b < 0.76f)
        return "Ionian";
    return "Lydian";
}

std::string energyVoicingName(float e) {
    if (e < 0.28f)
        return "Shell";
    if (e < 0.48f)
        return "Close";
    if (e < 0.74f)
        return "Drop 2";
    return "Open";
}

std::string shortStyle(const Song& s, Role r) {
    const auto names = styleNames(r);
    const int st = s.part(r).style;
    if (st < 0 || static_cast<std::size_t>(st) >= names.size())
        return {};
    return std::string(names[static_cast<std::size_t>(st)]);
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------
// Interactive GPU Mood x Energy XY Harmonic Orb

class StageView::OrbPad final : public visage::Frame {
  public:
    explicit OrbPad(Context& context) : context_(context) { setAcceptsKeystrokes(true); }

    void setPulse(float pulse) {
        if (std::abs(pulse - pulse_) > 0.015f) {
            pulse_ = pulse;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const Paint p{canvas, context_.scale};
        const float w = width() / p.s;
        const float h = height() / p.s;
        const auto& s = context_.song();
        const float bx = std::clamp(s.modalBrightness, 0.0f, 1.0f);
        const float ey = std::clamp(s.energy, 0.0f, 1.0f);

        // Deep obsidian instrument well
        p.rect(0xff080c12u, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 12.0f);
        // Subtle ambient corner washes: warm violet bottom-left (dark/whisper) -> luminous cyan top-right (bright/open)
        p.circle(colour::withAlpha(colour::bridgeAccent(), 0.10f), w * 0.16f, h * 0.84f, w * 0.36f);
        p.circle(colour::withAlpha(colour::role(Role::chords), 0.11f), w * 0.84f, h * 0.16f, w * 0.36f);

        // Concentric harmonic orbital rings + crosshairs (trimmed clear of cardinal labels)
        const float cx = w * 0.5f;
        const float cy = h * 0.5f;
        for (float r : {30.0f, 62.0f, 94.0f})
            p.ring(0xff192330u, cx, cy, r, 1.0f);
        p.line(0xff1b2634u, 46.0f, cy, w - 54.0f, cy, 1.0f);
        p.line(0xff1b2634u, cx, 24.0f, cx, h - 22.0f, 1.0f);

        // Cardinal labels
        p.text("OPEN · ANTHEM", 8.4f, Weight::semibold, colour::textFaint, 0.0f, 7.0f, w, 12.0f, visage::Font::kCenter);
        p.text("SHELL · WHISPER", 8.4f, Weight::semibold, colour::textFaint, 0.0f, h - 18.0f, w, 12.0f,
               visage::Font::kCenter);
        p.text("DARK", 8.4f, Weight::semibold, colour::textFaint, 10.0f, cy - 6.0f, 34.0f, 12.0f, visage::Font::kLeft);
        p.text("BRIGHT", 8.4f, Weight::semibold, colour::textFaint, w - 52.0f, cy - 6.0f, 42.0f, 12.0f,
               visage::Font::kRight);

        // Active glowing XY puck
        const float pad = 18.0f;
        const float px = pad + bx * (w - 2.0f * pad);
        const float py = pad + (1.0f - ey) * (h - 2.0f * pad);
        const unsigned orbCol = colour::mix(colour::bridgeAccent(), colour::role(Role::chords), bx);

        // Connecting energy tether from center
        p.line(colour::withAlpha(orbCol, 0.35f), cx, cy, px, py, 1.5f);
        // Multi-pass GPU SDF aura halo
        const float aura = 20.0f + pulse_ * 12.0f + (dragging_ ? 6.0f : 0.0f);
        p.circle(colour::withAlpha(orbCol, 0.14f + 0.08f * pulse_), px, py, aura);
        p.circle(colour::withAlpha(orbCol, 0.28f), px, py, 13.0f);
        p.circle(orbCol, px, py, 8.0f);
        p.circle(colour::white, px, py, 3.8f);
        p.ring(colour::withAlpha(colour::white, hovered_ || dragging_ ? 0.90f : 0.55f), px, py, 9.5f, 1.3f);

        p.border(dragging_ ? orbCol : (hovered_ ? colour::hoverEdge : colour::edge), 0.0f, 0.0f, w, h, 12.0f);
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        setCursorStyle(visage::MouseCursor::Crosshair);
        const auto pos = positionInWindow();
        const float inv = 1.0f / context_.scale;
        context_.showTooltip(
            this, "Drag X for Modal Brightness (Phrygian ↔ Lydian), Y for Energy/Voicing · Double-click reset",
            (pos.x + width() * 0.5f) * inv, pos.y * inv, (pos.y + height()) * inv);
        redraw();
    }

    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        if (!dragging_)
            setCursorStyle(visage::MouseCursor::Arrow);
        context_.clearTooltip(this);
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        context_.clearTooltip(this);
        if (e.repeatClickCount() >= 2) {
            context_.edit([](Document& d) { d.setMoodEnergy(0.5f, 0.55f, true); });
            redraw();
            return;
        }
        dragging_ = true;
        gestureStarted_ = false;
        updateFromPos(e.position);
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        updateFromPos(e.position);
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        dragging_ = false;
        setCursorStyle(localBounds().contains(e.position) ? visage::MouseCursor::Crosshair
                                                          : visage::MouseCursor::Arrow);
        context_.changed();
        redraw();
    }

  private:
    void updateFromPos(visage::Point pos) {
        const float w = std::max(1.0f, width() / context_.scale);
        const float h = std::max(1.0f, height() / context_.scale);
        const float pad = 18.0f;
        const float bx = std::clamp((pos.x / context_.scale - pad) / std::max(1.0f, w - 2.0f * pad), 0.0f, 1.0f);
        const float ey = 1.0f - std::clamp((pos.y / context_.scale - pad) / std::max(1.0f, h - 2.0f * pad), 0.0f, 1.0f);
        const bool first = !gestureStarted_;
        context_.model.editLive([bx, ey, first](Document& d) { d.setMoodEnergy(bx, ey, first); });
        gestureStarted_ = true;
        context_.changed();
    }

    Context& context_;
    bool hovered_ = false;
    bool dragging_ = false;
    bool gestureStarted_ = false;
    float pulse_ = 0.0f;
};

// ---------------------------------------------------------------------------------------------------------------

StageView::StageView(Context& context)
    : Panel(context), sectionPads_(context, *this), bridgePads_(context, *this), hocket_(context), contrary_(context),
      kickMode_(context), syncKick_(context), newIdea_(context), rollShapes_(context), unlockAll_(context),
      depth_(context), dropBreath_(context), recRiff_(context) {
    orb_ = std::make_unique<OrbPad>(context);
    addChild(orb_.get());

    for (visage::Frame* f :
         std::initializer_list<visage::Frame*>{&hocket_, &contrary_, &kickMode_, &syncKick_, &newIdea_, &rollShapes_,
                                               &unlockAll_, &depth_, &dropBreath_, &recRiff_})
        addChild(f);

    // 4-Part Performance Mixer controls
    for (std::size_t i = 0; i < 4; ++i) {
        const Role role = kStageRoles[i];
        const unsigned accent = colour::role(role);
        const std::string title(roleName(role));
        auto& st = strips_[i];
        st.prevStyle = std::make_unique<Control>(context);
        st.nextStyle = std::make_unique<Control>(context);
        st.mute = std::make_unique<Control>(context);
        st.solo = std::make_unique<Control>(context);
        st.lock = std::make_unique<Control>(context);
        st.mutate = std::make_unique<Control>(context);
        st.dragMidi = std::make_unique<Control>(context);
        for (auto* b : {st.prevStyle.get(), st.nextStyle.get(), st.mute.get(), st.solo.get(), st.lock.get(),
                        st.mutate.get(), st.dragMidi.get()})
            addChild(b);

        st.prevStyle->setup(Control::Look::arrow, "‹",
                            [this, role] { context_.edit([role](Document& d) { d.stepStyle(role, -1); }); });
        st.prevStyle->setTooltip("Previous " + title + " shape");
        st.nextStyle->setup(Control::Look::arrow, "›",
                            [this, role] { context_.edit([role](Document& d) { d.stepStyle(role, 1); }); });
        st.nextStyle->setTooltip("Next " + title + " shape");

        const auto padPainter = [accent](bool isLock) {
            return [accent, isLock](const Paint& p, const Control& c) {
                const float w = c.width() / p.s;
                const float h = c.height() / p.s;
                const bool on = c.on();
                const unsigned col = isLock ? colour::gold() : accent;
                p.rect(on ? colour::mix(colour::raised, col, isLock ? 0.30f : 0.72f)
                          : (c.hovered() ? colour::buttonPressed : colour::raised),
                       0.5f, 0.5f, w - 1.0f, h - 1.0f, 6.0f);
                p.border(on ? col : (c.hovered() ? colour::hoverEdge : colour::edge), 0.0f, 0.0f, w, h, 6.0f);
                if (isLock)
                    p.lockIcon(on ? colour::gold() : (c.hovered() ? colour::text : colour::textDim), w * 0.5f,
                               h * 0.5f + 0.5f, 11.5f, on);
                else
                    p.text(c.label(), 10.5f, Weight::semibold,
                           on ? colour::ink : (c.hovered() ? colour::text : colour::textDim), 0.0f, 0.0f, w, h,
                           visage::Font::kCenter);
            };
        };

        st.mute->setup(Control::Look::custom, "M",
                       [this, role] { context_.edit([role](Document& d) { d.toggleMute(role); }); });
        st.mute->setPainter(padPainter(false));
        st.mute->setTooltip("Mute " + title);
        st.solo->setup(Control::Look::custom, "S",
                       [this, role] { context_.edit([role](Document& d) { d.toggleSolo(role); }); });
        st.solo->setPainter(padPainter(false));
        st.solo->setTooltip("Solo " + title);
        st.lock->setup(Control::Look::custom, "Lock",
                       [this, role] { context_.edit([role](Document& d) { d.togglePartLock(role); }); });
        st.lock->setPainter(padPainter(true));
        st.lock->setTooltip("Lock " + title + " during New Idea");

        st.mutate->setup(Control::Look::custom, "Mutate", [this, role] {
            const Mutation m = context_.mutation;
            const ItemRef focus = context_.focus;
            context_.edit([role, m, focus](Document& d) { d.mutate(role, m, focus); });
        });
        st.mutate->setTooltip("Mutate " + title + " live");
        st.mutate->setPainter([accent](const Paint& p, const Control& c) {
            const float w = c.width() / p.s;
            const float h = c.height() / p.s;
            p.rect(c.pressed() ? colour::mix(colour::raised, accent, 0.34f)
                               : colour::mix(colour::raised, accent, c.hovered() ? 0.22f : 0.12f),
                   0.5f, 0.5f, w - 1.0f, h - 1.0f, 6.0f);
            p.border(colour::withAlpha(accent, c.hovered() ? 0.85f : 0.45f), 0.0f, 0.0f, w, h, 6.0f);
            p.diceIcon(colour::white, 14.0f, h * 0.5f, 10.5f);
            p.text("Mutate", 10.0f, Weight::semibold, colour::white, 22.0f, 0.0f, w - 25.0f, h, visage::Font::kCenter);
        });

        st.dragMidi->setup(Control::Look::custom, "Drag " + title + " MIDI", {});
        st.dragMidi->setTooltip("Drag onto a DAW track/clip for " + title + " MIDI · Click for Whole Song vs Section");
        st.dragMidi->onDragOut = [this, role] {
            const auto& t = context_.model.telemetry();
            const ItemRef target = t.playing ? t.performance.item : context_.focus;
            context_.model.dragMidi(DragScope::item, target, role);
        };
        st.dragMidi->onClick = [this, role, i](const visage::MouseEvent*) {
            visage::PopupMenu menu;
            menu.addOption(1, "Drag active item (" + std::string(roleName(role)) + " only)").enable(false);
            menu.addOption(2, "Export whole song (" + std::string(roleName(role)) + " only)");
            menu.onSelection() = [this, role](int id) {
                if (id == 2)
                    context_.model.dragMidi(DragScope::song, context_.focus, role);
            };
            menu.show(strips_[i].dragMidi.get());
        };
        st.dragMidi->setPainter([accent](const Paint& p, const Control& c) {
            const float w = c.width() / p.s;
            const float h = c.height() / p.s;
            p.rect(c.hovered() ? colour::mix(colour::raised, accent, 0.20f) : colour::raised, 0.5f, 0.5f, w - 1.0f,
                   h - 1.0f, 6.0f);
            p.border(c.hovered() ? accent : colour::edge, 0.0f, 0.0f, w, h, 6.0f);
            p.dragGripIcon(c.hovered() ? colour::white : accent, w * 0.5f, h * 0.5f, 10.5f);
        });
    }

    // Performance toggles beneath mixer
    hocket_.setup(Control::Look::toggle, "Hocket", [this] { context_.edit([](Document& d) { d.toggleHocketArp(); }); });
    hocket_.setAccent(colour::role(Role::arp));
    hocket_.setTextSize(10.0f);
    hocket_.setTooltip("Arp ↔ Melody call-and-response hocketing");

    contrary_.setup(Control::Look::toggle, "Contrary",
                    [this] { context_.edit([](Document& d) { d.toggleContraryMotion(); }); });
    contrary_.setAccent(colour::role(Role::melody));
    contrary_.setTextSize(10.0f);
    contrary_.setTooltip("Bass ↔ Melody contrary motion across chord changes");

    kickMode_.setup(Control::Look::toggle, "Kick: Off", [this] {
        const auto cur = context_.song().kickMode;
        const auto next = cur == KickMode::off    ? KickMode::duck
                          : cur == KickMode::duck ? KickMode::lock
                                                  : KickMode::off;
        context_.edit([next](Document& d) { d.setKickMode(next); });
    });
    kickMode_.setAccent(colour::role(Role::bass));
    kickMode_.setTextSize(10.0f);
    kickMode_.setTooltip("Cycle Bass Kick Pocket: Off → Duck around Kick → Lock to Kick");

    syncKick_.setup(Control::Look::button, "Sync SC", [this] {
        const auto mask = context_.model.detectedKickMask();
        context_.edit([mask](Document& d) {
            d.setKickMask(mask);
            if (d.song().kickMode == KickMode::off)
                d.setKickMode(KickMode::duck);
        });
    });
    syncKick_.setTextSize(9.8f);
    syncKick_.setTooltip("Latch live Sidechain audio kick pattern into Bass Kick Pocket");

    // Heroic Idea Machine Command Deck (bottom-right)
    newIdea_.setup(Control::Look::custom, "NEW IDEA", [this] {
        const ItemRef focus = context_.focus;
        const Mutation m = context_.mutation;
        context_.edit([focus, m](Document& d) { d.globalMutate(focus, m, false); });
    });
    newIdea_.setTooltip("One-click Global Mutate — generate a fresh in-key idea around locked parts & chords");
    newIdea_.setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const unsigned c1 = colour::role(Role::chords);
        const unsigned c2 = colour::bridgeAccent();
        p.hgrad(colour::mix(colour::raised, c1, c.pressed() ? 0.42f : (c.hovered() ? 0.30f : 0.22f)),
                colour::mix(colour::raised, c2, c.pressed() ? 0.42f : (c.hovered() ? 0.30f : 0.22f)), 0.5f, 0.5f,
                w - 1.0f, h - 1.0f, 12.0f);
        p.border(colour::withAlpha(c1, c.hovered() ? 0.95f : 0.65f), 0.0f, 0.0f, w, h, 12.0f, 1.5f);
        p.circle(colour::withAlpha(c1, 0.24f), 34.0f, h * 0.5f, 18.0f);
        p.diceIcon(colour::white, 34.0f, h * 0.5f, 16.0f);
        p.textAt("NEW IDEA", 16.0f, Weight::semibold, colour::white, 62.0f, h * 0.5f - 2.0f);
        p.textAt("Mutate unlocked layers in key", 10.5f, Weight::medium, colour::textDim, 62.0f, h * 0.5f + 15.0f);
    });

    rollShapes_.setup(Control::Look::button, "Roll Shapes", [this] {
        const ItemRef focus = context_.focus;
        context_.edit([focus](Document& d) { d.globalMutate(focus, Mutation::rewrite, true); });
    });
    rollShapes_.setAccent(colour::bridgeAccent());
    rollShapes_.setTooltip("Global Mutate + roll fresh rhythm shapes on every unlocked part");

    unlockAll_.setup(Control::Look::button, "Unlock All",
                     [this] { context_.edit([](Document& d) { d.unlockAll(); }); });
    unlockAll_.setTooltip("Unlock all chords and parts");

    dropBreath_.setup(Control::Look::toggle, "Drop Breath", [this] {
        const auto& s = context_.song();
        if (s.bridges.empty())
            return;
        const int b = context_.focus.isBridge() ? context_.focus.index : 0;
        const bool next = !effectiveDropBreath(s, b);
        context_.edit([b, next](Document& d) { d.setBridgeDropBreath(b, next); });
    });
    dropBreath_.setAccent(colour::gold());
    dropBreath_.setTooltip("Pre-Drop Breath on active bridge — cuts Bass & Chords right before beat 1");

    recRiff_.setup(Control::Look::toggle, "Rec Riff → Harmonize", [this] {
        const int sec = context_.focus.isBridge() ? 0 : context_.focus.index;
        context_.model.toggleRiffCapture(sec);
        context_.changed();
    });
    recRiff_.setAccent(colour::hot);
    recRiff_.setTooltip("Record live MIDI melody riff, then click again to Lock Melody & Reharmonize all parts");
}

StageView::~StageView() = default;

void StageView::sync() {
    const auto& song = context_.song();
    const std::size_t nSec = song.sections.size();
    const std::size_t nBr = song.bridges.size();
    sectionPads_.resize(nSec);
    bridgePads_.resize(nBr);

    for (std::size_t i = 0; i < nSec; ++i) {
        const int idx = static_cast<int>(i);
        auto& pad = sectionPads_[i];
        pad.setup(Control::Look::custom, song.sections[i].name, {});
        pad.setTooltip("Click to launch " + song.sections[i].name +
                       " · Shift+click direct · Drag onto a DAW track for section MIDI");
        pad.onClick = [this, idx](const visage::MouseEvent* e) {
            context_.model.launch(idx, e != nullptr && e->isShiftDown());
        };
        pad.onDragOut = [this, idx] { context_.model.dragMidi(DragScope::item, ItemRef::section(idx), std::nullopt); };
        pad.onRightClick = [this, idx] { context_.focusOn(ItemRef::section(idx)); };
        pad.setPainter([this, idx](const Paint& p, const Control& c) { paintSectionPad(p, c, idx); });
    }

    for (std::size_t i = 0; i < nBr; ++i) {
        const int idx = static_cast<int>(i);
        const std::string name = itemName(song, ItemRef::bridge(idx));
        auto& pad = bridgePads_[i];
        pad.setup(Control::Look::custom, name, {});
        pad.setTooltip("Tap to fire " + name + " · Press & HOLD for Escalating Build (Pass 1 → 2× → 3×!)");
        pad.onPress = [this, idx] {
            pressedBridge_ = idx;
            held_ = false;
            pressTime_ = std::chrono::steady_clock::now();
        };
        pad.onRelease = [this, idx] {
            wasHeld_ = held_;
            if (held_)
                context_.model.hold(idx, false);
            held_ = false;
            pressedBridge_ = -1;
        };
        pad.onClick = [this, idx](const visage::MouseEvent* e) {
            if (e != nullptr && wasHeld_)
                return;
            context_.model.fire(idx);
        };
        pad.onRightClick = [this, idx] { context_.focusOn(ItemRef::bridge(idx)); };
        pad.setPainter([this, idx](const Paint& p, const Control& c) { paintBridgePad(p, c, idx); });
    }

    for (std::size_t i = 0; i < 4; ++i) {
        const auto& ps = song.part(kStageRoles[i]);
        strips_[i].mute->setOn(ps.mute);
        strips_[i].solo->setOn(ps.solo);
        strips_[i].lock->setOn(ps.locked);
    }

    hocket_.setOn(song.hocketArp);
    contrary_.setOn(song.contraryMotion);
    kickMode_.setOn(song.kickMode != KickMode::off);
    kickMode_.setLabel(song.kickMode == KickMode::off    ? "Kick: Off"
                       : song.kickMode == KickMode::duck ? "Kick: Duck"
                                                         : "Kick: Lock");
    const bool scOn = context_.model.sidechainActive();
    sidechainShown_ = scOn;
    syncKick_.setAccent(scOn ? colour::role(Role::bass) : 0u);

    depth_.set(
        {"Nudge", "Twist", "Rewrite"}, static_cast<int>(context_.mutation),
        [this](int i) {
            context_.mutation = static_cast<Mutation>(i);
            context_.changed();
        },
        "Mutation depth", 0.0f, 10.5f, 14.0f);

    const bool hasBr = !song.bridges.empty();
    dropBreath_.setEnabled(hasBr);
    if (hasBr) {
        const int bIdx = context_.focus.isBridge() ? context_.focus.index : 0;
        dropBreath_.setOn(effectiveDropBreath(song, bIdx));
    }

    const bool rec = context_.model.riffRecording();
    riffRecShown_ = rec;
    recRiff_.setOn(rec);
    recRiff_.setLabel(rec ? "Stop & Harmonize!" : "Rec Riff → Harmonize");

    orb_->redraw();
}

void StageView::layoutChildren() {
    const auto& c = context_;
    const auto& song = c.song();
    const int nSec = static_cast<int>(song.sections.size());
    const int nBr = static_cast<int>(song.bridges.size());
    if (static_cast<int>(sectionPads_.size()) != nSec || static_cast<int>(bridgePads_.size()) != nBr)
        return;

    // Top Deck: interleaved Section Launch Pads & Chromatic Bridge Portals
    const float deckW = designWidth() - 28.0f;
    const float gap = 10.0f;
    const float totalGaps = static_cast<float>(std::max(0, nSec + nBr - 1)) * gap;
    const float brRatio = 0.78f;
    const float unitW =
        (deckW - totalGaps) / std::max(1.0f, static_cast<float>(nSec) + static_cast<float>(nBr) * brRatio);
    const float secW = std::floor(unitW);
    const float brW = std::floor(unitW * brRatio);

    float x = 14.0f;
    for (int i = 0; i < nSec; ++i) {
        place(sectionPads_[static_cast<std::size_t>(i)], c, x, kTopY + 24.0f, secW, 144.0f);
        x += secW + gap;
        if (i < nBr) {
            place(bridgePads_[static_cast<std::size_t>(i)], c, x, kTopY + 34.0f, brW, 124.0f);
            x += brW + gap;
        }
    }

    // Bottom-left: Mood x Energy XY Harmonic Orb
    place(*orb_, c, kOrbX + 12.0f, kBotY + 34.0f, kOrbW - 24.0f, 214.0f);

    // Bottom-center: 4-Part Performance Mixer
    const float stripGap = 8.0f;
    const float stripW = (kMixW - 24.0f - 3.0f * stripGap) / 4.0f;
    for (int i = 0; i < 4; ++i) {
        const float sx = kMixX + 12.0f + static_cast<float>(i) * (stripW + stripGap);
        auto& st = strips_[static_cast<std::size_t>(i)];
        place(*st.prevStyle, c, sx + 4.0f, kBotY + 120.0f, 18.0f, 20.0f);
        place(*st.nextStyle, c, sx + stripW - 22.0f, kBotY + 120.0f, 18.0f, 20.0f);
        const float bw = (stripW - 16.0f) / 3.0f;
        place(*st.mute, c, sx + 4.0f, kBotY + 148.0f, bw, 28.0f);
        place(*st.solo, c, sx + 8.0f + bw, kBotY + 148.0f, bw, 28.0f);
        place(*st.lock, c, sx + 12.0f + 2.0f * bw, kBotY + 148.0f, bw, 28.0f);
        const float dragW = 26.0f;
        place(*st.mutate, c, sx + 4.0f, kBotY + 182.0f, stripW - 12.0f - dragW, 32.0f);
        place(*st.dragMidi, c, sx + stripW - 4.0f - dragW, kBotY + 182.0f, dragW, 32.0f);
    }
    const float footY = kBotY + 244.0f;
    place(hocket_, c, kMixX + 12.0f, footY, 96.0f, 26.0f);
    place(contrary_, c, kMixX + 116.0f, footY, 102.0f, 26.0f);
    place(kickMode_, c, kMixX + 226.0f, footY, 114.0f, 26.0f);
    place(syncKick_, c, kMixX + 348.0f, footY, 128.0f, 26.0f);

    // Bottom-right: Idea Machine Command Deck
    const float cx = kCmdX + 14.0f;
    const float cw = kCmdW - 28.0f;
    place(newIdea_, c, cx, kBotY + 34.0f, cw, 78.0f);
    place(rollShapes_, c, cx, kBotY + 122.0f, (cw - 8.0f) * 0.54f, 30.0f);
    place(unlockAll_, c, cx + (cw - 8.0f) * 0.54f + 8.0f, kBotY + 122.0f, (cw - 8.0f) * 0.46f, 30.0f);
    place(depth_, c, cx, kBotY + 162.0f, cw, 28.0f);
    place(dropBreath_, c, cx, kBotY + 202.0f, cw, 30.0f);
    place(recRiff_, c, cx, kBotY + 240.0f, cw, 32.0f);
}

void StageView::live() {
    if (!isVisible())
        return;

    // Handle press-and-hold Escalating Hold on bridge pads
    if (pressedBridge_ >= 0 && !held_ &&
        std::chrono::steady_clock::now() - pressTime_ >= std::chrono::milliseconds(230)) {
        held_ = true;
        context_.model.hold(pressedBridge_, true);
    }

    const auto& t = context_.model.telemetry();
    animPhase_ = std::fmod(animPhase_ + (t.playing ? 0.018f : 0.006f), 1.0f);

    // Smooth per-part activity meters & Orb peak pulse
    bool meterDirty = false;
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& mask = t.sounding[static_cast<std::size_t>(kStageRoles[i])];
        const float target = (mask[0] | mask[1]) != 0 ? 1.0f : 0.0f;
        const float next = target > roleHeat_[i] ? target : roleHeat_[i] * 0.84f;
        if (std::abs(next - roleHeat_[i]) > 0.008f) {
            roleHeat_[i] = next < 0.01f ? 0.0f : next;
            meterDirty = true;
        }
    }
    const float nextPulse = t.peak > orbPulse_ ? t.peak : orbPulse_ * 0.86f;
    orbPulse_ = nextPulse < 0.005f ? 0.0f : nextPulse;
    orb_->setPulse(orbPulse_);

    const bool rec = context_.model.riffRecording();
    if (rec != riffRecShown_) {
        riffRecShown_ = rec;
        recRiff_.setOn(rec);
        recRiff_.setLabel(rec ? "Stop & Harmonize!" : "Rec Riff → Harmonize");
        recRiff_.redraw();
    }
    const bool scOn = context_.model.sidechainActive();
    if (scOn != sidechainShown_) {
        sidechainShown_ = scOn;
        syncKick_.setAccent(scOn ? colour::role(Role::bass) : 0u);
        syncKick_.redraw();
    }

    for (std::size_t i = 0; i < bridgePads_.size(); ++i)
        bridgePads_[i].redraw();
    if (t.playing || meterDirty) {
        for (std::size_t i = 0; i < sectionPads_.size(); ++i)
            sectionPads_[i].redraw();
        redraw();
    }
}

void StageView::paintSectionPad(const Paint& p, const Control& c, int section) const {
    const auto& song = context_.song();
    if (section < 0 || section >= static_cast<int>(song.sections.size()))
        return;
    const auto& sec = song.sections[static_cast<std::size_t>(section)];
    const auto& t = context_.model.telemetry();
    const ItemRef me = ItemRef::section(section);
    const bool playing = t.playing && t.performance.item == me;
    const bool queued = t.playing && ((t.performance.planActive && t.performance.planTarget == section) ||
                                      (t.performance.item.isBridge() && t.performance.target == section));

    const float w = c.width() / p.s;
    const float h = c.height() / p.s;
    const float hue = keyHue(sec.key);
    const unsigned col = colour::oklch(0.76f, 0.15f, hue);

    p.vgrad(colour::mix(colour::raised, col, playing ? 0.24f : (c.hovered() ? 0.14f : 0.08f)), 0xff0d1219u, 0.5f, 0.5f,
            w - 1.0f, h - 1.0f, 12.0f);
    if (playing) {
        p.border(colour::withAlpha(col, 0.35f), -1.0f, -1.0f, w + 2.0f, h + 2.0f, 13.0f, 3.0f);
        p.border(col, 0.0f, 0.0f, w, h, 12.0f, 1.8f);
    } else if (queued) {
        p.border(colour::gold(), 0.0f, 0.0f, w, h, 12.0f, 1.6f);
    } else {
        p.border(c.hovered() ? colour::hoverEdge : colour::edge, 0.0f, 0.0f, w, h, 12.0f);
    }

    // Letter pill + Name
    p.rect(colour::withAlpha(col, 0.26f), 14.0f, 14.0f, 26.0f, 26.0f, 7.0f);
    p.text(sectionLetter(section), 13.5f, Weight::semibold, colour::white, 14.0f, 14.0f, 26.0f, 26.0f,
           visage::Font::kCenter);
    p.text(ellipsize(sec.name, 16.0f, Weight::semibold, w - 58.0f), 16.0f, Weight::semibold, colour::white, 48.0f,
           14.0f, w - 58.0f, 24.0f);

    // Key & Bars + Song DNA
    std::string meta = keyName(sec.key) + " · " + std::to_string(sec.bars) + " bars";
    if (sec.deriveFromA)
        meta += " · DNA";
    p.text(ellipsize(meta, 11.0f, Weight::medium, w - 28.0f), 11.0f, Weight::medium, colour::textDim, 14.0f, 46.0f,
           w - 28.0f, 16.0f);

    // Status chip
    if (playing) {
        p.rect(colour::withAlpha(col, 0.25f), w - 68.0f, 14.0f, 54.0f, 18.0f, 5.0f);
        p.spaced("LIVE", 8.5f, Weight::semibold, colour::white, w - 54.0f, 26.0f, 0.12f);
    } else if (queued) {
        const std::string qTxt = t.barsToLand >= 0 ? "IN " + std::to_string(t.barsToLand) : "NEXT";
        p.rect(colour::withAlpha(colour::gold(), 0.22f), w - 68.0f, 14.0f, 54.0f, 18.0f, 5.0f);
        p.text(qTxt, 9.0f, Weight::semibold, colour::gold(), w - 68.0f, 14.0f, 54.0f, 18.0f, visage::Font::kCenter);
    }

    // Mini harmonic tension skyline
    const auto& pat = context_.doc().pattern(me);
    const float skyX = 14.0f;
    const float skyW = w - 28.0f;
    const float skyBase = h - 22.0f;
    const float total = static_cast<float>(std::max(1, pat.totalSteps()));
    float curX = skyX;
    for (const auto& sp : pat.spans) {
        const float bw = std::max(4.0f, sp.dur / total * skyW - 3.0f);
        const float bh = 10.0f + std::clamp(sp.tension, 0.0f, 1.0f) * 32.0f;
        p.rect(colour::withAlpha(col, playing ? 0.52f : 0.30f), curX, skyBase - bh, bw, bh, 4.0f);
        if (bw > 28.0f)
            p.text(ellipsize(chordName(sp.chord), 9.0f, Weight::semibold, bw - 4.0f), 9.0f, Weight::semibold,
                   colour::white, curX + 2.0f, skyBase - bh + 2.0f, bw - 4.0f, 13.0f, visage::Font::kCenter);
        curX += bw + 3.0f;
    }

    // Live progress rail
    if (playing) {
        const float frac =
            std::clamp(t.stepInItem / static_cast<float>(std::max(1, t.playingBars) * kStepsPerBar), 0.0f, 1.0f);
        p.rect(colour::withAlpha(col, 0.22f), 14.0f, h - 10.0f, w - 28.0f, 4.0f, 2.0f);
        p.rect(col, 14.0f, h - 10.0f, (w - 28.0f) * frac, 4.0f, 2.0f);
    } else {
        p.text("Click to launch · Shift-click direct", 9.0f, Weight::medium, colour::textFaint, 14.0f, h - 16.0f,
               w - 28.0f, 12.0f);
    }
}

void StageView::paintBridgePad(const Paint& p, const Control& c, int bridge) const {
    const auto& song = context_.song();
    if (bridge < 0 || bridge >= static_cast<int>(song.bridges.size()))
        return;
    const auto& b = song.bridges[static_cast<std::size_t>(bridge)];
    const Key from = song.sections[static_cast<std::size_t>(b.from)].key;
    const Key to = song.sections[static_cast<std::size_t>(b.to)].key;
    const auto& t = context_.model.telemetry();
    const ItemRef me = ItemRef::bridge(bridge);
    const bool playing = t.playing && t.performance.item == me;
    const bool holding = playing && t.performance.hold;
    const bool queued = t.playing && t.performance.planActive && t.performance.planBridge == bridge;

    const float w = c.width() / p.s;
    const float h = c.height() / p.s;
    const unsigned colA = colour::keyColour(from, 0.74f, 0.15f);
    const unsigned colB = colour::keyColour(to, 0.78f, 0.14f);

    p.hgrad(colour::mix(0xff0b0f16u, colA, playing ? 0.30f : (c.hovered() ? 0.18f : 0.12f)),
            colour::mix(0xff0b0f16u, colB, playing ? 0.30f : (c.hovered() ? 0.18f : 0.12f)), 0.5f, 0.5f, w - 1.0f,
            h - 1.0f, 14.0f);
    if (holding)
        p.border(colour::gold(), 0.0f, 0.0f, w, h, 14.0f, 2.2f);
    else if (playing || queued)
        p.border(colour::bridgeAccent(), 0.0f, 0.0f, w, h, 14.0f, 1.8f);
    else
        p.border(c.hovered() ? colour::hoverEdge : colour::edge, 0.0f, 0.0f, w, h, 14.0f);

    // Route title & hold pass badge
    const std::string title = itemName(song, me);
    p.text(ellipsize(title, 12.0f, Weight::semibold, w - 20.0f), 12.0f, Weight::semibold, colour::white, 10.0f, 10.0f,
           w - 20.0f, 16.0f, visage::Font::kCenter);

    // Animated GPU Chromatic Portal: Key A ring <-> 4 curved voice-leading filaments + luminous energy beads <-> Key B
    // ring
    const float cy = h * 0.54f;
    const float r = std::min(20.0f, w * 0.12f);
    const float ax = std::max(r + 12.0f, w * 0.18f);
    const float bx = std::min(w - r - 12.0f, w * 0.82f);

    static constexpr std::array<Role, 4> kFilRoles{Role::arp, Role::melody, Role::chords, Role::bass};
    for (int v = 0; v < 4; ++v) {
        const float yOff = (static_cast<float>(v) - 1.5f) * 9.0f;
        const float wave = std::sin((animPhase_ * 6.28318f) + static_cast<float>(v) * 1.1f) * (playing ? 6.0f : 3.0f);
        visage::Path fil;
        fil.moveTo(ax + r, cy + yOff);
        fil.bezierTo(ax + (bx - ax) * 0.35f, cy + yOff + wave, ax + (bx - ax) * 0.65f, cy + yOff - wave, bx - r,
                     cy + yOff);
        const unsigned fCol = holding ? colour::gold() : colour::role(kFilRoles[static_cast<std::size_t>(v)]);
        p.stroke(fil, colour::withAlpha(fCol, playing ? 0.85f : 0.45f), playing ? 1.8f : 1.15f);

        // Glowing travelling bead along cubic Bezier
        const float u = std::fmod(animPhase_ + static_cast<float>(v) * 0.23f, 1.0f);
        const float inv = 1.0f - u;
        const float x0 = ax + r, x1 = ax + (bx - ax) * 0.35f, x2 = ax + (bx - ax) * 0.65f, x3 = bx - r;
        const float y0 = cy + yOff, y1 = cy + yOff + wave, y2 = cy + yOff - wave, y3 = cy + yOff;
        const float beadX = inv * inv * inv * x0 + 3 * inv * inv * u * x1 + 3 * inv * u * u * x2 + u * u * u * x3;
        const float beadY = inv * inv * inv * y0 + 3 * inv * inv * u * y1 + 3 * inv * u * u * y2 + u * u * u * y3;
        p.circle(colour::withAlpha(fCol, 0.35f), beadX, beadY, 4.2f);
        p.circle(colour::white, beadX, beadY, 2.0f);
    }

    p.circle(0xff0b0f16u, ax, cy, r);
    p.ring(colA, ax, cy, r, 1.8f);
    p.text(keyShort(from), 10.0f, Weight::semibold, colour::white, ax - r, cy - 8.0f, 2.0f * r, 16.0f,
           visage::Font::kCenter);

    p.circle(0xff0b0f16u, bx, cy, r);
    p.ring(colB, bx, cy, r, 1.8f);
    p.text(keyShort(to), 10.0f, Weight::semibold, colour::white, bx - r, cy - 8.0f, 2.0f * r, 16.0f,
           visage::Font::kCenter);

    // Bottom cue: Hold pass escalation OR Tap/Hold prompt
    std::string foot = "Tap: Fire · Hold: Build";
    unsigned footCol = colour::textFaint;
    if (holding) {
        foot = "HOLDING · PASS " + std::to_string(t.performance.holdPass + 1) + "×";
        footCol = colour::gold();
    } else if (playing) {
        foot = "IN FLIGHT · " + std::to_string(b.bars) + (b.bars == 1 ? " bar" : " bars");
        footCol = colour::bridgeAccent();
    } else if (effectiveDropBreath(song, bridge)) {
        foot = "Tap: Fire · Hold: Build · Breath";
    }
    p.text(ellipsize(foot, 9.2f, Weight::semibold, w - 16.0f), 9.2f, Weight::semibold, footCol, 8.0f, h - 19.0f,
           w - 16.0f, 14.0f, visage::Font::kCenter);
}

void StageView::draw(visage::Canvas& canvas) {
    const Paint p{canvas, context_.scale};
    chrome(p);
    const auto& song = context_.song();

    // Top deck frame + header
    p.rect(0xff0d1219u, 10.0f, kTopY, designWidth() - 20.0f, kTopH, 12.0f);
    p.border(colour::edge, 10.0f, kTopY, designWidth() - 20.0f, kTopH, 12.0f);
    p.spaced("LIVE ARRANGEMENT STAGE · LAUNCH SECTIONS & HOLD CHROMATIC BRIDGES", 9.0f, Weight::semibold,
             colour::textFaint, 20.0f, kTopY + 15.0f, 0.10f);

    // Bottom-left card: Mood x Energy XY Harmonic Orb
    p.rect(0xff0d1219u, kOrbX, kBotY, kOrbW, kBotH, 12.0f);
    p.border(colour::edge, kOrbX, kBotY, kOrbW, kBotH, 12.0f);
    p.spaced("MOOD × ENERGY ORB", 9.2f, Weight::semibold, colour::textFaint, kOrbX + 14.0f, kBotY + 21.0f, 0.10f);
    const Key activeKey =
        song
            .sections[static_cast<std::size_t>(
                context_.focus.isBridge() ? 0
                                          : std::min(context_.focus.index, static_cast<int>(song.sections.size()) - 1))]
            .key;
    const std::string mLabel = moodName(activeKey.mode, song.modalBrightness);
    const std::string eLabel = energyVoicingName(song.energy);
    const int ePct = static_cast<int>(std::lround(song.energy * 100.0f));
    p.text(mLabel + " · " + eLabel + " · " + std::to_string(ePct) + "%", 11.0f, Weight::semibold, colour::text,
           kOrbX + 14.0f, kBotY + 256.0f, kOrbW - 28.0f, 20.0f, visage::Font::kCenter);

    // Bottom-center card: 4-Part Live Performance Mixer
    p.rect(0xff0d1219u, kMixX, kBotY, kMixW, kBotH, 12.0f);
    p.border(colour::edge, kMixX, kBotY, kMixW, kBotH, 12.0f);
    p.spaced("4-PART LIVE MIXER", 9.2f, Weight::semibold, colour::textFaint, kMixX + 14.0f, kBotY + 21.0f, 0.10f);
    if (sidechainShown_) {
        p.circle(colour::role(Role::bass), kMixX + kMixW - 96.0f, kBotY + 18.0f, 3.5f);
        p.textAt("Sidechain live", 9.5f, Weight::semibold, colour::role(Role::bass), kMixX + kMixW - 88.0f,
                 kBotY + 21.0f);
    }

    const float stripGap = 8.0f;
    const float stripW = (kMixW - 24.0f - 3.0f * stripGap) / 4.0f;
    for (int i = 0; i < 4; ++i) {
        const Role role = kStageRoles[static_cast<std::size_t>(i)];
        const unsigned col = colour::role(role);
        const bool aud = roleAudible(song, role);
        const float sx = kMixX + 12.0f + static_cast<float>(i) * (stripW + stripGap);
        const float sy = kBotY + 34.0f;
        const float sh = 198.0f;
        p.rect(colour::panel, sx, sy, stripW, sh, 9.0f);
        p.border(song.part(role).locked ? colour::withAlpha(colour::gold(), 0.7f) : colour::edge, sx, sy, stripW, sh,
                 9.0f);
        p.rect(colour::withAlpha(col, aud ? 0.95f : 0.30f), sx + 10.0f, sy + 1.0f, stripW - 20.0f, 2.5f, 1.0f);

        // Role name + CH
        p.text(roleName(role), 12.0f, Weight::semibold, aud ? colour::white : colour::textDim, sx + 8.0f, sy + 10.0f,
               stripW - 40.0f, 16.0f);
        p.text("CH" + std::to_string(song.channelFor(role)), 9.0f, Weight::semibold, colour::textFaint, sx + 8.0f,
               sy + 11.0f, stripW - 16.0f, 14.0f, visage::Font::kRight);

        // Animated GPU vertical activity level bar
        const float meterX = sx + 14.0f;
        const float meterY = sy + 34.0f;
        const float meterW = stripW - 28.0f;
        const float meterH = 44.0f;
        p.rect(0xff080c12u, meterX, meterY, meterW, meterH, 6.0f);
        const float heat = aud ? roleHeat_[static_cast<std::size_t>(i)] : 0.0f;
        const int segs = 12;
        const float segW = (meterW - 12.0f) / static_cast<float>(segs);
        for (int s = 0; s < segs; ++s) {
            const float thresh = static_cast<float>(s + 1) / static_cast<float>(segs);
            const bool lit = heat >= thresh * 0.85f && heat > 0.05f;
            const float bh =
                10.0f + std::sin(static_cast<float>(s) * 0.65f + animPhase_ * 6.28f) * 6.0f + (lit ? 12.0f : 0.0f);
            p.rect(lit ? col : colour::withAlpha(col, 0.16f), meterX + 6.0f + static_cast<float>(s) * segW,
                   meterY + meterH - 6.0f - bh, std::max(2.0f, segW - 2.0f), bh, 1.5f);
        }

        // Current shape name between < > arrows
        p.text(ellipsize(shortStyle(song, role), 10.0f, Weight::semibold, stripW - 44.0f), 10.0f, Weight::semibold,
               aud ? colour::text : colour::textFaint, sx + 22.0f, kBotY + 120.0f, stripW - 44.0f, 20.0f,
               visage::Font::kCenter);
    }

    // Bottom-right card: Idea Machine Command Deck
    p.rect(0xff0d1219u, kCmdX, kBotY, kCmdW, kBotH, 12.0f);
    p.border(colour::edge, kCmdX, kBotY, kCmdW, kBotH, 12.0f);
    p.spaced("IDEA MACHINE", 9.2f, Weight::semibold, colour::textFaint, kCmdX + 14.0f, kBotY + 21.0f, 0.10f);
}

} // namespace lg::ui
