// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/ui/link_editor.h"

#include "lg/compiled.h"
#include "lg/perform.h"

#include "link_look.h"

#include <embedded/lg_brand.h>
#include <visage/ui.h>
#include <visage_widgets/button.h>
#include <hba/ui/editor_window.h>
#include <hba/ui/top_bar.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lg::ui {

using namespace look;

namespace {

constexpr std::array<Role, 4> kSatRoles{Role::chords, Role::bass, Role::melody, Role::arp};
constexpr std::array<const char*, 4> kGroupLetters{"A", "B", "C", "D"};
constexpr std::array<const char*, 3> kRegLabels{"Low", "Mid", "High"};

struct LinkHostContext {
    struct ModelBridge {
        LinkModel& m;
        void refreshVisuals() { m.refreshVisuals(); }
        void undo() {}
        void redo() {}
    } model;
    float scale = 1.0f;
    std::vector<hba::ui::Live*> live;

    explicit LinkHostContext(LinkModel& m) : model{m} {}
    float px(float v) const { return std::round(v * scale); }
};

// Lightweight interactive button for LinkEditor (self-contained so LinkEditor needs no main Model/Context).
class SatBtn final : public visage::Frame {
  public:
    SatBtn(LinkHostContext& host) : host_(host) { setAcceptsKeystrokes(true); }

    std::function<void()> onClick;
    std::function<void()> onDragOut;
    std::function<void(const Paint&, const SatBtn&)> painter;

    void setOn(bool v) {
        if (on_ != v) {
            on_ = v;
            redraw();
        }
    }
    bool on() const { return on_; }
    bool hovered() const { return hovered_; }
    bool pressed() const { return pressed_; }

    void setTooltip(std::string tip) { tip_ = std::move(tip); }
    const std::string& tooltip() const { return tip_; }

    void draw(visage::Canvas& canvas) override {
        if (!painter)
            return;
        const Paint p{canvas, host_.scale};
        painter(p, *this);
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        setCursorStyle(onDragOut ? visage::MouseCursor::Dragging : visage::MouseCursor::Pointing);
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        if (!pressed_)
            setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        pressed_ = true;
        draggedOut_ = false;
        downPos_ = e.position;
        redraw();
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (!pressed_ || draggedOut_ || !onDragOut)
            return;
        const float dx = e.position.x - downPos_.x;
        const float dy = e.position.y - downPos_.y;
        if (dx * dx + dy * dy >= 25.0f) {
            draggedOut_ = true;
            pressed_ = false;
            redraw();
            onDragOut();
        }
    }
    void mouseUp(const visage::MouseEvent& e) override {
        const bool fire = pressed_ && !draggedOut_ && localBounds().contains(e.position);
        pressed_ = false;
        draggedOut_ = false;
        setCursorStyle(localBounds().contains(e.position)
                           ? (onDragOut ? visage::MouseCursor::Dragging : visage::MouseCursor::Pointing)
                           : visage::MouseCursor::Arrow);
        redraw();
        if (fire && onClick)
            onClick();
    }

  private:
    LinkHostContext& host_;
    bool on_ = false;
    bool hovered_ = false;
    bool pressed_ = false;
    bool draggedOut_ = false;
    visage::Point downPos_{};
    std::string tip_;
};

// Live single-part piano roll strip with chord labels, GPU playhead wake, and direct MIDI drag-out.
class MiniRoll final : public visage::Frame {
  public:
    MiniRoll(LinkHostContext& host, LinkModel& model) : host_(host), model_(model) {}

    std::function<void()> onDragOut;

