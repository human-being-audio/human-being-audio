// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Resolvent's deck: five station pages in the studio's grammar (choices left, the picture that is the control in the
// centre, compact values right), each picture drawn from the laws the engine plays (cn/dsp_law.h):
//   - Glide  (where each pitch goes: the share-out of a lone partial, with Morph, Reach and Shift as handles)
//   - Target (the harmony: twelve keys that set the root, and the target's tones over the spectrum coming in)
//   - Stack  (one partial and the voices it is also sung at, rising with Bloom and coming in with Strum)
//   - Echo   (the repeats: their times, levels, Echo Tilt's slope and Climb's steps)
//   - Output (the output tilt over the spectrum going out and the Low Guard's split)
// then Motion Mod 1..4, the matrix, the responses and the library.
#include "panels.h"
#include "pictures.h"

#include <hba/dsp/gain.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/svf_response.h>
#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/pads.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace cn::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftX;
using hba::kit::kRightW;
using hba::kit::kRightX;
using hba::kit::kValuePitch;
using hba::kit::kValueTop;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string pct(double v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0)));
    return buf;
}

Target targetOf(const Context& ctx) { return static_cast<Target>(choiceOf(ctx, ParamId::target)); }

// The row the Glide page's Reach and Shift handles stand on: the target's root in the octave above middle C.
double rootRow(const Pictures& p) { return 60.0 + static_cast<double>(p.rootClass); }

// The pitch a partial at MIDI `m` plays heading for `targetHz` at a Morph of `morph`, the rest as `p` has it.
double playedPitch(const Pictures& p, double m, double targetHz, double morph) {
    const double hz = hba::dsp::midiToHz(m);
    return m + 12.0 * std::log2(law::playedRatio(hz, law::semitonesBetween(hz, targetHz), morph, p.shift, p.stretch,
                                                 p.pivotHz));
}

// The tone a partial at `m` sends the largest share of itself to.
double leadTarget(const Pictures& p, double m) {
    const auto shares = law::sharesOf(hba::dsp::midiToHz(m), p.tones, p.reach);
    int best = 0;
    for (int s = 1; s < shares.count; ++s)
        if (shares.share[static_cast<std::size_t>(s)].share > shares.share[static_cast<std::size_t>(best)].share)
            best = s;
    return static_cast<double>(shares.share[static_cast<std::size_t>(best)].hz);
}

// Where the Morph handle stands: a third of the way from the root row to the next tone up, a pitch that heads for
// the root.
double morphProbe(const Pictures& p) {
    const double root = rootRow(p);
    double next = root + 12.0;
    for (int i = 0; i < p.tones.count; ++i) {
        const double m = hba::dsp::hzToMidi(static_cast<double>(p.tones.tone[static_cast<std::size_t>(i)].hz));
        if (m > root + 0.5 && m < next)
            next = m;
    }
    return root + (next - root) / 3.0;
}

