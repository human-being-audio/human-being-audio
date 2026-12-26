// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Nitride's Deck: 6 tactile station pages (Osc A, Osc B & Strike, Filter 1 & Drive, Filter 2 & Routing,
// Envelopes & Voicing, Space & Output), followed by 4 Motion curve modulators, 48-slot Matrix,
// Route Responses, and Preset Library.
#include "panels.h"

#include "hl/engine.h"
#include "hl/filter_law.h"
#include "hl/wavetables.h"

#include <hba/dsp/picture_grid.h>
#include <hba/host/latest_render.h>
#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/motion_pages.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace hl::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotTop;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

// The Space picture's axes: a free echo against 2.4 s (its longest time is half of that), levels down to -60 dB.
constexpr float kEchoFreeSpanSec = 2.4f;
constexpr float kEchoFeedbackTop = spec(ParamId::echoFeedback).max; // the top of the echo's picture
constexpr float kEchoFloorDb = -60.0f;

struct EchoAxis {
    int beats;
    double seconds;
};

EchoAxis echoAxis(const Params& played, double bpm) {
    if (!played.on(ParamId::echoSync))
        return {0, kEchoFreeSpanSec};
    const double quarters = kEchoDivQuarters[static_cast<std::size_t>(played.choice(ParamId::echoDiv))];
    int beats = quarters <= 1.0 ? 4 : (quarters <= 2.0 ? 8 : 16);
    while (beats > 4 && beats * 60.0 / bpm > 8.0)
        beats /= 2;
    return {beats, beats * 60.0 / bpm};
}

struct EchoRequest {
    Params played;
    double bpm;
    double seconds;
};

struct EchoPicture {
    static constexpr int kColumns = 148;
    double seconds = 0.0;
    std::array<float, kColumns> leftDb{};
    std::array<float, kColumns> rightDb{};

    static std::shared_ptr<const EchoPicture> measure(const EchoRequest& req) {
        constexpr double kRate = 48000.0;
        const int count = static_cast<int>(req.seconds * kRate);
        std::vector<float> left(static_cast<std::size_t>(count)), right(static_cast<std::size_t>(count));
        Engine::measureEchoBlock(req.played, req.bpm, kRate, left.data(), right.data(), count);
        const auto columns = [count](const std::vector<float>& wet, std::array<float, kColumns>& db) {
            for (int c = 0; c < kColumns; ++c) {
                double energy = 0.0;
                const int to = static_cast<int>(static_cast<long long>(c + 1) * count / kColumns);
                for (int i = static_cast<int>(static_cast<long long>(c) * count / kColumns); i < to; ++i)
                    energy += static_cast<double>(wet[static_cast<std::size_t>(i)]) *
                              static_cast<double>(wet[static_cast<std::size_t>(i)]);
                db[static_cast<std::size_t>(c)] = static_cast<float>(10.0 * std::log10(std::max(energy, 1.0e-12)));
            }
        };
        auto picture = std::make_shared<EchoPicture>();
        picture->seconds = req.seconds;
        columns(left, picture->leftDb);
        columns(right, picture->rightDb);
        return picture;
    }
};

// A drag can outpace the click response. Keep only the newest pending request and repaint on completion.
struct EchoDisplay {
    hba::host::LatestRender<EchoRequest, EchoPicture> worker{EchoPicture::measure, std::chrono::milliseconds(16)};
    std::array<double, 6> requested{};
    std::shared_ptr<const EchoPicture> picture;

    bool update(const Params& played, double bpm) {
        if (played[ParamId::echoMix] <= 0.0f)
            return false;
        const auto axis = echoAxis(played, bpm);
        const std::array<double, 6> key{axis.seconds,
                                        axis.beats ? bpm : 0.0,
                                        played[axis.beats ? ParamId::echoDiv : ParamId::echoTime],
                                        played[ParamId::echoFeedback],
                                        played[ParamId::echoDiffusion],
                                        played[ParamId::echoDamp]};
        if (requested != key) {
            requested = key;
            worker.request({played, bpm, axis.seconds});
        }
        const auto latest = worker.latest();
        if (latest == picture)
            return false;
        picture = latest;
        return true;
    }
};

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::vector<hba::kit::GridLine> dbLines() {
    return {{+12.0f, "+12"}, {0.0f, "0 dB", true}, {-12.0f, "-12"}, {-24.0f, "-24"}};
}

std::string filterShapeLabel(FilterModel m) {
    switch (m) {
    case FilterModel::sineLp24:
        return "SINE FB";
    case FilterModel::compLp24:
        return "SATURATION";
    case FilterModel::edgeLp24:
        return "EDGE SHELF";
    case FilterModel::morph12:
        return "LP·NOTCH·HP";
    case FilterModel::diode18:
        return "DIODE BIAS";
    case FilterModel::phaseWarp:
        return "PHASER MIX";
    case FilterModel::combPos:
    case FilterModel::combNeg:
        return "COMB DAMP";
    case FilterModel::bp24:
    case FilterModel::hp24:
    case FilterModel::bypass:
    case FilterModel::count:
    default:
        return "SHAPE";
    }
}

