// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kymogram's stage: the caliper over the source (its window, playheads and slices, dragged to set Start, Loop
// Length and Clock; a dropped audio file loads), the z-plane's pole map and response, the converter's steps, the
// stereo field and voices, the station tabs and the source strip.
#include "drawn.h"
#include "panels.h"

#include <hba/host/audio_files.h>
#include <hba/kit/controls.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/touch.h>
#include <hba/kit/play.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace vn::ui {

namespace {

using hba::ui::colour::lerpArgb;
using hba::ui::colour::withAlpha;

constexpr float kLowHz = 20.0f;
constexpr float kHighHz = 20000.0f;
constexpr int kChordCount = 4;
constexpr std::array<const char*, kChordCount> kChordNames{"Note", "Min 7", "Maj 7", "9th"};
constexpr int kAuditionNote = 60;

float hzUnit(float hz) {
    return std::clamp(std::log(std::clamp(hz, kLowHz, kHighHz) / kLowHz) / std::log(kHighHz / kLowHz), 0.0f, 1.0f);
}

// ============================================================================
// The caliper: the source with its window, playheads and slices.
// ============================================================================
class Caliper final : public visage::Frame, public Live {
  public:
    explicit Caliper(Context& ctx)
        : ctx_(ctx),
          touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = kChordCount, .chord = 1},
                 [this](bool on, int chord) { ctx_.model.setTouchPlay(on, auditionNote(), chordFor(chord)); }) {
        ctx_.live.push_back(this);
        for (int i = 0; i < kChipCount; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_, [this, i] { return chipName(i); }, [this, i] { pressChip(i, true); });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
        wav_ = std::make_unique<hba::kit::DragOut>(
            ctx_, "WAV",
            [this] {
                hba::kit::DragOut::Status s;
                const auto state = ctx_.model.bounceState();
                s.ready = state == BounceState::ready;
                s.working = state == BounceState::rendering;
                s.failed = state == BounceState::failed;
                s.detail = s.ready ? "Drag out" : (s.working ? "Rendering" : "Render");
                return s;
            },
            [this] { ctx_.model.prepareWavBounce(true); }, [this] { ctx_.model.startWavDrag(); });
        addChild(wav_.get());
    }

    ~Caliper() override {
        endDrag();
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        layoutChips();
        for (std::size_t i = 0; i < chipSpots_.size(); ++i)
            chipSpots_[i]->setBounds(chips_[i].x, chips_[i].y, chips_[i].w, chips_[i].h);
        wav_->setBounds(width() - ctx_.px(170.0f), height() - ctx_.px(38.0f), ctx_.px(158.0f), ctx_.px(28.0f));
    }

    void tick() override {
        touch_.sync();
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        for (ParamId id : {ParamId::source, ParamId::engine, ParamId::playMode, ParamId::start, ParamId::loopLength,
                           ParamId::loopXfade, ParamId::direction, ParamId::freeze, ParamId::dacClock, ParamId::bits,
                           ParamId::muLaw, ParamId::interp, ParamId::touchPlay})
            k.add(ctx_.model.get(id));
        k.add(static_cast<float>(snap.userGeneration));
        k.add(static_cast<float>(hover_ + 3 * hoverChip_ + 101 * slice()));
        k.add(static_cast<float>(touch_.chord() + 7 * (touch_.held() ? 1 : 0)));
        k(ctx_.model.sampleDropName())(ctx_.model.sampleNote());
        const float now = k.asFloat();
        if (now != drawnKey_ || snap.active || lit_) {
            lit_ = snap.active;
            drawnKey_ = now;
            for (auto& spot : chipSpots_)
                spot->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float w = width(), h = height();
        const Params played = ctx_.model.playedParams();
        const auto& snap = ctx_.model.visuals();
        const int sourceIndex = played.choice(ParamId::source);
        const SampleData* s = ctx_.model.sourceData(sourceIndex);
        const auto mode = static_cast<PlayMode>(played.choice(ParamId::playMode));

        canvas.setColor(0xff0b0c11u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, ctx_.px(8.0f));

        // Header: the source and how it plays, and the converter.
        const std::string name =
            s != nullptr ? (s->user ? s->name : std::string(choices::source[static_cast<std::size_t>(sourceIndex)]))
                         : std::string("User sample  \xc2\xb7  drop a file or Load");
        caps(canvas, ctx_, hba::kit::fitCaps(ctx_, name, ctx_.px(300.0f), 9.6f), ctx_.px(14.0f), ctx_.px(10.0f),
             ctx_.px(12.0f), 0.95f, 9.6f, visage::Font::kLeft, ctx_.px(300.0f), sapphireLight());
        caps(canvas, ctx_, headerDetail(s, played), ctx_.px(14.0f), ctx_.px(24.0f), ctx_.px(10.0f), 0.46f, 8.0f);
        caps(canvas, ctx_, converterReadout(played), w - ctx_.px(334.0f), ctx_.px(10.0f), ctx_.px(12.0f), 0.86f, 9.0f,
             visage::Font::kRight, ctx_.px(320.0f), vfdLight());
        caps(canvas, ctx_, std::string(choices::recon[static_cast<std::size_t>(played.choice(ParamId::recon))]),
             w - ctx_.px(334.0f), ctx_.px(24.0f), ctx_.px(10.0f), 0.44f, 8.0f, visage::Font::kRight, ctx_.px(320.0f));

        const Plot pl = plot();
        canvas.setColor(0xff08090du);
        canvas.roundedRectangle(pl.x, pl.y, pl.w, pl.h, ctx_.px(4.0f));
        hline(canvas, pl.x, pl.y + pl.h * 0.5f, pl.w, ctx_.px(1.0f), t.inkA(0.06f));

        if (const auto file = ctx_.model.sampleDropName(); !file.empty()) {
            canvas.setColor(withAlpha(sapphireLight(), 0.10f));
            canvas.roundedRectangle(pl.x, pl.y, pl.w, pl.h, ctx_.px(4.0f));
            canvas.setColor(withAlpha(sapphireLight(), 0.85f));
            canvas.roundedRectangleBorder(pl.x, pl.y, pl.w, pl.h, ctx_.px(4.0f), ctx_.px(1.5f));
            const float y = pl.y + pl.h * 0.5f;
            caps(canvas, ctx_,
                 "Load source file  ·  up to " + std::to_string(static_cast<int>(kMaxImportSeconds)) + " s", pl.x,
                 y - ctx_.px(24.0f), ctx_.px(16.0f), 1.0f, 10.0f, visage::Font::kCenter, pl.w, sapphireLight());
            text(canvas, ctx_, hba::kit::fitText(ctx_, file, pl.w - ctx_.px(24.0f), 14.0f), pl.x, y, pl.w,
                 ctx_.px(22.0f), 14.0f, 0.95f, Weight::regular, visage::Font::kCenter);
        } else if (s == nullptr) {
            caps(canvas, ctx_, "Drop an audio file here, or press Load", pl.x, pl.y + pl.h * 0.5f - ctx_.px(8.0f),
                 ctx_.px(14.0f), 0.55f, 10.0f, visage::Font::kCenter, pl.w);
        } else if (scansFrames(s, played)) {
            drawLouvres(canvas, pl, *s, played, snap);
        } else {
            drawSource(canvas, pl, *s, played, snap, mode);
        }

        drawChips(canvas);
        std::string note = ctx_.model.sampleNote();
        if (!note.empty()) {
            // The name is already above the waveform. Leave space for duration, pitch and slices.
            if (s && s->user && note.starts_with(s->name + "  ·  "))
                note.erase(0, s->name.size() + std::string_view("  ·  ").size());
            const float x = chips_.back().x + chips_.back().w + ctx_.px(14.0f);
            const float room = std::max(10.0f, w - ctx_.px(184.0f) - x);
            text(canvas, ctx_, hba::kit::fitText(ctx_, note, room, 10.0f), x, h - ctx_.px(31.0f), room, ctx_.px(14.0f),
                 10.0f, 0.65f);
        }

        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, ctx_.px(8.0f), ctx_.px(1.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverChip_ = chipAt(e.position);
        hover_ = hoverChip_ >= 0 ? kNone : partAt(e.position);
        if (hoverChip_ >= 0) {
            ctx_.hoverTip(*this, hoverChip_ == kChipPlay ? static_cast<int>(ParamId::touchPlay) : -1,
                          chipTip(hoverChip_));
            return;
        }
        switch (hover_) {
        case kSlicePill:
            ctx_.hoverTip(*this, -1, "Press to play this slice; its key is shown under it.");
            break;
        case kLeftJaw:
            ctx_.hoverTip(*this, static_cast<int>(ParamId::start),
                          "Drag the left jaw: Start moves and the window's end stays put.");
            break;
        case kRightJaw:
            ctx_.hoverTip(*this, static_cast<int>(ParamId::loopLength),
                          "Drag the right jaw to set Loop Length, down to 0.02% of the source. Wheel does the same.");
            break;
        default:
            ctx_.hoverTip(*this, static_cast<int>(ParamId::start),
                          "Drag across to move Start, up and down for the converter's Clock. Shift for fine, "
                          "double-click to reset. Drop an audio file here to load it.");
            break;
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hover_ = kNone;
        hoverChip_ = -1;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (drag_ != kNone || pressedChip_ >= 0 || slicePlaying_ >= 0)
            return;
        ctx_.hideTip();
        const int chip = chipAt(e.position);
        if (chip >= 0) {
            if (e.isLeftButton()) {
                pressedChip_ = chip;
                pressChip(chip, false);
            }
            return;
        }
        const int part = partAt(e.position);
        if (e.isRightButton()) {
            const ParamId id = part == kRightJaw ? ParamId::loopLength : ParamId::start;
            hba::kit::showControlMenu(ctx_, *this, static_cast<int>(id), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        if (part == kSlicePill) {
            const int slice = sliceAt(e.position.x);
            if (slice >= 0) {
                ctx_.focusSlice = slice;
                slicePlaying_ = kSliceBaseNote + slice;
                ctx_.model.setTouchPlay(true, slicePlaying_, 0);
            }
            return;
        }
        if (e.repeat_click_count >= 2) {
            ctx_.model.beginPair(ParamId::start, ParamId::loopLength);
            ctx_.model.set(ParamId::start, spec(ParamId::start).def);
            ctx_.model.set(ParamId::loopLength, spec(ParamId::loopLength).def);
            ctx_.model.endPair(ParamId::start, ParamId::loopLength);
            return;
        }
        const Params rest = ctx_.model.restParams();
        const SampleData* s = ctx_.model.sourceData(rest.choice(ParamId::source));
        if (s == nullptr)
            return;
        pressAt_ = e.position;
        start0_ = rest[ParamId::start];
        clock0_ = rest[ParamId::dacClock];
        win0_ = windowOf(s, rest, slice());
        region0_ = regionOf(s, static_cast<PlayMode>(rest.choice(ParamId::playMode)), slice());
        minFrac_ = static_cast<float>(kMinLoopSamples) / static_cast<float>(std::max(s->length, kMinLoopSamples + 1));
        drag_ = scansFrames(s, rest) ? kBody : part;
        if (drag_ == kNone)
            drag_ = kBody;
        axis_ = drag_ == kBody ? 0 : 1;
        if (drag_ == kLeftJaw)
            ctx_.model.beginPair(ParamId::start, ParamId::loopLength);
        else if (drag_ == kRightJaw)
            ctx_.model.begin(ParamId::loopLength);
        touch_.press();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (drag_ == kNone)
            return;
        const float fine = e.isShiftDown() ? 0.2f : 1.0f;
        const Plot pl = plot();
        const float dx = (e.position.x - pressAt_.x) * fine;
        const float dy = (e.position.y - pressAt_.y) * fine;
        if (drag_ == kBody && axis_ == 0) {
            if (std::abs(dx) < ctx_.px(4.0f) && std::abs(dy) < ctx_.px(4.0f))
                return;
            axis_ = std::abs(dx) >= std::abs(dy) ? 1 : 2;
            ctx_.model.begin(axis_ == 1 ? ParamId::start : ParamId::dacClock);
        }
        const float region = std::max(region0_.b - region0_.a, minFrac_);
        if (drag_ == kBody && axis_ == 1) {
            const float travel = std::max(1.0e-4f, region - minFrac_);
            const Params set = ctx_.model.setValues();
            const bool frames = scansFrames(ctx_.model.sourceData(set.choice(ParamId::source)), set);
            const float per = frames ? 1.0f : travel;
            store(ParamId::start, std::clamp(start0_ + dx / pl.w / per, 0.0f, 1.0f));
        } else if (drag_ == kBody && axis_ == 2) {
            const float octaves = -dy / ctx_.px(90.0f);
            store(ParamId::dacClock, std::clamp(clock0_ * std::exp2(octaves), static_cast<float>(dac::kMinClockHz),
                                                static_cast<float>(dac::kMaxClockHz)));
        } else if (drag_ == kRightJaw) {
            const float b = std::clamp(win0_.b + dx / pl.w, win0_.a + minFrac_, region0_.b);
            store(ParamId::loopLength, std::clamp((b - win0_.a) / region, kMinLoopFraction, 1.0f));
        } else if (drag_ == kLeftJaw) {
            const float a = std::clamp(win0_.a + dx / pl.w, region0_.a, win0_.b - minFrac_);
            const float travel = std::max(1.0e-4f, region - minFrac_);
            store(ParamId::start, std::clamp((a - region0_.a) / travel, 0.0f, 1.0f));
            store(ParamId::loopLength, std::clamp((win0_.b - a) / region, kMinLoopFraction, 1.0f));
        }
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        // A cancelled release (the host took focus mid-drag) carries no button, and must still end the gesture.
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (pressedChip_ >= 0) {
            releaseChip(pressedChip_);
            pressedChip_ = -1;
            return;
        }
        if (slicePlaying_ >= 0) {
            // With HOLD on, the slice tapped becomes the held audition (the focused slice) and keeps sounding.
            if (!touch_.held())
                ctx_.model.setTouchPlay(false, slicePlaying_, 0);
            slicePlaying_ = -1;
            return;
        }
        endDrag();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (drag_ != kNone)
            return true;
        const float turn = hba::kit::WheelSteps::notches(e);
        if (turn == 0.0f || chipAt(e.position) >= 0)
            return false;
        const float factor = std::exp2(-turn * (e.isShiftDown() ? 0.05f : 0.25f));
        const float now = ctx_.model.get(ParamId::loopLength);
        ctx_.model.beginNudge(ParamId::loopLength);
        ctx_.model.set(ParamId::loopLength, std::clamp(now * factor, kMinLoopFraction, 1.0f));
        ctx_.model.end(ParamId::loopLength);
        return true;
    }

  private:
    enum Part { kNone = -1, kBody = 0, kLeftJaw = 1, kRightJaw = 2, kSlicePill = 3 };
    enum Chip { kChipPlay, kChipHold, kChipChord, kChipMode, kChipLoad, kChipCount };

    struct Plot {
        float x = 0.0f, y = 0.0f, w = 1.0f, h = 1.0f;
    };
    struct ChipBox {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };

    Plot plot() const {
        const float x = ctx_.px(14.0f), y = ctx_.px(44.0f);
        return {x, y, std::max(32.0f, width() - 2.0f * x), std::max(32.0f, height() - y - ctx_.px(74.0f))};
    }
    float xOf(const Plot& pl, float frac) const { return pl.x + std::clamp(frac, 0.0f, 1.0f) * pl.w; }
    // The band along the plot's top where Slice mode lists its slices.
    float pillTop(const Plot& pl) const { return pl.y + ctx_.px(4.0f); }
    float pillHeight() const { return ctx_.px(15.0f); }

    std::string headerDetail(const SampleData* s, const Params& p) const {
        if (s == nullptr)
            return "Wavescan, Slice and Loop Synth play it once it is loaded";
        const auto mode = static_cast<PlayMode>(p.choice(ParamId::playMode));
        char buf[128];
        const std::string modeName(choices::playMode[static_cast<std::size_t>(mode)]);
        if (scansFrames(s, p)) {
            std::snprintf(
                buf, sizeof buf, "%s  \xc2\xb7  frame %d of %d  \xc2\xb7  %s", modeName.c_str(),
                static_cast<int>(std::lround(p[ParamId::start] * static_cast<float>(kScanFrames - 1))) + 1, kScanFrames,
                std::string(choices::scanMode[static_cast<std::size_t>(p.choice(ParamId::scanMode))]).c_str());
            return buf;
        }
        const Span win = windowOf(s, p, slice());
        const double ms = static_cast<double>(win.b - win.a) * s->seconds() * 1000.0;
        if (mode == PlayMode::slice)
            std::snprintf(buf, sizeof buf, "%s  \xc2\xb7  %d slices from %s  \xc2\xb7  window %.1f ms",
                          modeName.c_str(), std::max(1, s->sliceCount), midiNoteName(kSliceBaseNote).c_str(), ms);
        else if (mode == PlayMode::loopSynth)
            std::snprintf(buf, sizeof buf, "%s  \xc2\xb7  the window is the cycle  \xc2\xb7  %.2f ms", modeName.c_str(),
                          ms);
        else
            std::snprintf(buf, sizeof buf, "%s  \xc2\xb7  %.2f s  \xc2\xb7  root %.1f Hz  \xc2\xb7  window %.0f ms",
                          modeName.c_str(), s->seconds(), s->rootHz, ms);
        return buf;
    }

    void drawSource(visage::Canvas& canvas, const Plot& pl, const SampleData& s, const Params& p,
                    const TelemetrySnapshot& snap, PlayMode mode) {
        const auto& t = ctx_.theme;
        const Span win = windowOf(&s, p, slice());
        const float mid = pl.y + pl.h * 0.5f;
        const float amp = pl.h * 0.44f;
        const float xa = xOf(pl, win.a), xb = xOf(pl, win.b);

        // The window's glass, behind the waveform.
        canvas.setColor(withAlpha(sapphireLight(), 0.08f));
        canvas.rectangle(xa, pl.y, std::max(ctx_.px(1.0f), xb - xa), pl.h);

        // Slices: alternate shading, so each key's stretch reads apart.
        const bool slicing = mode == PlayMode::slice && s.sliceCount > 0;
        if (slicing) {
            for (int i = 0; i < s.sliceCount; ++i) {
                const Span r = regionOf(&s, mode, i);
                if (i % 2 == 1) {
                    canvas.setColor(t.inkA(0.025f));
                    canvas.rectangle(xOf(pl, r.a), pl.y, xOf(pl, r.b) - xOf(pl, r.a), pl.h);
                }
            }
        }

        // The source's overview, one column a pixel: dim outside the window, lit inside. While a voice sounds the
        // lit part is the window it plays (Start Random, velocity and modulation moved), the jaws the one set.
        Span lit = win;
        if (snap.leadVoice >= 0) {
            const auto& lead = snap.voices[static_cast<std::size_t>(snap.leadVoice)];
            if (lead.active && lead.source == p.choice(ParamId::source))
                lit = {lead.windowStart, lead.windowEnd};
        }
        const int cols = std::max(1, static_cast<int>(pl.w / ctx_.px(1.0f)));
        const float colW = pl.w / static_cast<float>(cols);
        for (int c = 0; c < cols; ++c) {
            const int i0 = c * kOverviewPoints / cols;
            const int i1 = std::max(i0 + 1, (c + 1) * kOverviewPoints / cols);
            float lo = 0.0f, hi = 0.0f;
            for (int i = i0; i < i1; ++i) {
                lo = std::min(lo, s.overviewMin[static_cast<std::size_t>(i)]);
                hi = std::max(hi, s.overviewMax[static_cast<std::size_t>(i)]);
            }
            lo = std::clamp(lo, -1.0f, 1.0f);
            hi = std::clamp(hi, -1.0f, 1.0f);
            const float u0 = static_cast<float>(c) / static_cast<float>(cols);
            const float u1 = static_cast<float>(c + 1) / static_cast<float>(cols);
            const bool inside = u1 > lit.a && u0 < lit.b;
            canvas.setColor(inside ? withAlpha(sapphireLight(), 0.86f) : t.inkA(0.24f));
            const float y0 = mid - hi * amp, y1 = mid - lo * amp;
            canvas.rectangle(pl.x + static_cast<float>(c) * colW, y0, std::max(ctx_.px(1.0f), colW * 0.9f),
                             std::max(ctx_.px(1.0f), y1 - y0));
        }

        // The crossfade: where the window's end fades into its start, as the engine plays it.
        const float xf = pl.w * static_cast<float>(seamOf(s, p, slice()).fade / sourceLength(s));
        if (xf > ctx_.px(2.0f)) {
            canvas.setColor(withAlpha(sapphireLight(), 0.16f));
            canvas.triangle(xb - xf, pl.y, xb, pl.y, xb, pl.y + pl.h);
            canvas.setColor(withAlpha(sapphireLight(), 0.55f));
            canvas.segment(xb - xf, pl.y, xb, pl.y + pl.h, ctx_.px(1.0f), true);
        }

        // Slice pills along the top: each slice's number, its key under it.
        if (slicing) {
            const float py = pillTop(pl), ph = pillHeight();
            for (int i = 0; i < s.sliceCount; ++i) {
                const Span r = regionOf(&s, mode, i);
                const float x0 = xOf(pl, r.a);
                vline(canvas, x0, pl.y, pl.h, ctx_.px(1.0f), t.inkA(i == slice() ? 0.42f : 0.16f));
                const float pw = std::min(ctx_.px(24.0f), std::max(ctx_.px(12.0f), xOf(pl, r.b) - x0 - ctx_.px(3.0f)));
                bool sounding = false;
                for (const auto& v : snap.voices)
                    sounding = sounding ||
                               (v.active && v.slice == i && v.ampEnv > 0.02f && v.source == p.choice(ParamId::source));
                const unsigned col = sounding ? sapphireLight() : (i == slice() ? t.inkA(0.85f) : t.inkA(0.45f));
                canvas.setColor(sounding ? withAlpha(sapphireLight(), 0.28f) : t.inkA(i == slice() ? 0.10f : 0.05f));
                canvas.roundedRectangle(x0 + ctx_.px(2.0f), py, pw, ph, ctx_.px(3.0f));
                caps(canvas, ctx_, std::to_string(i + 1), x0 + ctx_.px(2.0f), py + ctx_.px(2.5f), ctx_.px(10.0f), 1.0f,
                     7.6f, visage::Font::kCenter, pw, col);
                if (pw >= ctx_.px(20.0f))
                    caps(canvas, ctx_, midiNoteName(kSliceBaseNote + i), x0 + ctx_.px(2.0f), py + ph + ctx_.px(2.0f),
                         ctx_.px(9.0f), 0.38f, 6.8f, visage::Font::kCenter, pw);
            }
        }

        const Span set = windowOf(&s, ctx_.model.restParams(), slice());
        drawJaws(canvas, pl, xOf(pl, set.a), xOf(pl, set.b), s, set);

        // Each sounding voice's playhead and the window it plays (zero-locked, modulated).
        if (snap.active) {
            for (const auto& v : snap.voices) {
                if (!v.active || v.ampEnv < 0.01f || v.source != p.choice(ParamId::source))
                    continue;
                const float e = std::clamp(v.ampEnv, 0.0f, 1.0f);
                const float vx = xOf(pl, v.playhead);
                canvas.setColor(withAlpha(sapphireLight(), 0.12f * e));
                canvas.rectangle(vx - ctx_.px(5.0f), pl.y, ctx_.px(10.0f), pl.h);
                vline(canvas, vx, pl.y, pl.h, ctx_.px(1.4f), withAlpha(0xffffffffu, 0.35f + 0.6f * e));
                canvas.setColor(withAlpha(0xffffffffu, 0.5f + 0.5f * e));
                canvas.circle(vx - ctx_.px(2.5f), pl.y + pl.h - ctx_.px(6.0f), ctx_.px(5.0f));
                const float wa = xOf(pl, v.windowStart), wb = xOf(pl, v.windowEnd);
                hline(canvas, wa, pl.y + pl.h - ctx_.px(1.5f), std::max(ctx_.px(1.0f), wb - wa), ctx_.px(2.0f),
                      withAlpha(sapphireLight(), 0.4f + 0.5f * e));
            }
        }
    }

    // The caliper's jaws on the window, with the vernier slider's tenths engraved beneath and its reading.
    void drawJaws(visage::Canvas& canvas, const Plot& pl, float xa, float xb, const SampleData& s, const Span& win) {
        const auto& t = ctx_.theme;
        const unsigned lit = sapphireLight();
        const float jawLeft = hover_ == kLeftJaw || drag_ == kLeftJaw ? 1.0f : 0.78f;
        const float jawRight = hover_ == kRightJaw || drag_ == kRightJaw ? 1.0f : 0.78f;
        const float top = pl.y - ctx_.px(6.0f), bottom = pl.y + pl.h + ctx_.px(6.0f);
        vline(canvas, xa, top, bottom - top, ctx_.px(2.0f), withAlpha(lit, jawLeft));
        vline(canvas, xb, top, bottom - top, ctx_.px(2.0f), withAlpha(lit, jawRight));
        canvas.setColor(withAlpha(lit, jawLeft));
        canvas.rectangle(xa, top, ctx_.px(9.0f), ctx_.px(3.0f));
        canvas.setColor(withAlpha(lit, jawRight));
        canvas.rectangle(xb - ctx_.px(9.0f), top, ctx_.px(9.0f), ctx_.px(3.0f));

        // The main scale under the plot: seconds of the source.
        const float scaleY = pl.y + pl.h + ctx_.px(10.0f);
        const double secs = s.seconds();
        const double step = secs > 8.0 ? 1.0 : (secs > 2.0 ? 0.25 : (secs > 0.5 ? 0.1 : 0.01));
        for (int i = 0; static_cast<double>(i) * step <= secs + 1.0e-9; ++i) {
            const float x = xOf(pl, static_cast<float>(static_cast<double>(i) * step / std::max(secs, 1.0e-9)));
            const bool major = i % 5 == 0;
            vline(canvas, x, scaleY, ctx_.px(major ? 6.0f : 3.0f), ctx_.px(1.0f), t.inkA(major ? 0.32f : 0.16f));
        }
        // The slider: the window in tenths, so a short window still reads.
        const float slideY = scaleY + ctx_.px(7.0f);
        for (int i = 0; i <= 10; ++i) {
            const float x = xa + (xb - xa) * static_cast<float>(i) / 10.0f;
            vline(canvas, x, slideY, ctx_.px(i % 5 == 0 ? 6.0f : 3.5f), ctx_.px(1.0f), withAlpha(lit, 0.55f));
        }
        // Where the window starts and how long it is, under the slider, kept inside the plot.
        char buf[64];
        std::snprintf(buf, sizeof buf, "@ %.3f s  \xc2\xb7  %.1f ms", static_cast<double>(win.a) * secs,
                      static_cast<double>(win.b - win.a) * secs * 1000.0);
        const float labelW = ctx_.px(150.0f);
        const float lx = std::clamp(0.5f * (xa + xb) - 0.5f * labelW, pl.x, pl.x + pl.w - labelW);
        caps(canvas, ctx_, buf, lx, slideY + ctx_.px(8.0f), ctx_.px(10.0f), 0.7f, 7.6f, visage::Font::kCenter, labelW,
             lit);
    }

    // A scan table: its frames as louvres in depth, the one Start picks lit in front.
    void drawLouvres(visage::Canvas& canvas, const Plot& pl, const SampleData& s, const Params& p,
                     const TelemetrySnapshot& snap) {
        const auto& t = ctx_.theme;
        const auto& mip = s.mips[0];
        if (mip.size() < static_cast<std::size_t>(kScanFrames * kScanFrameLength))
            return;
        const float framePos = std::clamp(p[ParamId::start], 0.0f, 1.0f) * static_cast<float>(kScanFrames - 1);
        const bool stepped = p.choice(ParamId::scanMode) == 1;
        const float selected = stepped ? std::round(framePos) : framePos;
        constexpr int kShown = 16;
        constexpr int kPts = 96;
        const auto frameAt = [&](float pos, int i) {
            const int f0 = std::clamp(static_cast<int>(pos), 0, kScanFrames - 1);
            const int f1 = std::min(f0 + 1, kScanFrames - 1);
            const float xf = pos - static_cast<float>(f0);
            const auto idx = static_cast<std::size_t>(i * kScanFrameLength / kPts);
            const float a = mip[static_cast<std::size_t>(f0 * kScanFrameLength) + idx];
            const float b = mip[static_cast<std::size_t>(f1 * kScanFrameLength) + idx];
            return a + (b - a) * xf;
        };
        // Back to front: depth runs up and to the right; each louvre a frame.
        for (int k = kShown - 1; k >= 0; --k) {
            const float pos =
                static_cast<float>(k) * static_cast<float>(kScanFrames - 1) / static_cast<float>(kShown - 1);
            const float depth = static_cast<float>(k) / static_cast<float>(kShown - 1);
            const float x0 = pl.x + pl.w * (0.04f + 0.30f * depth);
            const float x1 = pl.x + pl.w * (0.62f + 0.34f * depth);
            const float base = pl.y + pl.h * (0.80f - 0.58f * depth);
            const float amp = pl.h * (0.13f - 0.05f * depth);
            const float near = 1.0f - std::min(1.0f, std::abs(pos - selected) / 6.0f);
            canvas.setColor(withAlpha(lerpArgb(t.ink, sapphireLight(), near), 0.10f + 0.30f * near));
            float px = 0.0f, py = 0.0f;
            for (int i = 0; i < kPts; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
                const float x = x0 + (x1 - x0) * u;
                const float y = base - frameAt(pos, i) * amp;
                if (i > 0)
                    canvas.segment(px, py, x, y, ctx_.px(1.0f), true);
                px = x;
                py = y;
            }
        }
        // The frame that plays, in front and large.
        const float sel = selected / static_cast<float>(kScanFrames - 1);
        const float x0 = pl.x + pl.w * (0.04f + 0.30f * sel);
        const float x1 = pl.x + pl.w * (0.62f + 0.34f * sel);
        const float base = pl.y + pl.h * (0.80f - 0.58f * sel);
        const float amp = pl.h * (0.13f - 0.05f * sel) * 1.25f;
        canvas.setColor(withAlpha(sapphireLight(), 0.95f));
        float px = 0.0f, py = 0.0f;
        for (int i = 0; i < kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts - 1);
            const float x = x0 + (x1 - x0) * u;
            const float y = base - frameAt(selected, i) * amp;
            if (i > 0)
                canvas.segment(px, py, x, y, ctx_.px(2.0f), true);
            px = x;
            py = y;
        }
        // The frame scale along the bottom, with the caliper's jaws on the frame that plays and each voice's frame.
        const float scaleY = pl.y + pl.h + ctx_.px(10.0f);
        for (int f = 0; f < kScanFrames; ++f) {
            const float x = xOf(pl, (static_cast<float>(f) + 0.5f) / static_cast<float>(kScanFrames));
            vline(canvas, x, scaleY, ctx_.px(f % 8 == 0 ? 6.0f : 3.0f), ctx_.px(1.0f),
                  t.inkA(f % 8 == 0 ? 0.32f : 0.14f));
        }
        const float fx = xOf(pl, (selected + 0.5f) / static_cast<float>(kScanFrames));
        const float jw = pl.w / static_cast<float>(kScanFrames);
        vline(canvas, fx - jw * 0.5f, scaleY - ctx_.px(4.0f), ctx_.px(14.0f), ctx_.px(2.0f), sapphireLight());
        vline(canvas, fx + jw * 0.5f, scaleY - ctx_.px(4.0f), ctx_.px(14.0f), ctx_.px(2.0f), sapphireLight());
        if (snap.active)
            for (const auto& v : snap.voices)
                if (v.active && v.ampEnv > 0.01f) {
                    const float vx = xOf(pl, v.frame * (static_cast<float>(kScanFrames - 1) + 0.5f) /
                                                 static_cast<float>(kScanFrames));
                    canvas.setColor(withAlpha(0xffffffffu, 0.4f + 0.6f * std::clamp(v.ampEnv, 0.0f, 1.0f)));
                    canvas.circle(vx - ctx_.px(2.5f), scaleY + ctx_.px(9.0f), ctx_.px(5.0f));
                }
    }

    void layoutChips() {
        const float y = height() - ctx_.px(36.0f), ch = ctx_.px(24.0f), gap = ctx_.px(6.0f);
        const std::array<float, kChipCount> widths{60.0f, 54.0f, 64.0f, 98.0f, 58.0f};
        float x = ctx_.px(14.0f);
        for (int i = 0; i < kChipCount; ++i) {
            const float cw = ctx_.px(widths[static_cast<std::size_t>(i)]);
            chips_[static_cast<std::size_t>(i)] = {x, y, cw, ch};
            x += cw + gap;
        }
    }

    std::string chipLabel(int chip) const {
        switch (chip) {
        case kChipPlay:
            return "Play";
        case kChipHold:
            return "Hold";
        case kChipChord:
            return kChordNames[static_cast<std::size_t>(touch_.chord())];
        case kChipMode:
            return std::string(choices::playMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::playMode))]);
        default:
            return "Load";
        }
    }

    std::string chipName(int chip) const {
        switch (chip) {
        case kChipPlay:
            return "Play the audition";
        case kChipHold:
            return touch_.held() ? "Hold the audition, on" : "Hold the audition, off";
        case kChipChord:
            return std::string("Audition chord, ") + kChordNames[static_cast<std::size_t>(touch_.chord())];
        case kChipMode:
            return "Play mode, " + chipLabel(kChipMode);
        default:
            return "Load a sample";
        }
    }

    std::string chipTip(int chip) const {
        switch (chip) {
        case kChipPlay:
            return "Press to play the audition (" + midiNoteName(kAuditionNote) +
                   ", or the slice in Slice mode) while held.";
        case kChipHold:
            return "Keep the audition sounding while you shape it. Click again to let go.";
        case kChipChord:
            return "What the audition plays: one note or a chord. Slice mode always plays one slice.";
        case kChipMode:
            return "Chromatic, Wavescan, Slice or Loop Synth. Click for the next.";
        default:
            return "Load an audio file as the source (" + hba::host::audioFileTypes() +
                   "). Or drop one on the caliper.";
        }
    }

    void drawChips(visage::Canvas& canvas) {
        const auto& t = ctx_.theme;
        layoutChips();
        for (int i = 0; i < kChipCount; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            const bool on = (i == kChipHold && touch_.held()) ||
                            (i == kChipPlay && (touch_.touching() || pressedChip_ == kChipPlay));
            const bool hov = hoverChip_ == i;
            canvas.setColor(on ? withAlpha(sapphireLight(), 0.22f) : t.inkA(hov ? 0.08f : 0.04f));
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(on ? withAlpha(sapphireLight(), 0.8f) : t.inkA(hov ? 0.22f : 0.12f));
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), ctx_.px(1.0f));
            caps(canvas, ctx_, chipLabel(i), c.x, c.y + ctx_.px(7.0f), ctx_.px(11.0f), on ? 1.0f : (hov ? 0.9f : 0.66f),
                 8.4f, visage::Font::kCenter, c.w, on ? sapphireLight() : t.ink);
        }
    }

    int chipAt(visage::Point p) {
        layoutChips();
        for (int i = 0; i < kChipCount; ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (p.x >= c.x && p.x <= c.x + c.w && p.y >= c.y && p.y <= c.y + c.h)
                return i;
        }
        return -1;
    }

    // The slice the stage shows (the context's, which follows the newest voice).
    int slice() const {
        const SampleData* s = ctx_.model.sourceData(choiceOf(ctx_, ParamId::source));
        return ctx_.sliceInView(s != nullptr ? s->sliceCount : 1);
    }

    int sliceAt(float x) const {
        const Params set = ctx_.model.setValues();
        const SampleData* s = ctx_.model.sourceData(set.choice(ParamId::source));
        if (s == nullptr || s->sliceCount <= 0)
            return -1;
        const Plot pl = plot();
        const float u = (x - pl.x) / pl.w;
        for (int i = 0; i < s->sliceCount; ++i) {
            const Span r = regionOf(s, PlayMode::slice, i);
            if (u >= r.a && u < r.b)
                return i;
        }
        return -1;
    }

    int partAt(visage::Point p) const {
        const Plot pl = plot();
        if (p.x < pl.x - ctx_.px(8.0f) || p.x > pl.x + pl.w + ctx_.px(8.0f) || p.y < pl.y - ctx_.px(10.0f) ||
            p.y > pl.y + pl.h + ctx_.px(26.0f))
            return kNone;
        const Params rest = ctx_.model.restParams();
        const SampleData* s = ctx_.model.sourceData(rest.choice(ParamId::source));
        if (s == nullptr || scansFrames(s, rest))
            return kBody;
        const auto mode = static_cast<PlayMode>(rest.choice(ParamId::playMode));
        if (mode == PlayMode::slice && s->sliceCount > 0 && p.y >= pillTop(pl) && p.y <= pillTop(pl) + pillHeight())
            return kSlicePill;
        const Span win = windowOf(s, rest, slice());
        const float xa = xOf(pl, win.a), xb = xOf(pl, win.b);
        const float reach = ctx_.px(7.0f);
        if (std::abs(p.x - xb) <= reach && std::abs(p.x - xb) <= std::abs(p.x - xa))
            return kRightJaw;
        if (std::abs(p.x - xa) <= reach)
            return kLeftJaw;
        return kBody;
    }

    int auditionNote() const {
        if (static_cast<PlayMode>(choiceOf(ctx_, ParamId::playMode)) == PlayMode::slice)
            return kSliceBaseNote + slice();
        return kAuditionNote;
    }
    int chordFor(int chord) const {
        return static_cast<PlayMode>(choiceOf(ctx_, ParamId::playMode)) == PlayMode::slice ? 0 : chord;
    }

    void pressChip(int chip, bool fromKeyboard) {
        switch (chip) {
        case kChipPlay:
            if (fromKeyboard)
                touch_.toggleHold();
            else
                touch_.audition();
            break;
        case kChipHold:
            touch_.toggleHold();
            break;
        case kChipChord:
            touch_.stepChord(1);
            break;
        case kChipMode:
            setParam(ctx_, ParamId::playMode,
                     static_cast<float>((choiceOf(ctx_, ParamId::playMode) + 1) % static_cast<int>(PlayMode::count)));
            break;
        default:
            ctx_.model.chooseSample();
            break;
        }
        redraw();
    }

    void releaseChip(int chip) {
        if (chip == kChipPlay)
            touch_.release();
        redraw();
    }

    void store(ParamId id, float value) { ctx_.model.set(id, ctx_.model.throughRoutes(id, value)); }

    void endDrag() {
        touch_.release();
        if (drag_ == kNone)
            return;
        if (drag_ == kLeftJaw)
            ctx_.model.endPair(ParamId::start, ParamId::loopLength);
        else if (drag_ == kRightJaw)
            ctx_.model.end(ParamId::loopLength);
        else if (axis_ == 1)
            ctx_.model.end(ParamId::start);
        else if (axis_ == 2)
            ctx_.model.end(ParamId::dacClock);
        drag_ = kNone;
        axis_ = 0;
    }

    Context& ctx_;
    hba::kit::TouchAudition touch_;
    std::array<ChipBox, kChipCount> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, kChipCount> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    std::unique_ptr<hba::kit::DragOut> wav_;
    int hover_ = kNone, hoverChip_ = -1, pressedChip_ = -1;
    int drag_ = kNone, axis_ = 0; // axis: 0 undecided, 1 across (Start), 2 up and down (Clock)
    visage::Point pressAt_{};
    float start0_ = 0.0f, clock0_ = 32000.0f, minFrac_ = 0.0f;
    Span win0_{}, region0_{};
    int slicePlaying_ = -1;
    bool lit_ = false;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// A card on the stage: a dark panel with a caption, holding a kit Graph.
