// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The stage (411 px). Along the top, the effect's frame: what comes in (its meter), how much is coloured (Mix), the
// latency the host compensates and the sidechain; the modulation sources at the right. Then the prism: the output's
// spectrum over the last four seconds, measured, with the chord's partials drawn through it as veins of light, each
// chord note in its own colour, the mono floor under Sub Lock and the tame's focus at the edge; at its right edge,
// now: what comes in against what goes out. Drag the veins to move the chord, the floor to move Sub Lock, the focus
// to move the tame. Beside it the chord it pulls toward, its notes on a keyboard you edit, and the four chords the
// progression steps through. The eight stations along the bottom, each with its picture drawn small and live.
#include "panels.h"
#include "pictures.h"

#include <hba/core/value_text.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/transient_split.h>
#include <hba/kit/controls.h>
#include <hba/kit/graph.h>
#include <hba/kit/hit.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace pv::ui {

using hba::kit::Hotspot;

// A frequency's nearest note, named as the keyboard and the chord names spell it (Eb, not D#), octave as C4 = 60.
std::string noteOf(double hz) {
    if (!(hz > 0.0))
        return {};
    const int note = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(hz / 440.0)));
    return std::string(pitchClassName(((note % 12) + 12) % 12)) + std::to_string(note / 12 - 1);
}

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::Trace;
using Look = Trace::Look;

constexpr float kMarginX = 60.0f, kStageW = 1160.0f;
constexpr float kHeroY = 52.0f, kHeroH = 244.0f;
constexpr float kPrismX = kMarginX, kPrismW = 812.0f;
constexpr float kSideX = kPrismX + kPrismW + 16.0f, kSideW = kStageW - kPrismW - 16.0f;
constexpr float kMiniY = 310.0f, kMiniH = 40.0f, kStationLine = 360.0f;
// The prism's history: one column per frame the engine measured, four seconds at 60 frames a second.
constexpr int kColumns = 240;
// Its right edge: now, the input against the output.
constexpr float kNowW = 70.0f;
// The heat: dBFS from the floor to the top of the ramp.
constexpr float kHeatFloorDb = -84.0f, kHeatTopDb = -6.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Colour", Focus::colour},
    {"Chords", Focus::chords},
    {"Space", Focus::space},
    {"Vowel", Focus::vowel},
    {"Shield", Focus::shield},
    {"Sub", Focus::sub},
    {"Tame", Focus::tame},
    {"Output", Focus::output},
}};

std::string valueText(Context& ctx, ParamId id) { return ctx.model.format(id, ctx.model.get(id)); }
std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string stationValue(Context& ctx, Focus f) {
    switch (f) {
    case Focus::colour:
        return choiceText(ctx, ParamId::engine) + "  " + valueText(ctx, ParamId::decay);
    case Focus::chords: {
        const int prog = choiceOf(ctx, ParamId::progression);
        return prog == 0 ? std::string("Hold ") + std::to_string(choiceOf(ctx, ParamId::chord) + 1)
                         : choiceText(ctx, ParamId::progression);
    }
    case Focus::space:
        return "W " + valueText(ctx, ParamId::width) + "  Spin " + valueText(ctx, ParamId::spin);
    case Focus::vowel:
        return ctx.model.get(ParamId::talk) <= 0.0f
                   ? std::string("Off")
                   : valueText(ctx, ParamId::vowel) + "  " + valueText(ctx, ParamId::talk);
    case Focus::shield:
        return valueText(ctx, ParamId::shield);
    case Focus::sub:
        return valueText(ctx, ParamId::subLockHz) + (flagOf(ctx, ParamId::subMono) ? "  Mono" : "");
    case Focus::tame:
        return valueText(ctx, ParamId::tame) + "  " + valueText(ctx, ParamId::tameFocusHz);
    case Focus::output:
        return valueText(ctx, ParamId::outputDb) + (flagOf(ctx, ParamId::limitOn) ? "  Ceiling" : "");
    default:
        return {};
    }
}

float heatOf(float db) { return std::clamp((db - kHeatFloorDb) / (kHeatTopDb - kHeatFloorDb), 0.0f, 1.0f); }

// The prism's memory: the output's spectrum and the chord's voices, one column per measured frame.
struct History {
    std::vector<float> heat = std::vector<float>(static_cast<std::size_t>(kColumns * kSpectrumBins), 0.0f);
    std::array<std::array<float, kMaxVoices>, kColumns> voices{};
    std::array<int, kColumns> counts{};
    int head = 0; // the next column to write (the oldest)
    std::uint32_t frame = 0;
    int quietColumns = kColumns;
    float version = 0.0f;

    // Takes the newest frame, if a new one arrived; false when nothing changed (or everything shown is silence).
    bool update(const TelemetrySnapshot& v) {
        if (v.spectrumFrame == frame)
            return false;
        frame = v.spectrumFrame;
        bool quiet = true;
        for (float db : v.outSpectrum)
            quiet = quiet && db < kHeatFloorDb;
        quiet = quiet && v.voiceCount == counts[static_cast<std::size_t>((head + kColumns - 1) % kColumns)];
        quietColumns = quiet ? quietColumns + 1 : 0;
        if (quietColumns > kColumns)
            return false; // the whole picture is already silence: nothing moves
        const auto col = static_cast<std::size_t>(head);
        for (int b = 0; b < kSpectrumBins; ++b)
            heat[col * kSpectrumBins + static_cast<std::size_t>(b)] =
                heatOf(v.outSpectrum[static_cast<std::size_t>(b)]);
        voices[col] = v.voiceHz;
        counts[col] = v.voiceCount;
        head = (head + 1) % kColumns;
        version += 1.0f;
        return true;
    }
    // Column i, 0 the oldest.
    std::size_t at(int i) const { return static_cast<std::size_t>((head + i) % kColumns); }
};

