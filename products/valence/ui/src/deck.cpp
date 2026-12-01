// SPDX-License-Identifier: AGPL-3.0-or-later
// The focus deck: the controls of whatever is selected on the bench. Every page shares three
// zones - what it is (left), its scales (centre), what it is doing right now (right).
#include "mod.h"
#include "panels.h"
#include "spectrum.h"

#include <hba/kit/page.h>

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

// What a filter slot does to a flat signal, measured from the engine's own filter: its impulse
// response, transformed. The curve follows the modulated cutoff, so it moves as the sound does.
class ResponseView {
  public:
    ResponseView(Context& ctx, bool second) : ctx_(ctx), second_(second) {}

    bool tick() {
        auto& m = ctx_.model;
        const auto& tel = m.visuals();
        Key key;
        key.type = static_cast<int>(std::lround(m.get(second_ ? ParamId::filt2Type : ParamId::filt1Type)));
        float control = m.get(second_ ? ParamId::cutoff2 : ParamId::cutoff1);
        if (second_ && m.get(ParamId::cutoffLink) > 0.5f) // the engine's law: Filter 2 rides Filter 1, offset
            control = std::clamp(m.get(ParamId::cutoff1) * control / 2400.0f, 22.0f, 19500.0f);
        const float live = tel.sounding ? (second_ ? tel.effCutoff2 : tel.effCutoff1) : control;
        key.res = std::min(m.get(second_ ? ParamId::res2 : ParamId::res1), 0.99f); // as the engine clamps it
        key.sat = m.get(ParamId::ladderPreSat) > 0.5f;
        // Serial 6 follows Filter 1 with two more poles, tuned just above it.
        key.extraPoles =
            !second_ && static_cast<FilterRouting>(static_cast<int>(std::lround(m.get(ParamId::filterRouting)))) ==
                            FilterRouting::serial6;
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

  private:
    // Everything the measured curve depends on.
    struct Key {
        int type = -1, step = 0;
        float res = 0.0f;
        bool sat = false, extraPoles = false;
        bool operator==(const Key&) const = default;
    };

    static constexpr int kColumns = 150;
    static constexpr int kImpulse = 8192, kFft = 16384;
    static constexpr double kRate = 96000.0; // the engine's rate at 2x on a 48 kHz session
    static constexpr float kTopDb = 20.0f, kBottomDb = -52.0f;

    int bypassType() const { return second_ ? static_cast<int>(Filt2Type::bypass) : -1; }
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

    // Limits of this picture: it is measured at 96 kHz whatever the session runs at, and over a
    // window of 43 to 85 ms, so a resonance or comb tuned under about 100 Hz reads a little soft.
    void measure(const Key& key) {
        if (shifter())
            return;
        const float cutoffHz = live_;
        auto& sc = scratch();
        sc.re.fill(0.0f);
        sc.im.fill(0.0f);
        // A filter tuned low rings for longer, so it is listened to for longer.
        const int length = cutoffHz < 400.0f ? kImpulse : kImpulse / 2;
        Engine::filterImpulse(second_, key.type, cutoffHz, key.res, key.sat, kRate, sc.re.data(), length);
        // Ease the last quarter out, so a resonance still ringing at the end is not cut square.
        for (int i = length * 3 / 4; i < length; ++i) {
            const float t = static_cast<float>(i - length * 3 / 4) / static_cast<float>(length / 4);
            sc.re[static_cast<std::size_t>(i)] *= 0.5f + 0.5f * std::cos(3.14159265f * t);
        }
        sc.fft.transformComplex(sc.re.data(), sc.im.data(), false);
        const float binHz = static_cast<float>(kRate) / static_cast<float>(kFft);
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
            if (key.extraPoles) {
                // The engine's extra low-pass: 8% above the cutoff, Q = 0.78 + 4.8 res^2.
                const float f = specToHz(static_cast<float>(c) / static_cast<float>(kColumns - 1));
                const float fc = std::min(cutoffHz * 1.08f, 19000.0f), q = 0.78f + 4.8f * key.res * key.res;
                const float r = f / fc, real = 1.0f - r * r, imag = r / q;
                db -= 10.0f * std::log10(real * real + imag * imag);
            }
            db_[static_cast<std::size_t>(c)] = db;
        }
    }

