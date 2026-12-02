// SPDX-License-Identifier: AGPL-3.0-or-later
// The deck (281 px): the eight station pages, each with a plain line on what it is for, its choices on the left, a
// picture you play in the centre drawn from what the engine plays (tg/manifold.h, from the values as played), and
// its values compact on the right; then the four Motion modulators, the matrix, the responses and the library.
#include "panels.h"
#include "pictures.h"
#include "played.h"
#include "world.h"

#include <hba/core/note_name.h>
#include <hba/core/value_text.h>
#include <hba/kit/field.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace tg::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::kRightW;
using hba::kit::kRightX;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

std::string hzText(double hz) { return hba::core::formatValueText(hz, {hba::core::Unit::hz}); }
std::string dbText(double db) { return hba::core::formatValueText(db, {hba::core::Unit::dB}); }
float toDb(double gain) { return static_cast<float>(20.0 * std::log10(std::max(gain, 1.0e-9))); }
std::string name(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }
// A tape the pad's world sets outright while it plays draws dimmed then: what is stored there does nothing.
std::function<bool()> heldOff(Context& ctx, ParamId id) {
    return [&ctx, id] { return !ctx.model.heldByPad(id); };
}

bool moved(Context& ctx, ParamId id) {
    return ctx.model.sounding() && std::abs(ctx.model.effective(id) - ctx.model.get(id)) > 1.0e-4f;
}

// Two choosers side by side under the page's other choices.
void pairBelow(Page& p, visage::Frame& a, visage::Frame& b) {
    auto before = std::move(p.onLayout);
    p.onLayout = [&p, &a, &b, before = std::move(before)] {
        if (before)
            before();
        const float half = (kLeftW - 16.0f) * 0.5f;
        const float y = p.leftBottom() + p.px(2.0f);
        a.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        b.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };
}

// ---------------------------------------------------------------------------------------------
// 0. Play: what the manifold is, its key, the world you play it with, the glide and the amp envelope.

// The amp envelope as the engine plays it (manifold::envelopeAt): a note held until it has risen and a moment
// more, then let go. Attack's handle sits at 90% (its time); Release's where the tail reaches -60 dB.
Graph& envelopeGraph(Page& p, Context& ctx, float x, float y, float w, float h) {
    constexpr float kHoldMs = 250.0f; // held beyond the attack, drawn
    auto& g = p.own<Graph>(ctx);
    p.place(g, x, y, w, h);
    g.setInsets(10.0f, 20.0f, 10.0f, 16.0f);
    // The time axis fits the envelope in steps, and holds still under a drag.
    auto seconds = std::make_shared<float>(2.0f);
    const auto axis = [seconds] { return Axis{0.0f, *seconds * 1000.0f, false, true}; };
    const auto fit = [&ctx, &g, seconds] {
        if (g.held())
            return;
        const auto& rest = ctx.model.restParams();
        const float need = (rest[ParamId::attackMs] + kHoldMs + rest[ParamId::releaseMs]) * 1.1e-3f;
        for (float s : {0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 24.0f}) {
            *seconds = s;
            if (need <= s)
                break;
        }
    };
    auto trace = std::make_shared<Trace>();
    g.onPaint = [&ctx, axis, fit, trace](visage::Canvas& canvas, Graph& graph) {
        fit();
        const Axis time = axis();
        hba::kit::drawCaption(canvas, graph, "AMP  \xc2\xb7  HELD, THEN LET GO");
        const Params played = ctx.model.playedParams();
        const double a = played[ParamId::attackMs], r = played[ParamId::releaseMs];
        const double held = (a + kHoldMs) * 1.0e-3;
        std::array<float, 220> env{};
        for (std::size_t i = 0; i < env.size(); ++i) {
            const double s = time.value(static_cast<float>(i) / static_cast<float>(env.size() - 1)) * 1.0e-3;
            env[i] = static_cast<float>(manifold::envelopeAt(s, a, r, held));
        }
        trace->set(env, -0.04f, 1.1f);
        trace->draw(canvas, graph, Look::light, 0.0f);
        const float off = graph.toX(time.unit(static_cast<float>(held * 1000.0)));
        vline(canvas, off, graph.plotY(), graph.plotH(), 1.0f, ctx.theme.inkA(0.12f));
        text(canvas, ctx, ctx.model.format(ParamId::releaseMs, static_cast<float>(time.max)),
             graph.plotX() + graph.plotW() - graph.px(60.0f), graph.plotY() + graph.plotH() + graph.px(2.0f),
             graph.px(60.0f), graph.px(13.0f), 9.5f, 0.42f, Weight::regular, visage::Font::kRight);
    };
    g.watch = [&ctx] { return ctx.model.get(ParamId::attackMs) * 0.013f + ctx.model.get(ParamId::releaseMs) * 0.007f; };
    const float level90 = (0.9f + 0.04f) / 1.14f, levelZero = 0.04f / 1.14f;
    auto attack = hba::kit::handleX(ctx.model, "Attack", ParamId::attackMs);
    attack.place = [&ctx, axis, level90](bool played) {
        return visage::Point{axis().unit(handleNow(ctx, played).played[ParamId::attackMs]), level90};
    };
    attack.pick = [&ctx, axis](visage::Point u) {
        ctx.model.set(ParamId::attackMs, storeThroughRoutes(ctx, ParamId::attackMs, axis().value(u.x)));
    };
    g.addHandle(std::move(attack));
    auto release = hba::kit::handleX(ctx.model, "Release", ParamId::releaseMs);
    release.place = [&ctx, axis, levelZero](bool played) {
        const Params at = handleNow(ctx, played).played;
        return visage::Point{axis().unit(at[ParamId::attackMs] + kHoldMs + at[ParamId::releaseMs]), levelZero};
    };
    release.pick = [&ctx, axis](visage::Point u) {
        const float off = ctx.model.restParams()[ParamId::attackMs] + kHoldMs;
        ctx.model.set(ParamId::releaseMs, storeThroughRoutes(ctx, ParamId::releaseMs, axis().value(u.x) - off));
    };
    g.addHandle(std::move(release));
    return g;
}

std::unique_ptr<Page> playPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PLAY", [&ctx] {
        return static_cast<Mode>(choiceOf(ctx, ParamId::mode)) == Mode::mobius ? std::string("M\xc3\xb6"
                                                                                             "bius")
                                                                               : name(ctx, ParamId::mode);
    });
    Page& p = *page;
    p.setRole("A spiral that rises for ever, five voices bending between chords, or chords that wrap round.");
    p.tokens(ParamId::mode, nullptr, 12.0f, 16.0f);
    p.choices([] { return std::vector<std::string>(kWorldNames.begin(), kWorldNames.end()); },
              [&ctx] { return choiceOf(ctx, ParamId::padProgram); }, [&ctx](int w) { pickWorld(ctx, w); }, "WORLD",
              10.6f, 10.0f);
    auto& key = p.own<hba::kit::Chooser>(ctx, ParamId::rootKey, "KEY");
    auto& scale = p.own<hba::kit::Chooser>(ctx, ParamId::scale, "SCALE");
    pairBelow(p, key, scale);

    hba::kit::glideGraph(p, voicing(), kCentreX, kPlotTop, 236.0f, 150.0f);
    envelopeGraph(p, ctx, kCentreX + 252.0f, kPlotTop, 236.0f, 150.0f);
    p.value(ParamId::glideMs, "GLIDE", kCentreX, 184.0f, 150.0f);
    p.value(ParamId::attackMs, "ATTACK", kCentreX + 252.0f, 184.0f, 110.0f);
    p.value(ParamId::releaseMs, "RELEASE", kCentreX + 378.0f, 184.0f, 110.0f);

    auto& quality = p.own<hba::kit::Chooser>(ctx, ParamId::quality, "QUALITY");
    auto& mpe = p.own<hba::kit::Toggle>(ctx, ParamId::mpeOut, "MPE out");
    auto& keySwitch = p.own<hba::kit::Toggle>(ctx, ParamId::keySwitch, "Key switch");
    auto& retrig = p.own<hba::kit::Toggle>(ctx, ParamId::retrig, "Retrigger");
    p.place(quality, kRightX, 24.0f, 136.0f, 22.0f);
    p.place(mpe, kRightX + 160.0f, 26.0f, 136.0f, 20.0f);
    p.place(keySwitch, kRightX, 70.0f, 140.0f, 20.0f);
    p.place(retrig, kRightX + 160.0f, 70.0f, 136.0f, 20.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        text(canvas, ctx, "Key switch: C0 to D#0 slide to chords A to D.", p.px(kRightX), p.px(118.0f), p.px(kRightW),
             p.px(16.0f), 10.0f, 0.4f);
        text(canvas, ctx, "Retrigger: each note starts the cycle again.", p.px(kRightX), p.px(136.0f), p.px(kRightW),
             p.px(16.0f), 10.0f, 0.4f);
        text(canvas, ctx, "MPE out: the five voices as MIDI on their own channels.", p.px(kRightX), p.px(154.0f),
             p.px(kRightW), p.px(16.0f), 10.0f, 0.4f);
    };
    return page;
}

