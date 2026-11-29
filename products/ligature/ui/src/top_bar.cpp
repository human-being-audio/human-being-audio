// SPDX-License-Identifier: AGPL-3.0-or-later
#include "top_bar.h"

#include <embedded/lg_brand.h>
#include <hba/ui/top_bar.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace lg::ui {

namespace {
constexpr float kBarHeight = 48.0f;
constexpr float kButtonHeight = 26.0f;
constexpr float kButtonY = (kBarHeight - kButtonHeight) * 0.5f;
constexpr float kGap = 6.0f;
constexpr float kMeterWidth = 44.0f;
constexpr float kMidiWidth = 76.0f;
constexpr float kPosWidth = 136.0f;

float buttonWidth(const std::string& label) { return std::ceil(textWidth(label, 11.0f, Weight::semibold)) + 16.0f; }
float toggleWidth(const std::string& label) { return std::ceil(textWidth(label, 10.5f, Weight::semibold)) + 26.0f; }

std::string badgeText(bool host, bool follower) { return follower ? "FOLLOW" : host ? "HOST" : "PREVIEW"; }
constexpr auto kStatusTime = std::chrono::seconds(5); // how long an export message replaces the position line

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return out;
}
} // namespace

TopBar::TopBar(Context& context, std::function<void()> showAbout)
    : Panel(context), previous_(context), name_(context), next_(context), undo_(context), redo_(context), ab_(context),
      play_(context), viewMode_(context), lens_(context), sound_(context), beat_(context), midi_(context),
      drag_(context) {
    addChild(&wordmark_);
    hba::ui::setupWordmarkButton(wordmark_, std::move(showAbout), [this](visage::Canvas& canvas) {
        hba::ui::drawBrandWordmark(canvas, wordmark_, brand::ligature_logotype_on_dark_svg, 1440.0f / 320.0f, 22.0f,
                                   0.0f, context_.scale, colour::focusRing);
    });
    for (visage::Frame* f :
         std::initializer_list<visage::Frame*>{&previous_, &name_, &next_, &undo_, &redo_, &ab_, &play_, &viewMode_,
                                               &lens_, &sound_, &beat_, &midi_, &drag_})
        addChild(f);

    previous_.setup(Control::Look::arrow, "‹", [this] {
        context_.model.stepPreset(-1);
        context_.songLoaded();
    });
    previous_.setAccessibleName("Previous preset");
    previous_.setTooltip("Previous preset");
    next_.setup(Control::Look::arrow, "›", [this] {
        context_.model.stepPreset(1);
        context_.songLoaded();
    });
    next_.setAccessibleName("Next preset");
    next_.setTooltip("Next preset");
    name_.setup(Control::Look::custom, "", [this] { hba::ui::showStudioPresetMenu(context_.model, &name_); });
    name_.setTooltip("Browse presets or save a user preset");
    name_.setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const unsigned fill = c.pressed()   ? colour::buttonPressed
                              : c.hovered() ? colour::mix(colour::raised, colour::white, 0.04f)
                                            : colour::raised;
        p.rect(fill, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 7.0f);
        p.border(c.hovered() ? colour::track : colour::edge, 0.0f, 0.0f, w, h, 7.0f);
        p.text(ellipsize(c.label(), 12.0f, Weight::semibold, w - 20.0f), 12.0f, Weight::semibold, colour::text, 0.0f,
               0.0f, w, h, visage::Font::kCenter);
    });
    undo_.setup(Control::Look::button, "Undo", [this] {
        context_.model.undo();
        context_.validate();
    });
    undo_.setTooltip("Undo last edit (Cmd/Ctrl+Z)");
    redo_.setup(Control::Look::button, "Redo", [this] {
        context_.model.redo();
        context_.validate();
    });
    redo_.setTooltip("Redo edit (Shift+Cmd/Ctrl+Z)");

    play_.setup(Control::Look::custom, "Play", [this] { context_.model.togglePreview(context_.focus); });
    play_.setTooltip("Preview playback (Space) while DAW transport is stopped");
    play_.setPainter([this](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const unsigned fill = c.pressed()   ? colour::mix(colour::text, colour::role(Role::chords), 0.25f)
                              : c.hovered() ? colour::white
                                            : colour::text;
        p.circle(fill, w * 0.5f, h * 0.5f, std::min(w, h) * 0.5f);
        if (context_.model.telemetry().playing)
            p.stopIcon(colour::ink, w * 0.5f, h * 0.5f, 14.0f);
        else
            p.playIcon(colour::ink, w * 0.5f + 0.5f, h * 0.5f, 14.0f);
    });

    lens_.setup(Control::Look::toggle, "Theory", [this] {
        context_.lens = !context_.lens;
        lens_.setOn(context_.lens);
        context_.changed();
    });
    lens_.setAccent(colour::role(Role::chords));
    lens_.setAccessibleName("Theory lens");
    lens_.setAnnounce(Control::Announce::toggle);
    lens_.setTooltip("Theory lens — show Roman numerals, functions, tension curve & chord card");

    beat_.setup(Control::Look::toggle, "Click", [this] {
        const bool next = !context_.model.beat();
        context_.model.setBeat(next);
        beat_.setOn(next);
        context_.changed();
    });
    beat_.setAccent(colour::gold());
    beat_.setAccessibleName("Metronome click");
    beat_.setAnnounce(Control::Announce::toggle);
    beat_.setTooltip("Subtle quarter-note studio metronome click");

    midi_.setup(Control::Look::custom, "MIDI", [this] { showMidiMenu(); });
    midi_.setAccessibleName("MIDI routing and Lead or Follow mode");
    midi_.setTooltip("Click to configure MIDI routing & Lead / Follow multi-track mode");
    midi_.setPainter([this](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const int out = context_.model.outputRole();
        const bool follower = out >= 0;
        const unsigned accent = follower ? colour::role(static_cast<Role>(out)) : colour::textDim;
        const unsigned fill = c.pressed()   ? colour::buttonPressed
                              : follower    ? colour::mix(colour::raised, accent, c.hovered() ? 0.22f : 0.14f)
                              : c.hovered() ? colour::mix(colour::raised, colour::white, 0.05f)
                                            : colour::raised;
        p.rect(fill, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 7.0f);
        p.border(follower ? colour::withAlpha(accent, c.hovered() ? 0.85f : 0.60f)
                          : (c.hovered() ? colour::hoverEdge : colour::edge),
                 0.0f, 0.0f, w, h, 7.0f);
        if (follower) {
            const bool active = (shown_.midi & (1u << 4)) != 0;
            if (active)
                p.circle(colour::withAlpha(accent, 0.30f), 11.0f, h * 0.5f, 4.8f);
            p.circle(active ? accent : colour::withAlpha(accent, 0.55f), 11.0f, h * 0.5f, 3.0f);
            const std::string tag = out == static_cast<int>(Role::chords)   ? "CHORDS"
                                    : out == static_cast<int>(Role::bass)   ? "BASS"
                                    : out == static_cast<int>(Role::melody) ? "MELODY"
                                                                            : "ARP";
            p.text(tag, 9.5f, Weight::semibold, colour::white, 19.0f, 0.0f, w - 24.0f, h, visage::Font::kCenter);
            return;
        }
        p.textAt("MIDI", 9.5f, Weight::semibold, c.hovered() ? colour::text : colour::textDim, 8.0f, h * 0.5f + 3.5f);
        const float dotsX = w - 4.0f * 7.0f - 3.0f * 3.0f - 7.0f;
        for (int ch = 0; ch < 4; ++ch) {
            const bool active = (shown_.midi & (1u << ch)) != 0;
            const unsigned dot = active ? colour::role(static_cast<Role>(ch)) : colour::track;
            const float cx = dotsX + static_cast<float>(ch) * 10.0f + 3.5f;
            if (active)
                p.circle(colour::withAlpha(dot, 0.28f), cx, h * 0.5f, 4.8f);
            p.circle(dot, cx, h * 0.5f, 3.0f);
        }
    });

    drag_.setup(Control::Look::custom, "Drag MIDI", [this] { showDragMenu(); });
    drag_.setTooltip("Drag straight onto an Ableton / DAW track for MIDI · Click to choose scope");
    drag_.setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const unsigned fill = c.pressed()   ? colour::buttonPressed
                              : c.hovered() ? colour::mix(colour::raised, colour::white, 0.06f)
                                            : colour::raised;
        p.rect(fill, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 7.0f);
        p.border(c.hovered() ? colour::hoverEdge : colour::edge, 0.0f, 0.0f, w, h, 7.0f);
        p.dragGripIcon(c.hovered() ? colour::role(Role::chords) : colour::textDim, 11.0f, h * 0.5f, 9.5f);
        p.text("Drag MIDI", 10.5f, Weight::semibold, c.hovered() ? colour::white : colour::text, 18.0f, 0.0f, w - 22.0f,
               h, visage::Font::kCenter);
    });
    // A failed export says why on the position line for a few seconds; the button keeps its size.
    drag_.onDragOut = [this] {
        context_.model.dragMidi(context_.dragScope, context_.focus, std::nullopt);
        status_ = context_.model.exportStatus();
        statusUntil_ = std::chrono::steady_clock::now() + kStatusTime;
        redraw();
    };
}

