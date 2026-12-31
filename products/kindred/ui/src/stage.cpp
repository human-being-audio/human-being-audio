// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The stage: the map of every sound beside the kit of nine pads. The map is the Browse station (its frame's header
// opens the Browse page), each pad its own station (a press plays it and opens its page), and the transport under the
// pads the Pattern's. The modulation sources sit at the top right, the pattern's MIDI and WAV in the corner below.
#include "map.h"
#include "panels.h"

#include <hba/host/audio_files.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/play.h>
#include <hba/kit/field.h>
#include <hba/kit/text.h>
#include <hba/ui/controls.h>

#include <visage/ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace kd::ui {

bool PadFileTarget::receivesDragDropFiles() { return !ctx_.model.padSound(pad_).locked; }

std::string PadFileTarget::dragDropFileExtensionRegex() {
    // Visage matches the extension including the dot, case-sensitively.
    static const auto pattern = [] {
        std::string result = R"(^\.(?:)";
        for (auto ext : hba::host::kAudioFileExtensions) {
            if (ext != hba::host::kAudioFileExtensions.front())
                result += '|';
            for (char c : ext.substr(1)) {
                result += '[';
                result += c;
                if (c >= 'a' && c <= 'z')
                    result += static_cast<char>(c - 'a' + 'A');
                result += ']';
            }
        }
        return result + ")$";
    }();
    return pattern;
}

void PadFileTarget::dragFilesEnter(const std::vector<std::string>& paths) {
    if (paths.size() != 1 || !receivesDragDropFiles() || !hba::host::isAudioFile(paths.front()))
        return;
    ctx_.filePad = pad_;
    ctx_.fileName = paths.front().substr(paths.front().find_last_of("/\\") + 1);
}

void PadFileTarget::dragFilesExit() {
    ctx_.filePad = -1;
    ctx_.fileName.clear();
}

void PadFileTarget::dropFiles(const std::vector<std::string>& paths) {
    dragFilesExit();
    if (paths.size() == 1 && ctx_.model.assignFile(pad_, paths.front()))
        ctx_.selectPad(pad_, ctx_.focus == Focus::pad);
}

namespace {

using hba::kit::Hotspot;

// Design pixels in the stage (1280 x 411).
constexpr float kMarginX = 60.0f;
constexpr float kRight = 1220.0f;
constexpr float kHeaderY = 12.0f, kHeaderH = 26.0f;
constexpr float kBoxY = 48.0f;
constexpr float kMapX = kMarginX, kMapW = 780.0f, kMapH = 350.0f;
constexpr float kLegendX = kMapX + 14.0f, kLegendW = 124.0f, kLegendY = kBoxY + 34.0f;
constexpr float kPlotX = kLegendX + kLegendW + 10.0f, kPlotY = kBoxY + 26.0f;
constexpr float kKitX = 860.0f, kKitW = kRight - kKitX, kKitH = 292.0f;
constexpr float kPadsY = kBoxY + 32.0f, kPadGap = 6.0f, kPadInset = 10.0f;
constexpr float kFooterY = kBoxY + kKitH + 12.0f; // the transport and the corner
constexpr float kFooterH = 38.0f;
constexpr float kDragW = 104.0f;
// The header: the open map's name and count, the Maps button, then the search, clear of the source strip at 700.
constexpr float kMapsButtonX = 330.0f, kSearchX = 418.0f, kSearchW = 262.0f;

void drawBox(visage::Canvas& canvas, const Context& ctx, float x, float y, float w, float h, float lit) {
    const float r = ctx.px(6.0f), th = std::max(1.0f, ctx.px(1.0f));
    canvas.setColor(0xff0e0e10u);
    canvas.roundedRectangle(x, y, w, h, r);
    canvas.setColor(hba::ui::colour::lerpArgb(ctx.theme.inkA(0.085f), ctx.theme.accentA(0.55f), lit));
    canvas.roundedRectangleBorder(x, y, w, h, r, th);
}

std::string countText(int n) {
    std::string s = std::to_string(n);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3)
        s.insert(static_cast<std::size_t>(i), ",");
    return s;
}

// A padlock, `h` tall, its top-left at (x, y).
void drawLock(visage::Canvas& canvas, float x, float y, float h, unsigned colour, float th) {
    const float w = h * 0.78f, body = h * 0.56f;
    canvas.setColor(colour);
    canvas.roundedRectangle(x, y + h - body, w, body, h * 0.12f);
    const float shackle = w * 0.62f;
    canvas.arc(x + (w - shackle) * 0.5f, y, shackle, th, std::numbers::pi_v<float> * 1.5f,
               std::numbers::pi_v<float> * 0.5f, true);
    canvas.rectangle(x + (w - shackle) * 0.5f, y + shackle * 0.5f, th, h - body - shackle * 0.5f + th);
    canvas.rectangle(x + (w + shackle) * 0.5f - th, y + shackle * 0.5f, th, h - body - shackle * 0.5f + th);
}

// A pad as a plate: its number, role and note; mute and solo (lit while on, offered while the pointer is on the
// plate; M and S with the keyboard's focus); its sound's waveform with the part it plays lit (and the play head while
// it sounds), faint while the pad is silenced; the sound's name, with its engine and choke group marked; and its
// sixteen steps of the pattern. A press plays it (harder nearer the top) and opens its page; drag it onto another pad
// to swap them, or out of the window for its print as a WAV; drop a sound from the map or a file from outside on it;
// right-click for the rest.
class PadPlate final : public PadFileTarget, public Live, public hba::ui::ActionControl {
  public:
    PadPlate(Context& ctx, int pad, std::function<int(visage::Point)> padAt)
        : PadFileTarget(ctx, pad), padAt_(std::move(padAt)) {
        setAcceptsKeystrokes(true);
        ctx_.live.push_back(this);
        sync();
    }
    ~PadPlate() override {
        if (held_ || keyHeld_)
            ctx_.model.release(pad_);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        sync();
        if (!isDrawing())
            return;
        hover_.target = hovered_ ? 1.0f : 0.0f;
        const bool moving = hover_.step(static_cast<float>(ctx_.dt), 0.05f);
        // An empty pad draws no play head, so one the report still has for it asks for no frames.
        const auto& v = ctx_.model.visuals();
        const bool sounding =
            !ctx_.model.padSound(pad_).empty() && (v.padLevel[static_cast<std::size_t>(pad_)] > 0.002f ||
                                                   v.padPosition[static_cast<std::size_t>(pad_)] >= 0.0f);
        if (moving || sounding || wasSounding_ || drawKey() != drawn_)
            redraw();
        wasSounding_ = sounding;
    }

