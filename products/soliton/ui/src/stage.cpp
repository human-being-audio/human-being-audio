// SPDX-License-Identifier: AGPL-3.0-or-later
#include "panels.h"

#include "so/spectrum.h"

#include <hba/kit/controls.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/touch.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace so::ui {

namespace {

using TouchChip = hba::kit::TouchAudition::Chip;

using hba::ui::colour::lerpArgb;
using hba::ui::colour::withAlpha;
using Id = ParamId;

class HarmonicField final : public visage::Frame, public Live {
  public:
    explicit HarmonicField(Context& ctx)
        : ctx_(ctx), touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = 4, .chord = 0},
                            [this](bool on, int chord) { ctx_.model.setTouchPlay(on, ctx_.auditionNote, chord); }) {
        ctx_.live.push_back(this);
        for (int ci = 0; ci < static_cast<int>(chips_.size()); ++ci) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, ci]() -> std::string {
                    if (ci == 0)
                        return std::string("Touch Play, ") + (touch_.enabled() ? "on, " : "off, ") +
                               chordNames[static_cast<std::size_t>(touch_.chord())];
                    if (ci == 1)
                        return touch_.held() ? "Hold audition chord, on" : "Hold audition chord, off";
                    if (ci == pitchChip)
                        return "Audition root " + hba::core::midiNoteName(ctx_.auditionNote);
                    if (ci == chordChip)
                        return std::string("Audition chord, ") + chordNames[static_cast<std::size_t>(touch_.chord())];
                    if (ci == barsChip)
                        return "Export length, " + lengthLabel();
                    return "Bounce and drag WAV stem";
                },
                [this, ci]() { activateChip(ci); });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(ci)] = std::move(spot);
        }
    }

    ~HarmonicField() override {
        endDrag();
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        layoutChips();
        for (std::size_t i = 0; i < chipSpots_.size(); ++i) {
            const auto& c = chips_[i];
            if (chipSpots_[i])
                chipSpots_[i]->setBounds(c.x, c.y, c.w, c.h);
        }
    }

    void tick() override {
        touch_.sync();
        updateSelection();
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        for (float v : ctx_.model.playedParams().values)
            k.add(v);
        k.add(snap.sampleRate);
        k.add(ctx_.model.dropping() ? 1.f : 0.f);
        if (image_ != ctx_.model.image() || status_ != ctx_.model.importStatus()) {
            image_ = ctx_.model.image();
            status_ = ctx_.model.importStatus();
            redraw();
        }
        k.add(static_cast<float>(hover_));
        k.add(static_cast<float>(probe_));
        k.add(static_cast<float>(drag_));
        k.add(snap.active ? 1.f : 0.f);
        k.add(ctx_.model.get(ParamId::touchPlay));
        k.add(static_cast<float>(ctx_.model.bounceState()));
        k.add(static_cast<float>(hoverChip_));
        k.add(touch_.held() ? 1.0f : 0.0f);
        k.add(static_cast<float>(touch_.chord()));
        k.add(static_cast<float>(ctx_.auditionNote));
        k.add(static_cast<float>(bars_));
        const float keyNow = k.asFloat();
        if (keyNow != drawnKey_ || snap.active) {
            drawnKey_ = keyNow;
            for (auto& spot : chipSpots_)
                if (spot)
                    spot->sync();
            redraw();
        }
    }

    float px(float size) const { return ctx_.px(size); }
    float startX() const { return px(32); }
    float endX() const { return width() - px(370); }
    float lineX(float ratio) const {
        return startX() + (endX() - startX()) * std::clamp(std::log2(std::max(1.f, ratio)) / 9.f, 0.f, 1.f);
    }
    bool inField(float x, float y) const {
        return x >= px(8) && x <= endX() + px(18) && y >= px(38) && y < height() - px(24);
    }
    void halo(visage::Canvas& c, float x, float y, float w, float h, unsigned colour, float intensity) const {
        c.setColor(visage::Brush::radial(visage::Gradient(withAlpha(colour, intensity), withAlpha(colour, 0.f)), {x, y},
                                         w, h));
        c.rectangle(std::max(0.f, x - w), std::max(0.f, y - h), std::min(width(), x + w) - std::max(0.f, x - w),
                    std::min(height(), y + h) - std::max(0.f, y - h));
    }
    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& snap = ctx_.model.visuals();
        const auto& q = ctx_.model.playedParams();
        const auto map = ctx_.model.image();
        const bool playing = snap.activeVoices > 0 && snap.fundamentalHz > 0;
        const auto frame = ctx_.field(q);
        const float w = width(), h = height(), floor = h - px(43), span = endX() - startX();
        canvas.setColor(visage::Brush::vertical(visage::Gradient(0xff121119u, 0xff0b0a10u)));
        canvas.roundedRectangle(0, 0, w, h, px(8));
        const float lens = startX() + span * q[Id::prism];
        const float horizon = floor - px(16) - px(212) * q[Id::advection];
        halo(canvas, lens, horizon, px(360), px(204), 0xff8651ff, .19f);
        halo(canvas, startX() + .59f * span, floor, px(470), px(200), 0xff5362e8, .18f);
        vline(canvas, w - px(345), px(46), h - px(62), 1, t.inkA(.1f));
        caps(canvas, ctx_, "SPECTRAL FIELD", px(19), px(10), px(14), .9f, 9.4f, visage::Font::kLeft, 0, violet());
        const auto status = ctx_.model.importStatus();
        const auto sourceLabel = ctx_.model.dropping() ? "Release to import"
                                 : !status.empty()     ? status
                                 : map                 ? map->name
                                                       : "Drop WAV or PNG";
        text(canvas, ctx_, hba::kit::fitText(ctx_, sourceLabel, px(455), 11.f), px(161), px(6), px(455), px(22), 11.f,
             status.empty() ? .64f : 1.f);
        tabular(canvas, ctx_,
                std::string(playing ? "" : "Preview  ") + hba::kit::noteName(frame.fundamentalHz) + "    " +
                    std::to_string(static_cast<int>(std::round(frame.fundamentalHz))) + " Hz",
                px(625), px(7), px(20), 11, .76f, Weight::medium, visage::Font::kRight, px(190));
        hline(canvas, px(16), px(35), w - px(32), 1, t.inkA(.075f));
        for (int i = 0; i <= 9; ++i) {
            const float x = lineX(static_cast<float>(1 << i));
            vline(canvas, x, px(56), floor - px(56), 1, t.inkA(.062f));
            tabular(canvas, ctx_, "H" + std::to_string(1 << i), x - px(21), floor + px(5), px(17), 9.f,
                    i == 0 ? .95f : .5f, Weight::medium, visage::Font::kCenter, px(42), i == 0 ? ice() : t.ink);
        }
        for (int i = 0; i < 4; ++i)
            hline(canvas, startX(), floor - px(58) * static_cast<float>(i), span, 1, t.inkA(i == 0 ? .18f : .045f));
        // Each ray leaves the unbent harmonic and lands at its played frequency. The tip is its gain in dB.
        for (std::size_t n = frame.count; n > 0; --n) {
            const auto i = n - 1;
            const float a = frame.harmonics[i];
            if (a < .0001f)
                continue;
            const float power = std::clamp((20.f * std::log10(a) + 80.f) / 86.f, 0.f, 1.f);
            const float base = lineX(static_cast<float>(n)), tip = lineX(frame.frequencyHz[i] / frame.fundamentalHz);
            const bool hot = static_cast<int>(i) == probe_;
            const float high = floor - px(239) * power;
            const float u = (base - startX()) / span;
            const unsigned color = hot ? t.ink : i == 0 ? ice() : lerpArgb(0xffe092ffu, 0xff64caffu, u);
            const float bend = i == 0 ? 0.f : (lens - base) * (.11f + .30f * q[Id::advection]) * power;
            const float radius = px(hot ? 4.f : 1.f + 2.4f * power);
            const float intensity = .32f + .68f * std::sqrt(power);
            float x = base, y = floor;
            const int steps = i == 0 ? 1 : 14;
            for (int j = 1; j <= steps; ++j) {
                const float r = static_cast<float>(j) / static_cast<float>(steps);
                const float nx = lerp(base, tip, r) + 4.f * r * (1.f - r) * bend;
                const float ny = lerp(floor, high, r);
                const float light = intensity * (.26f + .70f * r);
                if (power > .28f) {
                    canvas.setColor(withAlpha(color, .083f * light));
                    canvas.segment(x, y, nx, ny, px(8 + q[Id::breath] * 12), true);
                }
                canvas.setColor(withAlpha(color, hot ? 1.f : light));
                canvas.segment(x, y, nx, ny, px(i == 0 || hot ? 2.f : .84f + .52f * power), true);
                x = nx;
                y = ny;
            }
            if (power > .36f)
                halo(canvas, x, y, px(13), px(15), color, .44f * power);
            canvas.setColor(withAlpha(lerpArgb(color, t.ink, power), intensity));
            canvas.circle(x - radius * .5f, y - radius * .5f, radius);
        }
        hline(canvas, startX(), horizon, span, 1, t.accentA(.16f));
        halo(canvas, lens, horizon, px(26), px(26), violet(), .52f);
        canvas.setColor(t.inkA(.75f));
        canvas.ring(lens - px(7), horizon - px(7), px(14), px(1.2f));
        canvas.setColor(t.ink);
        canvas.circle(lens - px(2.4f), horizon - px(2.4f), px(4.8f));
        const auto right = w - px(324);
        caps(canvas, ctx_, "PRISM   ×   ADVECTION", right, px(53), px(15), .86f, 10, visage::Font::kLeft, 0, violet());
        std::string desc = "Drag across for prism, up for flow";
        if (probe_ >= 0 && static_cast<std::size_t>(probe_) < frame.count) {
            const auto i = static_cast<std::size_t>(probe_);
            char value[96];
            std::snprintf(value, sizeof(value), "H%d     %.1f Hz     %+.1f dB", probe_ + 1,
                          double(frame.frequencyHz[i]),
                          20. * std::log10(std::max(.000001, double(frame.harmonics[i]))));
            desc = value;
        }
        tabular(canvas, ctx_, desc, right, px(71), px(16), 11.f, .69f);
        if (ctx_.model.dropping()) {
            canvas.setColor(t.accentA(.14f));
            canvas.roundedRectangle(0, 0, w, h, px(8));
        }
        canvas.setColor(ctx_.model.dropping() ? t.accent : t.inkA(.10f));
        canvas.roundedRectangleBorder(0, 0, w, h, px(8), px(1));
        layoutChips();
        const bool touchOn = touch_.enabled();
        const auto bState = ctx_.model.bounceState();

        for (int ci = 0; ci < static_cast<int>(chips_.size()); ++ci) {
            const auto& c = chips_[static_cast<std::size_t>(ci)];
            bool active = false;
            unsigned activeCol = t.accent;
            std::string label = c.label;
            if (ci == 0) {
                active = touchOn;
                label = touchOn ? "TOUCH ON" : "TOUCH OFF";
            } else if (ci == 1) {
                active = touch_.held();
                activeCol = ice();
            } else if (ci == 2) {
                if (bState == BounceState::rendering) {
                    label = "BOUNCING…";
                    active = true;
                } else if (bState == BounceState::failed) {
                    label = "RETRY WAV";
                } else if (bState == BounceState::ready) {
                    label = "DRAG WAV ↗";
                    active = true;
                    activeCol = violet();
                }
            }
            if (ci == pitchChip)
                label = hba::core::midiNoteName(ctx_.auditionNote);
            if (ci == chordChip)
                label = chordLabels[static_cast<std::size_t>(touch_.chord())];
            if (ci == barsChip)
                label = lengthLabel();
            const bool selector = ci >= pitchChip;
            const bool hov = (hoverChip_ == ci);
            const unsigned bg =
                active ? hba::ui::colour::withAlpha(activeCol, 0.22f) : (hov ? t.inkA(0.11f) : t.inkA(0.045f));
            const unsigned bd = active ? hba::ui::colour::withAlpha(activeCol, 0.60f) : t.inkA(hov ? 0.22f : 0.10f);
            canvas.setColor(bg);
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(bd);
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), ctx_.px(1.0f));
            if (selector) {
                const float cx = c.x + c.w - px(10), cy = c.y + c.h * .5f;
                canvas.setColor(t.inkA(hov ? .96f : .6f));
                canvas.segment(cx - px(3), cy - px(1), cx, cy + px(2), px(1.f), true);
                canvas.segment(cx, cy + px(2), cx + px(3), cy - px(1), px(1.f), true);
                tabular(canvas, ctx_, label, c.x, c.y, c.h, 10.f, .92f, Weight::medium, visage::Font::kCenter,
                        c.w - px(13));
                continue;
            }
            caps(canvas, ctx_, label, c.x, c.y + ctx_.px(5.0f), ctx_.px(10.0f), active ? 0.98f : (hov ? 0.88f : 0.62f),
                 8.0f, visage::Font::kCenter, c.w, active ? activeCol : t.ink);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverChip_ = chipAt(e.position.x, e.position.y);
        hover_ = inField(e.position.x, e.position.y);
        probe_ = -1;
        if (hover_) {
            const float u = std::clamp((e.position.x - startX()) / (endX() - startX()), 0.f, 1.f);
            probe_ = static_cast<int>(std::round(std::exp2(9.f * u))) - 1;
        }
        if (hoverChip_ == 0) {
            ctx_.hoverTip(
                *this, static_cast<int>(ParamId::touchPlay),
                "A press on the field plays the chord when Touch Play is on. Shift-click or the wheel picks it "
                "(Note / m7 / M7 / 9th).");
        } else if (hoverChip_ == 1) {
            ctx_.hoverTip(*this, -1,
                          "Click to hold or release the audition chord hands-free while sculpting, whatever Touch "
                          "Play says. Shift-click or the wheel picks the chord.");
        } else if (hoverChip_ == pitchChip) {
            ctx_.hoverTip(*this, -1,
                          "Set the root for Touch, Hold and WAV. Scroll by semitones or Shift-scroll by octaves. "
                          "Middle C is C4.");
        } else if (hoverChip_ == chordChip) {
            ctx_.hoverTip(*this, -1, "Choose what Hold, Touch and WAV play.");
        } else if (hoverChip_ == barsChip) {
            ctx_.hoverTip(*this, -1,
                          "Choose how many bars WAV plays before release, using the host tempo and meter. Up to 120 "
                          "seconds before release.");
        } else if (hoverChip_ == 2) {
            if (ctx_.model.bounceState() == BounceState::idle)
                ctx_.model.prepareWavBounce(false);
            ctx_.hoverTip(*this, -1, "Drag a stereo WAV with up to 30 seconds of release. Click to render again.");
        } else if (hover_) {
            ctx_.hoverTip(*this, static_cast<int>(Id::prism),
                          "Drag right to disperse the overtones and up to push the spectrum forward. "
                          "Double-click resets both. Right-click for Prism, Shift-right-click for Advection.");
        } else
            ctx_.leaveTip(*this);
    }

    void mouseExit(const visage::MouseEvent&) override {
        hoverChip_ = -1;
        probe_ = -1;
        hover_ = false;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (drag_ || wavPressed_)
            return;
        ctx_.hideTip();
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip >= 0) {
            if (chip == 0 || chip == 1) {
                touch_.chipDown(chip == 0 ? TouchChip::play : TouchChip::hold, e, ctx_, *this);
                return;
            }
            if (!e.isLeftButton())
                return;
            if (chip == 2) {
                wavPressed_ = true;
                wavDragged_ = false;
                wavPressAt_ = e.position;
                if (ctx_.model.bounceState() == BounceState::idle || ctx_.model.bounceState() == BounceState::failed)
                    ctx_.model.prepareWavBounce(false);
                redraw();
                return;
            }
            activateChip(chip);
            return;
        }

        if (!inField(e.position.x, e.position.y))
            return;
        if (e.isRightButton()) {
            hba::kit::showControlMenu(ctx_, *this, static_cast<int>(e.isShiftDown() ? Id::advection : Id::prism),
                                      e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        drag_ = true;
        const auto a = Id::prism, b = Id::advection;
        ctx_.settle(a);
        ctx_.settle(b);
        if (e.repeat_click_count >= 2) {
            ctx_.model.beginPair(a, b);
            ctx_.model.set(a, spec(a).def);
            ctx_.model.set(b, spec(b).def);
            ctx_.model.endPair(a, b);
            drag_ = false;
            return;
        }
        start_ = e.position;
        startX_ = ctx_.model.get(a);
        startY_ = ctx_.model.get(b);
        fine_ = e.isShiftDown();
        touch_.press();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (wavPressed_) {
            if (!wavDragged_ && ctx_.model.bounceState() == BounceState::ready &&
                std::hypot(e.position.x - wavPressAt_.x, e.position.y - wavPressAt_.y) >= ctx_.px(5.0f)) {
                wavDragged_ = true;
                wavPressed_ = false;
                redraw();
#if defined(__linux__)
                hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
                ctx_.model.startWavDrag();
            }
            return;
        }
        if (!drag_)
            return;
        const float scale = px(fine_ ? 5.f : 1.f);
        const float dx = (e.position.x - start_.x) / scale;
        const float dy = (start_.y - e.position.y) / scale;
        const auto a = Id::prism, b = Id::advection;
        const auto change = [this](Id id, float value, bool& open) {
            const float next = clampValue(spec(id), value);
            if (!open) {
                if (next == ctx_.model.get(id))
                    return;
                if (xOpen_ || yOpen_)
                    ctx_.model.beginJoined(id);
                else
                    ctx_.model.begin(id);
                open = true;
            }
            ctx_.model.set(id, next);
        };
        if (xOpen_ || std::abs(dx) > 2.f)
            change(a, startX_ + dx / ((endX() - startX()) / px(1)), xOpen_);
        if (yOpen_ || std::abs(dy) > 2.f)
            change(b, startY_ + dy / 212.f, yOpen_);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        touch_.mouseUp(e);
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (wavPressed_) {
            const bool click = !wavDragged_ && !e.isCancelled() && chipAt(e.position.x, e.position.y) == 2;
            wavPressed_ = false;
            wavDragged_ = false;
            if (click)
                ctx_.model.prepareWavBounce(true);
            redraw();
            return;
        }
        endDrag();
    }

    void endDrag() {
        if (!drag_)
            return;
        if (xOpen_)
            ctx_.model.end(Id::prism);
        if (yOpen_)
            ctx_.model.end(Id::advection);
        xOpen_ = yOpen_ = false;
        drag_ = false;
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (drag_ || wavPressed_)
            return true;
        if (std::abs(e.wheel_delta_y) < 1.e-5f)
            return false;
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip == pitchChip) {
            pitchWheel_ += e.wheel_delta_y;
            const int steps = static_cast<int>(std::trunc(pitchWheel_));
            pitchWheel_ -= static_cast<float>(steps);
            if (steps)
                setRoot(e.isShiftDown() ? 12 * std::clamp(ctx_.auditionNote / 12 + steps, 2, 5) + ctx_.auditionNote % 12
                                        : ctx_.auditionNote + steps);
            return true;
        }
        if (chip == 0 || chip == 1 || chip == chordChip) {
            if (touch_.wheel(e.wheel_delta_y))
                redraw();
            return true;
        }
        if (!inField(e.position.x, e.position.y))
            return false;
        const auto id = e.isShiftDown() ? Id::advection : Id::prism;
        const float delta = (e.wheel_delta_y > 0 ? 1.f : -1.f) * .05f;
        ctx_.settle(id);
        ctx_.model.beginNudge(id);
        ctx_.model.set(id, clampValue(spec(id), ctx_.model.get(id) + delta));
        ctx_.model.end(id);
        return true;
    }

  private:
    struct Chip {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        const char* label = "";
    };

    void layoutChips() {
        const float ch = ctx_.px(20.0f);
        const float cy = ctx_.px(7.0f);
        const float gap = ctx_.px(5.0f);
        float rx = width() - ctx_.px(10.0f);
        const float wWav = ctx_.px(68.0f);
        const float wHold = ctx_.px(44.0f);
        const float wPlay = ctx_.px(80.0f);
        rx -= wWav;
        chips_[2] = {rx, cy, wWav, ch, "WAV"};
        rx -= (gap + wHold);
        chips_[1] = {rx, cy, wHold, ch, "HOLD"};
        rx -= (gap + wPlay);
        chips_[0] = {rx, cy, wPlay, ch, "PLAY"};
        for (int i = barsChip; i >= pitchChip; --i) {
            const float w = px(i == chordChip ? 62.f : (i == barsChip ? 57.f : 47.f));
            rx -= gap + w;
            chips_[static_cast<std::size_t>(i)] = {rx, cy, w, ch};
        }
    }

    static constexpr int pitchChip = 3, chordChip = 4, barsChip = 5;
    static constexpr std::array chordNames{"Single note", "Minor 7", "Major 7", "Open 9"};
    static constexpr std::array chordLabels{"Note", "Min 7", "Maj 7", "Open 9"};
    std::string lengthLabel() const { return std::to_string(bars_) + (bars_ == 1 ? " bar" : " bars"); }
    void updateSelection() { ctx_.model.selectAudition({ctx_.auditionNote, touch_.chord(), bars_}); }
    void setRoot(int note) {
        // All four notes of the open ninth must fit the audition engine's 24…96 range.
        const auto next = std::clamp(note, 24, 71);
        if (next == ctx_.auditionNote)
            return;
        ctx_.auditionNote = next;
        if (touch_.sounding())
            ctx_.model.setTouchPlay(true, ctx_.auditionNote, touch_.chord());
        updateSelection();
        redraw();
    }
    void auditionMenu(int chip) {
        visage::PopupMenu menu;
        if (chip == pitchChip) {
            pitchWheel_ = 0;
            for (int i = 0; i < 12; ++i) {
                const int note = (ctx_.auditionNote / 12) * 12 + i;
                menu.addOption(note, hba::core::midiNoteName(note)).select(ctx_.auditionNote == note);
            }
            menu.addBreak();
            for (int i = 1; i <= 4; ++i)
                menu.addOption(100 + i, "Octave " + std::to_string(i)).select(i == ctx_.auditionNote / 12 - 1);
        } else if (chip == chordChip) {
            for (int i = 0; i < touch_.chords(); ++i)
                menu.addOption(i, chordNames[static_cast<std::size_t>(i)]).select(i == touch_.chord());
        } else {
            for (int bars : {1, 2, 4})
                menu.addOption(bars, std::to_string(bars) + (bars == 1 ? " bar" : " bars")).select(bars == bars_);
        }
        menu.onSelection() = [this, chip](int index) {
            if (chip == pitchChip)
                setRoot(index >= 100 ? 12 * (index - 99) + ctx_.auditionNote % 12 : index);
            else if (chip == chordChip)
                touch_.stepChord(index - touch_.chord());
            else
                bars_ = index;
            updateSelection();
            redraw();
        };
        ctx_.showMenu(menu, *chipSpots_[static_cast<std::size_t>(chip)]);
    }
    void activateChip(int chip) {
        if (chip == 0) {
            touch_.togglePlay();
            redraw();
        } else if (chip == 1) {
            touch_.toggleHold();
            redraw();
        } else if (chip >= pitchChip) {
            auditionMenu(chip);
        } else if (chip == 2) {
            ctx_.model.prepareWavBounce(true);
        }
    }

    int chipAt(float x, float y) {
        layoutChips();
        for (int i = 0; i < static_cast<int>(chips_.size()); ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (x >= c.x && x <= c.x + c.w && y >= c.y && y <= c.y + c.h)
                return i;
        }
        return -1;
    }

    int probe_ = -1;
    ImagePtr image_;
    std::string status_;
    visage::Point start_{};
    bool drag_ = false, hover_ = false;
    float startX_ = 0, startY_ = 0;
    bool fine_ = false, xOpen_ = false, yOpen_ = false;
    Context& ctx_;
    int bars_ = 1;
    float pitchWheel_ = 0;
    hba::kit::TouchAudition touch_;
    std::array<Chip, 6> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 6> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    int hoverChip_ = -1;
    bool wavPressed_ = false;
    bool wavDragged_ = false;
    visage::Point wavPressAt_{};
    float drawnKey_ = -1.0f;
};

