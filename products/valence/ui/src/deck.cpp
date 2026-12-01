// SPDX-License-Identifier: AGPL-3.0-or-later
// The focus deck: the controls of whatever is selected on the bench. Every page shares three
// zones - what it is (left), its scales (centre), what it is doing right now (right).
#include "mod.h"
#include "panels.h"
#include "spectrum.h"
#include "vl/mix_law.h"

#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <hba/dsp/stft.h>
#include <hba/dsp/unison.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>

namespace vl::ui {

namespace {

// The deck's columns are the kit's (hba/kit/page.h).
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftX;
using hba::kit::kRightW;
using hba::kit::kRightX;

using hba::kit::Chooser;
using hba::kit::DragPad;

DragPad::Pick fixed(ParamId id) {
    return [id] { return std::optional<int>(static_cast<int>(id)); };
}

using Page = hba::kit::PageOf<Context>;
using hba::kit::choiceName;
using hba::kit::envelopeZone;
using hba::kit::gauge;
using hba::kit::Graph;
using hba::kit::Trace;

// A few cycles of what leaves a stage, triggered on a rising zero crossing so it stands still.
class Scope {
  public:
    static constexpr std::size_t kRead = 2048, kShow = 960; // 20 ms at 48 kHz
    // Reads the tap; false when nothing is sounding.
    bool read(Model& model, StageTap tap) {
        const StageScope* scope = model.stageScope();
        if (scope == nullptr || !model.visuals().sounding)
            return false;
        scope->read(tap, raw_.data(), raw_.size());
        std::size_t start = 0;
        for (std::size_t i = kRead - kShow; i >= 1; --i) {
            if (raw_[i - 1] < 0.0f && raw_[i] >= 0.0f) {
                start = i;
                break;
            }
        }
        float peak = 1.0e-4f;
        for (std::size_t i = 0; i < kShow; ++i)
            peak = std::max(peak, std::abs(raw_[start + i]));
        for (std::size_t i = 0; i < kShow; ++i)
            shown_[i] = raw_[start + i] / peak;
        return true;
    }
    const std::array<float, kShow>& shown() const { return shown_; }

  private:
    std::array<float, kRead> raw_{};
    std::array<float, kShow> shown_{};
};

// ---------------------------------------------------------------------------------------------
// Frequency plots. The bench stands frequency up the beam; these lay the same 40 Hz .. 20 kHz axis
// flat, and show the same measured light.

struct FreqPlot {
    float x, y, w, h; // physical pixels
    float at(float hz) const { return x + w * hzToSpec(hz); }
};

void freqGrid(visage::Canvas& canvas, const Context& ctx, const FreqPlot& plot) {
    const float thin = std::max(1.0f, ctx.px(0.8f));
    for (int decade = 100; decade <= 10000; decade *= 10) {
        for (int m : {1, 2, 5}) {
            const float hz = static_cast<float>(decade * m);
            if (hz >= kSpecHighHz)
                break;
            vline(canvas, plot.at(hz), plot.y, plot.h, thin, colour::inkA(m == 1 ? 0.11f : 0.045f));
        }
        const float lx = plot.at(static_cast<float>(decade));
        text(canvas, ctx, decade == 100 ? "100" : (decade == 1000 ? "1k" : "10k"), lx - ctx.px(20.0f),
             plot.y + plot.h + ctx.px(4.0f), ctx.px(40.0f), ctx.px(11.0f), 8.5f, 0.38f, Weight::regular,
             visage::Font::kCenter);
    }
    hline(canvas, plot.x, plot.y + plot.h, plot.w, thin, colour::inkA(0.16f));
}

// A stage's measured spectrum as fine vertical lines of light: in the beam's own colours, or in
// plain ink when `coloured` is off (a ghost of the signal before a stage).
void freqLight(visage::Canvas& canvas, const Context& ctx, const FreqPlot& plot, StageTap tap, float gain,
               bool coloured) {
    if (ctx.spectra == nullptr || ctx.spectra->energy(tap) < 0.004f)
        return;
    const float pitch = std::max(2.0f, ctx.px(2.0f));
    const int columns = std::max(8, static_cast<int>(plot.w / pitch));
    const float bar = std::max(1.0f, pitch * 0.5f);
    for (int i = 0; i < columns; ++i) {
        const float sp = (static_cast<float>(i) + 0.5f) / static_cast<float>(columns);
        const float lv = ctx.spectra->levelAt(tap, sp);
        if (lv < 0.01f)
            continue;
        const float hh = plot.h * std::min(1.0f, lv * 0.94f);
        const float bx = plot.x + plot.w * sp - bar * 0.5f;
        if (coloured) {
            const unsigned c = spectralArgb(sp);
            canvas.setColor(colour::withAlpha(c, gain * (0.16f + 0.5f * lv)));
            canvas.rectangle(bx, plot.y + plot.h - hh, bar, hh);
            canvas.setColor(colour::withAlpha(colour::lerpArgb(c, colour::ink, 0.35f), gain * (0.5f + 0.5f * lv)));
            canvas.rectangle(bx, plot.y + plot.h - hh, bar, std::max(1.0f, ctx.px(1.4f)));
        } else {
            canvas.setColor(colour::inkA(gain * (0.3f + 0.7f * lv)));
            canvas.rectangle(bx, plot.y + plot.h - hh, bar, hh);
        }
    }
}

// Where the cutoff handle sat when a press took hold of it. The kit settles every parameter a press takes
// just before it does (hba::kit::Context::settle), which is where a drag starts; from then on only the
// pointer's vertical travel moves the resonance, so a sideways drag leaves it alone however the response's
// level at the new cutoff differs, from the first event of every gesture.
class CutoffDrag final : public hba::kit::Context::Settler {
  public:
    CutoffDrag(Context& context, ParamId res, std::function<float()> handleY)
        : ctx_(context), res_(static_cast<int>(res)), handleY_(std::move(handleY)) {
        ctx_.settlers.push_back(this);
    }
    ~CutoffDrag() override { std::erase(ctx_.settlers, static_cast<hba::kit::Context::Settler*>(this)); }
    CutoffDrag(const CutoffDrag&) = delete;
    CutoffDrag& operator=(const CutoffDrag&) = delete;

    void settle(int id) override {
        if (id != res_)
            return;
        startY_ = handleY_();
        vertical_ = false;
    }
    // Whether the pointer, at `y` (plot units), has moved up or down since the press.
    bool vertical(float y) {
        vertical_ = vertical_ || std::abs(y - startY_) > 1.0e-4f;
        return vertical_;
    }

  private:
    Context& ctx_;
    int res_;
    std::function<float()> handleY_;
    float startY_ = 0.0f;
    bool vertical_ = false;
};

// What a filter slot does to a flat signal, measured from the engine's own filter: its impulse
// response, transformed. The curve follows the modulated cutoff, so it moves as the sound does.
class ResponseView {
  public:
    ResponseView(Context& ctx, bool second) : ctx_(ctx), second_(second) {}

    bool tick() {
        auto& m = ctx_.model;
        const auto& tel = m.visuals();
        Key key = settings(0.0f);
        float control = m.get(second_ ? ParamId::cutoff2 : ParamId::cutoff1);
        if (second_ && m.get(ParamId::cutoffLink) > 0.5f) // the engine's law: Filter 2 rides Filter 1, offset
            control = std::clamp(m.get(ParamId::cutoff1) * control / 2400.0f, 22.0f, 19500.0f);
        const float live = tel.sounding ? (second_ ? tel.effCutoff2 : tel.effCutoff1) : control;
        // The resonance as played while a note sounds and a route moves it, otherwise as set; as the engine
        // clamps it.
        const ParamId resId = second_ ? ParamId::res2 : ParamId::res1;
        const bool resMoves = tel.sounding && !m.routesTo(static_cast<int>(resId)).empty();
        key.res = std::min(resMoves ? (second_ ? tel.effRes2 : tel.effRes1) : m.get(resId), 0.99f);
        // A step of a 48th of an octave is under a pixel: no need to measure finer than that.
        key.step = static_cast<int>(std::lround(std::log2(std::max(live, 10.0f)) * 48.0f));
        bool dirty = control != control_;
        control_ = control;
        if (!(key == key_)) {
            key_ = key;
            type_ = key.type;
            live_ = std::exp2(static_cast<float>(key.step) / 48.0f);
            measure(key);
            dirty = true;
        }
        const bool lit = ctx_.spectra != nullptr && ctx_.spectra->lit();
        dirty = dirty || lit || wasLit_;
        wasLit_ = lit;
        return dirty;
    }