    void draw(visage::Canvas& canvas) override {
        drawn_ = drawKey();
        const auto& t = ctx_.theme;
        const auto& m = ctx_.model;
        const auto& v = m.visuals();
        const auto i = static_cast<std::size_t>(pad_);
        const PadSound ps = m.padSound(pad_);
        const float w = width(), h = height(), r = px(5.0f), th = std::max(1.0f, px(1.0f));
        const float level = std::clamp(v.padLevel[i], 0.0f, 1.0f);
        const unsigned colour = familyColour(ps.family);
        const bool open = ctx_.focus == Focus::pad && ctx_.pad == pad_;
        const bool selected = ctx_.pad == pad_;
        const bool file = ctx_.filePad == pad_ && !ps.locked;
        const bool target = file || (ctx_.carriedOver == pad_ && (ctx_.carried != kNoSound || ctx_.carriedPad >= 0));

        canvas.setColor(0xff121215u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        if (!ps.empty() && level > 0.002f) {
            canvas.setColor(familyColour(ps.family, 0.13f * level));
            canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        }
        unsigned border = t.inkA(0.07f + 0.08f * hover_.value);
        if (selected)
            border = t.inkA(0.3f);
        if (open)
            border = t.accentA(0.95f);
        if (target)
            border = ps.locked && ctx_.carried != kNoSound ? hba::ui::colour::withAlpha(t.alert, 0.9f) : t.accent;
        canvas.setColor(border);
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, r, target ? th * 2.0f : th);

        const float in = px(8.0f);
        // The number, the role, and the lock or the note.
        tabular(canvas, ctx_, std::to_string(pad_ + 1), in, px(5.0f), px(13.0f), 9.5f, open ? 1.0f : 0.5f,
                Weight::semibold, visage::Font::kLeft, 0.0f, open ? t.accent : hba::kit::kInk);
        // The role fits beside the lock and the lit chips; chips offered on a hover draw over its end instead, so a
        // hover never changes it.
        const bool muted = on(PadField::mute), soloed = on(PadField::solo);
        const float offer = hover_.value;
        const Chips c = chips();
        // The note keeps its room beside the role while nothing lit or locked takes that end of the row: the role is
        // shortened, every pad's alike, before the note is dropped, and the note goes before the role does.
        const float roleX = in + px(11.0f), noteGap = px(8.0f);
        const float noteW = hba::kit::capsWidth(ctx_, padNote(pad_), 8.0f);
        float widestNote = 0.0f;
        for (int k = 0; k < kPadCount; ++k)
            widestNote = std::max(widestNote, hba::kit::capsWidth(ctx_, padNote(k), 8.0f));
        const float roleEnd = (muted || soloed ? c.mute.x() - px(4.0f) : w - in) - (ps.locked ? px(14.0f) : 0.0f);
        bool noted = !(muted || soloed) && !ps.locked;
        std::string role =
            noted ? fitRole(w - in - roleX - widestNote - noteGap, roleEnd - noteW - noteGap - roleX) : std::string();
        if (role.empty()) {
            role = fitRole(w - in - roleX, roleEnd - roleX);
            noted = noted && role.empty();
        }
        caps(canvas, ctx_, role, roleX, px(5.0f), px(13.0f), open ? 0.85f : 0.55f, 8.5f);
        // Mute and solo at the right while either is on or the pointer is on the plate; then the lock, or the note
        // it plays from MIDI where the role leaves room for it.
        float right = w - in;
        if (muted || soloed || offer > 0.01f) {
            drawChip(canvas, c.mute, "M", muted, offer, t.inkA(0.85f));
            drawChip(canvas, c.solo, "S", soloed, offer, t.accent);
            right = c.mute.x() - px(5.0f);
        }
        if (ps.locked)
            drawLock(canvas, right - px(8.0f), px(6.5f), px(10.0f), t.inkA(0.75f), std::max(1.0f, px(1.2f)));
        else if (noted && right == w - in)
            caps(canvas, ctx_, padNote(pad_), right - noteW, px(5.0f), px(13.0f), 0.3f, 8.0f, visage::Font::kLeft,
                 noteW);

        const float waveY = px(22.0f), waveH = h - px(22.0f) - px(30.0f);
        if (file) {
            caps(canvas, ctx_, "Load source", in, waveY, waveH, 1.0f, 8.5f, visage::Font::kLeft, w - 2.0f * in,
                 t.accent);
            text(canvas, ctx_, hba::kit::fitText(ctx_, ctx_.fileName, w - 2.0f * in, 10.5f), in, h - px(28.0f),
                 w - 2.0f * in, px(14.0f), 10.5f);
            return;
        }
        if (ps.unavailable || ps.missing || ps.loading) {
            const float cy = waveY + waveH * .5f;
            if (!ps.loading)
                drawCross(canvas, in + px(5.0f), cy, px(4.0f), th, t.alert);
            caps(canvas, ctx_,
                 ps.loading   ? "Loading"
                 : ps.missing ? "Missing"
                              : "Unavailable",
                 in + (ps.loading ? 0.0f : px(15.0f)), waveY, waveH, .95f, 8.0f, visage::Font::kLeft, 0.0f,
                 ps.loading ? hba::kit::kInk : t.alert);
        } else if (ps.empty()) { // below the marks' row, above the steps
            const float y = waveY + px(12.0f);
            text(canvas, ctx_, "Drop a sound", 0.0f, y, w, h - px(14.0f) - y, 10.5f, 0.3f, Weight::regular,
                 visage::Font::kCenter);
        } else {
            drawWave(canvas, ps, colour, in, waveY, w - 2.0f * in, waveH, level);
        }
        // The engine and the choke group, marked in the waveform's top corner under mute and solo.
        if (!ps.unavailable && !ps.missing && !ps.loading)
            drawMarks(canvas, w - in, waveY, px(12.0f));
        const std::string name = ps.empty() ? "" : hba::kit::fitText(ctx_, ps.name, w - 2.0f * in, 10.5f);
        text(canvas, ctx_, name, in, h - px(28.0f), w - 2.0f * in, px(14.0f), 10.5f, silenced() ? 0.45f : 0.82f);
        drawSteps(canvas, ps, in, h - px(10.0f), w - 2.0f * in);
        if (focusCue_.visible)
            hba::ui::drawKeyboardFocus(canvas, *this, ctx_.scale);
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        ctx_.model.askPadPrint(pad_);
    }
    void mouseExit(const visage::MouseEvent&) override { hovered_ = false; }