// The prism, as a Graph: its handles move the chord (Shift), the mono floor (Sub Lock) and the tame's focus.
void configurePrism(Graph& g, Context& ctx, std::shared_ptr<History> history) {
    g.setInsets(40.0f, 8.0f, kNowW + 8.0f, 8.0f);
    const Axis freq = frequencyAxis();
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx, history] {
        return history->version + ctx.model.wiredKey() * 1.0e-3f + ctx.model.get(ParamId::subLockHz) * 7.0f +
               ctx.model.get(ParamId::tameFocusHz) * 0.01f + static_cast<float>(engineOf(ctx)) * 31.0f;
    };
    auto ramp = std::make_shared<visage::Gradient>(hba::kit::hit::heatRamp(kHue));
    auto heat = std::make_shared<visage::HeatMapData>(kColumns, kSpectrumBins); // refilled each paint, kept
    g.onPaint = [&ctx, freq, history, ramp, heat](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& v = ctx.model.visuals();
        const Now n = nowOf(ctx);
        const float px1 = std::max(1.0f, ctx.px(1.0f));
        // The heat: oldest column at the left edge, now at the right; the top row of the texture is the highest
        // column of the analyser.
        for (int c = 0; c < kColumns; ++c) {
            const auto col = history->at(c);
            for (int b = 0; b < kSpectrumBins; ++b)
                heat->set(c, kSpectrumBins - 1 - b, history->heat[col * kSpectrumBins + static_cast<std::size_t>(b)]);
        }
        const float x0 = graph.plotX(), w = graph.plotW();
        const float yTop = graph.toY(1.0f), yBottom = graph.toY(0.0f);
        canvas.setColor(visage::Brush::horizontal(*ramp));
        canvas.heatMap(*heat, x0, yTop, w, yBottom - yTop);

        // The mono floor: everything under Sub Lock bypasses the colour.
        const float subHz = n.played[ParamId::subLockHz];
        const float ySub = graph.toY(freq.unit(subHz));
        canvas.setColor(t.bgA(0.55f));
        canvas.rectangle(x0, ySub, w, yBottom - ySub);
        hline(canvas, x0, ySub, w, px1, t.inkA(0.22f));
        caps(canvas, ctx, (flagOf(ctx, ParamId::subMono) ? "MONO BELOW " : "DRY BELOW ") + hba::kit::hit::hzText(subHz),
             x0 + ctx.px(8.0f), std::min(ySub + ctx.px(4.0f), yBottom - ctx.px(14.0f)), ctx.px(12.0f), 0.45f, 8.5f);

        // The veins: each chord note's partials through time (the Lattice's series; the Comb's harmonics), the
        // fundamental brightest.
        const auto series = static_cast<Series>(n.played.choice(ParamId::series));
        const auto engine = engineOf(ctx);
        const bool harmonic = engine == EngineMode::comb || engine == EngineMode::vocoder;
        const int partials = std::clamp(static_cast<int>(std::ceil(n.played[ParamId::partials])), 1, 8);
        const double stretch = harmonic ? 0.0 : static_cast<double>(n.played[ParamId::stretch]);
        const float colW = w / static_cast<float>(kColumns);
        for (int voice = 0; voice < kMaxVoices; ++voice) {
            for (int p = 1; p <= (harmonic ? std::min(partials, 6) : partials); ++p) {
                const double ratio = harmonic ? static_cast<double>(p) : partialRatio(series, p, stretch);
                const float alpha = p == 1 ? 0.85f : 0.42f / std::sqrt(static_cast<float>(p));
                const float thick = p == 1 ? ctx.px(1.6f) : px1;
                // Runs of the same pitch are one stroke.
                int runStart = -1;
                float runY = 0.0f;
                const auto flush = [&](int end) {
                    if (runStart < 0)
                        return;
                    const float rx = x0 + static_cast<float>(runStart) * colW;
                    const float rw = static_cast<float>(end - runStart) * colW;
                    if (p == 1) { // the fundamental glows
                        canvas.setColor(voiceColour(voice, 0.16f));
                        canvas.rectangle(rx, runY - thick * 2.5f, rw, thick * 5.0f);
                    }
                    canvas.setColor(voiceColour(voice, alpha));
                    canvas.rectangle(rx, runY - thick * 0.5f, rw, thick);
                    runStart = -1;
                };
                for (int c = 0; c < kColumns; ++c) {
                    const auto col = history->at(c);
                    const float hz =
                        voice < history->counts[col]
                            ? history->voices[col][static_cast<std::size_t>(voice)] * static_cast<float>(ratio)
                            : 0.0f;
                    const bool shown = hz > subHz && hz < freq.max;
                    const float y = shown ? graph.toY(freq.unit(hz)) : 0.0f;
                    if (!shown || (runStart >= 0 && std::abs(y - runY) > 0.5f))
                        flush(c);
                    if (shown && runStart < 0) {
                        runStart = c;
                        runY = y;
                    }
                }
                flush(kColumns);
            }
        }

        // Each chord note named where its vein meets now.
        // (lowest first; a label that would sit on the one below moves along to its left).
        const auto last = history->at(kColumns - 1);
        std::array<std::pair<float, int>, kMaxVoices> named{};
        int namedCount = 0;
        for (int voice = 0; voice < history->counts[last]; ++voice) {
            const float hz = history->voices[last][static_cast<std::size_t>(voice)];
            if (hz > subHz && hz < freq.max)
                named[static_cast<std::size_t>(namedCount++)] = {hz, voice};
        }
        std::sort(named.begin(), named.begin() + namedCount);
        float lastY = 1.0e9f, shiftX = 0.0f;
        for (int i = 0; i < namedCount; ++i) {
            const auto [hz, voice] = named[static_cast<std::size_t>(i)];
            const float y = graph.toY(freq.unit(hz));
            shiftX = lastY - y < ctx.px(11.0f) ? shiftX + ctx.px(30.0f) : 0.0f;
            lastY = shiftX == 0.0f ? y : lastY;
            const float lx = x0 + w - ctx.px(34.0f) - shiftX, ly = y - ctx.px(13.0f);
            canvas.setColor(ctx.theme.bgA(0.72f)); // a chip, so a vein's colour reads on its own heat
            canvas.roundedRectangle(lx + ctx.px(4.0f), ly - ctx.px(1.0f), ctx.px(28.0f), ctx.px(13.0f), ctx.px(3.0f));
            text(canvas, ctx, noteOf(hz), lx, ly, ctx.px(30.0f), ctx.px(12.0f), 9.0f, 0.9f, Weight::semibold,
                 visage::Font::kRight, voiceColour(voice));
        }

        // The frequency scale down the left.
        for (const auto& line : hba::kit::frequencyLines(freq.min, freq.max)) {
            const float y = graph.toY(freq.unit(line.at));
            hline(canvas, x0 - ctx.px(4.0f), y, ctx.px(4.0f), px1, t.inkA(0.3f));
            if (!line.label.empty())
                text(canvas, ctx, line.label, 0.0f, y - ctx.px(7.0f), x0 - ctx.px(7.0f), ctx.px(14.0f), 9.0f, 0.42f,
                     Weight::regular, visage::Font::kRight);
        }

        // Now, at the right edge: the input (ink) against the output (light), level across, frequency up.
        const float nx = x0 + w + ctx.px(8.0f), nw = ctx.px(kNowW - 4.0f);
        canvas.setColor(t.inkA(0.04f));
        canvas.rectangle(nx, yTop, nw, yBottom - yTop);
        const float rowH = (yBottom - yTop) / static_cast<float>(kSpectrumBins);
        for (int b = 0; b < kSpectrumBins; ++b) {
            const float y = yBottom - (static_cast<float>(b) + 1.0f) * rowH;
            const float in = heatOf(v.inSpectrum[static_cast<std::size_t>(b)]);
            const float out = heatOf(v.outSpectrum[static_cast<std::size_t>(b)]);
            canvas.setColor(t.inkA(0.35f));
            canvas.rectangle(nx, y, nw * in, std::max(px1, rowH * 0.5f));
            canvas.setColor(t.accentA(0.85f));
            canvas.rectangle(nx, y + rowH * 0.5f, nw * out, std::max(px1, rowH * 0.5f));
        }
        caps(canvas, ctx, "IN", nx + ctx.px(2.0f), yTop + ctx.px(2.0f), ctx.px(10.0f), 0.5f, 7.5f);
        caps(canvas, ctx, "OUT", nx + nw * 0.5f, yTop + ctx.px(2.0f), ctx.px(10.0f), 0.8f, 7.5f, visage::Font::kLeft,
             0.0f, t.accent);
        // The tame's cut per Bark band, a dark notch from the right edge of now.
        for (int band = 0; band < kBarkBands; ++band) {
            const float db = v.tameDb[static_cast<std::size_t>(band)];
            if (db < 0.2f)
                continue;
            const float lo = static_cast<float>(std::max(kBarkEdges[static_cast<std::size_t>(band)], kSpectrumLowHz));
            const float hi = static_cast<float>(kBarkEdges[static_cast<std::size_t>(band) + 1]);
            const float ya = graph.toY(freq.unit(std::min(hi, freq.max))), yb = graph.toY(freq.unit(lo));
            const float depth = nw * std::clamp(db / 18.0f, 0.0f, 1.0f);
            canvas.setColor(hba::ui::colour::withAlpha(t.alert, 0.55f));
            canvas.rectangle(nx + nw - depth, ya, depth, std::max(px1, yb - ya));
        }
        caps(canvas, ctx, "OUTPUT  \xc2\xb7  dBFS  \xc2\xb7  2048-POINT HANN  \xc2\xb7  4 S", x0 + ctx.px(8.0f),
             yTop + ctx.px(4.0f), ctx.px(12.0f), 0.38f, 8.0f);
    };
    g.describe = [&ctx, freq](visage::Point u) -> std::string {
        const auto& v = ctx.model.visuals();
        const double hz = freq.value(u.y);
        const int bin =
            std::clamp(static_cast<int>(std::lround(12.0 * std::log2(hz / kSpectrumLowHz))), 0, kSpectrumBins - 1);
        std::string s = hba::kit::hit::hzText(hz) + " " + noteOf(hz) + "  \xc2\xb7  out " +
                        hba::kit::hit::dbText(v.outSpectrum[static_cast<std::size_t>(bin)]) + ", in " +
                        hba::kit::hit::dbText(v.inSpectrum[static_cast<std::size_t>(bin)]);
        // The nearest chord partial drawn (the veins' own series, stretch and count), named.
        const Voices voices = ctx.model.playedVoices();
        const Params played = ctx.model.playedParams();
        const bool harmonic = engineOf(ctx) == EngineMode::comb || engineOf(ctx) == EngineMode::vocoder;
        const auto series = static_cast<Series>(played.choice(ParamId::series));
        const double stretch = harmonic ? 0.0 : static_cast<double>(played[ParamId::stretch]);
        const int partials = std::clamp(static_cast<int>(std::ceil(played[ParamId::partials])), 1, 8);
        double best = 0.08; // within an eighth of an octave
        for (int i = 0; i < voices.count; ++i)
            for (int p = 1; p <= (harmonic ? std::min(partials, 6) : partials); ++p) {
                const double ratio = harmonic ? static_cast<double>(p) : partialRatio(series, p, stretch);
                const double f = voices.voice[static_cast<std::size_t>(i)].hz * ratio;
                const double d = std::abs(std::log2(f / hz));
                if (d < best) {
                    best = d;
                    s = noteOf(voices.voice[static_cast<std::size_t>(i)].hz) + " partial " + std::to_string(p) + "  " +
                        hba::kit::hit::hzText(f) + "  \xc2\xb7  out " +
                        hba::kit::hit::dbText(v.outSpectrum[static_cast<std::size_t>(bin)]);
                }
            }
        return s;
    };

    // The chord: its root's fundamental, at the right; drag it up or down to move Shift.
    auto shift = hba::kit::handle(ctx.model, "Shift", -1, static_cast<int>(ParamId::shift));
    shift.place = [&ctx, freq](bool played) {
        const Voices voices = ctx.model.playedVoices();
        const double root = voices.count > 0 ? voices.voice[0].hz : 174.6;
        const double shown =
            played ? root
                   : root * std::exp2((static_cast<double>(ctx.model.restParams()[ParamId::shift]) -
                                       static_cast<double>(ctx.model.played(static_cast<int>(ParamId::shift)))) /
                                      12.0);
        return visage::Point{0.94f, freq.unit(static_cast<float>(shown))};
    };
    shift.pick = [&ctx, freq](visage::Point u) {
        const Voices voices = ctx.model.playedVoices();
        const double root = voices.count > 0 ? voices.voice[0].hz : 174.6;
        const double playedShift = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::shift)));
        const double unshifted = root * std::exp2(-playedShift / 12.0);
        const double target = 12.0 * std::log2(static_cast<double>(freq.value(u.y)) / unshifted);
        // Whole semitones, the steps a chord stays in tune at, while Shift plays on one (through its routes); a Shift
        // typed between them, or swept by a modulator, moves freely.
        const bool whole = std::abs(playedShift - std::round(playedShift)) < 1.0e-3;
        const double snapped = whole ? std::round(target) : target;
        ctx.model.set(ParamId::shift, ctx.model.throughRoutes(ParamId::shift, snapped));
    };
    shift.grabOnly = true; // the prism is clicked to read: only a press on a handle moves it
    g.addHandle(std::move(shift));

    auto sub = hba::kit::handle(ctx.model, "Sub Lock", -1, static_cast<int>(ParamId::subLockHz));
    sub.place = [&ctx, freq](bool played) {
        const float hz = handleValue(ctx, ParamId::subLockHz, played);
        return visage::Point{0.04f, freq.unit(hz)};
    };
    sub.pick = [&ctx, freq](visage::Point u) {
        ctx.model.set(ParamId::subLockHz, ctx.model.throughRoutes(ParamId::subLockHz, freq.value(u.y)));
    };
    sub.grabOnly = true;
    g.addHandle(std::move(sub));

    auto focus = hba::kit::handle(ctx.model, "Tame Focus", -1, static_cast<int>(ParamId::tameFocusHz));
    focus.place = [&ctx, freq](bool played) {
        const float hz = handleValue(ctx, ParamId::tameFocusHz, played);
        return visage::Point{0.995f, freq.unit(hz)};
    };
    focus.pick = [&ctx, freq](visage::Point u) {
        ctx.model.set(ParamId::tameFocusHz, ctx.model.throughRoutes(ParamId::tameFocusHz, freq.value(u.y)));
    };
    focus.grabOnly = true;
    g.addHandle(std::move(focus));
}