    void draw(visage::Canvas& canvas) override {
        const Paint p{canvas, host_.scale};
        const float w = width() / p.s;
        const float h = height() / p.s;
        const Role role = static_cast<Role>(std::clamp(model_.role(), 0, kRoleCount - 1));
        const unsigned accent = colour::role(role);
        const auto& t = model_.telemetry();
        auto& doc = model_.document();
        const auto& song = doc.song();
        ItemRef active = t.playing ? t.performance.item : ItemRef::section(0);
        if (active.isBridge() && (active.index < 0 || active.index >= static_cast<int>(song.bridges.size())))
            active = ItemRef::section(0);
        if (!active.isBridge() && (active.index < 0 || active.index >= static_cast<int>(song.sections.size())))
            active = ItemRef::section(0);

        p.rect(0xff080c12u, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f);
        p.border(hovered_ ? colour::withAlpha(accent, 0.65f) : colour::edge, 0.0f, 0.0f, w, h, 8.0f);

        if (song.sections.empty())
            return;
        // The pattern the follower plays (a bridge launched late plays squeezed), and its notes as they are sent: the
        // leader's macros and the song's play values applied (lg::playNote), as the engine sends them.
        int fit = 0;
        if (t.playing && active.isBridge() && t.performance.item == active) {
            const int bars = itemBars(song, active);
            if (t.performance.fit > 0 && t.performance.fit < bars)
                fit = std::clamp(t.performance.fit, 1, std::min(bars, kMaxBridgeSqueezeBars));
        }
        const auto& pat = doc.pattern(active, fit);
        compilePattern(pat, *compiled_);
        PlayContext pc;
        pc.bpm = t.playing ? t.bpm : song.bpm;
        pc.macros = t.performance.macros;
        pc.bridge = active.isBridge();
        pc.passBeats = static_cast<double>(pat.bars) * 4.0;
        if (t.playing && t.performance.item == active) {
            pc.passStart = t.passStart;
            pc.passBeats = t.passBeats;
            pc.holdPass = t.performance.hold ? t.performance.holdPass : 0;
        }
        struct Shown {
            float start, dur;
            int pitch;
        };
        std::vector<Shown> notes;
        for (int i = 0; i < compiled_->count; ++i) {
            if (compiled_->notes[static_cast<std::size_t>(i)].role != static_cast<std::uint8_t>(role))
                continue;
            const PlayedNote played = playNote(song.play, writtenNote(*compiled_, i, pc.passStart), pc);
            if (played.velocity <= 0)
                continue;
            notes.push_back({static_cast<float>((played.on - pc.passStart) * 4.0),
                             static_cast<float>((played.off - played.on) * 4.0), played.pitch});
        }
        const float total = static_cast<float>(std::max(1, pat.totalSteps()));
        const float rollTop = 17.0f;
        const float rollH = h - rollTop - 4.0f;

        // Subtle chord header bar + vertical span dividers
        p.rect(0xff0d1219u, 1.0f, 1.0f, w - 2.0f, 15.0f, 6.0f);
        for (const auto& sp : pat.spans) {
            const float sx = 2.0f + (sp.start / total) * (w - 4.0f);
            const float sw = (sp.dur / total) * (w - 4.0f);
            if (sp.start > 0.0f) {
                p.line(colour::gridBar, sx, 2.0f, sx, h - 2.0f, 1.0f);
            }
            if (sw > 24.0f) {
                p.text(ellipsize(chordName(sp.chord), 9.0f, Weight::semibold, sw - 8.0f), 9.0f, Weight::semibold,
                       colour::textDim, sx + 4.0f, 1.0f, sw - 8.0f, 15.0f);
            }
        }
        p.line(colour::gridBeat, 1.0f, 16.0f, w - 1.0f, 16.0f, 1.0f);

        // Pitch bounds for this part
        int lo = 127;
        int hi = 0;
        for (const auto& n : notes) {
            lo = std::min(lo, n.pitch);
            hi = std::max(hi, n.pitch);
        }
        if (hi >= lo) {
            const int spanP = std::max(12, hi - lo + 4);
            const float midP = 0.5f * static_cast<float>(lo + hi);
            const float minP = midP - 0.5f * static_cast<float>(spanP);
            const bool aud = roleAudible(song, role);
            for (const auto& n : notes) {
                const float nx = 2.0f + (n.start / total) * (w - 4.0f);
                const float nw = std::max(2.6f, (n.dur / total) * (w - 4.0f) - 1.0f);
                const float normY = 1.0f - (static_cast<float>(n.pitch) - minP) / static_cast<float>(spanP);
                const float ny = rollTop + 2.0f + std::clamp(normY, 0.0f, 1.0f) * (rollH - 6.0f);
                const bool hit = t.playing && t.stepInItem >= n.start && t.stepInItem < n.start + n.dur;
                if (hit && aud)
                    p.rect(colour::withAlpha(accent, 0.34f), nx - 2.0f, ny - 2.0f, nw + 4.0f, 7.6f, 3.5f);
                p.rect(hit && aud ? colour::white : colour::withAlpha(accent, aud ? 0.90f : 0.30f), nx, ny, nw, 3.6f,
                       1.8f);
            }
        } else {
            p.text("No notes in this section", 10.0f, Weight::medium, colour::textFaint, 0.0f, rollTop, w, rollH,
                   visage::Font::kCenter);
        }

        // Playhead + wake
        if (t.playing) {
            const float px = 2.0f + std::clamp(t.stepInItem / total, 0.0f, 1.0f) * (w - 4.0f);
            p.hgrad(colour::withAlpha(accent, 0.0f), colour::withAlpha(accent, 0.24f), std::max(2.0f, px - 26.0f),
                    rollTop, std::min(26.0f, px - 2.0f), h - rollTop - 2.0f);
            p.rect(colour::withAlpha(colour::white, 0.92f), px - 0.75f, 2.0f, 1.5f, h - 4.0f, 0.75f);
        }
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        setCursorStyle(visage::MouseCursor::Dragging);
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        if (!pressed_)
            setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        pressed_ = true;
        draggedOut_ = false;
        downPos_ = e.position;
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (!pressed_ || draggedOut_ || !onDragOut)
            return;
        const float dx = e.position.x - downPos_.x;
        const float dy = e.position.y - downPos_.y;
        if (dx * dx + dy * dy >= 25.0f) {
            draggedOut_ = true;
            pressed_ = false;
            onDragOut();
        }
    }
    void mouseUp(const visage::MouseEvent&) override {
        pressed_ = false;
        draggedOut_ = false;
    }

