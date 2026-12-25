// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "world.h"

#include "played.h"

#include "tg/pad.h"

#include <hba/core/note_name.h>
#include <hba/kit/graph.h>
#include <hba/kit/hit.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/touch.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace tg::ui {

namespace {

constexpr int kCols = 320, kRows = 200;
constexpr double kFloorDb = 30.0; // the field shows 30 dB below its loudest line
constexpr float kChipTop = 38.0f; // PLAY and the X read-out, up from the bottom: the chords' letters run below them
using Lines = std::array<manifold::Line, manifold::kMaxLines>;

std::string fmt(const char* f, double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}

std::string speedText(double v) {
    if (std::abs(v) < 0.005)
        return "Frozen";
    return fmt("%+.2f\xc3\x97", v);
}

// A level (power) as the field's brightness: 0 at -30 dB re the loudest, 1 at it.
float heatValue(double power, double loudest) {
    if (power <= 1.0e-14 || loudest <= 1.0e-14)
        return 0.0f;
    const double db = 10.0 * std::log10(power / loudest);
    return static_cast<float>(std::clamp(1.0 + db / kFloorDb, 0.0, 1.0));
}

struct Axes {
    double lo = 12.0, hi = 107.0; // MIDI
    bool operator==(const Axes&) const = default;
};

Axes axesFor(const Now& n) {
    switch (n.mode) {
    case Mode::spiral: {
        const SpiralChord chord = spiralChordForStack(n.played.choice(ParamId::spiralStack));
        double top = 0.0;
        for (int v = 0; v < chord.count; ++v)
            top = std::max(top, chord.intervals[static_cast<std::size_t>(v)]);
        return {12.0, 23.0 + 7.0 * manifold::ratioSemitones(n.played) + 0.5 * top};
    }
    case Mode::mobius: {
        const double floor = manifold::mobiusFloorMidi(n.rootMidi);
        return {floor - 1.0, floor + manifold::kMobiusSpanSemi + 1.0};
    }
    case Mode::copedent:
        break;
    }
    float lo = 1.0e9f, hi = -1.0e9f;
    for (const auto& scene : n.matrix.offsets)
        for (float o : scene) {
            lo = std::min(lo, o);
            hi = std::max(hi, o);
        }
    const double root = std::round(n.rootMidi);
    return {root + static_cast<double>(lo) - 4.0, root + static_cast<double>(hi) + 4.0};
}

// Where the scenes sit along the morph: A..D over 0..1 (Copedent), A..D and round to A an octave up (Möbius).
int sceneSegments(Mode mode) { return mode == Mode::mobius ? kSceneCount : kSceneCount - 1; }

// The field: every line the engine plays along the manifold's cycle, as light as bright as it sounds (the bell, the
// crossover, the filter and, on the Spiral, the Risset gate over the cycle). Redrawn when what it depends on
// changes, never with the playhead.

class Field final : public visage::Frame, public Live {
  public:
    explicit Field(Context& ctx) : ctx_(ctx), ramp_(hba::kit::hit::heatRamp(kHue)), heat_(kCols, kRows) {
        setIgnoresMouseEvents(true, false);
        ctx_.live.push_back(this);
        rows_.resize(kRows);
        power_.resize(static_cast<std::size_t>(kCols * kRows));
    }
    ~Field() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    const Axes& axes() const { return shown_; }
    // The loudest line's power: what the field's brightest light stands for.
    double loudest() const { return loudest_; }

