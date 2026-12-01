// The deck: the focused station's controls, each modulator's page, the matrix and the library. A
// station's page is its picture: a display of what the module does that you play directly (the kit's
// Graph), with its values beside it, compact, for reading and typing. Choices sit on the left.
#include "graph_curves.h"
#include "panels.h"

#include "tf/beat_lock.h"
#include "tf/feel.h"
#include "tf/staging.h"
#include "tf/sub_law.h"
#include "tf/vowels.h"

#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <hba/ui/accessible_controls.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace tf::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::GridLine;
using hba::kit::handle;
using hba::kit::handleX;
using hba::kit::handleY;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::kRightW;
using hba::kit::kRightX;
using hba::kit::kValueGap;
using hba::kit::kValuePitch;
using hba::kit::kValueTop;
using hba::kit::kValueW;
using hba::kit::Tape;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

constexpr float kTwoPi = 6.2831853f;

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }
int choiceIndex(Context& ctx, ParamId id) { return static_cast<int>(std::lround(ctx.model.get(id))); }

// Every control a modulation destination can light shows where the routes are playing it right now.
Tape& live(Tape& tape, Context& ctx, ParamId id) {
    if (modDestFor(id))
        tape.setLive([&ctx, id] { return ctx.model.effective(id); });
    return tape;
}

// What a parameter is doing now: as played while a note sounds, as set otherwise.
float playedOr(Context& ctx, ParamId id, bool played) { return played ? ctx.model.effective(id) : ctx.model.get(id); }
bool moved(Context& ctx, ParamId id) {
    return ctx.model.sounding() && std::abs(ctx.model.effective(id) - ctx.model.get(id)) > 1.0e-4f;
}

// Where the engine runs and the note it is playing (F1 before any), for the pictures drawn in Hz.
EngineRate rateOf(Context& ctx) {
    const auto& v = ctx.model.visuals();
    return engineRate(v.hz, v.sampleRate, v.oversampling);
}
// The sub's peak per unit of Sub level as the output plays it: Warmth's harmonics through the low-pass at the
// split, at Fit (tf::subAtOutput), for the room Limit makes for it.
float subPeakPerLevel(Context& ctx, bool played) {
    const auto& v = ctx.model.visuals();
    const double f0 = v.hz > 0.0f ? static_cast<double>(v.hz) : 43.65;
    const double split = subSplitHz(static_cast<double>(playedOr(ctx, ParamId::subSplit, played)), f0);
    const auto s = subAtOutput(static_cast<double>(playedOr(ctx, ParamId::subWarmth, played)),
                               static_cast<double>(playedOr(ctx, ParamId::fit, played)), f0, split, v.sampleRate);
    double peak = 0.0;
    for (int i = 0; i < 128; ++i)
        peak = std::max(peak, std::abs(s.at(static_cast<double>(i) / 128.0)));
    return static_cast<float>(peak);
}

// A number that changes with it, for a picture's watch.
float rateKey(Context& ctx) {
    const auto& v = ctx.model.visuals();
    return v.hz * 0.017f + static_cast<float>(v.sampleRate) * 1.0e-4f + static_cast<float>(v.oversampling) * 0.37f;
}
visage::Point inPlot(float x, float y) { return {std::clamp(x, 0.0f, 1.0f), std::clamp(y, 0.0f, 1.0f)}; }

// What a drag of a handle placed on a curve has done so far. The kit asks every Settler to let go of a
// parameter just before a press takes hold of it, which is where a drag starts: from the handle (the pointer
// was over it, so the kit had lit its first parameter), or from wherever the press was (a press away from
// every handle brings the nearest to the pointer). A handle at
// the plot's edge (a level past it, a cutoff held at 0.45 fo) is drawn where it can be, so each axis sets
// its parameter only once the pointer has moved along it: a sideways drag never rewrites the height's
// parameter, nor an upward one the position's. A parameter with no height of its own on the curve moves
// by the pointer's travel instead.
class HandleDrag final : public hba::kit::Context::Settler {
  public:
    // `param` is the handle's height's parameter, `across` its position's.
    HandleDrag(Context& context, Graph& graph, ParamId across, ParamId param, std::function<visage::Point()> handle)
        : ctx_(context), graph_(graph), across_param_(static_cast<int>(across)), param_(static_cast<int>(param)),
          handle_(std::move(handle)) {
        ctx_.settlers.push_back(this);
    }
    ~HandleDrag() override { std::erase(ctx_.settlers, static_cast<hba::kit::Context::Settler*>(this)); }
    HandleDrag(const HandleDrag&) = delete;
    HandleDrag& operator=(const HandleDrag&) = delete;

    void settle(int id) override {
        if (id != param_)
            return;
        start_ = handle_();
        lastY_ = start_.y;
        fresh_ = true;
        onHandle_ = ctx_.hoverParam == across_param_;
        across_ = up_ = false;
    }
    // Whether the pointer at `u` (plot units) has moved across, or up or down, since the press.
    bool across(visage::Point u) {
        across_ = across_ || std::abs(u.x - start_.x) > 1.0e-4f;
        return across_;
    }
    bool up(visage::Point u) {
        up_ = up_ || std::abs(u.y - start_.y) > 1.0e-4f;
        return up_;
    }
    // How far the pointer has gone up since the last call, in plot heights; a press away from the handle
    // moves nothing.
    float travel(visage::Point u) {
        if (fresh_) {
            fresh_ = false;
            if (!onHandle_ &&
                std::hypot((u.x - start_.x) * graph_.plotW(), (u.y - start_.y) * graph_.plotH()) > graph_.px(16.0f))
                lastY_ = u.y;
        }
        const float d = u.y - lastY_;
        lastY_ = u.y;
        return d;
    }

  private:
    Context& ctx_;
    Graph& graph_;
    int across_param_, param_;
    std::function<visage::Point()> handle_;
    visage::Point start_{};
    float lastY_ = 0.0f;
    bool fresh_ = false, onHandle_ = false, across_ = false, up_ = false;
};

// A parameter mapped onto an axis, for a handle.
std::function<float(float)> unitOn(Axis axis) {
    return [axis](float v) { return axis.unit(v); };
}
std::function<float(float)> valueOn(Axis axis) {
    return [axis](float u) { return axis.value(u); };
}

// Harmonics of the note, for a plot whose x axis is in harmonics: 1, 2, 4, 8 ...
std::vector<GridLine> harmonicLines(float lo, float hi, bool everyHarmonic = false) {
    std::vector<GridLine> out;
    for (int h = 1; static_cast<float>(h) <= hi * 1.001f; ++h) {
        const bool power = (h & (h - 1)) == 0;
        if (static_cast<float>(h) < lo * 0.999f || (!power && (!everyHarmonic || h > 16)))
            continue;
        out.push_back({static_cast<float>(h), power ? "\xc3\x97" + std::to_string(h) : std::string(), power});
    }
    return out;
}

// The output spectrum (dBFS, log-spaced 20 Hz..20 kHz) read at a frequency.
float spectrumAt(const Visuals& v, float hz) {
    if (hz <= 20.0f || hz >= 20000.0f)
        return -120.0f;
    const float pos = std::log(hz / 20.0f) / std::log(1000.0f) * static_cast<float>(Visuals::kSpectrumBands - 1);
    const auto i = static_cast<std::size_t>(pos);
    const std::size_t j = std::min(i + 1, static_cast<std::size_t>(Visuals::kSpectrumBands - 1));
    return lerp(v.spectrumDb[i], v.spectrumDb[j], pos - static_cast<float>(i));
}

// The output's spectrum behind a plot whose x axis is `axis` (in Hz, or in harmonics of the note when
// `f0` is given), as a faint shade from -84 dB up.
void drawSpectrum(visage::Canvas& canvas, Graph& g, Trace& trace, const Visuals& v, const Axis& axis, float f0 = 0.0f) {
    if (!v.gate || (f0 <= 0.0f && axis.max < 30.0f))
        return;
    std::array<float, 192> db{};
    for (std::size_t i = 0; i < db.size(); ++i) {
        const float x = axis.value(static_cast<float>(i) / static_cast<float>(db.size() - 1));
        db[i] = spectrumAt(v, f0 > 0.0f ? x * f0 : x);
    }
    trace.set(db, -84.0f, 0.0f);
    trace.draw(canvas, g, Look::shade, 0.0f);
}

// ---------------------------------------------------------------------------------------------
// Play: the voicing every HBA instrument offers in the same words (the kit's), the glide and the note's
// onset drawn, and the amp envelope. Punch throws the pitch up and lets it fall back over Punch time; a softer
// note throws it less far (the dashed line is the softest).