  private:
    LinkHostContext& host_;
    LinkModel& model_;
    std::unique_ptr<CompiledPattern> compiled_ = std::make_unique<CompiledPattern>();
    bool hovered_ = false;
    bool pressed_ = false;
    bool draggedOut_ = false;
    visage::Point downPos_{};
};

class LinkRootPanel final : public visage::Frame, public hba::ui::Live {
  public:
    LinkRootPanel(LinkHostContext& host, LinkModel& model, std::function<void()> showAbout)
        : host_(host), model_(model), channelBtn_(host), auditionBtn_(host), roll_(host, model), prevStyle_(host),
          nextStyle_(host), octDown_(host), octUp_(host), mutateBtn_(host), lockBtn_(host), muteBtn_(host),
          soloBtn_(host), dragBtn_(host) {
        host_.live.push_back(this);
        // Top brand wordmark (click opens About)
        hba::ui::setupWordmarkButton(brandBtn_, std::move(showAbout), [this](visage::Canvas& canvas) {
            hba::ui::drawBrandWordmark(canvas, brandBtn_, brand::ligature_logotype_on_dark_svg, 1440.0f / 320.0f, 18.0f,
                                       0.0f, host_.scale, colour::focusRing);
        });
        addChild(&brandBtn_);

        // Link Group A | B | C | D buttons
        for (int g = 0; g < 4; ++g) {
            groupBtns_[static_cast<std::size_t>(g)] = std::make_unique<SatBtn>(host);
            auto* b = groupBtns_[static_cast<std::size_t>(g)].get();
            b->onClick = [this, g] {
                model_.setLinkGroup(g);
                redrawAll();
            };
            b->painter = [this, g](const Paint& p, const SatBtn& btn) {
                const float w = btn.width() / p.s;
                const float h = btn.height() / p.s;
                const bool sel = model_.linkGroup() == g;
                const unsigned accent = colour::role(activeRole());
                p.rect(sel ? colour::mix(colour::raised, accent, 0.28f)
                           : (btn.hovered() ? colour::buttonPressed : colour::raised),
                       0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f);
                p.border(sel ? accent : (btn.hovered() ? colour::hoverEdge : colour::edge), 0.0f, 0.0f, w, h, 5.0f);
                p.text(kGroupLetters[static_cast<std::size_t>(g)], 10.0f, Weight::semibold,
                       sel ? colour::white : colour::textDim, 0.0f, 0.0f, w, h, visage::Font::kCenter);
            };
            addChild(b);
        }

        // MIDI Channel out button (default CH 1)
        channelBtn_.onClick = [this] { showChannelMenu(); };
        channelBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            const float w = b.width() / p.s;
            const float h = b.height() / p.s;
            const int ch = model_.midiOutChannel();
            p.rect(b.hovered() ? colour::buttonPressed : colour::raised, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 6.0f);
            p.border(ch != 1 ? colour::role(activeRole()) : (b.hovered() ? colour::hoverEdge : colour::edge), 0.0f,
                     0.0f, w, h, 6.0f);
            p.text("CH " + std::to_string(ch), 9.5f, Weight::semibold,
                   ch != 1 ? colour::role(activeRole()) : (b.hovered() ? colour::white : colour::textDim), 0.0f, 0.0f,
                   w, h, visage::Font::kCenter);
        };
        addChild(&channelBtn_);

