// The deck: the focused station's controls, each modulator's page, the matrix and the library. A
// station's page is its picture: a display of what the module does that you play directly (the kit's
// Graph), with its values beside it, compact, for reading and typing. Choices sit on the left.
#include "graph_curves.h"
#include "panels.h"

#include "tf/beat_lock.h"
#include "tf/feel.h"
#include "tf/filter_law.h"
#include "tf/staging.h"
#include "tf/sub_law.h"
#include "tf/vocal_tract_law.h"

#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <hba/ui/accessible_controls.h>
#include <hba/ui/controls.h>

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
    const bool downOct = choiceIndex(ctx, ParamId::subOctave) == static_cast<int>(SubOctave::downOct);
    const double subHz = downOct ? 0.5 * f0 : f0;
    const double split = subSplitHz(static_cast<double>(playedOr(ctx, ParamId::subSplit, played)), f0);
    const auto s = subAtOutput(static_cast<double>(playedOr(ctx, ParamId::subWarmth, played)),
                               static_cast<double>(playedOr(ctx, ParamId::fit, played)), subHz, split, v.sampleRate);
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

// Play: the voicing every HBA instrument offers in the same words (the kit's), the glide and the note's
// onset drawn, and the amp envelope. Punch throws the pitch up and lets it fall back over Punch time; a softer
// note throws it less far (the dashed line is the softest).

std::unique_ptr<Page> playPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PLAY", [&ctx] { return choiceOf(ctx, ParamId::playMode); });
    Page& p = *page;
    p.setRole("Voicing, glide, pitch punch, and dual playable Amp and Filter/Tract envelopes.");
    hba::kit::voicingColumn(p, voicing());

    // Dual interactive ADSR envelopes stacked cleanly in the right-hand zone: AMP (top) + ENV 2 (bottom).
    auto& ampEnv = p.own<hba::kit::EnvGraph>(
        ctx,
        std::array<int, 4>{static_cast<int>(ParamId::ampAttack), static_cast<int>(ParamId::ampDecay),
                           static_cast<int>(ParamId::ampSustain), static_cast<int>(ParamId::ampRelease)},
        [] { return 0.0f; });
    auto& fltEnv = p.own<hba::kit::EnvGraph>(
        ctx,
        std::array<int, 4>{static_cast<int>(ParamId::fEnvAttack), static_cast<int>(ParamId::fEnvDecay),
                           static_cast<int>(ParamId::fEnvSustain), static_cast<int>(ParamId::fEnvRelease)},
        [&ctx] {
            const auto& v = ctx.model.visuals();
            return v.gate ? v.mod.source[static_cast<std::size_t>(ModSource::filterEnv)] : 0.0f;
        });
    p.place(ampEnv, kRightX - 4.0f, 24.0f, kRightW + 8.0f, 76.0f);
    p.place(fltEnv, kRightX - 4.0f, 152.0f, kRightW + 8.0f, 76.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const auto drawReadout = [&](const char* title, float top, ParamId a, ParamId d, ParamId s, ParamId r) {
            caps(canvas, ctx, title, p.px(kRightX), p.px(top - 15.0f), p.px(12.0f), 0.55f);
            const std::array<std::pair<const char*, ParamId>, 4> cells{{{"A", a}, {"D", d}, {"S", s}, {"R", r}}};
            const float pitch = kRightW / 4.0f;
            for (std::size_t i = 0; i < cells.size(); ++i) {
                const float x = p.px(kRightX + static_cast<float>(i) * pitch);
                const float y = p.px(top + 82.0f);
                caps(canvas, ctx, cells[i].first, x, y + p.px(1.5f), p.px(11.0f), 0.45f);
                text(canvas, ctx, ctx.model.format(cells[i].second, ctx.model.get(cells[i].second)), x + p.px(12.0f), y,
                     p.px(60.0f), p.px(14.0f), 10.5f, 0.85f);
            }
        };
        drawReadout("AMP", 24.0f, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain, ParamId::ampRelease);
        drawReadout("ENV 2  \xc2\xb7  FILTER / TRACT", 152.0f, ParamId::fEnvAttack, ParamId::fEnvDecay,
                    ParamId::fEnvSustain, ParamId::fEnvRelease);
    };
    p.onTick = [&ctx, last = 0.0f]() mutable {
        const float sum = ctx.model.get(ParamId::ampAttack) + ctx.model.get(ParamId::ampDecay) * 1.3f +
                          ctx.model.get(ParamId::ampSustain) * 1.7f + ctx.model.get(ParamId::ampRelease) * 2.1f +
                          ctx.model.get(ParamId::fEnvAttack) * 2.3f + ctx.model.get(ParamId::fEnvDecay) * 2.7f +
                          ctx.model.get(ParamId::fEnvSustain) * 3.1f + ctx.model.get(ParamId::fEnvRelease) * 3.7f;
        const bool changed = sum != last;
        last = sum;
        return changed;
    };

    auto v = voicing();
    v.glideProgress = [&ctx](float seconds, float time) {
        if (time <= 1.0e-6f)
            return 1.0f;
        const bool played = ctx.model.sounding();
        return static_cast<float>(tf::feel::glideProgress(seconds / time, playedOr(ctx, ParamId::glideCurve, played)));
    };
    auto& glide = hba::kit::glideGraph(p, v, kCentreX, kPlotTop, 236.0f, 94.0f);
    const auto baseGlideWatch = glide.watch;
    glide.watch = [&ctx, baseGlideWatch] {
        return (baseGlideWatch ? baseGlideWatch() : 0.0f) + ctx.model.get(ParamId::glideCurve) * 7.0f;
    };
    glide.animate = [&ctx] { return ctx.model.visuals().gate; };

    constexpr float kSpanMs = 200.0f;
    const Axis time{0.0f, kSpanMs}, pitch{0.0f, 24.0f};
    auto& g = p.display(kCentreX + 252.0f, kPlotTop, 236.0f, 94.0f);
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

    constexpr float kColW = 114.0f, kColStep = 124.0f;
    p.value(ParamId::fEnvCutoff, "ENV \xe2\x86\x92 CUT", kCentreX, 116.0f, kColW);
    p.value(ParamId::fEnvTract, "ENV \xe2\x86\x92 TRACT", kCentreX + kColStep, 116.0f, kColW);
    p.value(ParamId::fEnvVel, "ENV 2 VEL", kCentreX + 2.0f * kColStep, 116.0f, kColW);
    p.value(ParamId::ampVelocity, "AMP VEL", kCentreX + 3.0f * kColStep, 116.0f, kColW);

    p.value(ParamId::glide, "GLIDE", kCentreX, 170.0f, kColW);
    p.value(ParamId::glideCurve, "GLIDE CRV", kCentreX + kColStep, 170.0f, kColW);
    p.value(ParamId::punchAmt, "PUNCH", kCentreX + 2.0f * kColStep, 170.0f, kColW);
    p.value(ParamId::punchMs, "PUNCH MS", kCentreX + 3.0f * kColStep, 170.0f, kColW);

    p.value(ParamId::beat, "BEAT", kCentreX, 224.0f, 140.0f);
    auto& lock = p.own<hba::kit::Toggle>(ctx, ParamId::beatLock, "Beat lock");
    p.place(lock, kCentreX + 160.0f, 240.0f, 140.0f, 20.0f);
    return page;
}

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

        const auto type = static_cast<VoiceModel>(
            std::clamp(choiceIndex(ctx, model), 0, static_cast<int>(choices::voiceModel.size()) - 1));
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
        return a == b ? a : a + " + " + b;
    });
    Page& p = *page;
    p.setRole("Saw, Glottal, Hyper and Formant oscillators with organic drift and optional FM.");
    p.chooser(ParamId::aModel, "A MODEL");
    p.chooser(ParamId::bModel, "B MODEL");
    p.tokens(ParamId::stack, "STACK", 11.0f, 10.0f);
    auto& reset = p.own<hba::kit::Toggle>(ctx, static_cast<int>(ParamId::phaseReset), "Phase reset");
    p.place(reset, kLeftX + 148.0f, 198.0f, 136.0f, 20.0f);
    p.value(ParamId::reeseCross, "REESE CROSS", kLeftX, 232.0f, 134.0f);
    p.value(ParamId::crossFm, "CROSS FM", kLeftX + 146.0f, 232.0f, 134.0f);
    voiceDisplay(p, ctx, kCentreX, false);
    voiceDisplay(p, ctx, kCentreX + 252.0f, true);
    const auto cell = [&](ParamId id, const char* label, int col, int row) {
        p.value(id, label, kRightX + static_cast<float>(col) * (kValueW + kValueGap),
                12.0f + static_cast<float>(row) * 51.0f);
    };
    cell(ParamId::oscBalance, "OSC MIX", 0, 0);
    cell(ParamId::drift, "DRIFT", 1, 0);
    cell(ParamId::aDetune, "A DETUNE", 0, 1);
    cell(ParamId::bDetune, "B DETUNE", 1, 1);
    cell(ParamId::aRatio, "A RATIO", 0, 2);
    cell(ParamId::bRatio, "B RATIO", 1, 2);
    cell(ParamId::coupling, "COUPLING", 0, 3);
    cell(ParamId::spread, "SPREAD", 1, 3);
    cell(ParamId::aPm, "A PM", 0, 4);
    cell(ParamId::bPm, "B PM", 1, 4);
    return page;
}