    void mouseDown(const visage::MouseEvent& e) override {
        if (held_) // a second button while one holds the pad
            return;
        const Chips c = chips();
        if (c.mute.contains(e.position) || c.solo.contains(e.position)) {
            const auto field = c.mute.contains(e.position) ? PadField::mute : PadField::solo;
            if (e.shouldTriggerPopup())
                return hba::kit::showControlMenu(ctx_, *this, idOf(field), e.position);
            return toggle(field);
        }
        if (e.shouldTriggerPopup())
            return openMenu(e.position);
        press_ = e.position;
        moved_ = false;
        held_ = true;
        button_ = e.button_id;
        ctx_.model.askPadPrint(pad_);
        const float velocity = std::clamp(1.0f - 0.65f * e.position.y / std::max(1.0f, height()), 0.3f, 1.0f);
        ctx_.selectPad(pad_, true);
        ctx_.hold(pad_, velocity);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!held_)
            return;
        if (std::hypot(e.position.x - press_.x, e.position.y - press_.y) > px(5.0f))
            moved_ = true;
        if (!moved_)
            return;
        if (const auto* top = topParentFrame(); top != nullptr) {
            const auto w = e.windowPosition();
            if (w.x < 0.0f || w.y < 0.0f || w.x > top->width() || w.y > top->height()) {
                endCarry();
                held_ = false;
                ctx_.model.release(pad_);
#if defined(__linux__)
                hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
                ctx_.model.dragPadOut(pad_);
                return;
            }
        }
        ctx_.carriedPad = pad_;
        ctx_.carryAt = e.windowPosition();
        const int over = padAt_ ? padAt_(e.windowPosition()) : -1;
        ctx_.carriedOver = over != pad_ ? over : -1;
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!held_ || (e.button_id != button_ && !e.isCancelled()))
            return;
        held_ = false;
        const int over = ctx_.carriedOver;
        const bool carrying = ctx_.carriedPad == pad_;
        endCarry();
        ctx_.model.release(pad_);
        if (!e.isCancelled() && carrying && over >= 0 && over != pad_) {
            ctx_.model.swapPads(pad_, over);
            ctx_.selectPad(over, ctx_.focus == Focus::pad);
        }
    }

    // Return or Space plays the pad while held, once the keyboard has brought focus here: after a click they are
    // the host's (Space its transport).
    bool keyPress(const visage::KeyEvent& key) override {
        using visage::KeyCode;
        if (key.isMainModifier() || focusCue_.byClick)
            return false;
        if ((key.keyCode() == KeyCode::M || key.keyCode() == KeyCode::S) && !key.isRepeat()) {
            focusCue_.keyboardUsed();
            toggle(key.keyCode() == KeyCode::M ? PadField::mute : PadField::solo);
            return true;
        }
        const bool plays = key.keyCode() == KeyCode::Return || key.keyCode() == KeyCode::Space;
        if (!plays)
            return false;
        focusCue_.keyboardUsed();
        if (!key.isRepeat() && !keyHeld_) {
            keyHeld_ = true;
            ctx_.selectPad(pad_, true);
            ctx_.hold(pad_, 1.0f);
        }
        return true;
    }
    bool keyRelease(const visage::KeyEvent& key) override {
        const bool plays = key.keyCode() == visage::KeyCode::Return || key.keyCode() == visage::KeyCode::Space;
        if (!plays || !keyHeld_)
            return false;
        keyHeld_ = false;
        ctx_.model.release(pad_);
        return true;
    }
    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        if (!focused && std::exchange(keyHeld_, false)) // no release will come here
            ctx_.model.release(pad_);
        redraw();
    }
    void activate() override {
        ctx_.selectPad(pad_, true);
        ctx_.audition(pad_);
    }

    void sync() {
        const PadSound ps = ctx_.model.padSound(pad_);
        std::string n = std::to_string(pad_ + 1) + " " + std::string(kPadNames[static_cast<std::size_t>(pad_)]) +
                        " pad, " + (ps.empty() ? std::string("empty") : ps.name) + (ps.locked ? ", locked" : "");
        n += ps.unavailable ? ", unavailable" : ps.missing ? ", missing" : ps.loading ? ", loading" : "";
        const auto engine = static_cast<std::size_t>(choiceOf(PadField::engine));
        if (engine > 0)
            n += ", " + std::string(choices::engine[std::min(engine, choices::engine.size() - 1)]);
        if (const int choke = choiceOf(PadField::choke); choke > 0)
            n += ", choke group " + std::to_string(choke);
        n += on(PadField::mute) ? ", muted" : "";
        n += on(PadField::solo) ? ", soloed" : "";
        if (n != name())
            setName(std::move(n));
    }

  private:
    enum Item { play = 1, showInMap, newSound, lock, copy, paste, clear, reveal, copyPath, retry, swapBase = 100 };

    float px(float v) const { return ctx_.px(v); }

    int idOf(PadField f) const { return static_cast<int>(padParam(pad_, f)); }
    bool on(PadField f) const { return ctx_.model.get(idOf(f)) >= 0.5f; }
    int choiceOf(PadField f) const { return static_cast<int>(std::lround(ctx_.model.get(idOf(f)))); }
    bool anySolo() const {
        for (int p = 0; p < kPadCount; ++p)
            if (ctx_.model.get(static_cast<int>(padParam(p, PadField::solo))) >= 0.5f)
                return true;
        return false;
    }
    // What the sampler plays: while any pad is soloed, exactly the soloed pads; otherwise every pad not muted.
    bool silenced() const { return anySolo() ? !on(PadField::solo) : on(PadField::mute); }

    // One click, one undo step.
    void toggle(PadField f) {
        const int id = idOf(f);
        const float next = on(f) ? 0.0f : 1.0f;
        ctx_.model.begin(id);
        ctx_.model.set(id, next);
        ctx_.model.end(id);
        sync();
        redraw();
    }

    // The pad's role as it fits: whole while every pad's role fits a plate's whole `width` (so all nine make the same
    // choice), else with a first word cut short ("CL. HAT", "OP. HAT"); then nothing where it still does not fit
    // `room`, what this plate's lock and lit chips leave (the number and the plate's accessible name still say which
    // pad it is).
    std::string fitRole(float width, float room) const {
        const auto cut = [](std::string_view name) { // a numbered role ("Flex 2") keeps its word
            const auto space = name.find(' ');
            const bool numbered = space != std::string_view::npos && space + 1 < name.size() &&
                                  name[space + 1] >= '0' && name[space + 1] <= '9';
            return space == std::string_view::npos || space <= 2 || numbered
                       ? std::string(name)
                       : std::string(name.substr(0, 2)) + "." + std::string(name.substr(space));
        };
        bool allWhole = true;
        for (const auto name : kPadNames)
            allWhole = allWhole && hba::kit::capsWidth(ctx_, name, 8.5f) <= width;
        const auto name = kPadNames[static_cast<std::size_t>(pad_)];
        std::string role = allWhole ? std::string(name) : cut(name);
        return hba::kit::capsWidth(ctx_, role, 8.5f) <= room ? role : std::string();
    }

    struct Chips {
        visage::Bounds mute, solo;
    };
    Chips chips() const {
        const float cw = px(15.0f), ch = px(13.0f), y = px(4.5f);
        const float sx = width() - px(6.0f) - cw;
        return {{sx - px(3.0f) - cw, y, cw, ch}, {sx, y, cw, ch}};
    }
    void drawChip(visage::Canvas& canvas, const visage::Bounds& b, const char* letter, bool lit, float offer,
                  unsigned colour) const {
        const auto& t = ctx_.theme;
        const float r = px(2.5f);
        if (lit) {
            canvas.setColor(colour);
            canvas.roundedRectangle(b.x(), b.y(), b.width(), b.height(), r);
            text(canvas, ctx_, letter, b.x(), b.y(), b.width(), b.height(), 8.5f, 1.0f, Weight::semibold,
                 visage::Font::kCenter, 0xff0d0d10u);
            return;
        }
        if (offer <= 0.01f)
            return;
        canvas.setColor(hba::ui::colour::withAlpha(0xff121215u, offer));
        canvas.roundedRectangle(b.x() - px(3.0f), b.y(), b.width() + px(3.0f), b.height(), r);
        canvas.setColor(t.inkA(0.28f * offer));
        canvas.roundedRectangleBorder(b.x(), b.y(), b.width(), b.height(), r, std::max(1.0f, px(1.0f)));
        text(canvas, ctx_, letter, b.x(), b.y(), b.width(), b.height(), 8.5f, 0.6f * offer, Weight::semibold,
             visage::Font::kCenter);
    }

    // The engine as a glyph that echoes its picture (grains, partials, a spectrum; Classic has none) and the choke
    // group, right-aligned at `right` on a line `h` high from `y`, on a faint backing so they read over the wave.
    void drawMarks(visage::Canvas& canvas, float right, float y, float h) const {
        const auto& t = ctx_.theme;
        const int choke = choiceOf(PadField::choke);
        const auto engine = static_cast<PadEngine>(choiceOf(PadField::engine));
        if (choke <= 0 && engine == PadEngine::classic)
            return;
        const std::string label = choke > 0 ? "CH" + std::to_string(choke) : std::string();
        const float lw = label.empty() ? 0.0f : hba::kit::capsWidth(ctx_, label, 7.5f);
        const float gw = engine == PadEngine::classic ? 0.0f : px(11.0f),
                    between = lw > 0.0f && gw > 0.0f ? px(5.0f) : 0.0f;
        const float pad = px(3.0f), total = gw + between + lw;
        canvas.setColor(t.bgA(0.7f));
        canvas.roundedRectangle(right - total - pad, y, total + 2.0f * pad, h, px(2.5f));
        if (lw > 0.0f)
            caps(canvas, ctx_, label, right - lw, y, h, 0.6f, 7.5f, visage::Font::kLeft, lw);
        if (engine == PadEngine::classic)
            return;
        const unsigned ink = t.inkA(0.7f);
        const float gh = px(7.0f), gx = right - total, gy = y + (h - gh) * 0.5f;
        const float th = std::max(1.0f, px(1.1f));
        canvas.setColor(ink);
        switch (engine) {
        case PadEngine::granular: // grains: three short windows, overlapping
            for (int i = 0; i < 3; ++i) {
                const float cx = gx + gw * (0.2f + 0.3f * static_cast<float>(i)), rr = px(1.6f);
                canvas.circle(cx - rr, gy + gh * (i == 1 ? 0.25f : 0.6f) - rr, rr * 2.0f);
            }
            break;
        case PadEngine::additive: // partials: lines stacked, shorter as they rise
            for (int i = 0; i < 3; ++i)
                canvas.rectangle(gx, gy + gh - th - static_cast<float>(i) * gh * 0.4f,
                                 gw * (1.0f - 0.3f * static_cast<float>(i)), th);
            break;
        case PadEngine::spectral: // a spectrum: bars of a few heights
        default: {
            constexpr std::array<float, 4> heights{0.55f, 1.0f, 0.7f, 0.4f};
            const float bw = gw / 4.0f;
            for (std::size_t i = 0; i < heights.size(); ++i)
                canvas.rectangle(gx + bw * static_cast<float>(i), gy + gh * (1.0f - heights[i]), bw - th * 0.6f,
                                 gh * heights[i]);
            break;
        }
        }
    }

    void endCarry() {
        if (ctx_.carriedPad == pad_) {
            ctx_.carriedPad = -1;
            ctx_.carriedOver = -1;
        }
    }

    std::uint64_t drawKey() const {
        auto& m = ctx_.model;
        const PadSound ps = m.padSound(pad_);
        Key k;
        k(ps.sound)(ps.name)(ps.unavailable)(ps.missing)(ps.loading)(ps.locked)(ps.family)(m.peaksRevision())(ctx_.pad)(
            ctx_.focus)(ctx_.carriedOver)(ctx_.carried)(ctx_.carriedPad);
        k(ctx_.filePad == pad_)(ctx_.fileName);
        const Region r = m.playedRegion(pad_);
        k(r.start)(r.loop)(r.end)(m.played(static_cast<int>(padParam(pad_, PadField::mode))));
        k(m.played(static_cast<int>(padParam(pad_, PadField::reverse))))(m.visuals().step)(m.visuals().variation);
        k(m.visuals().playing)(ctx_.variation)(width())(height())(ctx_.scale)(focusCue_.visible);
        k(on(PadField::mute))(on(PadField::solo))(anySolo())(choiceOf(PadField::choke))(choiceOf(PadField::engine));
        const auto& row =
            m.pattern().variations[static_cast<std::size_t>(shownVariation())][static_cast<std::size_t>(pad_)];
        for (const auto s : row)
            k(s);
        return k.value();
    }

    int shownVariation() const {
        const auto& v = ctx_.model.visuals();
        return std::clamp(v.playing ? v.variation : ctx_.variation, 0, kVariations - 1);
    }

    // The whole file faint, as it lies, and the part the pad plays lit where it falls on the file whichever way it
    // plays, with Start, End, the loop's start on a Loop pad and the play head while it sounds.
    void drawWave(visage::Canvas& canvas, const PadSound& ps, unsigned colour, float x, float y, float w, float h,
                  float level) const {
        auto& m = ctx_.model;
        const Peaks peaks = m.padPeaks(pad_);
        const FileRegion f = m.playedFileRegion(pad_);
        const auto mode = static_cast<PadMode>(std::lround(m.played(static_cast<int>(padParam(pad_, PadField::mode)))));
        const float gain = 0.92f;
        drawPeaks(canvas, peaks, 0.0, 1.0, false, x, y, w, h, ctx_.theme.inkA(0.13f), gain);
        const auto onPlate = [x, w](double v) { return x + w * static_cast<float>(v); };
        const float lo = onPlate(f.lo), hi = onPlate(f.hi);
        canvas.saveState();
        canvas.trimClampBounds(lo, y - px(2.0f), std::max(1.0f, hi - lo), h + px(4.0f));
        const float lit = (0.78f + 0.22f * level) * (silenced() ? 0.35f : 1.0f);
        drawPeaks(canvas, peaks, 0.0, 1.0, false, x, y, w, h, hba::ui::colour::withAlpha(colour, lit), gain);
        canvas.restoreState();
        const float th = std::max(1.0f, px(1.0f));
        vline(canvas, std::round(onPlate(f.start)), y, h, th, ctx_.theme.inkA(0.35f));
        vline(canvas, std::round(onPlate(f.end)), y, h, th, ctx_.theme.inkA(0.2f));
        if (mode == PadMode::loop)
            vline(canvas, std::round(onPlate(f.loop)), y, h, th, hba::ui::colour::withAlpha(colour, 0.9f));
        (void)ps;
        const float at = m.visuals().padPosition[static_cast<std::size_t>(pad_)];
        if (at >= 0.0f && at <= 1.0f)
            vline(canvas, x + w * at, y - px(2.0f), h + px(4.0f), std::max(1.0f, px(1.2f)), ctx_.theme.ink);
    }

    void drawSteps(visage::Canvas& canvas, const PadSound& ps, float x, float y, float w) const {
        const auto& m = ctx_.model;
        const auto& v = m.visuals();
        const int variation = shownVariation();
        const auto& row = m.pattern().variations[static_cast<std::size_t>(variation)][static_cast<std::size_t>(pad_)];
        const float cell = w / static_cast<float>(kSteps), gap = std::max(1.0f, px(1.5f)), h = px(3.0f);
        for (int s = 0; s < kSteps; ++s) {
            const auto vel = row[static_cast<std::size_t>(s)];
            const bool now = v.playing && v.step == s && v.variation == variation;
            unsigned c = ctx_.theme.inkA(s % 4 == 0 ? 0.11f : 0.06f);
            if (vel > 0)
                c = ps.empty() ? ctx_.theme.inkA(0.5f)
                               : familyColour(ps.family, 0.35f + 0.65f * static_cast<float>(vel) / 127.0f);
            if (now)
                c = vel > 0 ? ctx_.theme.ink : ctx_.theme.inkA(0.3f);
            canvas.setColor(c);
            canvas.rectangle(x + cell * static_cast<float>(s), y, cell - gap, h);
        }
    }

    void openMenu(visage::Point at) {
        auto& m = ctx_.model;
        const PadSound ps = m.padSound(pad_);
        visage::PopupMenu menu;
        if (ps.unavailable)
            menu.addOption(Item::retry, "Retry Samples");
        menu.addOption(Item::play, "Play").enable(!ps.empty() && !ps.unavailable && !ps.missing);
        menu.addOption(Item::showInMap, "Show in Map").enable(ps.sound != kNoSound);
        menu.addOption(Item::newSound, "New Sound").enable(!ps.locked);
        menu.addOption(Item::lock, ps.locked ? "Unlock" : "Lock");
        menu.addBreak();
        menu.addOption(Item::copy, "Copy").enable(!ps.empty() && !ps.missing);
        menu.addOption(Item::paste, "Paste").enable(m.canPaste() && !ps.locked);
        menu.addOption(Item::clear, "Clear").enable(!ps.empty() && !ps.locked);
        visage::PopupMenu swap("Swap With");
        for (int p = 0; p < kPadCount; ++p)
            if (p != pad_)
                swap.addOption(Item::swapBase + p,
                               std::to_string(p + 1) + "  " + std::string(kPadNames[static_cast<std::size_t>(p)]));
        menu.addSubMenu(std::move(swap));
        menu.addBreak();
        menu.addOption(Item::reveal, "Show in Folder").enable(ps.sound != kNoSound);
        menu.addOption(Item::copyPath, "Copy Path").enable(ps.sound != kNoSound);
        menu.onSelection() = [this](int item) {
            auto& model = ctx_.model;
            const PadSound s = model.padSound(pad_);
            if (item >= Item::swapBase && item < Item::swapBase + kPadCount) {
                model.swapPads(pad_, item - Item::swapBase);
                return;
            }
            switch (item) {
            case Item::retry:
                if (s.unavailable)
                    model.retrySamples();
                break;
            case Item::play:
                ctx_.audition(pad_);
                break;
            case Item::showInMap:
                model.pin(s.sound, false);
                ctx_.setFocus(Focus::browse);
                break;
            case Item::newSound:
                model.rollPad(pad_);
                ctx_.audition(pad_);
                break;
            case Item::lock:
                model.lockPad(pad_, !s.locked);
                break;
            case Item::copy:
                model.copyPad(pad_);
                break;
            case Item::paste:
                model.pastePad(pad_);
                break;
            case Item::clear:
                model.clearPad(pad_);
                break;
            case Item::reveal:
                model.revealSound(s.sound);
                break;
            case Item::copyPath:
                model.copySoundPath(s.sound);
                break;
            default:
                break;
            }
        };
        ctx_.selectPad(pad_, false);
        ctx_.showMenu(menu, *this, at);
    }

    std::function<int(visage::Point)> padAt_;
    std::uint64_t drawn_ = 0;
    Smooth hover_;
    hba::ui::FocusVisibility focusCue_;
    visage::Point press_{};
    bool hovered_ = false, held_ = false, keyHeld_ = false, moved_ = false, wasSounding_ = false;
    visage::MouseButton button_ = visage::kMouseButtonNone;
};