// ============================================================================
void drawCard(visage::Canvas& canvas, const Context& ctx, float w, float h, const std::string& title,
              const std::string& detail, unsigned light) {
    canvas.setColor(0xff0b0c11u);
    canvas.roundedRectangle(0.0f, 0.0f, w, h, ctx.px(8.0f));
    const float titleW = caps(canvas, ctx, title, ctx.px(12.0f), ctx.px(9.0f), ctx.px(11.0f), 0.86f, 8.4f,
                              visage::Font::kLeft, 0.0f, light);
    // The detail beside the title, losing its leading parts ("32.0 kHz · ") while it does not fit.
    const float x0 = ctx.px(12.0f) + titleW + ctx.px(14.0f);
    const float avail = w - ctx.px(12.0f) - x0;
    std::string d = detail;
    static constexpr std::string_view kDot = "  \xc2\xb7  ";
    while (!d.empty() && capsWidth(ctx, d, 7.8f) > avail) {
        const auto at = d.find(kDot);
        d = at == std::string::npos ? std::string() : d.substr(at + kDot.size());
    }
    if (!d.empty())
        caps(canvas, ctx, d, x0, ctx.px(9.0f), ctx.px(11.0f), 0.5f, 7.8f, visage::Font::kRight, avail);
    hline(canvas, 0.0f, ctx.px(26.0f), w, ctx.px(1.0f), ctx.theme.inkA(0.06f));
    canvas.setColor(ctx.theme.inkA(0.08f));
    canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, ctx.px(8.0f), ctx.px(1.0f));
}