    void tick() override {
        if (!isDrawing())
            return;
        const Now n = manifoldNow(ctx_);
        const Axes target = axesFor(n);
        if (!(target == axesTarget_)) {
            if (!primed_)
                shown_ = target;
            axesTarget_ = target;
        }
        bool moving = false;
        const double ease = std::min(1.0, static_cast<double>(ctx_.dt) * 9.0);
        for (auto [now, want] : {std::pair{&shown_.lo, axesTarget_.lo}, std::pair{&shown_.hi, axesTarget_.hi}}) {
            if (std::abs(*now - want) > 0.01) {
                *now += (want - *now) * ease;
                moving = true;
            } else {
                *now = want;
            }
        }
        const std::uint64_t key = keyOf(n);
        if (moving || key != key_ || !primed_) {
            key_ = key;
            primed_ = true;
            compute(n);
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float w = width(), h = height();
        canvas.setColor(0xff060709u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, ctx_.px(6.0f));
        // The bell the partials pass under, as a band of light at the pitches it lets sound.
        if (now_.mode != Mode::copedent) {
            canvas.setColor(visage::Brush::vertical(glow_));
            canvas.roundedRectangle(0.0f, 0.0f, w, h, ctx_.px(6.0f));
        }
        canvas.setColor(visage::Brush::horizontal(ramp_));
        canvas.heatMap(heat_, 0.0f, 0.0f, w, h);
        drawGrid(canvas);
        if (now_.mode == Mode::copedent)
            drawRibbons(canvas);
        canvas.setColor(t.inkA(0.10f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, w, h, ctx_.px(6.0f), 1.0f);
    }

  private:
    std::uint64_t keyOf(const Now& n) const {
        Key k;
        k(n.rootMidi)(n.sampleRate)(static_cast<double>(ctx_.model.visuals().bpm));
        for (float v : n.played.values)
            k(v);
        for (const auto& scene : n.matrix.offsets)
            for (float o : scene)
                k(o);
        // Off the Spiral the gate is applied in time, as it plays: the field follows it while a note sounds.
        if (n.mode != Mode::spiral && ctx_.model.sounding())
            k(ctx_.model.visuals().gateLevel);
        return k.value();
    }

    void compute(const Now& n) {
        now_ = n;
        const double lo = shown_.lo, span = std::max(1.0, shown_.hi - shown_.lo);
        // What the crossover, the filter and Sub-Anchor do at each row's pitch.
        const auto pathCoefs = PathCoefs::make(n);
        for (int r = 0; r < kRows; ++r)
            rows_[static_cast<std::size_t>(r)] =
                pathCoefs.at(midiToHz(lo + (static_cast<double>(r) + 0.5) / kRows * span));
        std::fill(power_.begin(), power_.end(), 0.0f);
        const double gateNow = ctx_.model.sounding() ? static_cast<double>(ctx_.model.visuals().gateLevel) : 1.0;
        // FreqShift moves the body's every line up on the left and down on the right by the same Hz.
        const bool shifting = n.played.choice(ParamId::filterMode) == static_cast<int>(FilterMode::freqShift);
        const double shift = manifold::filterShiftHz(static_cast<double>(n.played[ParamId::filterHz]));
        std::array<double, kVoiceCount * kOctaveCount> prevRow{};
        prevRow.fill(-1.0e9);
        for (int c = 0; c < kCols; ++c) {
            const double pos = (static_cast<double>(c) + 0.5) / kCols;
            const int count = manifold::linesAt(n.played, n.matrix, positionAlong(n, pos), n.sampleRate, lines_);
            const double gate = n.mode == Mode::spiral ? manifold::rissetGate(n.played, pos) : gateNow;
            for (int i = 0; i < count; ++i) {
                const auto& line = lines_[static_cast<std::size_t>(i)];
                const auto at = [&](double midi) { return (midi - lo) / span * kRows - 0.5; };
                const double rowF = at(line.midi);
                const Path path = interpolate(rowF);
                const double sub = line.sub * path.sub * (0.75 + 0.25 * gate);
                const double body = line.level * path.body * gate;
                const auto key = static_cast<std::size_t>(lineKey(line));
                if (!shifting) {
                    join(c, prevRow[key], rowF, body * body + sub * sub);
                } else {
                    splat(c, rowF, sub * sub);
                    for (double sign : {1.0, -1.0}) {
                        const double hz = std::max(1.0, manifold::shiftedHz(line.hz, sign * shift));
                        const double b = line.level * path.body * gate * std::sqrt(0.5);
                        splat(c, at(hzToMidi(hz)), b * b);
                    }
                }
                prevRow[key] = rowF;
            }
        }
        loudest_ = 1.0e-14;
        for (float cell : power_)
            loudest_ = std::max(loudest_, static_cast<double>(cell));
        for (int c = 0; c < kCols; ++c)
            for (int r = 0; r < kRows; ++r) // the texture's first row is the top: the highest pitch
                heat_.set(c, kRows - 1 - r,
                          heatValue(static_cast<double>(power_[static_cast<std::size_t>(c * kRows + r)]), loudest_));
        if (n.mode == Mode::copedent)
            computeRibbons(n);
        else
            computeGlow(n);
    }

    void computeGlow(const Now& n) {
        const double lo = shown_.lo, span = std::max(1.0, shown_.hi - shown_.lo);
        const unsigned accent = ctx_.theme.accent;
        glow_ = visage::Gradient::fromSampleFunction(96, [&](float t) { // t: 0 at the top
            const double midi = lo + (1.0 - static_cast<double>(t)) * span;
            const double bell = manifold::bellGain(n.played, midiToHz(midi), n.rootMidi);
            return visage::Color(hba::ui::colour::withAlpha(accent, static_cast<float>(0.075 * bell)));
        });
    }

    Path interpolate(double rowF) const {
        const int r0 = std::clamp(static_cast<int>(std::floor(rowF)), 0, kRows - 1);
        const int r1 = std::min(r0 + 1, kRows - 1);
        const double f = std::clamp(rowF - std::floor(rowF), 0.0, 1.0);
        const auto& a = rows_[static_cast<std::size_t>(r0)];
        const auto& b = rows_[static_cast<std::size_t>(r1)];
        return {a.body + f * (b.body - a.body), a.sub + f * (b.sub - a.sub)};
    }

    // A steep stretch (a ribbon sliding between chords) is filled down to the last column's row so the line stays
    // whole; a jump of more than a quarter of the field is a wrap, and is not joined.
    void join(int c, double prev, double rowF, double power) {
        const double gap = std::abs(rowF - prev);
        if (gap > 1.0 && gap < kRows * 0.25) {
            const int steps = static_cast<int>(std::ceil(gap));
            for (int s = 1; s < steps; ++s)
                splat(c, prev + (rowF - prev) * static_cast<double>(s) / steps, power);
        }
        splat(c, rowF, power);
    }

    void splat(int c, double rowF, double power) {
        constexpr double kSigma = 0.62;
        const int centre = static_cast<int>(std::lround(rowF));
        for (int r = centre - 2; r <= centre + 2; ++r) {
            if (r < 0 || r >= kRows)
                continue;
            const double d = (static_cast<double>(r) - rowF) / kSigma;
            auto& cell = power_[static_cast<std::size_t>(c * kRows + r)];
            cell += static_cast<float>(power * std::exp(-0.5 * d * d));
        }
    }

    void computeRibbons(const Now& n) {
        constexpr int kPoints = 192;
        const double lo = shown_.lo, span = std::max(1.0, shown_.hi - shown_.lo);
        for (auto& r : ribbons_)
            r.setNumPoints(kPoints);
        for (int i = 0; i < kPoints; ++i) {
            const auto eval =
                manifold::chordPitches(n.played, n.matrix, n.rootMidi, static_cast<double>(i) / (kPoints - 1));
            for (std::size_t v = 0; v < ribbons_.size(); ++v)
                ribbons_[v][i] = static_cast<float>(1.0 - std::clamp((eval.pitches[v] - lo) / span, 0.0, 1.0));
        }
    }

    void drawRibbons(visage::Canvas& canvas) {
        const float w = width(), h = height();
        for (int v = kVoiceCount - 1; v >= 0; --v) {
            const unsigned col = voiceColour(v);
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.10f));
            canvas.graphLine(ribbons_[static_cast<std::size_t>(v)], 0.0f, 0.0f, w, h, ctx_.px(v == 0 ? 6.0f : 4.5f));
            canvas.setColor(hba::ui::colour::withAlpha(col, v == 0 ? 0.9f : 0.66f));
            canvas.graphLine(ribbons_[static_cast<std::size_t>(v)], 0.0f, 0.0f, w, h, ctx_.px(v == 0 ? 1.6f : 1.2f));
        }
        // The chords as set: each scene's five notes, where the ribbons aim before gravity pulls them.
        const double lo = shown_.lo, span = std::max(1.0, shown_.hi - shown_.lo);
        const double root = now_.rootMidi; // the root as played, as the ribbons have it (a bend moves both)
        const int segs = sceneSegments(now_.mode);
        for (int s = 0; s < kSceneCount; ++s) {
            const float x = static_cast<float>(s) / static_cast<float>(segs) * w;
            for (int v = 0; v < kVoiceCount; ++v) {
                const double midi =
                    root +
                    static_cast<double>(now_.matrix.offsets[static_cast<std::size_t>(s)][static_cast<std::size_t>(v)]);
                const float y = static_cast<float>(1.0 - (midi - lo) / span) * h;
                const float d = ctx_.px(7.0f);
                canvas.setColor(0xff060709u);
                canvas.circle(x - d * 0.5f, y - d * 0.5f, d);
                canvas.setColor(hba::ui::colour::withAlpha(voiceColour(v), 0.85f));
                canvas.ring(x - d * 0.5f, y - d * 0.5f, d, ctx_.px(1.3f));
            }
        }
    }

