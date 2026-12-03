// SPDX-License-Identifier: GPL-3.0-or-later
// Shared Visage parameter control bases, buttons, toggle pills, and stereo output meter primitives.
#pragma once

#include <hba/ui/accessible_controls.h>

#include <hba/ui/theme.h>
#include <visage/ui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace hba::ui {

#if defined(__linux__)
void releasePointerForFileDrag(visage::Frame& source, const visage::MouseEvent& event);
#endif

inline constexpr float kUiPi = 3.14159265f;

inline std::string withoutUnit(std::string text) {
    const auto space = text.find(' ');
    return space == std::string::npos ? text : text.substr(0, space);
}

inline std::size_t utf8CodePoints(std::string_view text) {
    return static_cast<std::size_t>(std::count_if(
        text.begin(), text.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xc0u) != 0x80u; }));
}

inline void drawTogglePill(visage::Canvas& canvas, float scale, float w, float h, bool on, unsigned accent,
                           bool highlightOffTrack = false) {
    const float pillWidth = 24.0f * scale;
    const float pillHeight = 13.0f * scale;
    const float inset = 2.0f * scale;
    const float x = w - pillWidth;
    const float y = (h - pillHeight) * 0.5f;
    canvas.setColor(on ? accent : (highlightOffTrack ? colour::textDim : colour::track));
    canvas.roundedRectangle(x, y, pillWidth, pillHeight, pillHeight * 0.5f);
    canvas.setColor(on ? colour::window : colour::textDim);
    const float dot = pillHeight - 2.0f * inset;
    canvas.circle(on ? x + pillWidth - inset - dot : x + inset, y + inset, dot);
}

namespace meter {
inline constexpr float kHeight = 5.0f;
inline constexpr float kPitch = 11.0f;
inline constexpr float kReductionHeight = 3.0f;
inline constexpr float kReadoutWidth = 54.0f;
inline constexpr float kFloorDb = -48.0f;
inline constexpr float kReductionRangeDb = 12.0f;
inline constexpr float kReductionVisibleDb = 0.1f;
inline constexpr float kTotalDesignHeight = 2.0f * kPitch + kReductionHeight;

inline float position(float db) { return std::clamp((db - kFloorDb) / -kFloorDb, 0.0f, 1.0f); }
} // namespace meter

inline constexpr float kMeterSilenceDb = -100.0f;

// Linear peak to dB for meters: anything at or below 1e-5 (and non-finite input) reads -100 dB.
inline float linearToDb(float linear) noexcept {
    return std::isfinite(linear) && linear > 1.0e-5f ? 20.0f * std::log10(linear) : kMeterSilenceDb;
}

// Frame-rate-independent top-bar meter ballistics for drawStereoOutputMeter. Peaks rise instantly
// and fall at fallDbPerSecond; gain reduction (a positive dB magnitude) rises instantly and releases
// exponentially with time constant releaseSeconds. At 60 Hz the defaults come to about 1.25 dB and
// x0.85 per tick. Call update() once per UI tick.
class PeakHoldMeter {
  public:
    float fallDbPerSecond = 75.0f;
    float releaseSeconds = 0.1f;

    // Measures the time since the previous call itself (the first call assumes one 60 Hz tick).
    void update(float linearPeakLeft, float linearPeakRight, float reductionDb) noexcept {
        const auto now = std::chrono::steady_clock::now();
        const float dt = primed_ ? std::chrono::duration<float>(now - last_).count() : kNominalTickSeconds;
        last_ = now;
        primed_ = true;
        update(linearPeakLeft, linearPeakRight, reductionDb, dt);
    }

    // Advances by an explicit step (clamped to 0..0.25 s), for tests and offline rendering.
    void update(float linearPeakLeft, float linearPeakRight, float reductionDb, float dtSeconds) noexcept {
        const float dt = std::isfinite(dtSeconds) ? std::clamp(dtSeconds, 0.0f, kMaxStepSeconds) : 0.0f;
        const float fall = std::max(0.0f, fallDbPerSecond) * dt;
        peakDbLeft_ = std::max(linearToDb(linearPeakLeft), std::max(kMeterSilenceDb, peakDbLeft_ - fall));
        peakDbRight_ = std::max(linearToDb(linearPeakRight), std::max(kMeterSilenceDb, peakDbRight_ - fall));
        const float release = releaseSeconds > 0.0f ? std::exp(-dt / releaseSeconds) : 0.0f;
        const float next = std::isfinite(reductionDb) ? std::max(0.0f, reductionDb) : 0.0f;
        reductionDb_ = std::max(next, reductionDb_ * release);
    }

