// SPDX-License-Identifier: AGPL-3.0-or-later
// The Kit station. Each lane's voice is a page whose picture is its hit:
// - the ground is the hit as the engine renders it at full velocity, measured cell by cell (cl/kit_render.h,
//   hba/dsp/hit_grid.h) and painted as a heat map, so every control that changes the sound changes the picture;
// - over it, the lines cl/kit.h draws: the pitch falling from its Sweep (pitchAt), the modes, bands and squares each
//   engine sounds, each fading by the envelope (envelopeAt) to where it has fallen 60 dB;
// - two handles on the pitch line: its end (Decay across, Pitch up) and the sweep's knee (Sweep time across, Sweep
//   up).
// The bus's page draws a quiet sine's gain through it (busGainDb, from the coefficients the bus runs), for the voices
// sent through the filter and for the rest, with handles on the cutoff and the two shelves.
#include "kit_pages.h"

#include "panels.h"

#include "cl/drum_kit.h"
#include "cl/kit_render.h"
#include "cl/pattern.h"

#include <hba/kit/graph.h>
#include <hba/kit/hit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace cl::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kPlotH;
using hba::kit::kRightX;
using hba::kit::kValueGap;
using hba::kit::kValueW;
using hba::kit::hit::dbText;
using hba::kit::hit::hzText;
using hba::kit::hit::timeText;
using Page = hba::kit::PageOf<Context>;

constexpr double kFloorDb = -60.0; // what the lines show: down to 60 dB under their start
constexpr double kE = 2.718281828459045;

float presence(double db) {
    const double t = std::clamp((db - kFloorDb) / -kFloorDb, 0.0, 1.0);
    return static_cast<float>(std::pow(t, 1.4));
}
double toDb(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-9)); }

std::string noteOf(double hz) {
    if (!(hz > 0.0))
        return {};
    return midiNoteLabel(static_cast<int>(std::lround(69.0 + 12.0 * std::log2(hz / 440.0))));
}

ParamId vp(int lane, kit::Field f) { return voiceParam(lane, f); }

// A lane's name short enough for a tab: "Hat", "Open", "Perc A".
std::string shortName(const Context& ctx, int lane) {
    std::string name = laneName(ctx, lane);
    if (name == "Closed hat")
        return "Hat";
    if (name == "Open hat")
        return "Open";
    return name;
}

// The tabs over every Kit page: the eight voices, then the bus.
void addKitTabs(Page& p, Context& ctx) {
    std::vector<std::string> items;
    for (int lane = 0; lane < kDrumLaneCount; ++lane)
        items.push_back(shortName(ctx, lane));
    items.emplace_back("Bus");
    auto& tabs = p.own<hba::kit::TabRow>(
        ctx, std::move(items), [&ctx] { return ctx.kitBus ? kDrumLaneCount : ctx.lane; },
        [&ctx](int i) {
            ctx.kitBus = i >= kDrumLaneCount;
            if (!ctx.kitBus)
                ctx.selectLane(i);
        },
        11.0f, 13.0f);
    p.place(tabs, kCentreX, 4.0f, kCentreW, 18.0f);
}

// Where the hit's lines end: the tail's -60 dB point (the clap's tail starts at its last burst).
double tailEnd(const kit::Voice& v) {
    return v.decayMs * 0.001 + (v.engine == kit::Engine::clap ? kit::clapTailStart(v) : 0.0);
}
// The envelope the lines fade by, at `t`: the clap's bursts are drawn at full level, its tail from the last.
double lineEnvelope(const kit::Voice& v, double t) {
    if (v.engine == kit::Engine::clap) {
        const double start = kit::clapTailStart(v);
        return t < start ? 1.0 : kit::envelopeAt(v, t - start);
    }
    return kit::envelopeAt(v, t);
}

class HitView final : public Panel {
  public:
    HitView(Context& ctx, int lane)
        : Panel(ctx), lane_(lane),
          ground_(add<hba::kit::hit::Layer>(
              ctx, [this](visage::Canvas& canvas) { paintGround(canvas); }, [this] { return groundKey(); })),
          graph_(add<Graph>(ctx)) {
        setName("The hit");
        build();
    }

    void resized() override {
        ground_.setBounds(0.0f, 0.0f, width(), height());
        graph_.setBounds(0.0f, 0.0f, width(), height());
    }

  private:
    kit::Voice voice() const { return readVoice(context_.model.setParams(), lane_); }