    void draw(visage::Canvas& canvas, const visage::Frame& frame, const FreqPlot& plot) const {
        const float thin = std::max(1.0f, ctx_.px(0.8f));
        freqGrid(canvas, ctx_, plot);
        const auto dbY = [&plot](float db) {
            return plot.y + plot.h * std::clamp((kTopDb - db) / (kTopDb - kBottomDb), 0.0f, 1.0f);
        };
        hline(canvas, plot.x, dbY(0.0f), plot.w, thin, colour::inkA(0.1f));

        // The light that reaches the stage (a ghost), and the light that leaves it.
        const auto routing =
            static_cast<FilterRouting>(static_cast<int>(std::lround(ctx_.model.get(ParamId::filterRouting))));
        const bool chained = routing == FilterRouting::serial4 || routing == FilterRouting::serial6;
        const StageTap in =
            !second_ ? StageTap::sourceA
                     : (!chained ? StageTap::sourceB
                                 : (ctx_.model.get(ParamId::satPost) > 0.5f ? StageTap::filter1 : StageTap::saturator));
        freqLight(canvas, ctx_, plot, in, 0.16f, false);
        freqLight(canvas, ctx_, plot, second_ ? StageTap::filter2 : StageTap::filter1, 1.0f, true);

        if (shifter()) {
            // A shifter moves every partial by the same number of hertz, so on a pitch axis the low
            // ones travel furthest: that is why it turns a chord inharmonic.
            const float shift = static_cast<float>(Engine::frequencyShiftHz(static_cast<double>(live_)));
            // The partials of a low A: where they were (above), and where they land (below).
            const float before = plot.y + plot.h * 0.36f, after = plot.y + plot.h * 0.74f;
            for (int k = 1; k <= 14; ++k) {
                const float from = 110.0f * static_cast<float>(k), to = from + shift;
                const float x0 = plot.at(from);
                vline(canvas, x0, before - ctx_.px(9.0f), ctx_.px(9.0f), thin, colour::inkA(0.34f));
                if (to < kSpecLowHz || to > kSpecHighHz)
                    continue;
                const float x1 = plot.at(to);
                canvas.setColor(colour::inkA(0.2f));
                canvas.segment(x0, before, x1, after, thin, true);
                vline(canvas, x1, after, ctx_.px(11.0f), std::max(1.0f, ctx_.px(1.3f)), colour::ink);
            }
            char buf[40];
            std::snprintf(buf, sizeof buf, "every partial %+.0f Hz", static_cast<double>(shift));
            text(canvas, ctx_, buf, plot.x, plot.y + ctx_.px(2.0f), plot.w, ctx_.px(13.0f), 10.5f, 0.6f,
                 Weight::regular, visage::Font::kRight);
            return;
        }

        visage::Path line, area;
        for (int i = 0; i < kColumns; ++i) {
            const float px_ = plot.x + plot.w * static_cast<float>(i) / static_cast<float>(kColumns - 1);
            const float py_ = dbY(db_[static_cast<std::size_t>(i)]);
            if (i == 0) {
                line.moveTo(px_, py_);
                area.moveTo(px_, py_);
            } else {
                line.lineTo(px_, py_);
                area.lineTo(px_, py_);
            }
        }
        area.lineTo(plot.x + plot.w, plot.y + plot.h);
        area.lineTo(plot.x, plot.y + plot.h);
        area.close();
        canvas.setColor(
            visage::Brush::linear(colour::inkA(0.11f), colour::inkA(0.015f), {0.0f, plot.y}, {0.0f, plot.y + plot.h}));
        canvas.fill(area, 0.0f, 0.0f, frame.width(), frame.height());
        canvas.setColor(colour::inkA(0.13f));
        canvas.stroke(line, 0.0f, 0.0f, frame.width(), frame.height(), ctx_.px(5.0f));
        canvas.setColor(colour::ink);
        canvas.stroke(line, 0.0f, 0.0f, frame.width(), frame.height(), ctx_.px(1.5f));

        if (type_ == bypassType())
            return;
        // Where the control sits (accent index, as on the scales) and where modulation has it now.
        const float cx = plot.at(control_);
        vline(canvas, cx, plot.y, plot.h, std::max(1.0f, ctx_.px(1.1f)), colour::accentA(0.9f));
        visage::Path flag;
        flag.moveTo(cx - ctx_.px(3.5f), plot.y);
        flag.lineTo(cx + ctx_.px(3.5f), plot.y);
        flag.lineTo(cx, plot.y + ctx_.px(5.0f));
        flag.close();
        canvas.setColor(colour::accent);
        canvas.fill(flag, 0.0f, 0.0f, frame.width(), frame.height());
        if (std::abs(std::log2(live_ / std::max(control_, 1.0f))) > 0.03f) {
            const float lx = plot.at(live_);
            const float at = std::clamp(hzToSpec(live_), 0.0f, 1.0f) * static_cast<float>(kColumns - 1);
            const float ly = dbY(db_[static_cast<std::size_t>(std::lround(at))]);
            const float r = ctx_.px(2.6f);
            canvas.setColor(colour::bg);
            canvas.circle(lx - r * 1.5f, ly - r * 1.5f, 3.0f * r);
            canvas.setColor(colour::ink);
            canvas.circle(lx - r, ly - r, 2.0f * r);
        }
    }

    // The measured response at `hz` in the plot's units (0 at the bottom, 1 at the top), for a handle
    // that sits on the curve.
    float unitAt(float hz) const {
        const float at = std::clamp(hzToSpec(hz), 0.0f, 1.0f) * static_cast<float>(kColumns - 1);
        const auto i = static_cast<std::size_t>(std::min(static_cast<int>(at), kColumns - 2));
        const float f = at - static_cast<float>(i);
        const float db = db_[i] * (1.0f - f) + db_[i + 1] * f;
        return std::clamp((db - kBottomDb) / (kTopDb - kBottomDb), 0.0f, 1.0f);
    }

    // The response as set (cutoff and resonance as the controls hold them, not as modulation plays them) at
    // the cutoff, in plot units: one bin of the same eased impulse response the curve is measured from, so
    // the handle sits on the curve wherever nothing moves the filter, and stays put while something does.
    // Cached for the last settings.
    float unitAsSet(float cutoffHz, float res) {
        Key key = settings(std::min(std::max(res, 0.0f), 0.99f));
        if (key == setKey_ && cutoffHz == setHz_)
            return setUnit_;
        setKey_ = key;
        setHz_ = cutoffHz;
        float db = 0.0f;
        if (!shifter() && key.type != bypassType()) {
            auto& sc = scratch();
            const int length = impulseLength(key.rate, cutoffHz);
            Engine::filterImpulse(second_, key.type, cutoffHz, key.res, key.sat, key.rate, sc.re.data(), length);
            ease(sc.re.data(), length);
            const double w = 2.0 * 3.14159265358979323846 * static_cast<double>(cutoffHz) / key.rate;
            double re = 0.0, im = 0.0;
            for (int i = 0; i < length; ++i) {
                const double x = static_cast<double>(sc.re[static_cast<std::size_t>(i)]);
                re += x * std::cos(w * i);
                im -= x * std::sin(w * i);
            }
            db = 10.0f * std::log10(std::max(static_cast<float>(re * re + im * im), 1.0e-12f));
            if (key.extraPoles)
                db -= extraPolesDb(cutoffHz, cutoffHz, key.res);
        }
        setUnit_ = std::clamp((db - kBottomDb) / (kTopDb - kBottomDb), 0.0f, 1.0f);
        return setUnit_;
    }

  private:
    // Everything the measured curve depends on.
    struct Key {
        int type = -1, step = 0;
        float res = 0.0f;
        bool sat = false, extraPoles = false;
        double rate = 96000.0;
        bool operator==(const Key&) const = default;
    };

    static constexpr int kColumns = 150;
    // 32768 points keep bins under 12 Hz up to a 384 kHz engine rate (96 kHz at 4x).
    static constexpr int kImpulse = 8192, kFft = 32768;
    static constexpr float kTopDb = 20.0f, kBottomDb = -52.0f;

    int bypassType() const { return second_ ? static_cast<int>(Filt2Type::bypass) : -1; }

    // What the response depends on besides the cutoff: the type, the engine's rate, the ladder's saturation,
    // Serial 6's extra poles, and `res`.
    Key settings(float res) const {
        auto& m = ctx_.model;
        Key key;
        key.type = static_cast<int>(std::lround(m.get(second_ ? ParamId::filt2Type : ParamId::filt1Type)));
        key.res = res;
        // The rate the engine runs its filters at: the session's, times Oversample.
        key.rate = m.sampleRate() * static_cast<double>(kQualityFactors[static_cast<std::size_t>(
                                        std::clamp(static_cast<int>(std::lround(m.get(ParamId::quality))), 0, 2))]);
        key.sat = m.get(ParamId::ladderPreSat) > 0.5f;
        // Serial 6 follows Filter 1 with two more poles, tuned just above it.
        key.extraPoles =
            !second_ && static_cast<FilterRouting>(static_cast<int>(std::lround(m.get(ParamId::filterRouting)))) ==
                            FilterRouting::serial6;
        return key;
    }

    // A filter tuned low rings for longer, so it is listened to for longer: 85 ms, or 43 ms above 400 Hz.
    static int impulseLength(double rate, float cutoffHz) {
        const int full = std::clamp(static_cast<int>(std::lround(rate * static_cast<double>(kImpulse) / 96000.0)),
                                    kImpulse / 2, kFft);
        return cutoffHz < 400.0f ? full : full / 2;
    }
    // Ease the last quarter out, so a resonance still ringing at the end is not cut square.
    static void ease(float* response, int length) {
        for (int i = length * 3 / 4; i < length; ++i) {
            const float t = static_cast<float>(i - length * 3 / 4) / static_cast<float>(length / 4);
            response[static_cast<std::size_t>(i)] *= 0.5f + 0.5f * std::cos(3.14159265f * t);
        }
    }
    // The engine's extra low-pass in Serial 6, 8% above the cutoff, Q = 0.78 + 4.8 res^2: its gain at `f`, in dB down.
    static float extraPolesDb(float f, float cutoffHz, float res) {
        const float fc = std::min(cutoffHz * 1.08f, 19000.0f), q = 0.78f + 4.8f * res * res;
        const float r = f / fc, real = 1.0f - r * r, imag = r / q;
        return 10.0f * std::log10(real * real + imag * imag);
    }
    bool shifter() const {
        return type_ == (second_ ? static_cast<int>(Filt2Type::freqShift) : static_cast<int>(Filt1Type::freqShift));
    }

    // One transform and its scratch space, shared by both filter pages (editor thread only).
    struct Scratch {
        hba::dsp::RealFft<kFft> fft;
        std::array<float, kFft> re{}, im{};
        Scratch() { fft.prepare(kFft); }
    };
    static Scratch& scratch() {
        static const auto shared = std::make_unique<Scratch>();
        return *shared;
    }

    // Limits of this picture: it is the small-signal response (an impulse at -34 dBFS, where the
    // ladders are linear), measured at the engine's own rate over a window of about 43 to 85 ms (at most
    // kFft samples), so a resonance or comb tuned under about 100 Hz reads a little soft.
    void measure(const Key& key) {
        if (shifter())
            return;
        const float cutoffHz = live_;
        auto& sc = scratch();
        sc.re.fill(0.0f);
        sc.im.fill(0.0f);
        const double rate = key.rate;
        const int length = impulseLength(rate, cutoffHz);
        Engine::filterImpulse(second_, key.type, cutoffHz, key.res, key.sat, rate, sc.re.data(), length);
        ease(sc.re.data(), length);
        sc.fft.transformComplex(sc.re.data(), sc.im.data(), false);
        const float binHz = static_cast<float>(rate) / static_cast<float>(kFft);
        const auto power = [&sc](int k) {
            const auto i = static_cast<std::size_t>(k);
            return sc.re[i] * sc.re[i] + sc.im[i] * sc.im[i];
        };
        for (int c = 0; c < kColumns; ++c) {
            const float lo = specToHz((static_cast<float>(c) - 0.5f) / static_cast<float>(kColumns - 1)) / binHz;
            const float hi = specToHz((static_cast<float>(c) + 0.5f) / static_cast<float>(kColumns - 1)) / binHz;
            const int k0 = std::clamp(static_cast<int>(std::ceil(lo)), 1, kFft / 2 - 2);
            const int k1 = std::clamp(static_cast<int>(std::floor(hi)), 1, kFft / 2 - 2);
            float p = 0.0f;
            if (k1 <= k0) { // narrower than a bin: interpolate between its neighbours
                const float mid = std::clamp(0.5f * (lo + hi), 1.0f, static_cast<float>(kFft / 2 - 2));
                const int k = static_cast<int>(mid);
                const float f = mid - static_cast<float>(k);
                p = power(k) * (1.0f - f) + power(k + 1) * f;
            } else { // several bins: the power that gets through on average (a comb's teeth blur here)
                for (int k = k0; k <= k1; ++k)
                    p += power(k);
                p /= static_cast<float>(k1 - k0 + 1);
            }
            float db = 10.0f * std::log10(std::max(p, 1.0e-12f));
            if (key.extraPoles)
                db -=
                    extraPolesDb(specToHz(static_cast<float>(c) / static_cast<float>(kColumns - 1)), cutoffHz, key.res);
            db_[static_cast<std::size_t>(c)] = db;
        }
    }