std::unique_ptr<Page> playPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PLAY", [&ctx] { return choiceOf(ctx, ParamId::playMode); });
    Page& p = *page;
    hba::kit::voicingColumn(p, voicing());
    // The envelope zone sets the page's layout hook, so it goes first and the rest chain onto it.
    hba::kit::envelopeZone(
        p, "AMP", ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain, ParamId::ampRelease, [] { return 0.0f; },
        40.0f, 150.0f);
    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, kPlotTop, 236.0f, 122.0f);
    glide.animate = [&ctx] { return ctx.model.sounding(); };

    constexpr float kSpanMs = 200.0f;
    const Axis time{0.0f, kSpanMs}, pitch{0.0f, 24.0f};
    auto& g = p.display(kCentreX + 252.0f, kPlotTop, 236.0f, 122.0f);
    g.setInsets(10.0f, 20.0f, 10.0f, 16.0f);
    auto punchAt = std::make_shared<Trace>(), soft = std::make_shared<Trace>();
    g.onPaint = [&ctx, time, pitch, punchAt, soft](visage::Canvas& canvas, Graph& graph) {
        hba::kit::drawCaption(canvas, graph, "PITCH PUNCH");
        hba::kit::drawGrid(canvas, graph, time, {{0.0f, "0", true}, {50.0f, "50"}, {100.0f, "100 ms"}, {150.0f, "150"}},
                           pitch, {{0.0f, {}, true}, {12.0f, "+12 st"}, {24.0f, "+24"}});
        const float amount = ctx.model.get(ParamId::punchAmt), ms = ctx.model.get(ParamId::punchMs);
        std::array<float, 160> hard{}, light{};
        for (std::size_t i = 0; i < hard.size(); ++i) {
            const float t = kSpanMs * static_cast<float>(i) / static_cast<float>(hard.size() - 1);
            const float fall = std::exp(-4.605170186f * t / std::max(2.0f, ms));
            hard[i] = amount * fall;
            light[i] = amount * 0.4f * fall;
        }
        soft->set(light, pitch.min, pitch.max);
        soft->draw(canvas, graph, Look::ghost);
        punchAt->set(hard, pitch.min, pitch.max);
        punchAt->draw(canvas, graph, Look::light, 0.0f);
    };
    auto amount = handleY(ctx.model, "Punch", ParamId::punchAmt);
    amount.fixedX = 0.0f;
    amount.yUnit = unitOn(pitch);
    amount.yValue = valueOn(pitch);
    g.addHandle(std::move(amount));
    auto fall = handleX(ctx.model, "Punch time", ParamId::punchMs);
    fall.fixedY = 0.0f;
    fall.xUnit = unitOn(time);
    fall.xValue = valueOn(time);
    g.addHandle(std::move(fall));

    p.value(ParamId::punchAmt, "PUNCH", kCentreX, 150.0f, 150.0f);
    p.value(ParamId::punchMs, "PUNCH TIME", kCentreX + 169.0f, 150.0f, 150.0f);
    p.value(ParamId::glide, "GLIDE", kCentreX + 338.0f, 150.0f, 150.0f);
    p.value(ParamId::beat, "BEAT", kCentreX, 210.0f, 150.0f);
    p.value(ParamId::ampVelocity, "VELOCITY", kCentreX + 169.0f, 210.0f, 150.0f);
    auto& lock = p.own<hba::kit::Toggle>(ctx, ParamId::beatLock, "Beat lock");
    p.place(lock, kCentreX + 338.0f, 224.0f, 150.0f, 20.0f);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Voices: one cycle of the master as each Reese voice plays it — its model bent by Shape, at its
// ratio and phase, phase-modulated by the master — with the stack fanned out behind it. Drag a wave
// sideways for its phase, up or down for its shape.

void voiceDisplay(Page& p, Context& ctx, float x, bool b) {
    const ParamId model = b ? ParamId::bModel : ParamId::aModel, shape = b ? ParamId::bShape : ParamId::aShape;
    const ParamId ratio = b ? ParamId::bRatio : ParamId::aRatio, phase = b ? ParamId::bPhase : ParamId::aPhase;
    const ParamId pm = b ? ParamId::bPm : ParamId::aPm, detune = b ? ParamId::bDetune : ParamId::aDetune;
    auto& g = p.display(x, kPlotTop, 236.0f, 190.0f);
    g.setInsets(10.0f, 20.0f, 10.0f, 8.0f);
    p.value(shape, b ? "B SHAPE" : "A SHAPE", x, 212.0f, 110.0f);
    p.value(phase, b ? "B PHASE" : "A PHASE", x + 126.0f, 212.0f, 110.0f);
    const auto traces = std::make_shared<std::array<Trace, 8>>();
    g.onPaint = [&ctx, b, model, shape, ratio, phase, pm, detune, traces](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const bool played = graph.sounding();
        hba::kit::drawCaption(canvas, graph, std::string(b ? "B  \xc2\xb7  " : "A  \xc2\xb7  ") + choiceOf(ctx, model));
        // What this voice plays against f0 x its ratio: Detune x Beat in cents, or under Beat lock the
        // division and its share of the beat in Hz.
        char cents[40];
        const auto& vis = ctx.model.visuals();
        const double beat = static_cast<double>(playedOr(ctx, ParamId::beat, played));
        if (ctx.model.get(ParamId::beatLock) >= 0.5f) {
            const auto shares = beatLockShares(static_cast<double>(playedOr(ctx, ParamId::aDetune, played)),
                                               static_cast<double>(playedOr(ctx, ParamId::bDetune, played)));
            const double hz = beatLockHz(vis.bpm, beat) * (b ? shares.b : shares.a);
            std::snprintf(cents, sizeof cents, "%s  %+.2f Hz",
                          std::string(choices::beatLock[static_cast<std::size_t>(beatLockDivision(beat))]).c_str(), hz);
        } else {
            std::snprintf(
                cents, sizeof cents, "%+.1f ct",
                static_cast<double>(feel::detuneCents(playedOr(ctx, detune, played), static_cast<float>(beat))));
        }
        text(canvas, ctx, cents, graph.width() - graph.px(110.0f), graph.px(0.0f), graph.px(110.0f), graph.px(13.0f),
             10.0f, 0.5f, Weight::regular, visage::Font::kRight);
        const float line = std::max(1.0f, graph.px(0.8f));
        hline(canvas, graph.plotX(), graph.toY(0.5f), graph.plotW(), line, t.inkA(0.12f));
        for (int k = 1; k < 4; ++k)
            vline(canvas, graph.toX(static_cast<float>(k) / 4.0f), graph.plotY(), graph.plotH(), line,
                  t.inkA(k == 2 ? 0.08f : 0.04f));

        const auto type = static_cast<VoiceModel>(std::clamp(choiceIndex(ctx, model), 0, 3));
        const float index = feel::pmIndex(playedOr(ctx, pm, played), playedOr(ctx, ParamId::coupling, played));
        const float r = playedOr(ctx, ratio, played), ph = playedOr(ctx, phase, played);
        const float sh = playedOr(ctx, shape, played);
        // The stack: the side voices drift apart from the centre by Spread.
        const int stack = std::clamp(choiceIndex(ctx, ParamId::stack), 0, 6) + 1;
        const float spread = ctx.model.get(ParamId::spread);
        for (int j = stack - 1; j >= 1; --j) {
            const float side = (j % 2 == 1 ? 1.0f : -1.0f) * static_cast<float>((j + 1) / 2);
            const auto wave = voicePeriod(type, r, ph + side * 34.0f * spread, index, sh);
            auto& tr = (*traces)[static_cast<std::size_t>(j)];
            tr.set(wave, -1.2f, 1.2f);
            tr.draw(canvas, graph, Look::ghost, -1.0f, 0.55f);
        }
        if (played && (moved(ctx, shape) || moved(ctx, phase) || moved(ctx, ratio))) {
            auto& rest = (*traces)[7];
            rest.set(voicePeriod(type, ctx.model.get(ratio), ctx.model.get(phase),
                                 feel::pmIndex(ctx.model.get(pm), ctx.model.get(ParamId::coupling)),
                                 ctx.model.get(shape)),
                     -1.2f, 1.2f);
            rest.draw(canvas, graph, Look::ghost);
        }
        auto& main = (*traces)[0];
        main.set(voicePeriod(type, r, ph, index, sh), -1.2f, 1.2f);
        main.draw(canvas, graph, Look::light, 0.5f);
    };
    g.watch = [&ctx, model, ratio, pm] {
        return ctx.model.get(model) * 3.0f + ctx.model.get(ratio) * 5.0f + ctx.model.get(pm) * 7.0f +
               ctx.model.get(ParamId::coupling) * 11.0f + ctx.model.get(ParamId::stack) * 13.0f +
               ctx.model.get(ParamId::spread) * 17.0f + ctx.model.get(ParamId::aDetune) * 0.19f +
               ctx.model.get(ParamId::bDetune) * 0.23f + ctx.model.get(ParamId::beat) * 23.0f +
               ctx.model.get(ParamId::beatLock) * 29.0f + static_cast<float>(ctx.model.visuals().bpm) * 0.031f;
    };
    // It draws the played shape, PM, phase and detune: follow them while a note sounds.
    g.animate = [&ctx] { return ctx.model.visuals().gate; };
    g.addHandle(handle(ctx.model, b ? "B" : "A", phase, shape));
}