int TopBar::soundChoice() const {
    if (!context_.model.audition())
        return 0;
    return context_.model.studioVoices() ? 2 : 1;
}

void TopBar::showMidiMenu() {
    visage::PopupMenu menu;
    const int cur = context_.model.outputRole();
    const int grp = context_.model.linkGroup();
    const int sats = context_.model.linkedSatelliteCount();
    const auto& s = context_.song();
    const std::string chSummary =
        "CH " + std::to_string(s.channelFor(Role::chords)) + ", " + std::to_string(s.channelFor(Role::bass)) + ", " +
        std::to_string(s.channelFor(Role::melody)) + ", " + std::to_string(s.channelFor(Role::arp));
    menu.addOption(1, "Lead — All parts (" + chSummary + ")").select(cur < 0);
    menu.addBreak();
    menu.addOption(2, "Follow — Chords only (CH 1)").select(cur == static_cast<int>(Role::chords));
    menu.addOption(3, "Follow — Bass only (CH 1)").select(cur == static_cast<int>(Role::bass));
    menu.addOption(4, "Follow — Melody only (CH 1)").select(cur == static_cast<int>(Role::melody));
    menu.addOption(5, "Follow — Arp only (CH 1)").select(cur == static_cast<int>(Role::arp));
    menu.addBreak();
    static constexpr std::array<const char*, 4> kGroups{"Group A", "Group B", "Group C", "Group D"};
    for (int g = 0; g < 4; ++g) {
        std::string lbl = std::string("Link ") + kGroups[static_cast<std::size_t>(g)];
        if (g == grp && sats > 0)
            lbl += " (" + std::to_string(sats) + (sats == 1 ? " satellite)" : " satellites)");
        menu.addOption(20 + g, lbl).select(grp == g);
    }
    menu.addBreak();
    menu.addOption(10, "Reset part MIDI channels to CH 1–4");
    menu.addBreak();
    menu.addOption(99, "Ableton tip: drop 'Ligature Link' satellite on separate tracks").enable(false);
    menu.onSelection() = [this](int id) {
        if (id == 1) {
            context_.model.setOutputRole(-1);
            context_.changed();
        } else if (id >= 2 && id <= 5) {
            context_.model.setOutputRole(id - 2);
            context_.changed();
        } else if (id >= 20 && id <= 23) {
            context_.model.setLinkGroup(id - 20);
            context_.changed();
        } else if (id == 10) {
            context_.edit([](Document& d) { d.resetMidiChannels(); });
        }
    };
    menu.show(&midi_);
}