        // Local sketch audition button (Off by default)
        auditionBtn_.onClick = [this] {
            model_.setAudition(!model_.audition());
            redrawAll();
        };
        auditionBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            const float w = b.width() / p.s;
            const float h = b.height() / p.s;
            const bool on = model_.audition();
            p.rect(on ? colour::mix(colour::raised, colour::role(Role::bass), 0.26f)
                      : (b.hovered() ? colour::buttonPressed : colour::raised),
                   0.5f, 0.5f, w - 1.0f, h - 1.0f, 6.0f);
            p.border(on ? colour::role(Role::bass) : (b.hovered() ? colour::hoverEdge : colour::edge), 0.0f, 0.0f, w, h,
                     6.0f);
            p.circle(on ? colour::role(Role::bass) : colour::textFaint, 11.0f, h * 0.5f, 2.8f);
            p.text("Keys", 9.5f, Weight::semibold, on ? colour::white : colour::textDim, 17.0f, 0.0f, w - 20.0f, h,
                   visage::Font::kCenter);
        };
        addChild(&auditionBtn_);

        // 4 Role switcher tabs
        for (int i = 0; i < 4; ++i) {
            const Role r = kSatRoles[static_cast<std::size_t>(i)];
            roleBtns_[static_cast<std::size_t>(i)] = std::make_unique<SatBtn>(host);
            auto* b = roleBtns_[static_cast<std::size_t>(i)].get();
            b->onClick = [this, r] {
                model_.setRole(static_cast<int>(r));
                redrawAll();
            };
            b->painter = [this, r](const Paint& p, const SatBtn& btn) {
                const float w = btn.width() / p.s;
                const float h = btn.height() / p.s;
                const bool sel = activeRole() == r;
                const unsigned col = colour::role(r);
                const auto& mask = model_.telemetry().sounding[static_cast<std::size_t>(r)];
                const bool sounding = (mask[0] | mask[1]) != 0u;
                p.rect(sel ? colour::mix(colour::raised, col, 0.22f)
                           : (btn.hovered() ? colour::buttonPressed : 0xff0f151du),
                       0.5f, 0.5f, w - 1.0f, h - 1.0f, 7.0f);
                p.border(sel ? col : (btn.hovered() ? colour::hoverEdge : colour::edge), 0.0f, 0.0f, w, h, 7.0f,
                         sel ? 1.4f : 1.0f);
                if (sel)
                    p.rect(col, 10.0f, h - 3.0f, w - 20.0f, 2.0f, 1.0f);
                if (sounding)
                    p.circle(colour::withAlpha(col, 0.34f), 14.0f, h * 0.5f, 5.5f);
                p.circle(sounding ? col : colour::withAlpha(col, sel ? 0.65f : 0.28f), 14.0f, h * 0.5f, 3.0f);
                p.text(roleName(r), 11.5f, Weight::semibold, sel ? colour::white : colour::textDim, 22.0f, 0.0f,
                       w - 28.0f, h, visage::Font::kCenter);
            };
            addChild(b);
        }