std::unique_ptr<Page> voicesPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "VOICES", [&ctx] {
        const std::string a = choiceOf(ctx, ParamId::aModel), b = choiceOf(ctx, ParamId::bModel);
        return a == b ? a + " reese" : a + " + " + b;
    });
    Page& p = *page;
    p.tokens(ParamId::aModel, "A", 11.5f, 12.0f);
    p.tokens(ParamId::bModel, "B", 11.5f, 12.0f);
    p.tokens(ParamId::stack, "STACK", 11.0f, 10.0f);
    p.toggle(ParamId::phaseReset, "Restart the phase on each note");
    voiceDisplay(p, ctx, kCentreX, false);
    voiceDisplay(p, ctx, kCentreX + 252.0f, true);
    p.valueAt(ParamId::coupling, "COUPLING", 0, 0);
    p.valueAt(ParamId::spread, "SPREAD", 1, 0);
    p.valueAt(ParamId::aDetune, "A DETUNE", 0, 1);
    p.valueAt(ParamId::bDetune, "B DETUNE", 1, 1);
    p.valueAt(ParamId::aPm, "A PM", 0, 2);
    p.valueAt(ParamId::bPm, "B PM", 1, 2);
    p.valueAt(ParamId::aRatio, "A RATIO", 0, 3);
    p.valueAt(ParamId::bRatio, "B RATIO", 1, 3);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Tract: the formant response as played, in dB re the tract's input at the Tract amount it is mixed in at
// (its small-signal response, at the rate the engine runs it), between the two vowels it morphs across (the
// faint curves), and the vowels on the chart a phonetician draws them on: front to back across, close to
// open down.

std::unique_ptr<Page> tractPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "TRACT", [&ctx] {
        return choiceOf(ctx, ParamId::vowelA) + " \xe2\x86\x92 " + choiceOf(ctx, ParamId::vowelB);
    });
    Page& p = *page;
    p.tokens(ParamId::vowelA, "FROM");
    p.tokens(ParamId::vowelB, "TO");
    p.tokens(ParamId::tractPos, "PLACE");

    const Axis hz{kTractLowHz, kTractHighHz, true}, level{kTractFloorDb, kTractCeilingDb};
    // The tract as played (or as set), at `morph` (below 0: Morph as played or set too).
    const auto settings = [&ctx](bool played, float morph = -1.0f) {
        TractSettings s;
        s.vowelA = choiceIndex(ctx, ParamId::vowelA);
        s.vowelB = choiceIndex(ctx, ParamId::vowelB);
        s.morph = morph >= 0.0f ? morph : playedOr(ctx, ParamId::morph, played);
        s.shift = playedOr(ctx, ParamId::tractShift, played);
        s.q = playedOr(ctx, ParamId::tractQ, played);
        s.amount = playedOr(ctx, ParamId::tract, played);
        return s;
    };
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, kPlotH);
    g.setInsets(10.0f, 20.0f, 10.0f, 18.0f);
    const auto traces = std::make_shared<std::array<Trace, 4>>();
    g.onPaint = [&ctx, hz, level, traces, settings](visage::Canvas& canvas, Graph& graph) {
        const bool played = graph.sounding();
        hba::kit::drawCaption(canvas, graph, "FORMANTS");
        hba::kit::drawGrid(canvas, graph, hz, hba::kit::frequencyLines(hz.min, hz.max), level,
                           {{0.0f, "0 dB", true}, {-24.0f, "-24"}, {12.0f, "+12"}});
        const auto rate = rateOf(ctx);
        (*traces)[0].set(formantResponse(settings(played, 0.0f), rate), level.min, level.max);
        (*traces)[0].draw(canvas, graph, Look::ghost, -1.0f, 0.7f);
        (*traces)[1].set(formantResponse(settings(played, 1.0f), rate), level.min, level.max);
        (*traces)[1].draw(canvas, graph, Look::ghost, -1.0f, 0.7f);
        (*traces)[2].set(formantResponse(settings(played), rate), level.min, level.max);
        (*traces)[2].draw(canvas, graph, Look::light, level.unit(0.0f));
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::vowelA) * 3.0f + ctx.model.get(ParamId::vowelB) * 5.0f +
               ctx.model.get(ParamId::morph) * 7.0f + ctx.model.get(ParamId::tract) * 11.0f + rateKey(ctx);
    };
    g.animate = [&ctx] { return ctx.model.visuals().gate; };
    // The handle rides the first formant's peak on the curve: sideways shifts every formant, up and down
    // narrows them (Q).
    auto h = handle(ctx.model, "Formants", ParamId::tractShift, ParamId::tractQ);
    h.follow = false;
    h.place = [&ctx, hz, level, settings](bool played) {
        const auto s = settings(played && ctx.model.sounding());
        const auto rate = rateOf(ctx);
        return inPlot(hz.unit(formantF1Hz(s, rate)), level.unit(formantF1Db(s, rate)));
    };
    g.addHandle(std::move(h));

    // The vowel chart: F2 across (front on the left), F1 down (open at the bottom), log-spaced.
    const Axis f2{2400.0f, 550.0f, true}, f1{900.0f, 220.0f, true};
    const auto at = [f1, f2](int vowel) {
        const auto& v = kVowels[static_cast<std::size_t>(std::clamp(vowel, 0, 5))];
        return visage::Point{f2.unit(v.hz[1]), f1.unit(v.hz[0])};
    };
    auto& chart = p.display(kRightX, kPlotTop, kRightW, 120.0f);
    chart.setInsets(14.0f, 20.0f, 14.0f, 6.0f);
    chart.onPaint = [&ctx, at](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        hba::kit::drawCaption(canvas, graph, "VOWELS");
        const float line = std::max(1.0f, graph.px(0.8f));
        canvas.setColor(t.inkA(0.12f));
        canvas.roundedRectangleBorder(graph.plotX() - graph.px(8.0f), graph.plotY() - graph.px(4.0f),
                                      graph.plotW() + graph.px(16.0f), graph.plotH() + graph.px(8.0f), graph.px(6.0f),
                                      line);
        const int a = choiceIndex(ctx, ParamId::vowelA), b = choiceIndex(ctx, ParamId::vowelB);
        const visage::Point pa = at(a), pb = at(b);
        canvas.setColor(t.accentA(0.45f));
        canvas.segment(graph.toX(pa.x), graph.toY(pa.y), graph.toX(pb.x), graph.toY(pb.y), graph.px(1.2f), true);
        for (int v = 0; v < 6; ++v) {
            const visage::Point u = at(v);
            const bool end = v == a || v == b;
            const float vx = graph.toX(u.x), vy = graph.toY(u.y);
            canvas.setColor(end ? t.inkA(0.9f) : t.inkA(0.3f));
            canvas.circle(vx - graph.px(2.0f), vy - graph.px(2.0f), graph.px(4.0f));
            text(canvas, ctx, std::string(choices::vowel[static_cast<std::size_t>(v)]), vx + graph.px(5.0f),
                 vy - graph.px(15.0f), graph.px(30.0f), graph.px(14.0f), 12.0f, end ? 0.95f : 0.4f, Weight::medium);
        }
    };
    chart.watch = [&ctx] { return ctx.model.get(ParamId::vowelA) * 3.0f + ctx.model.get(ParamId::vowelB) * 5.0f; };
    // Morph rides the line from one vowel to the other; drag it anywhere and it finds the nearest point.
    Graph::Handle morph;
    morph.name = "Morph";
    morph.x = static_cast<int>(ParamId::morph);
    morph.liveX = [&ctx] { return ctx.model.effective(ParamId::morph); };
    morph.place = [&ctx, at](bool played) {
        const visage::Point pa = at(choiceIndex(ctx, ParamId::vowelA)), pb = at(choiceIndex(ctx, ParamId::vowelB));
        const float m = std::clamp(playedOr(ctx, ParamId::morph, played && ctx.model.sounding()), 0.0f, 1.0f);
        return visage::Point{lerp(pa.x, pb.x, m), lerp(pa.y, pb.y, m)};
    };
    morph.pick = [&ctx, at](visage::Point u) {
        const visage::Point pa = at(choiceIndex(ctx, ParamId::vowelA)), pb = at(choiceIndex(ctx, ParamId::vowelB));
        const float dx = pb.x - pa.x, dy = pb.y - pa.y, len = dx * dx + dy * dy;
        const float m = len < 1.0e-6f ? 0.0f : ((u.x - pa.x) * dx + (u.y - pa.y) * dy) / len;
        ctx.model.set(ParamId::morph, std::clamp(m, 0.0f, 1.0f));
    };
    chart.addHandle(std::move(morph));

    p.value(ParamId::tract, "TRACT", kRightX, 150.0f);
    p.value(ParamId::morph, "MORPH", kRightX + kValueW + kValueGap, 150.0f);
    p.value(ParamId::tractShift, "SHIFT", kRightX, 210.0f);
    p.value(ParamId::tractQ, "Q", kRightX + kValueW + kValueGap, 210.0f);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Fold: the shaper's transfer (input across, output up), and what it does to one cycle of a sine at the
// note, at the Warp it is mixed in at, after the fold's DC blocker. Drag the transfer sideways for Drive, up
// or down for Asym.