// ============================================================================
// 1. OSC A PAGE (Band-Limited Wavetable, Hardware Modifiers, Stereo Unison)
// ============================================================================
std::unique_ptr<Page> oscAPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "OSC A  ·  WAVETABLE", [&ctx] { return choiceText(ctx, ParamId::oscATable); });
    Page& p = *page;
    p.setRole("32 mip-mapped wavetables with phase/amplitude modifiers and equal-power unison.");
    p.group("Osc A");
    p.group("Table");
    p.tokens(ParamId::oscABank, "BANK", 11.5f, 14.0f);
    p.chooser(ParamId::oscATable, "WAVETABLE");
    p.chooser(ParamId::oscAModMode, "MODIFIER");
    p.group("Osc A");
    p.tokens(ParamId::unisonVoices, "UNISON VOICES", 11.5f, 14.0f);

    auto& g = p.display();
    p.wideOnly(g); // the stage's prism is this page's picture
    g.setInsets(16.0f, 24.0f, 16.0f, 20.0f);
    Graph::Handle h;
    h.name = "Wave Pos · Warp";
    h.x = static_cast<int>(ParamId::oscAPos);
    h.y = static_cast<int>(ParamId::oscAWarp);
    h.place = [&ctx](bool played) {
        const float pos =
            played ? ctx.model.played(static_cast<int>(ParamId::oscAPos)) : ctx.model.restParams()[ParamId::oscAPos];
        const float wrp =
            played ? ctx.model.played(static_cast<int>(ParamId::oscAWarp)) : ctx.model.restParams()[ParamId::oscAWarp];
        return visage::Point{std::clamp(pos, 0.0f, 1.0f), std::clamp(0.5f * (wrp + 1.0f), 0.0f, 1.0f)};
    };
    h.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::oscAPos, ctx.model.throughRoutes(ParamId::oscAPos, std::clamp(u.x, 0.0f, 1.0f)));
        ctx.model.set(ParamId::oscAWarp,
                      ctx.model.throughRoutes(ParamId::oscAWarp, std::clamp(u.y * 2.0f - 1.0f, -1.0f, 1.0f)));
    };
    g.addHandle(std::move(h));
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::oscABank));
        k.add(ctx.model.get(ParamId::oscATable));
        k.add(ctx.model.get(ParamId::oscAPos));
        k.add(ctx.model.get(ParamId::oscAModMode));
        k.add(ctx.model.get(ParamId::oscAWarp));
        k.add(ctx.model.get(ParamId::unisonVoices));
        k.add(ctx.model.get(ParamId::unisonDetune));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const int tableIdx = played.wavetableIndex();
        const auto modMode = static_cast<OscModMode>(played.choice(ParamId::oscAModMode));
        const float pos = std::clamp(played[ParamId::oscAPos], 0.0f, 1.0f);
        const float warp = std::clamp(played[ParamId::oscAWarp], -1.0f, 1.0f);
        const int uniCount = kUnisonCounts[static_cast<std::size_t>(played.choice(ParamId::unisonVoices))];

        char cap[96];
        std::snprintf(cap, sizeof cap, "%s  ·  POS %.0f%%  ·  %s  ·  DRAG POS / WARP",
                      upper(choices::wavetable[static_cast<std::size_t>(tableIdx % kTablesPerBank)]).c_str(),
                      static_cast<double>(pos * 100.0f),
                      upper(choices::oscModMode[static_cast<std::size_t>(modMode)]).c_str());
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;

        hline(canvas, px0, midY, pw, graph.px(1.0f), t.inkA(0.08f));
        vline(canvas, px0 + pw * 0.5f, py0, ph, graph.px(0.85f), t.inkA(0.05f));

        // Ghost unison strands behind primary waveform
        const auto& bank = wavetableBank();
        constexpr int kN = 128;
        if (uniCount > 1) {
            const float det = played[ParamId::unisonDetune];
            for (int u = 0; u < uniCount; ++u) {
                const float phOff =
                    (static_cast<float>(u) - 0.5f * static_cast<float>(uniCount - 1)) * 0.035f * (0.4f + det);
                float ox = 0.0f, oy = 0.0f;
                canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.22f));
                for (int i = 0; i < kN; ++i) {
                    const double p01 = static_cast<double>(i) / static_cast<double>(kN - 1);
                    const double mp = applyOscPhaseMod(modMode, wrapPhase01(p01 + static_cast<double>(phOff)), warp);
                    double s = readWavetable(bank, tableIdx, pos, mp, 1);
                    s = applyOscAmpMod(modMode, s, mp, warp);
                    const float x = px0 + static_cast<float>(p01) * pw;
                    const float y = midY - static_cast<float>(std::clamp(s, -1.15, 1.15)) * ph * 0.40f;
                    if (i > 0)
                        canvas.segment(ox, oy, x, y, graph.px(1.1f), true);
                    ox = x;
                    oy = y;
                }
            }
        }

        // Primary Osc A modified wavetable cycle
        float ox = 0.0f, oy = 0.0f;
        canvas.setColor(prismLight());
        for (int i = 0; i < kN; ++i) {
            const double p01 = static_cast<double>(i) / static_cast<double>(kN - 1);
            const double mp = applyOscPhaseMod(modMode, p01, warp);
            double s = readWavetable(bank, tableIdx, pos, mp, 1);
            s = applyOscAmpMod(modMode, s, mp, warp);
            const float x = px0 + static_cast<float>(p01) * pw;
            const float y = midY - static_cast<float>(std::clamp(s, -1.15, 1.15)) * ph * 0.42f;
            if (i > 0)
                canvas.segment(ox, oy, x, y, graph.px(2.1f), true);
            ox = x;
            oy = y;
        }
    };

    p.valueAt(ParamId::oscAPos, "WAVE POS", 0, 0);
    p.valueAt(ParamId::oscAWarp, "WARP", 1, 0);
    p.valueAt(ParamId::oscALevel, "OSC A LEVEL", 0, 1);
    p.valueAt(ParamId::oscAPan, "OSC A PAN", 1, 1);
    p.valueAt(ParamId::unisonDetune, "DETUNE", 0, 2);
    p.valueAt(ParamId::oscAOctave, "OCTAVE", 1, 2);
    return page;
}