    // The time axis: the hit as set, in the kit's steps; held still while a handle is dragged so the pointer and
    // the value keep agreeing.
    float axisSeconds() const {
        if (!graph_.held() && context_.now - heldAt_ >= 0.25)
            frozen_ = hba::kit::hit::axisSeconds(static_cast<float>(hitSeconds(voice()) * 1.04 + 0.005));
        return frozen_;
    }
    Axis timeAxis() const { return hba::kit::hit::timeAxis(axisSeconds()); }
    void hold() { heldAt_ = context_.now; }

    float groundKey() {
        if (!isDrawing())
            return lastKey_;
        const auto picture = context_.model.hitPicture(voice(), axisSeconds());
        lastKey_ = axisSeconds() * 101.0f + (picture ? static_cast<float>(picture->key % 1000003u) : -1.0f);
        return lastKey_;
    }

    void build() {
        auto& g = graph_;
        auto& ctx = context_;
        g.setInsets(40.0f, 10.0f, 6.0f, 18.0f);
        g.watch = [this] {
            return static_cast<float>(Model::hitKey(voice(), axisSeconds()) % 1000003u) + axisSeconds() * 7.0f;
        };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paintLines(canvas, graph); };
        g.describe = [this](visage::Point u) { return describeAt(u); };
        const Axis freq = hba::kit::hit::frequencyAxis();

        // The pitch line's end: across, Decay; up, Pitch (where the line ends once the sweep has fallen).
        auto end = hba::kit::handle(ctx.model, "Decay  \xc2\xb7  Pitch", vp(lane_, kit::Field::decay),
                                    vp(lane_, kit::Field::pitch));
        end.place = [this, freq](bool) {
            const kit::Voice v = voice();
            return visage::Point{timeAxis().unit(static_cast<float>(tailEnd(v))),
                                 freq.unit(static_cast<float>(kit::pitchAt(v, v.decayMs * 0.001)))};
        };
        end.pick = [this, freq](visage::Point u) {
            hold();
            const kit::Voice v = voice();
            const double start = v.engine == kit::Engine::clap ? kit::clapTailStart(v) : 0.0;
            const double decayMs =
                std::clamp((timeAxis().value(u.x) - start) * 1000.0, kit::kDecayMinMs, kit::kDecayMaxMs);
            const double fall = std::exp(-decayMs / std::max(v.sweepMs, kit::kSweepTimeMinMs));
            const double pitch = static_cast<double>(freq.value(u.y)) / std::exp2(v.sweepSt * fall / 12.0);
            context_.model.set(vp(lane_, kit::Field::decay), static_cast<float>(decayMs));
            context_.model.set(vp(lane_, kit::Field::pitch),
                               static_cast<float>(std::clamp(pitch, kit::kPitchMinHz, kit::kPitchMaxHz)));
        };
        g.addHandle(std::move(end));