// Tract: three lush zero-hollowing vocal-tract models (10-section physical Kelly-Lochbaum Tube,
// 4-stage cascaded all-pole Formant, and 6-pole polar Cavity) with exact 0 dB sub lock, driven by
// the interactive 2D X/Y Vocal Field (synced 1:1 with the Hero Stage).

std::unique_ptr<Page> tractPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "TRACT", [&ctx] { return choiceOf(ctx, ParamId::tractMode); });
    Page& p = *page;
    p.setRole("Physical vocal tube, all-pole formant cascade, and polar cavity — locked flat at sub bass.");
    p.tokens(ParamId::tractMode, "MODEL", 11.5f, 12.0f);
    p.tokens(ParamId::tractPos, "PLACE", 11.0f, 12.0f);
    p.chooser(ParamId::vowelA, "VOWEL A");
    p.chooser(ParamId::vowelB, "VOWEL B");

    const Axis hz{kTractLowHz, kTractHighHz, true}, level{kTractFloorDb, kTractCeilingDb};
    const auto settings = [&ctx](bool played, float xOverride = -1.0f, float yOverride = -1.0f) {
        TractSettings s;
        s.mode = static_cast<VocalTractMode>(
            std::clamp(choiceIndex(ctx, ParamId::tractMode), 0, static_cast<int>(choices::tractMode.size()) - 1));
        s.vowelA = std::clamp(choiceIndex(ctx, ParamId::vowelA), 0, 5);
        s.vowelB = std::clamp(choiceIndex(ctx, ParamId::vowelB), 0, 5);
        s.x = xOverride >= 0.0f ? xOverride : playedOr(ctx, ParamId::morphX, played);
        s.y = yOverride >= 0.0f ? yOverride : playedOr(ctx, ParamId::morphY, played);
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
        const int mode = choiceIndex(ctx, ParamId::tractMode);
        const char* cap = mode == 0   ? "PHYSICAL TUBE RESPONSE"
                          : mode == 1 ? "ALL-POLE FORMANT CASCADE"
                                      : "POLAR CAVITY RESPONSE";
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, hz, hba::kit::frequencyLines(hz.min, hz.max), level,
                           {{0.0f, "0 dB", true}, {-24.0f, "-24"}, {12.0f, "+12"}});
        drawSpectrum(canvas, graph, (*traces)[3], ctx.model.visuals(), hz);
        const auto rate = rateOf(ctx);
        (*traces)[0].set(formantResponse(settings(played, 0.0f, 0.0f), rate), level.min, level.max);
        (*traces)[0].draw(canvas, graph, Look::ghost, -1.0f, 0.5f);
        (*traces)[1].set(formantResponse(settings(played, 1.0f, 1.0f), rate), level.min, level.max);
        (*traces)[1].draw(canvas, graph, Look::ghost, -1.0f, 0.5f);
        (*traces)[2].set(formantResponse(settings(played), rate), level.min, level.max);
        (*traces)[2].draw(canvas, graph, Look::light, level.unit(0.0f));
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::tractMode) * 2.3f + ctx.model.get(ParamId::vowelA) * 1.7f +
               ctx.model.get(ParamId::vowelB) * 1.9f + ctx.model.get(ParamId::morphX) * 3.0f +
               ctx.model.get(ParamId::morphY) * 5.0f + ctx.model.get(ParamId::tract) * 11.0f + rateKey(ctx);
    };
    g.animate = [&ctx] { return ctx.model.visuals().gate; };
    auto h = handle(ctx.model, "Size  \xc2\xb7  Focus", ParamId::tractShift, ParamId::tractQ);
    h.follow = false;
    h.place = [&ctx, hz, level, settings](bool played) {
        const auto s = settings(played && ctx.model.sounding());
        const auto rate = rateOf(ctx);
        return inPlot(hz.unit(formantF1Hz(s, rate)), level.unit(formantF1Db(s, rate)));
    };
    g.addHandle(std::move(h));

    // Interactive 2D Vocal Field synced 1:1 with the Hero Stage X/Y pad.
    auto& field = p.display(kRightX, kPlotTop, kRightW, 124.0f);
    field.setInsets(12.0f, 20.0f, 12.0f, 8.0f);
    field.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        hba::kit::drawCaption(canvas, graph, "VOCAL FIELD  \xc2\xb7  X / Y");
        const float line = std::max(1.0f, graph.px(0.8f));
        const float px0 = graph.plotX(), py0 = graph.plotY(), pw = graph.plotW(), ph = graph.plotH();
        canvas.setColor(t.inkA(0.14f));
        canvas.roundedRectangleBorder(px0 - graph.px(6.0f), py0 - graph.px(3.0f), pw + graph.px(12.0f),
                                      ph + graph.px(6.0f), graph.px(6.0f), line);
        hline(canvas, px0, graph.toY(0.5f), pw, line, t.inkA(0.08f));
        vline(canvas, graph.toX(0.5f), py0, ph, line, t.inkA(0.08f));

        // Subtle live 10-section tube cross-section silhouette inside the pad.
        const float mx = std::clamp(
            ctx.model.sounding() ? ctx.model.effective(ParamId::morphX) : ctx.model.get(ParamId::morphX), 0.0f, 1.0f);
        const float my = std::clamp(
            ctx.model.sounding() ? ctx.model.effective(ParamId::morphY) : ctx.model.get(ParamId::morphY), 0.0f, 1.0f);
        const int va = std::clamp(choiceIndex(ctx, ParamId::vowelA), 0, 5);
        const int vb = std::clamp(choiceIndex(ctx, ParamId::vowelB), 0, 5);
        const auto areas = tubeAreasAt(static_cast<double>(mx), static_cast<double>(my), va, vb);
        visage::Path topW, botW;
        constexpr int kN = 32;
        const float cy = py0 + ph * 0.5f;
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const float pos = u * static_cast<float>(kTubeSections - 1);
            const int i0 = std::min(static_cast<int>(std::floor(pos)), static_cast<int>(kTubeSections) - 2);
            const float fr = pos - static_cast<float>(i0);
            const float a = static_cast<float>(areas[static_cast<std::size_t>(i0)] * (1.0 - fr) +
                                               areas[static_cast<std::size_t>(i0 + 1)] * fr);
            const float r = std::clamp(std::sqrt(std::max(a, 0.25f)) / 3.5f, 0.14f, 0.88f) * (ph * 0.42f);
            const float x = px0 + pw * u;
            if (i == 0) {
                topW.moveTo(x, cy - r);
                botW.moveTo(x, cy + r);
            } else {
                topW.lineTo(x, cy - r);
                botW.lineTo(x, cy + r);
            }
        }
        canvas.setColor(t.accentA(0.24f));
        canvas.stroke(topW, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(1.0f));
        canvas.stroke(botW, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(1.0f));

        // Four corner vowel cues matching vocal_tract_law (X: Vowel A -> Vowel B, Y: Closed -> Open).
        constexpr std::array<const char*, 6> kVowelTags{"AH", "AE", "EH", "EE", "OH", "OO"};
        const std::string tagA = kVowelTags[static_cast<std::size_t>(va)];
        const std::string tagB = kVowelTags[static_cast<std::size_t>(vb)];
        const float cueW = graph.px(84.0f), cueH = graph.px(11.0f);
        caps(canvas, ctx, tagA + " \xc2\xb7 OPEN", px0 + graph.px(2.0f), py0 + graph.px(2.0f), cueH, 0.52f, 8.5f,
             visage::Font::kLeft, cueW);
        caps(canvas, ctx, tagB + " \xc2\xb7 OPEN", px0 + pw - cueW - graph.px(2.0f), py0 + graph.px(2.0f), cueH, 0.52f,
             8.5f, visage::Font::kRight, cueW);
        caps(canvas, ctx, tagA + " \xc2\xb7 CLOSED", px0 + graph.px(2.0f), py0 + ph - graph.px(12.0f), cueH, 0.52f,
             8.5f, visage::Font::kLeft, cueW);
        caps(canvas, ctx, tagB + " \xc2\xb7 CLOSED", px0 + pw - cueW - graph.px(2.0f), py0 + ph - graph.px(12.0f), cueH,
             0.52f, 8.5f, visage::Font::kRight, cueW);
    };
    field.watch = [&ctx] {
        return ctx.model.get(ParamId::tractMode) * 2.3f + ctx.model.get(ParamId::vowelA) * 1.7f +
               ctx.model.get(ParamId::vowelB) * 1.9f + ctx.model.get(ParamId::morphX) * 3.0f +
               ctx.model.get(ParamId::morphY) * 5.0f;
    };
    field.animate = [&ctx] { return ctx.model.visuals().gate; };
    auto xy = handle(ctx.model, "Morph X  \xc2\xb7  Morph Y", ParamId::morphX, ParamId::morphY);
    xy.name = "Vocal Field";
    field.addHandle(std::move(xy));

    p.value(ParamId::tract, "TRACT", kRightX, 152.0f, 92.0f);
    p.value(ParamId::tractShift, "SIZE", kRightX + 102.0f, 152.0f, 92.0f);
    p.value(ParamId::tractQ, "FOCUS", kRightX + 204.0f, 152.0f, 92.0f);
    p.value(ParamId::morphX, "MORPH X", kRightX, 210.0f, 92.0f);
    p.value(ParamId::morphY, "MORPH Y", kRightX + 102.0f, 210.0f, 92.0f);
    p.value(ParamId::unvoiced, "BREATH", kRightX + 204.0f, 210.0f, 92.0f);
    return page;
}