    float peakDbLeft() const noexcept { return peakDbLeft_; }
    float peakDbRight() const noexcept { return peakDbRight_; }
    float reductionDb() const noexcept { return reductionDb_; }

  private:
    static constexpr float kNominalTickSeconds = 1.0f / 60.0f;
    static constexpr float kMaxStepSeconds = 0.25f;

    float peakDbLeft_ = kMeterSilenceDb;
    float peakDbRight_ = kMeterSilenceDb;
    float reductionDb_ = 0.0f;
    std::chrono::steady_clock::time_point last_{};
    bool primed_ = false;
};

inline void drawStereoOutputMeter(visage::Canvas& canvas, float scale, float pad, float panelWidth, float peakDbLeft,
                                  float peakDbRight, float gainReductionDb, float ceilingDb, unsigned alertArgb) {
    const float barWidth = panelWidth - 2.0f * pad - meter::kReadoutWidth * scale;
    const float barHeight = meter::kHeight * scale;
    const float radius = 0.5f * barHeight;

    const auto drawBar = [&](float y, float db) {
        canvas.setColor(colour::track);
        canvas.roundedRectangle(pad, y, barWidth, barHeight, radius);

        const float level = barWidth * meter::position(db);
        if (level <= 0.0f)
            return;
        canvas.setColor(colour::withAlpha(colour::text, 0.85f));
        canvas.roundedRectangle(pad, y, level, barHeight, radius);

        const float limit = barWidth * meter::position(ceilingDb);
        if (db > ceilingDb && level > limit) {
            canvas.setColor(alertArgb);
            canvas.rightRoundedRectangle(pad + limit, y, level - limit, barHeight, radius);
        }
    };

    drawBar(pad, peakDbLeft);
    drawBar(pad + meter::kPitch * scale, peakDbRight);

    const float reduction = std::clamp(gainReductionDb, 0.0f, meter::kReductionRangeDb);
    if (reduction > meter::kReductionVisibleDb) {
        const float thickness = meter::kReductionHeight * scale;
        const float length = barWidth * reduction / meter::kReductionRangeDb;
        canvas.setColor(alertArgb);
        canvas.roundedRectangle(pad + barWidth - length, pad + 2.0f * meter::kPitch * scale, length, thickness,
                                0.5f * thickness);
    }

    const float peak = std::max(peakDbLeft, peakDbRight);
    char text[16];
    if (peak <= meter::kFloorDb * 2.0f)
        std::snprintf(text, sizeof text, "-inf dB");
    else
        std::snprintf(text, sizeof text, "%.1f dB", static_cast<double>(peak));
    drawLabel(canvas, scale, text, pad + barWidth, pad, meter::kReadoutWidth * scale,
              (meter::kPitch + meter::kHeight) * scale, peak > ceilingDb ? alertArgb : colour::text,
              visage::Font::kRight, type::label, Weight::regular);
}

namespace detail {
template <typename SpecT> constexpr float specMin(const SpecT& s) noexcept {
    if constexpr (requires { s.min; })
        return s.min;
    else
        return s.low;
}

template <typename ParamIdT> const auto& lookupParamSpec(ParamIdT id) {
    if constexpr (requires { spec(id); })
        return spec(id);
    else
        return specOf(id);
}

template <typename SpecT> float clampParamValue(const SpecT& s, float value) {
    if constexpr (requires { clampToRange(s, value); })
        return clampToRange(s, value);
    else
        return clampValue(s, value);
}
} // namespace detail

// The keyboard focus cue: a quiet hairline, so it marks the control without hiding what it shows.
inline void drawKeyboardFocus(visage::Canvas& canvas, const visage::Frame& control, float scale) {
    if (!control.hasKeyboardFocus())
        return;
    canvas.setColor(colour::withAlpha(colour::text, 0.42f));
    canvas.roundedRectangleBorder(0, 0, control.width(), control.height(), 4 * scale, std::max(1.0f, 1.0f * scale));
}