        // The sweep's knee, where it has fallen to 1/e of its depth: across, Sweep time; up, Sweep (the knee sits
        // Sweep / e semitones above Pitch).
        auto knee = hba::kit::handle(ctx.model, "Sweep  \xc2\xb7  time", vp(lane_, kit::Field::sweepTime),
                                     vp(lane_, kit::Field::sweep));
        knee.place = [this, freq](bool) {
            const kit::Voice v = voice();
            return visage::Point{timeAxis().unit(static_cast<float>(v.sweepMs * 0.001)),
                                 freq.unit(static_cast<float>(kit::pitchAt(v, v.sweepMs * 0.001)))};
        };
        knee.pick = [this, freq](visage::Point u) {
            hold();
            const kit::Voice v = voice();
            const double ms =
                std::clamp(timeAxis().value(u.x) * 1000.0, kit::kSweepTimeMinMs, kit::kSweepTimeMaxMs);
            const double st = 12.0 * kE * std::log2(static_cast<double>(freq.value(u.y)) / v.pitchHz);
            context_.model.set(vp(lane_, kit::Field::sweepTime), static_cast<float>(ms));
            context_.model.set(vp(lane_, kit::Field::sweep),
                               static_cast<float>(std::clamp(st, kit::kSweepMinSt, kit::kSweepMaxSt)));
        };
        g.addHandle(std::move(knee));
    }

    void paintGround(visage::Canvas& canvas) {
        const Graph& g = graph_;
        const float seconds = axisSeconds();
        const Axis time = hba::kit::hit::timeAxis(seconds);
        const auto picture = context_.model.hitPicture(voice(), seconds);
        if (picture)
            hba::kit::hit::paintHeat(canvas, g, time, picture->db, picture->seconds, ramp_);
        hba::kit::drawGrid(canvas, g, time, hba::kit::hit::timeLines(seconds), hba::kit::hit::frequencyAxis(),
                           hba::kit::frequencyLines(30.0f, 20000.0f));
        const kit::Voice v = voice();
        std::string caption = std::string(kit::kEngineNames[static_cast<std::size_t>(v.engine)]) + "  \xc2\xb7  ";
        caption += picture ? "the voice at full velocity, before the bus" : "rendering";
        hba::kit::drawCaption(canvas, g, caption);
    }

    // A line `hz(t)` across the hit, fading by `level(t)` (linear, re the hit's start).
    template <class Hz, class Level>
    void trace(visage::Canvas& canvas, Graph& g, double end, Hz hz, Level level, unsigned colour, float alpha,
               float width) {
        constexpr int kSteps = 160;
        const Axis time = timeAxis(), freq = hba::kit::hit::frequencyAxis();
        const float endU = time.unit(static_cast<float>(end));
        float x0 = 0.0f, y0 = 0.0f;
        for (int i = 0; i <= kSteps; ++i) {
            const double s = static_cast<double>(time.value(endU * static_cast<float>(i) / kSteps));
            const float x = g.toX(time.unit(static_cast<float>(s)));
            const float y = g.toY(freq.unit(static_cast<float>(hz(s))));
            if (i > 0) {
                const float a = presence(toDb(level(s)));
                if (a > 0.01f) {
                    canvas.setColor(visage::Color(colour).withAlpha(alpha * a));
                    canvas.segment(x0, y0, x, y, width, true);
                }
            }
            x0 = x;
            y0 = y;
        }
    }

    void paintLines(visage::Canvas& canvas, Graph& g) {
        const auto& t = context_.theme;
        const kit::Voice v = voice();
        const double end = std::min(tailEnd(v), static_cast<double>(axisSeconds()));
        const float line = std::max(1.0f, px(1.6f));
        const unsigned ink = t.ink, accent = t.accent;
        const auto env = [&v](double s) { return lineEnvelope(v, s); };
        const auto pitch = [&v](double s) { return kit::pitchAt(v, s); };
        switch (v.engine) {
        case kit::Engine::oscillator:
            trace(canvas, g, end, pitch, env, ink, 0.7f, line * 1.15f);
            break;
        case kit::Engine::resonator: {
            const kit::Modes modes = kit::resonatorModes(v.character, v.toneA);
            const double tau = kit::decayTau(v.decayMs);
            for (const auto& m : modes) {
                if (m.weight < 0.04)
                    continue;
                const double modeEnd = std::min(end, tau * m.tauScale * kit::kLn1000);
                trace(
                    canvas, g, modeEnd, [&](double s) { return kit::pitchAt(v, s) * m.ratio; },
                    [&](double s) { return std::exp(-s / (tau * m.tauScale)); }, m.ratio == 1.0 ? ink : accent,
                    static_cast<float>(0.25 + 0.5 * m.weight), line * 0.9f);
            }
            break;
        }
        case kit::Engine::noise: {
            const double tau = kit::decayTau(v.decayMs);
            trace(
                canvas, g, std::min(end, tau * kit::kNoiseBodyDecayShare * kit::kLn1000), pitch,
                [&](double s) { return std::exp(-s / (tau * kit::kNoiseBodyDecayShare)); }, ink, 0.7f,
                line * 1.15f);
            const double colour = kit::noiseColorHz(v.character);
            trace(
                canvas, g, end,
                [&](double s) { return colour * std::exp2(v.sweepSt * std::exp(-s / (v.sweepMs * 0.001)) / 12.0); },
                env, accent, 0.8f, line * 2.4f);
            break;
        }
        case kit::Engine::metal:
            // The six squares' band: what is heard of them (their fundamentals sit under it, filtered away).
            trace(
                canvas, g, end,
                [&](double s) { return std::clamp(kit::pitchAt(v, s) * kit::metalColorRatio(v.character), 200.0, 21600.0); },
                env, accent, 0.8f, line * 2.4f);
            break;
        case kit::Engine::clap: {
            trace(canvas, g, end, pitch, env, accent, 0.8f, line * 2.4f);
            // Each burst's strike.
            const Axis time = timeAxis();
            const int bursts = kit::clapBursts(v.toneA);
            canvas.setColor(t.inkA(0.55f));
            for (int i = 0; i < bursts; ++i) {
                const double s = static_cast<double>(i) * kit::clapSpacingSeconds(v.character);
                canvas.rectangle(g.toX(time.unit(static_cast<float>(s))) - line * 0.5f, g.toY(0.0f) - px(8.0f), line,
                                 px(8.0f));
            }
            break;
        }
        }
        // The pitch line, under the handles, for every engine but the resonator (whose fundamental is its first mode).
        if (v.engine == kit::Engine::noise)
            trace(canvas, g, end, pitch, env, ink, 0.55f, line);
        if (v.engine == kit::Engine::metal) // the lowest square, which Pitch sets
            trace(canvas, g, end, pitch, env, ink, 0.3f, line * 0.8f);
    }

    std::string describeAt(visage::Point u) {
        const kit::Voice v = voice();
        const Axis time = timeAxis(), freq = hba::kit::hit::frequencyAxis();
        const double s = static_cast<double>(time.value(u.x)), f = static_cast<double>(freq.value(u.y));
        char buf[192];
        if (s <= tailEnd(v)) {
            const double f0 = kit::pitchAt(v, s);
            if (std::abs(std::log2(f / f0)) < 0.12) {
                std::snprintf(buf, sizeof buf, "Pitch at %s  %s %s  \xc2\xb7  %s under its start",
                              timeText(s).c_str(), hzText(f0).c_str(), noteOf(f0).c_str(),
                              dbText(toDb(lineEnvelope(v, s))).c_str());
                return buf;
            }
        }
        const auto picture = context_.model.hitPicture(v, axisSeconds());
        if (!picture || s > static_cast<double>(picture->seconds) || s < 0.0)
            return {};
        namespace hg = hba::dsp::hit;
        const int column = std::clamp(
            static_cast<int>(std::sqrt(s / static_cast<double>(picture->seconds)) * hg::kColumns), 0, hg::kColumns - 1);
        const int row = std::clamp(static_cast<int>(std::log(f / static_cast<double>(hg::kLowHz)) /
                                                    std::log(static_cast<double>(hg::kHighHz / hg::kLowHz)) *
                                                    hg::kRows),
                                   0, hg::kRows - 1);
        const float db = picture->db[static_cast<std::size_t>(column * hg::kRows + row)];
        if (db <= hg::kFloorDb + 1.0f)
            return {};
        std::snprintf(buf, sizeof buf, "%s at %s, %s  \xc2\xb7  re the loudest", dbText(static_cast<double>(db)).c_str(),
                      hzText(f).c_str(), timeText(s).c_str());
        return buf;
    }

    int lane_;
    const visage::Gradient ramp_ = hba::kit::hit::heatRamp(kHue);
    hba::kit::hit::Layer& ground_;
    Graph& graph_;
    float lastKey_ = -1.0f;
    mutable float frozen_ = 1.0f;
    double heldAt_ = -1.0;
};