// ============================================================================
// The z-plane: its poles and zeros on a log-frequency map (a pad for Frequency and Morph), and its response.
// ============================================================================
class ZPlaneCard final : public visage::Frame, public Live {
    using Graph = hba::kit::Graph;

  public:
    explicit ZPlaneCard(Context& ctx)
        : ctx_(ctx), radar_(std::make_unique<Graph>(ctx)), response_(std::make_unique<Graph>(ctx)) {
        ctx_.live.push_back(this);
        addChild(radar_.get());
        addChild(response_.get());

        response_->addHandle(zPlaneHandle(ctx_));
        radar_->animate = [this] { return ctx_.model.sounding(); };
        radar_->watch = [this] {
            Key k;
            k.add(ctx_.model.wiredKey());
            k.add(ctx_.model.get(ParamId::zModel));
            k.add(ctx_.model.get(ParamId::zPoles));
            k.add(ctx_.model.get(ParamId::zTransform));
            return k.asFloat();
        };
        radar_->describe = [](visage::Point) {
            return std::string("Poles round the circle by frequency, low on the right; nearer the rim, sharper");
        };
        radar_->onPaint = [this](visage::Canvas& canvas, Graph& g) { paintRadar(canvas, g); };

        response_->animate = [this] { return ctx_.model.sounding(); };
        response_->watch = radar_->watch;
        response_->onPaint = [this](visage::Canvas& canvas, Graph& g) { paintResponse(canvas, g); };
        response_->setInsets(24.0f, 8.0f, 6.0f, 16.0f);
    }
    ~ZPlaneCard() override {
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        const float side = height() - ctx_.px(36.0f);
        radar_->setBounds(ctx_.px(10.0f), ctx_.px(30.0f), side, side);
        response_->setBounds(ctx_.px(20.0f) + side, ctx_.px(30.0f), width() - side - ctx_.px(30.0f), side);
    }