// ---------------------------------------------------------------------------------------------
// 1. Spiral: the bell the partials pass under, the ratio between them, the chord on top and the cycle.

std::unique_ptr<Page> spiralPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPIRAL  \xc2\xb7  SHEPARD-RISSET",
                                       [&ctx] { return name(ctx, ParamId::spiralDir); });
    Page& p = *page;
    p.setRole(
        "Seven copies of the note, a ratio apart, rise together under a bell: the pitch climbs and never arrives.");
    p.tokens(ParamId::spiralDir, nullptr, 12.0f, 16.0f);
    auto& ratio = p.own<hba::kit::Chooser>(ctx, ParamId::spiralRatio, "RATIO");
    auto& stack = p.own<hba::kit::Chooser>(ctx, ParamId::spiralStack, "STACK");
    pairBelow(p, ratio, stack);
    auto& g = p.display();
    bellGraph(ctx, g, false);
    p.valueAt(ParamId::bellCenter, "BELL CENTER", 0, 0);
    p.valueAt(ParamId::bellWidth, "BELL WIDTH", 1, 0).setRelevant(heldOff(ctx, ParamId::bellWidth));
    p.valueAt(ParamId::phaseOffset, "PHASE", 0, 1);
    p.valueAt(ParamId::rissetGate, "RISSET GATE", 1, 1).setRelevant(heldOff(ctx, ParamId::rissetGate));
    auto& loop = p.own<hba::kit::Chooser>(ctx, ParamId::loopBars, "CYCLE");
    p.place(loop, kRightX, 140.0f, 136.0f, 22.0f);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 2. Chords: the five voices bending through the four chords. Drag a chord's note up or down (it lands on
// semitones; Shift is free), double-click it to put the pack's note back; drag between the notes to move the
// morph. Scale gravity's wells are the rails behind.