// What is being carried, drawn over the stage where the pointer is: the sound's card, or the pad's number.
class CarryLayer final : public visage::Frame, public Live {
  public:
    explicit CarryLayer(Context& ctx) : ctx_(ctx) {
        setIgnoresMouseEvents(true, false);
        ctx_.live.push_back(this);
    }
    ~CarryLayer() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        Key k;
        k(ctx_.carried)(ctx_.carriedPad)(ctx_.carriedOver)(ctx_.carryAt.x)(ctx_.carryAt.y);
        if (k.value() != drawn_)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        Key k;
        k(ctx_.carried)(ctx_.carriedPad)(ctx_.carriedOver)(ctx_.carryAt.x)(ctx_.carryAt.y);
        drawn_ = k.value();
        const auto origin = positionInWindow();
        const float x = ctx_.carryAt.x - origin.x, y = ctx_.carryAt.y - origin.y;
        if (ctx_.carried != kNoSound) {
            const float w = ctx_.px(200.0f);
            canvas.setColor(ctx_.theme.bgA(0.5f));
            drawSoundCard(canvas, ctx_, ctx_.carried, x + ctx_.px(10.0f), y + ctx_.px(10.0f), w, false);
        } else if (ctx_.carriedPad >= 0) {
            const float r = ctx_.px(13.0f);
            canvas.setColor(ctx_.theme.bgA(0.92f));
            canvas.circle(x - r, y - r, r * 2.0f);
            canvas.setColor(ctx_.theme.accent);
            canvas.ring(x - r, y - r, r * 2.0f, std::max(1.0f, ctx_.px(1.2f)));
            tabular(canvas, ctx_, std::to_string(ctx_.carriedPad + 1), x - r, y - r, r * 2.0f, 11.0f, 1.0f,
                    Weight::semibold, visage::Font::kCenter, r * 2.0f);
        }
    }

  private:
    Context& ctx_;
    std::uint64_t drawn_ = 0;
};