// ============================================================================
// 2. OSC B & STRIKE PAGE (Thru-Zero Linear FM, Ring Mod, Transient Exciter)
// ============================================================================
std::unique_ptr<Page> oscBPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "OSC B  ·  THRU-ZERO FM", [&ctx] { return choiceText(ctx, ParamId::oscBShape); });
    Page& p = *page;
    p.setRole("Phase-preserving thru-zero linear FM modulator, ring mod, and Strike exciter.");
    p.group("Osc B");
    p.chooser(ParamId::oscBShape, "OSC B SHAPE");
    p.toggle(ParamId::oscBRatioMode, "Harmonic Ratio Quantize");
    p.group("Strike");
    p.chooser(ParamId::strikeMode, "STRIKE EXCITER");
    p.leftValue(ParamId::strikeDecay, "STRIKE DECAY");

    auto& g = p.display();
    g.setInsets(16.0f, 24.0f, 16.0f, 20.0f);
    Graph::Handle h;
    h.name = "FM Depth · Feedback";
    h.x = static_cast<int>(ParamId::oscBFmAmt);
    h.y = static_cast<int>(ParamId::oscBFeedback);
    h.place = [&ctx](bool played) {
        const float fm = played ? ctx.model.played(static_cast<int>(ParamId::oscBFmAmt))
                                : ctx.model.restParams()[ParamId::oscBFmAmt];
        const float fb = played ? ctx.model.played(static_cast<int>(ParamId::oscBFeedback))
                                : ctx.model.restParams()[ParamId::oscBFeedback];
        return visage::Point{std::clamp(fm, 0.0f, 1.0f), std::clamp(fb, 0.0f, 1.0f)};
    };
    h.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::oscBFmAmt, ctx.model.throughRoutes(ParamId::oscBFmAmt, std::clamp(u.x, 0.0f, 1.0f)));
        ctx.model.set(ParamId::oscBFeedback,
                      ctx.model.throughRoutes(ParamId::oscBFeedback, std::clamp(u.y, 0.0f, 1.0f)));
    };
    g.addHandle(std::move(h));
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::oscABank));
        k.add(ctx.model.get(ParamId::oscATable));
        k.add(ctx.model.get(ParamId::oscAPos));
        k.add(ctx.model.get(ParamId::oscAWarp));
        k.add(ctx.model.get(ParamId::oscAModMode));
        k.add(ctx.model.get(ParamId::oscBShape));
        k.add(ctx.model.get(ParamId::oscBPitch));
        k.add(ctx.model.get(ParamId::oscBFine));
        k.add(ctx.model.get(ParamId::oscBRatioMode));
        k.add(ctx.model.get(ParamId::oscBFmAmt));
        k.add(ctx.model.get(ParamId::oscBRingAmt));
        k.add(ctx.model.get(ParamId::oscBFeedback));
        k.add(ctx.model.get(ParamId::strikeMode));
        k.add(ctx.model.get(ParamId::strikeLevel));
        k.add(ctx.model.get(ParamId::strikeTone));
        k.add(ctx.model.get(ParamId::strikeDecay));
        k.add(static_cast<float>(ctx.model.sampleRate()));
        return k.asFloat();
    };
    const auto strikeBurst = std::make_shared<std::vector<float>>();
    g.onPaint = [&ctx, strikeBurst](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const auto shape = static_cast<OscBShape>(played.choice(ParamId::oscBShape));
        const bool ratioMode = played.on(ParamId::oscBRatioMode);
        const double mult = oscBFreqMultiplier(played[ParamId::oscBPitch], played[ParamId::oscBFine], ratioMode);
        const float fm = std::clamp(played[ParamId::oscBFmAmt], 0.0f, 1.0f);
        const float fb = std::clamp(played[ParamId::oscBFeedback], 0.0f, 1.0f);
        const float ring = std::clamp(played[ParamId::oscBRingAmt], 0.0f, 1.0f);
        const float stLvl = std::clamp(played[ParamId::strikeLevel], 0.0f, 1.0f);

        char cap[96];
        std::snprintf(cap, sizeof cap, "RATIO %.2f×  ·  TZ-FM %.0f%%  ·  RING %.0f%%  ·  DRAG FM / FB", mult,
                      static_cast<double>(fm * 100.0f), static_cast<double>(ring * 100.0f));
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;

        hline(canvas, px0, midY, pw, graph.px(1.0f), t.inkA(0.08f));

        // The plot is one cycle of Osc A. Osc B makes `ratio` cycles in it, so it is read finely enough for the
        // highest ratio.
        const double ratio = oscBPerOscA(played);
        {
            constexpr int kModN = 512;
            std::array<float, kModN> wave{};
            sampleOscBDisplayWave(wave, shape, ratio, static_cast<double>(fb));
            float ox = 0.0f, oy = 0.0f;
            canvas.setColor(hba::ui::colour::withAlpha(cyanLight(), 0.72f));
            for (int i = 0; i < kModN; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kModN);
                const float x = px0 + u * pw;
                const float y = midY - std::clamp(wave[static_cast<std::size_t>(i)], -1.1f, 1.1f) * ph * 0.34f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, graph.px(1.5f), true);
                ox = x;
                oy = y;
            }
        }

        // Osc A under Osc B's FM and ring
        {
            constexpr int kN = 128;
            std::array<float, kN> wave{};
            sampleOscDisplayWave(wave, played.wavetableIndex(), played[ParamId::oscAPos],
                                 static_cast<OscModMode>(played.choice(ParamId::oscAModMode)),
                                 played[ParamId::oscAWarp], shape, fm, ring, ratio, fb);
            float ox = 0.0f, oy = 0.0f;
            canvas.setColor(hba::ui::colour::lerpArgb(prismLight(), t.ink, 0.35f));
            for (int i = 0; i < kN; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kN);
                const float x = px0 + u * pw;
                const float y = midY - wave[static_cast<std::size_t>(i)] * ph * 0.40f;
                if (i > 0)
                    canvas.segment(ox, oy, x, y, graph.px(2.0f), true);
                ox = x;
                oy = y;
            }
        }

        // The Strike burst middle C plays at full velocity, from the note's first sample to the end of Strike Decay:
        // its own time axis, across the plot's left third.
        if (stLvl > 0.01f) {
            constexpr int kColumns = 96;
            constexpr float kStrikeWidth = 0.32f;
            constexpr int kStrikeKey = 60;
            const auto mode = static_cast<StrikeMode>(played.choice(ParamId::strikeMode));
            const double sr = ctx.model.sampleRate();
            const double decayMs = std::clamp(static_cast<double>(played[ParamId::strikeDecay]), 5.0, 500.0);
            const int count = std::max(kColumns, static_cast<int>(decayMs * 0.001 * sr));
            strikeBurst->resize(static_cast<std::size_t>(count));
            Engine::measureStrikeBlock(mode, played[ParamId::strikeTone], decayMs,
                                       440.0 * std::exp2((kStrikeKey - 69) / 12.0), sr, strikeBurst->data(), count);

            const float stripW = pw * kStrikeWidth;
            canvas.setColor(hba::ui::colour::withAlpha(goldLight(), 0.30f + 0.60f * stLvl));
            for (int c = 0; c < kColumns; ++c) {
                // Each column runs to the next one's first sample, so the trace has no gaps.
                const int from = c * count / kColumns;
                const int to = std::min(count - 1, (c + 1) * count / kColumns);
                float lo = (*strikeBurst)[static_cast<std::size_t>(from)];
                float hi = lo;
                for (int i = from + 1; i <= to; ++i) {
                    lo = std::min(lo, (*strikeBurst)[static_cast<std::size_t>(i)]);
                    hi = std::max(hi, (*strikeBurst)[static_cast<std::size_t>(i)]);
                }
                const float x = px0 + (static_cast<float>(c) + 0.5f) / static_cast<float>(kColumns) * stripW;
                const float yHi = midY - std::clamp(hi * stLvl, -1.1f, 1.1f) * ph * 0.42f;
                const float yLo = midY - std::clamp(lo * stLvl, -1.1f, 1.1f) * ph * 0.42f;
                canvas.segment(x, yHi, x, std::max(yLo, yHi + graph.px(1.0f)), graph.px(1.3f), true);
            }
            vline(canvas, px0 + stripW, py0 + ph - graph.px(6.0f), graph.px(6.0f), graph.px(1.0f),
                  hba::ui::colour::withAlpha(goldLight(), 0.55f));
            char label[48];
            std::snprintf(label, sizeof label, "STRIKE  %s  0-%.0f MS", midiNoteName(kStrikeKey).c_str(), decayMs);
            caps(canvas, ctx, label, px0, py0 + ph + graph.px(5.0f), graph.px(10.0f), 0.62f, 7.6f, visage::Font::kLeft,
                 stripW, goldLight());
        }
    };

    p.group("Osc B");
    auto& pitchTape = p.valueAt(ParamId::oscBPitch, "PITCH / RATIO", 0, 0);
    p.valueAt(ParamId::oscBFine, "FINE", 1, 0);
    p.valueAt(ParamId::oscBFmAmt, "TZ-FM DEPTH", 0, 1);
    p.valueAt(ParamId::oscBRingAmt, "RING MOD", 1, 1);
    p.valueAt(ParamId::oscBLevel, "OSC B LEVEL", 0, 2);
    p.valueAt(ParamId::oscBFeedback, "FEEDBACK", 1, 2);
    p.group("Strike");
    p.valueAt(ParamId::strikeLevel, "STRIKE LVL", 0, 3);
    p.valueAt(ParamId::strikeTone, "STRIKE TONE", 1, 3);

    p.onTick = [&ctx, &pitchTape, lastMode = -1, lastPitch = -999.0f]() mutable {
        const int ratioOn = flagOf(ctx, ParamId::oscBRatioMode) ? 1 : 0;
        const float pitch = ctx.model.get(ParamId::oscBPitch);
        if (ratioOn == lastMode && std::abs(pitch - lastPitch) < 1.0e-3f)
            return false;
        lastMode = ratioOn;
        lastPitch = pitch;
        if (ratioOn != 0) {
            const double mult = oscBFreqMultiplier(pitch, 0.0, true);
            char lbl[32];
            std::snprintf(lbl, sizeof lbl, "RATIO %.2f×", mult);
            pitchTape.setLabel(lbl);
        } else {
            pitchTape.setLabel("PITCH");
        }
        return true;
    };
    return page;
}