void TopBar::showDragMenu() {
    visage::PopupMenu menu;
    menu.addOption(static_cast<int>(DragScope::song), "Whole song: every section and bridge, one track per part");
    menu.addOption(static_cast<int>(DragScope::item),
                   context_.focus.isBridge() ? "This bridge, all parts" : "This section, all parts");
    menu.addOption(static_cast<int>(DragScope::performance), "Last performance: everything played since Play");
    menu.onSelection() = [this](int id) {
        context_.dragScope = static_cast<DragScope>(id);
        context_.changed();
    };
    menu.show(&drag_);
}

void TopBar::sync() {
    auto& m = context_.model;
    undo_.setEnabled(m.canUndo());
    redo_.setEnabled(m.canRedo());
    ab_.set(
        {"A", "B"}, m.isSlotB() ? 1 : 0,
        [this](int slot) {
            if ((slot == 1) != context_.model.isSlotB()) {
                context_.model.toggleAB();
                context_.validate();
            }
        },
        "Compare slot", 24.0f);
    for (std::size_t i = 0; i < ab_.count(); ++i) {
        ab_.option(i).setTooltip("Compare A/B snapshot · Right-click or Shift+Enter to copy");
        ab_.option(i).onRightClick = [this] {
            hba::ui::showCopyABMenu(context_.model.isSlotB(), &ab_, [this] { context_.model.copyAB(); });
        };
        ab_.option(i).onAlternate = [this] { context_.model.copyAB(); }; // Shift+Return, as the preset menu says
    }

    sound_.set(
        {"Off", "Keys", "Studio"}, soundChoice(),
        [this](int idx) {
            if (idx == 0) {
                context_.model.setAudition(false);
            } else {
                context_.model.setAudition(true);
                context_.model.setStudioVoices(idx == 2);
            }
            sound_.select(idx);
            context_.changed();
        },
        "Built-in sound", 0.0f, 10.5f, 10.0f);
    sound_.setOptionAccent(0, 0xff6e7b8au);
    sound_.setOptionAccent(1, colour::gold());
    sound_.setOptionAccent(2, colour::role(Role::bass));
    sound_.setOptionTooltip(0, "Mute built-in sound — MIDI output only (channels 1–4)");
    sound_.setOptionTooltip(1, "Keys — built-in warm electric piano, mono bass, flute lead & kalimba");
    sound_.setOptionTooltip(2, "Studio — HBA instruments (Torus Glide, Lineage, Strike Body & Datum)");

    viewMode_.set(
        {"Roll", "Stage"}, context_.stageMode ? 1 : 0,
        [this](int idx) {
            context_.stageMode = (idx == 1);
            viewMode_.select(idx);
            context_.changed();
        },
        "Workspace view", 0.0f, 10.5f, 12.0f);
    viewMode_.setOptionAccent(0, colour::role(Role::chords));
    viewMode_.setOptionAccent(1, colour::bridgeAccent());
    viewMode_.setOptionTooltip(0, "Roll — full piano-roll composer, contour pencil & detailed inspector");
    viewMode_.setOptionTooltip(1, "Stage — tactile hardware performance deck, Mood × Energy orb & live bridge portals");

    lens_.setOn(context_.lens);
    beat_.setOn(m.beat());
    const char* scope = context_.dragScope == DragScope::song          ? "whole song"
                        : context_.dragScope == DragScope::performance ? "last performance"
                        : context_.focus.isBridge()                    ? "this bridge"
                                                                       : "this section";
    drag_.setAccessibleName(std::string("Drag MIDI, ") + scope);
    presetShown_ = m.presetName();
    name_.setLabel(presetShown_);
    name_.setAccessibleName("Preset " + presetShown_);
    midi_.redraw();
}