    void tick() override {
        Key k;
        k.add(ctx_.model.get(ParamId::zModel));
        k.add(ctx_.model.get(ParamId::zPoles));
        const float now = k.asFloat();
        if (now != drawnKey_) {
            drawnKey_ = now;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const std::string detail =
            std::string(choices::zModel[static_cast<std::size_t>(choiceOf(ctx_, ParamId::zModel))]) + "  \xc2\xb7  " +
            std::string(choices::zPoles[static_cast<std::size_t>(choiceOf(ctx_, ParamId::zPoles))]);
        drawCard(canvas, ctx_, width(), height(), "Z-Plane", detail, sapphireLight());
    }

    void mouseDown(const visage::MouseEvent&) override { ctx_.setFocus(Focus::filter); }

  private:
    void paintRadar(visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx_.theme;
        const Params played = ctx_.model.playedParams();
        const zplane::Setting set = ctx_.model.zSetting(played, true);
        const double fs = ctx_.model.filterRate();
        const float cx = g.plotX() + g.plotW() * 0.5f, cy = g.plotY() + g.plotH() * 0.5f;
        const float rad = std::min(g.plotW(), g.plotH()) * 0.46f;
        canvas.setColor(t.inkA(0.10f));
        canvas.ring(cx - rad, cy - rad, 2.0f * rad, g.px(1.0f));
        canvas.setColor(t.inkA(0.05f));
        canvas.ring(cx - rad * 0.5f, cy - rad * 0.5f, rad, g.px(1.0f));
        hline(canvas, cx - rad, cy, 2.0f * rad, g.px(1.0f), t.inkA(0.06f));

        // Angle: log frequency from 20 Hz (right) to 20 kHz (left), mirrored below for the conjugate.
        // Radius: how sharp, a pole's bandwidth on a log scale from the whole band (centre) to 1.5 Hz (rim).
        const auto place = [&](double hz, double bw, float& x, float& y, float sign) {
            const float ang = 3.14159265f * hzUnit(static_cast<float>(hz));
            const double span = std::log(std::max(2.0, 0.5 * fs) / zplane::kMinBwHz);
            const float r = std::clamp(
                1.0f - static_cast<float>(std::log(std::max(bw, zplane::kMinBwHz) / zplane::kMinBwHz) / span), 0.04f,
                1.0f);
            x = cx + std::cos(ang) * rad * r;
            y = cy - sign * std::sin(ang) * rad * r;
        };
        const auto& m = zplane::model(set.model);
        const int n = zplane::sectionCount(set.twelve);
        for (int i = 0; i < n; ++i) {
            const auto geo = zplane::geometry(m.sections[static_cast<std::size_t>(i)], set, fs);
            for (float sign : {1.0f, -1.0f}) {
                float x = 0.0f, y = 0.0f;
                if (geo.kind == zplane::Kind::circle) {
                    place(geo.zeroF, zplane::kMinBwHz, x, y, sign);
                    canvas.setColor(withAlpha(vfdLight(), 0.75f));
                    canvas.ring(x - g.px(4.0f), y - g.px(4.0f), g.px(8.0f), g.px(1.3f));
                } else if (geo.kind == zplane::Kind::pair) {
                    place(geo.f, geo.zeroBw, x, y, sign);
                    canvas.setColor(withAlpha(vfdLight(), 0.55f));
                    canvas.ring(x - g.px(3.5f), y - g.px(3.5f), g.px(7.0f), g.px(1.1f));
                }
                place(geo.f, geo.bw, x, y, sign);
                const unsigned col = geo.kind == zplane::Kind::allpass ? amberLight() : sapphireLight();
                canvas.setColor(withAlpha(col, 0.25f));
                canvas.circle(x - g.px(6.0f), y - g.px(6.0f), g.px(12.0f));
                canvas.setColor(col);
                canvas.circle(x - g.px(3.0f), y - g.px(3.0f), g.px(6.0f));
            }
        }
    }

    void paintResponse(visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx_.theme;
        const auto& snap = ctx_.model.visuals();
        const Params played = ctx_.model.playedParams();
        constexpr float kFloor = -36.0f, kCeil = 24.0f;
        hba::kit::drawGrid(canvas, g, hba::kit::Axis{kLowHz, kHighHz, true}, hba::kit::frequencyLines(kLowHz, kHighHz),
                           hba::kit::Axis{kFloor, kCeil}, {{12.0f, "+12"}, {0.0f, "0", true}, {-24.0f, "-24"}});
        if (snap.active) {
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float lvl = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                const float x0 = g.plotX() + hzUnit(static_cast<float>(spectrumBandHz(b - 0.5))) * g.plotW();
                const float x1 = g.plotX() + hzUnit(static_cast<float>(spectrumBandHz(b + 0.5))) * g.plotW();
                const float bh = lvl * g.plotH() * 0.8f;
                canvas.setColor(withAlpha(t.accent, 0.10f + 0.14f * lvl));
                canvas.rectangle(x0, g.plotY() + g.plotH() - bh, std::max(1.0f, x1 - x0 - 1.0f), bh);
            }
        }
        constexpr int kN = 128;
        std::array<float, kN> db{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz =
                static_cast<double>(kLowHz) * std::pow(static_cast<double>(kHighHz / kLowHz), static_cast<double>(u));
            db[static_cast<std::size_t>(i)] = static_cast<float>(ctx_.model.probeZPlaneDb(played, hz, true));
        }
        if (snap.active) {
            std::array<float, kN> rest{};
            const Params& r = ctx_.model.restParams();
            for (int i = 0; i < kN; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
                const double hz = static_cast<double>(kLowHz) *
                                  std::pow(static_cast<double>(kHighHz / kLowHz), static_cast<double>(u));
                rest[static_cast<std::size_t>(i)] = static_cast<float>(ctx_.model.probeZPlaneDb(r, hz, false));
            }
            restTrace_.set(rest, kFloor, kCeil);
            restTrace_.draw(canvas, g, hba::kit::Trace::Look::ghost);
        }
        trace_.set(db, kFloor, kCeil);
        trace_.draw(canvas, g, hba::kit::Trace::Look::light, 0.0f);
    }