    Context& ctx_;
    bool second_;
    int type_ = -1;
    Key key_, setKey_;
    float setHz_ = -1.0f, setUnit_ = 0.5f;
    float control_ = 0.0f, live_ = 1000.0f;
    bool wasLit_ = false;
    std::array<float, kColumns> db_{};
};

// ---------------------------------------------------------------------------------------------
// Oscillator display. A table's frames recede in depth with the live morph position lit among
// them; the Hyper modes show every voice of the swarm, drifting at its real detune while it sounds.

class OscView {
  public:
    OscView(Context& ctx, int osc) : ctx_(ctx), osc_(osc) {}

    bool hyper() const { return mode_ == OscMode::hyperSaw || mode_ == OscMode::hyperPulse; }
    // Classic VA is the one table-free mode besides the swarms.
    bool userTable() const { return !hyper() && mode_ != OscMode::classicVa && wave_ == 16; }
    int voices() const { return voiceCount_; }

    // Returns true when the picture changed.
    bool tick() {
        auto& m = ctx_.model;
        const auto& tel = m.visuals();
        const auto pick = [&m](ParamId id) { return static_cast<int>(std::lround(m.get(id))); };
        const auto mode = static_cast<OscMode>(pick(osc_ == 0 ? ParamId::osc1Mode : ParamId::osc2Mode));
        const int wave = pick(osc_ == 0 ? ParamId::osc1Wave : ParamId::osc2Wave);
        const float shape = m.get(ParamId::osc1Shape);
        const float detune = std::round(tel.effDetune * 100.0f) / 100.0f;
        const float density = std::min(m.get(ParamId::hyperDensity), osc_ == 0 ? 9.0f : 5.0f);
        const float morph = tel.effMorph, base = m.get(ParamId::wtMorph);

        bool dirty = !primed_;
        const bool shapeChanged = !primed_ || mode != mode_ || wave != wave_ || shape != shape_ || detune != detune_;
        mode_ = mode;
        wave_ = wave;
        shape_ = shape;
        detune_ = detune;
        if (base != base_) {
            base_ = base;
            dirty = true;
        }

        if (hyper()) {
            if (shapeChanged || density != density_ || std::abs(morph - morph_) > 0.002f) {
                density_ = density;
                morph_ = morph;
                buildSwarm();
                dirty = true;
            }
            if (tel.sounding && voiceCount_ > 1) {
                for (int i = 0; i < voiceCount_; ++i) {
                    auto& v = swarm_[static_cast<std::size_t>(i)];
                    v.phase += v.beatHz * ctx_.dt;
                    v.phase -= std::floor(v.phase);
                }
                dirty = true;
            }
        } else {
            if (shapeChanged) {
                for (std::size_t i = 0; i < kFrames; ++i)
                    Engine::oscillatorCycle(mode_, wave_, static_cast<float>(i) / static_cast<float>(kFrames - 1),
                                            shape_, detune_, 0.0f, frames_[i].data(), kPoints);
                dirty = true;
            }
            if (shapeChanged || std::abs(morph - morph_) > 0.0015f) {
                morph_ = morph;
                Engine::oscillatorCycle(mode_, wave_, morph_, shape_, detune_, 0.0f, live_.data(), kPoints);
                dirty = true;
            }
            if (userTable() && osc_ == 0) { // the engine's own preview knows the imported table
                const auto& w = tel.oscWave;
                float sum = 0.0f;
                for (std::size_t i = 0; i < kPoints; ++i) {
                    const float at = static_cast<float>(i) * static_cast<float>(w.size()) / static_cast<float>(kPoints);
                    const auto i0 = static_cast<std::size_t>(at) % w.size();
                    const float f = at - std::floor(at);
                    live_[i] = lerp(w[i0], w[(i0 + 1) % w.size()], f);
                    sum += live_[i] * static_cast<float>(i + 1);
                }
                if (sum != userSum_) {
                    userSum_ = sum;
                    dirty = true;
                }
            }
        }
        primed_ = true;
        return dirty;
    }

    // The live cycle alone, twice across a centre line: for where there is no room for the stack.
    void drawFlat(visage::Canvas& canvas, const visage::Frame& frame, float x, float y, float w, float h) const {
        const float thin = std::max(1.0f, ctx_.px(0.8f));
        const float mid = y + h * 0.5f, amp = h * 0.36f;
        hline(canvas, x, mid, w, thin, colour::inkA(0.1f));
        for (int k = 0; k <= 2; ++k)
            vline(canvas, x + w * static_cast<float>(k) * 0.5f, y, h, thin, colour::inkA(k == 1 ? 0.06f : 0.12f));
        if (userTable() && osc_ != 0) { // only Osc 1's imported cycle is reported by the engine
            vl::ui::text(canvas, ctx_, "Imported table", x + ctx_.px(8.0f), mid - ctx_.px(16.0f), w, ctx_.px(14.0f),
                         11.0f, 0.45f);
            return;
        }
        const Cycle& cycle = hyper() ? swarm_[0].cycle : live_;
        visage::Path line;
        float last = 0.0f;
        for (int i = 0; i <= 2 * kPoints; ++i) {
            const float v = cycle[static_cast<std::size_t>(i % kPoints)];
            const float px_ = x + w * static_cast<float>(i) / static_cast<float>(2 * kPoints);
            const float py_ = mid - std::clamp(v, -1.25f, 1.25f) * amp;
            if (i == 0 || std::abs(v - last) > 0.8f) // an edge is a gap, as in the full view
                line.moveTo(px_, py_);
            else
                line.lineTo(px_, py_);
            last = v;
        }
        canvas.setColor(colour::inkA(0.13f));
        canvas.stroke(line, 0.0f, 0.0f, frame.width(), frame.height(), ctx_.px(5.0f));
        canvas.setColor(colour::ink);
        canvas.stroke(line, 0.0f, 0.0f, frame.width(), frame.height(), ctx_.px(1.5f));
    }

    // All arguments in physical pixels; `frame` is the panel being drawn into.
    void draw(visage::Canvas& canvas, const visage::Frame& frame, float x, float y, float w, float h) const {
        const float depthX = w * 0.2f, depthY = h * 0.5f;
        const float tw = w - depthX, amp = h * 0.21f;
        const float yb = y + h - amp * 1.25f;
        const float thin = std::max(1.0f, ctx_.px(0.9f));

        const auto trace = [&](const Cycle& c, float shift, float t, unsigned stroke, float thickness, float cover,
                               unsigned glow) {
            const float ox = x + depthX * t, oy = yb - depthY * t;
            visage::Path line, area;
            float last = 0.0f;
            for (int i = 0; i <= kPoints; ++i) {
                const int at = i + static_cast<int>(std::lround(shift * static_cast<float>(kPoints)));
                const float v = c[static_cast<std::size_t>(at % kPoints)];
                const float px_ = ox + tw * static_cast<float>(i) / static_cast<float>(kPoints);
                const float py_ = oy - std::clamp(v, -1.25f, 1.25f) * amp;
                // An edge (a saw's flyback, a pulse's step) is a gap, not a line: the wave is not there.
                if (i == 0 || std::abs(v - last) > 0.8f)
                    line.moveTo(px_, py_);
                else
                    line.lineTo(px_, py_);
                if (i == 0)
                    area.moveTo(px_, py_);
                else
                    area.lineTo(px_, py_);
                last = v;
            }
            if (cover > 0.0f) {
                // Nearer traces hide the ones behind them, so the stack reads as a surface.
                area.lineTo(ox + tw, oy + amp * 1.3f);
                area.lineTo(ox, oy + amp * 1.3f);
                area.close();
                canvas.setColor(colour::withAlpha(colour::bg, cover));
                canvas.fill(area, 0.0f, 0.0f, frame.width(), frame.height());
            }
            if (glow != 0u) {
                canvas.setColor(glow);
                canvas.stroke(line, 0.0f, 0.0f, frame.width(), frame.height(), thickness * 3.6f);
            }
            canvas.setColor(stroke);
            canvas.stroke(line, 0.0f, 0.0f, frame.width(), frame.height(), thickness);
        };

        if (hyper()) {
            // One lane per voice, flattest pitch at the top. Two cycles across, so the edges of
            // neighbouring voices line up into a slant that turns as they slip against each other.
            const auto n = static_cast<float>(voiceCount_);
            const float lane = h / n, la = std::min(lane * 0.34f, h * 0.11f);
            const float gx = x + ctx_.px(10.0f), gw = w - ctx_.px(10.0f);
            for (int k = 0; k < voiceCount_; ++k) {
                const auto& v = swarm_[static_cast<std::size_t>(order_[static_cast<std::size_t>(voiceCount_ - 1 - k)])];
                const bool centre = v.pos == 0.0f;
                const float cy = y + lane * (static_cast<float>(k) + 0.5f);
                const int shift = static_cast<int>(std::lround(v.phase * static_cast<float>(kPoints)));
                visage::Path line;
                for (int i = 0; i <= kPoints; ++i) {
                    const float c = v.cycle[static_cast<std::size_t>((i * 2 + shift) % kPoints)];
                    const float px_ = gx + gw * static_cast<float>(i) / static_cast<float>(kPoints);
                    const float py_ = cy - std::clamp(c, -1.25f, 1.25f) * la;
                    if (i == 0)
                        line.moveTo(px_, py_);
                    else
                        line.lineTo(px_, py_);
                }
                const float away = std::abs(v.pos);
                if (centre) {
                    canvas.setColor(colour::inkA(0.12f));
                    canvas.stroke(line, 0.0f, 0.0f, frame.width(), frame.height(), ctx_.px(4.6f));
                }
                canvas.setColor(colour::inkA((centre ? 1.0f : 0.62f - 0.3f * away) * v.weight));
                canvas.stroke(line, 0.0f, 0.0f, frame.width(), frame.height(), ctx_.px(centre ? 1.5f : 1.0f));
                const float r = ctx_.px(centre ? 2.2f : 1.4f);
                canvas.setColor(centre ? colour::accent : colour::inkA(0.4f * v.weight));
                canvas.circle(x - r, cy - r, 2.0f * r);
            }
            return;
        }

        if (userTable() && osc_ != 0) { // only Osc 1's imported cycle is reported by the engine
            vl::ui::text(canvas, ctx_, "Imported table", x, y + ctx_.px(4.0f), w, ctx_.px(14.0f), 11.0f, 0.4f);
            return;
        }

        // Depth axis, running back from the front-left corner.
        const float ax = x - ctx_.px(7.0f);
        const auto axisAt = [&](float t) { return std::pair<float, float>{ax + depthX * t, yb - depthY * t}; };
        canvas.setColor(colour::inkA(0.12f));
        canvas.segment(ax, yb, ax + depthX, yb - depthY, thin, true);

        const float liveT = std::clamp(morph_, 0.0f, 1.0f);
        const auto drawLive = [&] {
            trace(live_, 0.0f, liveT, colour::ink, ctx_.px(1.6f), 0.78f, colour::inkA(0.13f));
        };
        bool liveDrawn = userTable();
        if (!userTable()) {
            for (int i = static_cast<int>(kFrames) - 1; i >= 0; --i) {
                const float t = static_cast<float>(i) / static_cast<float>(kFrames - 1);
                if (!liveDrawn && t < liveT) {
                    drawLive();
                    liveDrawn = true;
                }
                const float beside =
                    1.0f - std::min(1.0f, std::abs(t - liveT) * 3.0f); // frames beside the live one lift
                trace(frames_[static_cast<std::size_t>(i)], 0.0f, t,
                      colour::inkA(0.1f + 0.14f * (1.0f - t) + 0.12f * beside), thin, t < liveT ? 0.5f : 0.8f, 0u);
            }
        }
        if (!liveDrawn || userTable())
            drawLive();

        // Where the control sits (accent) and where modulation has it right now (ink).
        const auto [bx, by] = axisAt(std::clamp(base_, 0.0f, 1.0f));
        const auto [lx, ly] = axisAt(liveT);
        if (std::abs(base_ - liveT) > 0.004f) {
            canvas.setColor(colour::accentA(0.55f));
            canvas.segment(bx, by, lx, ly, ctx_.px(1.6f), true);
        }
        const float r = ctx_.px(2.4f);
        canvas.setColor(colour::accent);
        canvas.circle(bx - r, by - r, 2.0f * r);
        canvas.setColor(colour::ink);
        canvas.circle(lx - r * 0.75f, ly - r * 0.75f, 1.5f * r);
    }

