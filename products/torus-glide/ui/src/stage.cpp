// SPDX-License-Identifier: AGPL-3.0-or-later
// The stage (411 px): the note and the drone, the six worlds and the modulation sources along the top; the world
// you play on the left, over the manifold the engine plays; the side panel on the right (the bell on the Spiral,
// the four chords on the Copedent and Möbius) with the loop's WAV and MIDI to drag out; and the eight stations
// along the bottom, each with its picture drawn small and live.
#include "panels.h"
#include "pictures.h"
#include "played.h"
#include "world.h"

#include <hba/core/note_name.h>
#include <hba/core/value_text.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/play.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace tg::ui {

using hba::kit::Hotspot;

namespace {

constexpr float kMarginX = 60.0f, kStageW = 1160.0f;
constexpr float kHeroY = 46.0f, kHeroH = 248.0f;
constexpr float kWorldX = kMarginX, kWorldW = 812.0f;
constexpr float kSideX = kWorldX + kWorldW + 16.0f, kSideW = kStageW - kWorldW - 16.0f; // 332
constexpr float kMiniY = 308.0f, kMiniH = 40.0f, kStationLine = 358.0f;
constexpr float kTabX = 236.0f, kTabW = 56.0f, kTabGap = 3.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Play", Focus::play},
    {"Spiral", Focus::spiral},
    {"Chords", Focus::chords},
    {"Sound", Focus::sound},
    {"Sub", Focus::sub},
    {"Shape", Focus::shape},
    {"Space", Focus::space},
    {"Output", Focus::output},
}};

struct Rect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }
std::string valueText(Context& ctx, ParamId id) { return ctx.model.format(id, ctx.model.get(id)); }

std::string stationValue(Context& ctx, Focus f) {
    switch (f) {
    case Focus::play:
        return choiceText(ctx, ParamId::mode) + "  " + choiceText(ctx, ParamId::rootKey) + " " +
               choiceText(ctx, ParamId::scale);
    case Focus::spiral:
        return choiceText(ctx, ParamId::loopBars) + "  " + choiceText(ctx, ParamId::spiralDir);
    case Focus::chords:
        return "Morph " + valueText(ctx, ParamId::morph);
    case Focus::sound:
        return choiceText(ctx, ParamId::timbre) + "  " + valueText(ctx, ParamId::detune);
    case Focus::sub:
        return valueText(ctx, ParamId::subAnchor) + "  " + valueText(ctx, ParamId::subCutoff);
    case Focus::shape:
        return choiceText(ctx, ParamId::filterMode) + "  " + valueText(ctx, ParamId::filterHz);
    case Focus::space:
        return "Halo " + valueText(ctx, ParamId::space) + "  W " + valueText(ctx, ParamId::width);
    case Focus::output:
        return valueText(ctx, ParamId::outputDb) + (flagOf(ctx, ParamId::limiter) ? "  Limit" : "");
    default:
        return {};
    }
}

// ---------------------------------------------------------------------------------------------
// The four chords (Copedent and Möbius): each scene's five notes on its own column, the one the morph is in lit,
// where the morph is between them; click a column to slide there (one step), capture the held notes into one.

class Scenes final : public visage::Frame, public Live {
  public:
    explicit Scenes(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        for (int s = 0; s < kSceneCount; ++s) {
            columns_.push_back(std::make_unique<Hotspot>(
                ctx,
                [&ctx, s] {
                    const auto m = ctx.model.sceneMatrix();
                    const auto& pack = voicingPacks()[static_cast<std::size_t>(
                        std::clamp(choiceOf(ctx, ParamId::voicingPack), 0, kVoicingPackCount - 1))];
                    return std::string("Slide to chord ") + static_cast<char>('A' + s) + ", " +
                           (m.isCustom ? std::string("custom")
                                       : std::string(pack.sceneLabels[static_cast<std::size_t>(s)]));
                },
                [&ctx, s] {
                    ctx.settle(ParamId::morph);
                    ctx.model.jumpToScene(s);
                }));
            addChild(columns_.back().get());
        }
        for (auto& c : columns_)
            row_.push_back(c.get());
        for (auto* c : row_)
            c->setRow(&row_);
    }
    ~Scenes() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void resized() override {
        const float cw = width() / kSceneCount;
        for (int s = 0; s < kSceneCount; ++s)
            columns_[static_cast<std::size_t>(s)]->setBounds(static_cast<float>(s) * cw + ctx_.px(3.0f), 0.0f,
                                                             cw - ctx_.px(6.0f), height() - ctx_.px(40.0f));
    }