std::unique_ptr<Page> glidePage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "GLIDE  \xc2\xb7  WHERE EACH PITCH GOES", [&ctx] {
        return flagOf(ctx, ParamId::hold) ? std::string("Held") : pct(ctx.model.get(ParamId::morph)) + " moved";
    });
    Page& p = *page;
    p.setRole("Every partial glides toward the nearest tones of the target and keeps its level.");
    p.toggle(ParamId::hold, "Hold the partials");

    auto& g = p.display();
    g.setInsets(40.0f, 24.0f, 12.0f, 20.0f);
    const auto yUnit = [](double pitch) { return kMapAxis.unit(static_cast<float>(pitch)); };
    {
        auto h = hba::kit::handleY(ctx.model, "Morph", ParamId::morph);
        h.shown = [pictured] { return pictured->now().tones.count > 0; };
        h.place = [pictured, yUnit](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            const double m = morphProbe(now);
            return visage::Point{kMapAxis.unit(static_cast<float>(m)),
                                 yUnit(playedPitch(now, m, leadTarget(now, m), now.morph))};
        };
        h.pick = [&ctx, pictured](visage::Point u) {
            const Pictures& now = pictured->now();
            const double m = morphProbe(now);
            const double target = leadTarget(now, m);
            const double want = static_cast<double>(kMapAxis.value(u.y));
            // The pitch played moves one way as Morph rises: find the Morph that plays `want`.
            const bool rising = playedPitch(now, m, target, 1.0) >= playedPitch(now, m, target, 0.0);
            double lo = 0.0, hi = 1.0;
            for (int i = 0; i < 32; ++i) {
                const double mid = 0.5 * (lo + hi);
                ((playedPitch(now, m, target, mid) < want) == rising ? lo : hi) = mid;
            }
            ctx.model.set(ParamId::morph, ctx.model.throughRoutes(ParamId::morph, 0.5 * (lo + hi)));
        };
        g.addHandle(std::move(h));
    }
    {
        auto h = hba::kit::handleY(ctx.model, "Reach", ParamId::reach);
        h.place = [pictured, yUnit](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{0.965f, yUnit(rootRow(now) + now.shift + now.reach)};
        };
        h.pick = [&ctx, pictured](visage::Point u) {
            const Pictures& now = pictured->now();
            const double reach = static_cast<double>(kMapAxis.value(u.y)) - (rootRow(now) + now.shift);
            const auto& range = spec(ParamId::reach);
            ctx.model.set(ParamId::reach,
                          ctx.model.throughRoutes(ParamId::reach, std::clamp(reach, static_cast<double>(range.min),
                                                                             static_cast<double>(range.max))));
        };
        g.addHandle(std::move(h));
    }
    {
        auto h = hba::kit::handleY(ctx.model, "Shift", ParamId::shift);
        h.place = [pictured, yUnit](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{0.035f, yUnit(rootRow(now) + now.shift)};
        };
        h.pick = [&ctx, pictured](visage::Point u) {
            const double shift = static_cast<double>(kMapAxis.value(u.y)) - rootRow(pictured->now());
            ctx.model.set(ParamId::shift,
                          ctx.model.throughRoutes(ParamId::shift, std::clamp(std::round(shift), -24.0, 24.0)));
        };
        g.addHandle(std::move(h));
    }

    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [&ctx, pictured](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        std::vector<hba::kit::GridLine> lines;
        for (int m = 36; m <= 84; m += 12)
            lines.push_back({static_cast<float>(m), hba::core::midiNoteName(m, false), m == 60});
        hba::kit::drawGrid(canvas, graph, kMapAxis, lines, kMapAxis, lines);
        hba::kit::drawCaption(canvas, graph, "PITCH IN  \xe2\x86\x92  PITCH PLAYED");
        const float thin = std::max(1.0f, graph.px(1.0f));

        // Reach: how far either side of the root a partial is drawn to it.
        {
            const double row = rootRow(now) + now.shift;
            const float y0 = graph.toY(kMapAxis.unit(static_cast<float>(row - now.reach)));
            const float y1 = graph.toY(kMapAxis.unit(static_cast<float>(row + now.reach)));
            canvas.setColor(hba::ui::colour::withAlpha(targetColour(), 0.07f));
            canvas.rectangle(graph.plotX(), y1, graph.plotW(), std::max(1.0f, y0 - y1));
        }
        // The rows a partial lands on: each tone after Shift and Stretch, the root's brighter.
        for (int i = 0; i < now.tones.count; ++i) {
            const auto& tone = now.tones.tone[static_cast<std::size_t>(i)];
            const double m = hba::dsp::hzToMidi(static_cast<double>(tone.hz));
            const double row = playedPitch(now, m, static_cast<double>(tone.hz), 1.0);
            if (row < kMapLow - 0.5 || row > kMapHigh + 0.5)
                continue;
            const bool root = ((static_cast<int>(std::lround(m)) % 12) + 12) % 12 == now.rootClass;
            hline(canvas, graph.plotX(), graph.toY(kMapAxis.unit(static_cast<float>(row))), graph.plotW(), thin,
                  hba::ui::colour::withAlpha(targetColour(), root ? 0.5f : 0.12f + 0.2f * now.light(tone.weight)));
        }
        // Where nothing moves.
        canvas.setColor(t.inkA(0.14f));
        canvas.segment(graph.toX(0.0f), graph.toY(0.0f), graph.toX(1.0f), graph.toY(1.0f), thin, true);

        // Every share of every input pitch, as a run of the map as bright as its share.
        const float dx = graph.plotW() / static_cast<float>(kMapPoints - 1);
        const float line = std::max(1.5f, graph.px(2.4f));
        for (int i = 0; i < kMapPoints; ++i) {
            const double m = static_cast<double>(mapPitch(i));
            const float x = graph.toX(kMapAxis.unit(static_cast<float>(m)));
            const auto& col = now.map[static_cast<std::size_t>(i)];
            const auto run = [&](double a, double b, float energy) {
                canvas.setColor(hba::ui::colour::withAlpha(moveColour(), 0.12f + 0.88f * energy));
                canvas.segment(x - dx * 0.5f, graph.toY(kMapAxis.unit(static_cast<float>(a))), x + dx * 0.5f,
                               graph.toY(kMapAxis.unit(static_cast<float>(b))), line * (0.35f + 0.65f * energy), true);
            };
            const double hz = hba::dsp::midiToHz(m);
            if (now.guard && !law::aboveGuard(hz, now.guardHz, now.sampleRate)) {
                run(m - 0.125, m + 0.125, 1.0f);
                continue;
            }
            // The levels are the map's (the guard's losses in them); the run's slope is the law's either side.
            const auto shares = law::sharesOf(hz, now.tones, now.reach);
            for (int s = 0; s < std::min(shares.count, col.count); ++s) {
                const double toward = static_cast<double>(shares.share[static_cast<std::size_t>(s)].hz);
                run(playedPitch(now, m - 0.125, toward, now.morph), playedPitch(now, m + 0.125, toward, now.morph),
                    col.share[static_cast<std::size_t>(s)]);
            }
        }
        if (now.tones.count == 0)
            caps(canvas, ctx, "NO TARGET TONES YET: THE SIDECHAIN IS SILENT", graph.plotX() + graph.px(12.0f),
                 graph.plotY() + graph.plotH() * 0.5f, graph.px(12.0f), 0.55f, 9.0f);
    };
    g.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        const double m = static_cast<double>(kMapAxis.value(u.x));
        const auto& col = now.map[static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(u.x * static_cast<float>(kMapPoints - 1))), 0, kMapPoints - 1))];
        std::string out = noteText(m) + " plays";
        for (int s = 0; s < col.count && s < 3; ++s) {
            out += (s == 0 ? " " : ", ") + noteText(col.pitch[static_cast<std::size_t>(s)]);
            if (col.count > 1)
                out += " " + pct(col.share[static_cast<std::size_t>(s)]);
        }
        return out;
    };

    p.valueAt(ParamId::morph, "MORPH", 0, 0);
    p.valueAt(ParamId::glide, "GLIDE", 1, 0);
    p.valueAt(ParamId::reach, "REACH", 0, 1);
    p.valueAt(ParamId::focus, "FOCUS", 1, 1);
    p.valueAt(ParamId::shift, "SHIFT", 0, 2);
    p.valueAt(ParamId::stretch, "STRETCH", 1, 2);
    p.valueAt(ParamId::formant, "FORMANT", 0, 3);
    p.valueAt(ParamId::detune, "DETUNE", 1, 3);
    return page;
}

// Twelve keys, the target's pitch classes lit (a press sets Root), over the target's tones and the spectrum coming in.
class TargetPicture final : public Panel {
  public:
    TargetPicture(Context& ctx, std::shared_ptr<Pictured> pictured)
        : Panel(ctx), pictured_(std::move(pictured)), hand_(ctx) {
        for (int pc = 0; pc < 12; ++pc) {
            keys_.push_back(&add<hba::kit::Hotspot>(
                ctx, [this, pc] { return keyNameOf(pictured_->now(), pc); },
                [this, pc] { hand_.toggle(pictured_->now(), pc); }));
            keys_.back()->setRow(&keys_);
        }
    }