class ChordView final : public visage::Frame, public Live {
  public:
    explicit ChordView(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~ChordView() override {
        finish();
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        plot_ = {ctx_.px(28.0f), ctx_.px(20.0f), width() - ctx_.px(38.0f), height() - ctx_.px(38.0f)};
    }

    void tick() override {
        if (!isDrawing())
            return;
        const Now n = manifoldNow(ctx_);
        range(n); // the scale the nodes sit on, kept current for the pointer as well as the picture
        // A drag lets go when the chords change under it (an undo, a preset): its copy would write them back.
        if (dragS_ >= 0 && !(n.matrix == working_))
            finish();
        // What is drawn: the chords, the ribbons from the values as played, the hairline where the next note starts
        // and the playhead where this one plays.
        Key key;
        key(hoverS_)(hoverV_)(n.rootMidi)(said_.empty() ? 0.0 : static_cast<double>(sayX_))(
            sayY_)(n.matrix.isCustom ? 1.0 : 0.0)(nextMorph(n.mode))(ctx_.model.sounding() ? 1.0 : 0.0)(
            ctx_.model.heldByPad(ParamId::morph) ? 1.0 : 0.0);
        for (float v : n.played.values)
            key(v);
        for (const auto& s : n.matrix.offsets)
            for (float o : s)
                key(o);
        if (ctx_.model.sounding())
            key(ctx_.model.visuals().morphPos);
        glow_.target = dragS_ >= 0 ? 1.0f : 0.0f;
        const bool moving = glow_.step(ctx_.dt, 0.05f);
        if (moving || key.value() != key_)
            redraw();
        key_ = key.value();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const Now n = manifoldNow(ctx_);
        const bool mobius = n.mode == Mode::mobius;
        range(n);
        const float x0 = plot_.x, y0 = plot_.y, w = plot_.w, h = plot_.h;
        caps(canvas, ctx_,
             mobius ? "M\xc3\x96"
                      "BIUS  \xc2\xb7  A TO D AND ROUND AN OCTAVE UP"
                    : "COPEDENT  \xc2\xb7  FIVE VOICES, A TO D",
             0.0f, ctx_.px(4.0f), ctx_.px(11.0f), 0.45f);
        // Scale gravity's wells: the scale's notes, brighter as gravity pulls harder.
        const int rootPc = n.played.choice(ParamId::rootKey);
        const std::uint16_t mask = scaleMask(n.played.choice(ParamId::scale));
        const auto gravity = static_cast<float>(n.played[ParamId::gravity]);
        for (int note = static_cast<int>(std::ceil(lo_)); note <= static_cast<int>(hi_); ++note) {
            const int rel = ((note - rootPc) % 12 + 12) % 12; // the note's degree above the key
            if (((mask >> rel) & 1u) == 0u)
                continue;
            const float y = yOf(note);
            canvas.setColor(t.accentA((rel == 0 ? 0.10f : 0.035f) + gravity * (rel == 0 ? 0.12f : 0.07f)));
            canvas.rectangle(x0, y, w, std::max(1.0f, ctx_.px(rel == 0 ? 1.2f : 0.8f)));
            if (rel == 0)
                text(canvas, ctx_, hba::core::midiNoteName(note, false), 0.0f, y - ctx_.px(7.0f), x0 - ctx_.px(4.0f),
                     ctx_.px(12.0f), 8.6f, 0.4f, Weight::regular, visage::Font::kRight);
        }
        // The scenes, and the ribbons through them.
        const int segs = mobius ? kSceneCount : kSceneCount - 1;
        for (int s = 0; s <= segs; ++s) {
            const float x = x0 + static_cast<float>(s) / static_cast<float>(segs) * w;
            vline(canvas, x, y0, h, 1.0f, t.inkA(0.08f));
            std::string label(1, static_cast<char>('A' + s % kSceneCount));
            if (s == kSceneCount)
                label += "\xe2\x80\xb2";
            text(canvas, ctx_, label, x - ctx_.px(12.0f), y0 + h + ctx_.px(3.0f), ctx_.px(24.0f), ctx_.px(13.0f), 10.0f,
                 0.6f, Weight::semibold, visage::Font::kCenter);
        }
        constexpr int kPoints = 200;
        for (auto& r : ribbons_)
            r.setNumPoints(kPoints);
        for (int i = 0; i < kPoints; ++i) {
            const double m = std::min(static_cast<double>(i) / (kPoints - 1), mobius ? 0.9999999 : 1.0);
            const auto eval = manifold::chordPitches(n.played, n.matrix, n.rootMidi, m);
            for (int v = 0; v < kVoiceCount; ++v)
                ribbons_[static_cast<std::size_t>(v)][i] =
                    std::clamp((yOf(eval.pitches[static_cast<std::size_t>(v)]) - y0) / h, -0.2f, 1.2f);
        }
        for (int v = kVoiceCount - 1; v >= 0; --v) {
            const unsigned col = voiceColour(v);
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.12f));
            canvas.graphLine(ribbons_[static_cast<std::size_t>(v)], x0, y0, w, h, ctx_.px(6.0f));
            canvas.setColor(hba::ui::colour::withAlpha(col, v == 0 ? 0.95f : 0.8f));
            canvas.graphLine(ribbons_[static_cast<std::size_t>(v)], x0, y0, w, h, ctx_.px(v == 0 ? 2.0f : 1.5f));
        }
        // The chords' notes as set: the nodes you drag.
        const auto& m = n.matrix;
        for (int s = 0; s < kSceneCount; ++s) {
            for (int v = 0; v < kVoiceCount; ++v) {
                const float x = nodeX(s, segs);
                const float y = yOf(root_ + m.offsets[static_cast<std::size_t>(s)][static_cast<std::size_t>(v)]);
                const bool focus = (s == dragS_ && v == dragV_) || (dragS_ < 0 && s == hoverS_ && v == hoverV_);
                const float d = ctx_.px(focus ? 12.0f : 8.0f);
                canvas.setColor(0xff09090bu);
                canvas.circle(x - d * 0.5f - ctx_.px(1.5f), y - d * 0.5f - ctx_.px(1.5f), d + ctx_.px(3.0f));
                canvas.setColor(focus ? t.ink : voiceColour(v));
                canvas.circle(x - d * 0.5f, y - d * 0.5f, d);
            }
        }
        // Where the next note starts (a hairline: Morph through its routes, where a scrub puts it, or as near as the
        // routes let it) and, while a note sounds, where it plays (the voices lit there).
        const float setX = x0 + static_cast<float>(nextMorph(n.mode)) * w;
        canvas.setColor(t.inkA(0.2f));
        canvas.rectangle(setX - 0.5f, y0, 1.0f, h);
        if (ctx_.model.sounding()) {
            const double pos = std::clamp(static_cast<double>(ctx_.model.visuals().morphPos), 0.0, 1.0);
            const float px = x0 + static_cast<float>(pos) * w;
            canvas.setColor(t.inkA(0.55f));
            canvas.rectangle(px - 0.75f, y0, 1.5f, h);
            const auto eval =
                manifold::chordPitches(n.played, n.matrix, n.rootMidi, mobius ? std::min(pos, 0.9999999) : pos);
            for (int v = 0; v < kVoiceCount; ++v) {
                const float y = yOf(eval.pitches[static_cast<std::size_t>(v)]);
                const float r = ctx_.px(v == 0 ? 5.0f : 4.0f);
                canvas.setColor(hba::ui::colour::withAlpha(voiceColour(v), 0.3f));
                canvas.circle(px - r * 1.8f, y - r * 1.8f, r * 3.6f);
                canvas.setColor(voiceColour(v));
                canvas.circle(px - r, y - r, 2.0f * r);
            }
        }
        if (ctx_.model.heldByPad(ParamId::morph)) // the scrub and the scenes do nothing while the world holds it
            text(canvas, ctx_, "MORPH AND STAGGER HELD BY THE COPEDENT WORLD", x0, y0 - ctx_.px(16.0f), w,
                 ctx_.px(12.0f), 8.6f, 0.5f, Weight::medium, visage::Font::kRight);
        if (dragS_ >= 0 || hoverS_ >= 0) {
            const int s = dragS_ >= 0 ? dragS_ : hoverS_, v = dragS_ >= 0 ? dragV_ : hoverV_;
            const float o = m.offsets[static_cast<std::size_t>(s)][static_cast<std::size_t>(v)];
            char buf[80];
            std::snprintf(buf, sizeof buf, "%c  \xc2\xb7  voice %d  \xc2\xb7  %+.1f st  \xc2\xb7  %s", 'A' + s, v + 1,
                          static_cast<double>(o),
                          hba::core::midiNoteName(static_cast<int>(std::lround(root_ + o)), false).c_str());
            hba::kit::drawDescription(canvas, ctx_, buf, nodeX(s, segs), yOf(root_ + o), width());
        } else if (!said_.empty()) {
            hba::kit::drawDescription(canvas, ctx_, said_, sayX_, sayY_, width());
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const auto hit = nodeAt(e.position);
        hoverS_ = hit.first;
        hoverV_ = hit.second;
        said_.clear();
        if (hoverS_ < 0 && inPlot(e.position)) {
            const Now n = manifoldNow(ctx_);
            const double m = std::clamp((e.position.x - plot_.x) / plot_.w, 0.0f, 1.0f);
            const auto eval = manifold::chordPitches(n.played, n.matrix, n.rootMidi,
                                                     n.mode == Mode::mobius ? std::min(m, 0.9999999) : m);
            char buf[32];
            std::snprintf(buf, sizeof buf, "Morph %.0f%%  \xc2\xb7 ", 100.0 * m);
            said_ = buf;
            for (double pitch : eval.pitches)
                said_ += " " + hba::core::midiNoteName(static_cast<int>(std::lround(pitch)), false);
            sayX_ = e.position.x;
            sayY_ = e.position.y;
        }
        setCursorStyle(hoverS_ >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
    }
    void mouseExit(const visage::MouseEvent&) override {
        hoverS_ = hoverV_ = -1;
        said_.clear();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup() || dragS_ >= 0 || scrubbing_)
            return;
        const auto hit = nodeAt(e.position);
        if (hit.first >= 0) {
            if (e.repeatClickCount() >= 2) { // the pack's note back, one step
                auto m = ctx_.model.sceneMatrix();
                const auto pack = matrixForPack(choiceOf(ctx_, ParamId::voicingPack));
                const auto s = static_cast<std::size_t>(hit.first), v = static_cast<std::size_t>(hit.second);
                if (m.offsets[s][v] != pack.offsets[s][v]) {
                    m.offsets[s][v] = pack.offsets[s][v];
                    m.isCustom = !(m.offsets == pack.offsets);
                    ctx_.model.beginSceneEdit();
                    ctx_.model.setSceneMatrix(m);
                    ctx_.model.endSceneEdit();
                }
                return;
            }
            dragS_ = hit.first;
            dragV_ = hit.second;
            button_ = e.button_id;
            working_ = start_ = ctx_.model.sceneMatrix();
            // The note moves by as far as the pointer does from where it took hold, not to the pointer.
            grab_ = static_cast<double>(
                        working_.offsets[static_cast<std::size_t>(dragS_)][static_cast<std::size_t>(dragV_)]) -
                    (midiAt(e.position.y) - root_);
            ctx_.model.beginSceneEdit();
            return;
        }
        if (!inPlot(e.position))
            return;
        // Between the notes: the morph follows the pointer (Auto-Morph off, in the same step).
        scrubbing_ = true;
        button_ = e.button_id;
        ctx_.settle(ParamId::morph);
        ctx_.model.begin(ParamId::morph);
        if (flagOf(ctx_, ParamId::morphAuto)) {
            ctx_.model.beginJoined(ParamId::morphAuto);
            ctx_.model.set(ParamId::morphAuto, 0.0f);
            ctx_.model.end(ParamId::morphAuto);
        }
        scrub(e.position.x);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (scrubbing_) {
            scrub(e.position.x);
            return;
        }
        if (dragS_ < 0)
            return;
        if (!(ctx_.model.sceneMatrix() == working_)) {
            finish();
            return;
        }
        float offset = static_cast<float>(midiAt(e.position.y) - root_ + grab_);
        if (!e.isShiftDown())
            offset = std::round(offset);
        offset = std::clamp(offset, -24.0f, 48.0f);
        auto& cell = working_.offsets[static_cast<std::size_t>(dragS_)][static_cast<std::size_t>(dragV_)];
        if (cell != offset) {
            cell = offset;
            // Back where it began, the chords are what they were (the drag leaves nothing); else they are the
            // player's own unless they came back to the pack's.
            working_.isCustom =
                working_.offsets == start_.offsets
                    ? start_.isCustom
                    : !(working_.offsets == matrixForPack(choiceOf(ctx_, ParamId::voicingPack)).offsets);
            ctx_.model.setSceneMatrix(working_);
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (button_ != visage::kMouseButtonNone && e.button_id != button_ && !e.isCancelled())
            return;
        finish();
    }

  private:
    void finish() {
        button_ = visage::kMouseButtonNone;
        if (dragS_ >= 0) {
            dragS_ = dragV_ = -1;
            ctx_.model.endSceneEdit();
        }
        if (scrubbing_) {
            scrubbing_ = false;
            ctx_.model.end(ParamId::morph);
        }
    }

    // The morph under the pointer is where the next note starts: Morph stored through its routes (Möbius' a whole
    // turn either way as good), the nearest the routes let it reach.
    void scrub(float x) {
        const float u = std::clamp((x - plot_.x) / std::max(1.0f, plot_.w), 0.0f, 1.0f);
        const bool mobius = static_cast<Mode>(choiceOf(ctx_, ParamId::mode)) == Mode::mobius;
        ctx_.model.set(ParamId::morph, ctx_.model.throughRoutes(ParamId::morph, u, mobius));
    }

    // Where the next note starts along the chords, 0..1: the morph at rest through its routes.
    double nextMorph(Mode mode) const {
        const double m = ctx_.model.restParams()[ParamId::morph];
        return mode == Mode::mobius ? m - std::floor(m) : std::clamp(m, 0.0, 1.0);
    }

    void range(const Now& n) {
        float lo = 1.0e9f, hi = -1.0e9f;
        for (const auto& s : n.matrix.offsets)
            for (float o : s) {
                lo = std::min(lo, o);
                hi = std::max(hi, o);
            }
        if (dragS_ < 0) {       // a drag keeps the scale still under the hand
            root_ = n.rootMidi; // as played, as the ribbons have it
            lo_ = root_ + std::min(lo, -2.0f) - 3.0;
            hi_ = root_ + std::max(hi, 12.0f) + 3.0;
        }
    }
    float yOf(double midi) const {
        return plot_.y + static_cast<float>(1.0 - (midi - lo_) / std::max(1.0, hi_ - lo_)) * plot_.h;
    }
    double midiAt(float y) const { return lo_ + (1.0 - (y - plot_.y) / std::max(1.0f, plot_.h)) * (hi_ - lo_); }
    float nodeX(int s, int segs) const { return plot_.x + static_cast<float>(s) / static_cast<float>(segs) * plot_.w; }
    bool inPlot(visage::Point at) const {
        return at.x >= plot_.x && at.x <= plot_.x + plot_.w && at.y >= plot_.y && at.y <= plot_.y + plot_.h;
    }
    std::pair<int, int> nodeAt(visage::Point at) const {
        const bool mobius = static_cast<Mode>(choiceOf(ctx_, ParamId::mode)) == Mode::mobius;
        const int segs = mobius ? kSceneCount : kSceneCount - 1;
        const auto m = ctx_.model.sceneMatrix();
        float best = ctx_.px(11.0f) * ctx_.px(11.0f);
        std::pair<int, int> out{-1, -1};
        for (int s = 0; s < kSceneCount; ++s)
            for (int v = 0; v < kVoiceCount; ++v) {
                const float dx = at.x - nodeX(s, segs);
                const float dy =
                    at.y - yOf(root_ + m.offsets[static_cast<std::size_t>(s)][static_cast<std::size_t>(v)]);
                if (dx * dx + dy * dy < best) {
                    best = dx * dx + dy * dy;
                    out = {s, v};
                }
            }
        return out;
    }

    struct Box {
        float x = 0.0f, y = 0.0f, w = 1.0f, h = 1.0f;
    };
    Context& ctx_;
    std::array<visage::GraphData, kVoiceCount> ribbons_{};
    SceneMatrix working_{}, start_{};
    double grab_ = 0.0;
    Box plot_{};
    double lo_ = 30.0, hi_ = 80.0, root_ = 41.0;
    int hoverS_ = -1, hoverV_ = -1, dragS_ = -1, dragV_ = -1;
    bool scrubbing_ = false;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    std::string said_;
    float sayX_ = 0.0f, sayY_ = 0.0f;
    std::uint64_t key_ = 0;
    Smooth glow_;
};

std::unique_ptr<Page> chordsPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "CHORDS  \xc2\xb7  COPEDENT", [&ctx] {
        return ctx.model.sceneMatrix().isCustom ? std::string("Custom") : name(ctx, ParamId::voicingPack);
    });
    Page& p = *page;
    p.setRole(
        "Five voices slide through four chords; drag a note to change a chord, drag across to move between them.");
    p.chooser(ParamId::voicingPack, "VOICING");
    p.tokens(ParamId::gravityMode, "GRAVITY", 10.6f, 10.0f);
    p.chooser(ParamId::staggerOrder, "STAGGER ORDER");
    p.toggle(ParamId::anchorSub, "Anchor voice 1 as a sub drone");
    auto& view = p.own<ChordView>(ctx);
    p.place(view, kCentreX - 20.0f, kPlotTop, kCentreW + 30.0f, kPlotH);
    p.valueAt(ParamId::morph, "MORPH", 0, 0).setRelevant(heldOff(ctx, ParamId::morph));
    p.valueAt(ParamId::gravity, "GRAVITY", 1, 0).setRelevant(heldOff(ctx, ParamId::gravity));
    p.valueAt(ParamId::stagger, "STAGGER", 0, 1).setRelevant(heldOff(ctx, ParamId::stagger));
    auto& autoMorph = p.own<hba::kit::Toggle>(ctx, ParamId::morphAuto, "Auto-morph");
    p.place(autoMorph, kRightX + 160.0f, 86.0f, 136.0f, 20.0f);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 3. Sound: the oscillator every partial and voice plays, as a pair detuned against each other.