// The chord panel: the chord it pulls toward, its notes on a keyboard you edit (click a key to add or remove it,
// Shift-click to make it the root), and the four chords the progression steps through (click one to hold it).
class ChordPanel final : public Panel {
  public:
    explicit ChordPanel(Context& ctx) : Panel(ctx) {
        setName("Chords");
        for (int pc = 0; pc < 12; ++pc) {
            keys_.push_back(&add<Hotspot>(
                ctx,
                [this, pc] {
                    const Chord c = edited();
                    const bool in = (c.mask & (1u << pc)) != 0u;
                    return std::string(pitchClassName(pc)) +
                           (c.root == pc && in ? ", the root"
                            : in               ? ", in"
                                               : "") +
                           ", chord " + std::to_string(editSlot() + 1);
                },
                [this, pc] { toggle(pc, false); }));
            keys_.back()->setRow(&keys_);
        }
        for (int s = 0; s < kChordSlots; ++s) {
            slots_.push_back(&add<Hotspot>(
                ctx,
                [this, s] {
                    return "Chord " + std::to_string(s + 1) + ", " +
                           chordName(context_.model.chords()[static_cast<std::size_t>(s)]) +
                           (context_.model.visuals().slot == s && !context_.model.visuals().midiChord ? ", playing"
                                                                                                      : "");
                },
                [this, s] { pickSlot(s); }));
            slots_.back()->setRow(&slots_);
        }
    }