// ---- The bus

constexpr float kBusLowHz = 20.0f, kBusHighHz = 20000.0f;
constexpr float kBusFloorDb = -36.0f, kBusCeilingDb = 24.0f;
const Axis kBusFreq{kBusLowHz, kBusHighHz, true};
const Axis kBusDb{kBusFloorDb, kBusCeilingDb};
constexpr double kBusRate = 48000.0;
constexpr int kBusPoints = 220;

std::vector<hba::kit::GridLine> busDbLines() {
    std::vector<hba::kit::GridLine> ys;
    for (const float db : {-24.0f, -12.0f, 0.0f, 12.0f}) {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%+.0f", static_cast<double>(db));
        ys.push_back({db, db == 0.0f ? "0" : buf, db == 0.0f});
    }
    return ys;
}

float busUnit(double db) {
    return std::clamp(kBusDb.unit(static_cast<float>(db)), -0.02f, 1.02f);
}

Graph& busGraph(Page& p, Context& ctx) {
    Graph& g = p.display(kCentreX, 30.0f, kCentreW, kPlotH - 16.0f);
    g.setInsets(34.0f, 10.0f, 10.0f, 18.0f);
    const auto bus = [&ctx] { return busOf(ctx.model.setParams()); };
    g.onPaint = [&ctx, bus](visage::Canvas& canvas, Graph& gr) {
        const auto& t = ctx.theme;
        const BusSettings b = bus();
        hba::kit::drawGrid(canvas, gr, kBusFreq, hba::kit::frequencyLines(kBusLowHz, kBusHighHz), kBusDb,
                           busDbLines());
        const float line = std::max(1.0f, gr.px(1.6f));
        for (const bool filtered : {false, true}) {
            float x0 = 0.0f, y0 = 0.0f;
            canvas.setColor(filtered ? t.accent : t.inkA(0.45f));
            for (int i = 0; i <= kBusPoints; ++i) {
                const float u = static_cast<float>(i) / kBusPoints;
                const double hz = static_cast<double>(kBusFreq.value(u));
                const float x = gr.toX(u), y = gr.toY(busUnit(busGainDb(b, hz, kBusRate, filtered)));
                if (i > 0)
                    canvas.segment(x0, y0, x, y, filtered ? line * 1.2f : line, true);
                x0 = x;
                y0 = y;
            }
        }
        int sent = 0;
        for (int lane = 0; lane < kDrumLaneCount; ++lane)
            sent += ctx.model.get(voiceParam(lane, kit::Field::filter)) >= 0.5f ? 1 : 0;
        char caption[96];
        std::snprintf(caption, sizeof caption, "A quiet sine through the bus  \xc2\xb7  %d of %d voices through the filter",
                      sent, kDrumLaneCount);
        hba::kit::drawCaption(canvas, gr, caption);
    };
    // The cutoff on the filtered curve: across, Cutoff; a drag up or down, Resonance.
    auto cutoff = hba::kit::handle(ctx.model, "Cutoff  \xc2\xb7  Resonance", ParamId::busCutoff, ParamId::busResonance);
    cutoff.follow = false;
    cutoff.place = [bus](bool) {
        const BusSettings b = bus();
        const double hz = std::clamp(b.cutoffHz, 20.0, 20000.0);
        return visage::Point{kBusFreq.unit(static_cast<float>(hz)), busUnit(busGainDb(b, hz, kBusRate, true))};
    };
    g.addHandle(std::move(cutoff));
    // Each shelf at its corner, at the level of its plateau (with Glue's make-up, which lifts the whole curve).
    const auto shelf = [&ctx, bus](const char* name, ParamId hzId, ParamId dbId) {
        auto h = hba::kit::handle(ctx.model, name, hzId, dbId);
        const auto makeup = [bus] {
            const BusSettings b = bus();
            return b.glue > 0.0 ? static_cast<float>(kit::glueMakeupDb(b.glue)) : 0.0f;
        };
        h.place = [&ctx, hzId, dbId, makeup](bool) {
            return visage::Point{kBusFreq.unit(ctx.model.get(hzId)),
                                 busUnit(static_cast<double>(ctx.model.get(dbId) + makeup()))};
        };
        h.pick = [&ctx, hzId, dbId, makeup](visage::Point u) {
            const auto& hzSpec = spec(hzId);
            ctx.model.set(hzId, std::clamp(kBusFreq.value(u.x), hzSpec.min, hzSpec.max));
            ctx.model.set(dbId, std::clamp(kBusDb.value(u.y) - makeup(), -12.0f, 12.0f));
        };
        return h;
    };
    g.addHandle(shelf("Low shelf", ParamId::eqLowHz, ParamId::eqLowDb));
    g.addHandle(shelf("High shelf", ParamId::eqHighHz, ParamId::eqHighDb));
    g.describe = [bus](visage::Point u) {
        const BusSettings b = bus();
        const double hz = static_cast<double>(kBusFreq.value(std::clamp(u.x, 0.0f, 1.0f)));
        char out[128];
        std::snprintf(out, sizeof out, "%s  \xc2\xb7  through the filter %s, the rest %s", hzText(hz).c_str(),
                      dbText(busGainDb(b, hz, kBusRate, true)).c_str(), dbText(busGainDb(b, hz, kBusRate, false)).c_str());
        return std::string(out);
    };
    return g;
}

} // namespace