    Context& ctx_;
    bool second_;
    int type_ = -1;
    Key key_;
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
        p.tape(ParamId::hyperDensity, "DENSITY").setRelevant(oscUses(ctx, ParamId::hyperDensity));
        auto& detune = p.tape(ParamId::hyperDetune, "DETUNE");
        detune.setLive([&ctx] { return ctx.model.visuals().effDetune; });
        detune.setRelevant(oscUses(ctx, ParamId::hyperDetune));
        p.tape(ParamId::hyperSpread, "SPREAD").setRelevant(oscUses(ctx, ParamId::hyperSpread));
        auto& morph = p.tape(ParamId::wtMorph, "MORPH");
        morph.setLive([&ctx] { return ctx.model.visuals().effMorph; });
        morph.setRelevant(oscUses(ctx, ParamId::wtMorph));
        p.tape(ParamId::osc1Shape, "SHAPE / PULSE WIDTH").setRelevant(oscUses(ctx, ParamId::osc1Shape));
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
        p.onLayout = [&p, &viewPad, &mix1, &mix2, &mixSub, &mixNoise] {
            viewPad.setBounds(p.px(kRightX), p.px(40.0f), p.px(kRightW), p.px(136.0f));
            int k = 0;
            for (DragPad* pad : {&mix1, &mix2, &mixSub, &mixNoise})
                pad->setBounds(p.px(kRightX + 78.0f * static_cast<float>(k++) - 4.0f), p.px(208.0f), p.px(70.0f),
                               p.px(36.0f));
        };
        p.onDraw = [&p, &ctx, view](visage::Canvas& canvas) {
            const float x = p.px(kRightX), w = p.px(kRightW);
            const std::string cap =
                view->hyper() ? "OSC 1  \xc2\xb7  " + std::to_string(view->voices()) +
                                    (view->voices() == 1 ? " VOICE" : " VOICES")
                              : (view->userTable() ? "OSC 1  \xc2\xb7  USER TABLE" : "OSC 1  \xc2\xb7  MORPH");
            caps(canvas, ctx, cap, x, p.px(24.0f), p.px(12.0f), 0.5f);
            view->draw(canvas, p, x + p.px(8.0f), p.px(44.0f), w - p.px(8.0f), p.px(128.0f));

            hline(canvas, x, p.px(180.0f), w, std::max(1.0f, p.px(0.8f)), colour::inkA(0.1f));
            caps(canvas, ctx, "MIX", x, p.px(194.0f), p.px(12.0f), 0.5f);
            const float bal = ctx.model.get(ParamId::oscBalance);
            // The engine's law: balance is Osc 2's share of an equal-power crossfade.
            const float g2 = std::clamp((bal + 1.0f) * 0.5f, 0.0f, 1.0f), g1 = 1.0f - g2;
            const float cw = p.px(62.0f), pitch = p.px(78.0f);
            const int o2 = static_cast<int>(std::lround(g2 * 100.0f));
            gauge(canvas, ctx, x, p.px(216.0f), cw, "Osc 1", 100 - o2, g1);
            gauge(canvas, ctx, x + pitch, p.px(216.0f), cw, "Osc 2", o2, g2);
            const float sub = ctx.model.get(ParamId::subLevel), noise = ctx.model.get(ParamId::noiseLevel);
            gauge(canvas, ctx, x + 2.0f * pitch, p.px(216.0f), cw, "Sub", static_cast<int>(std::lround(sub * 100.0f)),
                  sub);
            gauge(canvas, ctx, x + 3.0f * pitch, p.px(216.0f), cw, "Noise",
                  static_cast<int>(std::lround(noise * 100.0f)), noise);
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
        auto& balance = p.tape(ParamId::oscBalance, "OSC 1 : OSC 2");
        balance.setText(share);
        balance.setTickText(share);
        p.tape(ParamId::osc2Semi, "SEMITONES");
        p.tape(ParamId::osc2Fine, "FINE");
        p.tape(ParamId::syncAmount, "HARD SYNC", true);
        p.tape(ParamId::fmAmount, "PHASE FM", true);
        p.tape(ParamId::ringMod, "RING MOD", true);
        auto view = std::make_shared<OscView>(ctx, 1);
        p.onDraw = [&p, view](visage::Canvas& canvas) {
            const float top = p.leftBottom() + p.px(10.0f);
            view->drawFlat(canvas, p, p.px(kLeftX), top, p.px(248.0f), std::max(p.px(36.0f), p.px(264.0f) - top));
        };
        p.onTick = [view] { return view->tick(); };
    } else {
        p.tokens(ParamId::subShape, "SUB SHAPE");
        p.setNote("Direct shapes bypass the filters and stay mono.");
        p.tape(ParamId::subLevel, "SUB LEVEL");
        p.tape(ParamId::noiseLevel, "NOISE");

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
            const float x = p.px(kRightX), w = p.px(kRightW);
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
        p.tape(ParamId::cutoff1, "CUTOFF").setLive([&ctx] { return ctx.model.visuals().effCutoff1; });
        p.tape(ParamId::res1, "RESONANCE");
        p.tape(ParamId::filtEnvAmt, "ENVELOPE");
        p.tape(ParamId::keyTrack, "KEY TRACK");
    } else {
        p.toggle(ParamId::cutoffLink, "Follow Filter 1 cutoff");
        p.tape(ParamId::cutoff2, "CUTOFF").setLive([&ctx] { return ctx.model.visuals().effCutoff2; });
        p.tape(ParamId::res2, "RESONANCE");
        p.tape(ParamId::filtEnvAmt, "ENVELOPE  \xc2\xb7  SHARED");
        p.tape(ParamId::keyTrack, "KEY TRACK  \xc2\xb7  SHARED");
    }
    envelopeZone(
        p, "FILTER ENVELOPE", ParamId::filtAttack, ParamId::filtDecay, ParamId::filtSustain, ParamId::filtRelease,
        [&ctx] { return ctx.model.visuals().envFiltValue; }, 168.0f, 62.0f);
    auto view = std::make_shared<ResponseView>(ctx, !first);
    // The plot is an XY pad: across is cutoff, up is resonance.
    const ParamId cutoffId = first ? ParamId::cutoff1 : ParamId::cutoff2;
    auto& xy = p.own<DragPad>(ctx, fixed(cutoffId), fixed(first ? ParamId::res1 : ParamId::res2));
    xy.setCursor(visage::MouseCursor::Crosshair);
    xy.setAbsoluteX([&ctx, first, cutoffId](float t) {
        float hz = specToHz(t);
        // A linked Filter 2 holds an offset from Filter 1: turn the place pointed at back into one.
        if (!first && ctx.model.get(ParamId::cutoffLink) > 0.5f)
            hz = hz * 2400.0f / std::max(20.0f, ctx.model.get(ParamId::cutoff1));
        return clampToRange(spec(cutoffId), hz);
    });
    p.onLayout = [&p, &xy, envelope = std::move(p.onLayout)] {
        envelope();
        xy.setBounds(p.px(kRightX), p.px(44.0f), p.px(kRightW), p.px(82.0f));
    };
    p.onDraw = [&p, &ctx, view, envelope = std::move(p.onDraw)](visage::Canvas& canvas) {
        envelope(canvas);
        caps(canvas, ctx, "RESPONSE", p.px(kRightX), p.px(24.0f), p.px(12.0f), 0.5f);
        view->draw(canvas, p, FreqPlot{p.px(kRightX), p.px(44.0f), p.px(kRightW), p.px(82.0f)});
    };
    p.onTick = [view, envelope = std::move(p.onTick)] {
        const bool moved = envelope();
        return view->tick() || moved;
    };
    return page;
}