    void resized() override {
        for (int pc = 0; pc < 12; ++pc) {
            const auto r = keyRect(pc);
            keys_[static_cast<std::size_t>(pc)]->setBounds(r.x, r.y, r.w, r.h);
        }
        for (int s = 0; s < kChordSlots; ++s) {
            const auto r = slotRect(s);
            slots_[static_cast<std::size_t>(s)]->setBounds(r.x, r.y, r.w, r.h);
        }
    }

    void tick() override {
        for (auto* k : keys_)
            k->sync();
        for (auto* s : slots_)
            s->sync();
        if (!isDrawing())
            return;
        const auto& v = context_.model.visuals();
        Key key;
        key(editSlot())(hoverKey_)(hoverSlot_)(v.slot)(v.nextSlot)(v.chord.mask)(v.chord.root)(v.midiChord ? 1 : 0)(
            v.midiWaiting ? 1 : 0)(v.progressing ? std::floor(v.slotPhase * 60.0f) : -1.0f)(context_.model.get(
            ParamId::progression))(context_.model.get(ParamId::chord))(context_.model.get(ParamId::chordSource));
        for (const auto& c : context_.model.chords())
            key(c.mask)(c.root);
        for (int i = 0; i < 12; ++i)
            key(v.voiceCount > 0 ? v.voiceHz[static_cast<std::size_t>(std::min(i, kMaxVoices - 1))] : 0.0f);
        if (key.value() != key_)
            redraw();
        key_ = key.value();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        canvas.setColor(t.inkA(0.035f));
        canvas.roundedRectangle(0.0f, 0.0f, width(), height(), px(6.0f));
        const float pad = px(16.0f);
        caps(canvas, context_, v.midiWaiting ? "WAITING FOR A MIDI CHORD" : "PULLING TOWARD", pad, px(12.0f), px(12.0f),
             0.5f, 8.5f);
        const Chord playing =
            v.voiceCount > 0 ? v.chord : context_.model.chords()[static_cast<std::size_t>(editSlot())];
        fittedName(canvas, chordName(playing), pad - px(1.0f), px(26.0f), width() - 2.0f * pad, px(34.0f), 28.0f, 1.0f,
                   Weight::semibold);
        const std::string from = v.midiChord ? std::string("MIDI") : sourceLine();
        caps(canvas, context_, from, width() - pad, px(14.0f), px(12.0f), 0.45f, 8.5f, visage::Font::kRight,
             width() - 2.0f * pad);

        // The keyboard: an octave of pitch classes; the edited chord's notes lit (the root with a dot), the notes
        // playing now underlined in their voice's colour.
        const Chord c = edited();
        for (int pc = 0; pc < 12; ++pc) {
            const auto r = keyRect(pc);
            const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
            const bool in = (c.mask & (1u << pc)) != 0u;
            const bool hover = hoverKey_ == pc;
            canvas.setColor(in ? t.accentA(black ? 0.55f : 0.75f)
                               : t.inkA(black ? 0.05f : 0.09f + (hover ? 0.06f : 0.0f)));
            canvas.roundedRectangle(r.x, r.y + (black ? 0.0f : px(10.0f)), r.w, r.h - (black ? px(10.0f) : px(10.0f)),
                                    px(3.0f));
            if (hover && !in) {
                canvas.setColor(t.inkA(0.25f));
                canvas.roundedRectangle(r.x, r.y + (black ? 0.0f : px(10.0f)), r.w, px(1.5f), px(1.0f));
            }
            text(canvas, context_, std::string(pitchClassName(pc)), r.x,
                 r.y + r.h - px(16.0f) - (black ? px(10.0f) : 0.0f), r.w, px(14.0f), 9.5f, in ? 1.0f : 0.42f,
                 in ? Weight::semibold : Weight::regular, visage::Font::kCenter, in ? t.bg : hba::kit::kInk);
            if (in && c.root == pc) {
                canvas.setColor(t.bg);
                const float d = px(5.0f);
                canvas.circle(r.x + r.w * 0.5f - d * 0.5f, r.y + (black ? px(6.0f) : px(16.0f)), d);
            }
        }
        // The voices sounding now, their colours, under the keys they play.
        for (int i = 0; i < v.voiceCount; ++i) {
            const double hz = v.voiceHz[static_cast<std::size_t>(i)];
            const int pc = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(hz / 440.0))) % 12;
            const auto r = keyRect((pc + 12) % 12);
            canvas.setColor(voiceColour(i, 0.95f));
            canvas.rectangle(r.x + px(2.0f), r.y + r.h + px(3.0f), r.w - px(4.0f), px(2.5f));
        }

        // The four chords: the one playing lit with how far through it the progression is, the next outlined.
        const int prog = choiceOf(context_, ParamId::progression);
        for (int s = 0; s < kChordSlots; ++s) {
            const auto r = slotRect(s);
            const Chord sc = context_.model.chords()[static_cast<std::size_t>(s)];
            const bool on = !v.midiChord && v.slot == s;
            const bool next = !v.midiChord && prog > 0 && v.nextSlot == s && v.nextSlot != v.slot;
            const bool editing = editSlot() == s;
            canvas.setColor(on ? t.accentA(0.16f) : t.inkA(hoverSlot_ == s ? 0.07f : 0.04f));
            canvas.roundedRectangle(r.x, r.y, r.w, r.h, px(4.0f));
            if (editing) {
                canvas.setColor(t.inkA(0.5f));
                canvas.roundedRectangleBorder(r.x, r.y, r.w, r.h, px(4.0f), std::max(1.0f, px(1.0f)));
            } else if (next) {
                canvas.setColor(t.accentA(0.4f));
                canvas.roundedRectangleBorder(r.x, r.y, r.w, r.h, px(4.0f), std::max(1.0f, px(1.0f)));
            }
            caps(canvas, context_, std::to_string(s + 1), r.x + px(8.0f), r.y + px(6.0f), px(11.0f), on ? 0.9f : 0.45f,
                 8.5f, visage::Font::kLeft, 0.0f, on ? t.accent : hba::kit::kInk);
            fittedName(canvas, chordName(sc), r.x + px(8.0f), r.y + px(19.0f), r.w - px(12.0f), px(16.0f), 12.5f,
                       on ? 1.0f : (sc.empty() ? 0.3f : 0.7f), on ? Weight::semibold : Weight::medium);
            if (on && v.progressing) {
                canvas.setColor(t.accent);
                canvas.rectangle(r.x + px(6.0f), r.y + r.h - px(4.0f), (r.w - px(12.0f)) * v.slotPhase, px(2.0f));
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int k = keyAt(e.position.x, e.position.y), s = slotAt(e.position.x, e.position.y);
        setCursorStyle(k >= 0 || s >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        if (k != hoverKey_ || s != hoverSlot_) {
            hoverKey_ = k;
            hoverSlot_ = s;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hoverKey_ = hoverSlot_ = -1;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        if (const int k = keyAt(e.position.x, e.position.y); k >= 0) {
            toggle(k, e.isShiftDown());
            return;
        }
        if (const int s = slotAt(e.position.x, e.position.y); s >= 0)
            pickSlot(s);
    }

  private:
    // A chord's name whole in `w` where it can be, in smaller type down to 0.7 of its size ("Ab maj7#11"), then
    // shortened: a chord with no name of its own lists its notes.
    void fittedName(visage::Canvas& canvas, const std::string& name, float x, float y, float w, float h, float size,
                    float alpha, Weight weight) const {
        float fitted = size;
        while (fitted > 0.7f * size && hba::kit::textWidth(context_, name, fitted, weight) > w)
            fitted -= 0.5f;
        text(canvas, context_, hba::kit::fitText(context_, name, w, fitted, weight), x, y, w, h, fitted, alpha, weight);
    }

    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        bool contains(float px_, float py_) const { return px_ >= x && px_ <= x + w && py_ >= y && py_ <= y + h; }
    };

    Rect keyRect(int pc) const {
        const float pad = px(16.0f), gap = px(3.0f);
        const float w = (width() - 2.0f * pad - 11.0f * gap) / 12.0f;
        return {pad + static_cast<float>(pc) * (w + gap), px(72.0f), w, px(70.0f)};
    }
    Rect slotRect(int s) const {
        const float pad = px(16.0f), gap = px(6.0f);
        const float w = (width() - 2.0f * pad - 3.0f * gap) / 4.0f;
        return {pad + static_cast<float>(s) * (w + gap), px(162.0f), w, px(48.0f)};
    }
    int keyAt(float x, float y) const {
        for (int pc = 0; pc < 12; ++pc)
            if (keyRect(pc).contains(x, y))
                return pc;
        return -1;
    }
    int slotAt(float x, float y) const {
        for (int s = 0; s < kChordSlots; ++s)
            if (slotRect(s).contains(x, y))
                return s;
        return -1;
    }

    // The chord the keyboard edits: the one picked, else the one playing.
    int editSlot() const {
        if (editSlot_ >= 0)
            return editSlot_;
        const auto& v = context_.model.visuals();
        return v.voiceCount > 0 && !v.midiChord ? v.slot : choiceOf(context_, ParamId::chord);
    }
    Chord edited() const { return context_.model.chords()[static_cast<std::size_t>(editSlot())]; }

    std::string sourceLine() const {
        const int prog = choiceOf(context_, ParamId::progression);
        return prog == 0 ? std::string("HOLDING CHORD ") + std::to_string(choiceOf(context_, ParamId::chord) + 1)
                         : "EVERY " + hba::kit::choiceName(context_, static_cast<int>(ParamId::progression));
    }

    void toggle(int pc, bool makeRoot) {
        const int slot = editSlot();
        Chord c = edited();
        if (makeRoot) {
            c.root = static_cast<std::uint8_t>(pc);
            c.mask = static_cast<std::uint16_t>(c.mask | (1u << pc));
        } else if ((c.mask & (1u << pc)) != 0u) {
            c.mask = static_cast<std::uint16_t>(c.mask & ~(1u << pc));
            if (c.root == pc && c.mask != 0u) // the root goes: the lowest note left above it takes over
                for (int i = 1; i < 12; ++i)
                    if ((c.mask & (1u << ((pc + i) % 12))) != 0u) {
                        c.root = static_cast<std::uint8_t>((pc + i) % 12);
                        break;
                    }
        } else {
            if (c.empty())
                c.root = static_cast<std::uint8_t>(pc);
            c.mask = static_cast<std::uint16_t>(c.mask | (1u << pc));
        }
        editSlot_ = slot;
        context_.model.setChord(slot, c);
        redraw();
    }

    void pickSlot(int s) {
        editSlot_ = s;
        // Holding: the picked chord plays (one undo step); stepping, it is only picked to edit.
        if (choiceOf(context_, ParamId::progression) == 0)
            setOnce(context_, ParamId::chord, static_cast<float>(s));
        redraw();
    }

    std::vector<Hotspot*> keys_, slots_;
    int editSlot_ = -1;
    int hoverKey_ = -1, hoverSlot_ = -1;
    std::uint64_t key_ = 0;
};

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), history_(std::make_shared<History>()), ownedPrism_(std::make_unique<Graph>(ctx)) {
        setName("Stage");
        prism_ = ownedPrism_.get();
        configurePrism(*prism_, ctx, history_);
        addChild(prism_);
        chords_ = &add<ChordPanel>(ctx);
        mix_ = &add<hba::kit::Tape>(ctx, static_cast<int>(ParamId::color), "MIX");
        mix_->setCompact(true);
        mix_->setLive([&ctx] { return ctx.model.played(static_cast<int>(ParamId::color)); });
        std::vector<int> list;
        for (int s = 1; s < ctx.model.sourceCount(); ++s)
            if (!ctx.model.isMacro(s))
                list.push_back(s);
        list.push_back(hba::kit::kNoSource);
        sources_ = &add<hba::kit::SourceStrip>(ctx, std::move(list));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            stations_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, st] {
                    return std::string(st.name) + " page" + (ctx.focus == st.focus ? ", open" : "") + ", " +
                           stationValue(ctx, st.focus);
                },
                [&ctx, st] { ctx.openStation(st.focus); }));
            stations_.back()->setRow(&stations_);
        }
    }

    void resized() override {
        prism_->setBounds(px(kPrismX - 40.0f), px(kHeroY), px(kPrismW + 40.0f), px(kHeroH));
        chords_->setBounds(px(kSideX), px(kHeroY), px(kSideW), px(kHeroH));
        mix_->setBounds(px(216.0f), px(0.0f), px(126.0f), px(46.0f));
        sources_->setBounds(px(640.0f), px(14.0f), px(580.0f), px(26.0f));
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - colW * 0.5f, px(kMiniY - 4.0f), colW,
                                                              px(kStationLine + 44.0f - kMiniY));
    }

    void tick() override {
        for (auto* s : stations_)
            s->sync();
        const auto& v = context_.model.visuals();
        const bool fresh = history_->update(v);
        if (fresh)
            prism_->redraw();
        bool moving = false;
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == hoverStation_ ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.05f) || moving;
        }
        Key key;
        key(static_cast<int>(context_.focus))(hoverStation_)(v.sounding ? 1.0 : 0.0)(context_.model.wiredKey())(
            v.sidechainConnected ? 1 : 0)(v.sidechainHeard ? 1 : 0)(v.latencySamples)(v.sampleRate);
        for (std::size_t i = 0; i < kParamCount; ++i)
            key(context_.model.get(static_cast<ParamId>(i)));
        const bool live = context_.model.sounding();
        if (moving || live || wasLive_ || key.value() != key_)
            redraw();
        wasLive_ = live;
        key_ = key.value();
    }

    void draw(visage::Canvas& canvas) override {
        drawFrame(canvas);
        drawMinis(canvas);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int st = stationAt(e.position.x, e.position.y);
        setCursorStyle(st >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        if (st != hoverStation_) {
            hoverStation_ = st;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hoverStation_ = -1;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        if (const int st = stationAt(e.position.x, e.position.y); st >= 0)
            context_.openStation(kStations[static_cast<std::size_t>(st)].focus);
    }

  private:
    float stationX(int i) const {
        return px(kMarginX + kStageW / static_cast<float>(kStationCount) * (static_cast<float>(i) + 0.5f));
    }
    int stationAt(float x, float y) const {
        if (y < px(kMiniY - 4.0f) || y > px(kStationLine + 40.0f))
            return -1;
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const int i = static_cast<int>(std::floor((x - px(kMarginX)) / colW));
        return i >= 0 && i < kStationCount ? i : -1;
    }

    // The effect's frame, label over value as the Mix tape between them: the input's meter, the latency the host
    // compensates, the sidechain.
    void drawFrame(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const float labelY = px(5.0f), valueY = px(19.0f);
        caps(canvas, context_, "INPUT", px(kMarginX), labelY, px(12.0f), 0.5f, 8.5f);
        const auto db = [](float peak) { return peak > 1.0e-6f ? 20.0f * std::log10(peak) : -96.0f; };
        const float barX = px(kMarginX), barW = px(84.0f);
        for (int ch = 0; ch < 2; ++ch) {
            const float level = std::clamp((db(ch == 0 ? v.inPeakL : v.inPeakR) + 60.0f) / 60.0f, 0.0f, 1.0f);
            const float by = valueY + px(6.0f) + static_cast<float>(ch) * px(5.0f);
            canvas.setColor(t.inkA(0.1f));
            canvas.rectangle(barX, by, barW, px(3.0f));
            canvas.setColor(t.inkA(0.85f));
            canvas.rectangle(barX, by, barW * level, px(3.0f));
        }
        const float inDb = db(std::max(v.inPeakL, v.inPeakR));
        tabular(canvas, context_, inDb > -95.0f ? hba::kit::hit::dbText(inDb) : std::string("-inf dB"),
                barX + barW + px(8.0f), valueY + px(1.0f), px(16.0f), 11.0f, 0.75f);
        const double ms =
            1000.0 * static_cast<double>(v.latencySamples) / std::max(8000.0, static_cast<double>(v.sampleRate));
        caps(canvas, context_, "LATENCY", px(366.0f), labelY, px(12.0f), 0.5f, 8.5f);
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.1f ms", ms);
        tabular(canvas, context_, buf, px(366.0f), valueY + px(1.0f), px(16.0f), 11.0f, 0.75f);
        caps(canvas, context_, "SIDECHAIN", px(456.0f), labelY, px(12.0f), 0.5f, 8.5f);
        const float dotX = px(460.0f), dotY = valueY + px(9.0f), d = px(6.0f);
        if (v.sidechainHeard) {
            canvas.setColor(t.accent);
            canvas.circle(dotX - d * 0.5f, dotY - d * 0.5f, d);
        } else {
            canvas.setColor(t.inkA(v.sidechainConnected ? 0.6f : 0.25f));
            canvas.ring(dotX - d * 0.5f, dotY - d * 0.5f, d, std::max(1.0f, px(1.0f)));
        }
        text(canvas, context_, v.sidechainHeard ? "heard" : (v.sidechainConnected ? "silent" : "none"), dotX + px(8.0f),
             valueY + px(1.0f), px(60.0f), px(16.0f), 11.0f, 0.6f);
        caps(canvas, context_, "MOTION", px(586.0f), px(20.0f), px(12.0f), 0.5f, 8.5f);
    }

    // Each station's picture, small: from the same formulas its page draws.
    void drawMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const Now n = nowOf(context_);
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const float w = colW * 0.78f, h = px(kMiniH), y0 = px(kMiniY);
        const Axis freq{60.0f, 12000.0f, true};
        const auto stroke = [&](const std::vector<float>& ys, float x, float lo, float hi, unsigned colour,
                                float thick) {
            visage::Path path;
            for (std::size_t i = 0; i < ys.size(); ++i) {
                const float u = std::clamp((ys[i] - lo) / (hi - lo), 0.0f, 1.0f);
                const float px_ = x + w * static_cast<float>(i) / static_cast<float>(ys.size() - 1);
                const float py_ = y0 + h * (1.0f - u);
                if (i == 0)
                    path.moveTo(px_, py_);
                else
                    path.lineTo(px_, py_);
            }
            canvas.setColor(colour);
            canvas.stroke(path, 0.0f, 0.0f, width(), height(), thick, visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
        };
        const float thick = std::max(1.0f, px(1.3f));
        for (int i = 0; i < kStationCount; ++i) {
            const float x = stationX(i) - w * 0.5f;
            const bool on = context_.focus == kStations[static_cast<std::size_t>(i)].focus;
            const unsigned colour = on ? t.accent : t.inkA(0.55f);
            switch (kStations[static_cast<std::size_t>(i)].focus) {
            case Focus::colour: {
                std::vector<float> ys;
                if (engineOf(context_) == EngineMode::comb) {
                    const CombTable combs = combsOf(n);
                    ys = sampled(freq, 160, [&](double hz) { return combGain(combs, hz, n.fs); });
                } else if (engineOf(context_) == EngineMode::vocoder) {
                    // The Vocoder has no response of its own to draw: what it sings, measured.
                    const auto& out = context_.model.visuals().outSpectrum;
                    ys.resize(160);
                    for (std::size_t k = 0; k < ys.size(); ++k) {
                        const double hz = freq.value(static_cast<float>(k) / 159.0f);
                        const double at = std::clamp(12.0 * std::log2(hz / kSpectrumLowHz), 0.0,
                                                     static_cast<double>(kSpectrumBins - 1));
                        const auto lo = static_cast<std::size_t>(at);
                        const auto hi = std::min(lo + 1, static_cast<std::size_t>(kSpectrumBins - 1));
                        const auto f = static_cast<float>(at - static_cast<double>(lo));
                        ys[k] = out[lo] + f * (out[hi] - out[lo]);
                    }
                } else {
                    const ModeTable modes = modesOf(n);
                    ys = sampled(freq, 160, [&](double hz) { return latticeGain(modes, hz, n.fs); });
                }
                const float top = *std::max_element(ys.begin(), ys.end());
                stroke(ys, x, top - 40.0f, top + 2.0f, colour, thick);
                break;
            }
            case Focus::chords: {
                const auto all = context_.model.chords();
                const float cw = w / 4.0f;
                for (int s = 0; s < kChordSlots; ++s)
                    for (int pc = 0; pc < 12; ++pc) {
                        if ((all[static_cast<std::size_t>(s)].mask & (1u << pc)) == 0u)
                            continue;
                        const bool playing = context_.model.visuals().slot == s;
                        canvas.setColor(playing ? colour : t.inkA(0.3f));
                        canvas.rectangle(x + cw * static_cast<float>(s) + px(4.0f),
                                         y0 + h - h * static_cast<float>(pc + 1) / 12.0f, cw - px(8.0f), px(2.0f));
                    }
                break;
            }
            case Focus::space: {
                const ModeTable modes = modesOf(n);
                for (int m = 0; m < modes.count; ++m) {
                    const auto& mode = modes.mode[static_cast<std::size_t>(m)];
                    const double sum = mode.gainL + mode.gainR;
                    if (sum <= 1.0e-9)
                        continue;
                    const double pan = (mode.gainR * mode.gainR - mode.gainL * mode.gainL) /
                                       std::max(1.0e-12, mode.gainR * mode.gainR + mode.gainL * mode.gainL);
                    const float u = freq.unit(static_cast<float>(mode.hz));
                    canvas.setColor(voiceColour(mode.voice, on ? 0.9f : 0.5f));
                    const float d = px(2.5f);
                    canvas.circle(x + w * 0.5f * (1.0f + static_cast<float>(pan)) - d * 0.5f,
                                  y0 + h * (1.0f - std::clamp(u, 0.0f, 1.0f)) - d * 0.5f, d);
                }
                vline(canvas, x + w * 0.5f, y0, h, std::max(1.0f, px(0.5f)), t.inkA(0.2f));
                break;
            }
            case Focus::vowel: {
                const Formants f = vowelFormants(static_cast<double>(n.played[ParamId::vowel]),
                                                 static_cast<double>(n.played[ParamId::size]), n.fs);
                const auto ys = sampled(freq, 120, [&](double hz) { return std::abs(formantResponse(f, hz, n.fs)); });
                const float talk = n.played[ParamId::talk];
                stroke(ys, x, -30.0f, 3.0f, talk > 0.0f ? colour : t.inkA(0.25f), thick);
                break;
            }
            case Focus::shield: {
                std::vector<float> ys(64);
                const double sens = static_cast<double>(n.played[ParamId::shieldSens]);
                const double amount = static_cast<double>(n.played[ParamId::shield]);
                for (std::size_t k = 0; k < ys.size(); ++k)
                    ys[k] = static_cast<float>(
                        amount * hba::dsp::TransientSplit::maskTarget(static_cast<double>(k) / 63.0, sens));
                stroke(ys, x, 0.0f, 1.0f, colour, thick);
                break;
            }
            case Focus::sub: {
                const double fc = static_cast<double>(n.played[ParamId::subLockHz]);
                const Axis low{20.0f, 1000.0f, true};
                const auto lo = sampled(low, 100, [&](double hz) { return std::abs(crossoverLow(hz, fc, n.fs)); });
                const auto hi = sampled(low, 100, [&](double hz) { return std::abs(crossoverHigh(hz, fc, n.fs)); });
                stroke(hi, x, -36.0f, 2.0f, t.inkA(0.3f), thick);
                stroke(lo, x, -36.0f, 2.0f, colour, thick);
                break;
            }
            case Focus::tame: {
                const auto& v = context_.model.visuals();
                const float bw = w / static_cast<float>(kBarkBands);
                for (int b = 0; b < kBarkBands; ++b) {
                    const float cut = std::clamp(v.tameDb[static_cast<std::size_t>(b)] / 12.0f, 0.0f, 1.0f);
                    const float wt = static_cast<float>(
                        tameFocusWeight(barkCentreHz(b), static_cast<double>(n.played[ParamId::tameFocusHz])));
                    canvas.setColor(t.inkA(0.14f));
                    canvas.rectangle(x + bw * static_cast<float>(b), y0 + h * (1.0f - wt), bw - px(1.0f), px(1.0f));
                    canvas.setColor(on ? t.accentA(0.8f) : t.inkA(0.6f));
                    canvas.rectangle(x + bw * static_cast<float>(b), y0, bw - px(1.0f), h * cut);
                }
                break;
            }
            case Focus::output: {
                // The ceiling's transfer, from -24 dB to +6 dB in.
                std::vector<float> ys(80);
                const double ceiling = std::pow(10.0, static_cast<double>(n.played[ParamId::ceilingDb]) / 20.0);
                const bool limit = flagOf(context_, ParamId::limitOn);
                for (std::size_t k = 0; k < ys.size(); ++k) {
                    const double inDb = -24.0 + 30.0 * static_cast<double>(k) / 79.0;
                    const double x_ = std::pow(10.0, inDb / 20.0);
                    const double y_ = limit ? hba::dsp::softClip(x_, 0.78 * ceiling, ceiling) : x_;
                    ys[k] = toDb(y_);
                }
                stroke(ys, x, -24.0f, 6.0f, colour, thick);
                break;
            }
            default:
                break;
            }
        }
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float y = px(kStationLine);
        hline(canvas, px(kMarginX), y, px(kStageW), 1.0f, t.inkA(0.08f));
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float g = glow_[static_cast<std::size_t>(i)].value;
            const float cx = stationX(i);
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(cx - colW * 0.36f, y - px(1.0f), colW * 0.72f, px(2.0f));
            }
            text(canvas, context_, st.name, cx - colW * 0.5f, y + px(7.0f), colW, px(16.0f), 11.2f,
                 on ? 0.98f : lerp(0.58f, 0.88f, g), on ? Weight::semibold : Weight::medium, visage::Font::kCenter);
            text(canvas, context_, stationValue(context_, st.focus), cx - colW * 0.5f, y + px(24.0f), colW, px(14.0f),
                 9.5f, on ? 0.72f : 0.4f, Weight::regular, visage::Font::kCenter);
        }
    }

    std::shared_ptr<History> history_;
    std::unique_ptr<Graph> ownedPrism_;
    Graph* prism_ = nullptr;
    ChordPanel* chords_ = nullptr;
    hba::kit::Tape* mix_ = nullptr;
    hba::kit::SourceStrip* sources_ = nullptr;
    std::vector<Hotspot*> stations_;
    std::array<Smooth, kStationCount> glow_{};
    int hoverStation_ = -1;
    std::uint64_t key_ = 0;
    bool wasLive_ = false;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace pv::ui