  private:
    static constexpr int kPoints = 96;
    static constexpr std::size_t kFrames = 9;
    using Cycle = std::array<float, kPoints>;
    struct Voice {
        Cycle cycle{};
        float pos = 0.0f, depth = 0.5f, weight = 1.0f, beatHz = 0.0f, phase = 0.0f;
    };

    void buildSwarm() {
        // The same layout VoiceOscillator uses: a centre voice, then pairs stepping outwards.
        constexpr std::array<float, 9> kRingSign{0.0f, 1.0f, -1.0f, 2.0f, -2.0f, 3.0f, -3.0f, 4.0f, -4.0f};
        const float dens = std::clamp(density_, 1.0f, 9.0f);
        const int full = static_cast<int>(std::floor(dens));
        const float frac = dens - static_cast<float>(full);
        voiceCount_ = std::min(9, frac > 1.0e-4f ? full + 1 : full);
        const float denom = std::max(1.0f, (dens - 1.0f) * 0.5f);
        const double span = hba::dsp::hyperSpreadSpan(static_cast<double>(dens));
        const double curve = hba::dsp::hyperDetuneCurve(static_cast<double>(detune_));
        for (int i = 0; i < voiceCount_; ++i) {
            auto& v = swarm_[static_cast<std::size_t>(i)];
            v.pos = voiceCount_ > 1 ? kRingSign[static_cast<std::size_t>(i)] / denom : 0.0f;
            v.depth = 0.5f - 0.5f * std::clamp(v.pos, -1.0f, 1.0f);
            v.weight = (i == full && frac > 1.0e-4f) ? frac : 1.0f;
            // Beat rate against the centre voice, as heard on a low A.
            const double semi = static_cast<double>(v.pos) * 0.5 * span * curve * 0.56;
            v.beatHz = static_cast<float>(110.0 * (std::exp2(semi / 12.0) - 1.0));
            Engine::oscillatorCycle(mode_, wave_, morph_, shape_, detune_, v.pos, v.cycle.data(), kPoints);
            order_[static_cast<std::size_t>(i)] = i;
        }
        std::sort(order_.begin(), order_.begin() + voiceCount_, [this](int a, int b) {
            return swarm_[static_cast<std::size_t>(a)].depth < swarm_[static_cast<std::size_t>(b)].depth;
        });
    }