    void tick() override {
        for (auto& c : columns_)
            c->sync();
        if (!isDrawing())
            return;
        const auto m = ctx_.model.sceneMatrix();
        Key key;
        key(hover_)(ctx_.model.get(ParamId::voicingPack))(ctx_.model.get(ParamId::mode))(morphNow())(
            ctx_.model.rootMidi())(m.isCustom ? 1.0 : 0.0);
        for (const auto& s : m.offsets)
            for (float o : s)
                key(o);
        if (key.value() != key_)
            redraw();
        key_ = key.value();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto m = ctx_.model.sceneMatrix();
        const bool mobius = static_cast<Mode>(choiceOf(ctx_, ParamId::mode)) == Mode::mobius;
        const int segs = mobius ? kSceneCount : kSceneCount - 1;
        const double at = morphNow() * segs; // 0..segs along the scenes
        float lo = 1.0e9f, hi = -1.0e9f;
        for (const auto& s : m.offsets)
            for (float o : s) {
                lo = std::min(lo, o);
                hi = std::max(hi, o);
            }
        lo -= 2.0f;
        hi += 2.0f;
        const double root = ctx_.model.rootMidi();
        const auto& pack = voicingPacks()[static_cast<std::size_t>(
            std::clamp(choiceOf(ctx_, ParamId::voicingPack), 0, kVoicingPackCount - 1))];
        const float cw = width() / kSceneCount, h = height() - ctx_.px(40.0f);
        for (int s = 0; s < kSceneCount; ++s) {
            const float x0 = static_cast<float>(s) * cw;
            // How near the morph is to this scene: 1 on it, 0 a scene away.
            double d = std::abs(at - s);
            if (mobius)
                d = std::min(d, std::abs(at - (s + kSceneCount)));
            const float near = static_cast<float>(std::clamp(1.0 - d, 0.0, 1.0));
            const bool hov = s == hover_;
            canvas.setColor(t.inkA(0.025f + 0.05f * near + (hov ? 0.03f : 0.0f)));
            canvas.roundedRectangle(x0 + ctx_.px(3.0f), 0.0f, cw - ctx_.px(6.0f), h, ctx_.px(4.0f));
            if (near > 0.01f) {
                canvas.setColor(t.accentA(0.65f * near));
                canvas.rectangle(x0 + ctx_.px(3.0f), 0.0f, cw - ctx_.px(6.0f), ctx_.px(2.0f));
            }
            const std::string letter(1, static_cast<char>('A' + s));
            text(canvas, ctx_, letter, x0 + ctx_.px(9.0f), ctx_.px(7.0f), ctx_.px(20.0f), ctx_.px(16.0f), 13.0f,
                 0.6f + 0.4f * near, Weight::semibold);
            const std::string name =
                m.isCustom ? std::string("Custom") : std::string(pack.sceneLabels[static_cast<std::size_t>(s)]);
            text(canvas, ctx_, name, x0 + ctx_.px(9.0f), h - ctx_.px(18.0f), cw - ctx_.px(14.0f), ctx_.px(13.0f), 8.6f,
                 0.42f + 0.3f * near);
            // The bass note, which names the chord's place.
            const float bass = m.offsets[static_cast<std::size_t>(s)][0];
            text(canvas, ctx_,
                 hba::core::midiNoteName(static_cast<int>(std::lround(root + static_cast<double>(bass))), false),
                 x0 + cw - ctx_.px(40.0f), ctx_.px(9.0f), ctx_.px(32.0f), ctx_.px(13.0f), 9.0f, 0.4f + 0.4f * near,
                 Weight::medium, visage::Font::kRight);
            // The notes, low to high, on the column's own pitch scale.
            const float top = ctx_.px(28.0f), bottom = h - ctx_.px(24.0f);
            for (int v = 0; v < kVoiceCount; ++v) {
                const float o = m.offsets[static_cast<std::size_t>(s)][static_cast<std::size_t>(v)];
                const float y = bottom - (o - lo) / std::max(1.0f, hi - lo) * (bottom - top);
                const float x = x0 + cw * 0.5f + ctx_.px(static_cast<float>(v - 2) * 6.0f);
                const float r = ctx_.px(v == 0 ? 3.6f : 3.0f);
                canvas.setColor(hba::ui::colour::withAlpha(voiceColour(v), 0.45f + 0.55f * near));
                canvas.circle(x - r, y - r, 2.0f * r);
            }
        }
        // Where the morph is, along the scenes.
        const float trackY = h + ctx_.px(6.0f);
        // Möbius runs on round the loop: past D the dot leaves on the right and comes back on the left, to A.
        if (mobius)
            hline(canvas, 0.0f, trackY, width(), std::max(1.0f, ctx_.px(1.0f)), t.inkA(0.14f));
        else
            hline(canvas, cw * 0.5f, trackY, width() - cw, std::max(1.0f, ctx_.px(1.0f)), t.inkA(0.14f));
        const double shown =
            mobius ? at - std::floor(at / kSceneCount) * kSceneCount : std::clamp(at, 0.0, static_cast<double>(segs));
        float mx = cw * 0.5f + static_cast<float>(shown) * cw;
        if (mx >= width())
            mx -= width();
        canvas.setColor(t.accent);
        canvas.circle(mx - ctx_.px(3.5f), trackY - ctx_.px(3.0f), ctx_.px(7.0f));
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int s = sceneAt(e.position.x, e.position.y);
        if (s != hover_) {
            hover_ = s;
            setCursorStyle(s >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        setCursorStyle(visage::MouseCursor::Arrow);
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        if (const int s = sceneAt(e.position.x, e.position.y); s >= 0) {
            ctx_.settle(ParamId::morph);
            ctx_.model.jumpToScene(s);
        }
    }

  private:
    // Where the morph is: as it plays, or at rest where the routes will start the next note (Möbius' may run past
    // 1, round the loop).
    double morphNow() const {
        return ctx_.model.sounding() ? static_cast<double>(ctx_.model.visuals().morphPos)
                                     : static_cast<double>(ctx_.model.restParams()[ParamId::morph]);
    }

    int sceneAt(float x, float y) const {
        if (y < 0.0f || y > height() - ctx_.px(40.0f))
            return -1;
        return std::clamp(static_cast<int>(x / (width() / kSceneCount)), 0, kSceneCount - 1);
    }

    Context& ctx_;
    std::vector<std::unique_ptr<Hotspot>> columns_;
    std::vector<Hotspot*> row_;
    int hover_ = -1;
    std::uint64_t key_ = 0;
};

// The panel beside the world: what earns the space in the mode that plays.
class Side final : public Panel {
  public:
    explicit Side(Context& ctx)
        : Panel(ctx), bell_(add<hba::kit::Graph>(ctx)), scenes_(add<Scenes>(ctx)),
          autoLead_(add<hba::kit::TextButton>(
              ctx, "Auto-lead", [&ctx] { ctx.model.optimizeVoiceLeading(); }, 10.0f)),
          reset_(add<hba::kit::TextButton>(
              ctx, "Reset", [&ctx] { ctx.model.resetSceneMatrix(); }, 10.0f)),
          wav_(add<hba::kit::DragOut>(
              ctx, "WAV",
              [&ctx] {
                  hba::kit::DragOut::Status s;
                  const auto state = ctx.model.resampleState();
                  s.ready = state == ResampleState::ready;
                  s.working = state == ResampleState::rendering;
                  s.failed = state == ResampleState::failed;
                  s.detail = s.ready ? choiceText(ctx, ParamId::loopBars) : std::string("Bounce");
                  return s;
              },
              [&ctx] { ctx.model.startResample(); }, [&ctx] { ctx.model.dragResampledWav(); })),
          midi_(add<hba::kit::DragOut>(
              ctx, "MIDI",
              [] {
                  hba::kit::DragOut::Status s;
                  s.ready = true;
                  s.detail = "MPE";
                  return s;
              },
              [] {}, [&ctx] { ctx.model.dragExportedMidi(); })) {
        bellGraph(ctx, bell_, true);
        // The bounce for the keyboard and a screen reader (dragging the file out takes the pointer).
        bounce_ = &add<Hotspot>(
            ctx,
            [&ctx] {
                const auto state = ctx.model.resampleState();
                return std::string(state == ResampleState::ready       ? "Loop bounced to WAV, ready to drag"
                                   : state == ResampleState::rendering ? "Bouncing the loop to WAV"
                                                                       : "Bounce the loop to WAV");
            },
            [&ctx] {
                if (ctx.model.resampleState() != ResampleState::rendering)
                    ctx.model.startResample();
            });
        for (int s = 0; s < kSceneCount; ++s) {
            const std::string label = std::string("Cap ") + static_cast<char>('A' + s);
            caps_[static_cast<std::size_t>(s)] =
                &add<hba::kit::TextButton>(ctx, label, [&ctx, s] { ctx.model.captureHeldChord(s); }, 9.6f);
        }
    }

    void resized() override {
        const float pad = 12.0f;
        bell_.setBounds(px(pad), px(30.0f), px(kSideW - 2.0f * pad), px(170.0f));
        scenes_.setBounds(px(pad - 3.0f), px(30.0f), px(kSideW - 2.0f * pad + 6.0f), px(150.0f));
        autoLead_.setBounds(px(kSideW - 136.0f), px(7.0f), px(70.0f), px(18.0f));
        reset_.setBounds(px(kSideW - 62.0f), px(7.0f), px(50.0f), px(18.0f));
        const float cw = (kSideW - 2.0f * pad + 6.0f) / kSceneCount;
        for (int s = 0; s < kSceneCount; ++s)
            caps_[static_cast<std::size_t>(s)]->setBounds(px(pad - 3.0f + cw * static_cast<float>(s) + 6.0f),
                                                          px(184.0f), px(cw - 12.0f), px(18.0f));
        const float dw = (kSideW - 2.0f * pad - 8.0f) * 0.5f;
        wav_.setBounds(px(pad), px(kHeroH - 42.0f), px(dw), px(32.0f));
        bounce_->setBounds(px(pad), px(kHeroH - 42.0f), px(dw), px(32.0f));
        midi_.setBounds(px(pad + dw + 8.0f), px(kHeroH - 42.0f), px(dw), px(32.0f));
    }

    void tick() override {
        bounce_->sync();
        const bool spiral = static_cast<Mode>(choiceOf(context_, ParamId::mode)) == Mode::spiral;
        if (spiral != spiral_ || !primed_) {
            primed_ = true;
            spiral_ = spiral;
            if (!spiral)
                bell_.mouseExit({});
            bell_.setVisible(spiral);
            scenes_.setVisible(!spiral);
            autoLead_.setVisible(!spiral);
            reset_.setVisible(!spiral);
            for (auto* c : caps_)
                c->setVisible(!spiral);
            redraw();
        }
        const bool held = context_.model.visuals().heldNoteCount > 0;
        if (held != held_) {
            held_ = held;
            for (auto* c : caps_)
                c->setEnabled(held);
        }
        Key key;
        key(choiceOf(context_, ParamId::voicingPack))(context_.model.sceneMatrix().isCustom ? 1.0 : 0.0)(
            context_.model.get(ParamId::spiralRatio))(context_.model.get(ParamId::bellCenter))(
            context_.model.get(ParamId::bellWidth));
        if (key.value() != key_) {
            key_ = key.value();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        canvas.setColor(0xff0c0d10u);
        canvas.roundedRectangle(0.0f, 0.0f, width(), height(), px(6.0f));
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(0.0f, 0.0f, width(), height(), px(6.0f), 1.0f);
        if (spiral_) {
            caps(canvas, context_, "Bell", px(12.0f), px(11.0f), px(12.0f), 0.55f);
            text(canvas, context_, choiceText(context_, ParamId::spiralRatio), px(56.0f), px(8.0f), px(150.0f),
                 px(16.0f), 10.5f, 0.9f, Weight::semibold);
            text(canvas, context_,
                 valueText(context_, ParamId::bellCenter) + "  \xc2\xb7  " + valueText(context_, ParamId::bellWidth),
                 width() - px(172.0f), px(9.0f), px(160.0f), px(15.0f), 9.6f, 0.5f, Weight::regular,
                 visage::Font::kRight);
        } else {
            caps(canvas, context_, "Chords", px(12.0f), px(11.0f), px(12.0f), 0.55f);
            const auto m = context_.model.sceneMatrix();
            const std::string name = m.isCustom ? std::string("Custom") : choiceText(context_, ParamId::voicingPack);
            text(canvas, context_, name, px(70.0f), px(8.0f), px(140.0f), px(16.0f), 10.5f, 0.9f, Weight::semibold);
        }
    }

  private:
    hba::kit::Graph& bell_;
    Scenes& scenes_;
    hba::kit::TextButton &autoLead_, &reset_;
    hba::kit::DragOut &wav_, &midi_;
    Hotspot* bounce_ = nullptr;
    std::array<hba::kit::TextButton*, kSceneCount> caps_{};
    bool spiral_ = true, primed_ = false, held_ = true;
    std::uint64_t key_ = 0;
};

// ---------------------------------------------------------------------------------------------

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx) : Panel(ctx), world_(adoptWorld(ctx)), side_(add<Side>(ctx)) {
        setName("Stage");
        if (ctx.model.sourceCount() > 1) {
            std::vector<int> list;
            for (int s = 1; s < ctx.model.sourceCount(); ++s)
                if (!ctx.model.isMacro(s))
                    list.push_back(s);
            list.push_back(hba::kit::kNoSource);
            sources_ = &add<hba::kit::SourceStrip>(ctx, std::move(list));
        }
        // What the pointer plays on the drawn strip, for the keyboard and a screen reader.
        readout_ = &add<Hotspot>(
            ctx, [] { return std::string("Play the note"); },
            [this] {
                if (auditioning_)
                    return;
                auditioning_ = true;
                auditionLeft_ = 1.0f; // a second of the note
                context_.model.setAudition(true);
            });
        drone_ = &add<Hotspot>(
            ctx, [&ctx] { return std::string(flagOf(ctx, ParamId::padHold) ? "Drone, on" : "Drone, off"); },
            [this] { toggleDrone(); });
        for (int i = 0; i < kPadProgramCount; ++i) {
            worlds_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, i] {
                    return std::string(kWorldNames[static_cast<std::size_t>(i)]) + " world" +
                           (choiceOf(ctx, ParamId::padProgram) == i ? ", playing" : "");
                },
                [&ctx, i] { pickWorld(ctx, i); }));
            worlds_.back()->setRow(&worlds_);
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