    void drawGrid(visage::Canvas& canvas) {
        const auto& t = ctx_.theme;
        const float w = width(), h = height();
        const double lo = shown_.lo, span = std::max(1.0, shown_.hi - shown_.lo);
        const auto yOf = [&](double midi) { return static_cast<float>(1.0 - (midi - lo) / span) * h; };
        const float line = std::max(1.0f, ctx_.px(0.8f));
        // Pitch up the left: frequency on the Spiral (a log-frequency axis), notes on the chords.
        if (now_.mode == Mode::spiral) {
            for (const auto& g :
                 hba::kit::frequencyLines(static_cast<float>(midiToHz(lo)), static_cast<float>(midiToHz(shown_.hi)))) {
                const float y = yOf(hzToMidi(static_cast<double>(g.at)));
                hline(canvas, 0.0f, y, w, line, t.inkA(g.major ? 0.07f : 0.03f));
                if ((g.major || g.at == 50.0f || g.at == 500.0f) && y > ctx_.px(46.0f))
                    text(canvas, ctx_, g.label + (g.at < 1000.0f ? " Hz" : "Hz"), ctx_.px(8.0f), y - ctx_.px(13.0f),
                         ctx_.px(60.0f), ctx_.px(12.0f), 8.8f, 0.36f);
            }
        } else {
            for (int midi = static_cast<int>(std::ceil(lo)); midi <= static_cast<int>(shown_.hi); ++midi) {
                if (midi % 12 != 0)
                    continue;
                const float y = yOf(midi);
                hline(canvas, 0.0f, y, w, line, t.inkA(0.06f));
                if (y > ctx_.px(46.0f) && y < h - ctx_.px(kChipTop))
                    text(canvas, ctx_, hba::core::midiNoteName(midi, false), ctx_.px(8.0f), y - ctx_.px(13.0f),
                         ctx_.px(40.0f), ctx_.px(12.0f), 8.8f, 0.36f);
            }
        }
        // The cycle across: the loop's bars (at its own speed) on the Spiral, the scenes on the chords.
        if (now_.mode == Mode::spiral) {
            const double beats = manifold::loopBeats(now_.played);
            const int ticks = beats < 4.0 ? 2 : static_cast<int>(std::lround(beats / 4.0));
            for (int b = 1; b < ticks && ticks <= 16; ++b)
                vline(canvas, static_cast<float>(b) / static_cast<float>(ticks) * w, 0.0f, h, line, t.inkA(0.035f));
        } else {
            const int segs = sceneSegments(now_.mode);
            for (int s = 0; s <= segs; ++s) {
                const float x = static_cast<float>(s) / static_cast<float>(segs) * w;
                vline(canvas, x, 0.0f, h, line, t.inkA(0.06f));
                std::string label(1, static_cast<char>('A' + (s % kSceneCount)));
                if (s == kSceneCount)
                    label += "\xe2\x80\xb2"; // A′: the first chord again, an octave up
                const float lx = std::clamp(x - ctx_.px(10.0f), ctx_.px(4.0f), w - ctx_.px(24.0f));
                text(canvas, ctx_, label, lx, h - ctx_.px(15.0f), ctx_.px(20.0f), ctx_.px(12.0f), 9.5f, 0.5f,
                     Weight::semibold, visage::Font::kCenter);
            }
        }
        // The Sub X-Over: below it the sound is mono.
        const double split = static_cast<double>(now_.played[ParamId::subCutoff]);
        const float y = yOf(hzToMidi(split));
        if (y > 0.0f && y < h) {
            canvas.setColor(t.accentA(0.16f));
            canvas.rectangle(0.0f, y, w, std::max(1.0f, ctx_.px(1.0f)));
            const float under = std::min(y + ctx_.px(2.0f), h - ctx_.px(kChipTop + 14.0f));
            text(canvas, ctx_, "MONO BELOW " + fmt("%.0f Hz", split), w - ctx_.px(150.0f), under, ctx_.px(142.0f),
                 ctx_.px(12.0f), 8.4f, 0.34f, Weight::medium, visage::Font::kRight);
        }
    }