    Context& ctx_;
    int osc_;
    OscMode mode_ = OscMode::hyperSaw;
    int wave_ = 0, voiceCount_ = 0;
    float shape_ = 0.0f, detune_ = 0.0f, density_ = 0.0f, morph_ = 0.0f, base_ = -1.0f, userSum_ = 0.0f;
    bool primed_ = false;
    std::array<Cycle, kFrames> frames_{};
    Cycle live_{};
    std::array<Voice, 9> swarm_{};
    std::array<int, 9> order_{};
};

// Which of the shared oscillator controls a mode actually reads (from VoiceOscillator).
bool modeUses(OscMode mode, ParamId id) {
    const bool hyper = mode == OscMode::hyperSaw || mode == OscMode::hyperPulse;
    switch (id) {
    case ParamId::hyperDensity:
        return hyper;
    case ParamId::hyperDetune:
        return hyper || mode == OscMode::grainComplex || mode == OscMode::tzfm;
    case ParamId::hyperSpread:
        return hyper || mode == OscMode::formant || mode == OscMode::grainComplex;
    case ParamId::wtMorph:
        return mode != OscMode::hyperSaw;
    case ParamId::osc1Shape:
        return mode != OscMode::wavetable;
    default:
        return true;
    }
}

// The oscillators share these controls, so one is in play if either oscillator's mode reads it.
std::function<bool()> oscUses(Context& ctx, ParamId id) {
    return [&ctx, id] {
        const auto mode = [&ctx](ParamId m) {
            return static_cast<OscMode>(static_cast<int>(std::lround(ctx.model.get(m))));
        };
        return modeUses(mode(ParamId::osc1Mode), id) || modeUses(mode(ParamId::osc2Mode), id);
    };
}

// A table is read by every mode except the swarms and Classic VA.
std::function<bool()> readsTable(Context& ctx, ParamId modeId) {
    return [&ctx, modeId] {
        const auto mode = static_cast<OscMode>(static_cast<int>(std::lround(ctx.model.get(modeId))));
        return mode != OscMode::hyperSaw && mode != OscMode::hyperPulse && mode != OscMode::classicVa;
    };
}

float subSample(int shape, float phase) {
    const float p = phase - std::floor(phase);
    switch (static_cast<SubShape>(shape)) {
    case SubShape::triangle:
    case SubShape::directTri:
        return 1.0f - 4.0f * std::abs(p - 0.5f);
    case SubShape::square:
        return p < 0.5f ? 0.8f : -0.8f;
    default:
        return std::sin(6.2831853f * p);
    }
}

// ---------------------------------------------------------------------------------------------
// Pages

std::unique_ptr<Page> sourcePage(Context& ctx, int which) {
    auto titleId = which == 0 ? ParamId::osc1Mode : (which == 1 ? ParamId::osc2Mode : ParamId::subShape);
    auto page = std::make_unique<Page>(ctx, "SOURCE", [&ctx, titleId] { return choiceName(ctx, titleId); });
    page->setTabs(
        {"OSC 1", "OSC 2", "SUB  \xc2\xb7  NOISE"}, [&ctx] { return ctx.sourceTab; },
        [&ctx](int i) {
            ctx.sourceTab = i;
            if (ctx.onFocusChanged)
                ctx.onFocusChanged();
        });
    Page& p = *page;
    if (which == 0) {
        p.tokens(ParamId::osc1Mode);
        p.chooser(ParamId::osc1Wave, "TABLE").setRelevant(readsTable(ctx, ParamId::osc1Mode));
        auto& density = p.valueAt(ParamId::hyperDensity, "DENSITY", 0, 0);
        density.setLive([&ctx] { return ctx.model.visuals().effDensity; });
        density.setRelevant(oscUses(ctx, ParamId::hyperDensity));
        auto& detune = p.valueAt(ParamId::hyperDetune, "DETUNE", 1, 0);
        detune.setLive([&ctx] { return ctx.model.visuals().effDetune; });
        detune.setRelevant(oscUses(ctx, ParamId::hyperDetune));
        p.valueAt(ParamId::hyperSpread, "SPREAD", 0, 1).setRelevant(oscUses(ctx, ParamId::hyperSpread));
        auto& morph = p.valueAt(ParamId::wtMorph, "MORPH", 1, 1);
        morph.setLive([&ctx] { return ctx.model.visuals().effMorph; });
        morph.setRelevant(oscUses(ctx, ParamId::wtMorph));
        p.valueAt(ParamId::osc1Shape, "SHAPE  \xc2\xb7  WIDTH", 0, 2).setRelevant(oscUses(ctx, ParamId::osc1Shape));
        auto view = std::make_shared<OscView>(ctx, 0);
        // The picture is the control: drag the table to scrub its morph, the swarm to open its detune.
        const DragPad::Pick scrub = [view] {
            return std::optional<int>(static_cast<int>(view->hyper() ? ParamId::hyperDetune : ParamId::wtMorph));
        };
        auto& viewPad = p.own<DragPad>(ctx, scrub, scrub);
        auto& mix1 = p.own<DragPad>(ctx, fixed(ParamId::oscBalance), fixed(ParamId::oscBalance), -1.0f, -1.0f);
        auto& mix2 = p.own<DragPad>(ctx, fixed(ParamId::oscBalance), fixed(ParamId::oscBalance));
        auto& mixSub = p.own<DragPad>(ctx, fixed(ParamId::subLevel), fixed(ParamId::subLevel));
        auto& mixNoise = p.own<DragPad>(ctx, fixed(ParamId::noiseLevel), fixed(ParamId::noiseLevel));
        constexpr float kMixPitch = kCentreW / 4.0f;
        auto before = std::move(p.onLayout);
        p.onLayout = [&p, &viewPad, &mix1, &mix2, &mixSub, &mixNoise, before = std::move(before)] {
            if (before)
                before();
            viewPad.setBounds(p.px(kCentreX), p.px(40.0f), p.px(kCentreW), p.px(150.0f));
            int k = 0;
            for (DragPad* pad : {&mix1, &mix2, &mixSub, &mixNoise})
                pad->setBounds(p.px(kCentreX + kMixPitch * static_cast<float>(k++) - 4.0f), p.px(222.0f),
                               p.px(kMixPitch - 14.0f), p.px(36.0f));
        };
        p.onDraw = [&p, &ctx, view](visage::Canvas& canvas) {
            const float x = p.px(kCentreX), w = p.px(kCentreW);
            const std::string cap =
                view->hyper() ? "OSC 1  \xc2\xb7  " + std::to_string(view->voices()) +
                                    (view->voices() == 1 ? " VOICE" : " VOICES")
                              : (view->userTable() ? "OSC 1  \xc2\xb7  USER TABLE" : "OSC 1  \xc2\xb7  MORPH");
            caps(canvas, ctx, cap, x, p.px(24.0f), p.px(12.0f), 0.5f);
            view->draw(canvas, p, x + p.px(8.0f), p.px(44.0f), w - p.px(8.0f), p.px(146.0f));

            hline(canvas, x, p.px(196.0f), w, std::max(1.0f, p.px(0.8f)), colour::inkA(0.1f));
            caps(canvas, ctx, "MIX", x, p.px(206.0f), p.px(12.0f), 0.5f);
            // The engine's law (vl::oscMixGains): balance is Osc 2's share of an equal-power crossfade; each
            // bar is that oscillator's level, as a share of its full level.
            const auto gains = oscMixGains(static_cast<double>(ctx.model.get(ParamId::oscBalance)));
            const auto g1 = static_cast<float>(gains.osc1), g2 = static_cast<float>(gains.osc2);
            const float pitch = w / 4.0f, cw = pitch - p.px(18.0f), gy = p.px(228.0f);
            gauge(canvas, ctx, x, gy, cw, "Osc 1", static_cast<int>(std::lround(g1 * 100.0f)), g1);
            gauge(canvas, ctx, x + pitch, gy, cw, "Osc 2", static_cast<int>(std::lround(g2 * 100.0f)), g2);
            const float sub = ctx.model.get(ParamId::subLevel), noise = ctx.model.get(ParamId::noiseLevel);
            gauge(canvas, ctx, x + 2.0f * pitch, gy, cw, "Sub", static_cast<int>(std::lround(sub * 100.0f)), sub);
            gauge(canvas, ctx, x + 3.0f * pitch, gy, cw, "Noise", static_cast<int>(std::lround(noise * 100.0f)), noise);
        };
        p.onTick = [&ctx, view, last = 0.0f]() mutable {
            const float sum = ctx.model.get(ParamId::oscBalance) + ctx.model.get(ParamId::subLevel) * 1.3f +
                              ctx.model.get(ParamId::noiseLevel) * 1.7f;
            const bool changed = view->tick() || sum != last;
            last = sum;
            return changed;
        };
    } else if (which == 1) {
        p.tokens(ParamId::osc2Mode);
        p.chooser(ParamId::osc2Wave, "TABLE").setRelevant(readsTable(ctx, ParamId::osc2Mode));
        // The engine's law: balance is Osc 2's share of the pair. Read-out and scale both say so.
        const auto share = [](float v) {
            const int o2 = static_cast<int>(std::lround(std::clamp((v + 1.0f) * 0.5f, 0.0f, 1.0f) * 100.0f));
            return std::to_string(100 - o2) + ":" + std::to_string(o2);
        };
        auto& balance = p.valueAt(ParamId::oscBalance, "OSC 1 : OSC 2", 0, 0);
        balance.setText(share);
        balance.setTickText(share);
        p.valueAt(ParamId::osc2Semi, "SEMITONES", 0, 1);
        p.valueAt(ParamId::osc2Fine, "FINE", 1, 1);
        p.valueAt(ParamId::syncAmount, "HARD SYNC", 1, 0);
        p.valueAt(ParamId::fmAmount, "PHASE FM", 0, 2);
        p.valueAt(ParamId::ringMod, "RING MOD", 1, 2);
        auto view = std::make_shared<OscView>(ctx, 1);
        p.onDraw = [&p, &ctx, view](visage::Canvas& canvas) {
            caps(canvas, ctx, "OSC 2", p.px(kCentreX), p.px(24.0f), p.px(12.0f), 0.5f);
            view->drawFlat(canvas, p, p.px(kCentreX), p.px(44.0f), p.px(kCentreW), p.px(220.0f));
        };
        p.onTick = [view] { return view->tick(); };
    } else {
        p.tokens(ParamId::subShape, "SUB SHAPE");
        p.valueAt(ParamId::subLevel, "SUB LEVEL", 0, 0);
        p.valueAt(ParamId::noiseLevel, "NOISE", 1, 0);

        // Right: the sub against the oscillator it sits under, and the noise floor.
        static constexpr int kN = 96;
        struct State {
            std::array<float, kN> osc{};
            float key = -1.0f;
        };
        auto st = std::make_shared<State>();
        p.onTick = [&ctx, st] {
            auto& m = ctx.model;
            const float mode = m.get(ParamId::osc1Mode), wave = m.get(ParamId::osc1Wave),
                        shape = m.get(ParamId::osc1Shape);
            const float morph = std::round(m.visuals().effMorph * 200.0f) / 200.0f;
            const float key = mode * 97.0f + wave * 13.0f + shape * 5.3f + morph * 31.0f +
                              m.get(ParamId::subShape) * 7.0f + m.get(ParamId::subLevel) * 3.7f +
                              m.get(ParamId::noiseLevel) * 1.9f;
            if (key == st->key)
                return false;
            st->key = key;
            Engine::oscillatorCycle(static_cast<OscMode>(static_cast<int>(std::lround(mode))),
                                    static_cast<int>(std::lround(wave)), morph, shape, m.visuals().effDetune, 0.0f,
                                    st->osc.data(), kN);
            return true;
        };
        p.onDraw = [&p, &ctx, st](visage::Canvas& canvas) {
            const float x = p.px(kCentreX), w = p.px(kCentreW);
            const int shape = static_cast<int>(std::lround(ctx.model.get(ParamId::subShape)));
            const bool direct = shape >= static_cast<int>(SubShape::directSine);
            const float level = ctx.model.get(ParamId::subLevel), noise = ctx.model.get(ParamId::noiseLevel);
            caps(canvas, ctx,
                 direct ? "SUB  \xc2\xb7  STRAIGHT TO THE OUTPUT" : "SUB  \xc2\xb7  ONE OCTAVE BELOW OSC 1", x,
                 p.px(24.0f), p.px(12.0f), 0.5f);
            const float thin = std::max(1.0f, p.px(0.8f));
            const float top = p.px(46.0f), oscMid = p.px(66.0f), subMid = p.px(118.0f);
            // Two of the oscillator's cycles to one of the sub's.
            for (int k = 0; k <= 2; ++k)
                vline(canvas, x + w * static_cast<float>(k) * 0.5f, top, p.px(108.0f), thin,
                      colour::inkA(k == 1 ? 0.07f : 0.12f));
            visage::Path osc, sub;
            const int points = 2 * kN;
            for (int i = 0; i <= points; ++i) {
                const float px_ = x + w * static_cast<float>(i) / static_cast<float>(points);
                const float o = st->osc[static_cast<std::size_t>(i % kN)];
                const float sv = subSample(shape, static_cast<float>(i) / static_cast<float>(points));
                const float oy = oscMid - std::clamp(o, -1.25f, 1.25f) * p.px(13.0f);
                const float sy = subMid - sv * p.px(8.0f + 20.0f * std::sqrt(std::clamp(level, 0.0f, 1.0f)));
                if (i == 0) {
                    osc.moveTo(px_, oy);
                    sub.moveTo(px_, sy);
                } else {
                    osc.lineTo(px_, oy);
                    sub.lineTo(px_, sy);
                }
            }
            canvas.setColor(colour::inkA(0.3f));
            canvas.stroke(osc, 0.0f, 0.0f, p.width(), p.height(), thin);
            const float on = level > 0.005f ? 1.0f : 0.3f;
            canvas.setColor(colour::inkA(0.12f * on));
            canvas.stroke(sub, 0.0f, 0.0f, p.width(), p.height(), p.px(5.0f));
            canvas.setColor(colour::inkA(on));
            canvas.stroke(sub, 0.0f, 0.0f, p.width(), p.height(), p.px(1.6f));

            hline(canvas, x, p.px(172.0f), w, thin, colour::inkA(0.1f));
            caps(canvas, ctx, "NOISE", x, p.px(186.0f), p.px(12.0f), 0.5f);
            // A fixed scatter, so the picture holds still: taller and brighter with level.
            std::uint32_t seed = 0x51ed270bu;
            const float mid = p.px(228.0f);
            for (int i = 0; i < 148; ++i) {
                seed = seed * 1664525u + 1013904223u;
                const float r = static_cast<float>(seed >> 8) / 16777216.0f;
                const float hh = p.px(1.0f + 17.0f * r * r * std::sqrt(std::clamp(noise, 0.0f, 1.0f)));
                canvas.setColor(colour::inkA(0.1f + 0.6f * noise * (0.4f + 0.6f * r)));
                canvas.rectangle(x + w * static_cast<float>(i) / 148.0f, mid - hh, thin, 2.0f * hh);
            }
        };
    }
    return page;
}

std::unique_ptr<Page> filterPage(Context& ctx, int which) {
    const bool first = which == 0;
    auto page =
        std::make_unique<Page>(ctx, first ? "FILTER 1  \xc2\xb7  FOCUS" : "FILTER 2  \xc2\xb7  FOCUS", [&ctx, first] {
            return choiceName(ctx, first ? ParamId::filt1Type : ParamId::filt2Type);
        });
    Page& p = *page;
    p.tokens(first ? ParamId::filt1Type : ParamId::filt2Type, nullptr, 11.5f, 12.0f);
    if (first) {
        p.toggle(ParamId::ladderPreSat, "Saturate after pole 1");
        p.toggle(ParamId::cutoffLink, "Link cutoff to Filter 2");
    } else {
        p.toggle(ParamId::cutoffLink, "Follow Filter 1 cutoff");
    }
    // The envelope zone sets the page's hooks, so it goes first and the rest chain onto it.
    envelopeZone(
        p, "FILTER ENVELOPE", ParamId::filtAttack, ParamId::filtDecay, ParamId::filtSustain, ParamId::filtRelease,
        [&ctx] { return ctx.model.visuals().envFiltValue; }, 152.0f, 78.0f);
    const ParamId cutoffId = first ? ParamId::cutoff1 : ParamId::cutoff2;
    const ParamId resId = first ? ParamId::res1 : ParamId::res2;
    p.valueAt(cutoffId, "CUTOFF", 0, 0).setLive([&ctx, first] {
        return first ? ctx.model.visuals().effCutoff1 : ctx.model.visuals().effCutoff2;
    });
    p.valueAt(resId, "RESONANCE", 1, 0).setLive([&ctx, first] {
        return first ? ctx.model.visuals().effRes1 : ctx.model.visuals().effRes2;
    });
    p.valueAt(ParamId::filtEnvAmt, "ENVELOPE", 0, 1);
    p.valueAt(ParamId::keyTrack, "KEY TRACK", 1, 1);

    // The response, measured from the engine's own filter, over the live light it shapes and the
    // waveform leaving it. Its handle is the cutoff: across for the frequency, up for resonance.
    auto view = std::make_shared<ResponseView>(ctx, !first);
    auto scope = std::make_shared<Scope>();
    auto scopeTrace = std::make_shared<Trace>();
    auto& g = p.own<Graph>(ctx);
    p.place(g, kCentreX, 14.0f, kCentreW, 256.0f);
    g.setInsets(10.0f, 20.0f, 10.0f, 20.0f);
    g.onPaint = [&ctx, first, view, scope, scopeTrace](visage::Canvas& canvas, Graph& graph) {
        hba::kit::drawCaption(canvas, graph, "RESPONSE  \xc2\xb7  -34 dBFS");
        if (scope->read(ctx.model, first ? StageTap::filter1 : StageTap::filter2)) {
            scopeTrace->set(scope->shown(), -1.6f, 1.6f);
            scopeTrace->draw(canvas, graph, Trace::Look::ghost, -1.0f, 0.8f);
        }
        view->draw(canvas, graph, FreqPlot{graph.plotX(), graph.plotY(), graph.plotW(), graph.plotH()});
    };
    g.animate = [&ctx, view] { return view->tick() || ctx.model.visuals().sounding; };
    // Where the cutoff is: a linked Filter 2 rides Filter 1 at an offset, so show where it really is.
    const auto actual = [&ctx, first, cutoffId] {
        float hz = ctx.model.get(cutoffId);
        if (!first && ctx.model.get(ParamId::cutoffLink) > 0.5f)
            hz = std::clamp(ctx.model.get(ParamId::cutoff1) * hz / 2400.0f, 22.0f, 19500.0f);
        return hz;
    };
    Graph::Handle cutoff;
    cutoff.name = "Cutoff";
    cutoff.x = static_cast<int>(cutoffId);
    cutoff.y = static_cast<int>(resId);
    // The handle sits on the response as set (the cutoff and resonance the controls hold), at the cutoff: on
    // the drawn curve wherever nothing moves the filter, and still while modulation moves the drawn one.
    // Across moves the cutoff; up and down move the resonance until the response at the cutoff meets the
    // pointer (Newton steps on the measured response, then one set); where it hardly rises with resonance (a
    // band-pass's), a bounded nudge. A sideways drag leaves the resonance alone.
    cutoff.place = [&ctx, resId, view, actual](bool) {
        const float hz = actual();
        return visage::Point{hzToSpec(hz), view->unitAsSet(hz, ctx.model.get(resId))};
    };
    auto drag = std::make_shared<CutoffDrag>(
        ctx, resId, [&ctx, resId, view, actual] { return view->unitAsSet(actual(), ctx.model.get(resId)); });
    cutoff.pick = [&ctx, first, cutoffId, resId, view, actual, drag](visage::Point u) {
        float hz = specToHz(u.x);
        // A linked Filter 2 holds an offset from Filter 1: turn the place pointed at back into one.
        if (!first && ctx.model.get(ParamId::cutoffLink) > 0.5f)
            hz = hz * 2400.0f / std::max(20.0f, ctx.model.get(ParamId::cutoff1));
        ctx.model.set(cutoffId, clampToRange(spec(cutoffId), hz));
        if (!drag->vertical(u.y))
            return;
        const float at = actual();
        float res = std::clamp(ctx.model.get(resId), 0.0f, 1.0f);
        for (int step = 0; step < 6; ++step) {
            const float level = view->unitAsSet(at, res);
            const float gap = u.y - level;
            if (std::abs(gap) < 0.004f)
                break;
            const float probe = std::clamp(res + (gap > 0.0f ? 0.04f : -0.04f), 0.0f, 1.0f);
            if (probe == res)
                break;
            const float slope = (view->unitAsSet(at, probe) - level) / (probe - res);
            if (std::abs(slope) < 0.05f) {
                res = std::clamp(res + std::clamp(0.5f * gap, -0.04f, 0.04f), 0.0f, 1.0f);
                break;
            }
            res = std::clamp(res + gap / slope, 0.0f, 1.0f);
        }
        ctx.model.set(resId, res);
    };
    g.addHandle(std::move(cutoff));
    return page;
}

std::unique_ptr<Page> saturatePage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "SATURATE  \xc2\xb7  FOCUS", [&ctx] { return choiceName(ctx, ParamId::satType); });
    Page& p = *page;
    p.tokens(ParamId::satType, nullptr, 11.5f, 11.0f);
    p.toggle(ParamId::satPost, "Saturate after Filter 2");
    p.valueAt(ParamId::drive, "DRIVE", 0, 0).setLive([&ctx] { return ctx.model.visuals().effDrive; });
    auto& balance = p.valueAt(ParamId::filterBalance, "FILTER BALANCE", 1, 0);
    balance.setLive([&ctx] { return ctx.model.visuals().effFilterBal; });
    // Serial 6 always runs Filter 2 after its six poles: there is nothing to balance there.
    balance.setRelevant([&ctx] {
        return filterBalanceApplies(
            static_cast<FilterRouting>(static_cast<int>(std::lround(ctx.model.get(ParamId::filterRouting)))));
    });
    auto& character = p.own<TokenRow>(ctx, ParamId::vintageAir, 12.0f, 14.0f, 24.0f);