std::unique_ptr<hba::kit::PageOf<Context>> makeVoicePage(Context& ctx, int lane) {
    auto page = std::make_unique<Page>(ctx, "KIT", [&ctx, lane] { return laneName(ctx, lane); });
    Page& p = *page;
    p.setRole("The drum this lane plays, drawn as it sounds: drag the pitch line's end and its knee.");
    p.tokens(vp(lane, kit::Field::engine), "ENGINE", 11.5f, 11.0f);
    p.toggle(vp(lane, kit::Field::filter), "Through the bus filter");
    auto& again = p.own<hba::kit::TextButton>(
        ctx, "New " + laneName(ctx, lane),
        [&ctx, lane] {
            ctx.model.newVoice(lane, ctx.model.nextKitSeed());
            ctx.model.strikeLane(lane, 0.85f);
        },
        11.5f);
    again.setJustification(visage::Font::kLeft);
    p.leftFrame(again, 22.0f, nullptr, 180.0f);
    auto& kitButton = p.own<hba::kit::TextButton>(
        ctx, "New kit",
        [&ctx, lane] {
            ctx.model.newKit(ctx.model.nextKitSeed());
            ctx.model.strikeLane(lane, 0.85f);
        },
        11.5f);
    kitButton.setJustification(visage::Font::kLeft);
    p.leftFrame(kitButton, 22.0f, nullptr, 180.0f);
    addKitTabs(p, ctx);
    auto* view = p.adopt(std::make_unique<HitView>(ctx, lane));
    p.place(*view, kCentreX, 26.0f, kCentreW, kPlotH - 12.0f);

    const float col0 = kRightX, col1 = kRightX + kValueW + kValueGap;
    const auto at = [&p, lane](kit::Field f, const char* label, float x, int row) -> hba::kit::Tape& {
        return p.value(vp(lane, f), label, x, 8.0f + 52.0f * static_cast<float>(row));
    };
    at(kit::Field::pitch, "PITCH", col0, 0);
    at(kit::Field::decay, "DECAY", col0, 1);
    at(kit::Field::sweep, "SWEEP", col0, 2);
    at(kit::Field::sweepTime, "SWEEP TIME", col0, 3);
    at(kit::Field::level, "LEVEL", col0, 4);
    auto& character = at(kit::Field::character, "CHARACTER", col1, 0);
    auto& toneA = at(kit::Field::toneA, "TONE A", col1, 1);
    auto& toneB = at(kit::Field::toneB, "TONE B", col1, 2);
    at(kit::Field::pan, "PAN", col1, 3);
    // The three engine controls are named by what they do on the engine in use; the button by the lane's name.
    p.onTick = [&ctx, lane, &character, &toneA, &toneB, &again, was = -1, name = std::string()]() mutable {
        const int engine = std::clamp(static_cast<int>(ctx.model.get(vp(lane, kit::Field::engine)) + 0.5f), 0,
                                      kit::kEngineCount - 1);
        const std::string now = laneName(ctx, lane);
        if (engine == was && now == name)
            return false;
        was = engine;
        name = now;
        const auto& labels = kit::labelsOf(static_cast<kit::Engine>(engine));
        const auto upper = [](std::string_view s) {
            std::string out(s);
            for (auto& c : out)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return out;
        };
        character.setLabel(upper(labels.character));
        toneA.setLabel(upper(labels.toneA));
        toneB.setLabel(upper(labels.toneB));
        again.setLabel("New " + now);
        return true;
    };
    return page;
}