// ============================================================================
// 3. FILTER 1 & DRIVE PAGE (10 Nonlinear Topologies + Inter-Stage ADAA1 Shaper)
// ============================================================================
std::unique_ptr<Page> filter1Page(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "FILTER 1  ·  DRIVE", [&ctx] { return choiceText(ctx, ParamId::filt1Model); });
    Page& p = *page;
    p.setRole("Ten nonlinear filter topologies with audio-rate FM and inter-stage ADAA1 shaper.");
    p.group("Filter");
    p.chooser(ParamId::filt1Model, "FILTER 1 MODEL");
    p.group("Shaper");
    p.wideOnly(p.tokens(ParamId::driveMode, "INTER-STAGE SHAPER", 11.0f, 11.0f)); // the card's buttons choose it
    p.narrowOnly([&ctx] { return makeShaperCard(ctx); }, {112.0f, 170.0f});
    p.toggle(ParamId::filtGainComp, "Quadratic Bass Gain Comp");

    auto& g = p.display();
    p.wideOnly(g); // the stage draws both filters
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    Graph::Handle fh;
    fh.name = "Filter 1 Cutoff · Res";
    fh.x = static_cast<int>(ParamId::filt1Cutoff);
    fh.y = static_cast<int>(ParamId::filt1Res);
    fh.place = [&ctx](bool played) {
        const float cut =
            played ? ctx.model.playedFilters()[ParamId::filt1Cutoff] : ctx.model.restParams()[ParamId::filt1Cutoff];
        const float res =
            played ? ctx.model.played(static_cast<int>(ParamId::filt1Res)) : ctx.model.restParams()[ParamId::filt1Res];
        return visage::Point{kFreqAxis.unit(cut), std::clamp(res, 0.0f, 1.0f)};
    };
    fh.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::filt1Cutoff,
                      ctx.model.throughRoutes(ParamId::filt1Cutoff, static_cast<double>(kFreqAxis.value(u.x))));
        ctx.model.set(ParamId::filt1Res, ctx.model.throughRoutes(ParamId::filt1Res, std::clamp(u.y, 0.0f, 1.0f)));
    };
    g.addHandle(std::move(fh));

    const auto trace = std::make_shared<Trace>();
    const auto restTrace = std::make_shared<Trace>();
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::filt1Model));
        k.add(ctx.model.get(ParamId::filt1Cutoff));
        k.add(ctx.model.get(ParamId::filt1Res));
        k.add(ctx.model.get(ParamId::filt1Shape));
        k.add(ctx.model.get(ParamId::filtGainComp));
        k.add(ctx.model.get(ParamId::driveMode));
        k.add(static_cast<float>(ctx.model.filterRate()));
        k.add(ctx.model.visuals().effectiveF1Hz);
        return k.asFloat();
    };
    g.onPaint = [&ctx, trace, restTrace](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& snap = ctx.model.visuals();
        const Params played = ctx.model.playedFilters();

        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        hba::kit::drawCaption(canvas, graph,
                              upper(choiceText(ctx, ParamId::filt1Model)) + "  ·  " +
                                  upper(choiceText(ctx, ParamId::driveMode)) + " SHAPER");

        if (snap.active) {
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float lvl = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                const float bh = lvl * graph.plotH() * 0.85f;
                const float x0 =
                    graph.plotX() + kFreqAxis.unit(spectrumBinHz(static_cast<float>(b) - 0.5f)) * graph.plotW();
                const float x1 =
                    graph.plotX() + kFreqAxis.unit(spectrumBinHz(static_cast<float>(b) + 0.5f)) * graph.plotW();
                canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.14f + 0.14f * lvl));
                canvas.rectangle(x0, graph.plotY() + graph.plotH() - bh, std::max(1.0f, x1 - x0 - 1.2f), bh);
            }
        }

        constexpr int kN = hba::dsp::kPicturePoints;
        std::array<float, kN> curveDb{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz = static_cast<double>(kFreqAxis.value(u));
            curveDb[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFilter1Db(played, hz)), kFloorDb, kCeilingDb);
        }
        if (snap.active) {
            const Params& rest = ctx.model.restParams();
            std::array<float, kN> rDb{};
            for (int i = 0; i < kN; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
                rDb[static_cast<std::size_t>(i)] = std::clamp(
                    static_cast<float>(ctx.model.probeFilter1Db(rest, static_cast<double>(kFreqAxis.value(u)))),
                    kFloorDb, kCeilingDb);
            }
            restTrace->set(rDb, kFloorDb, kCeilingDb);
            restTrace->draw(canvas, graph, Look::ghost);
        }
        trace->setTint(prismLight());
        trace->set(curveDb, kFloorDb, kCeilingDb);
        trace->draw(canvas, graph, Look::light, 0.0f, 1.0f);
    };

    p.group("Filter");
    p.valueAt(ParamId::filt1Cutoff, "F1 CUTOFF", 0, 0);
    p.valueAt(ParamId::filt1Res, "F1 RES", 1, 0);
    auto& shp1Tape = p.valueAt(ParamId::filt1Shape, "SINE FB", 0, 1);
    shp1Tape.setRelevant([&ctx] { return filterHasShape(filt1ModelAt(choiceOf(ctx, ParamId::filt1Model))); });
    p.valueAt(ParamId::filt1EnvAmt, "F1 ENV AMT", 1, 1);
    p.valueAt(ParamId::filt1FmAmt, "F1 AUDIO FM", 0, 2);
    p.valueAt(ParamId::filt1KeyTrack, "F1 KEY TRK", 1, 2);
    p.group("Shaper");
    p.valueAt(ParamId::driveAmt, "SHAPER DRIVE", 0, 3).setRelevant([&ctx] {
        return choiceOf(ctx, ParamId::driveMode) != 0;
    });
    p.valueAt(ParamId::subLevel, "SUB ANCHOR", 1, 3);

    p.onTick = [&ctx, &shp1Tape, last = -1]() mutable {
        const int m = choiceOf(ctx, ParamId::filt1Model);
        if (m == last)
            return false;
        last = m;
        shp1Tape.setLabel(filterShapeLabel(filt1ModelAt(m)));
        return true;
    };
    return page;
}