    struct Shape {
        std::array<float, 256> cycle{};
        std::array<float, 6> harmonics{};
        float key = -1.0f;
    };
    auto shape = std::make_shared<Shape>();
    auto& drivePad = p.own<DragPad>(ctx, fixed(ParamId::drive), fixed(ParamId::drive));
    {
        auto before = std::move(p.onLayout);
        p.onLayout = [&p, &character, &drivePad, before = std::move(before)] {
            if (before)
                before();
            character.setBounds(p.px(kRightX), p.px(118.0f), p.px(kRightW), p.px(96.0f));
            drivePad.setBounds(p.px(kCentreX), p.px(40.0f), p.px(216.0f), p.px(216.0f));
        };
    }
    p.onTick = [&ctx, shape] {
        const int type = static_cast<int>(std::lround(ctx.model.get(ParamId::satType)));
        const float drive = ctx.model.get(ParamId::drive);
        const float key = static_cast<float>(type) * 10.0f + drive;
        if (key == shape->key)
            return false;
        shape->key = key;
        Engine::saturatorCycle(static_cast<SatType>(type), drive, shape->cycle.data(),
                               static_cast<int>(shape->cycle.size()));
        // Harmonic content of the shaped sine, relative to its fundamental.
        std::array<float, 8> mag{};
        const float n = static_cast<float>(shape->cycle.size());
        for (int k = 1; k <= 7; ++k) {
            float re = 0.0f, im = 0.0f;
            for (std::size_t i = 0; i < shape->cycle.size(); ++i) {
                const float ph = 6.2831853f * static_cast<float>(k) * static_cast<float>(i) / n;
                re += shape->cycle[i] * std::cos(ph);
                im -= shape->cycle[i] * std::sin(ph);
            }
            mag[static_cast<std::size_t>(k)] = std::sqrt(re * re + im * im) * 2.0f / n;
        }
        for (std::size_t h = 0; h < shape->harmonics.size(); ++h) {
            const float rel = mag[h + 2] / std::max(mag[1], 1.0e-5f);
            shape->harmonics[h] = std::clamp((20.0f * std::log10(std::max(rel, 1.0e-6f)) + 66.0f) / 66.0f, 0.0f, 1.0f);
        }
        return true;
    };
    p.onDraw = [&p, &ctx, shape](visage::Canvas& canvas) {
        caps(canvas, ctx, "CHARACTER", p.px(kRightX), p.px(100.0f), p.px(12.0f), 0.5f);
        caps(canvas, ctx, "TRANSFER", p.px(kCentreX), p.px(24.0f), p.px(12.0f), 0.5f);
        const float x = p.px(kCentreX), y = p.px(40.0f), size = p.px(216.0f);
        const float line = std::max(1.0f, p.px(0.7f));
        hline(canvas, x, y + size * 0.5f, size, line, colour::inkA(0.14f));
        vline(canvas, x + size * 0.5f, y, size, line, colour::inkA(0.14f));
        for (int d = 0; d < 20; ++d) { // identity, dashed
            const float t0 = static_cast<float>(d) / 20.0f, t1 = t0 + 0.02f;
            canvas.setColor(colour::inkA(0.3f));
            canvas.segment(x + size * t0, y + size * (1.0f - t0), x + size * t1, y + size * (1.0f - t1), line, true);
        }
        // The rising half of the cycle traces the curve from -1 to +1.
        float peak = 1.0f;
        for (float v : shape->cycle)
            peak = std::max(peak, std::abs(v));
        visage::Path path;
        const int n = static_cast<int>(shape->cycle.size());
        for (int i = -n / 4; i <= n / 4; ++i) {
            const auto idx = static_cast<std::size_t>((i + n) % n);
            const float in = std::sin(6.2831853f * static_cast<float>(i) / static_cast<float>(n));
            const float px_ = x + size * (in + 1.0f) * 0.5f;
            const float py_ = y + size * 0.5f - shape->cycle[idx] / peak * size * 0.5f;
            if (i == -n / 4)
                path.moveTo(px_, py_);
            else
                path.lineTo(px_, py_);
        }
        canvas.setColor(colour::inkA(0.16f));
        canvas.stroke(path, 0.0f, 0.0f, p.width(), p.height(), p.px(5.0f));
        canvas.setColor(colour::ink);
        canvas.stroke(path, 0.0f, 0.0f, p.width(), p.height(), p.px(1.5f));
        caps(canvas, ctx, "IN", x + size - p.px(14.0f), y + size + p.px(4.0f), p.px(12.0f), 0.4f, 8.0f);
        caps(canvas, ctx, "OUT", x, y - p.px(1.0f), p.px(12.0f), 0.4f, 8.0f);

        const float hx = p.px(kCentreX + 262.0f);
        caps(canvas, ctx, "HARMONICS", hx, p.px(24.0f), p.px(12.0f), 0.5f);
        for (std::size_t h = 0; h < shape->harmonics.size(); ++h) {
            const float bx = hx + p.px(8.0f + 36.0f * static_cast<float>(h));
            const float bw = std::max(2.0f, p.px(4.0f));
            canvas.setColor(colour::inkA(0.12f));
            canvas.rectangle(bx, y, bw, size);
            const float level = shape->harmonics[h];
            // Coloured by where that harmonic of a 155 Hz note lands in the spectrum.
            canvas.setColor(spectralArgb(hzToSpec(155.0f * static_cast<float>(h + 2))));
            canvas.rectangle(bx, y + size * (1.0f - level), bw, size * level);
            text(canvas, ctx, std::to_string(h + 2), bx - p.px(8.0f), y + size + p.px(4.0f), p.px(18.0f), p.px(12.0f),
                 9.0f, 0.5f, Weight::regular, visage::Font::kCenter);
        }
    };
    return page;
}