    Context& ctx_;
    visage::Gradient ramp_, glow_;
    visage::HeatMapData heat_;
    std::vector<Path> rows_;
    std::vector<float> power_;
    Lines lines_{};
    std::array<visage::GraphData, kVoiceCount> ribbons_{};
    Now now_{};
    Axes axesTarget_{}, shown_{};
    double loudest_ = 1.0;
    std::uint64_t key_ = 0;
    bool primed_ = false;
};

// The playhead, the lines where it is, and the pad: the part that moves every frame while a note sounds.

// For a screen reader it is the pad: Pad X as its value (the host's own parameter), both axes in its text; with the
// keyboard the arrows move it.
class Overlay final : public visage::Frame, public Live, public hba::ui::ParameterControl {
  public:
    Overlay(Context& ctx, Field& field)
        : ctx_(ctx), field_(field),
          touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay)}, [](bool, int) {}) {
        ctx_.live.push_back(this);
        setAcceptsKeystrokes(true);
        setName("XY pad");
        playSpot_ = std::make_unique<hba::kit::Hotspot>(
            ctx_, [this] { return std::string("Touch Play, ") + (touch_.enabled() ? "on" : "off"); },
            [this] { touch_.togglePlay(); });
        addChild(playSpot_.get());
    }

    std::string_view parameterKey() const override { return ctx_.model.param(ParamId::padX).key; }
    std::string valueText() const override {
        return std::string(kWorldNames[static_cast<std::size_t>(choiceOf(ctx_, ParamId::padProgram))]) + " world, X " +
               ctx_.model.format(ParamId::padX, ctx_.model.get(ParamId::padX)) + ", Y " +
               ctx_.model.format(ParamId::padY, ctx_.model.get(ParamId::padY));
    }
    float shownNormalised() const override { return shareOf(ctx_.model, ParamId::padX, ctx_.model.get(ParamId::padX)); }
    void setFromNormalised(float v) override {
        if (dragging_)
            return;
        ctx_.model.beginNudge(ParamId::padX);
        ctx_.model.set(ParamId::padX, fromShare(ctx_.model, ParamId::padX, std::clamp(v, 0.0f, 1.0f)));
        ctx_.model.end(ParamId::padX);
    }
    ~Overlay() override {
        endPadDrag();
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        if (playSpot_) {
            const auto r = playRect();
            playSpot_->setBounds(r.x, r.y, r.w, r.h);
        }
    }

    void tick() override {
        touch_.sync();
        if (playSpot_)
            playSpot_->sync();
        if (!isDrawing())
            return;
        bool dirty = false;
        const float tx = shareOf(ctx_.model, ParamId::padX, ctx_.model.get(ParamId::padX));
        const float ty = shareOf(ctx_.model, ParamId::padY, ctx_.model.get(ParamId::padY));
        if (std::abs(tx - dotX_) > 1.0e-4f || std::abs(ty - dotY_) > 1.0e-4f) {
            const float k = std::min(1.0f, ctx_.dt * 22.0f);
            dotX_ += (tx - dotX_) * k;
            dotY_ += (ty - dotY_) * k;
            dirty = true;
        } else {
            dotX_ = tx;
            dotY_ = ty;
        }
        if (ripple_ < 1.0f) {
            ripple_ = std::min(1.0f, ripple_ + ctx_.dt / 0.36f);
            dirty = true;
        }
        const bool sounding = ctx_.model.sounding();
        // At rest the overlay draws the next note as the routes start it: every value set, through the routes.
        Key key;
        key(choiceOf(ctx_, ParamId::padProgram))(flagOf(ctx_, ParamId::padHold) ? 1.0 : 0.0)(dragging_ ? 1.0 : 0.0)(
            hoverPlay_ ? 1.0 : 0.0)(field_.axes().lo)(field_.axes().hi)(ctx_.model.rootMidi())(ctx_.model.wiredKey())(
            static_cast<double>(ctx_.model.visuals().bpm));
        for (std::size_t i = 0; i < kParamCount; ++i)
            key(ctx_.model.get(static_cast<ParamId>(i)));
        const auto m = ctx_.model.sceneMatrix();
        key(m.isCustom ? 1.0 : 0.0);
        for (const auto& s : m.offsets)
            for (float o : s)
                key(o);
        if (sounding || wasSounding_ || dirty || key.value() != key_)
            redraw();
        wasSounding_ = sounding;
        key_ = key.value();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float w = width(), h = height();
        const Now n = manifoldNow(ctx_);
        const bool sounding = ctx_.model.sounding();
        const auto& axes = field_.axes();
        const double span = std::max(1.0, axes.hi - axes.lo);
        canvas.saveState();
        canvas.trimClampBounds(0.0f, 0.0f, w, h);

        const double pos = positionNow(ctx_);
        drawWorld(canvas, n, axes, sounding);

        // The playhead, and every line where it is: a dot as large as the line is loud.
        if (sounding) {
            const float px = static_cast<float>(pos) * w;
            const float beam = ctx_.px(28.0f);
            canvas.setColor(
                visage::Brush::horizontal(visage::Gradient(t.accentA(0.0f), t.accentA(0.07f), t.accentA(0.0f))));
            canvas.rectangle(px - beam, 0.0f, 2.0f * beam, h);
            canvas.setColor(t.inkA(0.3f));
            canvas.rectangle(px - 0.5f, 0.0f, 1.0f, h);
            const auto& v = ctx_.model.visuals();
            manifold::Position at = positionAlong(n, pos);
            at.spiralPos = static_cast<double>(v.spiralPos);
            at.mobiusCycle = v.mobiusCycle;
            if (v.memberPerformance) {
                // The held keys may have entered at different points in the same turn.
                for (std::size_t i = 0; i < v.memberChannels.size(); ++i) {
                    if (v.memberChannels[i] == 0)
                        continue;
                    const unsigned col = voiceColour(static_cast<int>(i));
                    const float radius = ctx_.px(3.5f + 4.5f * v.memberPressure[i]);
                    const float y = std::clamp(static_cast<float>(1.0 - (v.memberHeard[i] - axes.lo) / span) * h,
                                               radius, std::max(radius, h - radius));
                    const float dy = ctx_.px(21.0f) * v.memberSlide[i];
                    canvas.setColor(hba::ui::colour::withAlpha(col, 0.32f));
                    canvas.circle(px - 2 * radius, y - 2 * radius, 4 * radius);
                    canvas.setColor(col);
                    canvas.rectangle(px - ctx_.px(1.0f), std::min(y, y - dy), ctx_.px(2.0f), std::abs(dy));
                    canvas.circle(px - radius, y - radius, 2 * radius);
                }
            }
            const int count = v.memberPerformance ? 0 : manifold::linesAt(n.played, n.matrix, at, n.sampleRate, lines_);
            for (int i = 0; i < count; ++i) {
                const auto& line = lines_[static_cast<std::size_t>(i)];
                const double level = lineLevel(n, line, static_cast<double>(v.gateLevel));
                const float lit = heatValue(level * level, field_.loudest());
                if (lit <= 0.02f)
                    continue;
                const float y = static_cast<float>(1.0 - (line.midi - axes.lo) / span) * h;
                const unsigned col = n.mode == Mode::spiral && line.voice == 0 ? t.accent : voiceColour(line.voice);
                const float r = ctx_.px(1.6f + 4.2f * lit);
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.22f * lit));
                canvas.circle(px - r * 2.0f, y - r * 2.0f, r * 4.0f);
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.35f + 0.65f * lit));
                canvas.circle(px - r, y - r, 2.0f * r);
                if (lit > 0.8f) {
                    canvas.setColor(t.inkA(0.9f));
                    canvas.circle(px - r * 0.4f, y - r * 0.4f, r * 0.8f);
                }
            }
        }
        if (n.mode != Mode::spiral || ctx_.model.visuals().memberPerformance)
            drawChord(canvas, n, pos);

        // The pad: crosshair, ripple, the dot.
        const float mx = dotX_ * w, my = (1.0f - dotY_) * h;
        const bool engaged = flagOf(ctx_, ParamId::padHold) || dragging_;
        canvas.setColor(t.inkA(engaged ? 0.30f : 0.12f));
        canvas.rectangle(0.0f, my - 0.5f, w, 1.0f);
        canvas.rectangle(mx - 0.5f, 0.0f, 1.0f, h);
        if (ripple_ < 0.995f) {
            const float rad = ctx_.px(10.0f + smoothstep(ripple_) * 44.0f);
            canvas.setColor(t.accentA((1.0f - ripple_) * 0.75f));
            canvas.ring(mx - rad, my - rad, 2.0f * rad, ctx_.px(1.6f));
        }
        const float dotR = ctx_.px(7.5f);
        canvas.setColor(t.accentA(engaged ? 0.36f : 0.18f));
        canvas.circle(mx - dotR * 2.1f, my - dotR * 2.1f, dotR * 4.2f);
        canvas.setColor(0xff09090bu);
        canvas.circle(mx - dotR, my - dotR, 2.0f * dotR);
        canvas.setColor(engaged ? t.ink : t.accent);
        canvas.ring(mx - dotR, my - dotR, 2.0f * dotR, ctx_.px(2.0f));
        canvas.setColor(t.ink);
        canvas.circle(mx - ctx_.px(2.2f), my - ctx_.px(2.2f), ctx_.px(4.4f));

        // What the world's axes do, live; and what the picture is.
        const auto r =
            padReadout(choiceOf(ctx_, ParamId::padProgram), static_cast<int>(n.mode), dotX_, dotY_, padAmountNow(ctx_));
        pill(canvas, ctx_.px(10.0f), ctx_.px(10.0f), "Y  " + r.yLabel, r.yValue);
        pill(canvas, w - ctx_.px(196.0f), h - ctx_.px(kChipTop), "X  " + r.xLabel, r.xValue);
        drawPlayChip(canvas);
        text(canvas, ctx_, subtitle(n), w - ctx_.px(330.0f), ctx_.px(12.0f), ctx_.px(318.0f), ctx_.px(14.0f), 9.4f,
             0.5f, Weight::regular, visage::Font::kRight);
        canvas.restoreState();
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const bool over = playRect().contains(e.position.x, e.position.y);
        if (over != hoverPlay_) {
            hoverPlay_ = over;
            setCursorStyle(over ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            if (over) {
                ctx_.hoverTip(*this, static_cast<int>(ParamId::touchPlay),
                              "Plays the pad note whenever you press or drag the world (right-click for menu).");
            } else {
                ctx_.leaveTip(*this);
            }
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hoverPlay_) {
            hoverPlay_ = false;
            setCursorStyle(visage::MouseCursor::Arrow);
            ctx_.leaveTip(*this);
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (playRect().contains(e.position.x, e.position.y)) {
            touch_.chipDown(hba::kit::TouchAudition::Chip::play, e, ctx_, *this);
            return;
        }
        if (dragging_)
            return;
        if (e.shouldTriggerPopup())
            return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(ParamId::padX), static_cast<int>(ParamId::padY),
                                          e.position);
        if (e.repeatClickCount() >= 2) { // back to the middle, one step
            ctx_.model.beginPair(ParamId::padX, ParamId::padY);
            ctx_.model.set(ParamId::padX, fromShare(ctx_.model, ParamId::padX, 0.5f));
            ctx_.model.set(ParamId::padY, fromShare(ctx_.model, ParamId::padY, 0.5f));
            ctx_.model.endPair(ParamId::padX, ParamId::padY);
            ripple_ = 0.0f;
            redraw();
            return;
        }
        dragging_ = true;
        button_ = e.button_id;
        fine_ = e.isShiftDown();
        originX_ = e.position.x;
        originY_ = e.position.y;
        startX_ = shareOf(ctx_.model, ParamId::padX, ctx_.model.get(ParamId::padX));
        startY_ = shareOf(ctx_.model, ParamId::padY, ctx_.model.get(ParamId::padY));
        ctx_.model.beginPair(ParamId::padX, ParamId::padY);
        follow(e.position.x, e.position.y, e.isShiftDown());
        padTouching_ = true;
        ctx_.model.begin(ParamId::padTouch);
        ctx_.model.set(ParamId::padTouch, 1.0f);
        ctx_.model.end(ParamId::padTouch);
        ripple_ = 0.0f;
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_)
            follow(e.position.x, e.position.y, e.isShiftDown());
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (button_ != visage::kMouseButtonNone && e.button_id != button_ && !e.isCancelled())
            return;
        endPadDrag();
    }

    // Arrows move the pad while it has the keyboard (Shift finer, Cmd coarser); every other key goes to the host.
    bool keyPress(const visage::KeyEvent& key) override {
        const auto code = key.keyCode();
        const bool arrow = code == visage::KeyCode::Left || code == visage::KeyCode::Right ||
                           code == visage::KeyCode::Up || code == visage::KeyCode::Down;
        if (dragging_) // the pointer has the pad: arrows wait (a nudge now would cut into the drag's gesture)
            return arrow;
        const float step = key.isShiftDown() ? 0.005f : (key.isMainModifier() ? 0.1f : 0.025f);
        const auto nudge = [&](ParamId id, float delta) {
            const float now = shareOf(ctx_.model, id, ctx_.model.get(id));
            ctx_.model.beginNudge(id);
            ctx_.model.set(id, fromShare(ctx_.model, id, now + delta));
            ctx_.model.end(id);
            redraw();
            return true;
        };
        switch (key.keyCode()) {
        case visage::KeyCode::Left:
            return nudge(ParamId::padX, -step);
        case visage::KeyCode::Right:
            return nudge(ParamId::padX, step);
        case visage::KeyCode::Down:
            return nudge(ParamId::padY, -step);
        case visage::KeyCode::Up:
            return nudge(ParamId::padY, step);
        default:
            return false;
        }
    }

  private:
    void follow(float x, float y, bool shift) {
        const float w = std::max(1.0f, width()), h = std::max(1.0f, height());
        if (shift && !fine_) {
            originX_ = x;
            originY_ = y;
            startX_ = shareOf(ctx_.model, ParamId::padX, ctx_.model.get(ParamId::padX));
            startY_ = shareOf(ctx_.model, ParamId::padY, ctx_.model.get(ParamId::padY));
        }
        fine_ = shift;
        float nx = x / w, ny = 1.0f - y / h;
        if (fine_) {
            nx = startX_ + (x - originX_) / w * 0.16f;
            ny = startY_ + (originY_ - y) / h * 0.16f;
        }
        ctx_.model.set(ParamId::padX, fromShare(ctx_.model, ParamId::padX, std::clamp(nx, 0.0f, 1.0f)));
        ctx_.model.set(ParamId::padY, fromShare(ctx_.model, ParamId::padY, std::clamp(ny, 0.0f, 1.0f)));
        redraw();
    }

    void endPadDrag() {
        button_ = visage::kMouseButtonNone;
        if (padTouching_) {
            padTouching_ = false;
            ctx_.model.begin(ParamId::padTouch);
            ctx_.model.set(ParamId::padTouch, 0.0f);
            ctx_.model.end(ParamId::padTouch);
        }
        if (dragging_) {
            dragging_ = false;
            ctx_.model.endPair(ParamId::padX, ParamId::padY);
            redraw();
        }
    }

    // What each world adds that the field does not show by itself.
    void drawWorld(visage::Canvas& canvas, const Now& n, const Axes& axes, bool sounding) {
        const auto& t = ctx_.theme;
        const float w = width(), h = height();
        const double span = std::max(1.0, axes.hi - axes.lo);
        const auto yOf = [&](double midi) { return static_cast<float>(1.0 - (midi - axes.lo) / span) * h; };
        const auto world = static_cast<PadProgram>(choiceOf(ctx_, ParamId::padProgram));
        // Abyss: the sub-anchor's floor, as bright as Sub-Anchor plays it (its weight around 52 Hz, 0.44 octave).
        if (world == PadProgram::abyss) {
            const double anchor = n.played[ParamId::subAnchor];
            const float top = yOf(hzToMidi(52.0 * std::exp2(0.88))), bottom = yOf(hzToMidi(52.0 / std::exp2(0.88)));
            if (bottom > 0.0f && top < h) {
                const auto a = static_cast<float>(0.16 * anchor);
                canvas.setColor(
                    visage::Brush::vertical(visage::Gradient(t.accentA(0.0f), t.accentA(a), t.accentA(0.0f))));
                canvas.rectangle(0.0f, top, w, bottom - top);
                text(canvas, ctx_, "SUB FLOOR  " + fmt("%.0f%%", 100.0 * anchor), ctx_.px(70.0f),
                     std::clamp(yOf(hzToMidi(52.0)) - ctx_.px(6.0f), ctx_.px(30.0f), h - ctx_.px(20.0f)),
                     ctx_.px(120.0f), ctx_.px(12.0f), 8.6f, 0.5f, Weight::medium);
            }
        }
        // Risset (or any gate): its gain over the loop along the bottom, with the loop's playhead (on the Spiral the
        // field's own cycle).
        const double gate = n.played[ParamId::rissetGate];
        if (world == PadProgram::risset || gate > 0.005) {
            constexpr int kPoints = 160;
            gate_.setNumPoints(kPoints);
            for (int i = 0; i < kPoints; ++i)
                gate_[i] =
                    static_cast<float>(1.0 - manifold::rissetGateGain(gate, static_cast<double>(i) / (kPoints - 1)));
            const float gy = h - ctx_.px(48.0f), gh = ctx_.px(40.0f);
            canvas.setColor(t.accentA(0.12f));
            canvas.graphLine(gate_, 0.0f, gy, w, gh, ctx_.px(3.0f));
            canvas.setColor(t.accentA(0.6f));
            canvas.graphLine(gate_, 0.0f, gy, w, gh, ctx_.px(1.0f));
            text(canvas, ctx_, "RISSET GATE " + fmt("%.0f%%", 100.0 * gate), ctx_.px(70.0f), gy - ctx_.px(14.0f),
                 ctx_.px(140.0f), ctx_.px(12.0f), 8.6f, 0.45f, Weight::medium);
            if (sounding && n.mode != Mode::spiral) {
                const float gx = ctx_.model.visuals().barPhase * w;
                canvas.setColor(t.inkA(0.4f));
                canvas.rectangle(gx - 0.5f, gy, 1.0f, gh);
            }
        }
        // Void (or any halo) on the Spiral, whose field runs in time: each partial's halo rings on behind the
        // playhead, to -60 dB in the halo's time.
        const double space = n.played[ParamId::space];
        if (n.mode == Mode::spiral && sounding && (world == PadProgram::voidSpace || space > 0.02)) {
            const Halo halo = haloOf(space, shimmerNow(ctx_), n.sampleRate);
            const double t60 = halo.t60();
            const double loop = manifold::loopSeconds(n.played, static_cast<double>(ctx_.model.visuals().bpm));
            const float trail = static_cast<float>(std::min(1.0, t60 / std::max(0.05, loop))) * w;
            const float px = static_cast<float>(positionNow(ctx_)) * w;
            const auto& v = ctx_.model.visuals();
            manifold::Position at = positionAlong(n, positionNow(ctx_));
            at.spiralPos = static_cast<double>(v.spiralPos);
            const int count = manifold::linesAt(n.played, n.matrix, at, n.sampleRate, lines_);
            const auto mix = static_cast<float>(std::min(1.0, halo.mix * 1.875)); // 0.9 at full Space, more shimmering
            for (int i = 0; i < count; ++i) {
                const auto& line = lines_[static_cast<std::size_t>(i)];
                const float lit = heatValue(lineLevel(n, line, 1.0) * lineLevel(n, line, 1.0), field_.loudest());
                if (lit < 0.2f)
                    continue;
                const float y = yOf(line.midi);
                canvas.setColor(
                    visage::Brush::horizontal(visage::Gradient(t.accentA(0.0f), t.accentA(0.6f * mix * lit))));
                canvas.rectangle(px - trail, y - ctx_.px(1.5f), trail, ctx_.px(3.0f));
            }
        }
    }

    void pill(visage::Canvas& canvas, float x, float y, const std::string& label, const std::string& value) {
        const auto& t = ctx_.theme;
        const float w = ctx_.px(186.0f), h = ctx_.px(20.0f);
        canvas.setColor(0xc009090bu);
        canvas.roundedRectangle(x, y, w, h, ctx_.px(4.0f));
        canvas.setColor(t.accentA(0.30f));
        canvas.roundedRectangleBorder(x, y, w, h, ctx_.px(4.0f), 1.0f);
        text(canvas, ctx_, label, x + ctx_.px(8.0f), y + ctx_.px(3.0f), w - ctx_.px(70.0f), h - ctx_.px(4.0f), 9.6f,
             0.82f, Weight::medium);
        text(canvas, ctx_, value, x + w - ctx_.px(70.0f), y + ctx_.px(3.0f), ctx_.px(62.0f), h - ctx_.px(4.0f), 9.6f,
             0.96f, Weight::semibold, visage::Font::kRight);
    }

    // The chord the voices are at, by name.
    void drawChord(visage::Canvas& canvas, const Now& n, double pos) {
        const auto eval = manifold::chordPitches(n.played, n.matrix, n.rootMidi,
                                                 n.mode == Mode::mobius ? pos - std::floor(pos) : pos);
        std::string chord;
        const auto& v = ctx_.model.visuals();
        for (std::size_t i = 0; i < eval.pitches.size(); ++i) {
            if (v.memberPerformance && v.memberChannels[i] == 0)
                continue;
            const double midi = v.memberPerformance ? v.memberHeard[i] : eval.pitches[i];
            if (!chord.empty())
                chord += "  ";
            chord += hba::core::midiNoteName(static_cast<int>(std::lround(midi)), false);
        }
        text(canvas, ctx_, chord, ctx_.px(204.0f), ctx_.px(13.0f), ctx_.px(300.0f), ctx_.px(14.0f), 10.0f, 0.74f,
             Weight::medium);
    }

    std::string subtitle(const Now& n) const {
        const auto name = [&](ParamId id) { return hba::kit::choiceName(ctx_, static_cast<int>(id)); };
        switch (n.mode) {
        case Mode::spiral:
            return "SPIRAL  \xc2\xb7  " + name(ParamId::spiralRatio) + "  \xc2\xb7  " + name(ParamId::loopBars) +
                   " A CYCLE";
        case Mode::copedent:
            return "COPEDENT  \xc2\xb7  " + (n.matrix.isCustom ? std::string("CUSTOM") : name(ParamId::voicingPack));
        case Mode::mobius:
            return "M\xc3\x96"
                   "BIUS  \xc2\xb7  FOUR OCTAVES, WRAPPED";
        }
        return {};
    }

    struct ChipRect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
    };

    ChipRect playRect() const { return {ctx_.px(10.0f), height() - ctx_.px(kChipTop), ctx_.px(56.0f), ctx_.px(20.0f)}; }

    void drawPlayChip(visage::Canvas& canvas) {
        const auto& t = ctx_.theme;
        const auto r = playRect();
        const bool on = touch_.enabled();
        canvas.setColor(on ? t.accentA(0.24f) : (hoverPlay_ ? 0xd0141519u : 0xc009090bu));
        canvas.roundedRectangle(r.x, r.y, r.w, r.h, ctx_.px(4.0f));
        canvas.setColor(on ? t.accentA(0.78f) : t.inkA(hoverPlay_ ? 0.28f : 0.16f));
        canvas.roundedRectangleBorder(r.x, r.y, r.w, r.h, ctx_.px(4.0f), 1.0f);
        text(canvas, ctx_, "PLAY", r.x, r.y + ctx_.px(3.5f), r.w, r.h - ctx_.px(6.0f), 9.2f,
             on ? 1.0f : (hoverPlay_ ? 0.84f : 0.58f), Weight::semibold, visage::Font::kCenter);
    }

    Context& ctx_;
    Field& field_;
    hba::kit::TouchAudition touch_;
    std::unique_ptr<hba::kit::Hotspot> playSpot_;
    Lines lines_{};
    visage::GraphData gate_;
    float dotX_ = 0.5f, dotY_ = 0.5f, ripple_ = 1.0f;
    std::uint64_t key_ = 0;
    float originX_ = 0.0f, originY_ = 0.0f, startX_ = 0.5f, startY_ = 0.5f;
    bool dragging_ = false, padTouching_ = false, fine_ = false, wasSounding_ = false, hoverPlay_ = false;
    visage::MouseButton button_ = visage::kMouseButtonNone;
};