    void resized() override {
        for (int pc = 0; pc < 12; ++pc)
            keys_[static_cast<std::size_t>(pc)]->setBounds(keyBounds(pc));
    }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = drawKey();
        if (k != drawnKey_) {
            for (auto* key : keys_)
                key->sync();
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        for (int pass = 0; pass < 2; ++pass) // the black keys sit over the white ones
            for (int pc = 0; pc < 12; ++pc)
                if (isBlack(pc) == (pass == 0) && keyBounds(pc).contains(e.position)) {
                    hand_.toggle(pictured_->now(), pc);
                    return;
                }
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = drawKey();
        const auto& t = context_.theme;
        const Pictures& now = pictured_->now();
        const auto& e = context_.model.visuals().engine;

        caps(canvas, context_,
             now.target == Target::harmonics ? "PITCH CLASSES  \xc2\xb7  A KEY SETS THE FUNDAMENTAL'S NOTE"
                                             : "PITCH CLASSES  \xc2\xb7  A KEY PUTS ITS NOTE IN OR TAKES IT OUT",
             0.0f, 0.0f, px(12.0f), 0.5f, 8.5f);
        const std::array<float, 12> weight = classWeights(now);
        for (int pass = 0; pass < 2; ++pass)
            for (int pc = 0; pc < 12; ++pc) {
                if (isBlack(pc) != (pass == 1))
                    continue;
                const auto b = keyBounds(pc);
                const bool root = pc == now.rootClass;
                const float w = weight[static_cast<std::size_t>(pc)];
                canvas.setColor(isBlack(pc) ? t.bg : t.inkA(0.05f));
                canvas.roundedRectangle(b.x(), b.y(), b.width(), b.height(), px(3.0f));
                if (w > 0.0f) {
                    canvas.setColor(hba::ui::colour::withAlpha(targetColour(), (root ? 0.6f : 0.32f) * w + 0.06f));
                    canvas.roundedRectangle(b.x() + px(2.0f), b.y() + px(2.0f), b.width() - px(4.0f),
                                            b.height() - px(4.0f), px(2.0f));
                }
                canvas.setColor(t.inkA(isBlack(pc) ? 0.18f : 0.10f));
                canvas.rectangle(b.x(), b.y(), b.width(), std::max(1.0f, px(1.0f)));
                if (((e.heldClasses >> pc) & 1u) != 0u) {
                    canvas.setColor(moveColour());
                    canvas.rectangle(b.x() + px(4.0f), b.bottom() - px(5.0f), b.width() - px(8.0f), px(2.5f));
                }
                text(canvas, context_, pitchClassText(pc), b.x(), b.bottom() - px(isBlack(pc) ? 22.0f : 24.0f),
                     b.width(), px(14.0f), isBlack(pc) ? 9.0f : 10.5f, root ? 0.98f : (w > 0.0f ? 0.78f : 0.36f),
                     root ? Weight::semibold : Weight::medium, visage::Font::kCenter);
            }

        // The target's tones over the input's spectrum.
        const float sy = px(kStripTop), sh = height() - sy - px(16.0f), w = width();
        const auto xAt = [&](float hz) { return kFreqAxis.unit(hz) * w; };
        canvas.setColor(t.inkA(0.035f));
        canvas.rectangle(0.0f, sy, w, sh);
        if (e.active) {
            canvas.setColor(t.inkA(0.12f));
            constexpr int kBars = 120;
            for (int i = 0; i < kBars; ++i) {
                const float u0 = static_cast<float>(i) / kBars, u1 = static_cast<float>(i + 1) / kBars;
                const float db = binsAt(e.spectrumIn, kFreqAxis.value(0.5f * (u0 + u1)));
                const float h = std::clamp((db - kSpectrumFloorDb) / -kSpectrumFloorDb, 0.0f, 1.0f) * sh;
                canvas.rectangle(u0 * w, sy + sh - h, (u1 - u0) * w + 0.5f, h);
            }
        }
        for (int i = 0; i < now.tones.count; ++i) {
            const auto& tone = now.tones.tone[static_cast<std::size_t>(i)];
            if (tone.hz < kLowHz || tone.hz > kHighHz)
                continue;
            const int pc =
                ((static_cast<int>(std::lround(hba::dsp::hzToMidi(static_cast<double>(tone.hz)))) % 12) + 12) % 12;
            const float h = sh * (0.3f + 0.7f * now.light(tone.weight));
            canvas.setColor(hba::ui::colour::withAlpha(targetColour(), pc == now.rootClass ? 0.95f : 0.55f));
            canvas.rectangle(xAt(tone.hz) - px(0.75f), sy + sh - h, std::max(1.0f, px(1.5f)), h);
        }
        for (const float hz : {50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f}) {
            char buf[8];
            std::snprintf(buf, sizeof buf, hz >= 1000.0f ? "%.0fk" : "%.0f",
                          static_cast<double>(hz >= 1000.0f ? hz / 1000.0f : hz));
            text(canvas, context_, buf, xAt(hz) - px(16.0f), sy + sh + px(2.0f), px(32.0f), px(12.0f), 8.0f, 0.38f,
                 Weight::regular, visage::Font::kCenter);
        }
        if (now.target == Target::sidechain && now.tones.count == 0)
            caps(canvas, context_, "ROUTE A SIDECHAIN: THE NOTES IT PLAYS BECOME THE TARGET", px(8.0f), sy + px(8.0f),
                 px(12.0f), 0.55f, 8.5f);
    }

  private:
    static constexpr float kKeysTop = 18.0f, kKeysH = 112.0f, kStripTop = 142.0f;

    static bool isBlack(int pc) { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }

    visage::Bounds keyBounds(int pc) const {
        static constexpr std::array<int, 12> white{0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
        const float kw = width() / 7.0f;
        const float x = kw * static_cast<float>(white[static_cast<std::size_t>(pc)]);
        if (!isBlack(pc))
            return {x + px(1.0f), px(kKeysTop), kw - px(2.0f), px(kKeysH)};
        return {x + kw - kw * 0.32f, px(kKeysTop), kw * 0.64f, px(kKeysH * 0.6f)};
    }

    // How strongly each pitch class draws the partials: a Notes target's classes, or the tones of a Harmonics or
    // Sidechain target folded onto their nearest class.
    static std::array<float, 12> classWeights(const Pictures& now) {
        std::array<float, 12> w{};
        if (now.target == Target::notes && !now.expressive) {
            for (int pc = 0; pc < 12; ++pc)
                w[static_cast<std::size_t>(pc)] = ((now.classes >> pc) & 1u) != 0u ? 1.0f : 0.0f;
            return w;
        }
        for (int i = 0; i < now.tones.count; ++i) {
            const auto& tone = now.tones.tone[static_cast<std::size_t>(i)];
            const int pc =
                ((static_cast<int>(std::lround(hba::dsp::hzToMidi(static_cast<double>(tone.hz)))) % 12) + 12) % 12;
            auto& slot = w[static_cast<std::size_t>(pc)];
            slot = std::max(slot, now.light(tone.weight));
        }
        return w;
    }

    float drawKey() {
        const auto& e = context_.model.visuals().engine;
        Key k;
        k(pictured_->key())(static_cast<double>(e.heldClasses));
        if (e.active)
            for (int i = 0; i < kSpectrumBins; i += 3)
                k(std::round(e.spectrumIn[static_cast<std::size_t>(i)]));
        return k.asFloat();
    }

    std::shared_ptr<Pictured> pictured_;
    TargetHand hand_;
    std::vector<hba::kit::Hotspot*> keys_;
    float drawnKey_ = -1.0f;
};

std::unique_ptr<Page> targetPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "TARGET  \xc2\xb7  THE HARMONY", [&ctx, pictured] {
        const Pictures& now = pictured->now();
        if (now.target == Target::sidechain)
            return std::string("Sidechain");
        if (ctx.model.visuals().engine.lowestHeld >= 0)
            return std::string("Held notes");
        if (now.target == Target::harmonics)
            return pitchClassText(now.rootClass) + " harmonics";
        return notesLine(ctx);
    });
    Page& p = *page;
    p.setRole("What the partials move toward: a chord or scale, a harmonic series, or another track's notes.");
    p.tokens(ParamId::target, "TARGET", 11.0f, 12.0f);
    p.toggle(ParamId::follow, "MIDI notes set the target");
    if (ctx.model.mpe && ctx.model.setMpe) {
        auto& input = p.own<hba::kit::SessionChooser>(
            ctx, "MPE IN", [] { return 2; }, [](int value) { return std::string(value ? "On" : "Off"); },
            [&ctx] { return ctx.model.mpe() ? 1 : 0; }, [&ctx](int value) { ctx.model.setMpe(value != 0); },
            "Enable MIDI notes above. Bend one key's lanes, press to draw more sound into them and slide to change "
            "their colour. Lift quickly to let go sooner.");
        p.leftFrame(input, 22.0f);
    }

    auto& picture = p.own<TargetPicture>(ctx, pictured);
    p.place(picture, kCentreX, 10.0f, kCentreW, 262.0f);

    auto& notes = p.own<hba::kit::Chooser>(ctx, ParamId::notes, "NOTES");
    notes.setRelevant([&ctx] { return targetOf(ctx) == Target::notes; });
    auto& root = p.own<hba::kit::Chooser>(ctx, ParamId::root, "ROOT");
    root.setRelevant([&ctx] { return targetOf(ctx) != Target::sidechain; });
    auto& octave = p.own<hba::kit::Chooser>(ctx, ParamId::octave, "OCTAVE");
    octave.setRelevant([&ctx] { return targetOf(ctx) == Target::harmonics; });
    const float half = kRightW * 0.5f - 8.0f;
    p.place(notes, kRightX, kValueTop + 8.0f, kRightW, 22.0f);
    p.place(root, kRightX, kValueTop + 8.0f + kValuePitch, half, 22.0f);
    p.place(octave, kRightX + half + 16.0f, kValueTop + 8.0f + kValuePitch, half, 22.0f);

    p.valueAt(ParamId::texture, "TEXTURE", 0, 2);
    auto& odd = p.valueAt(ParamId::odd, "ODD", 1, 2);
    odd.setRelevant([&ctx] { return targetOf(ctx) == Target::harmonics; });
    return page;
}

// The Stack page's axes: time after the partial starts (square-root spaced, so a short Bloom has room) and semitones
// from it, wide enough for the voicing.
constexpr Axis kStackTime{0.0f, 4.0f, false, true};
constexpr float kStackRail = 0.975f;
Axis stackPitchAxis(const Pictures& p) {
    double lo = -3.0, hi = 9.0;
    for (int k = 1; k < p.voiceCount; ++k) {
        lo = std::min(lo, p.voices[static_cast<std::size_t>(k)].semitones - 3.0);
        hi = std::max(hi, p.voices[static_cast<std::size_t>(k)].semitones + 3.0);
    }
    return {static_cast<float>(lo), static_cast<float>(hi)};
}
const StackVoice* stackVoice(const Pictures& p, int voice) {
    for (int k = 1; k < p.voiceCount; ++k)
        if (p.voices[static_cast<std::size_t>(k)].voice == voice)
            return &p.voices[static_cast<std::size_t>(k)];
    return nullptr;
}
// Where a voice stands t seconds after its partial starts: the engine's glide (law::bloomRisen) once Strum lets it in.
double stackPitchAt(const Pictures& p, const StackVoice& v, double t) {
    return v.semitones * law::bloomRisen(t - v.entersSec, p.bloomSec);
}
unsigned voiceColour(double pan, float alpha) {
    // Left leans to the target's blue, right to the moving gold: the side a voice is heard on.
    const float mix = static_cast<float>(0.5 + 0.5 * pan);
    return hba::ui::colour::withAlpha(hba::ui::colour::lerpArgb(hba::kit::oklchArgb(kHue - 46.0f, 0.82f, 0.12f),
                                                                hba::kit::oklchArgb(kHue + 6.0f, 0.86f, 0.15f), mix),
                                      alpha);
}