// ============================================================================
// 4. FILTER 2 & DUAL ROUTING PAGE (Composite Dual-Filter Response + Sub Anchor)
// ============================================================================
std::unique_ptr<Page> filter2Page(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "FILTER 2  ·  ROUTING", [&ctx] { return choiceText(ctx, ParamId::filt2Model); });
    Page& p = *page;
    p.setRole("Secondary resonant filter in Series, Parallel, Oscillator-Split, or Cross-Feedback.");
    auto f2On = [&ctx] { return filt2ModelAt(choiceOf(ctx, ParamId::filt2Model)) != FilterModel::bypass; };
    p.group("Filter");
    p.chooser(ParamId::filt2Model, "FILTER 2 MODEL");
    p.group("Routing");
    auto& routeTokens = p.tokens(ParamId::filtRouting, "DUAL ROUTING", 11.2f, 12.0f);
    routeTokens.setRelevant(f2On);
    p.toggle(ParamId::filtGainComp, "Quadratic Bass Gain Comp");

    auto& g = p.display();
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    Graph::Handle fh;
    fh.name = "Filter 2 Cutoff · Res";
    fh.x = static_cast<int>(ParamId::filt2Cutoff);
    fh.y = static_cast<int>(ParamId::filt2Res);
    fh.shown = [&ctx] { return filt2ModelAt(choiceOf(ctx, ParamId::filt2Model)) != FilterModel::bypass; };
    fh.place = [&ctx](bool played) {
        const float cut =
            played ? ctx.model.playedFilters()[ParamId::filt2Cutoff] : ctx.model.restParams()[ParamId::filt2Cutoff];
        const float res =
            played ? ctx.model.played(static_cast<int>(ParamId::filt2Res)) : ctx.model.restParams()[ParamId::filt2Res];
        return visage::Point{kFreqAxis.unit(cut), std::clamp(res, 0.0f, 1.0f)};
    };
    fh.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::filt2Cutoff,
                      ctx.model.throughRoutes(ParamId::filt2Cutoff, static_cast<double>(kFreqAxis.value(u.x))));
        ctx.model.set(ParamId::filt2Res, ctx.model.throughRoutes(ParamId::filt2Res, std::clamp(u.y, 0.0f, 1.0f)));
    };
    g.addHandle(std::move(fh));

    const auto trace1 = std::make_shared<Trace>();
    const auto trace2 = std::make_shared<Trace>();
    const auto traceDual = std::make_shared<Trace>();
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::filt1Model));
        k.add(ctx.model.get(ParamId::filt1Cutoff));
        k.add(ctx.model.get(ParamId::filt1Res));
        k.add(ctx.model.get(ParamId::filt1Shape));
        k.add(ctx.model.get(ParamId::filt2Model));
        k.add(ctx.model.get(ParamId::filt2Cutoff));
        k.add(ctx.model.get(ParamId::filt2Res));
        k.add(ctx.model.get(ParamId::filt2Shape));
        k.add(ctx.model.get(ParamId::filtRouting));
        k.add(ctx.model.get(ParamId::filtBalance));
        k.add(ctx.model.get(ParamId::filtGainComp));
        k.add(static_cast<float>(ctx.model.filterRate()));
        k.add(ctx.model.visuals().effectiveF1Hz);
        k.add(ctx.model.visuals().effectiveF2Hz);
        return k.asFloat();
    };
    g.onPaint = [&ctx, trace1, trace2, traceDual](visage::Canvas& canvas, Graph& graph) {
        const Params played = ctx.model.playedFilters();
        const bool f2Active = (filt2ModelAt(played.choice(ParamId::filt2Model)) != FilterModel::bypass);

        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        hba::kit::drawCaption(canvas, graph,
                              f2Active ? (upper(choiceText(ctx, ParamId::filtRouting)) + "  ·  " +
                                          upper(choiceText(ctx, ParamId::filt2Model)))
                                       : std::string("BYPASS  ·  SELECT A FILTER 2 MODEL TO ENGAGE"));

        constexpr int kN = hba::dsp::kPicturePoints;
        std::array<float, kN> d1{}, d2{}, dBoth{};
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const double hz = static_cast<double>(kFreqAxis.value(u));
            d1[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFilter1Db(played, hz)), kFloorDb, kCeilingDb);
            d2[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeFilter2Db(played, hz)), kFloorDb, kCeilingDb);
            dBoth[static_cast<std::size_t>(i)] =
                std::clamp(static_cast<float>(ctx.model.probeDualFilterDb(played, hz)), kFloorDb, kCeilingDb);
        }
        trace1->setTint(prismLight());
        trace1->set(d1, kFloorDb, kCeilingDb);
        trace1->draw(canvas, graph, Look::ghost);
        if (f2Active) {
            trace2->setTint(cyanLight());
            trace2->set(d2, kFloorDb, kCeilingDb);
            trace2->draw(canvas, graph, Look::light, 0.0f, 0.85f);
        }
        traceDual->set(dBoth, kFloorDb, kCeilingDb);
        traceDual->draw(canvas, graph, Look::ink);
    };

    p.wideOnly(g); // the stage draws both filters
    p.group("Filter");
    p.valueAt(ParamId::filt2Cutoff, "F2 CUTOFF", 0, 0).setRelevant(f2On);
    p.valueAt(ParamId::filt2Res, "F2 RES", 1, 0).setRelevant(f2On);
    auto& shp2Tape = p.valueAt(ParamId::filt2Shape, "SHAPE", 0, 1);
    shp2Tape.setRelevant([&ctx] { return filterHasShape(filt2ModelAt(choiceOf(ctx, ParamId::filt2Model))); });
    p.valueAt(ParamId::filt2EnvAmt, "F2 ENV AMT", 1, 1).setRelevant(f2On);
    p.valueAt(ParamId::filt2KeyTrack, "F2 KEY TRK", 0, 2).setRelevant(f2On);
    p.valueAt(ParamId::filtBalance, "F1 / F2 BAL", 1, 2).setRelevant([&ctx, f2On] {
        return f2On() && static_cast<FilterRouting>(choiceOf(ctx, ParamId::filtRouting)) != FilterRouting::series;
    });
    p.group("Routing");
    p.valueAt(ParamId::subLevel, "SUB ANCHOR", 0, 3);
    p.valueAt(ParamId::driveAmt, "SHAPER DRIVE", 1, 3).setRelevant([&ctx] {
        return choiceOf(ctx, ParamId::driveMode) != 0;
    });

    p.onTick = [&ctx, &shp2Tape, last = -1]() mutable {
        const int m = choiceOf(ctx, ParamId::filt2Model);
        if (m == last)
            return false;
        last = m;
        shp2Tape.setLabel(filterShapeLabel(filt2ModelAt(m)));
        return true;
    };
    return page;
}