    Context& ctx_;
    std::unique_ptr<Graph> radar_, response_;
    hba::kit::Trace trace_, restTrace_;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// The converter: each tick held and quantised (the stairs) and after the output filter (the line). A pad for
// Clock (across) and Bits (up).
// ============================================================================
class ConverterCard final : public visage::Frame, public Live {
  public:
    explicit ConverterCard(Context& ctx) : ctx_(ctx), graph_(std::make_unique<hba::kit::Graph>(ctx)) {
        ctx_.live.push_back(this);
        addChild(graph_.get());
        graph_->addHandle(hba::kit::handle(ctx_.model, "Clock \xc2\xb7 Bits", ParamId::dacClock, ParamId::bits));
        graph_->animate = [this] { return ctx_.model.sounding(); };
        graph_->watch = [this] {
            Key k;
            k.add(ctx_.model.wiredKey());
            k.add(ctx_.model.get(ParamId::muLaw));
            k.add(ctx_.model.get(ParamId::recon));
            return k.asFloat();
        };
        graph_->onPaint = [this](visage::Canvas& canvas, hba::kit::Graph& g) { paint(canvas, g); };
        graph_->describe = [](visage::Point) { return std::string("Across: Clock  \xc2\xb7  up: Bits"); };
        graph_->setInsets(6.0f, 6.0f, 6.0f, 6.0f);
    }
    ~ConverterCard() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void resized() override {
        graph_->setBounds(ctx_.px(6.0f), ctx_.px(28.0f), width() - ctx_.px(12.0f), height() - ctx_.px(32.0f));
    }
    void tick() override {
        // What the header prints, as played: it follows Clock and Bits under modulation and rests when they do.
        const Params played = ctx_.model.playedParams();
        const float now =
            std::round(played[ParamId::dacClock] / 100.0f) + 1000.0f * std::round(played[ParamId::bits]) +
            50000.0f * static_cast<float>(played.on(ParamId::muLaw)) +
            100000.0f * static_cast<float>(stretch::usesEngine(played) ? 4 : played.choice(ParamId::interp));
        if (now != drawnKey_) {
            drawnKey_ = now;
            redraw();
        }
    }
    void draw(visage::Canvas& canvas) override {
        drawCard(canvas, ctx_, width(), height(), "Converter", converterReadout(ctx_.model.playedParams()), vfdLight());
    }
    void mouseDown(const visage::MouseEvent&) override { ctx_.setFocus(Focus::dac); }