// The Pattern's station: play and stop, which variation plays and where, and the tempo; a press on the words opens
// the Pattern page.
class Transport final : public visage::Frame, public Live, public hba::ui::ActionControl {
  public:
    explicit Transport(Context& ctx) : ctx_(ctx) {
        setName("Pattern page");
        setAcceptsKeystrokes(true);
        ctx_.live.push_back(this);
    }
    ~Transport() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        hover_.target = hovered_ ? 1.0f : 0.0f;
        const bool moving = hover_.step(static_cast<float>(ctx_.dt), 0.05f);
        if (moving || drawKey() != drawn_)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawn_ = drawKey();
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const float h = height(), th = std::max(1.0f, ctx_.px(1.0f));
        const bool open = ctx_.focus == Focus::pattern;
        // Play or stop.
        const float b = h, cx = b * 0.5f, cy = h * 0.5f;
        canvas.setColor(t.inkA(onButton_ ? 0.22f : 0.12f));
        canvas.ring(cx - b * 0.42f, cy - b * 0.42f, b * 0.84f, th);
        // Armed, the button stops it; in the accent while it plays, in ink while it waits for the host.
        canvas.setColor(v.playing ? t.accent : t.inkA(0.85f));
        const float s = b * 0.16f;
        if (v.armed)
            canvas.rectangle(cx - s, cy - s, s * 2.0f, s * 2.0f);
        else
            canvas.triangle(cx - s * 0.8f, cy - s * 1.15f, cx - s * 0.8f, cy + s * 1.15f, cx + s * 1.25f, cy);
        // The words.
        const float x = b + ctx_.px(10.0f);
        const float alpha = open ? 1.0f : lerp(0.78f, 1.0f, hover_.value);
        // Above, what plays: the variation and its step while it plays, the chain while it rests; below, the tempo.
        const auto& p = ctx_.model.pattern();
        std::string what =
            "Pattern  " + (v.playing && v.step >= 0
                               ? std::string(v.variation == 0 ? "A " : "B ") + std::to_string(v.step + 1) + "/16"
                               : std::string(kChainNames[static_cast<std::size_t>(p.chain)]));
        caps(canvas, ctx_, what, x, cy - ctx_.px(16.0f), ctx_.px(14.0f), open ? 0.95f : 0.55f, 9.0f,
             visage::Font::kLeft, 0.0f, open ? t.accent : hba::kit::kInk);
        const bool host = ctx_.model.get(ParamId::followHost) >= 0.5f;
        const double bpm = host ? v.bpm : static_cast<double>(ctx_.model.get(ParamId::tempo));
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.1f BPM", bpm);
        tabular(canvas, ctx_, buf, x, cy - ctx_.px(1.0f), ctx_.px(16.0f), 11.5f, alpha);
        if (open)
            hline(canvas, x, h - th, ctx_.px(54.0f), std::max(1.0f, ctx_.px(2.0f)), t.accent);
        if (focusCue_.visible)
            hba::ui::drawKeyboardFocus(canvas, *this, ctx_.scale);
    }

    void mouseEnter(const visage::MouseEvent&) override { hovered_ = true; }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        onButton_ = false;
    }
    void mouseMove(const visage::MouseEvent& e) override {
        const bool on = e.position.x < height();
        if (on != onButton_) {
            onButton_ = on;
            redraw();
        }
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        if (e.position.x < height())
            togglePlay();
        else
            ctx_.openStation(Focus::pattern);
    }
    bool keyPress(const visage::KeyEvent& key) override {
        if (key.keyCode() != visage::KeyCode::Return || key.isMainModifier() || focusCue_.byClick)
            return false;
        focusCue_.keyboardUsed();
        if (!key.isRepeat())
            activate();
        return true;
    }
    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }
    void activate() override { ctx_.openStation(Focus::pattern); }

  private:
    void togglePlay() { ctx_.model.setPlaying(!ctx_.model.visuals().armed); }
    std::uint64_t drawKey() const {
        const auto& v = ctx_.model.visuals();
        Key k;
        k(v.playing)(v.armed)(v.step)(v.variation)(std::round(v.bpm * 10.0))(ctx_.model.get(ParamId::tempo));
        k(ctx_.model.get(ParamId::followHost))(ctx_.model.pattern().chain)(ctx_.focus)(onButton_)(width())(ctx_.scale);
        k(focusCue_.visible);
        return k.value();
    }

    Context& ctx_;
    std::uint64_t drawn_ = 0;
    Smooth hover_;
    hba::ui::FocusVisibility focusCue_;
    bool hovered_ = false, onButton_ = false;
};