        // Live single-part mini piano roll
        roll_.onDragOut = [this] { triggerDrag(); };
        addChild(&roll_);

        // Remote shape < >
        const auto arrowPainter = [](const char* glyph) {
            return [glyph](const Paint& p, const SatBtn& b) {
                const float w = b.width() / p.s;
                const float h = b.height() / p.s;
                p.rect(b.hovered() ? colour::buttonPressed : colour::raised, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f);
                p.border(b.hovered() ? colour::hoverEdge : colour::edge, 0.0f, 0.0f, w, h, 5.0f);
                p.text(glyph, 12.5f, Weight::semibold, b.hovered() ? colour::white : colour::textDim, 0.0f, -0.5f, w, h,
                       visage::Font::kCenter);
            };
        };
        prevStyle_.onClick = [this] { model_.remoteStepStyle(-1); };
        prevStyle_.painter = arrowPainter("‹");
        nextStyle_.onClick = [this] { model_.remoteStepStyle(1); };
        nextStyle_.painter = arrowPainter("›");
        octDown_.onClick = [this] { model_.remoteStepRegister(-1); };
        octDown_.painter = arrowPainter("-");
        octUp_.onClick = [this] { model_.remoteStepRegister(1); };
        octUp_.painter = arrowPainter("+");
        addChild(&prevStyle_);
        addChild(&nextStyle_);
        addChild(&octDown_);
        addChild(&octUp_);