std::unique_ptr<Page> foldPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FOLD", [&ctx] { return choiceOf(ctx, ParamId::foldType); });
    Page& p = *page;
    p.chooser(ParamId::foldType, "TYPE");
    p.tokens(ParamId::fbTime, "FEEDBACK", 11.0f, 10.0f);

    constexpr float kExtent = 1.08f;
    const Axis io{-1.2f, 1.2f};
    const auto transfer = [&ctx](bool played) {
        const auto type = static_cast<FoldType>(std::clamp(choiceIndex(ctx, ParamId::foldType), 0, 10));
        return foldTransfer(type, playedOr(ctx, ParamId::drive, played), playedOr(ctx, ParamId::asym, played), kExtent);
    };
    auto& g = p.display(kCentreX, kPlotTop, 236.0f, kPlotH);
    g.setInsets(10.0f, 20.0f, 10.0f, 10.0f);
    const auto traces = std::make_shared<std::array<Trace, 3>>();
    g.onPaint = [&ctx, io, transfer, traces](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const bool played = graph.sounding();
        hba::kit::drawCaption(canvas, graph, "TRANSFER");
        hba::kit::drawGrid(canvas, graph, io, {{-1.0f, {}}, {0.0f, {}, true}, {1.0f, {}}}, io,
                           {{-1.0f, {}}, {0.0f, {}, true}, {1.0f, {}}});
        canvas.setColor(t.inkA(0.14f));
        canvas.segment(graph.toX(0.0f), graph.toY(0.0f), graph.toX(1.0f), graph.toY(1.0f), graph.px(0.8f), false);
        if (played && (moved(ctx, ParamId::drive) || moved(ctx, ParamId::asym))) {
            (*traces)[0].set(transfer(false), io.min, io.max);
            (*traces)[0].draw(canvas, graph, Look::ghost);
        }
        (*traces)[1].set(transfer(played), io.min, io.max);
        (*traces)[1].draw(canvas, graph, Look::light, 0.5f);
    };
    g.watch = [&ctx] { return ctx.model.get(ParamId::foldType) * 3.0f; };
    auto h = handle(ctx.model, "Drive  \xc2\xb7  Asym", ParamId::drive, ParamId::asym);
    h.follow = false;
    g.addHandle(std::move(h));

    // One cycle of a sine at the note through the shaper and its DC blocker, at Warp's mix.
    auto& wave = p.display(kCentreX + 252.0f, kPlotTop, 236.0f, kPlotH);
    wave.setInsets(10.0f, 20.0f, 10.0f, 10.0f);
    const auto shaped = std::make_shared<std::array<Trace, 2>>();
    wave.onPaint = [&ctx, shaped](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const bool played = graph.sounding();
        hba::kit::drawCaption(canvas, graph, "ON A SINE");
        hline(canvas, graph.plotX(), graph.toY(0.5f), graph.plotW(), std::max(1.0f, graph.px(0.8f)), t.inkA(0.12f));
        const auto type = static_cast<FoldType>(std::clamp(choiceIndex(ctx, ParamId::foldType), 0, 10));
        std::array<float, kSparkPoints> sine{};
        for (std::size_t i = 0; i < sine.size(); ++i)
            sine[i] = std::sin(kTwoPi * static_cast<float>(i) / static_cast<float>(sine.size() - 1));
        (*shaped)[0].set(sine, -1.2f, 1.2f);
        (*shaped)[0].draw(canvas, graph, Look::ghost);
        (*shaped)[1].set(foldOnSine(type, playedOr(ctx, ParamId::drive, played), playedOr(ctx, ParamId::asym, played),
                                    playedOr(ctx, ParamId::warp, played), rateOf(ctx)),
                         -1.2f, 1.2f);
        (*shaped)[1].draw(canvas, graph, Look::light, 0.5f);
    };
    wave.watch = [&ctx] {
        return ctx.model.get(ParamId::foldType) * 3.0f + ctx.model.get(ParamId::drive) * 5.0f +
               ctx.model.get(ParamId::asym) * 7.0f + rateKey(ctx);
    };
    wave.animate = [&ctx] { return ctx.model.visuals().gate; };
    auto mix = handleY(ctx.model, "Warp", ParamId::warp);
    mix.fixedX = 0.93f;
    mix.follow = false;
    wave.addHandle(std::move(mix));

    p.valueAt(ParamId::drive, "DRIVE", 0, 0);
    p.valueAt(ParamId::asym, "ASYM", 1, 0);
    p.valueAt(ParamId::warp, "WARP", 0, 1);
    p.valueAt(ParamId::weight, "WEIGHT", 1, 1);
    p.valueAt(ParamId::fbAmount, "FEEDBACK", 0, 2);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Filter: the response as played over Reach's range of harmonics, over the spectrum leaving the plugin. It is
// the filter's small-signal response (Drive's gain into it included; what its saturation adds is not a
// response), at the rate the engine runs it, for the note playing (F1 before any), with nothing from the
// host's Nyquist up. In the Pre position the Clean low-pass that bounds the fold, at 4 x Reach, is drawn
// faint. The handle is the cutoff, on the curve: sideways for Reach, up for Resonance (the Notch's rides
// its wall at 0.9 x the cutoff; Clean has no Resonance, and drag past the top for all of it).

std::unique_ptr<Page> filterPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FILTER", [&ctx] { return choiceOf(ctx, ParamId::filterType); });
    Page& p = *page;
    p.tokens(ParamId::filterType, nullptr, 12.0f, 13.0f);
    p.tokens(ParamId::filterPos, "PLACE");

    const ParamSpec& range = spec(ParamId::reach);
    const Axis harmonic{range.min, range.max, true}, db{kFilterFloorDb, kFilterCeilingDb};
    const auto type = [&ctx] {
        return static_cast<FilterType>(std::clamp(choiceIndex(ctx, ParamId::filterType), 0, 5));
    };
    const auto settings = [&ctx, type](bool played) {
        FilterSettings s;
        s.type = type();
        s.reach = playedOr(ctx, ParamId::reach, played);
        s.resonance = playedOr(ctx, ParamId::filterRes, played);
        s.drive = playedOr(ctx, ParamId::filterDrive, played);
        return s;
    };
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, kPlotH);
    g.setInsets(10.0f, 20.0f, 10.0f, 18.0f);
    const auto traces = std::make_shared<std::array<Trace, 4>>();
    g.onPaint = [&ctx, harmonic, db, traces, settings](visage::Canvas& canvas, Graph& graph) {
        const bool played = graph.sounding();
        const auto& v = ctx.model.visuals();
        const auto rate = rateOf(ctx);
        hba::kit::drawCaption(canvas, graph, "RESPONSE");
        hba::kit::drawGrid(canvas, graph, harmonic, harmonicLines(harmonic.min, harmonic.max), db,
                           {{0.0f, "0 dB", true}, {-24.0f, "-24"}, {12.0f, "+12"}, {24.0f, "+24"}});
        drawSpectrum(canvas, graph, (*traces)[0], v, harmonic, v.hz);
        if (choiceIndex(ctx, ParamId::filterPos) == static_cast<int>(TractPos::pre)) {
            (*traces)[3].set(filterBoundResponse(playedOr(ctx, ParamId::reach, played), rate), db.min, db.max);
            (*traces)[3].draw(canvas, graph, Look::ink, -1.0f, 0.45f);
        }
        if (played &&
            (moved(ctx, ParamId::reach) || moved(ctx, ParamId::filterRes) || moved(ctx, ParamId::filterDrive))) {
            (*traces)[1].set(filterResponse(settings(false), rate), db.min, db.max);
            (*traces)[1].draw(canvas, graph, Look::ghost);
        }
        (*traces)[2].set(filterResponse(settings(played), rate), db.min, db.max);
        (*traces)[2].draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::filterType) * 3.0f + ctx.model.get(ParamId::filterPos) * 5.0f +
               ctx.model.get(ParamId::filterDrive) * 7.0f + rateKey(ctx);
    };
    g.animate = [&ctx] { return ctx.model.visuals().gate; };
    auto h = handle(ctx.model, "Reach  \xc2\xb7  Resonance", ParamId::reach, ParamId::filterRes);
    h.name = "Cutoff";
    const auto place = [&ctx, harmonic, db, settings](bool played) {
        const auto s = settings(played && ctx.model.sounding());
        const auto rate = rateOf(ctx);
        return inPlot(harmonic.unit(filterHandleHarmonic(s, rate)), db.unit(filterHandleDb(s, rate)));
    };
    h.place = place;
    const auto drag =
        std::make_shared<HandleDrag>(ctx, g, ParamId::reach, ParamId::filterRes, [place] { return place(false); });
    h.pick = [&ctx, harmonic, db, settings, drag](visage::Point u) {
        auto s = settings(false);
        if (drag->across(u)) {
            // The plot's left edge is Reach's least (the Notch's handle sits at 0.9 x the cutoff).
            const auto& reach = spec(ParamId::reach);
            s.reach = u.x <= 1.0e-4f ? reach.min
                                     : std::clamp(filterReachAt(s.type, harmonic.value(u.x)), reach.min, reach.max);
            ctx.model.set(ParamId::reach, s.reach);
        }
        if (s.type == FilterType::clean || !drag->up(u))
            return;
        const float res = u.y >= 0.999f ? 1.0f : filterResonanceFor(s, db.value(u.y), rateOf(ctx));
        ctx.model.set(ParamId::filterRes, std::clamp(res, 0.0f, 1.0f));
    };
    g.addHandle(std::move(h));

    // Clean ignores Resonance and Drive.
    const auto shaped = [type] { return type() != FilterType::clean; };
    p.valueAt(ParamId::reach, "REACH", 0, 0);
    p.valueAt(ParamId::filterRes, "RESONANCE", 1, 0).setRelevant(shaped);
    p.valueAt(ParamId::filterDrive, "DRIVE", 0, 1).setRelevant(shaped);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Sculpt: the bank's response over the first 64 harmonics, each harmonic ticked so you can see which ones it