// ============================================================================
// 5. ENVELOPES & VOICING PAGE (Canonical Voicing + Triple EnvGraph + GlideGraph)
// ============================================================================
std::unique_ptr<Page> envelopesPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "ENVELOPES  ·  VOICING", [&ctx] { return choiceText(ctx, ParamId::voiceMode); });
    Page& p = *page;
    static constexpr std::array<const char*, 3> kEnvelopes{"Amp", kFilterEnvelope, kModEnvelope};
    for (const char* envelope : kEnvelopes)
        p.group(envelope);
    hba::kit::voicingColumn(p, voicing());

    // Three side-by-side interactive ADSR EnvGraphs across kCentreW (488 px = 3 * 156 + 2 * 10)
    auto& ampGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain,
                                               ParamId::ampRelease, [&ctx] { return ctx.model.visuals().ampEnvPeak; });
    auto& fltGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::fltAttack, ParamId::fltDecay, ParamId::fltSustain,
                                               ParamId::fltRelease, [&ctx] { return ctx.model.visuals().fltEnvPeak; });
    auto& modGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::modAttack, ParamId::modDecay, ParamId::modSustain,
                                               ParamId::modRelease, [&ctx] { return ctx.model.visuals().modEnvPeak; });
    p.group(kEnvelopes[0]);
    p.place(ampGraph, kCentreX, 28.0f, 156.0f, 114.0f);
    p.group(kEnvelopes[1]);
    p.place(fltGraph, kCentreX + 166.0f, 28.0f, 156.0f, 114.0f);
    p.group(kEnvelopes[2]);
    p.place(modGraph, kCentreX + 332.0f, 28.0f, 156.0f, 114.0f);

    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 166.0f, kCentreW, 98.0f);
    glide.animate = [&ctx] { return ctx.model.sounding(); };

    // Every stage has a value to read and type: a column an envelope under its name, a row a stage, and beneath the
    // first two what velocity does to them. Fourteen values, so three narrow columns where a page has two.
    constexpr float kColumnW = 88.0f, kColumnPitch = 104.0f, kRowTop = 27.0f, kRowPitch = 50.0f;
    static constexpr std::array<std::array<ParamId, 4>, 3> kStages{{
        {ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain, ParamId::ampRelease},
        {ParamId::fltAttack, ParamId::fltDecay, ParamId::fltSustain, ParamId::fltRelease},
        {ParamId::modAttack, ParamId::modDecay, ParamId::modSustain, ParamId::modRelease},
    }};
    static constexpr std::array<const char*, 4> kStageNames{"ATTACK", "DECAY", "SUSTAIN", "RELEASE"};
    const auto columnX = [](int column) { return hba::kit::kRightX + static_cast<float>(column) * kColumnPitch; };
    const auto rowY = [](int row) { return kRowTop + static_cast<float>(row) * kRowPitch; };
    for (int column = 0; column < 3; ++column) {
        p.group(kEnvelopes[static_cast<std::size_t>(column)]);
        for (int row = 0; row < 4; ++row)
            p.value(kStages[static_cast<std::size_t>(column)][static_cast<std::size_t>(row)],
                    kStageNames[static_cast<std::size_t>(row)], columnX(column), rowY(row), kColumnW);
    }
    p.group(kEnvelopes[0]);
    p.value(ParamId::velToAmp, "VELOCITY", columnX(0), rowY(4), kColumnW);
    p.group(kEnvelopes[1]);
    p.value(ParamId::velToFilt, "VELOCITY", columnX(1), rowY(4), kColumnW);

    p.onDraw = [&p, &ctx, columnX](visage::Canvas& canvas) {
        if (ctx.narrow) // there each envelope's group has its name
            return;
        static constexpr std::array<const char*, 3> kGraphs{"AMP ENVELOPE", "FILTER ENVELOPE", "MOD ENVELOPE"};
        static constexpr std::array<const char*, 3> kColumns{"AMP", "FILTER", "MOD"};
        const std::array<unsigned, 3> tints{0u, prismLight(), cyanLight()};
        for (std::size_t i = 0; i < 3; ++i) {
            const float graphX = p.px(kCentreX + 166.0f * static_cast<float>(i));
            const float columnLeft = p.px(columnX(static_cast<int>(i))), top = p.px(12.0f);
            if (i == 0) {
                caps(canvas, ctx, kGraphs[i], graphX, top, p.px(11.0f), 0.58f, 8.2f);
                caps(canvas, ctx, kColumns[i], columnLeft, top, p.px(11.0f), 0.58f, 8.2f);
            } else {
                caps(canvas, ctx, kGraphs[i], graphX, top, p.px(11.0f), 0.58f, 8.2f, visage::Font::kLeft, 0.0f,
                     tints[i]);
                caps(canvas, ctx, kColumns[i], columnLeft, top, p.px(11.0f), 0.58f, 8.2f, visage::Font::kLeft, 0.0f,
                     tints[i]);
            }
        }
    };
    return page;
}