// Focus reached from the keyboard shows the cue; focus taken by a click does not, as with
// :focus-visible on the web. A control that was clicked also leaves Return and Space to the host
// (Space is a DAW's transport), keeping only its own arrow nudges. A click is remembered across the
// window losing and regaining focus (which hands focus back without a click); using the keyboard on
// the control brings the cue back.
struct FocusVisibility {
    bool visible = false;
    bool byClick = false;
    void changed(bool focused, bool clicked) {
        if (focused && clicked)
            byClick = true;
        visible = focused && !byClick;
    }
    void keyboardUsed() {
        byClick = false;
        visible = true;
    }
};

struct ParamControlMetrics {
    float dragRange = 180.0f;
    float fineScale = 0.1f;
    float wheelStep = 0.01f;
};

template <typename ContextT, typename ParamIdT, typename ParamSpecT, typename ParamKindT,
          ParamControlMetrics Metrics = ParamControlMetrics{}>
class ParamFrameBase : public visage::Frame, public Live, public ParameterControl {
  public:
    ParamFrameBase(ContextT& context, ParamIdT id, unsigned accent)
        : context_(context), accent_(accent), id_(id), spec_(detail::lookupParamSpec(id)) {
        setName(std::string(spec_.name));
        setAcceptsKeystrokes(true);
        context_.live.push_back(this);
    }

    ~ParamFrameBase() override { std::erase(context_.live, static_cast<Live*>(this)); }

    ParamIdT id() const { return id_; }
    const ParamSpecT& spec() const { return spec_; }
    float value() const { return context_.model.get(id_); }
    float normalised() const { return toNormalised(spec_, value()); }
    std::string text() const { return formatValue(spec_, value()); }

    std::string_view parameterKey() const override { return spec_.key; }
    std::string valueText() const override { return text(); }
    void setFromNormalised(float v) override { commit(fromNormalised(spec_, v)); }

    void setAccent(unsigned accent) {
        if (accent == accent_)
            return;
        accent_ = accent;
        redraw();
    }

    void tick() override {
        if (value() != drawn_)
            redraw();
    }

    void draw(visage::Canvas& canvas) final {
        drawn_ = value();
        paint(canvas);
        if (focusCue_.visible)
            drawKeyboardFocus(canvas, *this, context_.scale);
    }

    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }

    bool keyPress(const visage::KeyEvent& key) override {
        if (key.isMainModifier())
            return false;
        using Key = visage::KeyCode;
        const auto code = key.keyCode();
        if (code != Key::Left && code != Key::Right && code != Key::Up && code != Key::Down)
            return false;
        const float direction = code == Key::Left || code == Key::Down ? -1.0f : 1.0f;
        nudge(direction * Metrics.wheelStep * (key.isShiftDown() ? Metrics.fineScale : 1.0f));
        if (!focusCue_.visible) {
            focusCue_.keyboardUsed();
            redraw();
        }
        return true;
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        redraw();
    }

    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        if (e.repeatClickCount() >= 2)
            return commit(spec_.def);
        if (spec_.kind == ParamKindT::toggle)
            return commit(value() >= 0.5f ? 0.0f : 1.0f);
        if (spec_.kind == ParamKindT::choice)
            return showMenu();

        dragging_ = true;
        dragPosition_ = normalised();
        lastY_ = e.position.y;
        context_.model.begin(id_);
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        const float step =
            (lastY_ - e.position.y) / context_.px(Metrics.dragRange) * (e.isShiftDown() ? Metrics.fineScale : 1.0f);
        lastY_ = e.position.y;
        dragPosition_ = std::clamp(dragPosition_ + step, 0.0f, 1.0f);
        context_.model.set(id_, fromNormalised(spec_, dragPosition_));
        redraw();
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (!dragging_)
            return;
        dragging_ = false;
        context_.model.end(id_);
        redraw();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (e.wheel_delta_y == 0.0f)
            return false;
        const float direction = e.wheel_delta_y > 0.0f ? 1.0f : -1.0f;
        nudge(direction * Metrics.wheelStep * (e.isShiftDown() ? Metrics.fineScale : 1.0f));
        return true;
    }

  protected:
    virtual void paint(visage::Canvas& canvas) = 0;

    bool active() const { return hovered_ || dragging_; }

    void commit(float real) {
        context_.model.begin(id_);
        context_.model.set(id_, detail::clampParamValue(spec_, real));
        context_.model.end(id_);
        redraw();
    }

    // A discrete step (mouse-wheel notch, arrow key). Models that implement beginNudge(id) get it
    // instead of begin(id) so they can coalesce a burst on one control into a single undo step
    // (History::pushCoalesced with hba::studio::parameterTag(id)) while drags and clicks, which
    // still call begin(id), stay one step each. Without the hook a nudge is a plain begin/set/end.
    void nudge(float normalisedDelta) {
        const float target = spec_.kind == ParamKindT::continuous
                                 ? fromNormalised(spec_, std::clamp(normalised() + normalisedDelta, 0.0f, 1.0f))
                                 : value() + (normalisedDelta > 0.0f ? 1.0f : -1.0f);
        if constexpr (requires { context_.model.beginNudge(id_); }) {
            context_.model.beginNudge(id_);
            context_.model.set(id_, detail::clampParamValue(spec_, target));
            context_.model.end(id_);
            redraw();
        } else {
            commit(target);
        }
    }

    void showMenu() {
        visage::PopupMenu menu;
        for (std::size_t i = 0; i < spec_.choices.size(); ++i)
            menu.addOption(static_cast<int>(i), std::string(spec_.choices[i]));
        menu.onSelection() = [this](int index) { commit(static_cast<float>(index)); };
        menu.show(this);
    }

    ContextT& context_;
    unsigned accent_;

  private:
    ParamIdT id_;
    const ParamSpecT& spec_;
    float drawn_ = -1.0e30f;
    float dragPosition_ = 0.0f;
    float lastY_ = 0.0f;
    bool hovered_ = false;
    bool dragging_ = false;
    FocusVisibility focusCue_;
};