// catches, and Reach where the filter cuts. Its small-signal response at the rate the engine runs it, for the
// note playing; Phaser and Comb move the two channels' centres apart with Width, and this is channel A (its
// even bands and its comb pitch up by 2^(0.035 Width), its odd bands down). The handle is the first band, on
// the curve: sideways for where it sits; up and down for Depth, which in Bell sets the curve's height there
// (cuts to -30 dB, lifts to +15) and in Phaser and Comb, where no height moves one way with Depth, follows the
// pointer's travel (the plot's height is Depth's whole range).

std::unique_ptr<Page> sculptPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SCULPT", [&ctx] { return choiceOf(ctx, ParamId::sculptMode); });
    Page& p = *page;
    p.tokens(ParamId::sculptMode, nullptr);
    p.tokens(ParamId::sculptCount, "BANDS", 11.0f, 11.0f);

    const Axis harmonic{1.0f, kSculptTop, true}, db{-kSculptRangeDb, kSculptRangeDb};
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, kPlotH);
    g.setInsets(10.0f, 20.0f, 10.0f, 18.0f);
    const auto traces = std::make_shared<std::array<Trace, 3>>();
    const auto settings = [&ctx](bool played) {
        SculptSettings s;
        s.mode = static_cast<SculptMode>(std::clamp(choiceIndex(ctx, ParamId::sculptMode), 0, 2));
        s.first = playedOr(ctx, ParamId::sculpt, played);
        s.count = std::clamp(choiceIndex(ctx, ParamId::sculptCount), 0, 5) + 1;
        s.spread = playedOr(ctx, ParamId::sculptSpread, played);
        s.depth = playedOr(ctx, ParamId::sculptDepth, played);
        s.resonance = playedOr(ctx, ParamId::sculptRes, played);
        s.width = playedOr(ctx, ParamId::width, played);
        return s;
    };
    g.onPaint = [&ctx, harmonic, db, traces, settings](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const bool played = graph.sounding();
        const auto& v = ctx.model.visuals();
        const auto rate = rateOf(ctx);
        hba::kit::drawCaption(canvas, graph, "BANDS ON THE HARMONICS");
        hba::kit::drawGrid(canvas, graph, harmonic, harmonicLines(harmonic.min, harmonic.max, true), db,
                           {{0.0f, "0 dB", true}, {-24.0f, "-24"}, {24.0f, "+24"}});
        drawSpectrum(canvas, graph, (*traces)[0], v, harmonic, v.hz);
        // Where the filter cuts, when it cuts inside the bank's range.
        const float reach = playedOr(ctx, ParamId::reach, played);
        if (reach <= harmonic.max) {
            const float x = graph.toX(harmonic.unit(reach));
            for (float y = graph.plotY(); y < graph.plotY() + graph.plotH(); y += graph.px(7.0f))
                vline(canvas, x, y, graph.px(3.5f), std::max(1.0f, graph.px(0.8f)), t.inkA(0.35f));
            caps(canvas, ctx, "REACH", x + graph.px(4.0f), graph.plotY() + graph.px(2.0f), graph.px(12.0f), 0.4f, 8.0f);
        }
        if (played &&
            (moved(ctx, ParamId::sculpt) || moved(ctx, ParamId::sculptDepth) || moved(ctx, ParamId::sculptSpread) ||
             moved(ctx, ParamId::sculptRes) || moved(ctx, ParamId::width))) {
            (*traces)[1].set(sculptResponse(settings(false), rate), db.min, db.max);
            (*traces)[1].draw(canvas, graph, Look::ghost);
        }
        (*traces)[2].set(sculptResponse(settings(played), rate), db.min, db.max);
        (*traces)[2].draw(canvas, graph, Look::light, 0.5f);
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::sculptMode) * 3.0f + ctx.model.get(ParamId::sculptCount) * 5.0f +
               ctx.model.get(ParamId::sculptSpread) * 7.0f + ctx.model.get(ParamId::sculptRes) * 11.0f +
               ctx.model.get(ParamId::reach) * 0.013f + ctx.model.get(ParamId::width) * 13.0f + rateKey(ctx);
    };
    g.animate = [&ctx] { return ctx.model.visuals().gate; };
    auto h = handle(ctx.model, "Sculpt  \xc2\xb7  Depth", ParamId::sculpt, ParamId::sculptDepth);
    h.name = "Band";
    const auto place = [&ctx, harmonic, db, settings](bool played) {
        const auto s = settings(played && ctx.model.sounding());
        const auto rate = rateOf(ctx);
        return inPlot(harmonic.unit(sculptHandleHarmonic(s, rate)), db.unit(sculptHandleDb(s, rate)));
    };
    h.place = place;
    const auto drag =
        std::make_shared<HandleDrag>(ctx, g, ParamId::sculpt, ParamId::sculptDepth, [place] { return place(false); });
    h.pick = [&ctx, harmonic, db, settings, drag](visage::Point u) {
        auto s = settings(false);
        if (drag->across(u)) {
            const auto& range = spec(ParamId::sculpt);
            s.first = std::clamp(sculptFirstAt(s, harmonic.value(u.x)), range.min, range.max);
            ctx.model.set(ParamId::sculpt, s.first);
        }
        if (s.mode != SculptMode::bell) {
            const float travel = drag->travel(u);
            if (travel != 0.0f)
                ctx.model.set(ParamId::sculptDepth, std::clamp(s.depth + 2.0f * travel, -1.0f, 1.0f));
            return;
        }
        if (!drag->up(u))
            return;
        // The plot's bottom and top edges are Depth's ends (a band's level can run past them).
        const float depth = u.y <= 0.001f   ? -1.0f
                            : u.y >= 0.999f ? 1.0f
                                            : sculptDepthFor(s, db.value(u.y), rateOf(ctx));
        ctx.model.set(ParamId::sculptDepth, std::clamp(depth, -1.0f, 1.0f));
    };
    g.addHandle(std::move(h));

    p.valueAt(ParamId::sculpt, "SCULPT", 0, 0);
    p.valueAt(ParamId::sculptDepth, "DEPTH", 1, 0);
    p.valueAt(ParamId::sculptSpread, "SPREAD", 0, 1);
    p.valueAt(ParamId::sculptRes, "RESONANCE", 1, 1);
    return page;
}

// ---------------------------------------------------------------------------------------------
// Sub: where the sub hands over to the growl (in harmonics of the note), at their levels; and the sub as
// the output plays it against one cycle of the master (Fit): Warmth's 2nd and 3rd harmonics through the
// sub's low-pass at the split, the whole run ahead by Fit.