        // Remote Mutate button
        mutateBtn_.onClick = [this] { model_.remoteMutate(Mutation::twist); };
        mutateBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            const float w = b.width() / p.s;
            const float h = b.height() / p.s;
            const unsigned col = colour::role(activeRole());
            p.rect(b.pressed() ? colour::mix(colour::raised, col, 0.36f)
                               : colour::mix(colour::raised, col, b.hovered() ? 0.24f : 0.14f),
                   0.5f, 0.5f, w - 1.0f, h - 1.0f, 6.0f);
            p.border(colour::withAlpha(col, b.hovered() ? 0.90f : 0.55f), 0.0f, 0.0f, w, h, 6.0f);
            p.diceIcon(colour::white, 15.0f, h * 0.5f, 11.0f);
            p.text("Mutate", 10.5f, Weight::semibold, colour::white, 24.0f, 0.0f, w - 28.0f, h, visage::Font::kCenter);
        };
        addChild(&mutateBtn_);

        // Remote Lock / Mute / Solo
        lockBtn_.onClick = [this] { model_.remoteToggleLock(); };
        lockBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            const float w = b.width() / p.s;
            const float h = b.height() / p.s;
            const bool on = model_.document().song().part(activeRole()).locked;
            p.rect(on ? colour::mix(colour::raised, colour::gold(), 0.28f)
                      : (b.hovered() ? colour::buttonPressed : colour::raised),
                   0.5f, 0.5f, w - 1.0f, h - 1.0f, 6.0f);
            p.border(on ? colour::gold() : (b.hovered() ? colour::hoverEdge : colour::edge), 0.0f, 0.0f, w, h, 6.0f);
            p.lockIcon(on ? colour::gold() : (b.hovered() ? colour::white : colour::textDim), w * 0.5f, h * 0.5f + 0.5f,
                       11.0f, on);
        };
        muteBtn_.onClick = [this] { model_.remoteToggleMute(); };
        muteBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            const float w = b.width() / p.s;
            const float h = b.height() / p.s;
            const bool on = model_.document().song().part(activeRole()).mute;
            const unsigned col = colour::role(activeRole());
            p.rect(on ? col : (b.hovered() ? colour::buttonPressed : colour::raised), 0.5f, 0.5f, w - 1.0f, h - 1.0f,
                   6.0f);
            p.border(on ? col : (b.hovered() ? colour::hoverEdge : colour::edge), 0.0f, 0.0f, w, h, 6.0f);
            p.text("M", 10.5f, Weight::semibold, on ? colour::ink : (b.hovered() ? colour::white : colour::textDim),
                   0.0f, 0.0f, w, h, visage::Font::kCenter);
        };
        soloBtn_.onClick = [this] { model_.remoteToggleSolo(); };
        soloBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            const float w = b.width() / p.s;
            const float h = b.height() / p.s;
            const bool on = model_.document().song().part(activeRole()).solo;
            const unsigned col = colour::role(activeRole());
            p.rect(on ? col : (b.hovered() ? colour::buttonPressed : colour::raised), 0.5f, 0.5f, w - 1.0f, h - 1.0f,
                   6.0f);
            p.border(on ? col : (b.hovered() ? colour::hoverEdge : colour::edge), 0.0f, 0.0f, w, h, 6.0f);
            p.text("S", 10.5f, Weight::semibold, on ? colour::ink : (b.hovered() ? colour::white : colour::textDim),
                   0.0f, 0.0f, w, h, visage::Font::kCenter);
        };
        addChild(&lockBtn_);
        addChild(&muteBtn_);
        addChild(&soloBtn_);

        // Prominent Drag MIDI grip button
        dragBtn_.onDragOut = [this] { triggerDrag(); };
        dragBtn_.onClick = [this] { showDragMenu(); };
        dragBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            const float w = b.width() / p.s;
            const float h = b.height() / p.s;
            const unsigned col = colour::role(activeRole());
            p.hgrad(colour::mix(colour::raised, col, b.hovered() ? 0.28f : 0.16f),
                    colour::mix(colour::raised, colour::bridgeAccent(), b.hovered() ? 0.24f : 0.12f), 0.5f, 0.5f,
                    w - 1.0f, h - 1.0f, 7.0f);
            p.border(colour::withAlpha(col, b.hovered() ? 0.95f : 0.65f), 0.0f, 0.0f, w, h, 7.0f, 1.2f);
            p.dragGripIcon(b.hovered() ? colour::white : col, 14.0f, h * 0.5f, 10.5f);
            const std::string lbl = dragScope_ == DragScope::song ? "Drag Song" : "Drag MIDI";
            p.text(lbl, 11.0f, Weight::semibold, colour::white, 24.0f, 0.0f, w - 30.0f, h, visage::Font::kCenter);
        };
        addChild(&dragBtn_);
    }

    ~LinkRootPanel() override { std::erase(host_.live, static_cast<hba::ui::Live*>(this)); }

    void tick() override {
        roll_.redraw();
        redraw();
        for (auto& b : roleBtns_)
            b->redraw();
        lockBtn_.redraw();
        muteBtn_.redraw();
        soloBtn_.redraw();
    }

    void resized() override { layoutChildren(); }

    void draw(visage::Canvas& canvas) override {
        const Paint p{canvas, host_.scale};
        const float w = width() / p.s;
        const float h = height() / p.s;
        const Role r = activeRole();
        const unsigned col = colour::role(r);

        // Background + top bar divider + glowing LINK badge beside wordmark
        p.rect(colour::window, 0.0f, 0.0f, w, h);
        p.rect(0xff0d1219u, 0.0f, 0.0f, w, 38.0f);
        p.line(colour::rule, 0.0f, 38.0f, w, 38.0f, 1.0f);
        p.rect(colour::withAlpha(col, 0.20f), 99.0f, 10.5f, 36.0f, 17.0f, 4.5f);
        p.border(colour::withAlpha(col, 0.65f), 99.0f, 10.5f, 36.0f, 17.0f, 4.5f);
        p.text("LINK", 8.5f, Weight::semibold, col, 99.0f, 10.5f, 36.0f, 17.0f, visage::Font::kCenter);

        // Live Leader Status capsule (x = 246 .. 456)
        const float stX = 246.0f;
        const float stW = 210.0f;
        const bool linked = model_.leaderFound();
        p.rect(0xff080c12u, stX, 8.0f, stW, 22.0f, 6.0f);
        p.border(linked ? colour::withAlpha(col, 0.45f) : colour::withAlpha(colour::gold(), 0.55f), stX, 8.0f, stW,
                 22.0f, 6.0f);
        const unsigned dotCol = linked ? 0xff4ce098u : colour::gold();
        if (linked)
            p.circle(colour::withAlpha(dotCol, 0.28f), stX + 12.0f, 19.0f, 5.0f);
        p.circle(dotCol, stX + 12.0f, 19.0f, 3.0f);
        std::string statusText;
        if (linked) {
            const auto& song = model_.document().song();
            const auto& t = model_.telemetry();
            const std::string sName = model_.leaderSongName().empty() ? song.name : model_.leaderSongName();
            const std::string itemLbl =
                t.playing && !song.sections.empty() ? " · " + itemName(song, t.performance.item) : "";
            statusText = sName + itemLbl;
        } else {
            statusText =
                "Waiting for Lead · Grp " + std::string(kGroupLetters[static_cast<std::size_t>(model_.linkGroup())]);
        }
        p.text(ellipsize(statusText, 10.0f, Weight::medium, stW - 26.0f), 10.0f, Weight::medium,
               linked ? colour::text : colour::gold(), stX + 21.0f, 8.0f, stW - 25.0f, 22.0f);

        // Shape well (between prevStyle_ and nextStyle_)
        p.rect(0xff0d1219u, 36.0f, 148.0f, 96.0f, 30.0f, 6.0f);
        p.border(colour::edge, 36.0f, 148.0f, 96.0f, 30.0f, 6.0f);
        const auto& part = model_.document().song().part(r);
        const auto names = styleNames(r);
        const std::string stName = (part.style >= 0 && static_cast<std::size_t>(part.style) < names.size())
                                       ? std::string(names[static_cast<std::size_t>(part.style)])
                                       : "Style";
        p.text(ellipsize(stName, 10.5f, Weight::semibold, 90.0f), 10.5f, Weight::semibold, colour::text, 39.0f, 148.0f,
               90.0f, 30.0f, visage::Font::kCenter);

        // Register well (between octDown_ and octUp_)
        p.rect(0xff0d1219u, 184.0f, 148.0f, 28.0f, 30.0f, 5.0f);
        p.border(colour::edge, 184.0f, 148.0f, 28.0f, 30.0f, 5.0f);
        const int regIdx = std::clamp(part.reg + 1, 0, 2);
        p.text(kRegLabels[static_cast<std::size_t>(regIdx)], 9.5f, Weight::semibold, colour::textDim, 184.0f, 148.0f,
               28.0f, 30.0f, visage::Font::kCenter);
    }

  private:
    Role activeRole() const { return static_cast<Role>(std::clamp(model_.role(), 0, kRoleCount - 1)); }

    void placeBox(visage::Frame& f, float x, float y, float w, float h) {
        const float s = host_.scale;
        f.setBounds(std::round(x * s), std::round(y * s), std::round(w * s), std::round(h * s));
    }

    void layoutChildren() {
        placeBox(brandBtn_, 12.0f, 5.0f, 82.0f, 28.0f);
        for (int g = 0; g < 4; ++g)
            placeBox(*groupBtns_[static_cast<std::size_t>(g)], 144.0f + static_cast<float>(g) * 24.0f, 8.0f, 22.0f,
                     22.0f);
        placeBox(channelBtn_, 464.0f, 8.0f, 48.0f, 22.0f);
        placeBox(auditionBtn_, 518.0f, 8.0f, 50.0f, 22.0f);

        const float roleW = (556.0f - 18.0f) / 4.0f;
        for (int i = 0; i < 4; ++i)
            placeBox(*roleBtns_[static_cast<std::size_t>(i)], 12.0f + static_cast<float>(i) * (roleW + 6.0f), 44.0f,
                     roleW, 28.0f);

        placeBox(roll_, 12.0f, 78.0f, 556.0f, 62.0f);

        placeBox(prevStyle_, 12.0f, 148.0f, 22.0f, 30.0f);
        placeBox(nextStyle_, 134.0f, 148.0f, 22.0f, 30.0f);
        placeBox(octDown_, 164.0f, 148.0f, 18.0f, 30.0f);
        placeBox(octUp_, 214.0f, 148.0f, 18.0f, 30.0f);
        placeBox(mutateBtn_, 240.0f, 148.0f, 80.0f, 30.0f);
        placeBox(lockBtn_, 326.0f, 148.0f, 28.0f, 30.0f);
        placeBox(muteBtn_, 358.0f, 148.0f, 28.0f, 30.0f);
        placeBox(soloBtn_, 390.0f, 148.0f, 28.0f, 30.0f);
        placeBox(dragBtn_, 426.0f, 148.0f, 142.0f, 30.0f);
    }

    void triggerDrag() {
        const auto& t = model_.telemetry();
        const ItemRef active = t.playing ? t.performance.item : ItemRef::section(0);
        model_.dragMidi(dragScope_, active);
    }

    void showChannelMenu() {
        visage::PopupMenu menu;
        const int cur = model_.midiOutChannel();
        for (int ch = 1; ch <= 16; ++ch)
            menu.addOption(ch, ch == 1 ? "Channel 1 (Ableton default)" : "Channel " + std::to_string(ch))
                .select(cur == ch);
        menu.onSelection() = [this](int id) {
            if (id >= 1 && id <= 16) {
                model_.setMidiOutChannel(id);
                redrawAll();
            }
        };
        menu.show(&channelBtn_);
    }

    void showDragMenu() {
        visage::PopupMenu menu;
        const std::string part(roleName(activeRole()));
        menu.addOption(1, "Drag active section/bridge (" + part + " only)").select(dragScope_ == DragScope::item);
        menu.addOption(2, "Drag whole song (" + part + " only)").select(dragScope_ == DragScope::song);
        menu.onSelection() = [this](int id) {
            dragScope_ = (id == 2) ? DragScope::song : DragScope::item;
            dragBtn_.redraw();
        };
        menu.show(&dragBtn_);
    }

    LinkHostContext& host_;
    LinkModel& model_;
    DragScope dragScope_ = DragScope::item;

    visage::Button brandBtn_;
    std::array<std::unique_ptr<SatBtn>, 4> groupBtns_;
    SatBtn channelBtn_;
    SatBtn auditionBtn_;
    std::array<std::unique_ptr<SatBtn>, 4> roleBtns_;
    MiniRoll roll_;
    SatBtn prevStyle_;
    SatBtn nextStyle_;
    SatBtn octDown_;
    SatBtn octUp_;
    SatBtn mutateBtn_;
    SatBtn lockBtn_;
    SatBtn muteBtn_;
    SatBtn soloBtn_;
    SatBtn dragBtn_;
};

} // namespace