  private:
    void paint(visage::Canvas& canvas, hba::kit::Graph& g) {
        const auto& snap = ctx_.model.visuals();
        std::array<float, kTelemetryDacPts> steps{}, smooth{};
        if (snap.active) {
            steps = snap.dacSteps;
            smooth = snap.dacSmooth;
        } else {
            converterPreview(ctx_.model.playedParams(), ctx_.model.filterRate(), steps, smooth);
        }
        float peak = 0.05f;
        for (float v : smooth)
            peak = std::max(peak, std::abs(v));
        for (float v : steps)
            peak = std::max(peak, std::abs(v));
        const float mid = g.plotY() + g.plotH() * 0.5f, amp = g.plotH() * 0.46f / peak;
        const float dx = g.plotW() / static_cast<float>(kTelemetryDacPts - 1);
        hline(canvas, g.plotX(), mid, g.plotW(), g.px(1.0f), ctx_.theme.inkA(0.06f));
        canvas.setColor(withAlpha(vfdLight(), 0.85f));
        for (int i = 1; i < kTelemetryDacPts; ++i) {
            const float x0 = g.plotX() + dx * static_cast<float>(i - 1), x1 = x0 + dx;
            const float y0 = mid - steps[static_cast<std::size_t>(i - 1)] * amp;
            const float y1 = mid - steps[static_cast<std::size_t>(i)] * amp;
            canvas.segment(x0, y0, x1, y0, g.px(1.3f), false);
            if (y1 != y0)
                canvas.segment(x1, y0, x1, y1, g.px(1.3f), false);
        }
        canvas.setColor(withAlpha(0xffffffffu, 0.7f));
        for (int i = 1; i < kTelemetryDacPts; ++i) {
            const float x0 = g.plotX() + dx * static_cast<float>(i - 1);
            canvas.segment(x0, mid - smooth[static_cast<std::size_t>(i - 1)] * amp, x0 + dx,
                           mid - smooth[static_cast<std::size_t>(i)] * amp, g.px(1.2f), true);
        }
    }