class World final : public Panel {
  public:
    explicit World(Context& ctx) : Panel(ctx), field_(add<Field>(ctx)), overlay_(add<Overlay>(ctx, field_)) {
        setName("World");
    }
    void resized() override {
        field_.setBounds(0.0f, 0.0f, width(), height());
        overlay_.setBounds(0.0f, 0.0f, width(), height());
    }

  private:
    Field& field_;
    Overlay& overlay_;
};

} // namespace

PadReadout padReadout(int program, int mode, float x, float y, double amount) {
    const double a = std::clamp(amount, 0.0, 1.0);
    const bool in = a > pad::kEngaged; // (+ 0.0 below: a world at rest reads +0, not -0)
    // What the world sets outright: its value while the pad plays, nothing while it rests.
    const auto pct = [in](double v) { return in ? fmt("%.0f%%", 100.0 * v) : std::string("\xe2\x80\x94"); };
    const auto speed = [a](double v) { return speedText(1.0 + a * (v - 1.0)); };
    // The Spiral and Möbius worlds' X sets the speed of the Spiral's cycle or the Möbius' turn: the Copedent has none.
    const bool cycles = static_cast<Mode>(mode) != Mode::copedent;
    switch (static_cast<PadProgram>(std::clamp(program, 0, kPadProgramCount - 1))) {
    case PadProgram::spiral:
        return {"Velocity", cycles ? speed(pad::velocityCurve(x, pad::kSpiralMinVel, pad::kSpiralMaxVel)) : "No cycle",
                "Bell & air", fmt("%+.1f oct", a * (y - 0.5) * 3.2 + 0.0)};
    case PadProgram::mobius:
        return {"Torus flow",
                cycles ? speed(pad::velocityCurve(x, pad::kMobiusMinVel, pad::kMobiusMaxVel)) : "No cycle",
                "Gravity & halo", pct(y)};
    case PadProgram::copedent:
        return {"Chord morph", pct(x), "Stagger & air", pct(y)};
    case PadProgram::abyss:
        return {"Sub dive", fmt("%+.1f oct", -2.2 * a * x + 0.0), "Drive & bite",
                fmt("%+.0f%%", 100.0 * a * (0.72 * y - 0.10) + 0.0)};
    case PadProgram::risset:
        return {"Pulse gate", pct(0.96 * x), "Filter focus", fmt("%+.1f oct", a * (y - 0.45) * 3.2 + 0.0)};
    case PadProgram::voidSpace:
        return {"Halo", pct(0.18 + 0.82 * x), "Detune & width", fmt("%+.0f ct", 22.0 * a * y + 0.0)};
    }
    return {};
}

