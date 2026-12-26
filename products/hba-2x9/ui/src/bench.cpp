// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The Spectral Bench: the signal path drawn as a beam of light whose height is frequency.
// What you see in the beam at each stage is the measured spectrum at that point in the engine.
#include "mod.h"
#include "panels.h"
#include "spectrum.h"
#include "vl/mix_law.h"

#include <hba/dsp/pitch.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/touch.h>
#include <visage/graphics.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

namespace vl::ui {

namespace {

// Design-space geometry (1280-wide layout, local to the bench frame).
constexpr float kAxis = 193.0f;    // beam centre line
constexpr float kBeamHalf = 60.0f; // beam half-height at full scale: 40 Hz at the bottom, 20 kHz at the top
constexpr float kRail = 347.0f;
constexpr float kSourceX = 174.0f;
constexpr float kLens = 310.0f;
constexpr float kSpace0 = 1010.0f, kSpace1 = 1100.0f;
constexpr float kOut = 1168.0f;
constexpr float kLane = 74.0f; // how far the two parallel lanes sit from the axis
constexpr float kLaneScale = 0.6f;
constexpr float kDiag = 85.0f; // length of the split / rejoin diagonals

enum class Elem { none = -1, source, lens, filter1, saturate, filter2, space, output, count };
constexpr std::size_t kElems = static_cast<std::size_t>(Elem::count);

enum class Blade { low, high, band, notch, combPos, combNeg, formant, shift, bypass };
struct BladeInfo {
    Blade blade;
    float feather; // design px of graduated edge: longer = gentler slope
};

BladeInfo bladeFor(Filt1Type t) {
    switch (t) {
    case Filt1Type::lp24:
    case Filt1Type::ladder24:
        return {Blade::low, 7.0f};
    case Filt1Type::ladder18:
        return {Blade::low, 12.0f};
    case Filt1Type::lp12:
    case Filt1Type::ladder12:
        return {Blade::low, 22.0f};
    case Filt1Type::ladder6:
        return {Blade::low, 36.0f};
    case Filt1Type::hp12:
        return {Blade::high, 22.0f};
    case Filt1Type::bp12:
        return {Blade::band, 18.0f};
    case Filt1Type::notch:
        return {Blade::notch, 9.0f};
    case Filt1Type::vowel:
        return {Blade::formant, 8.0f};
    case Filt1Type::combPos:
        return {Blade::combPos, 3.0f};
    case Filt1Type::combNeg:
        return {Blade::combNeg, 3.0f};
    case Filt1Type::stagger5:
        return {Blade::low, 9.0f};
    case Filt1Type::freqShift:
        return {Blade::shift, 0.0f};
    case Filt1Type::variSlope:
        return {Blade::low, 16.0f};
    }
    return {Blade::low, 7.0f};
}

BladeInfo bladeFor(Filt2Type t) {
    switch (t) {
    case Filt2Type::lp12:
        return {Blade::low, 22.0f};
    case Filt2Type::lp24:
    case Filt2Type::ladder24:
        return {Blade::low, 7.0f};
    case Filt2Type::hp12:
        return {Blade::high, 22.0f};
    case Filt2Type::bp12:
        return {Blade::band, 18.0f};
    case Filt2Type::notch:
        return {Blade::notch, 9.0f};
    case Filt2Type::vowel:
        return {Blade::formant, 8.0f};
    case Filt2Type::combPos:
        return {Blade::combPos, 3.0f};
    case Filt2Type::combNeg:
        return {Blade::combNeg, 3.0f};
    case Filt2Type::bypass:
        return {Blade::bypass, 0.0f};
    case Filt2Type::stagger5:
        return {Blade::low, 9.0f};
    case Filt2Type::freqShift:
        return {Blade::shift, 0.0f};
    case Filt2Type::variSlope:
        return {Blade::low, 16.0f};
    }
    return {Blade::low, 22.0f};
}

visage::Color lit(unsigned argb, float alpha, float hdr = 1.0f) {
    return visage::Color(std::clamp(alpha, 0.0f, 1.0f), static_cast<float>((argb >> 16) & 0xffu) / 255.0f,
                         static_cast<float>((argb >> 8) & 0xffu) / 255.0f, static_cast<float>(argb & 0xffu) / 255.0f,
                         hdr);
}

struct Pt {
    float x, y;
};

struct ChipRect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

using TouchChip = hba::kit::TouchAudition::Chip;

constexpr std::array<const char*, 4> kChordShort{"PLAY", "PLAY \xc2\xb7 MIN7", "PLAY \xc2\xb7 MAJ7",
                                                 "PLAY \xc2\xb7 9TH"};
constexpr std::array<const char*, 4> kChordNames{"Single", "Min 7", "Maj 7", "9th"};

class Bench final : public Panel {
  public:
    explicit Bench(Context& ctx)
        : Panel(ctx), route_(add<TokenRow>(ctx, ParamId::filterRouting, 11.5f, 18.0f, 22.0f)),
          motion_(add<SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::velocity), static_cast<int>(ModSource::modWheel),
                                    static_cast<int>(ModSource::aftertouch), static_cast<int>(ModSource::timbre),
                                    static_cast<int>(ModSource::bend), static_cast<int>(ModSource::keyTrack),
                                    static_cast<int>(ModSource::envAmp), static_cast<int>(ModSource::envFilt),
                                    static_cast<int>(ModSource::lfo1), static_cast<int>(ModSource::lfo2),
                                    hba::kit::kNoSource})),
          touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = 4, .chord = 1},
                 [this](bool on, int chord) { context_.model.setTouchPlay(on, 48, chord); }) {
        context_.spectra = &spectra_;
        addChild(&beamLayer_, true);
        addChild(&glassLayer_, true);
        beamLayer_.setIgnoresMouseEvents(true, false);
        glassLayer_.setIgnoresMouseEvents(true, false);
        beamLayer_.onDraw() = [this](visage::Canvas& canvas) { drawBeam(canvas); };
        glassLayer_.onDraw() = [this](visage::Canvas& canvas) { drawGlass(canvas); };
        beamLayer_.setPostEffect(&bloom_);

        // The cutoff plates and the crystal take a carried source, like any other control.
        for (Elem el : {Elem::lens, Elem::filter1, Elem::saturate, Elem::filter2, Elem::output})
            context_.modTargets.push_back(
                {this, static_cast<int>(*dragParam(el)), [this, el](float x, float y) { return hit(x, y) == el; }});
        // Dust in the beam: fixed pseudo-random motes, so the picture is stable from run to run.
        std::uint32_t seed = 0x9e3779b9u;
        const auto rnd = [&seed] {
            seed = seed * 1664525u + 1013904223u;
            return static_cast<float>(seed >> 8) / 16777216.0f;
        };
        for (auto& m : motes_) {
            m.x = kLens + rnd() * (kOut - kLens);
            m.speed = 26.0f + rnd() * 70.0f;
            m.spec = 0.04f + rnd() * 0.92f;
            m.size = 0.7f + rnd() * 0.9f;
            m.phase = rnd() * 6.2831853f;
            m.rate = 1.5f + rnd() * 3.5f;
            m.lane = rnd() > 0.5f ? 1 : 0;
        }
        // Keep the token rows and touch hotspots above the drawing layers.
        removeChild(&route_);
        removeChild(&motion_);
        addChild(&route_);
        addChild(&motion_);
        route_.setName("Routing");

        playSpot_ = std::make_unique<hba::kit::Hotspot>(
            context_,
            [this] {
                return std::string("Touch Play, ") + (touch_.enabled() ? "on, " : "off, ") +
                       kChordNames[static_cast<std::size_t>(touch_.chord())];
            },
            [this] { touch_.togglePlay(); });
        holdSpot_ = std::make_unique<hba::kit::Hotspot>(
            context_, [this] { return std::string("Hold audition chord, ") + (touch_.held() ? "on" : "off"); },
            [this] { touch_.toggleHold(); });
        touchRow_ = {playSpot_.get(), holdSpot_.get()};
        playSpot_->setRow(&touchRow_);
        holdSpot_->setRow(&touchRow_);
        addChild(playSpot_.get());
        addChild(holdSpot_.get());
    }

    ~Bench() override {
        // Closing the editor mid-drag must still end the host gesture.
        if (dragElem_ != Elem::none)
            endDrag();
        context_.leaveTip(*this);
        context_.spectra = nullptr;
        context_.eraseModTargets(this);
    }

    void resized() override {
        beamLayer_.setBounds(0.0f, 0.0f, width(), height());
        glassLayer_.setBounds(0.0f, 0.0f, width(), height());
        route_.setBounds(px(92.0f), px(22.0f), px(286.0f), px(26.0f));
        motion_.setBounds(width() - px(40.0f) - px(620.0f), px(22.0f), px(620.0f), px(26.0f));
        const ChipRect p = playRect(), h = holdRect();
        if (playSpot_)
            playSpot_->setBounds(p.x, p.y, p.w, p.h);
        if (holdSpot_)
            holdSpot_->setBounds(h.x, h.y, h.w, h.h);
        bloom_.setBloomSize(px(24.0f));
        bloom_.setBloomIntensity(0.85f);
    }

    void tick() override {
        touch_.sync();
        if (playSpot_)
            playSpot_->sync();
        if (holdSpot_)
            holdSpot_->sync();
        const float dt = context_.dt;
        spectra_.update(context_.model, dt);
        bool moving = updateLayout(dt);
        moving = updateLight(dt) || moving;

        // A carried source about to land on a plate lights it as a grab would.
        std::optional<ParamId> landing;
        if (const auto* target = context_.landingTarget(); target != nullptr && target->frame == this)
            landing = static_cast<ParamId>(target->param);
        for (std::size_t i = 0; i < kElems; ++i) {
            const auto e = static_cast<Elem>(i);
            const bool lands = landing && dragParam(e) == landing;
            hover_[i].target = e == dragElem_ || lands ? 1.0f : (e == hoverElem_ ? 0.7f : 0.0f);
            select_[i].target = focusFor(e) == context_.focus && e != Elem::lens ? 1.0f : 0.0f;
            moving = hover_[i].step(dt, 0.055f) || moving;
            moving = select_[i].step(dt, 0.07f) || moving;
        }

        // Output meter ballistics: instant rise, 36 dB/s fall.
        const auto& tel = context_.model.visuals();
        peakL_ = std::max(tel.peakDbLeft, peakL_ - 36.0f * dt);
        peakR_ = std::max(tel.peakDbRight, peakR_ - 36.0f * dt);

        float signature = static_cast<float>(context_.focus) * 3.1f + static_cast<float>(context_.dropTarget) * 0.7f +
                          static_cast<float>(context_.dragSource) * 0.3f + tel.effCutoff1 * 0.001f +
                          tel.effCutoff2 * 0.0011f + tel.effDrive + peakL_ * 0.01f + peakR_ * 0.013f +
                          static_cast<float>(tel.activeNote) + (touch_.held() ? 19.0f : 0.0f) +
                          static_cast<float>(touch_.chord()) * 5.3f + static_cast<float>(hoverChip_) * 2.9f;
        for (std::size_t i = 0; i < kParamCount; ++i)
            signature += context_.model.get(static_cast<ParamId>(i)) * (1.0f + static_cast<float>(i) * 0.37f);

        const bool litNow = spectra_.lit();
        if (moving || litNow || wasLit_ || signature != signature_ || !primed_) {
            signature_ = signature;
            wasLit_ = litNow;
            primed_ = true;
            redraw();
            beamLayer_.redraw();
            glassLayer_.redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        // Stage: a soft pool of light under the path, falling off to black.
        canvas.setColor(visage::Brush::radial(visage::Gradient(colour::bgLift, colour::bg, colour::bgDeep),
                                              {width() * 0.5f, px(kAxis)}, width() * 0.62f, height() * 1.05f));
        canvas.rectangle(0.0f, 0.0f, width(), height());
        drawRail(canvas);
        caps(canvas, context_, "ROUTE", px(40.0f), px(22.0f), px(16.0f), 0.45f);
        drawTouchChips(canvas);
        const float motionW = motion_.contentWidth();
        caps(canvas, context_, "MOTION", width() - px(40.0f) - motionW - px(86.0f), px(22.0f), px(16.0f), 0.45f, 9.5f,
             visage::Font::kRight, px(60.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip != hoverChip_) {
            hoverChip_ = chip;
            context_.leaveTip(*this);
            if (chip == 0) {
                context_.hoverTip(
                    *this, static_cast<int>(ParamId::touchPlay),
                    "Audition while pressing or dragging the bench. Shift-click or scroll to step chord.");
            } else if (chip == 1) {
                context_.hoverTip(*this, -1, "Latches the audition chord on without holding the mouse.");
            }
            redraw();
        }
        if (chip >= 0) {
            hoverElem_ = Elem::none;
            context_.hoverParam = -1;
            setCursorStyle(visage::MouseCursor::Pointing);
            return;
        }
        setHover(hit(e.position.x, e.position.y));
    }
    void mouseExit(const visage::MouseEvent&) override {
        if (hoverChip_ >= 0) {
            hoverChip_ = -1;
            context_.leaveTip(*this);
            redraw();
        }
        setHover(Elem::none);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (const int chip = chipAt(e.position.x, e.position.y); chip >= 0) {
            touch_.chipDown(chip == 0 ? TouchChip::play : TouchChip::hold, e, context_, *this);
            redraw();
            return;
        }
        if (dragElem_ != Elem::none)
            return; // a second button during a drag must not open the gesture twice
        const Elem el = hit(e.position.x, e.position.y);
        if (el == Elem::none) {
            if (e.position.y >= px(52.0f) && !e.shouldTriggerPopup() && e.isLeftButton())
                touch_.press();
            return;
        }
        context_.setFocus(focusFor(el));
        const auto id = dragParam(el);
        if (!id) {
            if (!e.shouldTriggerPopup() && e.isLeftButton())
                touch_.press();
            return;
        }
        if (e.shouldTriggerPopup()) {
            showControlMenu(context_, *this, *id, e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        if (e.repeatClickCount() >= 2) {
            context_.model.begin(*id);
            context_.model.set(*id, spec(*id).def);
            context_.model.end(*id);
            return;
        }
        context_.settle(*id);
        dragElem_ = el;
        lastX_ = e.position.x;
        lastY_ = e.position.y;
        sideTravel_ = 0.0f;
        sideOpen_ = false;
        context_.model.begin(*id);
        touch_.press();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragElem_ == Elem::none)
            return;
        const auto id = dragParam(dragElem_);
        if (!id)
            return;
        const float fine = e.isShiftDown() ? 0.1f : 1.0f;
        const float dx = (e.position.x - lastX_) * fine;
        const float dy = (e.position.y - lastY_) * fine;
        lastX_ = e.position.x;
        lastY_ = e.position.y;
        const auto& s = spec(*id);
        const float v = context_.model.get(*id);
        float next = v;
        if (*id == ParamId::cutoff1 || *id == ParamId::cutoff2) {
            // The blade edge follows the pointer: one beam-height is the full 40 Hz .. 20 kHz span.
            const float scale = (*id == ParamId::cutoff1 ? f1_ : f2_).s.value;
            const float octaves = std::log2(kSpecHighHz / kSpecLowHz);
            next = v * std::exp2(-dy / (px(2.0f * kBeamHalf) * std::max(0.3f, scale)) * octaves);
        } else {
            next = fromNormalised(s, std::clamp(toNormalised(s, v) - dy / px(170.0f), 0.0f, 1.0f));
        }
        context_.model.set(*id, clampValue(s, next));
        // A filter is an XY surface: up and down is cutoff, side to side is resonance. Resonance is
        // only touched once the hand has clearly moved sideways, so a plain cutoff drag leaves its
        // automation alone.
        if (const auto side = sideParam(dragElem_)) {
            if (!sideOpen_) {
                sideTravel_ += dx;
                if (std::abs(sideTravel_) > px(5.0f)) {
                    context_.model.beginJoined(*side);
                    sideOpen_ = true;
                }
            }
            if (sideOpen_ && dx != 0.0f) {
                const auto& rs = spec(*side);
                context_.model.set(
                    *side, fromNormalised(rs, std::clamp(toNormalised(rs, context_.model.get(*side)) + dx / px(230.0f),
                                                         0.0f, 1.0f)));
            }
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        touch_.mouseUp(e);
        if (dragElem_ != Elem::none)
            endDrag();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const float turn = hba::kit::WheelSteps::notches(e);
        if (turn == 0.0f)
            return false;
        if (chipAt(e.position.x, e.position.y) >= 0) {
            if (touch_.wheel(e.wheel_delta_y))
                redraw();
            return true;
        }
        if (dragElem_ != Elem::none)
            return true; // the drag owns these parameters until it ends
        const Elem el = hit(e.position.x, e.position.y);
        ParamId id = ParamId::count;
        if (el == Elem::filter1)
            id = ParamId::res1;
        else if (el == Elem::filter2)
            id = ParamId::res2;
        else if (el == Elem::saturate)
            id = ParamId::drive;
        else
            return false;
        const auto& s = spec(id);
        const float step = turn * 0.02f * (e.isShiftDown() ? 0.25f : 1.0f);
        context_.model.beginNudge(id);
        context_.model.set(id,
                           fromNormalised(s, std::clamp(toNormalised(s, context_.model.get(id)) + step, 0.0f, 1.0f)));
        context_.model.end(id);
        return true;
    }

  private:
    struct Xf {
        Spring x, y, s;
        void target(float tx, float ty, float ts) {
            x.target = tx;
            y.target = ty;
            s.target = ts;
        }
        void snap() {
            x.snap(x.target);
            y.snap(y.target);
            s.snap(s.target);
        }
        bool step(float dt) {
            const bool a = x.step(dt, 0.42f, 0.84f, 0.02f);
            const bool b = y.step(dt, 0.42f, 0.84f, 0.02f);
            const bool c = s.step(dt, 0.42f, 0.9f, 0.001f);
            return a || b || c;
        }
    };

    float get(ParamId id) const { return context_.model.get(id); }
    int choice(ParamId id) const { return static_cast<int>(std::lround(get(id))); }
    FilterRouting routing() const { return static_cast<FilterRouting>(choice(ParamId::filterRouting)); }
    bool lanes() const { return routing() == FilterRouting::parallel || routing() == FilterRouting::split; }
    bool satPost() const { return get(ParamId::satPost) >= 0.5f; }

    static Focus focusFor(Elem e) {
        switch (e) {
        case Elem::filter1:
            return Focus::filter1;
        case Elem::saturate:
            return Focus::saturate;
        case Elem::filter2:
            return Focus::filter2;
        case Elem::space:
            return Focus::space;
        case Elem::output:
            return Focus::output;
        default:
            return Focus::source;
        }
    }

    // The second parameter a drag controls sideways, if the element has one.
    static std::optional<ParamId> sideParam(Elem e) {
        if (e == Elem::filter1)
            return ParamId::res1;
        if (e == Elem::filter2)
            return ParamId::res2;
        return std::nullopt;
    }

    void endDrag() {
        if (const auto id = dragParam(dragElem_)) {
            context_.model.end(*id);
            if (const auto side = sideParam(dragElem_); side && sideOpen_)
                context_.model.end(*side);
        }
        sideOpen_ = false;
        dragElem_ = Elem::none;
    }

    static std::optional<ParamId> dragParam(Elem e) {
        switch (e) {
        case Elem::lens:
            return ParamId::oscBalance;
        case Elem::filter1:
            return ParamId::cutoff1;
        case Elem::saturate:
            return ParamId::drive;
        case Elem::filter2:
            return ParamId::cutoff2;
        case Elem::output:
            return ParamId::outputGain;
        default:
            return std::nullopt;
        }
    }

    // Where every element wants to be for the current routing. Springs carry them there,
    // so changing route makes the beam unzip into two lanes and the plates glide to them.
    bool updateLayout(float dt) {
        const bool par = lanes();
        const bool post = satPost();
        branch_.target = par ? 1.0f : 0.0f;
        if (!par) {
            if (!post) {
                f1_.target(530.0f, kAxis, 1.0f);
                sat_.target(750.0f, kAxis, 1.0f);
                f2_.target(920.0f, kAxis, 1.0f);
            } else {
                f1_.target(500.0f, kAxis, 1.0f);
                f2_.target(650.0f, kAxis, 1.0f);
                sat_.target(840.0f, kAxis, 1.0f);
            }
            splitX_.target = 395.0f;
            sumX_.target = 745.0f;
        } else {
            f2_.target(575.0f, kAxis + kLane, kLaneScale);
            if (!post) {
                f1_.target(510.0f, kAxis - kLane, kLaneScale);
                sat_.target(628.0f, kAxis - kLane, kLaneScale);
            } else {
                f1_.target(575.0f, kAxis - kLane, kLaneScale);
                sat_.target(860.0f, kAxis, 1.0f);
            }
            splitX_.target = 395.0f;
            sumX_.target = 745.0f;
        }
        cut1_.target = hzToSpec(get(ParamId::cutoff1));
        cut2_.target = hzToSpec(get(ParamId::cutoff2));
        drive_.target = get(ParamId::drive);

        const Elem focused = elemForFocus();
        focusX_.target = focused == Elem::none ? focusX_.target : carriageX(focused, true);

        if (!layoutPrimed_) {
            f1_.snap();
            f2_.snap();
            sat_.snap();
            branch_.snap(branch_.target);
            splitX_.snap(splitX_.target);
            sumX_.snap(sumX_.target);
            cut1_.snap(cut1_.target);
            cut2_.snap(cut2_.target);
            drive_.snap(drive_.target);
            focusX_.snap(focusX_.target);
            layoutPrimed_ = true;
            return true;
        }
        bool moving = f1_.step(dt);
        moving = f2_.step(dt) || moving;
        moving = sat_.step(dt) || moving;
        moving = branch_.step(dt, 0.42f, 0.9f, 0.001f) || moving;
        moving = splitX_.step(dt) || moving;
        moving = sumX_.step(dt) || moving;
        const bool dragging = dragElem_ == Elem::filter1 || dragElem_ == Elem::filter2;
        if (dragging) { // while a blade is held it tracks the hand exactly
            cut1_.snap(cut1_.target);
            cut2_.snap(cut2_.target);
        } else {
            moving = cut1_.step(dt, 0.2f, 0.88f, 0.0005f) || moving;
            moving = cut2_.step(dt, 0.2f, 0.88f, 0.0005f) || moving;
        }
        moving = drive_.step(dt, 0.2f, 0.9f, 0.0005f) || moving;
        moving = focusX_.step(dt, 0.3f, 0.82f, 0.05f) || moving;
        return moving;
    }

    Elem elemForFocus() const {
        switch (context_.focus) {
        case Focus::source:
            return Elem::source;
        case Focus::filter1:
            return Elem::filter1;
        case Focus::saturate:
            return Elem::saturate;
        case Focus::filter2:
            return Elem::filter2;
        case Focus::space:
            return Elem::space;
        case Focus::output:
            return Elem::output;
        default:
            return Elem::none;
        }
    }

    float satHalfLength() const { return 50.0f * (0.55f + 0.45f * sat_.s.value); }

    // Rail position of an element's carriage (design px).
    float carriageX(Elem e, bool target = false) const {
        switch (e) {
        case Elem::source:
            return kSourceX + 8.0f;
        case Elem::lens:
            return kLens;
        case Elem::filter1:
            return target ? f1_.x.target : f1_.x.value;
        case Elem::saturate:
            return target ? sat_.x.target : sat_.x.value;
        case Elem::filter2:
            return target ? f2_.x.target : f2_.x.value;
        case Elem::space:
            return 0.5f * (kSpace0 + kSpace1);
        case Elem::output:
            return kOut + 2.0f;
        default:
            return 0.0f;
        }
    }

    Elem hit(float mx, float my) const {
        const float x = mx / context_.scale, y = my / context_.scale;
        if (y < 52.0f)
            return Elem::none;
        if (y > kRail + 6.0f) { // carriage labels
            Elem best = Elem::none;
            float bestD = 62.0f;
            for (Elem e :
                 {Elem::source, Elem::lens, Elem::filter1, Elem::saturate, Elem::filter2, Elem::space, Elem::output}) {
                const float d = std::abs(x - carriageX(e));
                if (d < bestD) {
                    bestD = d;
                    best = e;
                }
            }
            return best;
        }
        const auto onPlate = [&](const Xf& f) {
            return std::abs(x - f.x.value) < 36.0f && std::abs(y - f.y.value) < 100.0f * f.s.value + 6.0f;
        };
        if (onPlate(f1_))
            return Elem::filter1;
        if (onPlate(f2_))
            return Elem::filter2;
        const float sh = satHalfLength();
        if (x > sat_.x.value - sh - 6.0f && x < sat_.x.value + sh + 26.0f &&
            std::abs(y - sat_.y.value) < 78.0f * sat_.s.value + 30.0f)
            return Elem::saturate;
        if (x < 286.0f)
            return Elem::source;
        if (std::abs(x - kLens) < 24.0f && std::abs(y - kAxis) < 92.0f)
            return Elem::lens;
        if (x > kSpace0 - 6.0f && x < kSpace1 + 28.0f && std::abs(y - kAxis) < 96.0f)
            return Elem::space;
        if (x > kOut - 14.0f)
            return Elem::output;
        return Elem::none;
    }

    void setHover(Elem e) {
        if (e == hoverElem_)
            return;
        hoverElem_ = e;
        const auto over = dragParam(e);
        context_.hoverParam = over ? static_cast<int>(*over) : -1;
        setCursorStyle(e == Elem::none
                           ? visage::MouseCursor::Arrow
                           : (dragParam(e) ? visage::MouseCursor::VerticalResize : visage::MouseCursor::Pointing));
    }

    float hov(Elem e) const { return hover_[static_cast<std::size_t>(e)].value; }
    float sel(Elem e) const { return select_[static_cast<std::size_t>(e)].value; }

    // Vertical position of a spectral position on a lane (design px).
    static float specY(float spec, float yc, float scale) { return yc + (0.5f - spec) * 2.0f * kBeamHalf * scale; }

    struct LanePoint {
        float yc = kAxis, scale = 1.0f;
        StageTap tap = StageTap::sourceA;
        bool valid = false, forked = false; // forked: the two lanes differ here
    };

    // Which stage, and where, the beam is at a given x on a given lane (0 = upper, 1 = lower).
    LanePoint laneAt(float x, int lane) const {
        using T = StageTap;
        LanePoint p;
        if (x < kLens || x > kOut)
            return p;
        p.valid = true;
        const bool post = satPost();
        const float sat0 = sat_.x.value - satHalfLength();
        if (x >= kSpace0) {
            p.tap = T::output;
            return p;
        }
        if (!(branch_.value > 0.02f || lanes())) {
            if (x < f1_.x.value)
                p.tap = T::sourceA;
            else if (!post)
                p.tap = x < sat0 ? T::filter1 : (x < f2_.x.value ? T::saturator : T::voices);
            else
                p.tap = x < f2_.x.value ? T::filter1 : (x < sat0 ? T::filter2 : T::voices);
            return p;
        }
        const float sx = splitX_.value, mx = sumX_.value;
        if (x < sx) {
            p.tap = T::sourceA;
            return p;
        }
        if (x > mx) {
            p.tap = post && x < sat0 ? T::filter1 : T::voices;
            return p;
        }
        const float b = branch_.value;
        const float ramp = std::clamp(std::min(x - sx, mx - x) / kDiag, 0.0f, 1.0f);
        p.forked = true;
        p.yc = kAxis + (lane == 0 ? -1.0f : 1.0f) * kLane * b * ramp;
        p.scale = lerp(1.0f, kLaneScale, b);
        if (lane == 0)
            p.tap = x < f1_.x.value ? T::sourceA : (!post && x >= sat0 ? T::saturator : T::filter1);
        else
            p.tap = x < f2_.x.value ? T::sourceB : T::filter2;
        return p;
    }

    bool updateLight(float dt) {
        const auto& tel = context_.model.visuals();
        const float energy = std::max(spectra_.energy(StageTap::sourceA), spectra_.energy(StageTap::sourceB));
        // Out of darkness the light has to travel: later stages stay dark until the front reaches them.
        // A tail still ringing downstream is light already on the bench, so that gets a crest instead.
        const float tail = std::max(spectra_.energy(StageTap::voices), spectra_.energy(StageTap::output));
        bool started = false;
        if (!beamOn_ && energy > 0.03f) {
            beamOn_ = true;
            if (lastTail_ < 0.03f) {
                frontActive_ = true;
                front_ = kLens;
                started = true;
            }
        } else if (beamOn_ && std::max(energy, tail) < 0.006f) {
            beamOn_ = false;
        }
        lastTail_ = tail;
        if (frontActive_) {
            front_ += 3400.0f * dt; // the length of the bench in a quarter of a second
            if (front_ >= kOut)
                frontActive_ = false;
        }
        const bool noteChanged = tel.activeNote >= 0 && (tel.activeVoices > lastVoices_ || tel.activeNote != lastNote_);
        if (!started && !frontActive_ && (noteChanged || energy - lastEnergy_ > 0.3f) && pulseCount_ < pulses_.size())
            pulses_[pulseCount_++] = {kLens, 1.0f};
        lastVoices_ = tel.activeVoices;
        lastNote_ = tel.activeNote;
        lastEnergy_ = energy;

        std::size_t kept = 0;
        for (std::size_t i = 0; i < pulseCount_; ++i) {
            pulses_[i].x += 2200.0f * dt;
            if (pulses_[i].x < kOut)
                pulses_[kept++] = pulses_[i];
        }
        pulseCount_ = kept;

        if (spectra_.lit()) {
            for (auto& m : motes_) {
                m.x += m.speed * dt;
                if (m.x > kOut)
                    m.x = kLens + (m.x - kOut);
            }
        }
        return pulseCount_ > 0 || frontActive_;
    }

    float frontX() const { return frontActive_ ? front_ : 1.0e9f; }

    // The leading edge of travelling light: the beam's own colours laid over themselves, brightest at the front.
    void crest(visage::Canvas& canvas, float x, float strength) const {
        for (int lane = 0; lane < 2; ++lane) {
            const LanePoint lp = laneAt(x, lane);
            if (!lp.valid || (lane == 1 && !lp.forked))
                continue;
            const StageTap tap = lp.tap;
            const auto gradient =
                beamGradient([this, tap](float sp) { return spectra_.levelAt(tap, sp); }, 0.2f * strength, false);
            for (int k = 0; k < 8; ++k) {
                const float w = 52.0f * std::pow(0.68f, static_cast<float>(k));
                const float x0 = std::max(kLens, x - w);
                const LanePoint from = laneAt(x0, lane);
                rawSegment(canvas, gradient, x0, from.forked ? from.yc : lp.yc, x, lp.yc, lp.scale);
            }
            const float e = std::min(1.0f, spectra_.energy(lp.tap) * 2.2f) * strength;
            if (e > 0.02f) {
                const float hh = px(kBeamHalf * lp.scale);
                canvas.setColor(visage::Brush::linear(
                    visage::Gradient(lit(colour::ink, 0.0f), lit(colour::ink, 0.5f * e, 1.8f), lit(colour::ink, 0.0f)),
                    {0.0f, px(lp.yc) - hh}, {0.0f, px(lp.yc) + hh}));
                canvas.rectangle(px(x) - px(1.0f), px(lp.yc) - hh, px(1.6f), 2.0f * hh);
            }
        }
    }

    void drawLight(visage::Canvas& canvas) const {
        if (frontActive_)
            crest(canvas, front_, 1.0f);
        for (std::size_t i = 0; i < pulseCount_; ++i) {
            const float travelled = (pulses_[i].x - kLens) / (kOut - kLens);
            crest(canvas, pulses_[i].x, pulses_[i].strength * (1.0f - 0.7f * travelled));
        }
        const float now = static_cast<float>(context_.now);
        for (const auto& m : motes_) {
            const LanePoint lp = laneAt(m.x, m.lane);
            if (!lp.valid || m.x > frontX())
                continue;
            const float lv = spectra_.levelAt(lp.tap, m.spec);
            if (lv < 0.06f)
                continue;
            const float twinkle = 0.55f + 0.45f * std::sin(now * m.rate + m.phase);
            const float r = px(m.size) * (0.8f + 0.5f * lv);
            canvas.setColor(lit(colour::lerpArgb(spectralArgb(m.spec), colour::ink, 0.45f),
                                std::pow(lv, 1.3f) * twinkle * 0.85f, 1.9f));
            canvas.circle(px(m.x) - r, px(specY(m.spec, lp.yc, lp.scale)) - r, 2.0f * r);
        }
    }

    template <typename LevelFn> visage::Gradient beamGradient(LevelFn&& level, float gain, bool standby = true) const {
        return visage::Gradient::fromSampleFunction(StageSpectra::kBands, [&](float t) {
            const float sp = 1.0f - t;
            const float lv = level(sp);
            // A trace of standby light keeps the path visible when nothing is playing.
            const float edge = smoothstep(std::min(t, 1.0f - t) * 9.0f);
            const float a = (standby ? 0.03f * edge : 0.0f) + std::pow(lv, 1.7f) * gain;
            return lit(spectralArgb(sp), a, 1.0f + 1.3f * lv * lv);
        });
    }

    visage::Gradient reflectionGradient(StageTap tap) const {
        return visage::Gradient::fromSampleFunction(48, [&](float t) {
            // Mirror image, squashed: lows sit nearest the rail.
            const float lv = spectra_.levelAt(tap, t * 0.9f);
            return lit(spectralArgb(t * 0.9f), std::pow(lv, 1.2f) * 0.16f * (1.0f - t) * (1.0f - t));
        });
    }

    void segment(visage::Canvas& canvas, const visage::Gradient& gradient, float x0, float y0, float x1, float y1,
                 float scale) const {
        if (x1 - x0 < 0.5f)
            return;
        const float front = frontX();
        if (x1 > front) {
            // Past the front there is only the standby trace.
            const float cut = std::max(x0, front);
            const float yc = y0 + (y1 - y0) * (cut - x0) / (x1 - x0);
            rawSegment(canvas, dark_, cut, yc, x1, y1, scale);
            x1 = cut;
            y1 = yc;
        }
        rawSegment(canvas, gradient, x0, y0, x1, y1, scale);
    }

    void rawSegment(visage::Canvas& canvas, const visage::Gradient& gradient, float x0, float y0, float x1, float y1,
                    float scale) const {
        if (x1 - x0 < 0.5f)
            return;
        const float h = kBeamHalf * scale;
        const float ax = px(x0), bx = px(x1), ay = px(y0), by = px(y1), hh = px(h);
        if (std::abs(by - ay) < 0.25f) {
            canvas.setColor(visage::Brush::linear(gradient, {ax, ay - hh}, {ax, ay + hh}));
            canvas.rectangle(ax, ay - hh, bx - ax, 2.0f * hh);
            return;
        }
        // A sheared lane: keep the colours running along the beam, not straight across the screen.
        const float dx = bx - ax, dy = by - ay;
        const float len = std::sqrt(dx * dx + dy * dy);
        const float nx = -dy / len, ny = dx / len;
        const float hn = hh * dx / len;
        const float cx = 0.5f * (ax + bx), cy = 0.5f * (ay + by);
        visage::Path quad;
        quad.moveTo(ax, ay - hh);
        quad.lineTo(bx, by - hh);
        quad.lineTo(bx, by + hh);
        quad.lineTo(ax, ay + hh);
        quad.close();
        canvas.setColor(visage::Brush::linear(gradient, {cx - nx * hn, cy - ny * hn}, {cx + nx * hn, cy + ny * hn}));
        canvas.fill(quad, 0.0f, 0.0f, width(), height());
    }

    void drawBeam(visage::Canvas& canvas) {
        using T = StageTap;
        const auto tapLevel = [this](T tap) { return [this, tap](float sp) { return spectra_.levelAt(tap, sp); }; };
        std::array<visage::Gradient, kStageTapCount> g;
        for (std::size_t i = 0; i < kStageTapCount; ++i)
            g[i] = beamGradient(tapLevel(static_cast<T>(i)), 0.92f);
        const auto at = [&g](T tap) -> const visage::Gradient& { return g[static_cast<std::size_t>(tap)]; };
        if (frontActive_)
            dark_ = beamGradient([](float) { return 0.0f; }, 0.0f);

        canvas.setBlendMode(visage::BlendMode::Add);
        const bool par = branch_.value > 0.02f || lanes();
        const bool post = satPost();
        const float f1x = f1_.x.value, f2x = f2_.x.value, satX = sat_.x.value;
        const float sh = satHalfLength();
        T last = T::voices;

        if (!par) {
            segment(canvas, at(T::sourceA), kLens, kAxis, f1x, kAxis, 1.0f);
            if (!post) {
                segment(canvas, at(T::filter1), f1x, kAxis, satX - sh, kAxis, 1.0f);
                segment(canvas, at(T::saturator), satX - sh, kAxis, f2x, kAxis, 1.0f);
                segment(canvas, at(T::voices), f2x, kAxis, kSpace0, kAxis, 1.0f);
            } else {
                segment(canvas, at(T::filter1), f1x, kAxis, f2x, kAxis, 1.0f);
                segment(canvas, at(T::filter2), f2x, kAxis, satX - sh, kAxis, 1.0f);
                segment(canvas, at(T::voices), satX - sh, kAxis, kSpace0, kAxis, 1.0f);
            }
        } else {
            const float b = branch_.value;
            const float ya = kAxis - kLane * b, yb = kAxis + kLane * b;
            const float ls = lerp(1.0f, kLaneScale, b);
            const float sx = splitX_.value, mx = sumX_.value;
            const bool split = routing() == FilterRouting::split;
            // Parallel halves the light into each lane; Split sends different sources down each.
            const auto half = [&](T tap) { return beamGradient(tapLevel(tap), 0.92f * lerp(1.0f, 0.82f, b)); };
            const auto srcA = half(T::sourceA), srcB = half(T::sourceB), f1g = half(T::filter1), f2g = half(T::filter2),
                       satg = half(T::saturator);
            if (split) {
                const auto both = beamGradient(
                    [this](float sp) {
                        return std::max(spectra_.levelAt(T::sourceA, sp), spectra_.levelAt(T::sourceB, sp));
                    },
                    0.92f);
                segment(canvas, both, kLens, kAxis, sx, kAxis, 1.0f);
            } else {
                segment(canvas, at(T::sourceA), kLens, kAxis, sx, kAxis, 1.0f);
            }
            const float pa = std::clamp(f1x, sx + kDiag + 4.0f, mx - kDiag - 4.0f);
            const float pb = std::clamp(f2x, sx + kDiag + 4.0f, mx - kDiag - 4.0f);
            segment(canvas, srcA, sx, kAxis, sx + kDiag, ya, ls);
            segment(canvas, srcA, sx + kDiag, ya, pa, ya, ls);
            const visage::Gradient* outA = &f1g;
            if (!post) {
                const float c0 = std::clamp(satX - sh, pa, mx - kDiag);
                segment(canvas, f1g, pa, ya, c0, ya, ls);
                segment(canvas, satg, c0, ya, mx - kDiag, ya, ls);
                outA = &satg;
            } else {
                segment(canvas, f1g, pa, ya, mx - kDiag, ya, ls);
            }
            segment(canvas, *outA, mx - kDiag, ya, mx, kAxis, ls);
            segment(canvas, srcB, sx, kAxis, sx + kDiag, yb, ls);
            segment(canvas, srcB, sx + kDiag, yb, pb, yb, ls);
            segment(canvas, f2g, pb, yb, mx - kDiag, yb, ls);
            segment(canvas, f2g, mx - kDiag, yb, mx, kAxis, ls);
            if (post) {
                const auto sum = beamGradient(
                    [this](float sp) {
                        return std::max(spectra_.levelAt(T::filter1, sp), spectra_.levelAt(T::filter2, sp));
                    },
                    0.92f);
                segment(canvas, sum, mx, kAxis, satX - sh, kAxis, 1.0f);
                segment(canvas, at(T::voices), satX - sh, kAxis, kSpace0, kAxis, 1.0f);
            } else {
                segment(canvas, at(T::voices), mx, kAxis, kSpace0, kAxis, 1.0f);
            }
        }
        // Through the space block the dry voices give way to the finished output.
        segment(canvas, at(T::output), kSpace0, kAxis, kOut, kAxis, 1.0f);
        last = T::output;

        // A hot core inside the crystal: brighter the harder it is driven and the more light reaches it.
        const float heat = spectra_.energy(T::saturator) * (0.25f + 0.9f * drive_.value);
        if (heat > 0.01f && satX < frontX()) {
            const float cy = px(sat_.y.value), cs = sat_.s.value;
            const float x0 = px(satX - sh), x1 = px(satX + sh);
            canvas.setColor(visage::Brush::linear(visage::Gradient(lit(colour::ink, 0.0f),
                                                                   lit(colour::ink, 0.34f * heat, 1.0f + heat),
                                                                   lit(colour::ink, 0.0f)),
                                                  {x0, cy}, {x1, cy}));
            canvas.rectangle(x0, cy - px(34.0f) * cs, x1 - x0, px(74.0f) * cs);
        }

        // Faint reflection of the main beam on the bench surface.
        const float ry = px(kRail + 5.0f), rh = px(34.0f);
        const auto reflect = [&](T tap, float x0, float x1) {
            x1 = std::min(x1, frontX());
            if (x1 - x0 < 1.0f)
                return;
            canvas.setColor(visage::Brush::linear(reflectionGradient(tap), {px(x0), ry}, {px(x0), ry + rh}));
            canvas.rectangle(px(x0), ry, px(x1 - x0), rh);
        };
        if (!par) {
            reflect(T::sourceA, kLens, f1x);
            reflect(T::voices, std::max(f1x, f2x), kSpace0);
        }
        reflect(last, kSpace0, kOut);
        drawLight(canvas);
        canvas.setBlendMode(visage::BlendMode::Alpha);
    }

    void poly(visage::Canvas& canvas, std::initializer_list<Pt> pts) const {
        visage::Path path;
        bool first = true;
        for (const auto& p : pts) {
            if (first)
                path.moveTo(px(p.x), px(p.y));
            else
                path.lineTo(px(p.x), px(p.y));
            first = false;
        }
        path.close();
        canvas.fill(path, 0.0f, 0.0f, width(), height());
    }

    void outline(visage::Canvas& canvas, std::initializer_list<Pt> pts, float top, float bottom, float strength,
                 bool closed = true) const {
        visage::Path path;
        bool first = true;
        for (const auto& p : pts) {
            if (first)
                path.moveTo(px(p.x), px(p.y));
            else
                path.lineTo(px(p.x), px(p.y));
            first = false;
        }
        if (closed)
            path.close();
        canvas.setColor(
            visage::Brush::linear(visage::Gradient(colour::inkA(0.85f * strength), colour::inkA(0.3f * strength),
                                                   colour::inkA(0.12f * strength)),
                                  {0.0f, px(top)}, {0.0f, px(bottom)}));
        canvas.stroke(path, 0.0f, 0.0f, width(), height(), std::max(1.0f, px(0.9f)));
    }

    void seg(visage::Canvas& canvas, float x0, float y0, float x1, float y1, float thickness, unsigned argb) const {
        canvas.setColor(argb);
        canvas.segment(px(x0), px(y0), px(x1), px(y1), std::max(0.8f, px(thickness)), true);
    }

    void flare(visage::Canvas& canvas, float x, float y, float halfWidth, float strength) const {
        if (strength <= 0.01f)
            return;
        canvas.setColor(visage::Brush::linear(
            visage::Gradient(colour::inkA(0.0f), colour::inkA(0.7f * strength), colour::inkA(0.0f)),
            {px(x - halfWidth), 0.0f}, {px(x + halfWidth), 0.0f}));
        canvas.rectangle(px(x - halfWidth), px(y) - 0.5f, px(2.0f * halfWidth), std::max(1.0f, px(0.9f)));
        const float r = px(9.0f);
        canvas.setColor(visage::Brush::radial(visage::Gradient(colour::inkA(0.34f * strength), colour::inkA(0.0f)),
                                              {px(x), px(y)}, r));
        canvas.circle(px(x) - r, px(y) - r, 2.0f * r);
        const float d = px(3.0f);
        canvas.setColor(colour::inkA(strength));
        canvas.circle(px(x) - d * 0.5f, px(y) - d * 0.5f, d);
    }

    void drawRail(visage::Canvas& canvas) const {
        const float y = px(kRail);
        const float line = std::max(1.0f, px(0.8f));
        hline(canvas, px(60.0f), y, px(1176.0f), line, colour::inkA(0.2f));
        for (int x = 60; x <= 1236; x += 8) {
            const bool major = (x - 60) % 80 == 0;
            canvas.setColor(colour::inkA(major ? 0.3f : 0.14f));
            canvas.rectangle(px(static_cast<float>(x)), y, line, px(major ? 5.0f : 3.0f));
        }
    }

    void carriage(visage::Canvas& canvas, Elem e, float x, float postTop, const std::string& name,
                  const std::string& sub, float presence = 1.0f) const {
        const float s = sel(e), h = hov(e);
        seg(canvas, x, postTop, x, kRail - 4.0f, 0.8f, colour::inkA(0.22f * presence));
        canvas.setColor(colour::lerpArgb(0xff17171au, colour::ink, s));
        canvas.roundedRectangle(px(x - 15.0f), px(kRail - 4.0f), px(30.0f), px(7.0f), px(1.5f));
        canvas.setColor(colour::inkA(lerp(0.3f + 0.3f * h, 0.9f, s) * presence));
        canvas.roundedRectangleBorder(px(x - 15.0f), px(kRail - 4.0f), px(30.0f), px(7.0f), px(1.5f),
                                      std::max(1.0f, px(0.7f)));
        const float bw = px(190.0f);
        caps(canvas, context_, name, px(x) - bw * 0.5f, px(kRail + 14.0f), px(13.0f),
             lerp(0.55f + 0.25f * h, 1.0f, s) * presence, 9.5f, visage::Font::kCenter, bw);
        text(canvas, context_, sub, px(x) - bw * 0.5f, px(kRail + 28.0f), bw, px(15.0f), 11.0f,
             lerp(0.42f + 0.2f * h, 0.85f, s) * presence, Weight::regular, visage::Font::kCenter);
    }

    void drawBladeRegion(visage::Canvas& canvas, float x, float yTop, float yBot, float slant, float featherTop,
                         float featherBot) const {
        // A dark band between two spectral heights on the slanted plate, with graduated edges.
        const float hw = 24.0f;
        if (yBot - yTop < 0.2f)
            return;
        canvas.setColor(colour::withAlpha(colour::glassDark, 0.82f));
        poly(canvas, {{x - hw, yTop + slant}, {x + hw, yTop - slant}, {x + hw, yBot - slant}, {x - hw, yBot + slant}});
        const auto feather = [&](float y, float len, bool down) {
            if (len <= 0.5f)
                return;
            const float y1 = down ? y + len : y - len;
            canvas.setColor(visage::Brush::linear(colour::withAlpha(colour::glassDark, 0.82f),
                                                  colour::withAlpha(colour::glassDark, 0.0f), {px(x), px(y)},
                                                  {px(x), px(y1)}));
            if (down)
                poly(canvas, {{x - hw, y + slant}, {x + hw, y - slant}, {x + hw, y1 - slant}, {x - hw, y1 + slant}});
            else
                poly(canvas, {{x - hw, y1 + slant}, {x + hw, y1 - slant}, {x + hw, y - slant}, {x - hw, y + slant}});
        };
        feather(yTop, featherTop, false);
        feather(yBot, featherBot, true);
    }

    void drawPlate(visage::Canvas& canvas, Elem e, const Xf& xf, float cutSpec, BladeInfo info, float liveHz,
                   const std::string& value, bool labelRight, const char* caption, float hz, float res,
                   StageTap after) const {
        const float x = xf.x.value, yc = xf.y.value, sc = xf.s.value;
        const float hw = 24.0f, slant = 13.0f * std::sqrt(sc);
        const float top = yc - 90.0f * sc, bot = yc + 90.0f * sc;
        const float cy = specY(cutSpec, yc, sc);
        const float h = hov(e), s = sel(e);
        const float glow = 0.75f + 0.25f * std::max(h, s);

        canvas.setColor(visage::Brush::linear(
            visage::Gradient(colour::inkA(0.13f + 0.05f * h), colour::inkA(0.035f), colour::inkA(0.07f + 0.03f * h)),
            {px(x - hw), px(top)}, {px(x + hw), px(bot)}));
        poly(canvas, {{x - hw, bot + slant}, {x - hw, top + slant}, {x + hw, top - slant}, {x + hw, bot - slant}});

        // What the filter removes
        const float f = info.feather * sc;
        switch (info.blade) {
        case Blade::low:
            drawBladeRegion(canvas, x, top, cy, slant, 0.0f, f);
            break;
        case Blade::high:
            drawBladeRegion(canvas, x, cy, bot, slant, f, 0.0f);
            break;
        case Blade::band: {
            const float span = 14.0f * sc;
            drawBladeRegion(canvas, x, top, cy - span, slant, 0.0f, f);
            drawBladeRegion(canvas, x, cy + span, bot, slant, f, 0.0f);
            break;
        }
        case Blade::notch:
            drawBladeRegion(canvas, x, cy - 3.0f * sc, cy + 3.0f * sc, slant, f, f);
            break;
        case Blade::combPos:
        case Blade::combNeg: {
            // Evenly spaced teeth in frequency crowd together up the (logarithmic) beam.
            const float baseHz = specToHz(cutSpec);
            for (int n = 0; n < 14; ++n) {
                const float mult =
                    info.blade == Blade::combPos ? static_cast<float>(n) + 1.5f : static_cast<float>(n) + 1.0f;
                const float toothHz = baseHz * mult;
                if (toothHz > kSpecHighHz)
                    break;
                const float yy = specY(hzToSpec(toothHz), yc, sc);
                drawBladeRegion(canvas, x, yy - 1.4f * sc, yy + 1.4f * sc, slant, f, f);
            }
            break;
        }
        case Blade::formant: {
            // Three windows of light: the vowel's formants. Everything between them is held back.
            const float baseHz = specToHz(cutSpec);
            const float y3 = specY(hzToSpec(baseHz * 2.3f), yc, sc), y2 = specY(hzToSpec(baseHz), yc, sc),
                        y1 = specY(hzToSpec(baseHz * 0.42f), yc, sc);
            const float win = 6.0f * sc;
            drawBladeRegion(canvas, x, top, y3 - win, slant, 0.0f, f);
            drawBladeRegion(canvas, x, y3 + win, y2 - win, slant, f, f);
            drawBladeRegion(canvas, x, y2 + win, y1 - win, slant, f, f);
            drawBladeRegion(canvas, x, y1 + win, bot, slant, f, 0.0f);
            break;
        }
        case Blade::shift: {
            // A frequency shifter slides the whole spectrum: etched with rising rules.
            for (int n = -3; n <= 3; ++n) {
                const float yy = yc + static_cast<float>(n) * 22.0f * sc;
                seg(canvas, x - hw + 4.0f, yy + slant + 7.0f * sc, x + hw - 4.0f, yy - slant - 7.0f * sc, 0.7f,
                    colour::inkA(0.3f));
            }
            break;
        }
        case Blade::bypass:
            break;
        }

        // Specular sweep and the edges
        canvas.setColor(colour::inkA(0.035f));
        poly(canvas,
             {{x - 10.0f, top + 13.0f}, {x + 2.0f, top + 6.0f}, {x + 2.0f, bot + 3.0f}, {x - 10.0f, bot + 10.0f}});
        outline(canvas, {{x - hw, bot + slant}, {x - hw, top + slant}, {x + hw, top - slant}, {x + hw, bot - slant}},
                top, bot, 0.85f + 0.5f * std::max(h, s));

        if (info.blade != Blade::bypass) {
            // Live cutoff: where modulation has pushed the edge right now.
            const float ly = specY(hzToSpec(liveHz), yc, sc);
            if (std::abs(ly - cy) > 1.5f) {
                canvas.setColor(colour::inkA(0.07f));
                poly(canvas, {{x - hw, cy + slant}, {x + hw, cy - slant}, {x + hw, ly - slant}, {x - hw, ly + slant}});
                for (int d = 0; d < 8; ++d) {
                    const float t0 = static_cast<float>(d) / 8.0f, t1 = t0 + 0.07f;
                    seg(canvas, x - hw + 2.0f * hw * t0, ly + slant - 2.0f * slant * t0, x - hw + 2.0f * hw * t1,
                        ly + slant - 2.0f * slant * t1, 0.8f, colour::inkA(0.6f));
                }
            }
            // Resonance rings at the edge: a halo in the colour of that frequency, as bright as the
            // filter is resonant and as there is light arriving to excite it.
            const unsigned tint = spectralArgb(cutSpec);
            const float ring = res * (0.25f + 0.75f * spectra_.levelAt(after, cutSpec));
            if (ring > 0.01f) {
                const float r = px((22.0f + 34.0f * res) * sc);
                canvas.setColor(visage::Brush::radial(
                    visage::Gradient(colour::withAlpha(tint, 0.5f * ring), colour::withAlpha(tint, 0.0f)),
                    {px(x), px(cy)}, r));
                canvas.circle(px(x) - r, px(cy) - r, 2.0f * r);
            }
            const unsigned edge = colour::lerpArgb(colour::ink, tint, 0.5f * res);
            seg(canvas, x - hw, cy + slant, x + hw, cy - slant, 3.6f, colour::withAlpha(edge, 0.2f * glow));
            seg(canvas, x - hw, cy + slant, x + hw, cy - slant, 1.3f, colour::withAlpha(edge, glow));
            flare(canvas, x, cy, 46.0f * sc + 20.0f * h, 0.55f + 0.45f * h);

            // Handle and read-out
            const float ty = labelRight ? cy - slant : cy + slant;
            const float tri = 4.5f + 1.5f * h;
            const float detail = smoothstep(std::max(h, s * 0.6f) * 1.6f);
            char extra[40];
            std::snprintf(extra, sizeof extra, "%s  \xc2\xb7  res %d", noteName(hz).c_str(),
                          static_cast<int>(std::lround(res * 100.0f)));
            canvas.setColor(colour::ink);
            if (labelRight) {
                canvas.triangle(px(x + hw + 9.0f), px(ty - tri), px(x + hw + 2.0f), px(ty), px(x + hw + 9.0f),
                                px(ty + tri));
                tabular(canvas, context_, value, px(x + hw + 14.0f), px(ty - 8.0f), px(16.0f), 11.5f, 1.0f,
                        Weight::medium);
                caps(canvas, context_, caption, px(x + hw + 14.0f), px(ty + 9.0f), px(12.0f),
                     0.45f + 0.3f * std::max(h, s), 8.5f);
                text(canvas, context_, extra, px(x + hw + 14.0f), px(ty + 21.0f), px(130.0f), px(14.0f), 9.5f,
                     0.6f * detail);
            } else {
                canvas.triangle(px(x - hw - 9.0f), px(ty - tri), px(x - hw - 2.0f), px(ty), px(x - hw - 9.0f),
                                px(ty + tri));
                tabular(canvas, context_, value, px(x - hw - 124.0f), px(ty - 8.0f), px(16.0f), 11.5f, 1.0f,
                        Weight::medium, visage::Font::kRight, px(110.0f));
                caps(canvas, context_, caption, px(x - hw - 124.0f), px(ty - 22.0f), px(12.0f),
                     0.45f + 0.3f * std::max(h, s), 8.5f, visage::Font::kRight, px(110.0f));
                text(canvas, context_, extra, px(x - hw - 144.0f), px(ty + 9.0f), px(130.0f), px(14.0f), 9.5f,
                     0.6f * detail, Weight::regular, visage::Font::kRight);
            }
        }
    }

    void drawBlock(visage::Canvas& canvas, float x0, float x1, float y0, float y1, float depth, bool frosted,
                   float strength) const {
        const float dx = 22.0f * depth, dy = 13.0f * depth;
        canvas.setColor(colour::inkA(frosted ? 0.14f : 0.1f));
        poly(canvas, {{x0, y0}, {x1, y0}, {x1 + dx, y0 - dy}, {x0 + dx, y0 - dy}});
        canvas.setColor(colour::inkA(frosted ? 0.06f : 0.035f));
        poly(canvas, {{x1, y0}, {x1 + dx, y0 - dy}, {x1 + dx, y1 - dy}, {x1, y1}});
        if (frosted)
            canvas.setColor(colour::inkA(0.075f));
        else
            canvas.setColor(
                visage::Brush::linear(visage::Gradient(colour::inkA(0.13f), colour::inkA(0.035f), colour::inkA(0.07f)),
                                      {px(x0), px(y0)}, {px(x1), px(y1)}));
        poly(canvas, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}});
        outline(canvas, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, y0 - dy, y1, strength);
        outline(canvas, {{x0, y0}, {x0 + dx, y0 - dy}, {x1 + dx, y0 - dy}, {x1, y0}}, y0 - dy, y1, strength, false);
        outline(canvas, {{x1 + dx, y0 - dy}, {x1 + dx, y1 - dy}, {x1, y1}}, y0 - dy, y1, strength, false);
    }

    void drawCube(visage::Canvas& canvas, float x, float presence) const {
        if (presence <= 0.01f)
            return;
        const float h = 70.0f;
        const float y0 = kAxis - h * 0.5f, y1 = kAxis + h * 0.5f;
        drawBlock(canvas, x - 15.0f, x + 15.0f, y0, y1, 0.45f, false, presence);
        seg(canvas, x - 15.0f, y1, x + 15.0f, y0, 1.0f, colour::inkA(0.6f * presence));
    }

    void drawSources(visage::Canvas& canvas) const {
        const float h = hov(Elem::source), s = sel(Elem::source);
        const float emph = std::max(h, s);
        const float density = get(ParamId::hyperDensity);
        const float detune = get(ParamId::hyperDetune);
        const int mode1 = choice(ParamId::osc1Mode), mode2 = choice(ParamId::osc2Mode);
        const bool hyper =
            mode1 == static_cast<int>(OscMode::hyperSaw) || mode1 == static_cast<int>(OscMode::hyperPulse);
        // The engine's law (vl::oscMixGains): balance is Osc 2's share of an equal-power crossfade.
        const auto gains = oscMixGains(static_cast<double>(get(ParamId::oscBalance)));
        const auto g1 = static_cast<float>(gains.osc1), g2 = static_cast<float>(gains.osc2);
        const float ex = kSourceX;
        const float pitch = 8.6f + detune * 10.0f;

        const auto emitter = [&](float y, float litAmount, unsigned argb) {
            canvas.setColor(0xff1d1d20u);
            canvas.roundedRectangle(px(ex), px(y - 2.6f), px(15.0f), px(5.2f), px(1.6f));
            canvas.setColor(colour::inkA(lerp(0.2f, 0.5f + 0.3f * emph, litAmount)));
            canvas.roundedRectangleBorder(px(ex), px(y - 2.6f), px(15.0f), px(5.2f), px(1.6f),
                                          std::max(1.0f, px(0.6f)));
            canvas.setColor(colour::withAlpha(argb, lerp(0.2f, 1.0f, litAmount)));
            canvas.circle(px(ex + 14.5f), px(y - 1.5f), px(3.0f));
        };

        // Osc 1: a stack of nine emitters. Density lights them from the centre out; detune spreads them.
        for (int i = 0; i < 9; ++i) {
            const int k = i - 4;
            const float y = kAxis + static_cast<float>(k) * pitch;
            const float rank = static_cast<float>(std::abs(k) * 2 - (k < 0 ? 1 : 0)); // 0, 1, 2 ... outward
            const float litAmount = hyper ? std::clamp(density - rank, 0.0f, 1.0f) : (k == 0 ? 1.0f : 0.0f);
            if (litAmount > 0.01f)
                seg(canvas, ex + 17.0f, y, kLens - 4.0f, kAxis + static_cast<float>(k) * 5.2f, 0.8f,
                    colour::inkA(0.75f * litAmount * (0.35f + 0.65f * g1)));
            emitter(y, litAmount, colour::ink);
        }
        const auto strand = [&](float y, float ty, unsigned argb, float alpha, bool dotted) {
            visage::Path path;
            path.moveTo(px(ex + 17.0f), px(y));
            path.bezierTo(px(ex + 90.0f), px(y), px(kLens - 70.0f), px(ty), px(kLens - 4.0f), px(ty));
            canvas.setColor(colour::withAlpha(argb, alpha));
            if (dotted)
                canvas.stroke(path, 0.0f, 0.0f, width(), height(), std::max(1.0f, px(0.9f)), visage::Path::Join::Round,
                              visage::Path::EndCap::Round, {px(1.0f), px(5.0f)});
            else
                canvas.stroke(path, 0.0f, 0.0f, width(), height(), std::max(1.0f, px(0.9f)));
        };
        const auto& tel = context_.model.visuals();
        const float subHz =
            static_cast<float>(hba::dsp::midiToHz(static_cast<double>(std::max(tel.activeNote, 24) - 12)));
        const float subLevel = get(ParamId::subLevel), noise = get(ParamId::noiseLevel);
        const float y2 = kAxis + 84.0f, y3 = kAxis + 106.0f, y4 = kAxis + 128.0f;
        strand(y2, kAxis + 12.0f, colour::ink, 0.12f + 0.5f * g2, false);
        strand(y3, specY(hzToSpec(subHz), kAxis, 1.0f), 0xffff5a4au, 0.12f + 0.8f * subLevel, false);
        strand(y4, kAxis, colour::ink, 0.1f + 0.5f * noise, true);
        emitter(y2, g2, colour::ink);
        emitter(y3, std::min(1.0f, subLevel * 2.0f), 0xffff5a4au);
        emitter(y4, std::min(1.0f, noise * 4.0f), colour::ink);

        // Labels, right-aligned to the emitters
        const float rx = px(ex - 16.0f), bw = px(150.0f);
        const auto& modes = spec(ParamId::osc1Mode).choices;
        caps(canvas, context_, "OSC 1", rx - bw, px(kAxis - 21.0f), px(12.0f), 0.5f + 0.3f * emph, 9.5f,
             visage::Font::kRight, bw);
        text(canvas, context_, std::string(modes[static_cast<std::size_t>(std::clamp(mode1, 0, 7))]), rx - bw,
             px(kAxis - 9.0f), bw, px(18.0f), 13.5f, 1.0f, Weight::medium, visage::Font::kRight);
        char line[48];
        if (hyper)
            std::snprintf(line, sizeof line, "%g of 9  \xc2\xb7  detune %d",
                          static_cast<double>(std::round(density * 10.0f) / 10.0f),
                          static_cast<int>(std::lround(detune * 100.0f)));
        else
            std::snprintf(line, sizeof line, "morph %d", static_cast<int>(std::lround(get(ParamId::wtMorph) * 100.0f)));
        text(canvas, context_, line, rx - bw, px(kAxis + 10.0f), bw, px(14.0f), 9.5f, 0.45f, Weight::regular,
             visage::Font::kRight);

        const auto row = [&](float y, const char* tag, const std::string& value) {
            const float vw = textWidth(context_, value, 10.5f);
            text(canvas, context_, value, rx - bw, px(y - 7.0f), bw, px(14.0f), 10.5f, 0.9f, Weight::regular,
                 visage::Font::kRight);
            caps(canvas, context_, tag, rx - bw - vw - px(10.0f), px(y - 5.5f), px(12.0f), 0.5f + 0.3f * emph, 9.5f,
                 visage::Font::kRight, bw);
        };
        char buf[48];
        std::snprintf(buf, sizeof buf, "%s  %d",
                      std::string(modes[static_cast<std::size_t>(std::clamp(mode2, 0, 7))]).c_str(),
                      static_cast<int>(std::lround(g2 * 100.0f)));
        row(y2, "OSC 2", buf);
        const auto& subs = spec(ParamId::subShape).choices;
        std::snprintf(buf, sizeof buf, "%s  %d",
                      std::string(subs[static_cast<std::size_t>(std::clamp(choice(ParamId::subShape), 0, 5))]).c_str(),
                      static_cast<int>(std::lround(subLevel * 100.0f)));
        row(y3, "SUB", buf);
        std::snprintf(buf, sizeof buf, "%d", static_cast<int>(std::lround(noise * 100.0f)));
        row(y4, "NOISE", buf);

        std::snprintf(buf, sizeof buf, "%d : %d", 100 - static_cast<int>(std::lround(g2 * 100.0f)),
                      static_cast<int>(std::lround(g2 * 100.0f)));
        carriage(canvas, Elem::source, kSourceX + 8.0f, kAxis + 138.0f, "SOURCE", "4 emitters");
        const float lh = hov(Elem::lens);
        visage::Path lens;
        lens.moveTo(px(kLens), px(kAxis - 86.0f));
        lens.quadraticTo(px(kLens + 26.0f), px(kAxis), px(kLens), px(kAxis + 86.0f));
        lens.quadraticTo(px(kLens - 26.0f), px(kAxis), px(kLens), px(kAxis - 86.0f));
        lens.close();
        canvas.setColor(visage::Brush::linear(
            visage::Gradient(colour::inkA(0.13f + 0.06f * lh), colour::inkA(0.035f), colour::inkA(0.07f)),
            {px(kLens - 13.0f), px(kAxis - 86.0f)}, {px(kLens + 13.0f), px(kAxis + 86.0f)}));
        canvas.fill(lens, 0.0f, 0.0f, width(), height());
        canvas.setColor(visage::Brush::linear(
            visage::Gradient(colour::inkA(0.85f), colour::inkA(0.3f + 0.3f * lh), colour::inkA(0.12f)),
            {0.0f, px(kAxis - 86.0f)}, {0.0f, px(kAxis + 86.0f)}));
        canvas.stroke(lens, 0.0f, 0.0f, width(), height(), std::max(1.0f, px(0.9f)));
        visage::Path shine;
        shine.moveTo(px(kLens - 5.0f), px(kAxis - 66.0f));
        shine.quadraticTo(px(kLens - 17.0f), px(kAxis), px(kLens - 5.0f), px(kAxis + 66.0f));
        canvas.setColor(colour::inkA(0.35f));
        canvas.stroke(shine, 0.0f, 0.0f, width(), height(), std::max(1.0f, px(1.0f)));
        carriage(canvas, Elem::lens, kLens, kAxis + 88.0f, "MIX", buf);

        // Frequency reference just after the lens
        for (const auto& [hz, label] :
             {std::pair<float, const char*>{100.0f, "100"}, {1000.0f, "1k"}, {10000.0f, "10k"}}) {
            const float y = specY(hzToSpec(hz), kAxis, 1.0f);
            hline(canvas, px(kLens + 18.0f), px(y), px(8.0f), std::max(1.0f, px(0.7f)), colour::inkA(0.4f));
            text(canvas, context_, label, px(kLens + 30.0f), px(y - 6.0f), px(40.0f), px(12.0f), 8.5f, 0.4f);
        }
    }

    void drawGlass(visage::Canvas& canvas) {
        const auto& tel = context_.model.visuals();
        const bool par = branch_.value > 0.02f || lanes();
        const bool post = satPost();
        const float b = branch_.value;

        drawSources(canvas);

        // Splitter and combiner cubes fade in with the lanes.
        if (par) {
            drawCube(canvas, splitX_.value, b);
            drawCube(canvas, sumX_.value, b);
            const bool split = routing() == FilterRouting::split;
            seg(canvas, splitX_.value, kAxis + 36.0f, splitX_.value, kRail - 4.0f, 0.8f, colour::inkA(0.22f * b));
            seg(canvas, sumX_.value, kAxis + 36.0f, sumX_.value, kRail - 4.0f, 0.8f, colour::inkA(0.22f * b));
            const float bw = px(120.0f);
            caps(canvas, context_, "SPLIT", px(splitX_.value) - bw * 0.5f, px(kRail + 14.0f), px(13.0f), 0.55f * b,
                 9.5f, visage::Font::kCenter, bw);
            text(canvas, context_, split ? "Osc 1 | Osc 2" : "50 : 50", px(splitX_.value) - bw * 0.5f,
                 px(kRail + 28.0f), bw, px(15.0f), 11.0f, 0.42f * b, Weight::regular, visage::Font::kCenter);
            caps(canvas, context_, "SUM", px(sumX_.value) - bw * 0.5f, px(kRail + 14.0f), px(13.0f), 0.55f * b, 9.5f,
                 visage::Font::kCenter, bw);
        }

        const auto name1 =
            std::string(spec(ParamId::filt1Type).choices[static_cast<std::size_t>(choice(ParamId::filt1Type))]);
        const auto name2 =
            std::string(spec(ParamId::filt2Type).choices[static_cast<std::size_t>(choice(ParamId::filt2Type))]);
        const bool laneLabels = b > 0.5f; // in lanes the plates carry their own names; the rail would be too crowded
        drawPlate(canvas, Elem::filter1, f1_, cut1_.value, bladeFor(static_cast<Filt1Type>(choice(ParamId::filt1Type))),
                  tel.effCutoff1, formatValue(spec(ParamId::cutoff1), get(ParamId::cutoff1)), false,
                  laneLabels ? "FILTER 1" : "CUTOFF", get(ParamId::cutoff1), get(ParamId::res1), StageTap::filter1);
        drawPlate(canvas, Elem::filter2, f2_, cut2_.value, bladeFor(static_cast<Filt2Type>(choice(ParamId::filt2Type))),
                  tel.effCutoff2, formatValue(spec(ParamId::cutoff2), get(ParamId::cutoff2)), laneLabels,
                  laneLabels ? "FILTER 2" : "CUTOFF", get(ParamId::cutoff2), get(ParamId::res2), StageTap::filter2);
        const float railFade = 1.0f - smoothstep(b * 2.0f);
        if (railFade > 0.01f) {
            carriage(canvas, Elem::filter1, f1_.x.value, f1_.y.value + 90.0f * f1_.s.value + 13.0f, "FILTER 1", name1,
                     railFade);
            carriage(canvas, Elem::filter2, f2_.x.value, f2_.y.value + 90.0f * f2_.s.value + 13.0f, "FILTER 2", name2,
                     railFade);
        }

        {
            const float x = sat_.x.value, yc = sat_.y.value, sc = sat_.s.value;
            const float sh = satHalfLength();
            const float h = hov(Elem::saturate), s = sel(Elem::saturate);
            const float y0 = yc - 62.0f * sc, y1 = yc + 70.0f * sc;
            drawBlock(canvas, x - sh, x + sh, y0, y1, sc, false, 0.85f + 0.5f * std::max(h, s));
            for (float k : {0.3f, 0.62f}) {
                const float xx = x - sh + 2.0f * sh * k;
                seg(canvas, xx, y0, xx + 22.0f * sc, y0 - 13.0f * sc, 0.7f, colour::inkA(0.22f));
                seg(canvas, xx, y0, xx - 16.0f * sc, y1, 0.7f, colour::inkA(0.1f));
            }
            const float heat = spectra_.energy(StageTap::saturator) * (0.3f + 0.7f * drive_.value);
            flare(canvas, x, yc + 6.0f * sc, 90.0f * sc, 0.25f + 0.5f * heat + 0.3f * h);
            const auto drive = formatValue(spec(ParamId::drive), tel.effDrive);
            const std::string number = drive.substr(0, drive.find('%'));
            const float nw = textWidth(context_, number, 22.0f);
            const float ty = y0 - 13.0f * sc - 40.0f;
            text(canvas, context_, number, px(x) - nw * 0.5f - px(4.0f), px(ty), nw + px(8.0f), px(26.0f), 22.0f, 1.0f,
                 Weight::regular, visage::Font::kCenter);
            caps(canvas, context_, "%", px(x) + nw * 0.5f + px(3.0f), px(ty + 12.0f), px(12.0f), 0.5f);
            caps(canvas, context_, "DRIVE", px(x) - px(60.0f), px(ty - 14.0f), px(12.0f), 0.45f + 0.3f * h, 8.5f,
                 visage::Font::kCenter, px(120.0f));
            const auto satName =
                std::string(spec(ParamId::satType).choices[static_cast<std::size_t>(choice(ParamId::satType))]);
            carriage(canvas, Elem::saturate, x, y1, "SATURATE", post ? satName + "  \xc2\xb7  after F2" : satName);
        }

        // Space: partial mirrors (delay) inside a frosted block (reverb)
        {
            const float h = hov(Elem::space), s = sel(Elem::space);
            const float chorus = get(ParamId::chorusMix), delay = get(ParamId::delayMix),
                        reverb = get(ParamId::reverbMix), phaser = get(ParamId::phaserMix);
            const float y0 = kAxis - 76.0f, y1 = kAxis + 70.0f;
            // Frost: denser with reverb mix, and holding further across the block the longer it decays.
            const float hold = std::clamp(get(ParamId::reverbDecay) / spec(ParamId::reverbDecay).max, 0.0f, 1.0f);
            const float frost = 0.02f + 0.13f * reverb;
            canvas.setColor(visage::Brush::linear(colour::inkA(frost), colour::inkA(frost * (0.15f + 0.85f * hold)),
                                                  {px(kSpace0), 0.0f}, {px(kSpace1), 0.0f}));
            canvas.rectangle(px(kSpace0), px(y0), px(kSpace1 - kSpace0), px(y1 - y0));
            drawBlock(canvas, kSpace0, kSpace1, y0, y1, 1.0f, true, 0.85f + 0.5f * std::max(h, s));
            // Mirrors stand where the delay's repeats fall: left head above the axis, right head
            // below, closer together the shorter the delay time, fainter with each pass.
            const float span = kSpace1 - kSpace0 - 14.0f;
            for (const Echo& e : delayEchoes(get(ParamId::delayTime))) {
                const float xx = kSpace0 + 7.0f + span * e.time / (e.time + 0.7f);
                const float a = (0.07f + 0.85f * delay) * std::sqrt(e.gain);
                if (a < 0.02f)
                    continue;
                if (e.right)
                    seg(canvas, xx, kAxis + 3.0f, xx, y1 - 6.0f, 0.8f, colour::inkA(a));
                else
                    seg(canvas, xx, y0 + 6.0f, xx, kAxis - 3.0f, 0.8f, colour::inkA(a));
            }
            std::string sub;
            for (const auto& [mix, label] : {std::pair<float, const char*>{phaser, "Phaser"},
                                             {chorus, "Chorus"},
                                             {delay, "Delay"},
                                             {reverb, "Reverb"}}) {
                if (mix > 0.005f)
                    sub += (sub.empty() ? "" : " \xc2\xb7 ") + std::string(label);
            }
            carriage(canvas, Elem::space, 0.5f * (kSpace0 + kSpace1), y1, "SPACE", sub.empty() ? "Dry" : sub);
        }

        {
            const float h = hov(Elem::output);
            canvas.setColor(0xff151517u);
            canvas.roundedRectangle(px(kOut), px(kAxis - 80.0f), px(5.0f), px(160.0f), px(2.5f));
            canvas.setColor(colour::inkA(0.45f + 0.4f * h));
            canvas.roundedRectangleBorder(px(kOut), px(kAxis - 80.0f), px(5.0f), px(160.0f), px(2.5f),
                                          std::max(1.0f, px(0.7f)));
            const auto meter = [&](float x, float db) {
                const float level = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
                canvas.setColor(colour::inkA(0.14f));
                canvas.rectangle(px(x), px(kAxis - 70.0f), std::max(1.0f, px(1.6f)), px(140.0f));
                canvas.setColor(db > -0.3f ? colour::alert : colour::inkA(0.95f));
                canvas.rectangle(px(x), px(kAxis - 70.0f + 140.0f * (1.0f - level)), std::max(1.0f, px(1.6f)),
                                 px(140.0f * level));
            };
            meter(kOut + 20.0f, peakL_);
            meter(kOut + 27.0f, peakR_);
            const float peak = std::max(peakL_, peakR_);
            char buf[16];
            if (peak < -90.0f)
                std::snprintf(buf, sizeof buf, "-inf");
            else
                std::snprintf(buf, sizeof buf, "%.1f", static_cast<double>(peak));
            text(canvas, context_, buf, px(kOut + 40.0f), px(kAxis - 7.0f), px(64.0f), px(18.0f), 15.0f, 1.0f);
            caps(canvas, context_, tel.gainReductionDb > 0.1f ? "LIMITING" : "PEAK", px(kOut + 40.0f),
                 px(kAxis + 12.0f), px(12.0f), tel.gainReductionDb > 0.1f ? 1.0f : 0.45f, 8.0f, visage::Font::kLeft,
                 0.0f, tel.gainReductionDb > 0.1f ? colour::alert : colour::ink);
            carriage(canvas, Elem::output, kOut + 2.0f, kAxis + 82.0f, "OUT",
                     formatValue(spec(ParamId::outputGain), get(ParamId::outputGain)));
        }

        // The focus connector drops from the selected carriage into the deck.
        if (context_.focus != Focus::motion && context_.focus != Focus::library) {
            const float x = focusX_.value;
            seg(canvas, x, kRail + 46.0f, x, height() / context_.scale, 0.8f, colour::inkA(0.35f));
            const float d = px(4.4f);
            canvas.setColor(colour::ink);
            canvas.circle(px(x) - d * 0.5f, height() - d * 0.5f - px(0.5f), d);
        }
        hline(canvas, 0.0f, height() - 0.5f, width(), 1.0f, colour::inkA(0.07f));
    }

    ChipRect playRect() const { return {px(394.0f), px(23.0f), px(86.0f), px(22.0f)}; }
    ChipRect holdRect() const { return {px(486.0f), px(23.0f), px(46.0f), px(22.0f)}; }
    int chipAt(float x, float y) const {
        if (playRect().contains(x, y))
            return 0;
        if (holdRect().contains(x, y))
            return 1;
        return -1;
    }

    void drawTouchChips(visage::Canvas& canvas) const {
        const auto& t = context_.theme;
        const auto drawChip = [&](const ChipRect& r, const char* label, bool on, bool hov) {
            canvas.setColor(on ? t.accentA(0.22f) : t.inkA(hov ? 0.09f : 0.04f));
            canvas.roundedRectangle(r.x, r.y, r.w, r.h, px(4.0f));
            canvas.setColor(on ? t.accentA(0.75f) : t.inkA(hov ? 0.24f : 0.12f));
            canvas.roundedRectangleBorder(r.x, r.y, r.w, r.h, px(4.0f), 1.0f);
            text(canvas, context_, label, r.x, r.y + px(3.5f), r.w, r.h - px(6.0f), 9.0f,
                 on ? 0.98f : (hov ? 0.82f : 0.54f), Weight::semibold, visage::Font::kCenter);
        };
        drawChip(playRect(), kChordShort[static_cast<std::size_t>(touch_.chord())], touch_.enabled(), hoverChip_ == 0);
        drawChip(holdRect(), "HOLD", touch_.held(), hoverChip_ == 1);
    }

    StageSpectra spectra_;
    TokenRow& route_;
    SourceStrip& motion_;
    hba::kit::TouchAudition touch_;
    std::unique_ptr<hba::kit::Hotspot> playSpot_, holdSpot_;
    std::vector<hba::kit::Hotspot*> touchRow_;
    int hoverChip_ = -1;
    visage::BloomPostEffect bloom_; // declared before the layer that uses it, so it outlives it
    visage::Frame beamLayer_, glassLayer_;

    Xf f1_, f2_, sat_;
    Spring branch_, splitX_, sumX_, cut1_, cut2_, drive_, focusX_;
    std::array<Smooth, kElems> hover_{}, select_{};
    Elem hoverElem_ = Elem::none, dragElem_ = Elem::none;
    float sideTravel_ = 0.0f;
    bool sideOpen_ = false;
    float lastX_ = 0.0f, lastY_ = 0.0f;

    struct Pulse {
        float x = 0.0f, strength = 0.0f;
    };
    struct Mote {
        float x = 0.0f, speed = 0.0f, spec = 0.0f, size = 1.0f, phase = 0.0f, rate = 1.0f;
        int lane = 0;
    };
    std::array<Pulse, 6> pulses_{};
    std::size_t pulseCount_ = 0;
    std::array<Mote, 44> motes_{};
    int lastVoices_ = 0, lastNote_ = -1;
    float lastEnergy_ = 0.0f;
    float front_ = 0.0f;
    float lastTail_ = 0.0f;
    bool frontActive_ = false, beamOn_ = false;
    mutable visage::Gradient dark_;
    float peakL_ = -96.0f, peakR_ = -96.0f;
    float signature_ = 0.0f;
    bool wasLit_ = false, primed_ = false, layoutPrimed_ = false;
};

} // namespace

std::unique_ptr<Panel> makeBench(Context& context) { return std::make_unique<Bench>(context); }

} // namespace vl::ui