    Context& ctx_;
    std::unique_ptr<hba::kit::Graph> graph_;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// The stereo field and the twelve voices.
// ============================================================================
class StereoCard final : public visage::Frame, public Live {
  public:
    explicit StereoCard(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~StereoCard() override {
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        k.add(ctx_.model.get(ParamId::voiceMode));
        k.add(static_cast<float>(snap.activeVoices));
        const float now = k.asFloat();
        if (now != drawnKey_ || snap.active || lit_) {
            lit_ = snap.active;
            drawnKey_ = now;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const float w = width(), h = height();
        const auto& t = ctx_.theme;
        const auto& snap = ctx_.model.visuals();
        const Params played = ctx_.model.playedParams();
        char detail[48];
        std::snprintf(
            detail, sizeof detail, "%d of 12  \xc2\xb7  %s", snap.activeVoices,
            std::string(choices::voiceMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::voiceMode))]).c_str());
        drawCard(canvas, ctx_, w, h, "Voices", detail, sapphireLight());

        const float top = ctx_.px(32.0f);
        const float side = h - top - ctx_.px(8.0f);
        const float cx = ctx_.px(10.0f) + side * 0.5f, cy = top + side * 0.5f, rad = side * 0.46f;
        canvas.setColor(t.inkA(0.08f));
        canvas.ring(cx - rad, cy - rad, 2.0f * rad, ctx_.px(1.0f));
        canvas.segment(cx - rad * 0.7f, cy - rad * 0.7f, cx + rad * 0.7f, cy + rad * 0.7f, ctx_.px(0.8f), false);
        canvas.segment(cx - rad * 0.7f, cy + rad * 0.7f, cx + rad * 0.7f, cy - rad * 0.7f, ctx_.px(0.8f), false);
        if (snap.active) {
            float px = cx, py = cy;
            for (int i = 0; i < kTelemetryWavePts; ++i) {
                const float l = snap.outWaveL[static_cast<std::size_t>(i)],
                            r = snap.outWaveR[static_cast<std::size_t>(i)];
                const float x = cx + std::clamp(0.707f * (l - r), -1.0f, 1.0f) * rad;
                const float y = cy - std::clamp(0.707f * (l + r), -1.0f, 1.0f) * rad;
                if (i > 0) {
                    const float f = static_cast<float>(i) / static_cast<float>(kTelemetryWavePts - 1);
                    canvas.setColor(withAlpha(lerpArgb(sapphireLight(), vfdLight(), f), 0.25f + 0.55f * f));
                    canvas.segment(px, py, x, y, ctx_.px(1.2f), true);
                }
                px = x;
                py = y;
            }
        } else {
            const float width01 = std::clamp(0.12f + 0.5f * played[ParamId::spread] +
                                                 0.3f * played[ParamId::chorusMix] + 0.25f * played[ParamId::roomMix],
                                             0.1f, 0.9f);
            canvas.setColor(withAlpha(sapphireLight(), 0.35f));
            float ox = 0.0f, oy = 0.0f;
            for (int i = 0; i <= 48; ++i) {
                const float a = static_cast<float>(i) / 48.0f * 6.2831853f;
                const float x = cx + std::cos(a) * rad * width01, y = cy - std::sin(a) * rad * 0.8f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, ctx_.px(1.1f), true);
                ox = x;
                oy = y;
            }
        }

        const float vx0 = ctx_.px(20.0f) + side;
        const float vw = std::max(40.0f, w - vx0 - ctx_.px(10.0f));
        const int columns = ctx_.touch ? 6 : 4;
        const float cellW = (vw + ctx_.px(3.0f)) / static_cast<float>(columns) - ctx_.px(3.0f);
        const float cellH = ctx_.px(16.0f);
        for (int vi = 0; vi < kMaxVoices; ++vi) {
            const float x = vx0 + static_cast<float>(vi % columns) * (cellW + ctx_.px(3.0f));
            const float y = top + ctx_.px(4.0f) + static_cast<float>(vi / columns) * (cellH + ctx_.px(4.0f));
            const auto& v = snap.voices[static_cast<std::size_t>(vi)];
            const float e = v.active ? std::clamp(v.ampEnv, 0.0f, 1.0f) : 0.0f;
            canvas.setColor(v.active ? withAlpha(sapphireLight(), 0.18f + 0.5f * e) : t.inkA(0.04f));
            canvas.roundedRectangle(x, y, cellW, cellH, ctx_.px(3.0f));
            if (v.active && e > 0.05f)
                caps(canvas, ctx_, midiNoteName(v.midiNote), x, y + ctx_.px(3.5f), ctx_.px(9.0f), 0.95f, 7.0f,
                     visage::Font::kCenter, cellW);
        }
        const float barY = h - ctx_.px(14.0f);
        const float corr = snap.active ? std::clamp(snap.stereoCorr, -1.0f, 1.0f) : 1.0f;
        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangle(vx0, barY, vw, ctx_.px(4.0f), ctx_.px(2.0f));
        vline(canvas, vx0 + vw * 0.5f, barY - ctx_.px(1.0f), ctx_.px(6.0f), ctx_.px(1.0f), t.inkA(0.24f));
        canvas.setColor(corr >= 0.0f ? sapphireLight() : amberLight());
        canvas.circle(vx0 + 0.5f * (corr + 1.0f) * vw - ctx_.px(3.0f), barY - ctx_.px(1.0f), ctx_.px(6.0f));
    }

