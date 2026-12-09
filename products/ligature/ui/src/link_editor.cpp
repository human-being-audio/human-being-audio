// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/ui/link_editor.h"

#include "lg/compiled.h"
#include "lg/perform.h"

#include "link_look.h"

#include <embedded/lg_brand.h>
#include <visage/ui.h>
#include <visage_widgets/button.h>
#include <hba/ui/controls.h>
#include <hba/ui/editor_window.h>
#include <hba/ui/top_bar.h>

#include <algorithm>
#include <cctype>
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
#if defined(__linux__)
            hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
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
};

// The studio's look: ink on near-black, Ligature's light for what is selected or sounding, and no cards.
constexpr unsigned kInk = 0xfff3f1ecu;
constexpr unsigned kBg = 0xff09090bu;
unsigned ink(float alpha) { return colour::withAlpha(kInk, alpha); }
unsigned light(float alpha = 1.0f) { return colour::withAlpha(colour::role(Role::chords), alpha); }

std::string partLabel(Role r) {
    std::string name(roleName(r));
    if (!name.empty())
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    return name;
}

// A label that is a button: dim at rest, brighter under the pointer, in ink with a short line of light under it when
// it is on.
void flatLabel(const Paint& p, const SatBtn& b, const std::string& label, bool on, float size = 11.0f,
               float left = 0.0f) {
    const float w = b.width() / p.s;
    const float h = b.height() / p.s;
    p.text(label, size, Weight::medium, on ? kInk : ink(b.hovered() ? 0.85f : 0.5f), left, 0.0f, w - left, h,
           visage::Font::kCenter);
    if (on) {
        const float tw = std::min(w - left - 4.0f, textWidth(label, size, Weight::medium));
        p.rect(light(), left + (w - left - tw) * 0.5f, h - 4.0f, tw, 1.5f, 0.75f);
    }
}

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

        p.rect(ink(0.028f), 0.0f, 0.0f, w, h, 6.0f);
        if (hovered_)
            p.border(light(0.5f), 0.0f, 0.0f, w, h, 6.0f);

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
        const std::uint64_t patRev = doc.patternRevision();
        if (compiledRev_ != patRev || compiledItem_ != active || compiledFit_ != fit) {
            compilePattern(pat, *compiled_);
            compiledRev_ = patRev;
            compiledItem_ = active;
            compiledFit_ = fit;
        }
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
        const auto addPlayed = [&](const PlayedNote& played) {
            if (played.velocity <= 0)
                return;
            notes.push_back({static_cast<float>((played.on - pc.passStart) * 4.0),
                             static_cast<float>((played.off - played.on) * 4.0), played.pitch});
        };
        for (int i = 0; i < compiled_->count; ++i) {
            const auto& n = compiled_->notes[static_cast<std::size_t>(i)];
            if (n.role != static_cast<std::uint8_t>(role))
                continue;
            const bool doubled = heldDouble(n, pc.holdPass);
            const WrittenNote first =
                doubled ? heldFirst(*compiled_, i, pc.passStart) : writtenNote(*compiled_, i, pc.passStart);
            addPlayed(playNote(song.play, first, pc));
            if (doubled)
                addPlayed(playNote(song.play, heldSecond(*compiled_, i, pc.passStart), pc));
        }
        const float total = static_cast<float>(std::max(1, pat.totalSteps()));
        const float rollTop = 17.0f;
        const float rollH = h - rollTop - 4.0f;

        for (const auto& sp : pat.spans) {
            const float sx = 2.0f + (sp.start / total) * (w - 4.0f);
            const float sw = (sp.dur / total) * (w - 4.0f);
            if (sp.start > 0.0f) {
                p.line(ink(0.07f), sx, 2.0f, sx, h - 2.0f, 1.0f);
            }
            if (sw > 24.0f) {
                p.text(ellipsize(chordName(sp.chord), 9.5f, Weight::medium, sw - 8.0f), 9.5f, Weight::medium,
                       ink(0.62f), sx + 4.0f, 1.0f, sw - 8.0f, 15.0f);
            }
        }
        p.line(ink(0.05f), 1.0f, 16.0f, w - 1.0f, 16.0f, 1.0f);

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
                p.rect(hit && aud ? light() : ink(aud ? 0.8f : 0.25f), nx, ny, nw, 3.6f, 1.8f);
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
            p.rect(light(0.95f), px - 0.75f, 2.0f, 1.5f, h - 4.0f, 0.75f);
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
#if defined(__linux__)
            hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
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
    std::uint64_t compiledRev_ = ~0ull;
    ItemRef compiledItem_{};
    int compiledFit_ = -1;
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
        hba::ui::setupWordmarkButton(brandBtn_, std::move(showAbout), [this](visage::Canvas& canvas) {
            hba::ui::drawBrandWordmark(canvas, brandBtn_, brand::ligature_logotype_on_dark_svg, 1396.45f / 334.0f,
                                       18.0f, 0.0f, host_.scale, colour::focusRing);
        });
        addChild(&brandBtn_);

        for (int g = 0; g < 4; ++g) {
            groupBtns_[static_cast<std::size_t>(g)] = std::make_unique<SatBtn>(host);
            auto* b = groupBtns_[static_cast<std::size_t>(g)].get();
            b->onClick = [this, g] {
                model_.setLinkGroup(g);
                redrawAll();
            };
            b->painter = [this, g](const Paint& p, const SatBtn& btn) {
                flatLabel(p, btn, kGroupLetters[static_cast<std::size_t>(g)], model_.linkGroup() == g, 10.5f);
            };
            addChild(b);
        }

        channelBtn_.onClick = [this] { showChannelMenu(); };
        channelBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            const int ch = model_.midiOutChannel();
            flatLabel(p, b, "Ch " + std::to_string(ch), ch != 1, 10.5f);
        };
        addChild(&channelBtn_);

        auditionBtn_.onClick = [this] {
            model_.setAudition(!model_.audition());
            redrawAll();
        };
        auditionBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            flatLabel(p, b, "Keys", model_.audition(), 10.5f);
        };
        addChild(&auditionBtn_);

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
                const auto& mask = model_.telemetry().sounding[static_cast<std::size_t>(r)];
                const bool sounding = (mask[0] | mask[1]) != 0u;
                const float tw = textWidth(partLabel(r), 12.0f, Weight::medium);
                p.circle(sounding ? light() : ink(0.16f), (w - tw) * 0.5f - 9.0f, h * 0.5f - 1.0f, 2.6f);
                flatLabel(p, btn, partLabel(r), activeRole() == r, 12.0f);
            };
            addChild(b);
        }

        roll_.onDragOut = [this] { triggerDrag(); };
        addChild(&roll_);

        const auto arrowPainter = [](const char* glyph) {
            return [glyph](const Paint& p, const SatBtn& b) { flatLabel(p, b, glyph, false, 13.0f); };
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

        mutateBtn_.onClick = [this] { model_.remoteMutate(Mutation::twist); };
        mutateBtn_.painter = [](const Paint& p, const SatBtn& b) { flatLabel(p, b, "New take", b.pressed()); };
        addChild(&mutateBtn_);

        lockBtn_.onClick = [this] { model_.remoteToggleLock(); };
        lockBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            flatLabel(p, b, "Keep", model_.document().song().part(activeRole()).locked);
        };
        muteBtn_.onClick = [this] { model_.remoteToggleMute(); };
        muteBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            flatLabel(p, b, "Mute", model_.document().song().part(activeRole()).mute);
        };
        soloBtn_.onClick = [this] { model_.remoteToggleSolo(); };
        soloBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            flatLabel(p, b, "Solo", model_.document().song().part(activeRole()).solo);
        };
        addChild(&lockBtn_);
        addChild(&muteBtn_);
        addChild(&soloBtn_);

        dragBtn_.onDragOut = [this] { triggerDrag(); };
        dragBtn_.onClick = [this] { showDragMenu(); };
        dragBtn_.painter = [this](const Paint& p, const SatBtn& b) {
            const float h = b.height() / p.s;
            p.dragGripIcon(light(b.hovered() ? 1.0f : 0.8f), 12.0f, h * 0.5f, 10.0f);
            flatLabel(p, b, dragScope_ == DragScope::song ? "Drag the song" : "Drag MIDI", false, 11.0f, 16.0f);
        };
        addChild(&dragBtn_);
    }

    ~LinkRootPanel() override { std::erase(host_.live, static_cast<hba::ui::Live*>(this)); }

    // Redraws only when something it shows changed: the song, the part, the group, the link, the playhead's
    // sixteenth and which parts sound.
    void tick() override {
        const auto& t = model_.telemetry();
        std::uint64_t k = model_.document().revision() * 1000003u;
        k = k * 31u + static_cast<std::uint64_t>(model_.role() + 1);
        k = k * 31u + static_cast<std::uint64_t>(model_.linkGroup() + 1);
        k = k * 31u + static_cast<std::uint64_t>(model_.midiOutChannel());
        k = k * 31u + (model_.audition() ? 1u : 0u) + (model_.leaderFound() ? 2u : 0u) + (t.playing ? 4u : 0u);
        k = k * 31u + static_cast<std::uint64_t>(model_.linkedSatelliteCount());
        for (float mv : t.performance.macros)
            k = k * 31u + static_cast<std::uint64_t>(std::lround(mv * 1000.0f));
        if (t.playing) {
            k = k * 31u + static_cast<std::uint64_t>(std::max(0.0f, t.stepInItem * 4.0f));
            k = k * 31u +
                static_cast<std::uint64_t>(t.performance.item.index * 2 + (t.performance.item.isBridge() ? 1 : 0));
            for (const auto& mask : t.sounding)
                k = k * 31u + (mask[0] ^ (mask[1] << 1u));
        }
        if (k == drawnKey_)
            return;
        drawnKey_ = k;
        roll_.redraw();
        redraw();
        for (auto& b : roleBtns_)
            b->redraw();
        for (auto& b : groupBtns_)
            b->redraw();
        channelBtn_.redraw();
        auditionBtn_.redraw();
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

        p.rect(kBg, 0.0f, 0.0f, w, h);
        p.line(ink(0.07f), 0.0f, 38.0f, w, 38.0f, 1.0f);
        p.spaced("LINK", 8.5f, Weight::semibold, light(), 102.0f, 23.0f, 0.12f);

        const float stX = 246.0f;
        const float stW = 210.0f;
        const bool linked = model_.leaderFound();
        p.circle(linked ? light() : ink(0.3f), stX + 8.0f, 19.0f, 2.8f);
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
        p.text(ellipsize(statusText, 10.5f, Weight::medium, stW - 26.0f), 10.5f, Weight::medium,
               linked ? ink(0.85f) : ink(0.5f), stX + 18.0f, 8.0f, stW - 22.0f, 22.0f);

        // The style between its arrows, the register between its.
        const auto& part = model_.document().song().part(r);
        const auto names = styleNames(r);
        const std::string stName = (part.style >= 0 && static_cast<std::size_t>(part.style) < names.size())
                                       ? std::string(names[static_cast<std::size_t>(part.style)])
                                       : "Style";
        p.text(ellipsize(stName, 11.5f, Weight::medium, 90.0f), 11.5f, Weight::medium, kInk, 39.0f, 148.0f, 90.0f,
               30.0f, visage::Font::kCenter);

        const int regIdx = std::clamp(part.reg + 1, 0, 2);
        p.text(kRegLabels[static_cast<std::size_t>(regIdx)], 10.5f, Weight::medium, ink(0.85f), 184.0f, 148.0f, 28.0f,
               30.0f, visage::Font::kCenter);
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
    std::uint64_t drawnKey_ = ~0ull;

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