template <typename ParamFrameT> class StandardKnob final : public ParamFrameT {
  public:
    struct Face {
        std::string text;
        float position = 0.0f;
        bool operator==(const Face&) const = default;
    };
    using FaceProvider = std::function<Face(const StandardKnob&)>;
    using ModProvider = std::function<float()>;

    using ParamFrameT::ParamFrameT;

    Face valueFace() const { return {withoutUnit(this->text()), this->normalised()}; }

    void setFace(FaceProvider provider) {
        provider_ = std::move(provider);
        this->redraw();
    }

    void setModProvider(ModProvider provider) {
        modProvider_ = std::move(provider);
        this->redraw();
    }

    void tick() override {
        if (provider_ && face() != drawnFace_)
            this->redraw();
        if (modProvider_) {
            const float live = std::clamp(modProvider_(), 0.0f, 1.0f);
            if (std::abs(live - drawnMod_) > 0.002f)
                this->redraw();
        }
        ParamFrameT::tick();
    }

  private:
    Face face() const { return provider_ ? provider_(*this) : valueFace(); }

    void paint(visage::Canvas& canvas) override {
        drawnFace_ = face();
        const float scale = this->context_.scale;
        const float labelHeight = 16.0f * scale;
        const float diameter = std::min(this->width(), this->height() - labelHeight);
        const float x = (this->width() - diameter) * 0.5f;
        const float thickness = 3.0f * scale;

        constexpr float sweep = 1.5f * kUiPi;
        constexpr float start = 0.75f * kUiPi;
        const float position = std::clamp(drawnFace_.position, 0.0f, 1.0f);
        const float origin = detail::specMin(this->spec()) < 0.0f ? 0.5f : 0.0f;
        const float from = std::min(origin, position);
        const float to = std::max(origin, position);

        canvas.setColor(colour::track);
        canvas.roundedArc(x, 0.0f, diameter, thickness, start + sweep * 0.5f, sweep * 0.5f);
        if (to - from > 0.001f) {
            canvas.setColor(this->accent_);
            canvas.roundedArc(x, 0.0f, diameter, thickness, start + sweep * (from + to) * 0.5f,
                              sweep * (to - from) * 0.5f);
        }

        if (modProvider_) {
            const float modPos = std::clamp(modProvider_(), 0.0f, 1.0f);
            drawnMod_ = modPos;
            if (std::abs(modPos - position) > 0.004f) {
                const float mFrom = std::min(position, modPos);
                const float mTo = std::max(position, modPos);
                const float ghostThick = 2.0f * scale;
                canvas.setColor(colour::withAlpha(colour::text, 0.82f));
                canvas.roundedArc(x, 0.0f, diameter, ghostThick, start + sweep * (mFrom + mTo) * 0.5f,
                                  sweep * (mTo - mFrom) * 0.5f);
                const float angle = start + sweep * modPos;
                const float radius = diameter * 0.5f - thickness * 0.5f;
                const float cx = x + diameter * 0.5f + radius * std::cos(angle);
                const float cy = diameter * 0.5f + radius * std::sin(angle);
                const float dot = 4.0f * scale;
                canvas.setColor(colour::text);
                canvas.circle(cx - dot * 0.5f, cy - dot * 0.5f, dot);
            }
        }

        const float textSize = utf8CodePoints(drawnFace_.text) > 3 ? type::small : type::title;
        drawLabel(canvas, scale, drawnFace_.text, 0.0f, 0.0f, this->width(), diameter, colour::text,
                  visage::Font::kCenter, textSize, Weight::medium);
        drawLabel(canvas, scale, std::string(this->spec().name), 0.0f, this->height() - labelHeight, this->width(),
                  labelHeight, this->active() ? colour::text : colour::textDim, visage::Font::kCenter);
    }

    FaceProvider provider_;
    Face drawnFace_;
    ModProvider modProvider_;
    float drawnMod_ = -1.0f;
};