void TopBar::layoutChildren() {
    const auto& c = context_;
    const float w = designWidth();
    place(wordmark_, c, 10.0f, 0.0f, 92.0f, kBarHeight);
    float x = 106.0f;
    place(previous_, c, x, kButtonY, 20.0f, kButtonHeight);
    x += 22.0f;
    place(name_, c, x, kButtonY, 134.0f, kButtonHeight);
    x += 136.0f;
    place(next_, c, x, kButtonY, 20.0f, kButtonHeight);
    x += 20.0f + kGap;
    const float undoW = buttonWidth("Undo");
    place(undo_, c, x, kButtonY, undoW, kButtonHeight);
    x += undoW + 4.0f;
    const float redoW = buttonWidth("Redo");
    place(redo_, c, x, kButtonY, redoW, kButtonHeight);
    x += redoW + kGap;
    const float abW = std::max(48.0f, ab_.designWidth());
    place(ab_, c, x, kButtonY, abW, kButtonHeight);
    const float leftEnd = x + abW;

    // Right group, from the right edge.
    float r = w - 10.0f;
    meterX_ = r - kMeterWidth;
    r = meterX_ - kGap;
    const float dragW = std::max(buttonWidth(drag_.label()), 68.0f);
    place(drag_, c, r - dragW, kButtonY, dragW, kButtonHeight);
    r -= dragW + 5.0f;
    place(midi_, c, r - kMidiWidth, kButtonY, kMidiWidth, kButtonHeight);
    r -= kMidiWidth + 5.0f;
    const float beatW = toggleWidth("Click");
    place(beat_, c, r - beatW, kButtonY, beatW, kButtonHeight);
    r -= beatW + 5.0f;
    const float soundW = std::max(102.0f, sound_.designWidth());
    place(sound_, c, r - soundW, kButtonY, soundW, kButtonHeight);
    r -= soundW + 5.0f;
    const float lensW = toggleWidth("Theory");
    place(lens_, c, r - lensW, kButtonY, lensW, kButtonHeight);
    r -= lensW + 5.0f;
    const float viewW = std::max(78.0f, viewMode_.designWidth());
    place(viewMode_, c, r - viewW, kButtonY, viewW, kButtonHeight);
    rightStart_ = r - viewW;

    // Centre group between two equal spacers.
    badgeW_ = std::ceil(textWidth(badgeText(false, false), 9.5f, Weight::semibold) + 7.5f * 0.8f) + 12.0f;
    const float centreW = 28.0f + kGap + badgeW_ + kGap + kPosWidth;
    const float spacer = std::max(0.0f, (rightStart_ - leftEnd - centreW - 2.0f * kGap) * 0.5f);
    float cx = leftEnd + kGap + spacer;
    place(play_, c, cx, (kBarHeight - 28.0f) * 0.5f, 28.0f, 28.0f);
    cx += 28.0f + kGap;
    badgeX_ = cx;
    cx += badgeW_ + kGap;
    posX_ = cx;
}