std::unique_ptr<Page> saturatePage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "SATURATE  \xc2\xb7  FOCUS", [&ctx] { return choiceName(ctx, ParamId::satType); });
    Page& p = *page;
    p.tokens(ParamId::satType, nullptr, 11.5f, 11.0f);
    p.toggle(ParamId::satPost, "Saturate after Filter 2");
    p.tape(ParamId::drive, "DRIVE").setLive([&ctx] { return ctx.model.visuals().effDrive; });
    p.tape(ParamId::filterBalance, "FILTER BALANCE").setLive([&ctx] { return ctx.model.visuals().effFilterBal; });
    auto& character = p.own<TokenRow>(ctx, ParamId::vintageAir, 12.0f, 14.0f, 24.0f);

    struct Shape {
        std::array<float, 256> cycle{};
        std::array<float, 6> harmonics{};
        float key = -1.0f;
    };
    auto shape = std::make_shared<Shape>();
    auto& drivePad = p.own<DragPad>(ctx, fixed(ParamId::drive), fixed(ParamId::drive));
    p.onLayout = [&p, &character, &drivePad] {
        character.setBounds(p.px(kCentreX), p.px(168.0f), p.px(kCentreW), p.px(60.0f));
        drivePad.setBounds(p.px(kRightX), p.px(46.0f), p.px(150.0f), p.px(150.0f));
    };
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
        caps(canvas, ctx, "CHARACTER", p.px(kCentreX), p.px(150.0f), p.px(12.0f), 0.5f);
        caps(canvas, ctx, "TRANSFER", p.px(kRightX), p.px(24.0f), p.px(12.0f), 0.5f);
        const float x = p.px(kRightX), y = p.px(46.0f), size = p.px(150.0f);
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

        const float hx = p.px(kRightX + 186.0f);
        caps(canvas, ctx, "HARMONICS", hx, p.px(24.0f), p.px(12.0f), 0.5f);
        for (std::size_t h = 0; h < shape->harmonics.size(); ++h) {
            const float bx = hx + p.px(4.0f + 20.0f * static_cast<float>(h));
            const float bw = std::max(1.5f, p.px(1.8f));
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
    p.tape(ParamId::phaserMix, "PHASER");
    p.tape(ParamId::phaserRate, "PHASER RATE");
    p.tape(ParamId::chorusMix, "CHORUS");
    p.tape(ParamId::delayMix, "DELAY");
    p.tape(ParamId::delayTime, "DELAY TIME", true);
    p.tape(ParamId::reverbMix, "REVERB", true);
    p.tape(ParamId::reverbDecay, "REVERB SIZE", true);

    // Left: what a single hit becomes. Delay repeats stand on a time line (left head up, right
    // head down) at the engine's own times and levels; the reverb is the envelope beneath them.
    p.onTick = [&ctx, last = -1.0f]() mutable {
        const auto& m = ctx.model;
        const float key = m.get(ParamId::delayMix) * 3.1f + m.get(ParamId::delayTime) * 17.0f +
                          m.get(ParamId::reverbMix) * 7.3f + m.get(ParamId::reverbDecay) * 1.3f;
        const bool changed = key != last;
        last = key;
        return changed;
    };
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const auto& m = ctx.model;
        const float delayMix = m.get(ParamId::delayMix), reverbMix = m.get(ParamId::reverbMix);
        const float delaySec = m.get(ParamId::delayTime), decay = m.get(ParamId::reverbDecay);
        const float x = p.px(kLeftX), w = p.px(264.0f);
        const float mid = p.px(206.0f), reach = p.px(38.0f);
        const float thin = std::max(1.0f, p.px(0.8f));
        constexpr float kSpan = 2.4f; // seconds across
        const auto at = [&](float seconds) { return x + w * seconds / kSpan; };

        caps(canvas, ctx, "ONE HIT, AFTERWARDS", x, p.px(150.0f), p.px(12.0f), 0.45f, 8.5f);
        // Reverb: a 60 dB fall over the decay time.
        if (reverbMix > 0.005f) {
            visage::Path tail;
            constexpr int kSteps = 48;
            const float start = 0.02f;
            for (int i = 0; i <= kSteps; ++i) {
                const float t = start + (kSpan - start) * static_cast<float>(i) / static_cast<float>(kSteps);
                const float a = std::sqrt(reverbMix) * std::pow(10.0f, -3.0f * t / std::max(0.05f, decay));
                const float px_ = at(t), py_ = mid - reach * a;
                if (i == 0)
                    tail.moveTo(px_, py_);
                else
                    tail.lineTo(px_, py_);
            }
            for (int i = kSteps; i >= 0; --i) {
                const float t = start + (kSpan - start) * static_cast<float>(i) / static_cast<float>(kSteps);
                const float a = std::sqrt(reverbMix) * std::pow(10.0f, -3.0f * t / std::max(0.05f, decay));
                tail.lineTo(at(t), mid + reach * a);
            }
            tail.close();
            canvas.setColor(visage::Brush::linear(colour::inkA(0.2f), colour::inkA(0.03f), {x, 0.0f}, {x + w, 0.0f}));
            canvas.fill(tail, 0.0f, 0.0f, p.width(), p.height());
        }
        hline(canvas, x, mid, w, thin, colour::inkA(0.16f));
        for (int k = 0; k <= 2; ++k) {
            const float tx = at(static_cast<float>(k));
            vline(canvas, tx, mid - p.px(3.0f), p.px(6.0f), thin, colour::inkA(0.3f));
            text(canvas, ctx, k == 0 ? "0" : std::to_string(k) + " s", tx + p.px(3.0f), mid + reach + p.px(6.0f),
                 p.px(30.0f), p.px(12.0f), 8.5f, 0.38f);
        }
        // The dry hit.
        canvas.setColor(colour::ink);
        canvas.rectangle(x, mid - reach, std::max(1.5f, p.px(1.6f)), 2.0f * reach);
        // Repeats.
        const float presence = delayMix > 0.005f ? 0.35f + 0.65f * std::sqrt(delayMix) : 0.14f;
        for (const Echo& e : delayEchoes(delaySec)) {
            if (e.time > kSpan || e.gain < 0.01f)
                continue;
            const float hh = reach * (0.16f + 0.84f * e.gain) * (delayMix > 0.005f ? std::sqrt(delayMix) : 0.5f);
            canvas.setColor(colour::inkA(presence * (0.35f + 0.65f * std::sqrt(e.gain))));
            canvas.rectangle(at(e.time), e.right ? mid : mid - hh, std::max(1.2f, p.px(1.3f)), hh);
        }
        caps(canvas, ctx, "L", x - p.px(12.0f), mid - p.px(16.0f), p.px(10.0f), 0.3f, 7.5f);
        caps(canvas, ctx, "R", x - p.px(12.0f), mid + p.px(6.0f), p.px(10.0f), 0.3f, 7.5f);
    };
    return page;
}

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUT  \xc2\xb7  FOCUS", [] { return std::string("Output"); });
    Page& p = *page;
    p.tokens(ParamId::bendRange, "PITCH BEND");
    p.tokens(ParamId::octave, "OCTAVE");
    p.tokens(ParamId::quality, "OVERSAMPLING");
    p.tape(ParamId::outputGain, "OUTPUT");
    p.tape(ParamId::glide, "GLIDE");
    p.tape(ParamId::monoSubHz, "MONO BELOW");
    auto& voicing = p.own<TokenRow>(ctx, ParamId::playMode, 12.0f, 14.0f, 24.0f);
    auto& monoPad = p.own<DragPad>(ctx, fixed(ParamId::monoSubHz), DragPad::Pick{});
    monoPad.setCursor(visage::MouseCursor::HorizontalResize);
    monoPad.setAbsoluteX([](float t) { return clampToRange(spec(ParamId::monoSubHz), specToHz(t)); });
    p.onLayout = [&p, &voicing, &monoPad] {
        voicing.setBounds(p.px(kRightX), p.px(44.0f), p.px(kRightW), p.px(56.0f));
        monoPad.setBounds(p.px(kRightX), p.px(134.0f), p.px(kRightW), p.px(78.0f));
    };
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const auto& tel = ctx.model.visuals();
        const float x = p.px(kRightX), w = p.px(kRightW);
        const float thin = std::max(1.0f, p.px(0.8f));
        caps(canvas, ctx, "VOICING", x, p.px(24.0f), p.px(12.0f), 0.5f);

        // What leaves the instrument, on the bench's frequency axis.
        caps(canvas, ctx, "AT THE OUTPUT", x, p.px(114.0f), p.px(12.0f), 0.5f);
        const bool limiting = tel.gainReductionDb > 0.1f;
        char buf[40];
        std::snprintf(buf, sizeof buf, "Limiter  %.1f dB", static_cast<double>(-tel.gainReductionDb));
        text(canvas, ctx, buf, x, p.px(112.0f), w, p.px(15.0f), 11.0f, limiting ? 0.95f : 0.4f, Weight::regular,
             visage::Font::kRight);
        const FreqPlot plot{x, p.px(134.0f), w, p.px(78.0f)};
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
        p.setNote("Shapes the level of every voice.\nDrag the nodes or the scales.");
        p.tape(ParamId::ampAttack, "ATTACK");
        p.tape(ParamId::ampDecay, "DECAY");
        p.tape(ParamId::ampSustain, "SUSTAIN");
        p.tape(ParamId::ampRelease, "RELEASE");
        envelopeZone(
            p, "SHAPE", ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain, ParamId::ampRelease,
            [&ctx] { return ctx.model.visuals().envAmpValue; }, 40.0f, 150.0f);
    } else {
        p.setNote("Opens both filters. Amount sets how far,\nand which way.");
        p.tape(ParamId::filtAttack, "ATTACK");
        p.tape(ParamId::filtDecay, "DECAY");
        p.tape(ParamId::filtSustain, "SUSTAIN");
        p.tape(ParamId::filtRelease, "RELEASE");
        p.tape(ParamId::filtEnvAmt, "AMOUNT");
        envelopeZone(
            p, "SHAPE", ParamId::filtAttack, ParamId::filtDecay, ParamId::filtSustain, ParamId::filtRelease,
            [&ctx] { return ctx.model.visuals().envFiltValue; }, 40.0f, 150.0f);
    }
    return page;
}