std::unique_ptr<Page> soundPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "SOUND  \xc2\xb7  OSCILLATOR", [&ctx] { return name(ctx, ParamId::timbre); });
    Page& p = *page;
    p.setRole("The oscillator each partial and voice plays: two of them, detuned against each other and spread wide.");
    p.tokens(ParamId::timbre, nullptr, 11.0f, 11.0f);

    // Two cycles at the root as played, a second into the note: the pair's sum (the centre) and difference (the
    // sides, as wide as Width), so the detune shows as the two drifting apart.
    auto& wave = p.display(kCentreX, kPlotTop, kCentreW, 120.0f);
    wave.setInsets(10.0f, 20.0f, 10.0f, 6.0f);
    auto mid = std::make_shared<Trace>(), side = std::make_shared<Trace>();
    wave.watch = [&ctx] {
        return ctx.model.get(ParamId::timbre) * 7.0f + static_cast<float>(ctx.model.rootMidi()) +
               ctx.model.get(ParamId::mode) * 3.0f;
    };
    wave.onPaint = [&ctx, mid, side](visage::Canvas& canvas, Graph& graph) {
        const Now n = manifoldNow(ctx);
        hba::kit::drawCaption(canvas, graph, "TWO CYCLES  \xc2\xb7  CENTRE AND SIDES");
        hline(canvas, graph.plotX(), graph.toY(0.5f), graph.plotW(), 1.0f, ctx.theme.inkA(0.1f));
        const double ratio = std::exp2(static_cast<double>(n.played[ParamId::detune]) * 0.5 / 1200.0);
        const double hz = midiToHz(n.rootMidi), inc = hz / n.sampleRate;
        const double width = n.played[ParamId::width] * sideShare(n.mode);
        std::array<float, 240> m{}, s{};
        for (std::size_t i = 0; i < m.size(); ++i) {
            const double t = 1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(m.size() - 1) / hz;
            const double pa = t * hz / ratio, pb = t * hz * ratio;
            const double a = manifold::timbreSample(n.played, pa - std::floor(pa), inc / ratio);
            const double b = manifold::timbreSample(n.played, pb - std::floor(pb), inc * ratio);
            m[i] = static_cast<float>(0.5 * (a + b));
            s[i] = static_cast<float>(0.5 * (a - b) * width);
        }
        side->set(s, -1.3f, 1.3f);
        side->draw(canvas, graph, Look::ink, -1.0f, 0.55f);
        mid->set(m, -1.3f, 1.3f);
        mid->draw(canvas, graph, Look::light, 0.5f);
    };

    // The pair beating: how loud the centre and the sides are over two seconds of the root played.
    auto& beat = p.display(kCentreX, kPlotTop + 132.0f, kCentreW, 124.0f);
    beat.setInsets(10.0f, 20.0f, 10.0f, 16.0f);
    const Axis secs{0.0f, 2.0f};
    auto centreT = std::make_shared<Trace>(), sidesT = std::make_shared<Trace>();
    beat.watch = [&ctx] { return static_cast<float>(ctx.model.rootMidi()) + ctx.model.get(ParamId::mode) * 3.0f; };
    beat.onPaint = [&ctx, secs, centreT, sidesT](visage::Canvas& canvas, Graph& graph) {
        const Now n = manifoldNow(ctx);
        const double detune = n.played[ParamId::detune];
        const double hz = midiToHz(n.rootMidi);
        const double beatHz = hz * (std::exp2(detune * 0.5 / 1200.0) - std::exp2(-detune * 0.5 / 1200.0));
        char cap[96];
        std::snprintf(cap, sizeof cap, "BEATING  \xc2\xb7  %s AT %s", hzText(beatHz).c_str(), hzText(hz).c_str());
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, secs, {{0.5f, "0.5 s"}, {1.0f, "1 s"}, {1.5f, "1.5 s"}}, Axis{0.0f, 1.1f},
                           {});
        const double width = n.played[ParamId::width] * sideShare(n.mode);
        std::array<float, 240> c{}, s{};
        for (std::size_t i = 0; i < c.size(); ++i) {
            const double t = secs.value(static_cast<float>(i) / static_cast<float>(c.size() - 1));
            c[i] = static_cast<float>(std::abs(std::cos(std::numbers::pi * beatHz * t)));
            s[i] = static_cast<float>(std::abs(std::sin(std::numbers::pi * beatHz * t)) * width);
        }
        sidesT->set(s, 0.0f, 1.1f);
        sidesT->draw(canvas, graph, Look::ink, 0.0f, 0.6f);
        centreT->set(c, 0.0f, 1.1f);
        centreT->draw(canvas, graph, Look::light, 0.0f);
    };
    beat.describe = [&ctx, secs](visage::Point u) -> std::string {
        const Now n = manifoldNow(ctx);
        const double detune = n.played[ParamId::detune];
        const double hz = midiToHz(n.rootMidi);
        const double beatHz = hz * (std::exp2(detune * 0.5 / 1200.0) - std::exp2(-detune * 0.5 / 1200.0));
        const double t = secs.value(u.x);
        char buf[96];
        std::snprintf(buf, sizeof buf, "%.2f s  \xc2\xb7  centre %s  \xc2\xb7  sides %s", t,
                      dbText(toDb(std::abs(std::cos(std::numbers::pi * beatHz * t)))).c_str(),
                      dbText(toDb(std::abs(std::sin(std::numbers::pi * beatHz * t)) * n.played[ParamId::width] *
                                  sideShare(n.mode)))
                          .c_str());
        return buf;
    };
    // The handle sits where the centre first cancels and the sides peak: across is Detune (the pair's first null
    // lands under the pointer), up is Width (the sides' height there). Each stores what plays there, less what the
    // routes add while a note sounds.
    const Axis level{0.0f, 1.1f};
    auto pair = hba::kit::handle(ctx.model, "Detune / Width", ParamId::detune, ParamId::width);
    pair.place = [&ctx, secs, level](bool played) {
        const Now n = handleNow(ctx, played);
        const double detune = n.played[ParamId::detune];
        const double hz = midiToHz(n.rootMidi);
        const double beatHz = hz * 2.0 * std::sinh(detune * std::numbers::ln2 / 2400.0);
        const double null = beatHz > 1.0e-9 ? 0.5 / beatHz : 1.0e9;
        return visage::Point{std::min(secs.unit(static_cast<float>(std::min(null, 1.0e6))), 1.0f),
                             level.unit(static_cast<float>(n.played[ParamId::width] * sideShare(n.mode)))};
    };
    pair.pick = [&ctx, secs, level](visage::Point u) {
        const Now n = restNow(ctx);
        const double hz = midiToHz(n.rootMidi);
        const double null = std::max(1.0e-3, static_cast<double>(secs.value(u.x)));
        const double detune = 2400.0 / std::numbers::ln2 * std::asinh(0.5 / null / (2.0 * hz));
        ctx.model.set(ParamId::detune, storeThroughRoutes(ctx, ParamId::detune, detune));
        ctx.model.set(ParamId::width, storeThroughRoutes(ctx, ParamId::width, level.value(u.y) / sideShare(n.mode)));
    };
    beat.addHandle(std::move(pair));

    p.valueAt(ParamId::detune, "DETUNE", 0, 0);
    p.valueAt(ParamId::width, "WIDTH", 1, 0);
    auto& pulse = p.valueAt(ParamId::pulseWidth, "PULSE WIDTH", 0, 1);
    pulse.setRelevant([&ctx] { return static_cast<TimbreKind>(choiceOf(ctx, ParamId::timbre)) == TimbreKind::pulse; });
    return page;
}