// Fold: the shaper's transfer (input across, output up), and what it does to one cycle of a sine at the
// note, at the Warp it is mixed in at, after the fold's DC blocker. Drag the transfer sideways for Drive, up
// or down for Asym.

std::unique_ptr<Page> foldPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FOLD", [&ctx] { return choiceOf(ctx, ParamId::foldType); });
    Page& p = *page;
    p.setRole("Drive the voices into a wavefolder for harmonics, and feed them back into their own modulation.");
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

// Filter: the response as played over Reach's range of harmonics, over the spectrum leaving the plugin. It is
// the filter's small-signal response (Drive's gain into it included; what its saturation adds is not a
// response), at the rate the engine runs it, for the note playing (F1 before any), with nothing from the
// host's Nyquist up. In the Pre position the Clean low-pass that bounds the fold, at 4 x Reach, is drawn
// faint. The handle is the cutoff, on the curve: sideways for Reach, up for Resonance (the Notch's rides
// its wall at 0.9 x the cutoff; Clean has no Resonance, and drag past the top for all of it).

std::unique_ptr<Page> filterPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FILTER", [&ctx] {
        const std::string f1 = choiceOf(ctx, ParamId::filterType);
        if (choiceIndex(ctx, ParamId::filter2Type) == 0)
            return f1;
        const auto r = static_cast<FilterRouting>(std::clamp(choiceIndex(ctx, ParamId::filterRouting), 0,
                                                             static_cast<int>(choices::filterRouting.size()) - 1));
        const char* sym = r == FilterRouting::parallel ? " + " : r == FilterRouting::split ? " / " : " \xe2\x86\x92 ";
        return f1 + sym + choiceOf(ctx, ParamId::filter2Type);
    });
    Page& p = *page;
    p.setRole("Dual keytracked Hz filters across 16 models in Serial, Parallel, Inter-Fold or Split.");
    const auto hasF2 = [&ctx] { return choiceIndex(ctx, ParamId::filter2Type) != 0; };
    const auto notInterFold = [&ctx] {
        return choiceIndex(ctx, ParamId::filter2Type) == 0 ||
               choiceIndex(ctx, ParamId::filterRouting) != static_cast<int>(FilterRouting::interFold);
    };
    p.chooser(ParamId::filterType, "FILTER 1");
    p.chooser(ParamId::filter2Type, "FILTER 2");
    p.tokens(ParamId::filterRouting, "ROUTING", 10.5f, 10.0f).setRelevant(hasF2);
    p.tokens(ParamId::filterPos, "PLACE", 11.0f, 12.0f).setRelevant(notInterFold);

    const ParamSpec& range = spec(ParamId::cutoff);
    const Axis hzAxis{range.min, range.max, true}, db{kFilterFloorDb, kFilterCeilingDb};
    const auto type = [&ctx] {
        return static_cast<FilterType>(
            std::clamp(choiceIndex(ctx, ParamId::filterType), 0, static_cast<int>(choices::filterType.size()) - 1));
    };
    const auto type2 = [&ctx] {
        return static_cast<Filter2Type>(
            std::clamp(choiceIndex(ctx, ParamId::filter2Type), 0, static_cast<int>(choices::filter2Type.size()) - 1));
    };
    const auto settings = [&ctx, type, type2](bool played) {
        FilterSettings s;
        s.type = type();
        s.cutoff = playedOr(ctx, ParamId::cutoff, played);
        s.keytrack = playedOr(ctx, ParamId::filterKeytrack, played);
        s.resonance = playedOr(ctx, ParamId::filterRes, played);
        s.drive = playedOr(ctx, ParamId::filterDrive, played);
        s.routing = static_cast<FilterRouting>(std::clamp(choiceIndex(ctx, ParamId::filterRouting), 0,
                                                          static_cast<int>(choices::filterRouting.size()) - 1));
        s.type2 = type2();
        s.cutoff2 = playedOr(ctx, ParamId::filter2Cutoff, played);
        s.res2 = playedOr(ctx, ParamId::filter2Res, played);
        s.mix = playedOr(ctx, ParamId::filterMix, played);
        return s;
    };
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, kPlotH);
    g.setInsets(10.0f, 20.0f, 10.0f, 18.0f);
    const auto traces = std::make_shared<std::array<Trace, 5>>();
    g.onPaint = [&ctx, hzAxis, db, traces, settings](visage::Canvas& canvas, Graph& graph) {
        const bool played = graph.sounding();
        const auto& v = ctx.model.visuals();
        const auto rate = rateOf(ctx);
        const auto s = settings(played);
        const bool dual = s.type2 != Filter2Type::off;
        const char* caption = !dual ? "RESPONSE"
                                    : (s.routing == FilterRouting::interFold
                                           ? "INTER-FOLD  \xc2\xb7  F1 \xe2\x86\x92 FOLD \xe2\x86\x92 F2"
                                           : "DUAL RESPONSE");
        hba::kit::drawCaption(canvas, graph, caption);
        hba::kit::drawGrid(canvas, graph, hzAxis, hba::kit::frequencyLines(hzAxis.min, hzAxis.max), db,
                           {{0.0f, "0 dB", true}, {-24.0f, "-24"}, {12.0f, "+12"}, {24.0f, "+24"}});
        drawSpectrum(canvas, graph, (*traces)[0], v, hzAxis);
        if (!dual) {
            if (choiceIndex(ctx, ParamId::filterPos) == static_cast<int>(TractPos::pre)) {
                (*traces)[3].set(filterBoundResponse(s.cutoff, s.keytrack, rate), db.min, db.max);
                (*traces)[3].draw(canvas, graph, Look::ink, -1.0f, 0.45f);
            }
            if (played &&
                (moved(ctx, ParamId::cutoff) || moved(ctx, ParamId::filterRes) || moved(ctx, ParamId::filterDrive))) {
                (*traces)[1].set(filterResponse(settings(false), rate), db.min, db.max);
                (*traces)[1].draw(canvas, graph, Look::ghost);
            }
            (*traces)[2].setTint(0);
            (*traces)[2].set(filterResponse(s, rate), db.min, db.max);
            (*traces)[2].draw(canvas, graph, Look::light, 0.0f);
        } else {
            if (s.routing == FilterRouting::split) {
                const float splitHz = static_cast<float>(splitCrossoverHz(s.mix));
                if (splitHz >= hzAxis.min && splitHz <= hzAxis.max) {
                    const float x = graph.toX(hzAxis.unit(splitHz));
                    for (float y = graph.plotY(); y < graph.plotY() + graph.plotH(); y += graph.px(7.0f))
                        vline(canvas, x, y, graph.px(3.5f), std::max(1.0f, graph.px(0.8f)), ctx.theme.inkA(0.35f));
                    const float labelX =
                        x + graph.px(44.0f) > graph.plotX() + graph.plotW() ? x - graph.px(36.0f) : x + graph.px(4.0f);
                    caps(canvas, ctx, "SPLIT", labelX, graph.plotY() + graph.px(2.0f), graph.px(12.0f), 0.4f, 8.0f);
                }
            }
            if (s.routing != FilterRouting::interFold &&
                choiceIndex(ctx, ParamId::filterPos) == static_cast<int>(TractPos::pre)) {
                (*traces)[3].set(filterBoundResponse(s.cutoff, s.keytrack, rate), db.min, db.max);
                (*traces)[3].draw(canvas, graph, Look::ink, -1.0f, 0.45f);
            }
            (*traces)[1].set(filterResponse(s, rate), db.min, db.max);
            (*traces)[1].draw(canvas, graph, Look::ghost, -1.0f, 0.65f);
            (*traces)[2].set(filter2ResponseCurve(s, rate), db.min, db.max);
            (*traces)[2].setTint(hba::ui::colour::lerpArgb(ctx.theme.accent, 0xFF5AE8D8u, 0.55f));
            (*traces)[2].draw(canvas, graph, Look::light, -1.0f, 0.48f);
            (*traces)[4].set(filterCompositeResponse(s, rate), db.min, db.max);
            (*traces)[4].draw(canvas, graph, Look::light, 0.0f);
        }
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::filterType) * 3.0f + ctx.model.get(ParamId::filterPos) * 5.0f +
               ctx.model.get(ParamId::filterDrive) * 7.0f + ctx.model.get(ParamId::filterKeytrack) * 9.0f +
               ctx.model.get(ParamId::filterRouting) * 11.0f + ctx.model.get(ParamId::filter2Type) * 13.0f +
               ctx.model.get(ParamId::filter2Cutoff) * 0.019f + ctx.model.get(ParamId::filter2Res) * 17.0f +
               ctx.model.get(ParamId::filterMix) * 23.0f + rateKey(ctx);
    };
    g.animate = [&ctx] { return ctx.model.visuals().gate; };
    auto h = handle(ctx.model, "Cutoff  \xc2\xb7  Resonance", ParamId::cutoff, ParamId::filterRes);
    h.name = "Cutoff";
    const auto place = [&ctx, hzAxis, db, settings](bool played) {
        const auto s = settings(played && ctx.model.sounding());
        const auto rate = rateOf(ctx);
        return inPlot(hzAxis.unit(filterHandleHz(s, rate)), db.unit(filterHandleDb(s, rate)));
    };
    h.place = place;
    const auto drag =
        std::make_shared<HandleDrag>(ctx, g, ParamId::cutoff, ParamId::filterRes, [place] { return place(false); });
    h.pick = [&ctx, hzAxis, db, settings, drag](visage::Point u) {
        auto s = settings(false);
        const auto rate = rateOf(ctx);
        if (drag->across(u)) {
            const auto& r = spec(ParamId::cutoff);
            s.cutoff = u.x <= 1.0e-4f
                           ? r.min
                           : std::clamp(filterCutoffAt(s.type, hzAxis.value(u.x), s.keytrack, rate), r.min, r.max);
            ctx.model.set(ParamId::cutoff, s.cutoff);
        }
        if (s.type == FilterType::clean)
            return;
        const bool freeY = s.type == FilterType::bp12 || s.type == FilterType::bp24 || s.type == FilterType::allpass ||
                           s.type == FilterType::vowel || s.type == FilterType::stagger5 ||
                           s.type == FilterType::combPos || s.type == FilterType::combNeg;
        if (freeY) {
            const float travel = drag->travel(u);
            if (travel != 0.0f)
                ctx.model.set(ParamId::filterRes, std::clamp(s.resonance + travel, 0.0f, 1.0f));
            return;
        }
        if (!drag->up(u))
            return;
        const float res = u.y >= 0.999f ? 1.0f : filterResonanceFor(s, db.value(u.y), rate);
        ctx.model.set(ParamId::filterRes, std::clamp(res, 0.0f, 1.0f));
    };
    g.addHandle(std::move(h));

    // Handle 2: Filter 2 cutoff and resonance (shown only while Filter 2 is active).
    auto h2 = handle(ctx.model, "Filter 2  \xc2\xb7  Resonance", ParamId::filter2Cutoff, ParamId::filter2Res);
    h2.name = "Filter 2";
    h2.shown = hasF2;
    const auto place2 = [&ctx, hzAxis, db, settings](bool played) {
        const auto s = settings(played && ctx.model.sounding());
        const auto rate = rateOf(ctx);
        return inPlot(hzAxis.unit(filter2HandleHz(s, rate)), db.unit(filter2HandleDb(s, rate)));
    };
    h2.place = place2;
    const auto drag2 = std::make_shared<HandleDrag>(ctx, g, ParamId::filter2Cutoff, ParamId::filter2Res,
                                                    [place2] { return place2(false); });
    h2.pick = [&ctx, hzAxis, db, settings, drag2](visage::Point u) {
        auto s = settings(false);
        const auto rate = rateOf(ctx);
        if (drag2->across(u)) {
            const auto& r2 = spec(ParamId::filter2Cutoff);
            s.cutoff2 = u.x <= 1.0e-4f
                            ? r2.min
                            : std::clamp(filter2CutoffAt(s.type2, hzAxis.value(u.x), s.keytrack, rate), r2.min, r2.max);
            ctx.model.set(ParamId::filter2Cutoff, s.cutoff2);
        }
        const bool freeY = s.type2 == Filter2Type::bp12 || s.type2 == Filter2Type::bp24 ||
                           s.type2 == Filter2Type::allpass || s.type2 == Filter2Type::vowel ||
                           s.type2 == Filter2Type::stagger5 || s.type2 == Filter2Type::combPos ||
                           s.type2 == Filter2Type::combNeg || s.type2 == Filter2Type::freqShift;
        if (freeY) {
            const float travel = drag2->travel(u);
            if (travel != 0.0f)
                ctx.model.set(ParamId::filter2Res, std::clamp(s.res2 + travel, 0.0f, 1.0f));
            return;
        }
        if (!drag2->up(u))
            return;
        const float res = u.y >= 0.999f ? 1.0f : filter2ResonanceFor(s, db.value(u.y), rate);
        ctx.model.set(ParamId::filter2Res, std::clamp(res, 0.0f, 1.0f));
    };
    g.addHandle(std::move(h2));

    const auto shaped = [type] { return type() != FilterType::clean; };
    p.valueAt(ParamId::cutoff, "CUTOFF", 0, 0);
    p.valueAt(ParamId::filterRes, "RESONANCE", 1, 0).setRelevant(shaped);
    p.valueAt(ParamId::filterDrive, "DRIVE", 0, 1).setRelevant(shaped);
    p.valueAt(ParamId::filterKeytrack, "KEYTRACK", 1, 1);
    auto& f2Cut = p.valueAt(ParamId::filter2Cutoff, "F2 CUTOFF", 0, 2);
    auto& f2Res = p.valueAt(ParamId::filter2Res, "F2 RES", 1, 2);
    f2Cut.setRelevant(hasF2);
    f2Res.setRelevant(hasF2);
    auto& fmix = p.valueAt(ParamId::filterMix, "F MIX", 0, 3);
    fmix.setRelevant(hasF2);
    fmix.setText([&ctx](float v) {
        if (choiceIndex(ctx, ParamId::filterRouting) == static_cast<int>(FilterRouting::split)) {
            const double hz = splitCrossoverHz(v);
            char buf[24];
            if (hz >= 1000.0)
                std::snprintf(buf, sizeof buf, "%.2f kHz", hz * 0.001);
            else
                std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
            return std::string(buf);
        }
        return formatValue(spec(ParamId::filterMix), v);
    });
    p.onTick = [&ctx, &fmix, &f2Cut, &f2Res, lastSplit = -1, lastShift = -1]() mutable {
        bool changed = false;
        const int isSplit = choiceIndex(ctx, ParamId::filterRouting) == static_cast<int>(FilterRouting::split) ? 1 : 0;
        if (isSplit != lastSplit) {
            lastSplit = isSplit;
            fmix.setLabel(isSplit ? "SPLIT" : "F MIX");
            changed = true;
        }
        const int isShift = choiceIndex(ctx, ParamId::filter2Type) == static_cast<int>(Filter2Type::freqShift) ? 1 : 0;
        if (isShift != lastShift) {
            lastShift = isShift;
            f2Cut.setLabel(isShift ? "F2 SHIFT" : "F2 CUTOFF");
            f2Res.setLabel(isShift ? "F2 FB" : "F2 RES");
            changed = true;
        }
        return changed;
    };
    return page;
}