std::unique_ptr<hba::kit::PageOf<Context>> makeBusPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "KIT", [] { return std::string("Bus"); });
    Page& p = *page;
    p.setRole("The whole kit plays through it: the filter for the voices sent to it, then Drive, Glue, Pump and EQ.");
    p.tokens(ParamId::busFilter, "FILTER", 11.5f, 11.0f);
    addKitTabs(p, ctx);
    busGraph(p, ctx);
    p.valueAt(ParamId::busCutoff, "CUTOFF", 0, 0);
    p.valueAt(ParamId::busResonance, "RESONANCE", 1, 0);
    p.valueAt(ParamId::busDrive, "DRIVE", 0, 1);
    p.valueAt(ParamId::busGlue, "GLUE", 1, 1);
    p.valueAt(ParamId::busPump, "PUMP", 0, 2);
    p.valueAt(ParamId::eqLowDb, "LOW", 0, 3);
    p.valueAt(ParamId::eqHighDb, "HIGH", 1, 3);
    p.valueAt(ParamId::auditionGain, "KIT LEVEL", 1, 2);
    return page;
}

std::string kitStationValue(const Context& ctx) {
    if (ctx.kitBus)
        return "Bus  \xc2\xb7  " + hba::kit::choiceName(ctx, static_cast<int>(ParamId::busFilter));
    return laneName(ctx, ctx.lane) + "  \xc2\xb7  " +
           hba::kit::choiceName(ctx, static_cast<int>(voiceParam(ctx.lane, kit::Field::engine)));
}

} // namespace cl::ui