hba::kit::DragOut::Status exportStatus(const Context& ctx, ExportKind kind) {
    hba::kit::DragOut::Status s;
    const auto state = ctx.model.exportState(kind);
    s.ready = state == ExportState::ready;
    s.working = state == ExportState::working;
    s.failed = state == ExportState::failed;
    return s;
}

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), search_(add<hba::kit::EditField>(ctx, "Search sounds")),
          newKit_(add<hba::kit::TextButton>(
              ctx, "New kit", [&ctx] { ctx.model.newKit(); }, 11.0f)),
          midi_(add<hba::kit::DragOut>(
              ctx, "MIDI", [&ctx] { return exportStatus(ctx, ExportKind::midi); },
              [&ctx] { ctx.model.renderExport(ExportKind::midi); },
              [&ctx] { ctx.model.dragExport(ExportKind::midi); })),
          wav_(add<hba::kit::DragOut>(
              ctx, "WAV", [&ctx] { return exportStatus(ctx, ExportKind::wav); },
              [&ctx] { ctx.model.renderExport(ExportKind::wav); }, [&ctx] { ctx.model.dragExport(ExportKind::wav); })),
          // The kit as a folder of its pads' prints, beside the kit's other whole-kit action.
          kitOut_(add<hba::kit::DragOut>(
              ctx, "Kit folder", [&ctx] { return exportStatus(ctx, ExportKind::kit); },
              [&ctx] { ctx.model.renderExport(ExportKind::kit); }, [&ctx] { ctx.model.dragExport(ExportKind::kit); })),
          transport_(add<Transport>(ctx)) {
        setName("Stage");
        search_.keepOpen(12.0f, "Search sounds", [&ctx](const std::string& text) {
            BrowseState b = ctx.model.browse();
            if (b.query == text)
                return;
            b.query = text;
            ctx.model.setBrowse(b);
        });
        newKit_.setJustification(visage::Font::kRight);
        midi_.onHover([&ctx] { ctx.model.renderExport(ExportKind::midi); });
        wav_.onHover([&ctx] { ctx.model.renderExport(ExportKind::wav); });

        legend_ = makeFamilyLegend(ctx);
        addChild(legend_.get());
        MapHooks hooks;
        ctx.padAt = [this](visage::Point w) { return padAt(w); };
        hooks.padAt = ctx.padAt;
        hooks.drop = [&ctx](int pad, SoundId sound) {
            if (ctx.model.assign(pad, sound)) {
                ctx.selectPad(pad, ctx.focus == Focus::pad);
                ctx.audition(pad);
            }
        };
        map_ = makeSoundMap(ctx, std::move(hooks));
        addChild(map_.get());

        for (int p = 0; p < kPadCount; ++p)
            pads_[static_cast<std::size_t>(p)] = &add<PadPlate>(ctx, p, [this](visage::Point w) { return padAt(w); });
        ctx.tabFirst[Context::kTabSearch] = &search_;
        ctx.tabFirst[Context::kTabMap] = map_.get();
        for (std::size_t p = 0; p < pads_.size(); ++p)
            ctx.tabFirst[Context::kTabPads + p] = pads_[p];

        {
            std::vector<int> list;
            for (int m = 0; m < kModCount; ++m)
                list.push_back(static_cast<int>(modulatorSource(m)));
            for (const auto s : {ModSource::vel, ModSource::rnd, ModSource::env, ModSource::wheel})
                list.push_back(static_cast<int>(s));
            list.push_back(hba::kit::kNoSource);
            sources_ = &add<hba::kit::SourceStrip>(ctx, std::move(list));
        }
        browse_ = &add<Hotspot>(
            ctx, [&ctx] { return std::string("Browse page") + (ctx.focus == Focus::browse ? ", open" : ""); },
            [&ctx] { ctx.openStation(Focus::browse); });
        // The maps over the map, opened from the header; what the model has to say over both.
        mapsButton_ = &add<hba::kit::TextButton>(ctx, "Maps", [this] { showMaps(!sheet_->isVisible()); }, 11.0f);
        mapsButton_->setLook(hba::kit::TextButton::Look::framed);
        guide_ = makeGuide(ctx, [this] { return sheet_->isVisible(); });
        guide_->setVisible(false);
        addChild(guide_.get());
        sheet_ = makeMapsSheet(ctx, [this] { showMaps(false); });
        sheet_->setVisible(false);
        addChild(sheet_.get());
        notice_ = makeNoticeBar(ctx);
        notice_->setVisible(false);
        addChild(notice_.get());
        carry_ = &add<CarryLayer>(ctx);
    }

    void resized() override {
        search_.restyle(12.0f);
        search_.setBounds(px(kSearchX), px(kHeaderY), px(kSearchW), px(kHeaderH));
        legend_->setBounds(px(kLegendX), px(kLegendY), px(kLegendW), px(kMapH - (kLegendY - kBoxY) - 10.0f));
        map_->setBounds(px(kPlotX), px(kPlotY), px(kMapX + kMapW - 8.0f - kPlotX), px(kBoxY + kMapH - 8.0f - kPlotY));
        browse_->setBounds(px(kMapX), px(kBoxY), px(kLegendW + 14.0f), px(26.0f));
        newKit_.setBounds(px(kRight - 10.0f - 64.0f), px(kBoxY + 5.0f), px(64.0f), px(22.0f));
        kitOut_.setBounds(px(kRight - 10.0f - 64.0f - 8.0f - 104.0f), px(kBoxY + 5.0f), px(104.0f), px(22.0f));
        const float padW = (kKitW - 2.0f * kPadInset - 2.0f * kPadGap) / 3.0f;
        const float padH = (kBoxY + kKitH - kPadInset - kPadsY - 2.0f * kPadGap) / 3.0f;
        for (int p = 0; p < kPadCount; ++p) {
            const float x = kKitX + kPadInset + static_cast<float>(p % 3) * (padW + kPadGap);
            const float y = kPadsY + static_cast<float>(p / 3) * (padH + kPadGap);
            pads_[static_cast<std::size_t>(p)]->setBounds(px(x), px(y), px(padW), px(padH));
        }
        sources_->setBounds(px(700.0f), px(kHeaderY), px(kRight - 700.0f), px(kHeaderH));
        transport_.setBounds(px(kKitX), px(kFooterY + 3.0f), px(kKitW - 2.0f * kDragW - 16.0f), px(kFooterH - 6.0f));
        midi_.setBounds(px(kRight - 2.0f * kDragW - 8.0f), px(kFooterY + 3.0f), px(kDragW), px(kFooterH - 6.0f));
        wav_.setBounds(px(kRight - kDragW), px(kFooterY + 3.0f), px(kDragW), px(kFooterH - 6.0f));
        mapsButton_->setBounds(px(kMapsButtonX), px(kHeaderY), px(64.0f), px(kHeaderH));
        guide_->setBounds(px(kMapX), px(kBoxY), px(kMapW), px(kMapH));
        sheet_->setBounds(px(kMapX), px(kBoxY), px(kMapW), px(kMapH));
        const float noticeY = kBoxY + kMapH - noticeBarGap() - noticeBarHeight();
        notice_->setBounds(px(kPlotX), px(noticeY), px(kMapX + kMapW - 10.0f - kPlotX), px(noticeBarHeight()));
        carry_->setBounds(0.0f, 0.0f, width(), height());
    }

    void tick() override {
        context_.releaseDue();
        if (const int pad = context_.model.takeDroppedPad(); pad >= 0)
            context_.audition(pad);
        browse_->sync();
        const auto key = headerKey();
        if (key != drawnHeader_)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawnHeader_ = headerKey();
        const auto& t = context_.theme;
        const auto& m = context_.model;
        // The map's name and how many sounds it holds, or how far the mapping has come.
        // Both fit before the Maps button: the count measured, the name given what is left.
        const auto scan = m.scan();
        const std::string name = m.map().name.empty() ? "No map yet" : m.map().name;
        std::string count;
        if (scan.scanning)
            count = scan.stage + "  " + std::to_string(std::lround(scan.done * 100.0f)) + "%";
        else if (!m.map().status().empty())
            count = m.map().status();
        else if (!m.map().sounds.empty())
            count = countText(static_cast<int>(m.map().sounds.size())) + " sounds";
        const float countW = textWidth(context_, count, 11.5f);
        const float nameRoom = px(kMapsButtonX - 14.0f - kMarginX) - countW - px(10.0f);
        const float nameW = std::min(textWidth(context_, name, 14.0f, Weight::medium), nameRoom);
        text(canvas, context_, hba::kit::fitText(context_, name, nameW, 14.0f, Weight::medium), px(kMarginX),
             px(kHeaderY), nameW, px(kHeaderH), 14.0f, 0.95f, Weight::medium);
        text(canvas, context_, count, px(kMarginX) + nameW + px(10.0f), px(kHeaderY) + px(1.0f), countW, px(kHeaderH),
             11.5f, !scan.scanning && !m.map().status().empty() ? 1.0f : 0.45f, Weight::regular, visage::Font::kLeft,
             !scan.scanning && !m.map().status().empty() ? t.alert : hba::kit::kInk);

        // The map's frame, with its header: the Browse station.
        const bool browsing = context_.focus == Focus::browse;
        drawBox(canvas, context_, px(kMapX), px(kBoxY), px(kMapW), px(kMapH), browsing ? 0.55f : 0.0f);
        caps(canvas, context_, "Browse", px(kLegendX), px(kBoxY + 8.0f), px(14.0f), browsing ? 1.0f : 0.5f, 9.0f,
             visage::Font::kLeft, 0.0f, browsing ? t.accent : hba::kit::kInk);
        std::string state;
        const int shown = static_cast<int>(m.results().size()), all = static_cast<int>(m.map().sounds.size());
        state = shown == all ? "All shown" : countText(shown) + " of " + countText(all) + " shown";
        const auto view = m.mapView();
        if (view.zoom > 1.001f) {
            char z[32];
            std::snprintf(z, sizeof z, "   \xc2\xb7   Zoom %.1fx", static_cast<double>(view.zoom));
            state += z;
        }
        caps(canvas, context_, state, px(kPlotX + 14.0f), px(kBoxY + 8.0f), px(14.0f), 0.42f, 9.0f);
        if (m.pinned() != kNoSound) {
            const std::string match = "Near by " + std::string(kMatchNames[static_cast<std::size_t>(m.browse().match)]);
            caps(canvas, context_, match, px(kMapX + kMapW - 14.0f) - px(300.0f), px(kBoxY + 8.0f), px(14.0f), 0.42f,
                 9.0f, visage::Font::kRight, px(300.0f));
        }
        vline(canvas, px(kPlotX - 5.0f), px(kLegendY), px(kMapH - (kLegendY - kBoxY) - 14.0f), std::max(1.0f, px(1.0f)),
              t.inkA(0.06f));

        // The kit's frame.
        drawBox(canvas, context_, px(kKitX), px(kBoxY), px(kKitW), px(kKitH), 0.0f);
        caps(canvas, context_, "Kit", px(kKitX + kPadInset), px(kBoxY + 8.0f), px(14.0f), 0.5f, 9.0f);
        int locked = 0;
        for (int p = 0; p < kPadCount; ++p)
            locked += m.padSound(p).locked ? 1 : 0;
        if (locked > 0)
            caps(canvas, context_, std::to_string(locked) + " locked", px(kKitX + kPadInset + 30.0f), px(kBoxY + 8.0f),
                 px(14.0f), 0.32f, 9.0f);
    }

  private:
    void showMaps(bool show) {
        if (sheet_->isVisible() == show)
            return;
        sheet_->setVisible(show);
        mapsButton_->setActive(show);
        if (show)
            sheet_->requestKeyboardFocus();
    }

    // The pad under a window point, -1 for none.
    int padAt(visage::Point w) const {
        for (int p = 0; p < kPadCount; ++p) {
            const auto* plate = pads_[static_cast<std::size_t>(p)];
            const auto at = plate->positionInWindow();
            if (w.x >= at.x && w.y >= at.y && w.x < at.x + plate->width() && w.y < at.y + plate->height())
                return p;
        }
        return -1;
    }

    std::uint64_t headerKey() const {
        const auto& m = context_.model;
        Key k;
        const auto scan = m.scan();
        k(m.map().revision)(m.map().name)(m.results().size())(scan.scanning)(std::round(scan.done * 100.0f));
        k(context_.focus)(m.mapView().zoom)(m.pinned() != kNoSound)(m.browse().match)(width())(context_.scale);
        for (int p = 0; p < kPadCount; ++p)
            k(m.padSound(p).locked);
        return k.value();
    }

    hba::kit::EditField& search_;
    hba::kit::TextButton& newKit_;
    hba::kit::DragOut& midi_;
    hba::kit::DragOut& wav_;
    hba::kit::DragOut& kitOut_;
    Transport& transport_;
    std::unique_ptr<visage::Frame> legend_, map_;
    std::array<PadPlate*, kPadCount> pads_{};
    hba::kit::SourceStrip* sources_ = nullptr;
    Hotspot* browse_ = nullptr;
    hba::kit::TextButton* mapsButton_ = nullptr;
    std::unique_ptr<visage::Frame> guide_, sheet_, notice_;
    CarryLayer* carry_ = nullptr;
    std::uint64_t drawnHeader_ = 0;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace kd::ui