// ============================================================================
// 6. SPACE & OUTPUT PAGE (Symphonic Ensemble, 6-Stage Phaser, Hadamard Crystal Echo)
// ============================================================================
std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  ·  OUTPUT", [] { return std::string("Crystal Space"); });
    Page& p = *page;
    p.setRole("Three-phase ensemble, 6-stage stereo phaser, and 8-tap Hadamard crystal echo.");
    for (const char* part : {"Echo", "Ensemble", "Phaser", "Output"})
        p.group(part);
    p.group("Echo");
    p.toggle(ParamId::echoSync, "Sync Echo to Tempo");
    auto& divChooser = p.chooser(ParamId::echoDiv, "ECHO DIVISION");
    divChooser.setRelevant([&ctx] { return flagOf(ctx, ParamId::echoSync); });
    p.group("Output");
    p.narrowOnly([&ctx] { return makeBloomCard(ctx); }, {104.0f, 170.0f});
    p.toggle(ParamId::limit, "Output Ceiling Limiter");
    p.toggle(ParamId::touchPlay, "Stage Touch Play");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    {
        Graph::Handle eh;
        eh.name = "Echo Time · Feedback";
        eh.x = static_cast<int>(ParamId::echoTime);
        eh.y = static_cast<int>(ParamId::echoFeedback);
        eh.shown = [&ctx] { return !flagOf(ctx, ParamId::echoSync); };
        eh.place = [&ctx](bool played) {
            const float tm = played ? ctx.model.played(static_cast<int>(ParamId::echoTime))
                                    : ctx.model.restParams()[ParamId::echoTime];
            const float fb = played ? ctx.model.played(static_cast<int>(ParamId::echoFeedback))
                                    : ctx.model.restParams()[ParamId::echoFeedback];
            // On the picture's time axis: the handle stands at the first repeat.
            return visage::Point{std::clamp(tm * 0.001f / kEchoFreeSpanSec, 0.0f, 1.0f),
                                 std::clamp(fb / kEchoFeedbackTop, 0.0f, 1.0f)};
        };
        eh.pick = [&ctx](visage::Point u) {
            const auto& time = spec(ParamId::echoTime);
            ctx.model.set(ParamId::echoTime,
                          ctx.model.throughRoutes(ParamId::echoTime,
                                                  std::clamp(u.x * kEchoFreeSpanSec * 1000.0f, time.min, time.max)));
            ctx.model.set(ParamId::echoFeedback,
                          ctx.model.throughRoutes(ParamId::echoFeedback, u.y * kEchoFeedbackTop));
        };
        g.addHandle(std::move(eh));
    }
    {
        Graph::Handle sh;
        sh.name = "Diffusion · Feedback";
        sh.x = static_cast<int>(ParamId::echoDiffusion);
        sh.y = static_cast<int>(ParamId::echoFeedback);
        sh.shown = [&ctx] { return flagOf(ctx, ParamId::echoSync); };
        sh.place = [&ctx](bool played) {
            const float diff = played ? ctx.model.played(static_cast<int>(ParamId::echoDiffusion))
                                      : ctx.model.restParams()[ParamId::echoDiffusion];
            const float fb = played ? ctx.model.played(static_cast<int>(ParamId::echoFeedback))
                                    : ctx.model.restParams()[ParamId::echoFeedback];
            return visage::Point{std::clamp(diff, 0.0f, 1.0f), std::clamp(fb / kEchoFeedbackTop, 0.0f, 1.0f)};
        };
        sh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::echoDiffusion,
                          ctx.model.throughRoutes(ParamId::echoDiffusion, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::echoFeedback,
                          ctx.model.throughRoutes(ParamId::echoFeedback, u.y * kEchoFeedbackTop));
        };
        g.addHandle(std::move(sh));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::chorusMix));
        k.add(ctx.model.get(ParamId::chorusDepth));
        k.add(ctx.model.get(ParamId::phaserMix));
        k.add(ctx.model.get(ParamId::phaserRate));
        k.add(ctx.model.get(ParamId::echoMix));
        k.add(ctx.model.get(ParamId::echoTime));
        k.add(ctx.model.get(ParamId::echoFeedback));
        k.add(ctx.model.get(ParamId::echoDiffusion));
        k.add(ctx.model.get(ParamId::echoDamp));
        k.add(ctx.model.get(ParamId::echoSync));
        k.add(ctx.model.get(ParamId::echoDiv));
        k.add(static_cast<float>(ctx.model.tempo()));
        return k.asFloat();
    };
    const auto echo = std::make_shared<EchoDisplay>();
    g.animate = [&ctx, echo] { return echo->update(ctx.model.playedParams(), ctx.model.tempo()); };
    g.onPaint = [&ctx, echo](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const float cMix = std::clamp(played[ParamId::chorusMix], 0.0f, 1.0f);
        const float pMix = std::clamp(played[ParamId::phaserMix], 0.0f, 1.0f);
        const float eMix = std::clamp(played[ParamId::echoMix], 0.0f, 1.0f);
        const bool synced = played.on(ParamId::echoSync);
        const int divIdx = played.choice(ParamId::echoDiv);
        const double bpm = ctx.model.tempo();

        char cap[128];
        if (synced) {
            std::snprintf(cap, sizeof cap,
                          "ENS %.0f%%  ·  PHS %.0f%%  ·  ECHO %s %.0f%%  ·  %.0f BPM  ·  DRAG DIFF / FB",
                          static_cast<double>(cMix * 100.0f), static_cast<double>(pMix * 100.0f),
                          upper(choices::echoDiv[static_cast<std::size_t>(divIdx)]).c_str(),
                          static_cast<double>(eMix * 100.0f), bpm);
        } else {
            std::snprintf(cap, sizeof cap, "ENS %.0f%%  ·  PHS %.0f%%  ·  ECHO %.0fms %.0f%%  ·  DRAG TIME / FB",
                          static_cast<double>(cMix * 100.0f), static_cast<double>(pMix * 100.0f),
                          static_cast<double>(played[ParamId::echoTime]), static_cast<double>(eMix * 100.0f));
        }
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        const float midY = py0 + ph * 0.5f;
        const float half = ph * 0.5f;

        const auto [beats, spanSec] = echoAxis(played, bpm);

        // Time along the bottom, level up for the left channel and down for the right.
        const float lines = synced ? static_cast<float>(beats) : kEchoFreeSpanSec / 0.5f;
        for (int i = 0; static_cast<float>(i) < lines + 0.01f; ++i) {
            const float x = px0 + pw * static_cast<float>(i) / lines;
            const bool bar = synced && i % 4 == 0;
            vline(canvas, x, py0, ph, graph.px(0.85f), t.inkA(i == 0 || bar ? 0.10f : 0.05f));
            char b[16];
            if (synced) {
                // Beats are numbered as a ruler numbers them: the click is on 1.
                if (i == beats || (beats > 8 && !bar))
                    continue;
                std::snprintf(b, sizeof b, "%d", i + 1);
                caps(canvas, ctx, b, x + graph.px(3.0f), py0 + ph + graph.px(5.0f), graph.px(10.0f), 0.34f, 7.6f,
                     visage::Font::kLeft, graph.px(24.0f));
            } else {
                std::snprintf(b, sizeof b, "%.1f S", 0.5 * i);
                caps(canvas, ctx, b, x - graph.px(16.0f), py0 + ph + graph.px(5.0f), graph.px(10.0f), 0.34f, 7.6f,
                     visage::Font::kCenter, graph.px(32.0f));
            }
        }
        for (const float db : {0.0f, -20.0f, -40.0f}) {
            const float rise = (db - kEchoFloorDb) / -kEchoFloorDb * half;
            for (const float y : {midY - rise, midY + rise}) {
                hline(canvas, px0, y, pw, graph.px(0.8f), t.inkA(0.05f));
                char b[16];
                std::snprintf(b, sizeof b, "%.0f", static_cast<double>(db));
                caps(canvas, ctx, b, px0 - graph.px(30.0f), y - graph.px(4.5f), graph.px(9.0f), 0.34f, 7.4f,
                     visage::Font::kRight, graph.px(24.0f));
            }
        }
        hline(canvas, px0, midY, pw, graph.px(1.0f), t.inkA(0.12f));
        caps(canvas, ctx, "L", px0 + graph.px(4.0f), py0 + graph.px(3.0f), graph.px(9.0f), 0.62f, 7.4f,
             visage::Font::kLeft, graph.px(12.0f), prismLight());
        caps(canvas, ctx, "R", px0 + graph.px(4.0f), py0 + ph - graph.px(12.0f), graph.px(9.0f), 0.62f, 7.4f,
             visage::Font::kLeft, graph.px(12.0f), cyanLight());

        // What comes back of a click, as loud as the mix plays it: each column the echo's energy in its time.
        if (eMix > 0.0f && echo->picture && echo->picture->seconds == spanSec) {
            const float mixDb = 20.0f * std::log10(eMix);
            const float colW = pw / static_cast<float>(EchoPicture::kColumns);
            const auto bars = [&](const std::array<float, EchoPicture::kColumns>& db, unsigned colour, float dir) {
                for (int c = 0; c < EchoPicture::kColumns; ++c) {
                    const float level = (db[static_cast<std::size_t>(c)] + mixDb - kEchoFloorDb) / -kEchoFloorDb;
                    if (level <= 0.0f)
                        continue;
                    const float h = std::min(level, 1.0f) * half;
                    canvas.setColor(hba::ui::colour::withAlpha(colour, 0.35f + 0.60f * std::min(level, 1.0f)));
                    canvas.rectangle(px0 + static_cast<float>(c) * colW, dir < 0.0f ? midY - h : midY,
                                     std::max(1.0f, colW - graph.px(0.5f)), h);
                }
            };
            bars(echo->picture->leftDb, prismLight(), -1.0f);
            bars(echo->picture->rightDb, cyanLight(), +1.0f);
        }
    };

    // 5 clean compact Space & Output detail tapes right beneath the Space Graph (across kCentreW = 488 px)
    constexpr float kSubW = 91.0f;
    constexpr float kSubPitch = 99.2f;
    constexpr float kSubY = 214.0f;
    p.group("Ensemble");
    p.value(ParamId::chorusRate, "ENS RATE", kCentreX, kSubY, kSubW);
    p.group("Phaser");
    p.value(ParamId::phaserFeedback, "PHS FB", kCentreX + kSubPitch, kSubY, kSubW);
    p.group("Echo");
    p.value(ParamId::echoDiffusion, "DIFFUSE", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::echoDamp, "DAMP", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);
    p.group("Output");
    p.value(ParamId::ceiling, "CEILING", kCentreX + 4.0f * kSubPitch, kSubY, kSubW).setRelevant([&ctx] {
        return flagOf(ctx, ParamId::limit);
    });

    p.group("Ensemble");
    p.valueAt(ParamId::chorusMix, "ENSEMBLE", 0, 0);
    p.valueAt(ParamId::chorusDepth, "ENS DEPTH", 1, 0);
    p.group("Phaser");
    p.valueAt(ParamId::phaserMix, "PHASER", 0, 1);
    p.valueAt(ParamId::phaserRate, "PHASER RATE", 1, 1);
    p.group("Echo");
    p.valueAt(ParamId::echoMix, "ECHO MIX", 0, 2);
    auto& echoTimeTape = p.valueAt(ParamId::echoTime, "ECHO TIME", 1, 2);
    echoTimeTape.setRelevant([&ctx] { return !flagOf(ctx, ParamId::echoSync); });
    p.valueAt(ParamId::echoFeedback, "ECHO FB", 0, 3);
    p.group("Output");
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