std::unique_ptr<Page> stackPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "STACK  \xc2\xb7  EVERY PARTIAL, A CHORD", [&ctx] {
        return ctx.model.get(ParamId::stack) <= 1.0e-4f
                   ? std::string("Off")
                   : choiceText(ctx, ParamId::voicing) + "  " + pct(ctx.model.get(ParamId::stack));
    });
    Page& p = *page;
    p.setRole("Each partial is also sung at the target's tones the voicing names, and the level stays where it was.");
    p.tokens(ParamId::voicing, "VOICING", 11.0f, 12.0f);
    p.tokens(ParamId::stackRegister, "REGISTER", 11.0f, 12.0f);

    auto& g = p.display();
    g.setInsets(44.0f, 24.0f, 14.0f, 22.0f);
    {
        // Pressed anywhere: a drag up or down moves Stack by how far it goes.
        auto h = hba::kit::handleY(ctx.model, "Stack", ParamId::stack);
        h.fixedX = kStackRail;
        h.follow = false;
        g.addHandle(std::move(h));
    }
    {
        // Bloom: where the first voice has risen 63% of the way to its tone.
        auto h = hba::kit::handleX(ctx.model, "Bloom", ParamId::bloom);
        h.shown = [pictured] { return stackVoice(pictured->now(), 1) != nullptr || pictured->now().voiceCount > 1; };
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            const StackVoice* v = now.voiceCount > 1 ? &now.voices[1] : nullptr;
            const double at =
                std::min((v != nullptr ? v->entersSec : 0.0) + now.bloomSec, static_cast<double>(kStackTime.max));
            const double up = v != nullptr ? stackPitchAt(now, *v, at) : 0.0;
            return visage::Point{kStackTime.unit(static_cast<float>(at)),
                                 stackPitchAxis(pictured->now()).unit(static_cast<float>(up))};
        };
        h.pick = [&ctx, pictured](visage::Point u) {
            const Pictures& now = pictured->now();
            const double enters = now.voiceCount > 1 ? now.voices[1].entersSec : 0.0;
            const double ms = std::max(0.0, static_cast<double>(kStackTime.value(u.x)) - enters) * 1000.0;
            const auto& range = spec(ParamId::bloom);
            ctx.model.set(ParamId::bloom,
                          ctx.model.throughRoutes(ParamId::bloom, std::clamp(ms, 0.0, static_cast<double>(range.max))));
        };
        h.grabOnly = true;
        g.addHandle(std::move(h));
    }
    {
        // Strum: where the second voice comes in.
        auto h = hba::kit::handleX(ctx.model, "Strum", ParamId::strum);
        h.shown = [pictured] { return pictured->now().voiceCount > 2; };
        h.place = [pictured](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            return visage::Point{kStackTime.unit(static_cast<float>(law::strumAt(2, now.strumSec))),
                                 stackPitchAxis(pictured->now()).unit(0.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const auto& range = spec(ParamId::strum);
            const double ms = static_cast<double>(kStackTime.value(u.x)) * 1000.0;
            ctx.model.set(ParamId::strum,
                          ctx.model.throughRoutes(ParamId::strum, std::clamp(ms, 0.0, static_cast<double>(range.max))));
        };
        h.grabOnly = true;
        g.addHandle(std::move(h));
    }

    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [&ctx, pictured](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        const Axis pitch = stackPitchAxis(now);
        const float thin = std::max(1.0f, graph.px(1.0f));
        std::vector<hba::kit::GridLine> xs{{0.0f, "0", true}};
        for (const auto& [sec, label] :
             {std::pair{0.1f, "0.1 s"}, {0.25f, ""}, {0.5f, "0.5 s"}, {1.0f, "1 s"}, {2.0f, "2 s"}, {4.0f, "4 s"}})
            xs.push_back({sec, label, false});
        std::vector<hba::kit::GridLine> ys{{0.0f, noteText(hba::dsp::hzToMidi(now.stackBaseHz)), true}};
        for (int k = 1; k < now.voiceCount; ++k) {
            const auto& v = now.voices[static_cast<std::size_t>(k)];
            ys.push_back(
                {static_cast<float>(v.semitones), noteText(hba::dsp::hzToMidi(now.stackBaseHz) + v.semitones), false});
        }
        hba::kit::drawGrid(canvas, graph, kStackTime, xs, pitch, ys);
        hba::kit::drawCaption(canvas, graph, "ONE PARTIAL ON THE ROOT, AND ITS VOICES");

        const float x0 = graph.plotX(), x1 = graph.plotX() + graph.plotW();
        const auto yOf = [&](double st) { return graph.toY(pitch.unit(static_cast<float>(st))); };
        // The partial, as loud as Stack leaves it.
        const auto& own = now.voices[0];
        if (own.level > 1.0e-3) {
            canvas.setColor(hba::ui::colour::withAlpha(t.ink, 0.25f + 0.6f * static_cast<float>(own.level)));
            canvas.rectangle(x0, yOf(0.0) - thin, x1 - x0, thin * (1.0f + 2.0f * static_cast<float>(own.level)));
            if (now.voiceCount > 1) {
                char buf[48];
                std::snprintf(buf, sizeof buf, "%s  %+.1f dB", noteText(hba::dsp::hzToMidi(now.stackBaseHz)).c_str(),
                              hba::dsp::gainToDb(own.level));
                caps(canvas, ctx, buf, x1 - graph.px(176.0f), yOf(0.0) - graph.px(15.0f), graph.px(12.0f), 0.55f, 7.6f,
                     visage::Font::kRight, graph.px(150.0f));
            }
        }
        if (now.voiceCount <= 1) {
            caps(canvas, ctx,
                 ctx.model.get(ParamId::stack) <= 1.0e-4f
                     ? "STACK IS OFF: DRAG UP ANYWHERE TO SING EACH PARTIAL AS A CHORD"
                     : "THE TARGET HAS NO TONE NEAR THESE INTERVALS",
                 x0 + graph.px(12.0f), yOf(0.0) - graph.px(22.0f), graph.px(12.0f), 0.5f, 8.0f);
        }
        constexpr int kSteps = 96;
        for (int k = 1; k < now.voiceCount; ++k) {
            const auto& v = now.voices[static_cast<std::size_t>(k)];
            const float weight = std::clamp(static_cast<float>(v.level) * 1.6f, 0.15f, 1.0f);
            // Drift's reach around the tone.
            if (now.driftCents > 0.0) {
                const float band =
                    yOf(v.semitones - now.driftCents / 100.0) - yOf(v.semitones + now.driftCents / 100.0);
                canvas.setColor(voiceColour(v.pan, 0.08f * weight));
                canvas.rectangle(x0, yOf(v.semitones + now.driftCents / 100.0), x1 - x0, band);
            }
            float px0 = 0.0f, py0 = 0.0f;
            bool started = false;
            for (int i = 0; i <= kSteps; ++i) {
                const float u = static_cast<float>(i) / kSteps;
                const double sec = static_cast<double>(kStackTime.value(u));
                if (sec < v.entersSec)
                    continue;
                const float xx = graph.toX(u), yy = yOf(stackPitchAt(now, v, sec));
                if (started) {
                    canvas.setColor(voiceColour(v.pan, 0.35f + 0.6f * weight));
                    canvas.segment(px0, py0, xx, yy, thin * (1.0f + 1.6f * weight), true);
                } else {
                    const float dot = graph.px(3.0f);
                    canvas.setColor(voiceColour(v.pan, 0.9f));
                    canvas.circle(xx - dot, yy - dot, dot * 2.0f);
                }
                started = true;
                px0 = xx;
                py0 = yy;
            }
            char buf[64];
            std::snprintf(
                buf, sizeof buf, "%s  %+.1f dB  %s",
                noteText(hba::dsp::hzToMidi(now.stackBaseHz) + v.semitones).c_str(), hba::dsp::gainToDb(v.level),
                std::abs(v.pan) < 0.05 ? "C"
                                       : (v.pan < 0.0 ? ("L " + pct(-v.pan)).c_str() : ("R " + pct(v.pan)).c_str()));
            caps(canvas, ctx, buf, x1 - graph.px(176.0f), yOf(v.semitones) - graph.px(15.0f), graph.px(12.0f), 0.7f,
                 7.6f, visage::Font::kRight, graph.px(150.0f), voiceColour(v.pan, 1.0f));
        }

        // Stack's rail.
        const float xm = graph.toX(kStackRail);
        const float stack = ctx.model.get(ParamId::stack);
        canvas.setColor(t.inkA(0.1f));
        canvas.rectangle(xm - thin * 0.5f, graph.plotY(), thin, graph.plotH());
        canvas.setColor(hba::ui::colour::withAlpha(moveColour(), 0.7f));
        canvas.rectangle(xm - thin, graph.toY(stack), thin * 2.0f, graph.toY(0.0f) - graph.toY(stack));
        caps(canvas, ctx, "STACK", xm - graph.px(64.0f), graph.plotY() - graph.px(17.0f), graph.px(12.0f), 0.5f, 7.5f,
             visage::Font::kRight, graph.px(64.0f) + thin);
    };
    g.describe = [pictured](visage::Point u) {
        const Pictures& now = pictured->now();
        const double sec = static_cast<double>(kStackTime.value(u.x));
        char buf[40];
        std::snprintf(buf, sizeof buf, "%.2f s after the partial starts", sec);
        std::string out = buf;
        for (int k = 1; k < now.voiceCount; ++k) {
            const auto& v = now.voices[static_cast<std::size_t>(k)];
            if (sec < v.entersSec)
                continue;
            std::snprintf(buf, sizeof buf, "  \xc2\xb7  %+.1f st", stackPitchAt(now, v, sec));
            out += buf;
        }
        return out;
    };

    p.valueAt(ParamId::stack, "STACK", 0, 0);
    p.valueAt(ParamId::spread, "SPREAD", 1, 0);
    p.valueAt(ParamId::bloom, "BLOOM", 0, 1);
    p.valueAt(ParamId::strum, "STRUM", 1, 1);
    p.valueAt(ParamId::drift, "DRIFT", 0, 2);
    p.valueAt(ParamId::shade, "SHADE", 1, 2);
    return page;
}

std::unique_ptr<Page> echoPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "ECHO  \xc2\xb7  REPEATS THAT RESOLVE", [&ctx] {
        return ctx.model.get(ParamId::echo) <= 1.0e-4f ? std::string("Off") : choiceText(ctx, ParamId::echoTime);
    });
    Page& p = *page;
    p.setRole("Each repeat moves further into the target, climbs, and darkens or brightens.");
    auto& time = p.own<hba::kit::Chooser>(ctx, ParamId::echoTime, "TIME");
    p.onLayout = [&p, &time] {
        time.setBounds(p.px(kLeftX), p.leftBottom() + p.px(2.0f), p.px(hba::kit::kLeftW), p.px(22.0f));
    };

    // The time axis spans the repeats there are, held still while a handle is held. The handles' hit test reads it
    // as well as the paint, so it follows the pictures, not the last frame drawn.
    auto& g = p.display();
    const auto span = std::make_shared<float>(2.0f);
    const auto timeAxis = [span, pictured, &g] {
        if (!g.held()) {
            const Pictures& now = pictured->now();
            const double last = now.echoSeconds * std::max(2, now.repeatCount + 1);
            float s = 0.5f;
            while (static_cast<double>(s) < last && s < 64.0f)
                s *= 2.0f;
            *span = s;
        }
        return Axis{0.0f, *span};
    };
    const Axis dbAxis{kRepeatFloorDb, 3.0f};
    // The louder side of the second repeat over Feedback, as the bars draw it (Ping-Pong included); with no send the
    // bars are drawn at full send, so the Feedback handle is too.
    const auto secondDb = [](const Pictures& now) {
        return hba::dsp::gainToDb(std::max(now.send > 1.0e-6 ? now.send : 1.0, 1.0e-6) * secondRepeatGain(now.ping));
    };
    g.setInsets(40.0f, 24.0f, 12.0f, 20.0f);
    const auto nearestTime = [&ctx](double seconds) {
        const double bpm = std::clamp(static_cast<double>(ctx.model.visuals().engine.bpm), 20.0, 999.0);
        const double sr = ctx.model.sampleRate();
        int best = 0;
        double bestErr = 1.0e9;
        for (int i = 0; i < static_cast<int>(choices::echoTime.size()); ++i) {
            const double err = std::abs(std::log(law::playedEchoSeconds(i, bpm, sr) / std::max(seconds, 1.0e-3)));
            if (err < bestErr) {
                bestErr = err;
                best = i;
            }
        }
        return best;
    };
    {
        auto h = hba::kit::handle(ctx.model, "Echo", ParamId::echoTime, ParamId::echo);
        h.place = [pictured, timeAxis, dbAxis](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            const double db = std::max(hba::dsp::gainToDb(std::max(now.send * firstRepeatGain(now.ping), 1.0e-4)),
                                       static_cast<double>(kRepeatFloorDb));
            return visage::Point{timeAxis().unit(static_cast<float>(now.echoSeconds)),
                                 dbAxis.unit(static_cast<float>(db))};
        };
        h.pick = [&ctx, pictured, timeAxis, dbAxis, nearestTime](visage::Point u) {
            const int time = nearestTime(static_cast<double>(timeAxis().value(u.x)));
            if (time != choiceOf(ctx, ParamId::echoTime))
                ctx.model.set(ParamId::echoTime, static_cast<float>(time));
            const double db = static_cast<double>(dbAxis.value(u.y));
            const double send = db <= static_cast<double>(kRepeatFloorDb) + 0.5
                                    ? 0.0
                                    : std::min(1.0, hba::dsp::dbToGain(db) / firstRepeatGain(pictured->now().ping));
            ctx.model.set(ParamId::echo, ctx.model.throughRoutes(ParamId::echo, send));
        };
        g.addHandle(std::move(h));
    }
    {
        auto h = hba::kit::handleY(ctx.model, "Feedback", ParamId::feedback);
        h.place = [pictured, timeAxis, dbAxis, secondDb](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            const double db = std::max(secondDb(now) + hba::dsp::gainToDb(std::max(now.feedback, 1.0e-4)),
                                       static_cast<double>(kRepeatFloorDb));
            return visage::Point{timeAxis().unit(static_cast<float>(2.0 * now.echoSeconds)),
                                 dbAxis.unit(static_cast<float>(db))};
        };
        h.pick = [&ctx, pictured, dbAxis, secondDb](visage::Point u) {
            const double db = static_cast<double>(dbAxis.value(u.y)) - secondDb(pictured->now());
            const double fb = static_cast<double>(dbAxis.value(u.y)) <= static_cast<double>(kRepeatFloorDb) + 0.5
                                  ? 0.0
                                  : hba::dsp::dbToGain(db);
            ctx.model.set(ParamId::feedback, ctx.model.throughRoutes(ParamId::feedback, std::clamp(fb, 0.0, 0.9)));
        };
        g.addHandle(std::move(h));
    }

    g.watch = [&ctx, pictured] { return ctx.model.wiredKey() + pictured->key(); };
    g.onPaint = [&ctx, pictured, span, timeAxis, dbAxis](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const Axis ta = timeAxis();
        std::vector<hba::kit::GridLine> xs;
        for (int i = 0; i <= 4; ++i) {
            const float sec = *span * 0.25f * static_cast<float>(i);
            char buf[16];
            if (sec > 0.0f && sec < 1.0f)
                std::snprintf(buf, sizeof buf, "%.0f ms", static_cast<double>(sec * 1000.0f));
            else
                std::snprintf(buf, sizeof buf, "%.4g s", static_cast<double>(sec));
            xs.push_back({sec, buf, i == 0});
        }
        const std::vector<hba::kit::GridLine> ys{
            {0.0f, "0 dB", true}, {-12.0f, "-12", false}, {-24.0f, "-24", false}, {-36.0f, "-36", false}};
        hba::kit::drawGrid(canvas, graph, ta, xs, dbAxis, ys);
        const bool off = now.send <= 1.0e-6;
        hba::kit::drawCaption(canvas, graph,
                              off ? "REPEATS  \xc2\xb7  ECHO OFF, DRAWN AS AT FULL SEND"
                                  : "REPEATS  \xc2\xb7  LEVEL, "
                                    "TILT AND PITCH");

        const float base = graph.toY(0.0f);
        const float w = std::max(4.0f, graph.px(7.0f));
        const float presence = off ? 0.35f : 1.0f;
        for (int k = 0; k < now.repeatCount; ++k) {
            const auto& r = now.repeats[static_cast<std::size_t>(k)];
            const float x = graph.toX(ta.unit(static_cast<float>(r.seconds)));
            if (x > graph.plotX() + graph.plotW())
                break;
            const float yLoud = graph.toY(dbAxis.unit(static_cast<float>(r.louderDb)));
            canvas.setColor(hba::ui::colour::withAlpha(moveColour(), 0.85f * presence));
            canvas.rectangle(x - w * 0.5f, yLoud, w, std::max(1.0f, base - yLoud));
            if (now.echoTilt != 0.0) {
                const float yQuiet = graph.toY(
                    dbAxis.unit(static_cast<float>(std::max(r.quieterDb, static_cast<double>(kRepeatFloorDb)))));
                canvas.setColor(hba::ui::colour::withAlpha(targetColour(), 0.9f * presence));
                canvas.rectangle(x - w * 0.5f - graph.px(2.0f), yQuiet - graph.px(1.0f), w + graph.px(4.0f),
                                 std::max(1.0f, graph.px(2.0f)));
            }
            std::string tag;
            if (std::abs(r.pitchSt) >= 0.05) {
                char buf[16];
                std::snprintf(buf, sizeof buf, "%+.0f", r.pitchSt);
                tag = buf;
            }
            if (r.side != 0)
                tag += std::string(tag.empty() ? "" : " ") + (r.side == 1 ? "L" : "R");
            if (!tag.empty())
                caps(canvas, ctx, tag, x - graph.px(20.0f), yLoud - graph.px(14.0f), graph.px(10.0f), 0.7f * presence,
                     7.6f, visage::Font::kCenter, graph.px(40.0f));
        }
        if (now.echoTilt != 0.0)
            caps(canvas, ctx,
                 now.echoTilt < 0.0 ? "BAR: LOWS  \xc2\xb7  MARK: HIGHS" : "BAR: HIGHS  \xc2\xb7  MARK: LOWS",
                 graph.plotX() + graph.plotW() - graph.px(160.0f), graph.plotY() + graph.px(4.0f), graph.px(10.0f),
                 0.5f, 7.6f, visage::Font::kRight, graph.px(154.0f));
    };
    g.describe = [timeAxis, dbAxis](visage::Point u) {
        char buf[48];
        std::snprintf(buf, sizeof buf, "%.0f ms  \xc2\xb7  %.1f dB",
                      static_cast<double>(timeAxis().value(u.x)) * 1000.0, static_cast<double>(dbAxis.value(u.y)));
        return std::string(buf);
    };

    p.valueAt(ParamId::echo, "ECHO", 0, 0);
    p.valueAt(ParamId::feedback, "FEEDBACK", 1, 0);
    p.valueAt(ParamId::resolve, "RESOLVE", 0, 1);
    p.valueAt(ParamId::climb, "CLIMB", 1, 1);
    p.valueAt(ParamId::echoTilt, "ECHO TILT", 0, 2);
    p.valueAt(ParamId::pingPong, "PING-PONG", 1, 2);
    p.valueAt(ParamId::duck, "DUCK", 0, 3);
    return page;
}

