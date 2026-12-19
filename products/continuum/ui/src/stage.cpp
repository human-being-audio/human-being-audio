// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Continuum's stage, played live:
//   - The Field, a loom: across, frequency; down, the last three seconds, the newest over the keys. The input's
//     spectrum is the cloth, every partial as it plays a thread of light, and each of the target's tones a lane that
//     glows as far and as hard as it pulls (law::kernel, times Morph). The lanes are the target in the hand: drag
//     one and its note moves, in every octave (the root's moves them all; a Harmonics target's moves the series).
//     Dragging up or down anywhere else pulls the partials further in or lets them go (Morph); Root rides its lane,
//     Reach is the edge of its glow, and below the Low Guard's split nothing moves.
//   - The keyboard under it, on the same axis: the target's notes lit, the notes MIDI holds marked; a click puts a
//     note in or takes it out (a Harmonics target's makes it the fundamental's).
//   - The four stations below open the deck's pages.
#include "panels.h"
#include "pictures.h"

#include <hba/core/note_name.h>
#include <hba/dsp/pitch.h>
#include <hba/kit/anim.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>
#include <hba/kit/text.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace cn::ui {

namespace {

using hba::kit::Axis;
using hba::kit::caps;
using hba::kit::Graph;
using hba::kit::Hotspot;
using hba::kit::lerp;
using hba::kit::Smooth;
using hba::kit::vline;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kFieldY = 46.0f, kFieldH = 216.0f;
constexpr float kInsetL = 40.0f, kInsetT = 26.0f, kInsetR = 14.0f, kInsetB = 18.0f;
constexpr float kKeysY = kFieldY + kFieldH + 2.0f, kKeysH = 24.0f;
constexpr float kMiniY = 304.0f, kMiniH = 44.0f, kStationLine = 358.0f;
// The keyboard's notes: every one whose middle is on the Field's axis.
constexpr int kLowKey = 23;  // B0, 30.9 Hz
constexpr int kTopKey = 134; // D10, 18.8 kHz

// The loom remembers kLoomSeconds, a row every kLoomRowSeconds.
constexpr int kLoomRows = 96;
constexpr float kLoomSeconds = 3.0f;
constexpr float kLoomRowSeconds = kLoomSeconds / static_cast<float>(kLoomRows);
constexpr Axis kAgeAxis{0.0f, kLoomSeconds};
constexpr int kThreadColumns = 368;
constexpr int kPullColumns = 368;
// Where the handles ride, up the plot, and the Morph rail across it.
constexpr float kRootRow = 0.9f, kReachRow = 0.76f, kMorphRail = 0.986f, kGuardRow = 0.1f;
// Root's handle sits on its lane in the octave of the keys a screen reader reaches (C5 to B5).
constexpr int kRootLaneMidi = 72;
// How near a lane a press takes hold of it, in design px either side.
constexpr float kLaneGrab = 4.5f;
// The Field's parts: a Notes target's lanes are their pitch classes, a Harmonics target's kSeriesPart plus its
// harmonic number.
constexpr int kSeriesPart = 12;
// The levels the loom lights, in dB of the spectra's scale (a full-scale sine reads 0).
constexpr float kClothFloorDb = -78.0f, kThreadFloorDb = -72.0f, kLoomTopDb = -6.0f;

struct LoomRow {
    std::array<float, kSpectrumBins> in{};
    std::array<float, kShownArcs> hz{}, db{};
    int count = 0;
    bool live = false;
};

float lit(float db, float floorDb) { return std::clamp((db - floorDb) / (kLoomTopDb - floorDb), 0.0f, 1.0f); }

// The input's spectrum: a cool haze that whitens as it gets louder.
const visage::Gradient& clothRamp() {
    static const visage::Gradient ramp = visage::Gradient::fromSampleFunction(256, [](float v) {
        return visage::Color(hba::ui::colour::withAlpha(hba::kit::oklchArgb(kTargetHue, 0.48f + 0.3f * v, 0.05f),
                                                        0.36f * std::pow(v, 1.8f)));
    });
    return ramp;
}
// A partial as it plays: the product's light, running to white where it is loud.
const visage::Gradient& threadRamp() {
    static const visage::Gradient ramp = visage::Gradient::fromSampleFunction(256, [](float v) {
        return visage::Color(hba::ui::colour::withAlpha(
            hba::kit::oklchArgb(kHue + 12.0f * v, 0.58f + 0.4f * v, 0.17f - 0.1f * v * v), std::pow(v, 1.15f)));
    });
    return ramp;
}
// How hard the target pulls there: the lanes' glow.
const visage::Gradient& pullRamp() {
    static const visage::Gradient ramp = visage::Gradient::fromSampleFunction(256, [](float v) {
        return visage::Color(
            hba::ui::colour::withAlpha(hba::kit::oklchArgb(kTargetHue, 0.62f, 0.12f), 0.17f * std::pow(v, 3.0f)));
    });
    return ramp;
}

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Glide", Focus::glide},
    {"Target", Focus::target},
    {"Stack", Focus::stack},
    {"Echo", Focus::echo},
    {"Output", Focus::output},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::glide:
        return flagOf(ctx, ParamId::hold) ? std::string("Held") : "Morph " + pct(m.get(ParamId::morph));
    case Focus::target:
        return targetLine(ctx);
    case Focus::stack:
        return m.get(ParamId::stack) <= 1.0e-4f
                   ? std::string("Off")
                   : hba::kit::choiceName(ctx, static_cast<int>(ParamId::voicing)) + "  " + pct(m.get(ParamId::stack));
    case Focus::echo:
        return m.get(ParamId::echo) <= 1.0e-4f
                   ? std::string("Off")
                   : hba::kit::choiceName(ctx, static_cast<int>(ParamId::echoTime)) + "  " + pct(m.get(ParamId::echo));
    case Focus::output:
        return "Mix " + pct(m.get(ParamId::mix)) + (flagOf(ctx, ParamId::limit) ? "  Limit" : "");
    default:
        return {};
    }
}