std::unique_ptr<Page> lfoPage(Context& ctx, int lane) {
    const ParamId shape = lane == 0 ? ParamId::lfo1Shape : ParamId::lfo2Shape;
    const ParamId rate = lane == 0 ? ParamId::lfo1Rate : ParamId::lfo2Rate;
    const ParamId dest = lane == 0 ? ParamId::lfo1Dest : ParamId::lfo2Dest;
    const ParamId amt = lane == 0 ? ParamId::lfo1Amt : ParamId::lfo2Amt;
    auto page = std::make_unique<Page>(ctx, lane == 0 ? "MOTION  \xc2\xb7  LFO 1" : "MOTION  \xc2\xb7  LFO 2",
                                       [&ctx, shape] { return choiceName(ctx, shape); });
    Page& p = *page;
    p.tokens(shape, nullptr, 11.5f, 12.0f);
    p.chooser(dest, "MOVES");
    auto& rateTape = p.tape(rate, "RATE");
    rateTape.setText([&ctx, shape, rate](float v) {
        const int s = static_cast<int>(std::lround(ctx.model.get(shape)));
        return isLfoSynced(s) ? std::string(formatSyncDivision(v)) : formatValue(spec(rate), v);
    });
    // Synced, the scale is the note values themselves, and it snaps from one to the next.
    rateTape.setGrid([&ctx, shape] {
        std::vector<Tape::GridTick> ticks;
        if (isLfoSynced(static_cast<int>(std::lround(ctx.model.get(shape))))) {
            for (int i = 0; i < kSyncDivisionCount; ++i)
                ticks.push_back({syncDivisionRate(i), std::string(syncDivisionLabel(i))});
        }
        return ticks;
    });
    p.tape(amt, "DEPTH");
    auto* editor = p.adopt(makeCurveEditor(ctx, lane));
    auto* shelf = p.adopt(makeShapeShelf(ctx, lane));
    p.onLayout = [&p, editor, shelf] {
        editor->setBounds(p.px(kRightX - 40.0f), p.px(20.0f), p.px(kRightW + 40.0f), p.height() - p.px(30.0f));
        shelf->setBounds(p.px(kCentreX), p.px(150.0f), p.px(kCentreW), p.px(112.0f));
    };
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.setNote(
        "Click a source or destination to choose;\nshift-click steps back through them.\nDrag a bar to set depth.");
    auto* editor = p.adopt(makeMatrixEditor(ctx));
    p.onLayout = [&p, editor] {
        editor->setBounds(p.px(kCentreX), p.px(40.0f), p.px(kRightX + kRightW - kCentreX), p.px(232.0f));
    };
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "SIXTEEN ROUTES", p.px(kCentreX), p.px(24.0f), p.px(12.0f), 0.5f);
    };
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
            return 13;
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