struct LinkEditor::Impl final {
    Impl(LinkModel& model, std::function<void()> showAbout)
        : context(model), host(context, static_cast<float>(kLinkDefaultWidth)),
          root(context, model, std::move(showAbout)) {
        host.addPlaced(&root,
                       {0.0f, 0.0f, static_cast<float>(kLinkDefaultWidth), static_cast<float>(kLinkDefaultHeight)});
    }

    LinkHostContext context;
    hba::ui::StudioEditorWindow<LinkHostContext> host;
    LinkRootPanel root;
};

LinkEditor::LinkEditor(LinkModel& model, std::function<void()> showAbout)
    : impl_(std::make_unique<Impl>(model, std::move(showAbout))) {}
LinkEditor::~LinkEditor() = default;

void LinkEditor::attach(void* parentView, int width, int height) { impl_->host.attach(parentView, width, height); }
void LinkEditor::detach() { impl_->host.detach(); }
visage::Frame& LinkEditor::rootFrame() { return impl_->host.window(); }
void LinkEditor::setSize(int width, int height) { impl_->host.setSize(width, height); }

#if defined(__linux__)
int LinkEditor::eventFd() const { return impl_->host.eventFd(); }
void LinkEditor::dispatchEvents() { impl_->host.dispatchEvents(); }
#endif

void LinkEditor::renderToPng(const std::string& path, int width, int height) {
    impl_->host.renderToPng(path, width, height, true);
}

} // namespace lg::ui