std::unique_ptr<Page> subPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SUB", [&ctx] {
        const float hz = ctx.model.visuals().hz;
        if (hz <= 0.0f)
            return std::string("Locked sub");
        char buf[40];
        std::snprintf(buf, sizeof buf, "Split at %.0f Hz",
                      subSplitHz(static_cast<double>(ctx.model.get(ParamId::subSplit)), static_cast<double>(hz)));
        return std::string(buf);
    });
    Page& p = *page;

    const Axis harmonic{0.5f, 16.0f, true}, gain{0.0f, 1.15f};
    auto& g = p.display(kCentreX, kPlotTop, 236.0f, kPlotH);
    g.setInsets(10.0f, 20.0f, 10.0f, 18.0f);
    const auto traces = std::make_shared<std::array<Trace, 2>>();
    g.onPaint = [&ctx, harmonic, gain, traces](visage::Canvas& canvas, Graph& graph) {
        const bool played = graph.sounding();
        hba::kit::drawCaption(canvas, graph, "SPLIT");
        hba::kit::drawGrid(canvas, graph, harmonic, harmonicLines(1.0f, harmonic.max), gain, {{0.0f, {}, true}});
        const float split = splitHarmonic(playedOr(ctx, ParamId::subSplit, played), ctx.model.visuals().hz);
        const float sub = playedOr(ctx, ParamId::subLevel, played), growl = playedOr(ctx, ParamId::growlLevel, played);
        // Peaks at the output (full scale 1): the sub at its level through its low-pass; the growl at its own
        // ceiling times its level, less what Limit takes to make room for the sub (tf::staging); both after
        // Ceiling's gain.
        const float out = std::pow(10.0f, ctx.model.get(ParamId::ceiling) / 20.0f);
        const bool limit = ctx.model.get(ParamId::limit) >= 0.5f;
        const double room = limit ? staging::growlRoomGain(static_cast<double>(sub * subPeakPerLevel(ctx, played)),
                                                           static_cast<double>(growl))
                                  : 1.0;
        const auto growlPeak = static_cast<float>(staging::kGrowlCeiling * room) * growl * out;
        std::array<float, 160> low{}, high{};
        for (std::size_t i = 0; i < low.size(); ++i) {
            const float h = harmonic.value(static_cast<float>(i) / static_cast<float>(low.size() - 1));
            low[i] = out * sub * subGainAt(h, split);
            high[i] = growlPeak * growlGainAt(h, split);
        }
        (*traces)[0].set(low, gain.min, gain.max);
        (*traces)[0].draw(canvas, graph, Look::ink, 0.0f);
        (*traces)[1].set(high, gain.min, gain.max);
        (*traces)[1].draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::ceiling) * 3.0f + ctx.model.get(ParamId::limit) * 5.0f +
               ctx.model.get(ParamId::subWarmth) * 7.0f + ctx.model.get(ParamId::fit) * 0.011f + rateKey(ctx);
    };
    g.animate = [&ctx] { return ctx.model.visuals().gate; };
    // Split sits on the sub's curve where it hands over (6 dB down).
    auto split = handleX(ctx.model, "Split", ParamId::subSplit);
    split.place = [&ctx, harmonic, gain](bool played) {
        const bool now = played && ctx.model.sounding();
        const float at = splitHarmonic(playedOr(ctx, ParamId::subSplit, now), ctx.model.visuals().hz);
        const float out = std::pow(10.0f, ctx.model.get(ParamId::ceiling) / 20.0f);
        return visage::Point{harmonic.unit(at), gain.unit(0.5f * out * playedOr(ctx, ParamId::subLevel, now))};
    };
    split.pick = [&ctx, harmonic](visage::Point u) {
        const auto& r = spec(ParamId::subSplit);
        ctx.model.set(ParamId::subSplit, std::clamp(harmonic.value(u.x), r.min, r.max));
    };
    g.addHandle(std::move(split));
    // Sub and Growl sit on their curves: the sub's at the note, the growl's on its plateau (where Limit is
    // making room for the sub, the plateau stops at that room however high Growl is set).
    const auto outGain = [&ctx] { return std::pow(10.0f, ctx.model.get(ParamId::ceiling) / 20.0f); };
    const auto subAtNote = [&ctx] {
        return subGainAt(1.0f, splitHarmonic(ctx.model.get(ParamId::subSplit), ctx.model.visuals().hz));
    };
    auto subLevel = handleY(ctx.model, "Sub", ParamId::subLevel);
    subLevel.fixedX = harmonic.unit(1.0f);
    subLevel.yUnit = [gain, outGain, subAtNote](float v) { return gain.unit(outGain() * subAtNote() * v); };
    subLevel.yValue = [gain, outGain, subAtNote](float u) {
        return gain.value(u) / std::max(outGain() * subAtNote(), 1.0e-6f);
    };
    g.addHandle(std::move(subLevel));
    auto growlLevel = handleY(ctx.model, "Growl", ParamId::growlLevel);
    growlLevel.fixedX = 0.9f;
    const auto growlAtHandle = [&ctx, harmonic] {
        return growlGainAt(harmonic.value(0.9f),
                           splitHarmonic(ctx.model.get(ParamId::subSplit), ctx.model.visuals().hz));
    };
    const auto subPeak = [&ctx] {
        return static_cast<double>(ctx.model.get(ParamId::subLevel) * subPeakPerLevel(ctx, false));
    };
    growlLevel.yUnit = [&ctx, gain, outGain, subPeak, growlAtHandle](float v) {
        const bool limit = ctx.model.get(ParamId::limit) >= 0.5f;
        const double room = limit ? staging::growlRoomGain(subPeak(), static_cast<double>(v)) : 1.0;
        return gain.unit(outGain() * static_cast<float>(staging::kGrowlCeiling * room) * v * growlAtHandle());
    };
    // On Limit's plateau every Growl above the knee (where the room for the sub starts to bind) draws at the
    // same height, so reading that height back must not pull Growl down to the knee.
    growlLevel.yValue = [&ctx, gain, outGain, subPeak, growlAtHandle](float u) {
        const float v =
            gain.value(u) / std::max(outGain() * static_cast<float>(staging::kGrowlCeiling) * growlAtHandle(), 1.0e-6f);
        if (ctx.model.get(ParamId::limit) >= 0.5f) {
            const double room = std::max(staging::kMargin - subPeak(), staging::kGrowlFloor);
            const auto knee = static_cast<float>(room / staging::kGrowlCeiling);
            if (v >= knee - 1.0e-3f)
                return std::max(v, ctx.model.get(ParamId::growlLevel));
        }
        return v;
    };
    g.addHandle(std::move(growlLevel));

    // Fit: one cycle of the master (faint) and the sub against it.
    auto& fit = p.display(kCentreX + 252.0f, kPlotTop, 236.0f, kPlotH);
    fit.setInsets(10.0f, 20.0f, 10.0f, 8.0f);
    const auto waves = std::make_shared<std::array<Trace, 2>>();
    fit.onPaint = [&ctx, waves](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const bool played = graph.sounding();
        hba::kit::drawCaption(canvas, graph, "FIT");
        const float line = std::max(1.0f, graph.px(0.8f));
        hline(canvas, graph.plotX(), graph.toY(0.5f), graph.plotW(), line, t.inkA(0.12f));
        vline(canvas, graph.toX(0.5f), graph.plotY(), graph.plotH(), line, t.inkA(0.06f));
        std::array<float, kShapePoints> master{};
        for (std::size_t i = 0; i < master.size(); ++i)
            master[i] = std::sin(kTwoPi * static_cast<float>(i) / static_cast<float>(master.size() - 1));
        (*waves)[0].set(master, -1.3f, 1.3f);
        (*waves)[0].draw(canvas, graph, Look::ghost);
        (*waves)[1].set(subAtOutputCycle(playedOr(ctx, ParamId::subWarmth, played), playedOr(ctx, ParamId::fit, played),
                                         playedOr(ctx, ParamId::subSplit, played), rateOf(ctx)),
                        -1.3f, 1.3f);
        (*waves)[1].draw(canvas, graph, Look::light, 0.5f);
    };
    fit.watch = [&ctx] { return ctx.model.get(ParamId::subSplit) * 3.0f + rateKey(ctx); };
    fit.animate = [&ctx] { return ctx.model.visuals().gate; };
    auto h = handle(ctx.model, "Fit  \xc2\xb7  Warmth", ParamId::fit, ParamId::subWarmth);
    h.name = "Fit";
    fit.addHandle(std::move(h));

    p.valueAt(ParamId::subLevel, "SUB", 0, 0);
    p.valueAt(ParamId::growlLevel, "GROWL", 1, 0);
    p.valueAt(ParamId::subSplit, "SPLIT", 0, 1);
    p.valueAt(ParamId::fit, "FIT", 1, 1);
    p.valueAt(ParamId::subWarmth, "WARMTH", 0, 2);
    return page;
}

// Bounce WAV: renders the patch as it stands; once it is ready, drag it into the host.
class WavButton final : public visage::Frame, public Live, public hba::ui::ActionControl {
  public:
    explicit WavButton(Context& ctx) : ctx_(ctx) {
        setName("Bounce WAV");
        setAcceptsKeystrokes(true);
        ctx_.live.push_back(this);
    }
    ~WavButton() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        const auto state = ctx_.model.resampleState();
        const bool moving = hover_.step(ctx_.dt, 0.05f);
        if (state != drawn_ || moving) {
            drawn_ = state;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto state = ctx_.model.resampleState();
        const char* label = state == ResampleState::ready       ? "Drag WAV"
                            : state == ResampleState::rendering ? "Rendering"
                            : state == ResampleState::failed    ? "Retry WAV"
                                                                : "Bounce WAV";
        const bool ready = state == ResampleState::ready;
        canvas.setColor(t.inkA(0.06f + 0.06f * hover_.value));
        canvas.roundedRectangle(0.0f, 0.0f, width(), height(), ctx_.px(4.0f));
        canvas.setColor(ready ? t.accent : t.inkA(0.3f + 0.3f * hover_.value));
        canvas.roundedRectangleBorder(0.0f, 0.0f, width(), height(), ctx_.px(4.0f), std::max(1.0f, ctx_.px(1.0f)));
        text(canvas, ctx_, label, 0.0f, 0.0f, width(), height(), 11.5f,
             state == ResampleState::rendering ? 0.45f : 0.95f, Weight::medium, visage::Font::kCenter);
    }