template <typename ParamFrameT, typename ParamKindT> class StandardRow final : public ParamFrameT {
  public:
    using ModProvider = std::function<float()>;
    using TextProvider = std::function<std::string(float)>;

    template <typename ContextT, typename ParamIdT>
    StandardRow(ContextT& context, ParamIdT id, unsigned accent, std::string label = {}, bool bar = false)
        : ParamFrameT(context, id, accent), label_(label.empty() ? std::string(this->spec().name) : std::move(label)),
          bar_(bar) {}

    void setModProvider(ModProvider provider) {
        modProvider_ = std::move(provider);
        this->redraw();
    }

    void setTextProvider(TextProvider provider) {
        textProvider_ = std::move(provider);
        this->redraw();
    }

    void tick() override {
        if (modProvider_ && bar_ && this->spec().kind != ParamKindT::toggle) {
            const float live = std::clamp(modProvider_(), 0.0f, 1.0f);
            if (std::abs(live - drawnMod_) > 0.002f)
                this->redraw();
        }
        if (textProvider_) {
            const std::string liveText = textProvider_(this->value());
            if (liveText != drawnText_) {
                drawnText_ = liveText;
                this->redraw();
            }
        }
        ParamFrameT::tick();
    }

  private:
    void paint(visage::Canvas& canvas) override {
        const float scale = this->context_.scale;
        const float w = this->width();
        const float h = this->height();
        drawLabel(canvas, scale, label_, 0.0f, 0.0f, w, h, this->active() ? colour::text : colour::textDim);

        if (this->spec().kind == ParamKindT::toggle) {
            drawTogglePill(canvas, scale, w, h, this->value() >= 0.5f, this->accent_, false);
            return;
        }

        float valueRight = w;
        if (this->spec().kind == ParamKindT::choice) {
            const float half = 3.0f * scale;
            canvas.setColor(this->active() ? colour::text : colour::textFaint);
            canvas.triangleDown(w - 2.0f * half, (h - half) * 0.5f, half);
            valueRight = w - 2.0f * half - 5.0f * scale;
        }
        const std::string valueTxt = textProvider_ ? textProvider_(this->value()) : this->text();
        drawnText_ = valueTxt;
        drawLabel(canvas, scale, valueTxt, 0.0f, 0.0f, valueRight, h, colour::text, visage::Font::kRight, type::label,
                  Weight::regular);

        if (bar_) {
            const float thickness = 2.0f * scale;
            canvas.setColor(colour::track);
            canvas.roundedRectangle(0.0f, h - thickness, w, thickness, thickness * 0.5f);
            const float origin = detail::specMin(this->spec()) < 0.0f ? 0.5f : 0.0f;
            const float from = std::min(origin, this->normalised());
            const float to = std::max(origin, this->normalised());
            canvas.setColor(this->accent_);
            canvas.roundedRectangle(w * from, h - thickness, w * (to - from), thickness, thickness * 0.5f);
            if (modProvider_) {
                const float modPos = std::clamp(modProvider_(), 0.0f, 1.0f);
                drawnMod_ = modPos;
                if (std::abs(modPos - this->normalised()) > 0.004f) {
                    const float mFrom = std::min(this->normalised(), modPos);
                    const float mTo = std::max(this->normalised(), modPos);
                    canvas.setColor(colour::withAlpha(colour::text, 0.85f));
                    canvas.roundedRectangle(w * mFrom, h - thickness, w * (mTo - mFrom), thickness, thickness * 0.5f);
                    const float dot = 3.6f * scale;
                    canvas.setColor(colour::text);
                    canvas.circle(w * modPos - dot * 0.5f, h - thickness * 0.5f - dot * 0.5f, dot);
                }
            }
        }
    }

    std::string label_;
    bool bar_;
    ModProvider modProvider_;
    TextProvider textProvider_;
    std::string drawnText_;
    float drawnMod_ = -1.0f;
};