// ---------------------------------------------------------------------------------------------
// 4. Sub: the mono floor around 52 Hz, and the crossover it sits under.

std::unique_ptr<Page> subPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SUB  \xc2\xb7  MONO FLOOR", [&ctx] {
        return ctx.model.format(ParamId::subCutoff, ctx.model.get(ParamId::subCutoff));
    });
    Page& p = *page;
    p.setRole("A mono sine floor holds the bass still while everything above it moves.");
    p.setNote("Below the crossover the sound is mono;\nthe halo and the width act above it.");
    const Axis freq{20.0f, 500.0f, true};
    const Axis db{-36.0f, 6.0f};
    auto& g = p.display();
    g.setInsets(26.0f, 20.0f, 10.0f, 18.0f);
    auto lowT = std::make_shared<Trace>(), highT = std::make_shared<Trace>(), floorT = std::make_shared<Trace>();
    g.watch = [&ctx] { return static_cast<float>(ctx.model.sampleRate()) * 1.0e-4f; };
    g.onPaint = [&ctx, freq, db, lowT, highT, floorT](visage::Canvas& canvas, Graph& graph) {
        const Now n = manifoldNow(ctx);
        hba::kit::drawCaption(canvas, graph,
                              n.mode == Mode::copedent ? "VOICE 1'S SINE  \xc2\xb7  LR4 CROSSOVER"
                                                       : "SUB-ANCHOR ABOUT 52 Hz  \xc2\xb7  LR4 CROSSOVER");
        hba::kit::drawGrid(canvas, graph, freq,
                           {{30.0f, "30"}, {52.0f, "52"}, {100.0f, "100 Hz", true}, {200.0f, "200"}, {500.0f, "500"}},
                           db, {{-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0 dB", true}});
        std::array<float, 220> lo{}, hi{}, fl{};
        for (std::size_t i = 0; i < lo.size(); ++i) {
            const double hz = freq.value(static_cast<float>(i) / static_cast<float>(lo.size() - 1));
            const auto x = manifold::crossoverResponse(n.played, hz, n.sampleRate);
            lo[i] = toDb(std::abs(x.low));
            hi[i] = toDb(std::abs(x.high));
            fl[i] = toDb(subFloor(n, hz) * pathAt(n, hz).sub);
        }
        highT->set(hi, db.min, db.max);
        highT->draw(canvas, graph, Look::ink, -1.0f, 0.5f);
        lowT->set(lo, db.min, db.max);
        lowT->draw(canvas, graph, Look::ghost);
        floorT->set(fl, db.min, db.max);
        floorT->draw(canvas, graph, Look::light, 0.0f);
    };
    g.describe = [&ctx, freq](visage::Point u) -> std::string {
        const Now n = manifoldNow(ctx);
        const double hz = freq.value(u.x);
        const auto x = manifold::crossoverResponse(n.played, hz, n.sampleRate);
        return hzText(hz) + "  \xc2\xb7  sub " + dbText(toDb(subFloor(n, hz) * pathAt(n, hz).sub)) +
               "  \xc2\xb7  body " + dbText(toDb(std::abs(x.high)));
    };
    // The crossover's handle sits at -6 dB on the split (both sides of an LR4 are -6 dB there).
    auto split = hba::kit::handleX(ctx.model, "Sub X-Over", ParamId::subCutoff);
    split.place = [&ctx, freq, db](bool played) {
        return visage::Point{freq.unit(handleNow(ctx, played).played[ParamId::subCutoff]), db.unit(-6.0f)};
    };
    split.pick = [&ctx, freq](visage::Point u) {
        ctx.model.set(ParamId::subCutoff, storeThroughRoutes(ctx, ParamId::subCutoff, freq.value(u.x)));
    };
    g.addHandle(std::move(split));
    // The floor's height at 52 Hz is Sub-Anchor (through the crossover's low side and Sub Warmth there).
    const auto floorAt52 = [](const Now& n) {
        return subFloor(n, 52.0) * std::abs(manifold::crossoverResponse(n.played, 52.0, n.sampleRate).low) *
               std::abs(subWarmthResponse(n.played, 52.0, n.sampleRate));
    };
    auto level = hba::kit::handleY(ctx.model, "Sub-Anchor", ParamId::subAnchor);
    level.place = [&ctx, freq, db, floorAt52](bool played) {
        const Now n = handleNow(ctx, played);
        const double anchor = std::max(static_cast<double>(n.played[ParamId::subAnchor]), 0.016);
        return visage::Point{freq.unit(52.0f), db.unit(toDb(anchor * floorAt52(n)))};
    };
    level.pick = [&ctx, db, floorAt52](visage::Point u) {
        const double gain = std::pow(10.0, db.value(u.y) / 20.0) / std::max(floorAt52(restNow(ctx)), 1.0e-6);
        ctx.model.set(ParamId::subAnchor, storeThroughRoutes(ctx, ParamId::subAnchor, gain));
    };
    g.addHandle(std::move(level));
    p.valueAt(ParamId::subAnchor, "SUB-ANCHOR", 0, 0);
    p.valueAt(ParamId::subCutoff, "SUB X-OVER", 1, 0);
    p.valueAt(ParamId::subWarmth, "SUB WARMTH", 0, 1);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 5. Shape: the filter over the body, the shaper before it, and the Risset gate over the cycle.

std::unique_ptr<Page> shapePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SHAPE  \xc2\xb7  FILTER, DRIVE, GATE",
                                       [&ctx] { return name(ctx, ParamId::filterMode); });
    Page& p = *page;
    p.setRole("The filter, the drive before it and the Risset gate that pulses faster across each cycle.");
    p.tokens(ParamId::filterMode, nullptr, 10.6f, 10.0f);
    p.chooser(ParamId::driveModel, "SHAPER");

    const Axis freq{20.0f, 20000.0f, true};
    const Axis db{-36.0f, 24.0f};
    auto& g = p.display(kCentreX, kPlotTop, 300.0f, kPlotH);
    g.setInsets(26.0f, 20.0f, 10.0f, 18.0f);
    auto liveT = std::make_shared<Trace>(), restT = std::make_shared<Trace>();
    g.watch = [&ctx] {
        return ctx.model.get(ParamId::filterMode) * 19.0f + ctx.model.get(ParamId::drive) * 3.0f +
               static_cast<float>(ctx.model.sampleRate()) * 1.0e-4f;
    };
    g.onPaint = [&ctx, freq, db, liveT, restT](visage::Canvas& canvas, Graph& graph) {
        const Now n = manifoldNow(ctx);
        const bool shift = n.played.choice(ParamId::filterMode) == static_cast<int>(FilterMode::freqShift);
        std::string cap = name(ctx, ParamId::filterMode) + "  RESPONSE";
        if (shift) {
            char buf[80];
            std::snprintf(buf, sizeof buf, "FREQSHIFT  \xc2\xb7  L %+.0f Hz, R %+.0f Hz",
                          manifold::filterShiftHz(n.played[ParamId::filterHz]),
                          -manifold::filterShiftHz(n.played[ParamId::filterHz]));
            cap = buf;
        }
        hba::kit::drawCaption(canvas, graph, cap);
        hba::kit::drawGrid(canvas, graph, freq, hba::kit::frequencyLines(freq.min, freq.max), db,
                           {{-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0 dB", true}, {12.0f, "+12"}});
        std::array<float, 240> c{};
        const auto fill = [&](const Params& at) {
            for (std::size_t i = 0; i < c.size(); ++i)
                c[i] = toDb(std::abs(manifold::filterResponse(
                    at, freq.value(static_cast<float>(i) / static_cast<float>(c.size() - 1)), n.sampleRate)));
        };
        if (moved(ctx, ParamId::filterHz) || moved(ctx, ParamId::filterRes) || moved(ctx, ParamId::drive)) {
            fill(ctx.model.restParams()); // where the next note starts, while modulation moves this one
            restT->set(c, db.min, db.max);
            restT->draw(canvas, graph, Look::ghost);
        }
        fill(n.played);
        liveT->set(c, db.min, db.max);
        liveT->draw(canvas, graph, Look::light, db.unit(0.0f));
    };
    g.describe = [&ctx, freq](visage::Point u) -> std::string {
        const Now n = manifoldNow(ctx);
        const double hz = freq.value(u.x);
        return hzText(hz) + "  \xc2\xb7  " +
               dbText(toDb(std::abs(manifold::filterResponse(n.played, hz, n.sampleRate))));
    };
    // The handle sits on the response at the cutoff. Across it stores the cutoff that plays under the pointer; up,
    // the resonance whose response at the cutoff is that high (where resonance moves it: on the low-passes and the
    // ladder; a mode it leaves flat keeps its resonance).
    auto cutoff = hba::kit::handle(ctx.model, "Filter", ParamId::filterHz, ParamId::filterRes);
    cutoff.place = [&ctx, freq, db](bool played) {
        const Now n = handleNow(ctx, played);
        const double hz = n.played[ParamId::filterHz];
        return visage::Point{
            freq.unit(static_cast<float>(hz)),
            db.unit(std::clamp(toDb(std::abs(manifold::filterResponse(n.played, hz, n.sampleRate))), db.min, db.max))};
    };
    cutoff.pick = [&ctx, freq, db](visage::Point u) {
        Now n = restNow(ctx);
        const double hz = freq.value(u.x);
        ctx.model.set(ParamId::filterHz, storeThroughRoutes(ctx, ParamId::filterHz, hz));
        n.played[ParamId::filterHz] = static_cast<float>(hz);
        const auto& rs = ctx.model.param(ParamId::filterRes);
        const float target = db.value(u.y);
        float best = n.played[ParamId::filterRes], bestErr = 1.0e9f, lo = 1.0e9f, hi = -1.0e9f;
        for (int i = 0; i <= 94; ++i) {
            n.played[ParamId::filterRes] = rs.min + (rs.max - rs.min) * static_cast<float>(i) / 94.0f;
            const float at = toDb(std::abs(manifold::filterResponse(n.played, hz, n.sampleRate)));
            lo = std::min(lo, at);
            hi = std::max(hi, at);
            if (std::abs(at - target) < bestErr) {
                bestErr = std::abs(at - target);
                best = n.played[ParamId::filterRes];
            }
        }
        if (hi - lo < 1.5f)
            return; // this mode's response at the cutoff does not follow resonance
        ctx.model.set(ParamId::filterRes, storeThroughRoutes(ctx, ParamId::filterRes, best));
    };
    g.addHandle(std::move(cutoff));

    // The shaper's transfer, as mixed by Drive.
    const Axis in{-1.0f, 1.0f}, outAxis{-1.15f, 1.15f};
    auto& shaper = p.display(kCentreX + 312.0f, kPlotTop, 176.0f, 150.0f);
    shaper.setInsets(8.0f, 20.0f, 8.0f, 8.0f);
    auto tf = std::make_shared<Trace>(), restTf = std::make_shared<Trace>(), diag = std::make_shared<Trace>();
    shaper.watch = [&ctx] { return ctx.model.get(ParamId::driveModel) * 23.0f; };
    shaper.onPaint = [&ctx, in, outAxis, tf, restTf, diag](visage::Canvas& canvas, Graph& graph) {
        const Now n = manifoldNow(ctx);
        hba::kit::drawCaption(canvas, graph, "DRIVE  \xc2\xb7  " + name(ctx, ParamId::driveModel));
        hline(canvas, graph.plotX(), graph.toY(0.5f), graph.plotW(), 1.0f, ctx.theme.inkA(0.08f));
        vline(canvas, graph.toX(0.5f), graph.plotY(), graph.plotH(), 1.0f, ctx.theme.inkA(0.08f));
        std::array<float, 160> c{}, d{};
        const auto fill = [&](const Params& at) {
            for (std::size_t i = 0; i < c.size(); ++i)
                c[i] = static_cast<float>(
                    manifold::driveTransfer(at, in.value(static_cast<float>(i) / static_cast<float>(c.size() - 1))));
        };
        for (std::size_t i = 0; i < d.size(); ++i)
            d[i] = in.value(static_cast<float>(i) / static_cast<float>(d.size() - 1));
        diag->set(d, outAxis.min, outAxis.max);
        diag->draw(canvas, graph, Look::ghost, -1.0f, 0.4f);
        if (moved(ctx, ParamId::drive)) {
            fill(ctx.model.restParams());
            restTf->set(c, outAxis.min, outAxis.max);
            restTf->draw(canvas, graph, Look::ghost);
        }
        fill(n.played);
        tf->set(c, outAxis.min, outAxis.max);
        tf->draw(canvas, graph, Look::light, 0.5f);
    };
    // On the transfer at 85% in: a drag up or down drives harder or softer.
    auto drive = hba::kit::handleY(ctx.model, "Drive", ParamId::drive);
    drive.follow = false;
    drive.place = [&ctx, in, outAxis](bool played) {
        const Params at = handleNow(ctx, played).played;
        return visage::Point{in.unit(0.85f), outAxis.unit(static_cast<float>(manifold::driveTransfer(at, 0.85)))};
    };
    shaper.addHandle(std::move(drive));

    // The gate over one cycle (the spiral's own), with the playhead where the engine is.
    auto& gate = p.display(kCentreX + 312.0f, kPlotTop + 160.0f, 176.0f, 96.0f);
    gate.setInsets(8.0f, 20.0f, 8.0f, 8.0f);
    auto gateT = std::make_shared<Trace>();
    gate.onPaint = [&ctx, gateT](visage::Canvas& canvas, Graph& graph) {
        const Now n = manifoldNow(ctx);
        hba::kit::drawCaption(canvas, graph,
                              ctx.model.heldByPad(ParamId::rissetGate) ? "RISSET GATE  \xc2\xb7  HELD BY THE WORLD"
                                                                       : "RISSET GATE");
        std::array<float, 200> c{};
        for (std::size_t i = 0; i < c.size(); ++i)
            c[i] = static_cast<float>(
                manifold::rissetGate(n.played, static_cast<double>(i) / static_cast<double>(c.size() - 1)));
        gateT->set(c, 0.0f, 1.08f);
        gateT->draw(canvas, graph, Look::light, 0.0f);
        if (ctx.model.sounding()) {
            const float x = graph.toX(ctx.model.visuals().barPhase);
            canvas.setColor(ctx.theme.inkA(0.4f));
            canvas.rectangle(x - 0.5f, graph.plotY(), 1.0f, graph.plotH());
        }
    };
    // On the cycle's first trough, where the gate's depth shows: there the gain is 1 - k amount, k the 0.88 the gate
    // takes off a closed pulse less what the 8x train already lets through.
    const double trough = std::log2(1.0 + 0.125 * std::numbers::ln2); // the 4x train's first zero on the warped bar
    const double k = 0.88 * (1.0 - manifold::rissetPulse(trough));
    auto amount = hba::kit::handleY(ctx.model, "Risset Gate", ParamId::rissetGate);
    amount.place = [&ctx, trough, k](bool played) {
        const double a = handleNow(ctx, played).played[ParamId::rissetGate];
        return visage::Point{static_cast<float>(trough), static_cast<float>((1.0 - k * a) / 1.08)};
    };
    amount.pick = [&ctx, k](visage::Point u) {
        const double a = (1.0 - static_cast<double>(u.y) * 1.08) / k;
        ctx.model.set(ParamId::rissetGate, storeThroughRoutes(ctx, ParamId::rissetGate, a));
    };
    gate.addHandle(std::move(amount));

    p.valueAt(ParamId::filterHz, "CUTOFF", 0, 0);
    p.valueAt(ParamId::filterRes, "RESONANCE", 1, 0);
    p.valueAt(ParamId::drive, "DRIVE", 0, 1);
    p.valueAt(ParamId::rissetGate, "RISSET GATE", 1, 1).setRelevant(heldOff(ctx, ParamId::rissetGate));
    return page;
}

// ---------------------------------------------------------------------------------------------
// 6. Space: the halo over everything above the sub.

std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  \xc2\xb7  HALO", [&ctx] {
        return ctx.model.format(ParamId::space, ctx.model.get(ParamId::space));
    });
    Page& p = *page;
    p.setRole("The halo: a chorus and a diffusing reverb on everything above the sub, which stays mono and dry.");
    // How the halo rings once the note stops: the network's loop gain over its mean delay, as level over time, with
    // the Void world's shimmer while the pad plays it.
    const Axis secs{0.0f, 4.0f, false, true};
    const Axis db{-60.0f, 0.0f};
    auto& g = p.display();
    g.setInsets(26.0f, 20.0f, 10.0f, 18.0f);
    auto tail = std::make_shared<Trace>(), restTail = std::make_shared<Trace>();
    const auto paintTail = [](const Halo& halo, Trace& trace, visage::Canvas& canvas, Graph& graph, Look look,
                              const Axis& time, const Axis& level) {
        std::array<float, 200> c{};
        for (std::size_t i = 0; i < c.size(); ++i)
            c[i] = toDb(halo.at(time.value(static_cast<float>(i) / static_cast<float>(c.size() - 1))));
        trace.set(c, level.min, level.max);
        trace.draw(canvas, graph, look, look == Look::light ? 0.0f : -1.0f);
    };
    g.watch = [&ctx] {
        return static_cast<float>(shimmerNow(ctx, false)) * 7.0f + static_cast<float>(ctx.model.sampleRate()) * 1.0e-4f;
    };
    g.onPaint = [&ctx, secs, db, tail, restTail, paintTail](visage::Canvas& canvas, Graph& graph) {
        hba::kit::drawGrid(canvas, graph, secs, {{0.1f, "0.1 s"}, {0.5f, "0.5 s"}, {1.0f, "1 s"}, {2.0f, "2 s"}}, db,
                           {{-48.0f, "-48"}, {-24.0f, "-24"}, {0.0f, "0 dB", true}});
        const double sr = ctx.model.sampleRate();
        const Halo next = haloOf(ctx.model.restParams()[ParamId::space], shimmerNow(ctx, false), sr);
        const Halo now = haloOf(ctx.model.playedParams()[ParamId::space], shimmerNow(ctx, true), sr);
        if (ctx.model.sounding() &&
            (std::abs(next.mix - now.mix) > 1.0e-4 || std::abs(next.feedback - now.feedback) > 1.0e-4))
            paintTail(next, *restTail, canvas, graph, Look::ghost, secs, db);
        paintTail(now, *tail, canvas, graph, Look::light, secs, db);
        char cap[96];
        std::snprintf(cap, sizeof cap, "HALO TAIL  \xc2\xb7  -60 dB IN %.2f s%s", now.t60(),
                      ctx.model.heldByPad(ParamId::space) ? "  \xc2\xb7  HELD BY THE VOID WORLD" : "");
        hba::kit::drawCaption(canvas, graph, cap);
    };
    // On the tail where it is a tenth of a second in: up or down, more or less halo.
    auto amount = hba::kit::handleY(ctx.model, "Space", ParamId::space);
    amount.follow = false;
    amount.place = [&ctx, secs, db](bool played) {
        const Halo halo =
            haloOf(handleNow(ctx, played).played[ParamId::space], shimmerNow(ctx, played), ctx.model.sampleRate());
        return visage::Point{secs.unit(0.1f), std::max(db.unit(toDb(halo.at(0.1))), 0.0f)};
    };
    g.addHandle(std::move(amount));
    p.valueAt(ParamId::space, "SPACE", 0, 0).setRelevant([&ctx] { return !ctx.model.heldByPad(ParamId::space); });
    p.valueAt(ParamId::width, "WIDTH", 1, 0);
    return page;
}

// ---------------------------------------------------------------------------------------------
// 7. Output: the level that leaves, and the limiter that holds its peaks.

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(
        ctx, "OUTPUT", [&ctx] { return ctx.model.format(ParamId::outputDb, ctx.model.get(ParamId::outputDb)); });
    Page& p = *page;
    p.setRole("How loud it leaves, the limiter that holds its peaks under -0.5 dB, and the MPE notes it sends.");
    p.toggle(ParamId::limiter, "Limiter");
    auto& range = p.chooser(ParamId::mpeRange, "MPE BEND RANGE");
    range.setRelevant([&ctx] { return flagOf(ctx, ParamId::mpeOut); });
    const Axis in{-48.0f, 6.0f}, out{-48.0f, 6.0f};
    auto& g = p.display();
    g.setInsets(26.0f, 20.0f, 10.0f, 18.0f);
    auto tr = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.get(ParamId::limiter) * 3.0f; };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, in, out, tr](visage::Canvas& canvas, Graph& graph) {
        const bool limit = flagOf(ctx, ParamId::limiter);
        hba::kit::drawCaption(canvas, graph,
                              limit ? "PEAK IN AND OUT  \xc2\xb7  LIMITED AT -0.5 dB"
                                    : "PEAK IN AND OUT  \xc2\xb7  SOFT CLIP ABOVE -1.1 dB");
        hba::kit::drawGrid(canvas, graph, in, {{-36.0f, "-36"}, {-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0 dB", true}},
                           out, {{-24.0f, "-24"}, {-12.0f, "-12"}, {0.0f, "0 dB", true}});
        const double gain = ctx.model.playedParams()[ParamId::outputDb];
        std::array<float, 200> c{};
        for (std::size_t i = 0; i < c.size(); ++i) {
            const double x = in.value(static_cast<float>(i) / static_cast<float>(c.size() - 1)) + gain;
            c[i] = static_cast<float>(outputTransferDb(x, limit));
        }
        tr->set(c, out.min, out.max);
        tr->draw(canvas, graph, Look::light, 0.0f);
        const auto& v = ctx.model.visuals();
        const float peak = std::max(v.peakL, v.peakR);
        if (v.sounding && peak > 1.0e-5f) { // the block's sample peak at the output
            const float y = graph.toY(out.unit(20.0f * std::log10(peak)));
            canvas.setColor(ctx.theme.accentA(0.6f));
            canvas.rectangle(graph.plotX(), y, graph.plotW(), 1.0f);
        }
    };
    // At -12 dB in, under the knee for every output gain: the line's height there is the gain.
    auto level = hba::kit::handleY(ctx.model, "Output", ParamId::outputDb);
    level.place = [&ctx, in, out](bool played) {
        return visage::Point{in.unit(-12.0f), out.unit(-12.0f + handleNow(ctx, played).played[ParamId::outputDb])};
    };
    level.pick = [&ctx, out](visage::Point u) {
        ctx.model.set(ParamId::outputDb, storeThroughRoutes(ctx, ParamId::outputDb, out.value(u.y) + 12.0f));
    };
    g.addHandle(std::move(level));
    p.valueAt(ParamId::outputDb, "OUTPUT", 0, 0);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        const auto& v = ctx.model.visuals();
        char buf[48];
        std::snprintf(buf, sizeof buf, "Limiting  %.1f dB", v.gainReductionDb < 0.05f ? 0.0 : v.gainReductionDb);
        text(canvas, ctx, buf, p.px(kRightX), p.px(84.0f), p.px(200.0f), p.px(16.0f), 11.0f, 0.6f);
    };
    p.onTick = [&ctx, last = -1.0f]() mutable {
        const float k = ctx.model.visuals().gainReductionDb;
        const bool dirty = k != last;
        last = k;
        return dirty;
    };
    return page;
}

// ---------------------------------------------------------------------------------------------
// Motion: the four modulators, the matrix and the responses.

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1), [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : name(ctx, field(ModField::shape));
    });
    Page& p = *page;
    p.toggle(field(ModField::on), "On");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");
    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    pairBelow(p, follow, ratio);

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
    p.setNote("The mod wheel, pressure and slide\nreach the sound through routes here.");
    hba::kit::addMatrix(p, 150.0f);
    return page;
}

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
        pages_.push_back(spiralPage(ctx));
        pages_.push_back(chordsPage(ctx));
        pages_.push_back(soundPage(ctx));
        pages_.push_back(subPage(ctx));
        pages_.push_back(shapePage(ctx));
        pages_.push_back(spacePage(ctx));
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

    void place() {
        const float t = smoothstep(reveal_.value);
        auto& page = *pages_[current_];
        page.setBounds(0.0f, (1.0f - t) * px(10.0f), width(), height());
        page.setAlphaTransparency(reveal_.value >= 1.0f ? 1.0f : t);
    }

    std::vector<std::unique_ptr<visage::Frame>> pages_;
    std::size_t current_ = 0;
    Smooth reveal_;
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace tg::ui