// Sculpt: six harmonic bands (Bell, Phaser, Comb or all-pass Phase Disperse) plus the high-shelf Air band.

std::unique_ptr<Page> sculptPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SCULPT", [&ctx] { return choiceOf(ctx, ParamId::sculptMode); });
    Page& p = *page;
    p.setRole("Six pitch-tracked harmonic bands: Bell, Phaser, Comb or all-pass Disperse, plus Air.");
    p.tokens(ParamId::sculptMode, nullptr, 11.0f, 11.0f);
    p.tokens(ParamId::sculptCount, "BANDS", 11.0f, 11.0f);

    const Axis harmonic{1.0f, kSculptTop, true}, db{-kSculptRangeDb, kSculptRangeDb}, dispMs{0.0f, kDisperseTopMs};
    auto& g = p.display(kCentreX, kPlotTop, kCentreW, kPlotH);
    g.setInsets(10.0f, 20.0f, 10.0f, 18.0f);
    const auto traces = std::make_shared<std::array<Trace, 4>>();
    const auto settings = [&ctx](bool played) {
        SculptSettings s;
        s.mode = static_cast<SculptMode>(
            std::clamp(choiceIndex(ctx, ParamId::sculptMode), 0, static_cast<int>(choices::sculptMode.size()) - 1));
        s.first = playedOr(ctx, ParamId::sculpt, played);
        s.count = std::clamp(choiceIndex(ctx, ParamId::sculptCount), 0, 5) + 1;
        s.spread = playedOr(ctx, ParamId::sculptSpread, played);
        s.depth = playedOr(ctx, ParamId::sculptDepth, played);
        s.resonance = playedOr(ctx, ParamId::sculptRes, played);
        s.width = playedOr(ctx, ParamId::width, played);
        return s;
    };
    g.onPaint = [&ctx, harmonic, db, dispMs, traces, settings](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const bool played = graph.sounding();
        const auto& v = ctx.model.visuals();
        const auto rate = rateOf(ctx);
        const auto cur = settings(played);
        const bool disperse = cur.mode == SculptMode::disperse;
        hba::kit::drawCaption(canvas, graph, disperse ? "PHASE DISPERSION" : "BANDS ON THE HARMONICS");
        if (disperse) {
            hba::kit::drawGrid(canvas, graph, harmonic, harmonicLines(harmonic.min, harmonic.max, true), dispMs,
                               {{0.0f, "", true}, {10.0f, "10 ms"}, {25.0f, "25"}, {40.0f, "40"}});
        } else {
            hba::kit::drawGrid(canvas, graph, harmonic, harmonicLines(harmonic.min, harmonic.max, true), db,
                               {{0.0f, "0 dB", true}, {-24.0f, "-24"}, {24.0f, "+24"}});
        }
        drawSpectrum(canvas, graph, (*traces)[0], v, harmonic, v.hz);
        // Where Filter 1 cuts, when it cuts inside the bank's harmonic range.
        const float cutH = static_cast<float>(
            filterCutoffHz(static_cast<double>(playedOr(ctx, ParamId::cutoff, played)),
                           static_cast<double>(playedOr(ctx, ParamId::filterKeytrack, played)), rate.f0, rate.os()) /
            std::max(rate.f0, 1.0));
        if (cutH >= harmonic.min && cutH <= harmonic.max) {
            const float x = graph.toX(harmonic.unit(cutH));
            for (float y = graph.plotY(); y < graph.plotY() + graph.plotH(); y += graph.px(7.0f))
                vline(canvas, x, y, graph.px(3.5f), std::max(1.0f, graph.px(0.8f)), t.inkA(0.35f));
            const float labelX =
                x + graph.px(52.0f) > graph.plotX() + graph.plotW() ? x - graph.px(46.0f) : x + graph.px(4.0f);
            caps(canvas, ctx, "CUTOFF", labelX, graph.plotY() + graph.px(2.0f), graph.px(12.0f), 0.4f, 8.0f);
        }
        if (disperse) {
            if (played &&
                (moved(ctx, ParamId::sculpt) || moved(ctx, ParamId::sculptDepth) || moved(ctx, ParamId::sculptSpread) ||
                 moved(ctx, ParamId::sculptRes) || moved(ctx, ParamId::width))) {
                (*traces)[1].set(sculptDisperseMs(settings(false), rate), dispMs.min, dispMs.max);
                (*traces)[1].draw(canvas, graph, Look::ghost);
            }
            (*traces)[2].set(sculptDisperseMs(cur, rate), dispMs.min, dispMs.max);
            (*traces)[2].draw(canvas, graph, Look::light, 0.0f);
        } else {
            const float airAmt = playedOr(ctx, ParamId::air, played);
            if (airAmt > 0.005f) {
                (*traces)[3].set(sculptAirResponse(airAmt, rate), db.min, db.max);
                (*traces)[3].setTint(hba::ui::colour::lerpArgb(t.accent, 0xFF5AE8D8u, 0.55f));
                (*traces)[3].draw(canvas, graph, Look::light, 0.5f, 0.42f);
            }
            if (played &&
                (moved(ctx, ParamId::sculpt) || moved(ctx, ParamId::sculptDepth) || moved(ctx, ParamId::sculptSpread) ||
                 moved(ctx, ParamId::sculptRes) || moved(ctx, ParamId::width))) {
                (*traces)[1].set(sculptResponse(settings(false), rate), db.min, db.max);
                (*traces)[1].draw(canvas, graph, Look::ghost);
            }
            (*traces)[2].set(sculptResponse(cur, rate), db.min, db.max);
            (*traces)[2].draw(canvas, graph, Look::light, 0.5f);
        }
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::sculptMode) * 3.0f + ctx.model.get(ParamId::sculptCount) * 5.0f +
               ctx.model.get(ParamId::sculptSpread) * 7.0f + ctx.model.get(ParamId::sculptRes) * 11.0f +
               ctx.model.get(ParamId::cutoff) * 0.0013f + ctx.model.get(ParamId::width) * 13.0f +
               ctx.model.get(ParamId::air) * 19.0f + rateKey(ctx);
    };
    g.animate = [&ctx] { return ctx.model.visuals().gate; };
    auto h = handle(ctx.model, "Sculpt  \xc2\xb7  Depth", ParamId::sculpt, ParamId::sculptDepth);
    h.name = "Band";
    const auto place = [&ctx, harmonic, db, dispMs, settings](bool played) {
        const auto s = settings(played && ctx.model.sounding());
        const auto rate = rateOf(ctx);
        const float y = s.mode == SculptMode::disperse ? dispMs.unit(sculptHandleDisperseMs(s, rate))
                                                       : db.unit(sculptHandleDb(s, rate));
        return inPlot(harmonic.unit(sculptHandleHarmonic(s, rate)), y);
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
    p.valueAt(ParamId::air, "AIR", 0, 2);
    p.valueAt(ParamId::chorus, "DIMENSION", 1, 2);
    p.valueAt(ParamId::chorusRate, "DIM RATE", 0, 3);
    return page;
}