void pickWorld(Context& ctx, int world) {
    const int w = std::clamp(world, 0, kPadProgramCount - 1);
    auto& m = ctx.model;
    if (w == choiceOf(ctx, ParamId::padProgram))
        return;
    m.begin(ParamId::padProgram);
    m.set(ParamId::padProgram, static_cast<float>(w));
    const auto program = static_cast<PadProgram>(w);
    if (program == PadProgram::spiral || program == PadProgram::mobius || program == PadProgram::copedent) {
        const Mode target = program == PadProgram::spiral   ? Mode::spiral
                            : program == PadProgram::mobius ? Mode::mobius
                                                            : Mode::copedent;
        if (static_cast<Mode>(choiceOf(ctx, ParamId::mode)) != target) {
            m.beginJoined(ParamId::mode);
            m.set(ParamId::mode, static_cast<float>(target));
            m.end(ParamId::mode);
            constexpr int kFirstMobiusPack = 6; // "Möbius Dim7", "Möbius Whole-Tone"
            if (target == Mode::mobius && !m.sceneMatrix().isCustom &&
                choiceOf(ctx, ParamId::voicingPack) < kFirstMobiusPack) {
                m.beginJoined(ParamId::voicingPack);
                m.set(ParamId::voicingPack, static_cast<float>(kFirstMobiusPack));
                m.end(ParamId::voicingPack);
            }
        }
    }
    m.end(ParamId::padProgram);
}

std::unique_ptr<Panel> makeWorld(Context& context) { return std::make_unique<World>(context); }

} // namespace tg::ui