template <typename ParamFrameT> class StandardChip final : public ParamFrameT {
  public:
    using ParamFrameT::ParamFrameT;

    void setTextOverride(std::string text) {
        if (text == textOverride_)
            return;
        textOverride_ = std::move(text);
        this->redraw();
    }

  private:
    void paint(visage::Canvas& canvas) override {
        const std::string label = textOverride_.empty() ? this->text() : textOverride_;
        drawChip(canvas, this->context_.scale, label, this->width(), this->height(),
                 this->active() ? colour::text : this->accent_);
    }

    std::string textOverride_;
};

// Look of a HeroKnob, in design pixels / alpha.
struct HeroKnobStyle {
    float minDial = 36.0f;   // smallest dial diameter
    float wellAlpha = 0.72f; // alpha of the dark well inside the dial
    float valueSize = 12.6f; // centre readout type size
};

// Large luminous macro dial: an accent arc over a dark well, a value readout in the centre (optionally a
// main + second line from text providers) and the uppercase parameter name underneath.
template <typename ParamFrameT, HeroKnobStyle Style = HeroKnobStyle{}> class HeroKnob final : public ParamFrameT {
  public:
    using ParamFrameT::ParamFrameT;

    void setMainTextProvider(std::function<std::string(float)> fn) {
        mainProvider_ = std::move(fn);
        this->redraw();
    }

    void setSubTextProvider(std::function<std::string(float)> fn) {
        subProvider_ = std::move(fn);
        this->redraw();
    }

  private:
    void paint(visage::Canvas& canvas) override {
        const float sc = this->context_.scale;
        const bool lit = this->active();
        const unsigned accent = this->accent_;
        const float w = this->width();
        const float h = this->height();
        const float titleH = 18.0f * sc;
        const float dialMax = std::min(w - 10.0f * sc, h - titleH - 4.0f * sc);
        const float d = std::max(Style.minDial * sc, dialMax);
        const float cx = w * 0.5f;
        const float cy = d * 0.5f + 2.0f * sc;
        const float rx = cx - d * 0.5f;
        const float ry = cy - d * 0.5f;

        canvas.setColor(colour::withAlpha(colour::window, Style.wellAlpha));
        canvas.circle(rx + 6.0f * sc, ry + 6.0f * sc, d - 12.0f * sc);
        canvas.setColor(colour::withAlpha(colour::edge, lit ? 0.95f : 0.65f));
        canvas.ring(rx + 6.0f * sc, ry + 6.0f * sc, d - 12.0f * sc, 1.0f * sc);

        constexpr float sweep = 1.5f * kUiPi;
        constexpr float start = 0.75f * kUiPi;
        const float pos = std::clamp(this->normalised(), 0.0f, 1.0f);
        const float origin = detail::specMin(this->spec()) < 0.0f ? 0.5f : 0.0f;
        const float from = std::min(origin, pos);
        const float to = std::max(origin, pos);
        const float thick = 4.2f * sc;

        canvas.setColor(colour::track);
        canvas.roundedArc(rx, ry, d, thick, start + sweep * 0.5f, sweep * 0.5f);

        // Soft outer halo + crisp luminous arc
        if (to - from > 0.002f) {
            canvas.setColor(colour::withAlpha(accent, lit ? 0.24f : 0.14f));
            canvas.roundedArc(rx - 1.5f * sc, ry - 1.5f * sc, d + 3.0f * sc, thick + 3.0f * sc,
                              start + sweep * (from + to) * 0.5f, sweep * (to - from) * 0.5f);
            canvas.setColor(accent);
            canvas.roundedArc(rx, ry, d, thick, start + sweep * (from + to) * 0.5f, sweep * (to - from) * 0.5f);
        }

        const float angle = start + sweep * pos;
        const float radius = d * 0.5f - thick * 0.5f;
        const float dot = 5.4f * sc;
        canvas.setColor(colour::text);
        canvas.circle(cx + radius * std::cos(angle) - dot * 0.5f, cy + radius * std::sin(angle) - dot * 0.5f, dot);

        const std::string valueText = mainProvider_ ? mainProvider_(this->value()) : this->text();
        const std::string sub = subProvider_ ? subProvider_(this->value()) : std::string{};
        if (!sub.empty()) {
            drawLabel(canvas, sc, valueText, 0.0f, ry + d * 0.30f, w, 17.0f * sc, colour::text, visage::Font::kCenter,
                      Style.valueSize, Weight::semibold);
            drawLabel(canvas, sc, sub, 0.0f, ry + d * 0.53f, w, 14.0f * sc, accent, visage::Font::kCenter, 10.4f,
                      Weight::semibold);
        } else {
            drawLabel(canvas, sc, valueText, 0.0f, ry, w, d, colour::text, visage::Font::kCenter, Style.valueSize,
                      Weight::semibold);
        }

        std::string title(this->spec().name);
        for (char& ch : title) {
            if (ch >= 'a' && ch <= 'z')
                ch = static_cast<char>(ch - 'a' + 'A');
        }
        drawLabel(canvas, sc, title, 0.0f, h - titleH, w, titleH, lit ? colour::text : colour::textDim,
                  visage::Font::kCenter, 10.2f, Weight::semibold);
    }

    std::function<std::string(float)> mainProvider_;
    std::function<std::string(float)> subProvider_;
};