std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  \xc2\xb7  FOCUS", [] { return std::string("Space"); });
    Page& p = *page;
    p.setNote("Phaser, chorus, tape delay and reverb,\nin that order.");
    p.valueAt(ParamId::phaserMix, "PHASER", 0, 0);
    p.valueAt(ParamId::phaserRate, "PHASER RATE", 1, 0);
    p.valueAt(ParamId::chorusMix, "CHORUS", 0, 1);
    p.valueAt(ParamId::delayMix, "DELAY", 1, 1);
    p.valueAt(ParamId::delayTime, "DELAY TIME", 0, 2);
    p.valueAt(ParamId::reverbMix, "REVERB", 1, 2);
    p.valueAt(ParamId::reverbDecay, "REVERB RT60", 0, 3); // measured at 1 kHz: Size is its RT60

    // What a single hit becomes. Delay repeats stand on a time line (left head up, right head down)
    // at the engine's own times and levels; the reverb is the envelope beneath them. The first
    // repeat is a handle (across for its time, up for its level), and so is the reverb's tail
    // (across for how long it rings, up for how loud).
    constexpr float kSpan = 2.4f; // seconds across
    auto& g = p.own<Graph>(ctx);
    p.place(g, kCentreX, 14.0f, kCentreW, 256.0f);
    g.setInsets(16.0f, 20.0f, 10.0f, 20.0f);
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        auto& m = ctx.model;
        const float delayMix = m.get(ParamId::delayMix), reverbMix = m.get(ParamId::reverbMix);
        const float delaySec = m.get(ParamId::delayTime), decay = m.get(ParamId::reverbDecay);
        const float thin = std::max(1.0f, graph.px(0.8f));
        const float mid = graph.toY(0.5f), reach = graph.plotH() * 0.5f;
        const auto at = [&graph](float seconds) { return graph.toX(seconds / kSpan); };
        hba::kit::drawCaption(canvas, graph, "ONE HIT, AFTERWARDS");
        // Reverb: a 60 dB fall over the decay time.
        if (reverbMix > 0.005f) {
            visage::Path tail;
            constexpr int kSteps = 64;
            const float start = 0.02f;
            const auto amp = [&](float t) {
                return std::sqrt(reverbMix) * std::pow(10.0f, -3.0f * t / std::max(0.05f, decay));
            };
            for (int i = 0; i <= kSteps; ++i) {
                const float t = start + (kSpan - start) * static_cast<float>(i) / static_cast<float>(kSteps);
                if (i == 0)
                    tail.moveTo(at(t), mid - reach * amp(t));
                else
                    tail.lineTo(at(t), mid - reach * amp(t));
            }
            for (int i = kSteps; i >= 0; --i) {
                const float t = start + (kSpan - start) * static_cast<float>(i) / static_cast<float>(kSteps);
                tail.lineTo(at(t), mid + reach * amp(t));
            }
            tail.close();
            canvas.setColor(visage::Brush::linear(colour::inkA(0.22f), colour::inkA(0.03f), {graph.plotX(), 0.0f},
                                                  {graph.plotX() + graph.plotW(), 0.0f}));
            canvas.fill(tail, 0.0f, 0.0f, graph.width(), graph.height());
        }
        hline(canvas, graph.plotX(), mid, graph.plotW(), thin, colour::inkA(0.16f));
        for (int k = 0; k <= 2; ++k) {
            const float tx = at(static_cast<float>(k));
            vline(canvas, tx, mid - graph.px(3.0f), graph.px(6.0f), thin, colour::inkA(0.3f));
            text(canvas, ctx, k == 0 ? "0" : std::to_string(k) + " s", tx + graph.px(3.0f),
                 graph.plotY() + graph.plotH() + graph.px(4.0f), graph.px(30.0f), graph.px(12.0f), 9.0f, 0.4f);
        }
        caps(canvas, ctx, "L", graph.plotX() - graph.px(13.0f), mid - graph.px(16.0f), graph.px(10.0f), 0.3f, 7.5f);
        caps(canvas, ctx, "R", graph.plotX() - graph.px(13.0f), mid + graph.px(6.0f), graph.px(10.0f), 0.3f, 7.5f);
        // The dry hit.
        canvas.setColor(colour::ink);
        canvas.rectangle(graph.plotX(), mid - reach, std::max(1.5f, graph.px(1.6f)), 2.0f * reach);
        // Repeats.
        const float presence = delayMix > 0.005f ? 0.35f + 0.65f * std::sqrt(delayMix) : 0.14f;
        for (const Echo& e : delayEchoes(delaySec)) {
            if (e.time > kSpan || e.gain < 0.01f)
                continue;
            const float hh = reach * (0.16f + 0.84f * e.gain) * (delayMix > 0.005f ? std::sqrt(delayMix) : 0.5f);
            canvas.setColor(colour::inkA(presence * (0.35f + 0.65f * std::sqrt(e.gain))));
            canvas.rectangle(at(e.time), e.right ? mid : mid - hh, std::max(1.4f, graph.px(1.6f)), hh);
        }
    };
    g.watch = [&ctx] { return ctx.model.get(ParamId::reverbMix) * 3.0f + ctx.model.get(ParamId::delayMix) * 5.0f; };

    Graph::Handle echo;
    echo.name = "Delay";
    echo.x = static_cast<int>(ParamId::delayTime);
    echo.y = static_cast<int>(ParamId::delayMix);
    echo.place = [&ctx](bool) {
        const float mix = ctx.model.get(ParamId::delayMix);
        return visage::Point{ctx.model.get(ParamId::delayTime) / kSpan, 0.5f + 0.5f * std::sqrt(mix)};
    };
    echo.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::delayTime, clampToRange(spec(ParamId::delayTime), u.x * kSpan));
        const float a = std::clamp((u.y - 0.5f) * 2.0f, 0.0f, 1.0f);
        ctx.model.set(ParamId::delayMix, a * a);
    };
    g.addHandle(std::move(echo));
    Graph::Handle tail;
    tail.name = "Reverb";
    tail.x = static_cast<int>(ParamId::reverbDecay);
    tail.y = static_cast<int>(ParamId::reverbMix);
    // Under the line, clear of the repeats above it: across is how long it rings (the whole range,
    // left to right), down is how loud.
    tail.place = [&ctx](bool) {
        const auto& r = spec(ParamId::reverbDecay);
        const float decay = ctx.model.get(ParamId::reverbDecay), mix = ctx.model.get(ParamId::reverbMix);
        return visage::Point{std::clamp((decay - r.min) / (r.max - r.min), 0.0f, 1.0f), 0.5f - 0.5f * std::sqrt(mix)};
    };
    tail.pick = [&ctx](visage::Point u) {
        const auto& r = spec(ParamId::reverbDecay);
        ctx.model.set(ParamId::reverbDecay, clampToRange(r, r.min + u.x * (r.max - r.min)));
        const float a = std::clamp((0.5f - u.y) * 2.0f, 0.0f, 1.0f);
        ctx.model.set(ParamId::reverbMix, a * a);
    };
    g.addHandle(std::move(tail));
    return page;
}

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUT  \xc2\xb7  FOCUS", [] { return std::string("Output"); });
    Page& p = *page;
    // How notes are played, in the words every HBA instrument uses, and the glide drawn.
    hba::kit::voicingColumn(p, voicing());
    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 14.0f, kCentreW, 150.0f);
    glide.animate = [&ctx] { return ctx.model.visuals().sounding; };
    {
        auto& g = p.own<Tape>(ctx, ParamId::glide, "GLIDE");
        g.setCompact(true);
        p.place(g, kCentreX, 196.0f, 150.0f, 46.0f);
        auto& out = p.own<Tape>(ctx, ParamId::outputGain, "OUTPUT");
        out.setCompact(true);
        p.place(out, kCentreX + 169.0f, 196.0f, 150.0f, 46.0f);
        auto& mono = p.own<Tape>(ctx, ParamId::monoSubHz, "MONO BELOW");
        mono.setCompact(true);
        p.place(mono, kCentreX + 338.0f, 196.0f, 150.0f, 46.0f);
    }
    auto& monoPad = p.own<DragPad>(ctx, fixed(ParamId::monoSubHz), DragPad::Pick{});
    monoPad.setCursor(visage::MouseCursor::HorizontalResize);
    monoPad.setAbsoluteX([](float t) { return clampToRange(spec(ParamId::monoSubHz), specToHz(t)); });
    p.place(monoPad, kRightX, 44.0f, kRightW, 120.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const auto& tel = ctx.model.visuals();
        const float x = p.px(kRightX), w = p.px(kRightW);
        const float thin = std::max(1.0f, p.px(0.8f));

        // What leaves the instrument, on the bench's frequency axis.
        caps(canvas, ctx, "AT THE OUTPUT", x, p.px(24.0f), p.px(12.0f), 0.5f);
        const bool limiting = tel.gainReductionDb > 0.1f;
        char buf[40];
        std::snprintf(buf, sizeof buf, "Limiter  %.1f dB", static_cast<double>(-tel.gainReductionDb));
        text(canvas, ctx, buf, x, p.px(22.0f), w, p.px(15.0f), 11.0f, limiting ? 0.95f : 0.4f, Weight::regular,
             visage::Font::kRight);
        const FreqPlot plot{x, p.px(44.0f), w, p.px(120.0f)};
        // Below this the output is summed to mono.
        const float monoHz = ctx.model.get(ParamId::monoSubHz);
        const float mx = plot.at(monoHz);
        if (mx > plot.x + p.px(1.0f)) {
            canvas.setColor(colour::inkA(0.055f));
            canvas.rectangle(plot.x, plot.y, mx - plot.x, plot.h);
            vline(canvas, mx, plot.y, plot.h, thin, colour::inkA(0.4f));
            if (mx - plot.x > p.px(34.0f))
                caps(canvas, ctx, "MONO", plot.x + p.px(5.0f), plot.y + p.px(4.0f), p.px(10.0f), 0.42f, 7.5f);
        }
        freqGrid(canvas, ctx, plot);
        freqLight(canvas, ctx, plot, StageTap::output, 1.0f, true);
        // The limiter's bite, hanging from the ceiling: 12 dB is the full height.
        hline(canvas, plot.x, plot.y, plot.w, thin, colour::inkA(limiting ? 0.5f : 0.16f));
        if (limiting) {
            const float bite = plot.h * std::min(1.0f, tel.gainReductionDb / 12.0f);
            canvas.setColor(colour::alert);
            canvas.rectangle(plot.x + plot.w - p.px(2.5f), plot.y, p.px(2.5f), bite);
        }

        caps(canvas, ctx, "VOICES", x, p.px(246.0f), p.px(12.0f), 0.5f);
        for (int i = 0; i < Engine::kMaxVoices; ++i) {
            const float d = p.px(6.0f);
            const float vx = p.px(kRightX + 62.0f + static_cast<float>(i) * 14.5f), vy = p.px(249.0f);
            if (i < tel.activeVoices) {
                canvas.setColor(colour::ink);
                canvas.circle(vx, vy, d);
            } else {
                canvas.setColor(colour::inkA(0.3f));
                canvas.ring(vx, vy, d, std::max(1.0f, p.px(0.9f)));
            }
        }
    };
    p.onTick = [&ctx, voices = -1, reduction = -1.0f, monoHz = -1.0f, wasLit = false]() mutable {
        const auto& tel = ctx.model.visuals();
        const float mono = ctx.model.get(ParamId::monoSubHz);
        const bool lit = ctx.spectra != nullptr && ctx.spectra->energy(StageTap::output) > 0.004f;
        const bool changed =
            tel.activeVoices != voices || tel.gainReductionDb != reduction || mono != monoHz || lit || wasLit;
        voices = tel.activeVoices;
        reduction = tel.gainReductionDb;
        monoHz = mono;
        wasLit = lit;
        return changed;
    };
    return page;
}