class StationStrip final : public visage::Frame, public Live {
  public:
    explicit StationStrip(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr const char* kNames[kStationCount] = {"Flow",      "Source",  "Filter", "Vowel",
                                                              "Envelopes", "Voicing", "Space"};
        for (int i = 0; i < kStationCount; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    const bool active = (static_cast<int>(ctx_.focus) == i);
                    return std::string(kNames[i]) + " deck" + (active ? ", open" : "");
                },
                [this, i]() {
                    ctx_.setFocus(static_cast<Focus>(i));
                    redraw();
                });
            spot->setRow(&tabRow_);
            tabRow_.push_back(spot.get());
            addChild(spot.get());
            tabSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
    }
    ~StationStrip() override {
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        layoutTabs();
        const float h = height();
        for (std::size_t i = 0; i < tabSpots_.size(); ++i) {
            const auto& tab = tabs_[i];
            if (tabSpots_[i])
                tabSpots_[i]->setBounds(tab.x, ctx_.px(2.0f), tab.w, h - ctx_.px(4.0f));
        }
    }

    void tick() override {
        Key k;
        k.add(static_cast<float>(ctx_.focus));
        k.add(static_cast<float>(hovered_));
        for (auto id : summaries)
            k.add(ctx_.model.get(id));
        const float now = k.asFloat();
        if (now != drawnKey_) {
            drawnKey_ = now;
            for (auto& spot : tabSpots_)
                if (spot)
                    spot->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float h = height();
        layoutTabs();
        for (int i = 0; i < kStationCount; ++i) {
            const auto& tab = tabs_[static_cast<std::size_t>(i)];
            const bool active = (static_cast<int>(ctx_.focus) == i);
            const bool hov = (hovered_ == i);
            const std::string sub = summaryFor(i);
            const unsigned accent = t.accent;
            if (active || hov) {
                canvas.setColor(active ? hba::ui::colour::withAlpha(accent, 0.12f) : t.inkA(0.05f));
                canvas.roundedRectangle(tab.x, ctx_.px(2.0f), tab.w, h - ctx_.px(4.0f), ctx_.px(5.0f));
            }
            caps(canvas, ctx_, tab.title, tab.x + ctx_.px(8.0f), ctx_.px(7.5f), ctx_.px(10.0f),
                 active ? 0.98f : (hov ? 0.85f : 0.60f), 8.6f, visage::Font::kLeft, 0.0f, active ? accent : t.ink);
            text(canvas, ctx_, sub, tab.x + ctx_.px(8.0f), ctx_.px(19.0f), tab.w - ctx_.px(12.0f), ctx_.px(13.0f), 9.5f,
                 active ? 0.78f : 0.42f);
            if (active) {
                canvas.setColor(accent);
                canvas.rectangle(tab.x + ctx_.px(6.0f), h - ctx_.px(2.5f), tab.w - ctx_.px(12.0f), ctx_.px(2.0f));
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hovered_ = tabAt(e.position.x);
        if (hovered_ >= 0)
            ctx_.hoverTip(*this, -1,
                          "Click to open the " + std::string(tabs_[static_cast<std::size_t>(hovered_)].title) +
                              " deck page.");
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = -1;
        ctx_.leaveTip(*this);
    }
    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        const int idx = tabAt(e.position.x);
        if (e.isLeftButton() && idx >= 0 && idx < kStationCount) {
            ctx_.setFocus(static_cast<Focus>(idx));
            redraw();
        }
    }

  private:
    struct Tab {
        float x = 0.0f, w = 0.0f;
        const char* title = "";
    };

    void layoutTabs() {
        const float w = width();
        const float gap = ctx_.px(5.0f);
        const float tabW = (w - static_cast<float>(kStationCount - 1) * gap) / static_cast<float>(kStationCount);
        static constexpr const char* kTitles[kStationCount] = {"FLOW", "SOURCE", "FILTER", "VOWEL",
                                                               "ENV",  "VOICE",  "SPACE"};
        float x = 0.0f;
        for (int i = 0; i < kStationCount; ++i) {
            tabs_[static_cast<std::size_t>(i)] = {x, tabW, kTitles[i]};
            x += tabW + gap;
        }
    }

    int tabAt(float px) {
        layoutTabs();
        for (int i = 0; i < kStationCount; ++i)
            if (px >= tabs_[static_cast<std::size_t>(i)].x &&
                px <= tabs_[static_cast<std::size_t>(i)].x + tabs_[static_cast<std::size_t>(i)].w)
                return i;
        return -1;
    }

    static constexpr std::array summaries{Id::advection,  Id::shape,     Id::cutoff, Id::formantMix,
                                          Id::ampRelease, Id::voiceMode, Id::echoMix};
    std::string summaryFor(int i) const {
        const auto id = summaries[static_cast<std::size_t>(i)];
        return ctx_.model.format(id, ctx_.model.get(id));
    }

    Context& ctx_;
    std::array<Tab, kStationCount> tabs_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, kStationCount> tabSpots_{};
    std::vector<hba::kit::Hotspot*> tabRow_{};
    int hovered_ = -1;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// STAGE CONTAINER PANEL
// ============================================================================
class StagePanel final : public Panel {
  public:
    explicit StagePanel(Context& ctx)
        : Panel(ctx), field_(add<HarmonicField>(ctx)), strip_(add<StationStrip>(ctx)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::fltEnv), static_cast<int>(ModSource::modEnv),
                                    static_cast<int>(ModSource::vel), static_cast<int>(ModSource::key),
                                    static_cast<int>(ModSource::wheel), static_cast<int>(ModSource::pressure),
                                    static_cast<int>(ModSource::slide), hba::kit::kNoSource})) {
        constexpr std::array ids{Id::prism,  Id::advection, Id::breath, Id::formantMix,
                                 Id::cutoff, Id::subLevel,  Id::width,  Id::outputGain};
        constexpr std::array names{"PRISM", "ADVECTION", "BREATH", "VOWEL MIX", "CUTOFF", "ANCHOR", "WIDTH", "OUTPUT"};
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto id = static_cast<int>(ids[i]);
            auto& tape = add<hba::kit::Tape>(ctx, id, names[i]);
            tape.setCompact(true);
            tape.setLive([&model = ctx.model, id] { return model.played(id); });
            tone_[i] = &tape;
        }
    }

    void resized() override {
        field_.setBounds(px(24), px(12), px(1232), px(346));
        for (std::size_t i = 0; i < tone_.size(); ++i)
            tone_[i]->setBounds(px(i % 2 == 0 ? 928 : 1096), px(116.f + static_cast<float>(i / 2) * 58.f), px(142),
                                px(46));
        const float sw = std::min(px(590.0f), sources_.contentWidth());
        strip_.setBounds(px(24.0f), px(366.0f), std::min(px(707.f), px(1218.f) - sw), px(38.0f));
        sources_.setBounds(px(1256.0f) - sw, px(373.0f), sw, px(26.0f));
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    std::array<hba::kit::Tape*, 8> tone_{};
    HarmonicField& field_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace so::ui