    void mouseMove(const visage::MouseEvent&) override {
        ctx_.hoverTip(*this, -1,
                      "The output's stereo field, the voices sounding, and correlation (right is mono-safe).");
    }
    void mouseExit(const visage::MouseEvent&) override { ctx_.leaveTip(*this); }
    void mouseDown(const visage::MouseEvent&) override {
        ctx_.hideTip();
        ctx_.setFocus(Focus::voicing);
    }

  private:
    Context& ctx_;
    float drawnKey_ = -1.0f;
    bool lit_ = false;
};

// ============================================================================
// The station tabs.
// ============================================================================
class StationStrip final : public visage::Frame, public Live {
  public:
    explicit StationStrip(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        for (int i = 0; i < kStationCount; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i] {
                    return std::string(kNames[static_cast<std::size_t>(i)]) +
                           (static_cast<int>(ctx_.focus) == i ? ", open" : "");
                },
                [this, i] {
                    ctx_.openStation(static_cast<Focus>(i));
                    redraw();
                });
            spot->setRow(&row_);
            row_.push_back(spot.get());
            addChild(spot.get());
            spots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
    }
    ~StationStrip() override {
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        for (int i = 0; i < kStationCount; ++i) {
            const auto [x, w] = tab(i);
            spots_[static_cast<std::size_t>(i)]->setBounds(x, ctx_.px(2.0f), w, height() - ctx_.px(4.0f));
        }
    }

    void tick() override {
        Key k;
        k.add(static_cast<float>(ctx_.focus));
        k.add(static_cast<float>(hovered_));
        for (ParamId id : {ParamId::source, ParamId::engine, ParamId::playMode, ParamId::timeMode, ParamId::timeSpeed,
                           ParamId::timeFit, ParamId::freeze, ParamId::dacClock, ParamId::bits, ParamId::zModel,
                           ParamId::ampRelease, ParamId::roomMix, ParamId::delayMix, ParamId::voiceMode})
            k.add(ctx_.model.get(id));
        const float now = k.asFloat();
        if (now != drawnKey_) {
            drawnKey_ = now;
            for (auto& s : spots_)
                s->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float h = height();
        for (int i = 0; i < kStationCount; ++i) {
            const auto [x, w] = tab(i);
            const bool active = static_cast<int>(ctx_.focus) == i;
            const bool hov = hovered_ == i;
            const unsigned light = static_cast<Focus>(i) == Focus::dac ? vfdLight() : t.accent;
            if (active || hov) {
                canvas.setColor(active ? withAlpha(light, 0.12f) : t.inkA(0.05f));
                canvas.roundedRectangle(x, ctx_.px(2.0f), w, h - ctx_.px(4.0f), ctx_.px(5.0f));
            }
            const char* title = kNames[static_cast<std::size_t>(i)];
            if (ctx_.touch && w < ctx_.px(80.0f)) {
                if (static_cast<Focus>(i) == Focus::dac)
                    title = "DAC";
                if (static_cast<Focus>(i) == Focus::envelopes)
                    title = "Envs";
            }
            caps(canvas, ctx_, title, x + ctx_.px(8.0f), ctx_.px(7.0f), ctx_.px(10.0f),
                 active ? 0.98f : (hov ? 0.85f : 0.6f), 8.6f, visage::Font::kLeft, 0.0f, active ? light : t.ink);
            text(canvas, ctx_, hba::kit::fitText(ctx_, summary(i), w - ctx_.px(14.0f), 9.5f), x + ctx_.px(8.0f),
                 ctx_.px(19.0f), w - ctx_.px(12.0f), ctx_.px(13.0f), 9.5f, active ? 0.78f : 0.42f);
            if (active) {
                canvas.setColor(light);
                canvas.rectangle(x + ctx_.px(6.0f), h - ctx_.px(2.5f), w - ctx_.px(12.0f), ctx_.px(2.0f));
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hovered_ = tabAt(e.position.x);
        if (hovered_ >= 0)
            ctx_.hoverTip(*this, -1,
                          std::string("Open ") + kNames[static_cast<std::size_t>(hovered_)] + " in the deck.");
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = -1;
        ctx_.leaveTip(*this);
    }
    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        const int i = tabAt(e.position.x);
        if (i >= 0) {
            ctx_.openStation(static_cast<Focus>(i));
            redraw();
        }
    }

  private:
    static constexpr std::array<const char*, kStationCount> kNames{"Source", "Time",      "Engine", "Converter",
                                                                   "Filter", "Envelopes", "Space",  "Voicing"};

    std::pair<float, float> tab(int i) const {
        const float gap = ctx_.px(5.0f);
        const float w = (width() - static_cast<float>(kStationCount - 1) * gap) / static_cast<float>(kStationCount);
        return {static_cast<float>(i) * (w + gap), w};
    }
    int tabAt(float x) const {
        for (int i = 0; i < kStationCount; ++i) {
            const auto [tx, tw] = tab(i);
            if (x >= tx && x <= tx + tw)
                return i;
        }
        return -1;
    }

    std::string summary(int i) const {
        switch (static_cast<Focus>(i)) {
        case Focus::source:
            return std::string(choices::playMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::playMode))]);
        case Focus::time:
            return timeSummary(ctx_, true);
        case Focus::engine:
            return engineSummary(ctx_);
        case Focus::dac: {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%g kHz \xc2\xb7 %d bit",
                          std::round(static_cast<double>(ctx_.model.get(ParamId::dacClock)) / 100.0) / 10.0,
                          static_cast<int>(std::lround(ctx_.model.get(ParamId::bits))));
            return buf;
        }
        case Focus::filter:
            return std::string(choices::zModel[static_cast<std::size_t>(choiceOf(ctx_, ParamId::zModel))]);
        case Focus::envelopes:
            return "R " + ctx_.model.format(ParamId::ampRelease, ctx_.model.get(ParamId::ampRelease));
        case Focus::space:
            return "Room " + ctx_.model.format(ParamId::roomMix, ctx_.model.get(ParamId::roomMix));
        default:
            return std::string(choices::voiceMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::voiceMode))]);
        }
    }

    Context& ctx_;
    std::array<std::unique_ptr<hba::kit::Hotspot>, kStationCount> spots_{};
    std::vector<hba::kit::Hotspot*> row_{};
    int hovered_ = -1;
    float drawnKey_ = -1.0f;
};

class StagePanel final : public Panel {
  public:
    explicit StagePanel(Context& ctx)
        : Panel(ctx), caliper_(add<Caliper>(ctx)), zplane_(add<ZPlaneCard>(ctx)), converter_(add<ConverterCard>(ctx)),
          stereo_(add<StereoCard>(ctx)), strip_(add<StationStrip>(ctx)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::mod5), static_cast<int>(ModSource::mod6),
                                    static_cast<int>(ModSource::fltEnv), static_cast<int>(ModSource::vel),
                                    static_cast<int>(ModSource::key), static_cast<int>(ModSource::wheel),
                                    static_cast<int>(ModSource::pressure), static_cast<int>(ModSource::slide),
                                    hba::kit::kNoSource})) {}

    void resized() override {
        const float cards = context_.touch ? height() - px(65.0f) : px(346.0f);
        const float lower = px(context_.touch ? 100.0f : 124.0f);
        const float row = px(12.0f) + cards - lower;
        caliper_.setBounds(px(24.0f), px(12.0f), px(720.0f), cards);
        zplane_.setBounds(px(760.0f), px(12.0f), px(496.0f), cards - lower - px(10.0f));
        converter_.setBounds(px(760.0f), row, px(242.0f), lower);
        stereo_.setBounds(px(1014.0f), row, px(242.0f), lower);
        const float sw = context_.touch ? sources_.touchWidth() : std::min(px(616.0f), sources_.contentWidth());
        strip_.setBounds(px(24.0f), cards + px(20.0f), px(1216.0f) - sw, px(38.0f));
        sources_.setBounds(px(1256.0f) - sw, cards + px(27.0f), sw, px(26.0f));
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    Caliper& caliper_;
    ZPlaneCard& zplane_;
    ConverterCard& converter_;
    StereoCard& stereo_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace vn::ui