// What the output tilt `tiltDb` plays at `hz`, in dB.
double tiltAt(double hz, double tiltDb, double sr) {
    return hba::dsp::gainToDb(std::max(std::abs(hba::dsp::response::tiltResponse(hz, tiltDb, sr)), 1.0e-9));
}

std::unique_ptr<Page> outputPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT  \xc2\xb7  TONE, GUARD & LEVEL", [&ctx] {
        return flagOf(ctx, ParamId::limit) ? std::string("Limited") : std::string("Unlimited");
    });
    Page& p = *page;
    p.setRole("The lows below the guard pass unmoved; then tilt, width, mix and a peak limiter.");
    p.toggle(ParamId::guard, "Low Guard");
    p.toggle(ParamId::limit, "Limit at the ceiling");
    auto& audition = p.own<hba::kit::Chooser>(ctx, ParamId::audition, "AUDITION");
    p.onLayout = [&p, &audition] {
        audition.setBounds(p.px(kLeftX), p.leftBottom() + p.px(8.0f), p.px(hba::kit::kLeftW), p.px(22.0f));
    };

    const Axis dbAxis{-12.0f, 12.0f};
    constexpr float kTiltProbe = 0.94f; // where across the plot the Tilt handle stands
    auto& g = p.display();
    g.setInsets(40.0f, 24.0f, 12.0f, 34.0f);
    {
        auto h = hba::kit::handleX(ctx.model, "Guard Below", ParamId::guardHz);
        h.xUnit = [](float hz) { return kFreqAxis.unit(hz); };
        h.xValue = [](float u) { return kFreqAxis.value(u); };
        h.fixedY = 0.5f;
        h.shown = [&ctx] { return flagOf(ctx, ParamId::guard); };
        g.addHandle(std::move(h));
    }
    {
        auto h = hba::kit::handleY(ctx.model, "Tilt", ParamId::tilt);
        h.place = [&ctx, pictured, dbAxis](bool played) {
            const Pictures& now = played ? pictured->now() : pictured->rest();
            const double db =
                tiltAt(static_cast<double>(kFreqAxis.value(kTiltProbe)), now.tilt, ctx.model.sampleRate());
            return visage::Point{kTiltProbe, dbAxis.unit(static_cast<float>(db))};
        };
        h.pick = [&ctx, dbAxis](visage::Point u) {
            const double hz = static_cast<double>(kFreqAxis.value(kTiltProbe));
            const double want = static_cast<double>(dbAxis.value(u.y));
            const double sr = ctx.model.sampleRate();
            double lo = -12.0, hi = 12.0;
            for (int i = 0; i < 32; ++i) {
                const double mid = 0.5 * (lo + hi);
                (tiltAt(hz, mid, sr) < want ? lo : hi) = mid;
            }
            ctx.model.set(ParamId::tilt,
                          ctx.model.throughRoutes(ParamId::tilt, std::round(0.5 * (lo + hi) * 10.0) / 10.0));
        };
        g.addHandle(std::move(h));
    }

    const auto traces = std::make_shared<std::array<Trace, 3>>();
    g.watch = [&ctx, pictured] {
        const auto& v = ctx.model.visuals();
        Key k;
        k(ctx.model.wiredKey() +
          pictured->key())(std::round(v.gainReductionDb * 10.0f))(static_cast<double>(v.latencySamples));
        return k.asFloat();
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, pictured, traces, dbAxis](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const Pictures& now = pictured->now();
        const std::vector<hba::kit::GridLine> ys{{-12.0f, "-12", false},
                                                 {-6.0f, "-6", false},
                                                 {0.0f, "0 dB", true},
                                                 {6.0f, "+6", false},
                                                 {12.0f, "+12", false}};
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz), dbAxis, ys);
        hba::kit::drawCaption(canvas, graph, "OUTPUT TILT  \xc2\xb7  OVER THE SPECTRUM GOING OUT");

        if (now.guard) {
            const float cutX = graph.toX(kFreqAxis.unit(static_cast<float>(now.guardSplitHz)));
            canvas.setColor(hba::ui::colour::withAlpha(targetColour(), 0.08f));
            canvas.rectangle(graph.plotX(), graph.plotY(), std::max(0.0f, cutX - graph.plotX()), graph.plotH());
            vline(canvas, cutX, graph.plotY(), graph.plotH(), std::max(1.0f, graph.px(1.0f)),
                  hba::ui::colour::withAlpha(targetColour(), 0.5f));
            caps(canvas, ctx, "UNMOVED", cutX - graph.px(64.0f), graph.plotY() + graph.plotH() - graph.px(16.0f),
                 graph.px(10.0f), 0.7f, 7.6f, visage::Font::kRight, graph.px(60.0f), targetColour());
        }
        if (ctx.model.sounding()) {
            Curve spec{};
            for (int i = 0; i < kCurvePoints; ++i)
                spec[static_cast<std::size_t>(i)] = spectrumAt(v.spectrumDb, gridHz(i));
            (*traces)[2].set(spec, kSpectrumFloorDb, 0.0f);
            (*traces)[2].draw(canvas, graph, Look::shade, 0.0f);
            (*traces)[1].set(pictured->rest().tiltDb, -12.0f, 12.0f);
            (*traces)[1].draw(canvas, graph, Look::ghost);
        }
        (*traces)[0].set(now.tiltDb, -12.0f, 12.0f);
        (*traces)[0].draw(canvas, graph, Look::light, 0.5f, 0.95f);

        const double rate = ctx.model.sampleRate();
        char buf[128];
        std::snprintf(buf, sizeof buf, "LATENCY %d SAMPLES (%.1f ms AT %.1f kHz)   \xc2\xb7   LIMITER GR %.1f dB",
                      v.latencySamples, 1000.0 * v.latencySamples / rate, rate / 1000.0,
                      static_cast<double>(v.gainReductionDb));
        caps(canvas, ctx, buf, graph.plotX(), graph.plotY() + graph.plotH() + graph.px(18.0f), graph.px(12.0f), 0.5f,
             8.0f);
    };
    g.describe = [&ctx, pictured](visage::Point u) {
        const double hz = static_cast<double>(kFreqAxis.value(u.x));
        char buf[32];
        std::snprintf(buf, sizeof buf, "  %+.1f dB", tiltAt(hz, pictured->now().tilt, ctx.model.sampleRate()));
        return hzText(hz) + buf;
    };

    auto& guardHz = p.valueAt(ParamId::guardHz, "GUARD BELOW", 0, 0);
    guardHz.setRelevant([&ctx] { return flagOf(ctx, ParamId::guard); });
    p.valueAt(ParamId::tilt, "TILT", 1, 0);
    p.valueAt(ParamId::width, "WIDTH", 0, 1);
    p.valueAt(ParamId::mix, "MIX", 1, 1);
    p.valueAt(ParamId::outputGain, "OUTPUT", 0, 2);
    auto& ceiling = p.valueAt(ParamId::ceiling, "CEILING", 1, 2);
    ceiling.setRelevant([&ctx] { return flagOf(ctx, ParamId::limit); });
    return page;
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
    });
    Page& p = *page;
    p.toggle(field(ModField::on), "On");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");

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
    hba::kit::addMotion(p, mod);
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    hba::kit::addMatrix(p, 176.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    Deck(Context& ctx, std::shared_ptr<Pictured> pictured) : DeckPages(ctx) {
        addPage(glidePage(ctx, pictured));
        addPage(targetPage(ctx, pictured));
        addPage(stackPage(ctx, pictured));
        addPage(echoPage(ctx, pictured));
        addPage(outputPage(ctx, pictured));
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
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context, std::shared_ptr<Pictured> pictured) {
    return std::make_unique<Deck>(context, std::move(pictured));
}

} // namespace cn::ui