    void mouseEnter(const visage::MouseEvent&) override { hover_.target = 1.0f; }
    void mouseExit(const visage::MouseEvent&) override { hover_.target = 0.0f; }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        pressed_ = true;
        dragged_ = false;
        downX_ = e.position.x;
        downY_ = e.position.y;
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (!pressed_ || dragged_ || ctx_.model.resampleState() != ResampleState::ready)
            return;
        if (std::hypot(e.position.x - downX_, e.position.y - downY_) < ctx_.px(5.0f))
            return;
        dragged_ = true;
        ctx_.model.dragResampledFile();
    }
    void mouseUp(const visage::MouseEvent& e) override {
        const bool click = pressed_ && !dragged_ && !e.isCancelled();
        pressed_ = false;
        if (click)
            activate();
    }
    void activate() override {
        if (ctx_.model.resampleState() != ResampleState::rendering)
            ctx_.model.resample();
    }

  private:
    Context& ctx_;
    Smooth hover_;
    ResampleState drawn_ = ResampleState::idle;
    bool pressed_ = false, dragged_ = false;
    float downX_ = 0.0f, downY_ = 0.0f;
};

// Output: the stereo field over frequency (mono below the crossover, the side's level above it, the
// mid's across), Squash and the ceiling as a level curve with the gain being taken off right now, and
// the phase scope.
std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT", [&ctx] {
        return ctx.model.format(ParamId::ceiling, ctx.model.get(ParamId::ceiling)) + " ceiling";
    });
    Page& p = *page;
    p.toggle(ParamId::limit, "Limit at the ceiling");
    auto& wav = p.own<WavButton>(ctx);
    p.place(wav, kLeftX, 226.0f, 120.0f, 28.0f);
    p.value(ParamId::xover, "MONO BELOW", kLeftX, 168.0f, 170.0f);

    // The stereo field.
    const Axis hz{20.0f, 20000.0f, true}, db{-24.0f, 12.0f};
    const auto sideDb = [](float f, float xover, float gainDb) {
        return gainDb + 20.0f * std::log10(std::max(sideGainAt(f, xover), 1.0e-6f));
    };
    auto& g = p.display(kCentreX, kPlotTop, 330.0f, kPlotH);
    g.setInsets(10.0f, 20.0f, 10.0f, 18.0f);
    const auto traces = std::make_shared<std::array<Trace, 3>>();
    g.onPaint = [&ctx, hz, db, sideDb, traces](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const bool played = graph.sounding();
        hba::kit::drawCaption(canvas, graph, "STEREO");
        hba::kit::drawGrid(canvas, graph, hz, hba::kit::frequencyLines(hz.min, hz.max), db,
                           {{0.0f, "0 dB", true}, {-12.0f, "-12"}});
        drawSpectrum(canvas, graph, (*traces)[0], ctx.model.visuals(), hz);
        const float xover = playedOr(ctx, ParamId::xover, played);
        // Mono below the crossover: the side is gone there.
        const float monoX = graph.toX(hz.unit(xover));
        canvas.setColor(t.inkA(0.035f));
        canvas.rectangle(graph.plotX(), graph.plotY(), monoX - graph.plotX(), graph.plotH());
        caps(canvas, ctx, "MONO", graph.plotX() + graph.px(6.0f), graph.plotY() + graph.plotH() - graph.px(16.0f),
             graph.px(12.0f), 0.42f, 8.5f);
        std::array<float, 160> mid{}, side{};
        const float midGain = playedOr(ctx, ParamId::midGain, played),
                    sideGain = playedOr(ctx, ParamId::sideGain, played);
        for (std::size_t i = 0; i < side.size(); ++i) {
            const float f = hz.value(static_cast<float>(i) / static_cast<float>(side.size() - 1));
            mid[i] = midGain;
            side[i] = sideDb(f, xover, sideGain);
        }
        (*traces)[1].set(mid, db.min, db.max);
        (*traces)[1].draw(canvas, graph, Look::ink);
        (*traces)[2].set(side, db.min, db.max);
        (*traces)[2].draw(canvas, graph, Look::light, 0.0f);
    };
    g.animate = [&ctx] { return ctx.model.visuals().gate; };
    // Mono below: rides the side's curve at the crossover (12 dB down).
    Graph::Handle mono;
    mono.name = "Mono below";
    mono.x = static_cast<int>(ParamId::xover);
    mono.liveX = [&ctx] { return ctx.model.effective(ParamId::xover); };
    mono.place = [&ctx, hz, db, sideDb](bool played) {
        const bool now = played && ctx.model.sounding();
        const float xover = playedOr(ctx, ParamId::xover, now);
        return visage::Point{hz.unit(xover), db.unit(sideDb(xover, xover, playedOr(ctx, ParamId::sideGain, now)))};
    };
    mono.pick = [&ctx, hz](visage::Point u) {
        const auto& s = spec(ParamId::xover);
        ctx.model.set(ParamId::xover, std::clamp(hz.value(u.x), s.min, s.max));
    };
    g.addHandle(std::move(mono));
    auto side = handleY(ctx.model, "Side", ParamId::sideGain);
    side.fixedX = 0.86f;
    side.yUnit = unitOn(db);
    side.yValue = valueOn(db);
    g.addHandle(std::move(side));
    auto mid = handleY(ctx.model, "Mid", ParamId::midGain);
    mid.fixedX = 0.04f;
    mid.yUnit = unitOn(db);
    mid.yValue = valueOn(db);
    g.addHandle(std::move(mid));

    // Level in, level out (RMS, dBFS) for one band of Squash at its operating point: its static curve plus
    // the make-up gain the engine applies now (tf::feel::squashNetDb). The ceiling is a peak, so it is a mark
    // on the right edge, not a limit on the curve. The bars beside it: the gain the limiters take off now
    // (alert) and the growl clipper's mean gain reduction over the last block (ink), 0..12 dB.
    const Axis in{-60.0f, 6.0f}, out{-60.0f, 6.0f};
    auto& dyn = p.display(kCentreX + 346.0f, kPlotTop, 142.0f, 166.0f);
    dyn.setInsets(10.0f, 20.0f, 20.0f, 4.0f);
    const auto curve = std::make_shared<std::array<Trace, 2>>();
    dyn.onPaint = [&ctx, in, out, curve](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& v = ctx.model.visuals();
        hba::kit::drawCaption(canvas, graph, "LEVEL");
        hba::kit::drawGrid(canvas, graph, in, {{-48.0f, {}}, {-24.0f, {}}, {0.0f, {}, true}}, out,
                           {{-48.0f, {}}, {-24.0f, {}}, {0.0f, {}, true}});
        const float squash = ctx.model.get(ParamId::squash);
        const float ceiling = ctx.model.get(ParamId::ceiling);
        const bool limit = ctx.model.get(ParamId::limit) >= 0.5f;
        const double makeup = squash > 0.0f ? static_cast<double>(v.squashMakeupDb) : 0.0;
        std::array<float, 120> same{}, shaped{};
        for (std::size_t i = 0; i < shaped.size(); ++i) {
            const float level = in.value(static_cast<float>(i) / static_cast<float>(shaped.size() - 1));
            same[i] = level;
            shaped[i] = static_cast<float>(feel::squashNetDb(static_cast<double>(level), squash, makeup));
        }
        (*curve)[0].set(same, out.min, out.max);
        (*curve)[0].draw(canvas, graph, Look::ghost);
        (*curve)[1].set(shaped, out.min, out.max);
        (*curve)[1].draw(canvas, graph, Look::light);
        // The peak ceiling: a mark at the right edge (dashed while Limit holds the output under it).
        {
            const float y = graph.toY(out.unit(ceiling));
            const float x0 = graph.plotX() + 0.84f * graph.plotW();
            for (float x = x0; x < graph.plotX() + graph.plotW(); x += graph.px(limit ? 6.0f : 3.0f))
                hline(canvas, x, y, graph.px(3.0f), std::max(1.0f, graph.px(0.8f)), limit ? t.alert : t.inkA(0.3f));
        }
        // Gain reduction: bars down from the top at the right edge, the limiters' then the clipper's.
        const auto bar = [&](float dB, float x, visage::Color colour) {
            const float bw = graph.px(4.0f);
            canvas.setColor(t.inkA(0.1f));
            canvas.rectangle(x, graph.plotY(), bw, graph.plotH());
            const float gr = std::clamp(dB, 0.0f, 12.0f);
            if (gr > 0.05f) {
                canvas.setColor(colour);
                canvas.rectangle(x, graph.plotY(), bw, graph.plotH() * gr / 12.0f);
            }
        };
        const float bx = graph.plotX() + graph.plotW() + graph.px(5.0f);
        bar(v.gainReductionDb, bx, t.alert);
        bar(v.growlClipDb, bx + graph.px(7.0f), t.inkA(0.55f));
    };
    dyn.watch = [&ctx] {
        const auto& v = ctx.model.visuals();
        return ctx.model.get(ParamId::squash) * 3.0f + ctx.model.get(ParamId::limit) * 5.0f + v.gainReductionDb * 0.7f +
               v.growlClipDb * 1.3f + v.squashMakeupDb * 0.37f;
    };
    auto ceilingHandle = handleY(ctx.model, "Ceiling", ParamId::ceiling);
    ceilingHandle.fixedX = 0.94f;
    ceilingHandle.yUnit = unitOn(out);
    ceilingHandle.yValue = valueOn(out);
    dyn.addHandle(std::move(ceilingHandle));
    auto squashHandle = handleY(ctx.model, "Squash", ParamId::squash);
    squashHandle.fixedX = 0.3f;
    squashHandle.follow = false;
    dyn.addHandle(std::move(squashHandle));
    p.value(ParamId::squash, "SQUASH", kCentreX + 346.0f, 196.0f, 142.0f);

    // The phase scope: left against right turned upright, so mono stands straight and width spreads.
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const auto& t = ctx.theme;
        const auto& v = ctx.model.visuals();
        caps(canvas, ctx, "Phase", p.px(kRightX), p.px(16.0f), p.px(12.0f), 0.5f);
        const float size = p.px(136.0f), cx = p.px(kRightX) + size * 0.5f, cy = p.px(34.0f) + size * 0.5f;
        const float line = std::max(1.0f, p.px(0.8f));
        hline(canvas, cx - size * 0.5f, cy, size, line, t.inkA(0.08f));
        vline(canvas, cx, cy - size * 0.5f, size, line, t.inkA(0.12f));
        const float dot = p.px(2.0f);
        canvas.setColor(t.accentA(v.gate ? 0.6f : 0.2f));
        for (std::size_t i = 0; i < v.gonioLeft.size(); ++i) {
            const float l = v.gonioLeft[i], r = v.gonioRight[i];
            const float x = cx + (r - l) * 0.7071f * size * 0.45f, y = cy - (l + r) * 0.7071f * size * 0.45f;
            canvas.circle(x - dot * 0.5f, y - dot * 0.5f, dot);
        }
        const float bx = p.px(kRightX + 156.0f), bw = p.px(kRightW - 156.0f), by = p.px(104.0f);
        caps(canvas, ctx, "Correlation", bx, p.px(16.0f), p.px(12.0f), 0.5f);
        hline(canvas, bx, by, bw, line, t.inkA(0.16f));
        vline(canvas, bx + bw * 0.5f, by - p.px(4.0f), p.px(8.0f), line, t.inkA(0.4f));
        const float c = std::clamp(v.correlation, -1.0f, 1.0f);
        canvas.setColor(c < 0.0f ? t.alert : t.ink);
        canvas.rectangle(bx + bw * (0.5f + 0.5f * c) - p.px(1.0f), by - p.px(6.0f), p.px(2.0f), p.px(12.0f));
        char buf[16];
        std::snprintf(buf, sizeof buf, "%+.2f", static_cast<double>(c));
        text(canvas, ctx, buf, bx, by + p.px(10.0f), bw, p.px(16.0f), 11.0f, 0.8f, Weight::regular,
             visage::Font::kCenter);
        // What the limiters and the growl clipper take off, in dB, under the LEVEL bars.
        char gr[48];
        std::snprintf(gr, sizeof gr, "Limit %.1f dB  \xc2\xb7  Clip %.1f dB", static_cast<double>(v.gainReductionDb),
                      static_cast<double>(v.growlClipDb));
        text(canvas, ctx, gr, p.px(kCentreX + 346.0f), p.px(250.0f), p.px(142.0f), p.px(16.0f), 11.0f, 0.55f,
             Weight::regular);
    };
    p.onTick = [&ctx, was = false]() mutable {
        const bool sounding = ctx.model.visuals().gate;
        const bool changed = sounding || was;
        was = sounding;
        return changed;
    };
    p.value(ParamId::width, "WIDTH", kRightX, 178.0f);
    p.value(ParamId::ceiling, "CEILING", kRightX + kValueW + kValueGap, 178.0f);
    p.value(ParamId::midGain, "MID", kRightX, 228.0f);
    p.value(ParamId::sideGain, "SIDE", kRightX + kValueW + kValueGap, 228.0f);
    return page;
}