    ~Stage() override { stopAudition(); }

    void resized() override {
        world_->setBounds(px(kWorldX), px(kHeroY), px(kWorldW), px(kHeroH));
        side_.setBounds(px(kSideX), px(kHeroY), px(kSideW), px(kHeroH));
        if (sources_)
            sources_->setBounds(px(670.0f), px(12.0f), px(550.0f), px(26.0f));
        readout_->setBounds(px(56.0f), px(10.0f), px(116.0f), px(30.0f));
        const Rect d = droneRect();
        drone_->setBounds(d.x, d.y, d.w, d.h);
        for (int i = 0; i < kPadProgramCount; ++i) {
            const Rect r = worldTabRect(i);
            worlds_[static_cast<std::size_t>(i)]->setBounds(r.x, r.y, r.w, r.h);
        }
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - colW * 0.5f, px(kMiniY - 4.0f), colW,
                                                              px(kStationLine + 44.0f - kMiniY));
    }

    void tick() override {
        if (auditionLeft_ > 0.0f) { // a pressed note's second
            auditionLeft_ -= context_.dt;
            if (auditionLeft_ <= 0.0f)
                stopAudition();
        }
        drone_->sync();
        for (auto* w : worlds_)
            w->sync();
        for (auto* s : stations_)
            s->sync();
        bool moving = false;
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == hoverStation_ ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.05f) || moving;
        }
        const auto& v = context_.model.visuals();
        Key key;
        key(static_cast<int>(context_.focus))(hoverWorld_)(hoverDrone_ ? 1.0 : 0.0)(v.heldNoteCount > 0 ? v.heldNotes[0]
                                                                                                        : -1)(
            v.sounding ? 1.0 : 0.0)(auditioning_ ? 1.0 : 0.0)(context_.model.rootMidi())(context_.model.wiredKey());
        for (std::size_t i = 0; i < kParamCount; ++i)
            key(context_.model.get(static_cast<ParamId>(i)));
        const auto m = context_.model.sceneMatrix();
        key(m.isCustom ? 1.0 : 0.0);
        for (const auto& s : m.offsets)
            for (float o : s)
                key(o);
        const bool live = context_.model.sounding();
        if (moving || live || wasLive_ || key.value() != key_)
            redraw();
        wasLive_ = live;
        key_ = key.value();
    }

    void draw(visage::Canvas& canvas) override {
        drawTopStrip(canvas);
        drawMinis(canvas);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const float x = e.position.x, y = e.position.y;
        const int w = worldTabAt(x, y), st = stationAt(x, y);
        const bool drone = droneRect().contains(x, y);
        const bool pointing = w >= 0 || st >= 0 || drone || onReadout(x, y);
        setCursorStyle(pointing ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        if (w != hoverWorld_ || st != hoverStation_ || drone != hoverDrone_) {
            hoverWorld_ = w;
            hoverStation_ = st;
            hoverDrone_ = drone;
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        setCursorStyle(visage::MouseCursor::Arrow);
        hoverWorld_ = hoverStation_ = -1;
        hoverDrone_ = false;
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup() || auditioning_)
            return;
        const float x = e.position.x, y = e.position.y;
        if (onReadout(x, y)) {
            auditioning_ = true;
            button_ = e.button_id;
            context_.model.setAudition(true);
            return;
        }
        if (droneRect().contains(x, y)) {
            toggleDrone();
            return;
        }
        if (const int w = worldTabAt(x, y); w >= 0) {
            pickWorld(context_, w);
            return;
        }
        if (const int st = stationAt(x, y); st >= 0)
            context_.setFocus(kStations[static_cast<std::size_t>(st)].focus);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (button_ != visage::kMouseButtonNone && e.button_id != button_ && !e.isCancelled())
            return;
        stopAudition();
    }

  private:
    Panel* adoptWorld(Context& ctx) {
        auto world = makeWorld(ctx);
        auto* raw = world.get();
        addChild(raw);
        ownedWorld_ = std::move(world);
        return raw;
    }

    void toggleDrone() {
        const bool next = !flagOf(context_, ParamId::padHold);
        context_.model.begin(ParamId::padHold);
        context_.model.set(ParamId::padHold, next ? 1.0f : 0.0f);
        context_.model.end(ParamId::padHold);
    }

    void stopAudition() {
        auditionLeft_ = 0.0f;
        button_ = visage::kMouseButtonNone;
        if (!auditioning_)
            return;
        auditioning_ = false;
        context_.model.setAudition(false);
    }

    bool onReadout(float x, float y) const { return x >= px(56.0f) && x < px(172.0f) && y < px(42.0f); }
    Rect droneRect() const { return {px(176.0f), px(14.0f), px(52.0f), px(22.0f)}; }
    Rect worldTabRect(int i) const {
        return {px(kTabX + static_cast<float>(i) * (kTabW + kTabGap)), px(14.0f), px(kTabW), px(22.0f)};
    }
    int worldTabAt(float x, float y) const {
        for (int i = 0; i < kPadProgramCount; ++i)
            if (worldTabRect(i).contains(x, y))
                return i;
        return -1;
    }
    float stationX(int i) const {
        return px(kMarginX + kStageW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }
    int stationAt(float x, float y) const {
        if (y < px(kMiniY - 4.0f))
            return -1;
        const float half = px(kStageW / static_cast<float>(kStationCount) * 0.5f);
        for (int i = 0; i < kStationCount; ++i)
            if (std::abs(x - stationX(i)) < half)
                return i;
        return -1;
    }

    void drawTopStrip(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        caps(canvas, context_, "Note", px(60.0f), px(20.0f), px(12.0f), 0.44f);
        if (v.sounding || auditioning_) {
            const double midi = context_.model.rootMidi();
            const std::string note = hba::core::midiNoteName(static_cast<int>(std::lround(midi)), false);
            const float w =
                tabular(canvas, context_, note, px(94.0f), px(14.0f), px(22.0f), 13.5f, 0.95f, Weight::medium);
            tabular(canvas, context_, hba::core::formatValueText(midiToHz(midi), {hba::core::Unit::hz}),
                    px(94.0f) + w + px(5.0f), px(16.0f), px(20.0f), 10.0f, 0.52f);
        } else {
            text(canvas, context_, "\xe2\x80\x94", px(94.0f), px(14.0f), px(40.0f), px(22.0f), 14.0f, 0.42f);
        }
        const Rect dr = droneRect();
        const bool droneOn = flagOf(context_, ParamId::padHold);
        canvas.setColor(droneOn ? t.accentA(0.22f) : t.inkA(hoverDrone_ ? 0.08f : 0.04f));
        canvas.roundedRectangle(dr.x, dr.y, dr.w, dr.h, px(4.0f));
        canvas.setColor(droneOn ? t.accentA(0.75f) : t.inkA(0.14f));
        canvas.roundedRectangleBorder(dr.x, dr.y, dr.w, dr.h, px(4.0f), 1.0f);
        text(canvas, context_, "DRONE", dr.x, dr.y + px(4.0f), dr.w, dr.h - px(6.0f), 9.2f, droneOn ? 1.0f : 0.58f,
             Weight::semibold, visage::Font::kCenter);
        const int program = choiceOf(context_, ParamId::padProgram);
        for (int i = 0; i < kPadProgramCount; ++i) {
            const Rect r = worldTabRect(i);
            const bool sel = i == program, hov = i == hoverWorld_;
            canvas.setColor(sel ? t.accentA(0.18f) : t.inkA(hov ? 0.08f : 0.03f));
            canvas.roundedRectangle(r.x, r.y, r.w, r.h, px(4.0f));
            canvas.setColor(sel ? t.accentA(0.7f) : t.inkA(hov ? 0.22f : 0.08f));
            canvas.roundedRectangleBorder(r.x, r.y, r.w, r.h, px(4.0f), 1.0f);
            text(canvas, context_, kWorldNames[static_cast<std::size_t>(i)], r.x, r.y + px(3.5f), r.w, r.h - px(6.0f),
                 9.8f, sel ? 0.98f : (hov ? 0.8f : 0.52f), sel ? Weight::semibold : Weight::medium,
                 visage::Font::kCenter);
        }
        if (sources_)
            caps(canvas, context_, "Motion", px(612.0f), px(20.0f), px(12.0f), 0.42f);
    }

    void drawMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const Now p = manifoldNow(context_);
        for (int i = 0; i < kStationCount; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            const auto& st = kStations[idx];
            const bool on = context_.focus == st.focus;
            const float bright = on ? 1.0f : lerp(0.5f, 0.85f, glow_[idx].value);
            const float w = px(kStageW / static_cast<float>(kStationCount)) - px(28.0f), h = px(kMiniH);
            const float x = stationX(i) - w * 0.5f, y = px(kMiniY);
            fillMini(st.focus, p);
            const auto& lines = minis_[idx];
            for (std::size_t l = 0; l < lines.size(); ++l) {
                const unsigned col = st.focus == Focus::chords ? voiceColour(static_cast<int>(l)) : t.accent;
                const float a = (l == 0 ? 1.0f : 0.55f) * bright;
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.14f * a));
                canvas.graphLine(lines[l], x, y, w, h, px(3.6f));
                canvas.setColor(hba::ui::colour::withAlpha(col, 0.9f * a));
                canvas.graphLine(lines[l], x, y, w, h, px(1.25f));
            }
        }
    }

    // Each station's picture, small: the same formulas as its page, from the values as played.
    void fillMini(Focus f, const Now& n) {
        constexpr int kN = 96;
        auto& out = minis_[static_cast<std::size_t>(f)];
        const auto line = [&out](std::size_t i) -> visage::GraphData& {
            if (out.size() <= i)
                out.resize(i + 1);
            if (out[i].numPoints() != kN)
                out[i].setNumPoints(kN);
            return out[i];
        };
        const auto put = [](visage::GraphData& d, int k, double v, double lo, double hi) {
            d[k] = static_cast<float>(std::clamp(1.0 - (v - lo) / (hi - lo), 0.03, 0.97));
        };
        const auto u = [](int k) { return static_cast<double>(k) / (kN - 1); };
        const auto& played = n.played;
        switch (f) {
        case Focus::play: { // the amp envelope: a note held for a second, then let go
            out.resize(1);
            auto& d = line(0);
            const double a = played[ParamId::attackMs], r = played[ParamId::releaseMs];
            const double held = std::max(1.0, a * 1.5e-3);
            const double total = held + std::max(0.3, r * 1.2e-3);
            for (int k = 0; k < kN; ++k)
                put(d, k, manifold::envelopeAt(u(k) * total, a, r, held), -0.08, 1.1);
            break;
        }
        case Focus::spiral: { // the bell over the bank (Spiral's seven steps, Möbius' four octaves)
            out.resize(1);
            auto& d = line(0);
            const bool mobius = n.mode == Mode::mobius;
            const double span = mobius ? manifold::kMobiusCopies : static_cast<double>(kOctaveCount);
            const double bellHz = played[ParamId::bellCenter];
            const double centre = mobius ? manifold::mobiusBellCentre(bellHz, manifold::mobiusFloorMidi(n.rootMidi))
                                         : manifold::spiralBank(n.rootMidi, 0.0, manifold::ratioSemitones(played),
                                                                std::log2(bellHz), played[ParamId::bellWidth])
                                               .centreSteps;
            for (int k = 0; k < kN; ++k)
                put(d, k, manifold::bellWeight(u(k) * span, span, centre, played[ParamId::bellWidth]), -0.06, 1.1);
            break;
        }
        case Focus::chords: { // the five voices through the scenes
            out.resize(kVoiceCount);
            float lo = 1.0e9f, hi = -1.0e9f;
            for (const auto& s : n.matrix.offsets)
                for (float o : s) {
                    lo = std::min(lo, o);
                    hi = std::max(hi, o);
                }
            const double root = std::round(n.rootMidi);
            auto copedent = played;
            copedent[ParamId::mode] = static_cast<float>(Mode::copedent);
            for (int k = 0; k < kN; ++k) {
                const auto eval = manifold::chordPitches(copedent, n.matrix, n.rootMidi, u(k));
                for (int v = 0; v < kVoiceCount; ++v)
                    put(line(static_cast<std::size_t>(v)), k, eval.pitches[static_cast<std::size_t>(v)],
                        root + lo - 2.0, root + hi + 2.0);
            }
            break;
        }
        case Focus::sound: { // two cycles of the oscillator at 110 Hz
            out.resize(1);
            auto& d = line(0);
            for (int k = 0; k < kN; ++k) {
                const double phase = u(k) * 2.0;
                put(d, k, manifold::timbreSample(played, phase - std::floor(phase), 110.0 / n.sampleRate), -1.3, 1.3);
            }
            break;
        }
        case Focus::sub: { // the sub-anchor's floor through the crossover's low side, 20..200 Hz
            out.resize(1);
            auto& d = line(0);
            for (int k = 0; k < kN; ++k) {
                const double hz = 20.0 * std::pow(10.0, u(k));
                put(d, k, subFloor(n, hz) * pathAt(n, hz).sub, -0.06, 1.1);
            }
            break;
        }
        case Focus::shape: { // the filter's response, 20 Hz..20 kHz in dB
            out.resize(1);
            auto& d = line(0);
            for (int k = 0; k < kN; ++k) {
                const double hz = 20.0 * std::pow(1000.0, u(k));
                const double g = std::abs(manifold::filterResponse(played, hz, n.sampleRate));
                put(d, k, 20.0 * std::log10(std::max(1.0e-6, g)), -36.0, 18.0);
            }
            break;
        }
        case Focus::space: { // the halo's tail: the diffusion network's loop gain over its mean delay, 2 s
            out.resize(1);
            auto& d = line(0);
            const Halo halo = haloOf(played[ParamId::space], shimmerNow(context_), n.sampleRate);
            for (int k = 0; k < kN; ++k)
                put(d, k, halo.at(u(k) * 2.0), -0.02, 0.5);
            break;
        }
        case Focus::output: { // level in and out, -48..+6 dB: the output gain, then the ceiling or the soft clip
            out.resize(1);
            auto& d = line(0);
            const double gain = played[ParamId::outputDb];
            const bool limit = played.flag(ParamId::limiter);
            for (int k = 0; k < kN; ++k)
                put(d, k, outputTransferDb(-48.0 + 54.0 * u(k) + gain, limit), -54.0, 6.0);
            break;
        }
        default:
            break;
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

    std::unique_ptr<Panel> ownedWorld_;
    Panel* world_;
    Side& side_;
    hba::kit::SourceStrip* sources_ = nullptr;
    std::array<Smooth, kStationCount> glow_{};
    std::array<std::vector<visage::GraphData>, 10> minis_{};
    int hoverWorld_ = -1, hoverStation_ = -1;
    bool hoverDrone_ = false, auditioning_ = false, wasLive_ = false;
    float auditionLeft_ = 0.0f;
    Hotspot *readout_ = nullptr, *drone_ = nullptr;
    std::vector<Hotspot*> worlds_, stations_;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    std::uint64_t key_ = 0;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace tg::ui