template <typename ContextT> class ActionButtonBase : public visage::Frame, public ActionControl {
  public:
    ActionButtonBase(ContextT& ctx, std::string label, std::function<void()> onClick = {})
        : context_(ctx), label_(std::move(label)), onClick_(std::move(onClick)) {
        setName(label_);
        setAcceptsKeystrokes(true);
        onDraw() += [this](visage::Canvas& canvas) {
            if (focusCue_.visible)
                drawKeyboardFocus(canvas, *this, context_.scale);
        };
    }

    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }

    void setEnabledState(bool enabled) {
        if (enabled_ == enabled)
            return;
        enabled_ = enabled;
        if (!enabled)
            pressed_ = hovered_ = false;
        setAcceptsKeystrokes(enabled);
        redraw();
    }

    void activate() override {
        if (enabled_ && onClick_)
            onClick_();
    }
    void setAccessibilityPrefix(std::string prefix) {
        accessibilityPrefix_ = std::move(prefix);
        updateAccessibleName();
    }
    void updateAccessibleName() {
        setName(accessibilityPrefix_.empty() ? label_ : accessibilityPrefix_ + " " + label_);
    }

    void setDragReady(bool ready) { dragReady_ = ready; }
    void setAlternateAction(std::function<void()> fn) { alternate_ = std::move(fn); }

    bool keyPress(const visage::KeyEvent& key) override {
        if (!enabled_ || key.isMainModifier() || focusCue_.byClick) // after a click, Space is the host's
            return false;
        if (key.keyCode() != visage::KeyCode::Return && key.keyCode() != visage::KeyCode::Space)
            return false;
        if (!key.isRepeat()) {
            if (key.isShiftDown() && alternate_)
                alternate_();
            else
                activate();
        }
        return true;
    }

    void setLabel(std::string next) {
        if (label_ != next) {
            label_ = std::move(next);
            updateAccessibleName();
            redraw();
        }
    }

    void setAccent(unsigned argb) {
        if (accent_ != argb) {
            accent_ = argb;
            redraw();
        }
    }

    void setActive(bool on) {
        if (active_ != on) {
            active_ = on;
            redraw();
        }
    }

    void setOnRightClick(std::function<void()> cb) { onRightClick_ = std::move(cb); }
    void setOnDragOut(std::function<void()> cb) { onDragOut_ = std::move(cb); }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = enabled_;
        redraw();
    }

    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (!enabled_)
            return;
        // No requestKeyboardFocus() here: Visage focuses a clicked frame that takes keystrokes, and
        // says it was a click, so the cue stays hidden and Space stays with the host.
        if (e.shouldTriggerPopup()) {
            if (onRightClick_)
                onRightClick_();
            return;
        }
        pressed_ = true;
        draggedOut_ = false;
        pressPos_ = e.position;
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!pressed_ || !dragReady_ || draggedOut_ || !onDragOut_)
            return;
        const float dx = e.position.x - pressPos_.x;
        const float dy = e.position.y - pressPos_.y;
        const float thresh = context_.px(5.0f);
        if (dx * dx + dy * dy >= thresh * thresh) {
            draggedOut_ = true;
            pressed_ = false;
            redraw();
#if defined(__linux__)
            releasePointerForFileDrag(*this, e);
#endif
            onDragOut_();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        const bool fire = enabled_ && pressed_ && !draggedOut_ && localBounds().contains(e.position);
        pressed_ = false;
        draggedOut_ = false;
        redraw();
        if (fire && onClick_)
            onClick_();
    }

  protected:
    ContextT& context_;
    std::string label_;
    unsigned accent_ = colour::text;
    bool enabled_ = true;
    std::string accessibilityPrefix_;
    bool dragReady_ = true;
    bool active_ = false;
    bool hovered_ = false;
    bool pressed_ = false;
    bool draggedOut_ = false;
    FocusVisibility focusCue_;
    visage::Point pressPos_{};
    std::function<void()> alternate_;
    std::function<void()> onClick_;
    std::function<void()> onRightClick_;
    std::function<void()> onDragOut_;
};