std::unique_ptr<Page> envelopePage(Context& ctx, bool amp) {
    auto page = std::make_unique<Page>(ctx, amp ? "MOTION  \xc2\xb7  ENV A" : "MOTION  \xc2\xb7  ENV F",
                                       [amp] { return std::string(amp ? "Amp envelope" : "Filter envelope"); });
    Page& p = *page;
    if (amp) {
        envelopeZone(
            p, "SHAPE", ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain, ParamId::ampRelease,
            [&ctx] { return ctx.model.visuals().envAmpValue; }, 40.0f, 196.0f, kCentreX, kCentreW);
        p.valueAt(ParamId::ampAttack, "ATTACK", 0, 0);
        p.valueAt(ParamId::ampDecay, "DECAY", 1, 0);
        p.valueAt(ParamId::ampSustain, "SUSTAIN", 0, 1);
        p.valueAt(ParamId::ampRelease, "RELEASE", 1, 1);
    } else {
        envelopeZone(
            p, "SHAPE", ParamId::filtAttack, ParamId::filtDecay, ParamId::filtSustain, ParamId::filtRelease,
            [&ctx] { return ctx.model.visuals().envFiltValue; }, 40.0f, 196.0f, kCentreX, kCentreW);
        p.valueAt(ParamId::filtAttack, "ATTACK", 0, 0);
        p.valueAt(ParamId::filtDecay, "DECAY", 1, 0);
        p.valueAt(ParamId::filtSustain, "SUSTAIN", 0, 1);
        p.valueAt(ParamId::filtRelease, "RELEASE", 1, 1);
        p.valueAt(ParamId::filtEnvAmt, "AMOUNT", 0, 2);
    }
    return page;
}

// An LFO: its shape, mode and destination on the left; its shape drawn in the centre, on its own musical grid,
// with what it plays now and the next bars as it plays them; its timing and depth on the right, with the
// shape strip (and the shape browser over the page) under them.
std::unique_ptr<Page> lfoPage(Context& ctx, int lane) {
    const auto pick = [lane](ParamId one, ParamId two) { return lane == 0 ? one : two; };
    const ParamId shape = pick(ParamId::lfo1Shape, ParamId::lfo2Shape);
    const ParamId mode = pick(ParamId::lfo1Mode, ParamId::lfo2Mode);
    auto page = std::make_unique<Page>(
        ctx, lane == 0 ? "MOTION  \xc2\xb7  LFO 1" : "MOTION  \xc2\xb7  LFO 2", [&ctx, shape, mode] {
            return static_cast<hba::dsp::LaneMode>(std::lround(ctx.model.get(mode))) == hba::dsp::LaneMode::oneShot
                       ? std::string("Envelope")
                       : choiceName(ctx, shape);
        });
    Page& p = *page;
    p.tokens(shape, nullptr, 11.0f, 11.0f);
    p.tokens(mode, "MODE", 11.0f, 11.0f);
    p.toggle(pick(ParamId::lfo1Loop, ParamId::lfo2Loop), "Loop to sustain");
    p.chooser(pick(ParamId::lfo1Dest, ParamId::lfo2Dest), "MOVES");

    hba::kit::MotionValues values;
    values.length = static_cast<int>(pick(ParamId::lfo1Length, ParamId::lfo2Length));
    values.hz = static_cast<int>(pick(ParamId::lfo1Rate, ParamId::lfo2Rate));
    values.feel = static_cast<int>(pick(ParamId::lfo1Feel, ParamId::lfo2Feel));
    values.speed = static_cast<int>(pick(ParamId::lfo1Speed, ParamId::lfo2Speed));
    values.phase = static_cast<int>(pick(ParamId::lfo1Phase, ParamId::lfo2Phase));
    values.swing = static_cast<int>(pick(ParamId::lfo1Swing, ParamId::lfo2Swing));
    values.sustain = static_cast<int>(pick(ParamId::lfo1Sustain, ParamId::lfo2Sustain));
    values.depth = static_cast<int>(pick(ParamId::lfo1Amt, ParamId::lfo2Amt));
    hba::kit::addMotionValues(p, lane, values);
    hba::kit::addMotion(p, lane); // last: its browser draws over the page
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    auto& responses = p.own<TextButton>(ctx, "Responses", [&ctx] {
        if (ctx.openMapping)
            ctx.openMapping(hba::kit::kNoSource, -1);
    });
    p.place(responses, kLeftX, 110.0f, 120.0f, 28.0f);
    auto* editor = p.adopt(makeMatrixEditor(ctx));
    p.place(*editor, kCentreX, 40.0f, kRightX + kRightW - kCentreX, 232.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "SIXTEEN ROUTES", p.px(kCentreX), p.px(24.0f), p.px(12.0f), 0.5f);
    };
    return page;
}

// The responses: one source's routes, each with its own curve over the source's travel.
std::unique_ptr<Page> responsesPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  RESPONSES", [&ctx] { return hba::kit::mappingTitle(ctx); });
    Page& p = *page;
    auto* editor = p.adopt(hba::kit::makeMappingEditor(ctx));
    p.onLayout = [&p, editor] { editor->setBounds(0.0f, 0.0f, p.width(), p.height()); };
    return page;
}

class Deck final : public Panel {
  public:
    explicit Deck(Context& ctx) : Panel(ctx) {
        pages_.push_back(sourcePage(ctx, 0));
        pages_.push_back(sourcePage(ctx, 1));
        pages_.push_back(sourcePage(ctx, 2));
        pages_.push_back(filterPage(ctx, 0));
        pages_.push_back(saturatePage(ctx));
        pages_.push_back(filterPage(ctx, 1));
        pages_.push_back(spacePage(ctx));
        pages_.push_back(outputPage(ctx));
        pages_.push_back(envelopePage(ctx, true));
        pages_.push_back(envelopePage(ctx, false));
        pages_.push_back(lfoPage(ctx, 0));
        pages_.push_back(lfoPage(ctx, 1));
        pages_.push_back(matrixPage(ctx));
        pages_.push_back(responsesPage(ctx));
        pages_.push_back(makeLibrary(ctx));
        for (auto& page : pages_) {
            addChild(page.get());
            page->setVisible(false);
        }
        current_ = wanted();
        pages_[current_]->setVisible(true);
        reveal_.snap(1.0f);
    }

    void resized() override { place(); }

    void tick() override {
        const std::size_t want = wanted();
        if (want != current_) {
            pages_[current_]->setVisible(false);
            pages_[current_]->setAlphaTransparency(1.0f);
            current_ = want;
            pages_[current_]->setVisible(true);
            reveal_.snap(0.0f);
            reveal_.target = 1.0f;
            place();
        }
        if (reveal_.step(context_.dt, 0.07f)) {
            place();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(colour::bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    std::size_t wanted() const {
        switch (context_.focus) {
        case Focus::source:
            return static_cast<std::size_t>(std::clamp(context_.sourceTab, 0, 2));
        case Focus::filter1:
            return 3;
        case Focus::saturate:
            return 4;
        case Focus::filter2:
            return 5;
        case Focus::space:
            return 6;
        case Focus::output:
            return 7;
        case Focus::motion:
            return 8 + static_cast<std::size_t>(context_.motionTab);
        case Focus::library:
            return pages_.size() - 1;
        }
        return 3;
    }

    // The incoming page rises a few pixels as it fades in.
    void place() {
        const float t = smoothstep(reveal_.value);
        auto& page = *pages_[current_];
        page.setBounds(0.0f, (1.0f - t) * px(10.0f), width(), height());
        page.setAlphaTransparency(reveal_.value >= 1.0f ? 1.0f : t);
    }

    std::vector<std::unique_ptr<visage::Frame>> pages_; // Valence pages and the kit's library
    std::size_t current_ = 3;
    Smooth reveal_;
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace vl::ui