TopBar::Shown TopBar::current() const {
    auto& m = context_.model;
    const auto& t = m.telemetry();
    Shown s;
    s.playing = t.playing;
    s.host = t.hostPlaying;
    s.follow = m.outputRole();
    s.leader = s.follow >= 0 && m.leaderFound();
    if (!status_.empty() && std::chrono::steady_clock::now() < statusUntil_)
        s.status = status_;
    if (t.playing) {
        const double beat = std::max(0.0, t.beat);
        s.bar = static_cast<int>(std::floor(beat / 4.0)) + 1;
        s.beat = static_cast<int>(std::floor(std::fmod(beat, 4.0))) + 1;
        s.item = itemName(context_.song(), t.performance.item);
        s.bpm = formatBpm(t.bpm);
    } else {
        s.bpm = formatBpm(context_.song().bpm);
    }
    const int out = m.outputRole();
    for (int r = 0; r < kRoleCount; ++r) {
        const auto& mask = t.sounding[static_cast<std::size_t>(r)];
        const bool active = (mask[0] | mask[1]) != 0;
        if (out < 0 && (active || midiHold_[static_cast<std::size_t>(r)] > 0))
            s.midi |= 1u << r;
        else if (out == r && (active || midiHold_[4] > 0))
            s.midi |= 1u << 4; // a follower sends its part on channel 1
    }
    const float displayedPeak = std::max(t.peak, meterSmooth_);
    s.meter = static_cast<int>(std::lround(std::clamp(displayedPeak * 1.15f, 0.0f, 1.0f) * 64.0f));
    return s;
}

