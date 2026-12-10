// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum's stage, played live:
//   - The Field: the spectrum coming in (shade) and going out (light) on one log-frequency axis, the target's tones
//     as blue lines, and every partial being moved as an arc from where it is in the input to where it plays now,
//     with a ring at the tone it is heading for. The Low Guard's split is a handle; below it nothing moves.
//   - The keyboard under it, on the same axis: the target's notes lit, the notes MIDI holds marked; a press sets
//     the root.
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
using hba::kit::Graph;
using hba::kit::Hotspot;
using hba::kit::lerp;
using hba::kit::Smooth;
using Look = hba::kit::Trace::Look;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kFieldY = 46.0f, kFieldH = 216.0f;
constexpr float kInsetL = 40.0f, kInsetT = 26.0f, kInsetR = 14.0f, kInsetB = 18.0f;
constexpr float kKeysY = kFieldY + kFieldH + 2.0f, kKeysH = 24.0f;
constexpr float kMiniY = 304.0f, kMiniH = 44.0f, kStationLine = 358.0f;
constexpr Axis kDbAxis{kSpectrumFloorDb, 0.0f};
// The keyboard's notes: every one whose middle is on the Field's axis.
constexpr int kLowKey = 23;  // B0, 30.9 Hz
constexpr int kTopKey = 134; // D10, 18.8 kHz

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Glide", Focus::glide},
    {"Target", Focus::target},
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
        : Panel(ctx), pictured_(std::move(pictured)),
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
            keys_.push_back(&add<Hotspot>(ctx, [this, pc] { return keyName(pc); }, [this, pc] { setRoot(pc); }));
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
        bool moving = false;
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
            setRoot(note % 12);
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

    std::string keyName(int pc) const {
        const Pictures& now = pictured_->now();
        std::string n = pitchClassText(pc);
        if (pc == now.rootClass)
            n += ", the root";
        else if (now.target == Target::notes && ((now.classes >> pc) & 1u) != 0u)
            n += ", in the target";
        return n + ". Sets the root";
    }

    void setRoot(int pc) {
        context_.model.begin(ParamId::root);
        context_.model.set(ParamId::root, static_cast<float>(pc));
        context_.model.end(ParamId::root);
    }

    void buildField() {
        auto& g = field_;
        g.setInsets(kInsetL, kInsetT, kInsetR, kInsetB);
        {
            auto h = hba::kit::handleX(context_.model, "Guard Below", ParamId::guardHz);
            h.xUnit = [](float hz) { return kFreqAxis.unit(hz); };
            h.xValue = [](float u) { return kFreqAxis.value(u); };
            h.fixedY = 0.12f;
            h.grabOnly = true;
            h.shown = [this] { return flagOf(context_, ParamId::guard); };
            g.addHandle(std::move(h));
        }
        g.watch = [this] { return drawKey(); };
        g.animate = [this] { return context_.model.sounding(); };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paintField(canvas, graph); };
        g.describe = [this](visage::Point u) {
            const double hz = static_cast<double>(kFreqAxis.value(u.x));
            std::string out = hzText(hz) + "  " + noteText(hba::dsp::hzToMidi(hz));
            const Pictures& now = pictured_->now();
            for (int i = 0; i < now.tones.count; ++i)
                if (std::abs(law::semitonesBetween(
                        hz, static_cast<double>(now.tones.tone[static_cast<std::size_t>(i)].hz))) < 0.25) {
                    out += "  \xc2\xb7  a target tone";
                    break;
                }
            return out;
        };
    }

    void paintField(visage::Canvas& canvas, Graph& graph) {
        const auto& t = context_.theme;
        const auto& e = context_.model.visuals().engine;
        const Pictures& now = pictured_->now();
        const std::vector<hba::kit::GridLine> ys{
            {-72.0f, "-72", false}, {-48.0f, "-48", false}, {-24.0f, "-24", false}, {0.0f, "0 dB", true}};
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz), kDbAxis, ys);
        hba::kit::drawCaption(canvas, graph, "THE FIELD  \xc2\xb7  EVERY PARTIAL AND WHERE IT IS GOING");
        const float thin = std::max(1.0f, px(1.0f));

        if (now.guard) {
            const float cutX = graph.toX(kFreqAxis.unit(static_cast<float>(now.guardHz)));
            canvas.setColor(hba::ui::colour::withAlpha(targetColour(), 0.07f));
            canvas.rectangle(graph.plotX(), graph.plotY(), std::max(0.0f, cutX - graph.plotX()), graph.plotH());
            vline(canvas, cutX, graph.plotY(), graph.plotH(), thin, hba::ui::colour::withAlpha(targetColour(), 0.4f));
        }
        // The target's tones, as bright as they pull.
        for (int i = 0; i < now.tones.count; ++i) {
            const auto& tone = now.tones.tone[static_cast<std::size_t>(i)];
            if (tone.hz < kLowHz || tone.hz > kHighHz)
                continue;
            const int pc =
                ((static_cast<int>(std::lround(hba::dsp::hzToMidi(static_cast<double>(tone.hz)))) % 12) + 12) % 12;
            vline(canvas, graph.toX(kFreqAxis.unit(tone.hz)), graph.plotY(), graph.plotH(), thin,
                  hba::ui::colour::withAlpha(targetColour(), pc == now.rootClass ? 0.42f : 0.10f + 0.2f * tone.weight));
        }

        if (e.active) {
            Curve in{}, out{};
            for (int i = 0; i < kCurvePoints; ++i) {
                in[static_cast<std::size_t>(i)] = binsAt(e.spectrumIn, gridHz(i));
                out[static_cast<std::size_t>(i)] = binsAt(e.spectrumOut, gridHz(i));
            }
            inTrace_.set(in, kSpectrumFloorDb, 0.0f);
            inTrace_.draw(canvas, graph, Look::shade, 0.0f);
            outTrace_.set(out, kSpectrumFloorDb, 0.0f);
            outTrace_.draw(canvas, graph, Look::light, -1.0f, 0.85f);

            // Each partial moved: an arc from where it is to where it plays, a ring at the tone it heads for while
            // it is still on its way.
            const float dot = px(3.2f);
            for (int a = 0; a < e.arcCount; ++a) {
                const auto& arc = e.arc[static_cast<std::size_t>(a)];
                if (arc.level <= 0.0f)
                    continue;
                const float db = 20.0f * std::log10(std::max(arc.level, 1.0e-6f));
                if (db < kSpectrumFloorDb + 6.0f)
                    continue;
                const float y = graph.toY(kDbAxis.unit(db));
                const float x0 = graph.toX(kFreqAxis.unit(arc.fromHz));
                const float x1 = graph.toX(kFreqAxis.unit(arc.playedHz));
                const float xt = graph.toX(kFreqAxis.unit(arc.towardHz));
                const float strength = std::clamp((db - kSpectrumFloorDb) / -kSpectrumFloorDb, 0.2f, 1.0f);
                const float lift = std::min(std::abs(x1 - x0) * 0.5f, px(26.0f));
                if (std::abs(x1 - x0) > px(1.5f)) {
                    visage::Path p;
                    p.moveTo(x0, y);
                    constexpr int kSteps = 14;
                    for (int s = 1; s <= kSteps; ++s) {
                        const float u = static_cast<float>(s) / kSteps;
                        p.lineTo(x0 + (x1 - x0) * u, y - lift * 4.0f * u * (1.0f - u));
                    }
                    canvas.setColor(hba::ui::colour::withAlpha(moveColour(), 0.55f * strength));
                    canvas.stroke(p, 0.0f, 0.0f, width(), height(), std::max(1.0f, px(1.4f)), visage::Path::Join::Round,
                                  visage::Path::EndCap::Round);
                    canvas.setColor(t.inkA(0.35f * strength));
                    canvas.circle(x0 - dot * 0.6f, y - dot * 0.6f, dot * 1.2f);
                }
                if (std::abs(xt - x1) > px(2.0f)) {
                    canvas.setColor(hba::ui::colour::withAlpha(targetColour(), 0.7f * strength));
                    canvas.ring(xt - dot * 1.4f, y - dot * 1.4f, dot * 2.8f, std::max(1.0f, px(1.0f)));
                }
                canvas.setColor(hba::ui::colour::withAlpha(moveColour(), strength));
                canvas.circle(x1 - dot, y - dot, dot * 2.0f);
            }
        } else {
            caps(canvas, context_, "PLAY AUDIO THROUGH IT: ITS PARTIALS WILL GLIDE TO THE BLUE LINES",
                 graph.plotX() + graph.px(12.0f), graph.toY(kDbAxis.unit(-36.0f)) - graph.px(6.0f), graph.px(12.0f),
                 0.42f, 8.5f);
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
    std::unique_ptr<visage::Frame> sourceStrip_;
    Graph field_;
    hba::kit::Trace inTrace_, outTrace_;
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