template <typename Button, typename State> void syncWavExport(Button& button, State state) {
    const bool ready = state == State::ready;
    button.setDragReady(ready);
    button.setEnabledState(state != State::rendering);
    button.setActive(ready);
    switch (state) {
    case State::ready:
        button.setLabel("Drag WAV");
        break;
    case State::rendering:
        button.setLabel("Rendering");
        break;
    case State::failed:
        button.setLabel("Retry WAV");
        break;
    case State::idle:
        button.setLabel("Bounce WAV");
        break;
    }
}

// Look of a PillButton; the defaults are Datum's and Prism Vein's (Lineage and Valence pass their own).
struct PillStyle {
    float activeFill = 0.86f;   // accent alpha when active
    float pressedFill = 0.92f;  // accent alpha when active and pressed
    float hoverFill = 0.16f;    // accent alpha when hovered and inactive
    float activeBorder = 0.96f; // border accent alpha when active
    float hoverBorder = 0.50f;  // border accent alpha when hovered
    unsigned activeInk = 0xff090c12u;
};

// Accent pill button: a filled accent pill when active, an accent-tinted outline on hover, accent
// text otherwise. setFontSize() changes the label's design size (default type::label).
template <typename ContextT, PillStyle Style = PillStyle{}> class PillButton : public ActionButtonBase<ContextT> {
  public:
    using Base = ActionButtonBase<ContextT>;
    using Base::Base;

    void setFontSize(float designSize) {
        fontSize_ = designSize;
        this->redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const float px = this->context_.scale;
        const bool active = this->active_;
        const bool hovered = this->hovered_;
        const unsigned accent = this->accent_;
        const unsigned fill =
            active ? colour::withAlpha(accent, this->pressed_ ? Style.pressedFill : Style.activeFill)
                   : (this->pressed_ ? colour::track
                                     : (hovered ? colour::withAlpha(accent, Style.hoverFill) : colour::raised));
        const unsigned ink = active ? Style.activeInk : (hovered ? colour::text : accent);
        drawPanel(canvas, px, 0.0f, 0.0f, this->width(), this->height(), fill, metric::radiusSmall);
        if (active || hovered) {
            canvas.setColor(colour::withAlpha(accent, active ? Style.activeBorder : Style.hoverBorder));
            canvas.roundedRectangleBorder(0.0f, 0.0f, this->width(), this->height(), metric::radiusSmall * px,
                                          1.0f * px);
        }
        drawLabel(canvas, px, this->label_, 4.0f * px, 0.0f, this->width() - 8.0f * px, this->height(), ink,
                  visage::Font::kCenter, fontSize_, active ? Weight::semibold : Weight::medium);
    }

  private:
    float fontSize_ = type::label;
};

template <typename ContextT> class StudioButton : public ActionButtonBase<ContextT> {
  public:
    using Base = ActionButtonBase<ContextT>;
    using Base::Base;
    void draw(visage::Canvas& canvas) override {
        drawPanel(canvas, this->context_.scale, 0.0f, 0.0f, this->width(), this->height(),
                  this->pressed_ ? colour::track : colour::raised, metric::radiusSmall);
        drawLabel(canvas, this->context_.scale, this->label_, 0.0f, 0.0f, this->width(), this->height(),
                  this->hovered_ ? colour::text : this->accent_, visage::Font::kCenter);
    }
};

} // namespace hba::ui