// Sub: cohesive phase-locked Sub fused straight into the filter/tract by default (Sub Bypass 0%),
// or smoothly split out onto a clean bypass bus (Sub Bypass 100%) for heavy distorted basses.

std::unique_ptr<Page> subPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SUB", [&ctx] {
        const float fuse = ctx.model.get(ParamId::subFuse);
        if (fuse < 0.02f)
            return std::string("Fused  \xc2\xb7  ") + choiceOf(ctx, ParamId::subOctave);
        const float hz = ctx.model.visuals().hz;
        if (hz <= 0.0f)
            return std::string("Split bypass");
        char buf[40];
        std::snprintf(buf, sizeof buf, "Split at %.0f Hz",
                      subSplitHz(static_cast<double>(ctx.model.get(ParamId::subSplit)), static_cast<double>(hz)));
        return std::string(buf);
    });
    Page& p = *page;
    p.setRole("Phase-locked sub fused into the voice (0%) or split out to a clean bypass bus (100%).");
    p.tokens(ParamId::subOctave, "OCTAVE", 11.5f, 12.0f);
    p.leftValue(ParamId::subFuse, "SUB BYPASS", 200.0f);

    const Axis harmonic{0.5f, 16.0f, true}, gain{0.0f, 1.15f};
    auto& g = p.display(kCentreX, kPlotTop, 236.0f, kPlotH);
    g.setInsets(10.0f, 20.0f, 10.0f, 18.0f);
    const auto traces = std::make_shared<std::array<Trace, 2>>();
    g.onPaint = [&ctx, harmonic, gain, traces](visage::Canvas& canvas, Graph& graph) {
        const bool played = graph.sounding();
        const float fuse = std::clamp(playedOr(ctx, ParamId::subFuse, played), 0.0f, 1.0f);
        hba::kit::drawCaption(canvas, graph, fuse < 0.02f ? "FUSED BODY  \xc2\xb7  SUB" : "SPLIT");
        hba::kit::drawGrid(canvas, graph, harmonic, harmonicLines(1.0f, harmonic.max), gain, {{0.0f, {}, true}});
        const float split = splitHarmonic(playedOr(ctx, ParamId::subSplit, played), ctx.model.visuals().hz);
        const float sub = playedOr(ctx, ParamId::subLevel, played), growl = playedOr(ctx, ParamId::growlLevel, played);
        const float out = std::pow(10.0f, ctx.model.get(ParamId::ceiling) / 20.0f);
        const bool limit = ctx.model.get(ParamId::limit) >= 0.5f;
        const double room = limit
                                ? staging::growlRoomGain(static_cast<double>(sub * fuse * subPeakPerLevel(ctx, played)),
                                                         static_cast<double>(growl))
                                : 1.0;
        const auto splitGrowlPeak = static_cast<float>(staging::kGrowlCeiling * room) * growl * out;
        const float bodyPeak = std::min(out * growl, static_cast<float>(staging::kMargin) * out);
        const bool downOct = choiceIndex(ctx, ParamId::subOctave) == static_cast<int>(SubOctave::downOct);
        std::array<float, 160> low{}, high{};
        for (std::size_t i = 0; i < low.size(); ++i) {
            const float h = harmonic.value(static_cast<float>(i) / static_cast<float>(low.size() - 1));
            const float fusedSub = out * sub * subGainAt(downOct ? h * 2.0f : h, 1.8f);
            const float splitSub = out * sub * subGainAt(h, split);
            low[i] = lerp(fusedSub, splitSub, fuse);
            high[i] = lerp(bodyPeak, splitGrowlPeak * growlGainAt(h, split), fuse);
        }
        (*traces)[0].set(low, gain.min, gain.max);
        (*traces)[0].draw(canvas, graph, Look::ink, 0.0f);
        (*traces)[1].set(high, gain.min, gain.max);
        (*traces)[1].draw(canvas, graph, Look::light, 0.0f);
    };
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::ceiling) * 3.0f + ctx.model.get(ParamId::limit) * 5.0f +
               ctx.model.get(ParamId::subWarmth) * 7.0f + ctx.model.get(ParamId::subFuse) * 13.0f +
               ctx.model.get(ParamId::subOctave) * 17.0f + ctx.model.get(ParamId::fit) * 0.011f + rateKey(ctx);
    };
    g.animate = [&ctx] { return ctx.model.visuals().gate; };
    // Split sits on the sub's curve where it hands over (hidden in cohesive mode where Split is inactive).
    auto split = handleX(ctx.model, "Split", ParamId::subSplit);
    split.shown = [&ctx] { return ctx.model.get(ParamId::subFuse) > 0.02f; };
    split.place = [&ctx, harmonic, gain](bool played) {
        const bool now = played && ctx.model.sounding();
        const float fuse = std::clamp(playedOr(ctx, ParamId::subFuse, now), 0.0f, 1.0f);
        const bool downOct = choiceIndex(ctx, ParamId::subOctave) == static_cast<int>(SubOctave::downOct);
        const float at = splitHarmonic(playedOr(ctx, ParamId::subSplit, now), ctx.model.visuals().hz);
        const float out = std::pow(10.0f, ctx.model.get(ParamId::ceiling) / 20.0f);
        const float sub = playedOr(ctx, ParamId::subLevel, now);
        const float y = out * sub * lerp(subGainAt(downOct ? at * 2.0f : at, 1.8f), 0.5f, fuse);
        return visage::Point{harmonic.unit(at), gain.unit(y)};
    };
    split.pick = [&ctx, harmonic](visage::Point u) {
        const auto& r = spec(ParamId::subSplit);
        ctx.model.set(ParamId::subSplit, std::clamp(harmonic.value(u.x), r.min, r.max));
    };
    g.addHandle(std::move(split));
    // Sub and Growl sit on their curves: the sub's at its fundamental (f0 or 0.5*f0 at -1 oct), the growl's
    // on its plateau (where Limit is making room for the sub, the plateau stops at that room however high Growl is
    // set).
    const auto outGain = [&ctx] { return std::pow(10.0f, ctx.model.get(ParamId::ceiling) / 20.0f); };
    const auto subHarmonic = [&ctx] {
        return choiceIndex(ctx, ParamId::subOctave) == static_cast<int>(SubOctave::downOct) ? 0.5f : 1.0f;
    };
    const auto subAtNote = [&ctx, subHarmonic](bool played) {
        const float fuse = std::clamp(playedOr(ctx, ParamId::subFuse, played), 0.0f, 1.0f);
        const float h = subHarmonic();
        const bool downOct = h < 0.75f;
        const float splitAt = splitHarmonic(playedOr(ctx, ParamId::subSplit, played), ctx.model.visuals().hz);
        return lerp(subGainAt(downOct ? h * 2.0f : h, 1.8f), subGainAt(h, splitAt), fuse);
    };
    auto subLevel = handleY(ctx.model, "Sub", ParamId::subLevel);
    subLevel.place = [&ctx, harmonic, gain, outGain, subHarmonic, subAtNote](bool played) {
        const bool now = played && ctx.model.sounding();
        return visage::Point{harmonic.unit(subHarmonic()),
                             gain.unit(outGain() * subAtNote(now) * playedOr(ctx, ParamId::subLevel, now))};
    };
    subLevel.pick = [&ctx, gain, outGain, subAtNote](visage::Point u) {
        const auto& r = spec(ParamId::subLevel);
        const float v = gain.value(u.y) / std::max(outGain() * subAtNote(false), 1.0e-6f);
        ctx.model.set(ParamId::subLevel, std::clamp(v, r.min, r.max));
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
        const float fuse = std::clamp(ctx.model.get(ParamId::subFuse), 0.0f, 1.0f);
        const bool limit = ctx.model.get(ParamId::limit) >= 0.5f;
        const double room = limit ? staging::growlRoomGain(subPeak() * fuse, static_cast<double>(v)) : 1.0;
        const float splitY = outGain() * static_cast<float>(staging::kGrowlCeiling * room) * v * growlAtHandle();
        const float fusedY = std::min(outGain() * v, static_cast<float>(staging::kMargin) * outGain());
        return gain.unit(lerp(fusedY, splitY, fuse));
    };
    growlLevel.yValue = [&ctx, gain, outGain, subPeak, growlAtHandle](float u) {
        const float fuse = std::clamp(ctx.model.get(ParamId::subFuse), 0.0f, 1.0f);
        const float splitScale =
            std::max(outGain() * static_cast<float>(staging::kGrowlCeiling) * growlAtHandle(), 1.0e-6f);
        const float fusedScale = std::max(outGain(), 1.0e-6f);
        const float v = gain.value(u) / lerp(fusedScale, splitScale, fuse);
        if (fuse > 0.5f && ctx.model.get(ParamId::limit) >= 0.5f) {
            const double room = std::max(staging::kMargin - subPeak() * fuse, staging::kGrowlFloor);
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
        const bool downOct = choiceIndex(ctx, ParamId::subOctave) == static_cast<int>(SubOctave::downOct);
        (*waves)[1].set(subAtOutputCycle(playedOr(ctx, ParamId::subWarmth, played), playedOr(ctx, ParamId::fit, played),
                                         playedOr(ctx, ParamId::subSplit, played), rateOf(ctx),
                                         playedOr(ctx, ParamId::subFuse, played), downOct),
                        -1.3f, 1.3f);
        (*waves)[1].draw(canvas, graph, Look::light, 0.5f);
    };
    fit.watch = [&ctx] {
        return ctx.model.get(ParamId::subSplit) * 3.0f + ctx.model.get(ParamId::subFuse) * 13.0f +
               ctx.model.get(ParamId::subOctave) * 17.0f + rateKey(ctx);
    };
    fit.animate = [&ctx] { return ctx.model.visuals().gate; };
    auto h = handle(ctx.model, "Fit  \xc2\xb7  Warmth", ParamId::fit, ParamId::subWarmth);
    h.name = "Fit";
    fit.addHandle(std::move(h));

    p.valueAt(ParamId::subLevel, "SUB", 0, 0);
    p.valueAt(ParamId::growlLevel, "BODY", 1, 0);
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
#if defined(__linux__)
        hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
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
    p.setRole("Mono below the crossover, width above it, Squash on the growl, and how loud it leaves.");
    p.toggle(ParamId::limit, "Limit at the ceiling");
    p.leftValue(ParamId::xover, "MONO BELOW", 170.0f);
    p.leftFrame(p.own<WavButton>(ctx), 28.0f, nullptr, 120.0f);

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

// A modulator: its shape, mode and links on the left; its shape drawn in the centre, on its own musical grid,
// with what it plays now and the next bars as it plays them; its timing and depth on the right, with the
// shape strip (and the shape browser over the page) under them.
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
    p.toggle(field(ModField::loop), "Loop to sustain");
    // A modulator can play another's shape at a ratio of its rate instead of its own: side by side.
    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (hba::kit::kLeftW - 16.0f) * 0.5f;
        const float y = p.leftBottom() + p.px(2.0f);
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };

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
    hba::kit::addMotion(p, mod); // last: its browser draws over the page
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.setRole("Forty-eight routes with curve remapping and Via scaling; Motion scales the modulators.");
    p.leftValue(ParamId::motion, "MOTION");
    hba::kit::addMatrix(p, 196.0f);
    return page;
}

// The responses: one source's routes, each with its own curve over the source's travel.
class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(playPage(ctx));
        addPage(voicesPage(ctx));
        addPage(tractPage(ctx));
        addPage(foldPage(ctx));
        addPage(filterPage(ctx));
        addPage(sculptPage(ctx));
        addPage(subPage(ctx));
        addPage(outputPage(ctx));
        for (int m = 0; m < kModCount; ++m)
            addPage(modPage(ctx, m));
        addPage(matrixPage(ctx));
        addPage(hba::kit::makeResponsesPage(ctx));
        addPage(makeLibrary(ctx));
        showInitialPage();
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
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

    // The incoming page rises a few pixels as it fades in.
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace tf::ui