// ============================================================================
// 7. SHARED MOTION MODULATOR & MATRIX PAGES
// ============================================================================
void motionTabs(Context& ctx, hba::kit::Page& page) {
    page.setTabs(
        {"M1", "M2", "M3", "M4", "MATRIX"}, [&ctx] { return std::clamp(ctx.motionTab, 0, kMatrixTab); },
        [&ctx](int tab) { ctx.setMotion(tab); });
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  ·  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
    });
    Page& p = *page;
    motionTabs(ctx, p);
    for (const char* part : {"Time", "Shape", "Mode"})
        p.group(part);
    p.toggle(field(ModField::on), "On");
    p.group("Shape");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.group("Mode");
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");

    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (kLeftW - 16.0f) * 0.5f;
        const float y = p.rowAfter(p.px(22.0f));
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };
    p.narrowRow({&follow, &ratio}, 22.0f);

    hba::kit::MotionValues values;
    values.length = static_cast<int>(field(ModField::rate));
    values.hz = static_cast<int>(field(ModField::hz));
    values.feel = static_cast<int>(field(ModField::feel));
    values.speed = static_cast<int>(field(ModField::speed));
    values.phase = static_cast<int>(field(ModField::phase));
    values.swing = static_cast<int>(field(ModField::swing));
    values.sustain = static_cast<int>(field(ModField::sustain));
    values.depth = static_cast<int>(field(ModField::depth));
    hba::kit::addMotionValues(p, mod, values);
    hba::kit::addMotion(p, mod);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(oscAPage(ctx));
        addPage(oscBPage(ctx));
        addPage(filter1Page(ctx));
        addPage(filter2Page(ctx));
        addPage(envelopesPage(ctx));
        addPage(spacePage(ctx));
        for (int m = 0; m < kModCount; ++m)
            addPage(modPage(ctx, m));
        addPage(hba::kit::makeMatrixPage(ctx, static_cast<int>(ParamId::motion),
                                         [&ctx](hba::kit::Page& page) { motionTabs(ctx, page); }));
        addPage(hba::kit::makeResponsesPage(ctx));
        addPage(makeLibrary(ctx));
        showInitialPage();
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        if (!context_.narrow) // there it reaches only as far as the leaf open
            hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    std::size_t wanted() const override {
        switch (context_.focus) {
        case Focus::motion:
            return static_cast<std::size_t>(kStationCount + std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pageCount() - 1;
        default:
            return static_cast<std::size_t>(context_.focus);
        }
    }
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace hl::ui