bool isBlack(int note) {
    const int pc = note % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

class Stage final : public Panel {
  public:
    Stage(Context& ctx, std::shared_ptr<Pictured> pictured)
        : Panel(ctx), pictured_(std::move(pictured)), hand_(ctx),
          sourceStrip_(std::make_unique<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::env), static_cast<int>(ModSource::key),
                                    static_cast<int>(ModSource::bend), static_cast<int>(ModSource::wheel),
                                    static_cast<int>(ModSource::pressure), hba::kit::kNoSource})),
          field_(ctx) {
        addChild(sourceStrip_.get());
        addChild(&field_);
        buildField();
        for (int pc = 0; pc < 12; ++pc) {
            keys_.push_back(&add<Hotspot>(
                ctx, [this, pc] { return keyName(pc); }, [this, pc] { hand_.toggle(pictured_->now(), pc); }));
            keys_.back()->setRow(&keys_);
        }
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            stations_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, st] {
                    return std::string(st.name) + " page" + (ctx.focus == st.focus ? ", open" : "") + ", " +
                           stationValue(ctx, st.focus);
                },
                [&ctx, st] { ctx.setFocus(st.focus); }));
            stations_.back()->setRow(&stations_);
        }
    }

    void resized() override {
        sourceStrip_->setBounds(px(560.0f), px(12.0f), px(660.0f), px(26.0f));
        field_.setBounds(px(kMarginX), px(kFieldY), px(kStageW), px(kFieldH));
        // The keys a screen reader and the keyboard reach: one per pitch class, on its octave above middle C.
        for (int pc = 0; pc < 12; ++pc) {
            const auto b = keyBounds(72 + pc);
            keys_[static_cast<std::size_t>(pc)]->setBounds(b.x(), b.y(), b.width(), b.height());
        }
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - colW * 0.5f, px(kMiniY - 4.0f), colW,
                                                              px(kStationLine + 44.0f - kMiniY));
    }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = drawKey();
        if (k != syncedKey_) {
            syncedKey_ = k;
            for (auto* s : stations_)
                s->sync();
            for (auto* s : keys_)
                s->sync();
        }
        bool moving = weave();
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.06f) || moving;
        }
        if (moving || k != drawnKey_ || context_.model.sounding())
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = drawKey();
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        drawSummary(canvas);
        drawKeys(canvas);
        drawMinis(canvas);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = stationAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        if (hover_ != -1) {
            hover_ = -1;
            redraw();
        }
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const int note = keyAt(e.position.x, e.position.y);
        if (note >= 0) {
            hand_.toggle(pictured_->now(), note % 12);
            return;
        }
        const int st = stationAt(e.position.x, e.position.y);
        if (st >= 0)
            context_.setFocus(kStations[static_cast<std::size_t>(st)].focus);
    }

  private:
    float plotLeft() const { return px(kMarginX + kInsetL); }
    float plotWidth() const { return px(kStageW - kInsetL - kInsetR); }
    float xOfHz(double hz) const { return plotLeft() + kFreqAxis.unit(static_cast<float>(hz)) * plotWidth(); }

    // A key spans the half-semitones either side of its note, on the Field's axis.
    visage::Bounds keyBounds(int note) const {
        const float x0 = xOfHz(hba::dsp::midiToHz(note - 0.5));
        const float x1 = xOfHz(hba::dsp::midiToHz(note + 0.5));
        return {x0, px(kKeysY), x1 - x0, px(kKeysH)};
    }

    int keyAt(float x, float y) const {
        if (y < px(kKeysY) || y > px(kKeysY + kKeysH) || x < plotLeft() || x > plotLeft() + plotWidth())
            return -1;
        const double hz = static_cast<double>(kFreqAxis.value((x - plotLeft()) / plotWidth()));
        return static_cast<int>(std::lround(hba::dsp::hzToMidi(hz)));
    }

    std::string keyName(int pc) const { return keyNameOf(pictured_->now(), pc); }

    // A lane under the pointer: the part it is (-1: none within kLaneGrab), and where it is in MIDI notes.
    struct Lane {
        int part = -1;
        double midi = 0.0;
    };
    Lane laneAt(visage::Point u) const {
        const Pictures& now = pictured_->now();
        if (now.target == Target::sidechain)
            return {};
        const float x = u.x * plotWidth();
        Lane best;
        float bestD = px(kLaneGrab);
        for (int i = 0; i < now.tones.count; ++i) {
            const auto& tone = now.tones.tone[static_cast<std::size_t>(i)];
            if (tone.hz < kLowHz || tone.hz > kHighHz)
                continue;
            const float d = std::abs(kFreqAxis.unit(tone.hz) * plotWidth() - x);
            if (d >= bestD)
                continue;
            bestD = d;
            best.midi = hba::dsp::hzToMidi(static_cast<double>(tone.hz));
            best.part = partOf(now, tone.hz);
        }
        return best;
    }
    // The part a lane drawn at `hz` belongs to.
    // Without the bend, which moves every tone together: a lane is the note it is set to.
    static int partOf(const Pictures& now, float hz) {
        const double bent = static_cast<double>(hz) / std::exp2(now.bendSt / 12.0);
        if (now.target == Target::harmonics)
            return kSeriesPart + std::max(1, static_cast<int>(std::lround(bent / now.pivotHz)));
        return ((static_cast<int>(std::lround(hba::dsp::hzToMidi(bent))) % 12) + 12) % 12;
    }

    // The lanes in the hand, where the drag has taken them: the moved note's, the root's, or the series.
    int heldLanes(const Pictures& now) const {
        if (grabPart_ < 0 || grabPart_ >= kSeriesPart)
            return grabPart_;
        if (grabPart_ == hand_.grabbedRoot())
            return now.rootClass;
        return ((grabPart_ + grabSteps_) % 12 + 12) % 12;
    }

    // A lane's drag: semitones from where it was taken, moving its note (the root's, the whole target) or the series.
    void moveLane(visage::Point u) {
        const double midi = hba::dsp::hzToMidi(static_cast<double>(kFreqAxis.value(u.x)));
        const int steps = static_cast<int>(std::lround(midi - grabMidi_));
        dragUnit_ = u;
        if (steps == grabSteps_)
            return;
        grabSteps_ = steps;
        const int root = hand_.grabbedRoot();
        if (grabPart_ >= kSeriesPart) {
            hand_.fundamental(static_cast<int>(std::lround(hba::dsp::hzToMidi(grabF0_))) + steps);
            return;
        }
        if (grabPart_ == root) {
            hand_.notes(root + steps, hand_.grabbedSet());
            return;
        }
        const auto bit = [root](int pc) { return 1u << static_cast<unsigned>(((pc - root) % 12 + 12) % 12); };
        const unsigned set = (hand_.grabbedSet() & ~bit(grabPart_)) | bit(grabPart_ + steps);
        hand_.notes(root, static_cast<std::uint16_t>(set));
    }

    void buildField() {
        auto& g = field_;
        g.setInsets(kInsetL, kInsetT, kInsetR, kInsetB);
        {
            // Pressed anywhere on the loom, Morph: a drag up pulls every partial further into its lane.
            auto h = hba::kit::handleY(context_.model, "Morph", ParamId::morph);
            h.fixedX = kMorphRail;
            h.follow = false;
            g.addHandle(std::move(h));
        }
        {
            auto h = hba::kit::handleX(context_.model, "Root", ParamId::root);
            h.place = [this](bool) {
                return visage::Point{kFreqAxis.unit(static_cast<float>(rootLaneHz())), kRootRow};
            };
            h.pick = [this](visage::Point u) {
                const double midi = hba::dsp::hzToMidi(static_cast<double>(kFreqAxis.value(u.x)));
                const int note = std::clamp(static_cast<int>(std::lround(midi)), kRootLaneMidi, kRootLaneMidi + 11);
                context_.model.set(ParamId::root, static_cast<float>(note - kRootLaneMidi));
            };
            h.grabOnly = true;
            h.shown = [this] { return pictured_->now().target != Target::sidechain; };
            g.addHandle(std::move(h));
        }
        {
            auto h = hba::kit::handleX(context_.model, "Reach", ParamId::reach);
            h.place = [this](bool played) {
                const float reach = played ? context_.model.played(static_cast<int>(ParamId::reach))
                                           : context_.model.get(ParamId::reach);
                const double hz = rootLaneHz() * std::exp2(static_cast<double>(reach) / 12.0);
                return visage::Point{kFreqAxis.unit(static_cast<float>(hz)), kReachRow};
            };
            h.pick = [this](visage::Point u) {
                const double st = std::abs(hba::dsp::hzToMidi(static_cast<double>(kFreqAxis.value(u.x))) -
                                           hba::dsp::hzToMidi(rootLaneHz()));
                const auto& range = cn::spec(ParamId::reach);
                context_.model.set(ParamId::reach, context_.model.throughRoutes(
                                                       ParamId::reach, std::clamp(st, static_cast<double>(range.min),
                                                                                  static_cast<double>(range.max))));
            };
            h.grabOnly = true;
            h.shown = [this] { return pictured_->now().target != Target::sidechain; };
            g.addHandle(std::move(h));
        }
        {
            auto h = hba::kit::handleX(context_.model, "Guard Below", ParamId::guardHz);
            h.xUnit = [](float hz) { return kFreqAxis.unit(hz); };
            h.xValue = [](float u) { return kFreqAxis.value(u); };
            h.fixedY = kGuardRow;
            h.grabOnly = true;
            h.shown = [this] { return flagOf(context_, ParamId::guard); };
            g.addHandle(std::move(h));
        }
        g.setParts({
            .at = [this](visage::Point u) { return laneAt(u).part; },
            .press =
                [this](int part, visage::Point u) {
                    const Pictures& now = pictured_->now();
                    hand_.grab(now);
                    grabPart_ = part;
                    grabMidi_ = hba::dsp::hzToMidi(static_cast<double>(kFreqAxis.value(u.x)));
                    grabSteps_ = 0;
                    grabF0_ = now.pivotHz;
                    dragUnit_ = u;
                },
            .drag = [this](visage::Point u) { moveLane(u); },
            .release =
                [this] {
                    hand_.finish();
                    grabPart_ = -1;
                },
        });
        g.watch = [this] { return drawKey(); };
        g.animate = [this] { return context_.model.sounding() || loomLive_ > 0; };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paintField(canvas, graph); };
        g.describe = [this](visage::Point u) {
            const double hz = static_cast<double>(kFreqAxis.value(u.x));
            std::string out = hzText(hz) + "  " + noteText(hba::dsp::hzToMidi(hz));
            const Pictures& now = pictured_->now();
            if (const Lane lane = laneAt(u); lane.part >= 0) {
                if (lane.part >= kSeriesPart)
                    return noteText(lane.midi) + "  \xc2\xb7  harmonic " + std::to_string(lane.part - kSeriesPart) +
                           "  \xc2\xb7  drag to move the series";
                if (lane.part == now.rootClass)
                    return noteText(lane.midi) + "  \xc2\xb7  the root  \xc2\xb7  drag to move every note";
                return noteText(lane.midi) + "  \xc2\xb7  drag to move every " + pitchClassText(lane.part);
            }
            if (now.guard && !law::aboveGuard(hz, now.guardHz, sampleRate())) {
                out += "  \xc2\xb7  under the guard: stays";
            } else {
                const double pull = law::pullOf(hz, now.tones, reachPlayed());
                out += pull < 0.02 ? std::string("  \xc2\xb7  stays")
                                   : "  \xc2\xb7  pulled " + pct(static_cast<float>(pull)) + " to the target";
            }
            const float age = kAgeAxis.value(u.y);
            if (age >= 0.05f) {
                char buf[24];
                std::snprintf(buf, sizeof buf, "  \xc2\xb7  %.1f s ago", static_cast<double>(age));
                out += buf;
            }
            return out;
        };
    }

    double rootLaneHz() const {
        return hba::dsp::midiToHz(kRootLaneMidi + static_cast<int>(std::lround(context_.model.get(ParamId::root))));
    }
    double sampleRate() const { return static_cast<double>(context_.model.visuals().engine.sampleRate); }
    double reachPlayed() const { return static_cast<double>(context_.model.played(static_cast<int>(ParamId::reach))); }

    // One row of the loom per kLoomRowSeconds while there is something to show; true when a row went in.
    bool weave() {
        const auto& e = context_.model.visuals().engine;
        loomClock_ += context_.dt;
        int rows = 0;
        while (loomClock_ >= kLoomRowSeconds && rows < kLoomRows) {
            loomClock_ -= kLoomRowSeconds;
            ++rows;
        }
        loomClock_ = std::min(loomClock_, kLoomRowSeconds);
        bool woven = false;
        for (int r = 0; r < rows && (e.active || loomLive_ > 0); ++r) {
            LoomRow& row = loom_[static_cast<std::size_t>(loomHead_)];
            loomLive_ -= row.live ? 1 : 0;
            row = {};
            if (e.active) {
                row.in = e.spectrumIn;
                for (int a = 0; a < e.arcCount; ++a) {
                    const auto& arc = e.arc[static_cast<std::size_t>(a)];
                    if (arc.level <= 0.0f)
                        continue;
                    row.hz[static_cast<std::size_t>(row.count)] = arc.playedHz;
                    row.db[static_cast<std::size_t>(row.count++)] = 20.0f * std::log10(arc.level);
                }
                row.live = true;
                ++loomLive_;
            }
            loomHead_ = (loomHead_ + 1) % kLoomRows;
            woven = true;
        }
        return woven;
    }

    void paintField(visage::Canvas& canvas, Graph& graph) {
        const auto& t = context_.theme;
        const auto& e = context_.model.visuals().engine;
        const Pictures& now = pictured_->now();
        const float x0 = graph.plotX(), y0 = graph.plotY(), w = graph.plotW(), h = graph.plotH();
        const float thin = std::max(1.0f, px(1.0f));
        const std::vector<hba::kit::GridLine> ages{{0.0f, "now", true}, {1.0f, "1 s", false}, {2.0f, "2 s", false}};
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz), kAgeAxis, ages);
        hba::kit::drawCaption(canvas, graph, "THE FIELD  \xc2\xb7  EVERY PARTIAL AND WHERE IT IS GOING");

        // Each tone's lane glows as far as its pull reaches: its own kernel (law::kernel, one Reach wide at 61%),
        // as heavy as the tone.
        const double reach = reachPlayed();
        Key pk;
        pk(pictured_->key())(reach)(now.morph);
        if (pk.asFloat() != pullKey_) {
            pullKey_ = pk.asFloat();
            pull_.setDimensions(kPullColumns, 1);
            double heaviest = 1.0e-9;
            for (int i = 0; i < now.tones.count; ++i)
                heaviest = std::max(heaviest, static_cast<double>(now.tones.tone[static_cast<std::size_t>(i)].weight));
            for (int c = 0; c < kPullColumns; ++c) {
                const double hz = static_cast<double>(
                    kFreqAxis.value((static_cast<float>(c) + 0.5f) / static_cast<float>(kPullColumns)));
                const bool moves = !now.guard || law::aboveGuard(hz, now.guardHz, sampleRate());
                double glow = 0.0;
                for (int i = 0; moves && i < now.tones.count; ++i) {
                    const auto& tone = now.tones.tone[static_cast<std::size_t>(i)];
                    glow =
                        std::max(glow, static_cast<double>(tone.weight) / heaviest *
                                           law::kernel(law::semitonesBetween(hz, static_cast<double>(tone.hz)), reach));
                }
                pull_.set(c, 0, static_cast<float>(glow * (0.3 + 0.7 * now.morph)));
            }
        }
        canvas.setColor(visage::Brush::horizontal(pullRamp()));
        canvas.heatMap(pull_, x0, y0, w, h);

        // The cloth and the threads, oldest at the top.
        cloth_.setDimensions(kSpectrumBins, kLoomRows);
        threads_.setDimensions(kThreadColumns, kLoomRows);
        cloth_.clear();
        threads_.clear();
        for (int r = 0; r < kLoomRows; ++r) {
            const LoomRow& row = loom_[static_cast<std::size_t>((loomHead_ + r) % kLoomRows)];
            if (!row.live)
                continue;
            for (int b = 0; b < kSpectrumBins; ++b)
                cloth_.set(b, r, lit(row.in[static_cast<std::size_t>(b)], kClothFloorDb));
            for (int a = 0; a < row.count; ++a) {
                const float v = lit(row.db[static_cast<std::size_t>(a)], kThreadFloorDb);
                const float u = kFreqAxis.unit(row.hz[static_cast<std::size_t>(a)]);
                if (v <= 0.0f || u < 0.0f || u >= 1.0f)
                    continue;
                const int c = static_cast<int>(u * static_cast<float>(kThreadColumns));
                for (const auto [dc, k] : {std::pair{0, 1.0f}, {-1, 0.5f}, {1, 0.5f}, {-2, 0.16f}, {2, 0.16f}}) {
                    if (c + dc < 0 || c + dc >= kThreadColumns)
                        continue;
                    float& cell = threads_.at(c + dc, r);
                    cell = std::max(cell, v * k);
                }
            }
        }
        canvas.setColor(visage::Brush::horizontal(clothRamp()));
        canvas.heatMap(cloth_, x0, y0, w, h);
        canvas.setColor(visage::Brush::horizontal(threadRamp()));
        canvas.heatMap(threads_, x0, y0, w, h);

        // The tones' lanes, as bright as they pull; the root's brightest, the one in the hand (and its octaves)
        // brighter still.
        const int touched = graph.heldPart() >= 0 ? heldLanes(now) : graph.hoveredPart();
        for (int i = 0; i < now.tones.count; ++i) {
            const auto& tone = now.tones.tone[static_cast<std::size_t>(i)];
            if (tone.hz < kLowHz || tone.hz > kHighHz)
                continue;
            const int part = partOf(now, tone.hz);
            const bool root = now.target == Target::notes && part == now.rootClass;
            const bool hand = part == touched;
            // The rest of a series moves with the harmonic in the hand; past the 16th they crowd into a haze.
            const bool along = !hand && touched >= kSeriesPart && part - kSeriesPart <= 16;
            const float x = graph.toX(kFreqAxis.unit(tone.hz));
            if (hand) {
                canvas.setColor(hba::ui::colour::withAlpha(targetColour(), graph.heldPart() >= 0 ? 0.16f : 0.09f));
                canvas.rectangle(x - px(kLaneGrab), y0, px(kLaneGrab) * 2.0f, h);
            }
            vline(canvas, x, y0, h, hand ? thin * 2.0f : thin,
                  hba::ui::colour::withAlpha(targetColour(), hand    ? 0.9f
                                                             : root  ? 0.46f
                                                             : along ? 0.2f + 0.2f * tone.weight
                                                                     : 0.08f + 0.16f * tone.weight));
        }
        // While a lane is in the hand, what the target has become, beside the pointer.
        if (graph.heldPart() >= 0) {
            const std::string said = targetLine(context_);
            const float x = graph.toX(dragUnit_.x), y = graph.toY(dragUnit_.y);
            hba::kit::drawDescription(canvas, context_, said, x, y, graph.width(), graph.height());
        }

        if (now.guard) {
            const float cutX = graph.toX(kFreqAxis.unit(static_cast<float>(now.guardSplitHz)));
            canvas.setColor(t.bgA(0.55f));
            canvas.rectangle(x0, y0, std::max(0.0f, cutX - x0), h);
            vline(canvas, cutX, y0, h, thin, hba::ui::colour::withAlpha(targetColour(), 0.45f));
            char buf[32];
            std::snprintf(buf, sizeof buf, "GUARD %.0f HZ", now.guardHz);
            const float gx = graph.toX(kFreqAxis.unit(static_cast<float>(now.guardHz)));
            caps(canvas, context_, buf, gx + px(9.0f), graph.toY(kGuardRow) - px(6.0f), px(12.0f), 0.55f, 7.5f);
        }

        // Reach: how far either side of the root's lane its pull still holds a partial (one Reach, the kernel's
        // width), with the handle at its edge.
        if (now.target != Target::sidechain) {
            const auto rootHz = static_cast<float>(rootLaneHz());
            const auto set = static_cast<double>(context_.model.get(ParamId::reach));
            const float xl = graph.toX(kFreqAxis.unit(static_cast<float>(rootHz * std::exp2(-set / 12.0))));
            const float xr = graph.toX(kFreqAxis.unit(static_cast<float>(rootHz * std::exp2(set / 12.0))));
            const float yr = graph.toY(kReachRow);
            canvas.setColor(hba::ui::colour::withAlpha(targetColour(), 0.55f));
            canvas.rectangle(xl, yr - thin * 0.5f, xr - xl, thin);
            canvas.rectangle(xl - thin * 0.5f, yr - px(4.0f), thin, px(8.0f));
            const float xRoot = graph.toX(kFreqAxis.unit(rootHz));
            vline(canvas, xRoot, graph.toY(kRootRow), yr - graph.toY(kRootRow), thin,
                  hba::ui::colour::withAlpha(targetColour(), 0.6f));
            const int pc = static_cast<int>(std::lround(context_.model.get(ParamId::root)));
            caps(canvas, context_,
                 "ROOT " + std::string(choices::root[static_cast<std::size_t>(std::clamp(pc, 0, 11))]),
                 xRoot + px(9.0f), graph.toY(kRootRow) - px(6.0f), px(12.0f), 0.62f, 7.5f);
            char buf[24];
            std::snprintf(buf, sizeof buf, "REACH %.1f ST", set);
            caps(canvas, context_, buf, xr + px(9.0f), yr - px(6.0f), px(12.0f), 0.62f, 7.5f);
        }

        // Morph's rail: how far the partials go, from staying (bottom) to their tones (top).
        {
            const float xm = graph.toX(kMorphRail);
            const float morph = context_.model.get(ParamId::morph);
            canvas.setColor(t.inkA(0.1f));
            canvas.rectangle(xm - thin * 0.5f, y0, thin, h);
            canvas.setColor(hba::ui::colour::withAlpha(moveColour(), 0.7f));
            canvas.rectangle(xm - thin, graph.toY(morph), thin * 2.0f, graph.toY(0.0f) - graph.toY(morph));
            caps(canvas, context_, "MORPH", xm - px(64.0f), y0 - px(17.0f), px(12.0f), 0.5f, 7.5f, visage::Font::kRight,
                 px(64.0f) + thin);
        }

        // Now: each partial where it plays, a tick where it came from, and a ring at the tone it heads for.
        if (e.active) {
            const float dot = px(3.0f);
            const float yNow = graph.toY(0.0f) - dot - px(1.0f);
            for (int a = 0; a < e.arcCount; ++a) {
                const auto& arc = e.arc[static_cast<std::size_t>(a)];
                if (arc.level <= 0.0f)
                    continue;
                const float v = lit(20.0f * std::log10(arc.level), kThreadFloorDb);
                if (v <= 0.05f)
                    continue;
                const float x1 = graph.toX(kFreqAxis.unit(arc.playedHz));
                const float xf = graph.toX(kFreqAxis.unit(arc.fromHz));
                const float xt = graph.toX(kFreqAxis.unit(arc.towardHz));
                if (std::abs(x1 - xf) > px(1.5f)) {
                    canvas.setColor(t.inkA(0.4f * v));
                    canvas.rectangle(xf - thin * 0.5f, yNow - px(4.0f), thin, px(8.0f));
                    canvas.setColor(hba::ui::colour::withAlpha(moveColour(), 0.35f * v));
                    canvas.rectangle(std::min(xf, x1), yNow - thin * 0.5f, std::abs(x1 - xf), thin);
                }
                if (std::abs(xt - x1) > px(2.0f)) {
                    canvas.setColor(hba::ui::colour::withAlpha(targetColour(), 0.75f * v));
                    canvas.ring(xt - dot * 1.4f, yNow - dot * 1.4f, dot * 2.8f, thin);
                }
                canvas.setColor(hba::ui::colour::withAlpha(moveColour(), 0.35f + 0.65f * v));
                canvas.circle(x1 - dot, yNow - dot, dot * 2.0f);
            }
        } else if (loomLive_ == 0) {
            caps(canvas, context_,
                 "PLAY AUDIO THROUGH IT, OR AN AUDITION LOOP (OUTPUT): ITS PARTIALS GLIDE INTO THE LANES",
                 x0 + px(12.0f), graph.toY(0.56f) - px(6.0f), px(12.0f), 0.42f, 8.5f);
            caps(
                canvas, context_,
                now.target == Target::sidechain
                    ? std::string("THE SIDECHAIN'S PARTIALS ARE THE LANES")
                    : std::string(
                          "DRAG A LANE TO MOVE ITS NOTE  \xc2\xb7  THE ROOT'S MOVES THEM ALL  \xc2\xb7  CLICK A KEY TO "
                          "ADD OR TAKE OUT A NOTE"),
                x0 + px(12.0f), graph.toY(0.44f) - px(6.0f), px(12.0f), 0.42f, 8.5f);
        }
    }

    void drawSummary(visage::Canvas& canvas) {
        auto& m = context_.model;
        std::string line =
            targetLine(context_) + "  \xc2\xb7  " +
            (flagOf(context_, ParamId::hold) ? std::string("Held") : "Morph " + pct(m.get(ParamId::morph)));
        if (m.get(ParamId::echo) > 1.0e-4f)
            line += "  \xc2\xb7  Echo " + hba::kit::choiceName(context_, static_cast<int>(ParamId::echoTime));
        text(canvas, context_, line, px(kMarginX), px(16.0f), px(480.0f), px(18.0f), 12.6f, 0.82f, Weight::medium);
    }

    void drawKeys(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const auto& e = context_.model.visuals().engine;
        const Pictures& now = pictured_->now();
        const float y = px(kKeysY), h = px(kKeysH);
        canvas.setColor(t.inkA(0.03f));
        canvas.rectangle(plotLeft(), y, plotWidth(), h);
        std::array<float, 12> lit{};
        if (now.target == Target::notes) {
            for (int pc = 0; pc < 12; ++pc)
                lit[static_cast<std::size_t>(pc)] = ((now.classes >> pc) & 1u) != 0u ? 1.0f : 0.0f;
        }
        // A Harmonics or Sidechain target lights the keys its tones fall on.
        std::array<float, kTopKey + 1> litKey{};
        if (now.target != Target::notes)
            for (int i = 0; i < now.tones.count; ++i) {
                const auto& tone = now.tones.tone[static_cast<std::size_t>(i)];
                const int note = static_cast<int>(std::lround(hba::dsp::hzToMidi(static_cast<double>(tone.hz))));
                if (note >= 0 && note <= kTopKey)
                    litKey[static_cast<std::size_t>(note)] =
                        std::max(litKey[static_cast<std::size_t>(note)], tone.weight);
            }
        for (int note = kLowKey; note <= kTopKey; ++note) {
            auto b = keyBounds(note);
            const float x0 = std::max(b.x(), plotLeft());
            const float x1 = std::min(b.right(), plotLeft() + plotWidth());
            if (x1 <= x0)
                continue;
            const int pc = note % 12;
            const float on = now.target == Target::notes ? lit[static_cast<std::size_t>(pc)]
                                                         : litKey[static_cast<std::size_t>(note)];
            const bool black = isBlack(note);
            const float gap = std::max(0.5f, px(0.6f));
            canvas.setColor(black ? t.inkA(0.025f) : t.inkA(0.075f));
            canvas.rectangle(x0 + gap * 0.5f, y + (black ? 0.0f : px(4.0f)), x1 - x0 - gap,
                             h - (black ? px(4.0f) : px(4.0f)));
            if (on > 0.0f) {
                const bool root = pc == now.rootClass;
                canvas.setColor(
                    hba::ui::colour::withAlpha(targetColour(), (root ? 0.85f : 0.45f) * (0.4f + 0.6f * on)));
                canvas.rectangle(x0 + gap * 0.5f, y + (black ? 0.0f : px(4.0f)), x1 - x0 - gap, h - px(4.0f));
            }
            if (((e.heldClasses >> pc) & 1u) != 0u && note == e.lowestHeld) {
                canvas.setColor(moveColour());
                canvas.rectangle(x0 + gap * 0.5f, y + h - px(3.0f), x1 - x0 - gap, px(3.0f));
            } else if (((e.heldClasses >> pc) & 1u) != 0u) {
                canvas.setColor(hba::ui::colour::withAlpha(moveColour(), 0.55f));
                canvas.rectangle(x0 + gap * 0.5f, y + h - px(2.0f), x1 - x0 - gap, px(2.0f));
            }
            if (pc == 0 && note >= 24 && note <= 120) {
                text(canvas, context_, hba::core::midiNoteName(note, false), x0 - px(1.0f), y + h - px(13.0f),
                     px(24.0f), px(12.0f), 7.2f, 0.45f, Weight::regular);
            }
        }
    }

    void drawMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const Pictures& p = pictured_->now();
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const float w = colW - px(96.0f), h = px(kMiniH);
        const float line = std::max(1.0f, px(1.3f));

        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float bright = on ? 1.0f : lerp(0.52f, 0.88f, glow_[static_cast<std::size_t>(i)].value);
            const float x = stationX(i) - w * 0.5f, y = px(kMiniY);

            switch (st.focus) {
            case Focus::glide: {
                // The pitch map's largest share for each input pitch: the staircase a full Morph makes.
                canvas.setColor(t.inkA(0.12f * bright));
                canvas.segment(x, y + h, x + w, y, line * 0.7f, true);
                float px0 = 0.0f, py0 = 0.0f;
                for (int k = 0; k < kMapPoints; k += 2) {
                    const auto& col = p.map[static_cast<std::size_t>(k)];
                    int best = 0;
                    for (int s = 1; s < col.count; ++s)
                        if (col.share[static_cast<std::size_t>(s)] > col.share[static_cast<std::size_t>(best)])
                            best = s;
                    const float u = static_cast<float>(k) / static_cast<float>(kMapPoints - 1);
                    const float v = col.count > 0 ? kMapAxis.unit(col.pitch[static_cast<std::size_t>(best)]) : u;
                    const float xx = x + u * w, yy = y + h - std::clamp(v, 0.0f, 1.0f) * h;
                    if (k > 0) {
                        canvas.setColor(hba::ui::colour::withAlpha(moveColour(), 0.92f * bright));
                        canvas.segment(px0, py0, xx, yy, line, true);
                    }
                    px0 = xx;
                    py0 = yy;
                }
                break;
            }
            case Focus::target: {
                const float kw = w / 12.0f;
                for (int pc = 0; pc < 12; ++pc) {
                    const bool in = p.target == Target::notes ? ((p.classes >> pc) & 1u) != 0u : false;
                    const bool root = pc == p.rootClass;
                    const float bh = isBlack(pc) ? h * 0.55f : h * 0.8f;
                    canvas.setColor(in || root
                                        ? hba::ui::colour::withAlpha(targetColour(), (root ? 0.95f : 0.6f) * bright)
                                        : t.inkA(0.10f * bright));
                    canvas.rectangle(x + kw * static_cast<float>(pc) + px(1.0f), y + h - bh, kw - px(2.0f), bh);
                }
                break;
            }
            case Focus::stack: {
                // The voices rising out of the partial, as the Stack page draws them.
                double lo = -3.0, hi = 9.0;
                for (int k = 1; k < p.voiceCount; ++k) {
                    lo = std::min(lo, p.voices[static_cast<std::size_t>(k)].semitones - 1.0);
                    hi = std::max(hi, p.voices[static_cast<std::size_t>(k)].semitones + 1.0);
                }
                const auto yOf = [&](double st) { return y + h - static_cast<float>((st - lo) / (hi - lo)) * h; };
                canvas.setColor(t.inkA((p.voices[0].level > 1.0e-3 ? 0.5f : 0.12f) * bright));
                canvas.rectangle(x, yOf(0.0) - line * 0.5f, w, line);
                for (int k = 1; k < p.voiceCount; ++k) {
                    const auto& voice = p.voices[static_cast<std::size_t>(k)];
                    float px0 = x, py0 = yOf(0.0);
                    for (int step = 1; step <= 24; ++step) {
                        const double sec = 2.0 * step / 24.0;
                        const float xx = x + w * static_cast<float>(step) / 24.0f;
                        const float yy = yOf(voice.semitones * law::bloomRisen(sec - voice.entersSec, p.bloomSec));
                        canvas.setColor(hba::ui::colour::withAlpha(moveColour(), 0.92f * bright));
                        canvas.segment(px0, py0, xx, yy, line, true);
                        px0 = xx;
                        py0 = yy;
                    }
                }
                break;
            }
            case Focus::echo: {
                hline(canvas, x, y + h - px(2.0f), w, 1.0f, t.inkA(0.14f * bright));
                const double span = p.echoSeconds * std::max(4, p.repeatCount + 1);
                for (int k = 0; k < p.repeatCount; ++k) {
                    const auto& r = p.repeats[static_cast<std::size_t>(k)];
                    const float bx = x + static_cast<float>(r.seconds / span) * w;
                    if (bx > x + w)
                        break;
                    const float u =
                        std::clamp((static_cast<float>(r.louderDb) - kRepeatFloorDb) / -kRepeatFloorDb, 0.0f, 1.0f);
                    const float bh = std::max(px(2.0f), u * (h - px(4.0f)));
                    canvas.setColor(hba::ui::colour::withAlpha(moveColour(), (p.send > 1.0e-6 ? 0.9f : 0.3f) * bright));
                    canvas.rectangle(bx - px(2.0f), y + h - px(2.0f) - bh, px(4.0f), bh);
                }
                break;
            }
            case Focus::output: {
                auto& d = minis_[static_cast<std::size_t>(i)];
                if (d.numPoints() != kCurvePoints)
                    d.setNumPoints(kCurvePoints);
                for (int k = 0; k < kCurvePoints; ++k)
                    d[k] = std::clamp(0.5f - p.tiltDb[static_cast<std::size_t>(k)] / 24.0f, 0.04f, 0.96f);
                canvas.setColor(t.inkA(0.88f * bright));
                canvas.graphLine(d, x, y, w, h * 0.7f, line);
                const auto& v = m.visuals();
                const float u = std::clamp((std::max(v.peakDbLeft, v.peakDbRight) + 60.0f) / 60.0f, 0.0f, 1.0f);
                canvas.setColor(t.inkA(0.10f));
                canvas.rectangle(x, y + h - px(3.0f), w, px(3.0f));
                canvas.setColor(hba::ui::colour::withAlpha(t.accent, 0.92f * bright));
                canvas.rectangle(x, y + h - px(3.0f), w * u, px(3.0f));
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
            const float glow = glow_[static_cast<std::size_t>(i)].value;
            const float cx = stationX(i);
            if (!on && glow > 0.01f) {
                canvas.setColor(t.inkA(0.04f * glow));
                canvas.roundedRectangle(cx - colW * 0.44f, px(kMiniY - 2.0f), colW * 0.88f,
                                        px(kStationLine + 42.0f - kMiniY), px(5.0f));
            }
            if (on) {
                canvas.setColor(st.focus == Focus::target ? targetColour() : t.accent);
                canvas.rectangle(cx - colW * 0.36f, y - px(1.0f), colW * 0.72f, px(2.0f));
            }
            text(canvas, context_, st.name, cx - colW * 0.5f, y + px(7.0f), colW, px(16.0f), 11.2f,
                 on ? 0.98f : lerp(0.58f, 0.90f, glow), on ? Weight::semibold : Weight::medium, visage::Font::kCenter);
            text(canvas, context_, stationValue(context_, st.focus), cx - colW * 0.5f, y + px(24.0f), colW, px(14.0f),
                 9.5f, on ? 0.74f : lerp(0.42f, 0.66f, glow), Weight::regular, visage::Font::kCenter);
        }
    }

    float stationX(int i) const {
        return px(kMarginX + kStageW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }

    int stationAt(float x, float y) const {
        if (y < px(kMiniY - 6.0f) || y > px(kStationLine + 44.0f))
            return -1;
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const int i = static_cast<int>(std::floor((x - px(kMarginX)) / colW));
        return i >= 0 && i < kStationCount ? i : -1;
    }

    float drawKey() {
        auto& m = context_.model;
        const auto& e = m.visuals().engine;
        Key k;
        k(static_cast<double>(context_.focus))(m.wiredKey())(m.sounding() ? 1.0 : 0.0)(pictured_->key())(
            static_cast<double>(e.heldClasses))(static_cast<double>(e.lowestHeld))(e.active ? 1.0 : 0.0);
        for (const auto id :
             {ParamId::target, ParamId::notes, ParamId::root, ParamId::octave, ParamId::hold, ParamId::morph,
              ParamId::echo, ParamId::echoTime, ParamId::mix, ParamId::limit, ParamId::guard, ParamId::guardHz})
            k(static_cast<double>(m.get(id)));
        const auto& v = m.visuals();
        for (const float db : {v.peakDbLeft, v.peakDbRight})
            k(std::round(static_cast<double>(std::max(db, -90.0f))));
        return k.asFloat();
    }

    std::shared_ptr<Pictured> pictured_;
    // Before the Field: a drag it ends as it goes away still has the hand to end it with.
    TargetHand hand_;
    int grabPart_ = -1, grabSteps_ = 0;
    double grabMidi_ = 0.0, grabF0_ = 0.0;
    visage::Point dragUnit_{};
    std::unique_ptr<visage::Frame> sourceStrip_;
    Graph field_;
    std::array<LoomRow, kLoomRows> loom_{};
    int loomHead_ = 0;
    int loomLive_ = 0;
    float loomClock_ = 0.0f;
    visage::HeatMapData cloth_, threads_, pull_;
    float pullKey_ = -1.0f;
    std::vector<Hotspot*> keys_;
    std::vector<Hotspot*> stations_;
    float syncedKey_ = -1.0f;
    std::array<Smooth, kStationCount> glow_{};
    std::array<visage::GraphData, kStationCount> minis_{};
    int hover_ = -1;
    float drawnKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context, std::shared_ptr<Pictured> pictured) {
    return std::make_unique<Stage>(context, std::move(pictured));
}

} // namespace cn::ui