void TopBar::live() {
    const auto& t = context_.model.telemetry();
    const float rawPeak = std::clamp(t.peak, 0.0f, 1.0f);
    meterSmooth_ = rawPeak >= meterSmooth_ ? rawPeak : meterSmooth_ * 0.86f;
    if (meterSmooth_ < 0.002f)
        meterSmooth_ = 0.0f;
    const int out = context_.model.outputRole();
    for (int r = 0; r < kRoleCount; ++r) {
        const auto& mask = t.sounding[static_cast<std::size_t>(r)];
        const bool active = (mask[0] | mask[1]) != 0;
        if (out < 0)
            midiHold_[static_cast<std::size_t>(r)] =
                active ? 6 : std::max(0, midiHold_[static_cast<std::size_t>(r)] - 1);
        else if (out == r)
            midiHold_[4] = active ? 6 : std::max(0, midiHold_[4] - 1);
    }

    const auto now = current();
    if (now != shown_) {
        const bool transport = now.playing != shown_.playing;
        shown_ = now;
        if (transport) {
            play_.setAccessibleName(now.playing ? "Stop" : "Play");
            play_.redraw();
        }
        midi_.redraw();
        redraw();
    }
    // Click and Sound are automatable: the host can change them between edits.
    beat_.setOn(context_.model.beat());
    sound_.select(soundChoice());
    if (context_.model.presetName() != presetShown_) {
        presetShown_ = context_.model.presetName();
        name_.setLabel(presetShown_);
    }
}

void TopBar::mouseMove(const visage::MouseEvent& e) {
    const float mx = e.position.x / context_.scale;
    if (mx >= meterX_ && mx <= meterX_ + kMeterWidth) {
        context_.showTooltip(this, "Built-in sound output level", meterX_ + kMeterWidth * 0.5f, 14.0f, 34.0f);
    } else {
        context_.clearTooltip(this);
    }
}

void TopBar::mouseExit(const visage::MouseEvent&) { context_.clearTooltip(this); }

void TopBar::draw(visage::Canvas& canvas) {
    const Paint p{canvas, context_.scale};
    p.rect(colour::rule, 0.0f, kBarHeight - 1.0f, designWidth(), 1.0f);
    const Shown s = current();

    // HOST / PREVIEW / FOLLOW
    const float by = 24.0f - 9.5f;
    const bool follower = s.follow >= 0;
    const unsigned badgeInk = follower ? colour::role(static_cast<Role>(s.follow))
                              : s.host ? colour::role(Role::chords)
                                       : colour::role(Role::bass);
    p.rect(follower ? colour::mix(colour::raised, badgeInk, 0.14f)
           : s.host ? 0xff1a2530u
                    : 0xff1d2a22u,
           badgeX_, by, badgeW_, 19.0f, 5.0f);
    const std::string badge = badgeText(s.host, follower);
    const float bw = spacedWidth(badge, 10.0f, Weight::semibold, 0.08f);
    p.spaced(badge, 10.0f, Weight::semibold, badgeInk, badgeX_ + (badgeW_ - bw) * 0.5f, 28.0f, 0.08f);

    // bar.beat · BPM · item
    const std::string pos = std::to_string(s.bar) + "." + std::to_string(s.beat);
    p.textAt(pos, 12.0f, Weight::semibold, colour::text, posX_, 28.5f);
    std::string rest = " · " + s.bpm + " BPM";
    unsigned restInk = colour::textDim;
    if (!s.status.empty()) {
        rest = " · " + s.status;
        restInk = colour::hot;
    } else if (follower) {
        rest += s.leader ? " · " + lower(roleName(static_cast<Role>(s.follow))) + " of Lead" : " · no Lead instance";
        if (!s.leader)
            restInk = colour::hot;
    } else if (!s.item.empty()) {
        rest += " · " + s.item;
    }
    const float posW = textWidth(pos, 12.0f, Weight::semibold);
    const float restW = std::max(40.0f, rightStart_ - kGap - (posX_ + posW));
    p.textAt(ellipsize(rest, 12.0f, Weight::medium, restW), 12.0f, Weight::medium, restInk, posX_ + posW, 28.5f,
             visage::Font::kLeft, restW + 8.0f);

    // Output meter
    p.rect(colour::meterTrack, meterX_, 21.0f, kMeterWidth, 6.0f, 3.0f);
    const float level = static_cast<float>(s.meter) / 64.0f * kMeterWidth;
    if (level > 0.5f) {
        visage::Gradient g(colour::role(Role::bass), colour::gold(), colour::hot);
        canvas.setColor(visage::Brush::linear(g, {p.px(meterX_), 0.0f}, {p.px(meterX_ + kMeterWidth), 0.0f}));
        canvas.roundedRectangle(p.px(meterX_), p.px(21.0f), p.px(level), p.px(6.0f), p.px(3.0f));
    }
}

} // namespace lg::ui