// A modulator: its shape and timing on the left, rate and depth on tapes, the drawn curve on the right
// with the shelf of shapes under the tapes.
std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceOf(ctx, field(ModField::shape));
    });
    Page& p = *page;
    p.toggle(field(ModField::on), "On");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    // A modulator can play another's shape at a ratio of its rate instead of its own.
    p.chooser(field(ModField::follow), "FOLLOW");
    p.chooser(field(ModField::ratio), "RATIO").setRelevant([&ctx, field] {
        return std::lround(ctx.model.get(field(ModField::follow))) != 0;
    });

    const auto freeClock = [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::freeRun || mode == ModMode::freeRetrig;
    };
    const auto envelope = [&ctx, field] {
        return static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode)))) == ModMode::oneShot;
    };
    // The rate is read in note values: the scale is the divisions themselves, one tick each.
    auto& rate = p.own<Tape>(ctx, field(ModField::rate), "RATE");
    rate.setTickText([id = field(ModField::rate)](float v) {
        const auto& s = spec(id);
        const auto idx = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1));
        return std::string(s.choices[idx]);
    });
    rate.setRelevant([freeClock] { return !freeClock(); });
    auto& hz = p.own<Tape>(ctx, field(ModField::hz), "RATE");
    hz.setRelevant(freeClock);
    auto& depth = live(p.own<Tape>(ctx, field(ModField::depth), "DEPTH"), ctx, field(ModField::depth));
    auto& phase = p.own<Tape>(ctx, field(ModField::phase), "PHASE");
    auto& sustain = p.own<Tape>(ctx, field(ModField::sustain), "SUSTAIN");
    for (Tape* t : {&phase, &sustain})
        t->setLabelWidth(128.0f);
    sustain.setRelevant(envelope);
    auto& loop = p.own<hba::kit::Toggle>(ctx, field(ModField::loop), "Loop");
    auto* editor = p.adopt(hba::kit::makeCurveEditor(ctx, mod));
    auto* shelf = p.adopt(hba::kit::makeShapeShelf(ctx, mod));
    p.onLayout = [&p, &rate, &hz, &depth, &phase, &sustain, &loop, editor, shelf] {
        const float half = (kCentreW - 24.0f) * 0.5f;
        rate.setBounds(p.px(kCentreX), p.px(14.0f), p.px(kCentreW), p.px(46.0f));
        hz.setBounds(p.px(kCentreX), p.px(14.0f), p.px(kCentreW), p.px(46.0f));
        depth.setBounds(p.px(kCentreX), p.px(62.0f), p.px(kCentreW), p.px(46.0f));
        phase.setBounds(p.px(kCentreX), p.px(110.0f), p.px(half), p.px(46.0f));
        sustain.setBounds(p.px(kCentreX + half + 24.0f), p.px(110.0f), p.px(half - 84.0f), p.px(46.0f));
        loop.setBounds(p.px(kCentreX + kCentreW - 70.0f), p.px(124.0f), p.px(70.0f), p.px(20.0f));
        shelf->setBounds(p.px(kCentreX), p.px(164.0f), p.px(kCentreW), p.px(106.0f));
        editor->setBounds(p.px(kRightX - 40.0f), p.px(20.0f), p.px(kRightW + 40.0f), p.height() - p.px(30.0f));
    };
    // Free clocks are read in Hz, synced ones in note values: show the one in play.
    p.onTick = [&rate, &hz, freeClock, was = -1]() mutable {
        const int now = freeClock() ? 1 : 0;
        if (now == was)
            return false;
        was = now;
        rate.setVisible(now == 0);
        hz.setVisible(now == 1);
        return true;
    };
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    auto* editor = p.adopt(hba::kit::makeMatrixEditor(ctx));
    p.place(*editor, kCentreX, 24.0f, kRightX + kRightW - kCentreX, 248.0f);
    // Motion scales what every modulator sends.
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    auto& responses = p.own<hba::kit::TextButton>(ctx, "Responses", [&ctx] {
        if (ctx.openMapping)
            ctx.openMapping(hba::kit::kNoSource, -1);
    });
    p.place(responses, kLeftX, 176.0f, 120.0f, 28.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "Routes", p.px(kCentreX), p.px(24.0f), p.px(12.0f), 0.5f);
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
        pages_.push_back(playPage(ctx));
        pages_.push_back(voicesPage(ctx));
        pages_.push_back(tractPage(ctx));
        pages_.push_back(foldPage(ctx));
        pages_.push_back(filterPage(ctx));
        pages_.push_back(sculptPage(ctx));
        pages_.push_back(subPage(ctx));
        pages_.push_back(outputPage(ctx));
        for (int m = 0; m < kModCount; ++m)
            pages_.push_back(modPage(ctx, m));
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
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    std::size_t wanted() const {
        switch (context_.focus) {
        case Focus::motion:
            return static_cast<std::size_t>(kStationCount + std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pages_.size() - 1;
        default:
            return static_cast<std::size_t>(context_.focus);
        }
    }

    // The incoming page rises a few pixels as it fades in.
    void place() {
        const float t = smoothstep(reveal_.value);
        auto& page = *pages_[current_];
        page.setBounds(0.0f, (1.0f - t) * px(10.0f), width(), height());
        page.setAlphaTransparency(reveal_.value >= 1.0f ? 1.0f : t);
    }

    std::vector<std::unique_ptr<visage::Frame>> pages_;
    std::size_t current_ = 1;
    Smooth reveal_;
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace tf::ui
