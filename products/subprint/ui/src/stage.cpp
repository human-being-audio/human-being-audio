// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Subprint 2.0 Hero Stage (411 px):
//   - Top strip: clickable Note/Hz audition readout + Drone toggle + 5 XY World tabs + SourceStrip
//   - Center-left: Enhanced-graphics 5 XY Performance Worlds interactive GPU canvas
//   - Center-right: the Strata card (the print's wave and loop, its generations as tiles, PRINT/STACK/BACK/CLEAR or,
//     while a print is open, SOLO/DONE, LOAD/DRAG)
//   - Bottom strip: 8 signal-path routing stations with live GPU mini-curves
#include "graph_curves.h"
#include "panels.h"
#include "print_row.h"
#include "strata_art.h"

#include <hba/core/hash.h>
#include <hba/core/note_name.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>
#include <hba/kit/touch.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace ln::ui {

namespace {

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;

// Center hero split: XY World Canvas (left) + Live Strata Generation Deck (right)
constexpr float kHeroY = 46.0f, kHeroH = 248.0f;
constexpr float kWorldX = kMarginX, kWorldW = 812.0f;
constexpr float kStrataX = kWorldX + kWorldW + 16.0f, kStrataW = kStageW - kWorldW - 16.0f;

// Bottom 8 routing stations
constexpr float kMiniY = 308.0f, kMiniH = 40.0f, kStationLine = 358.0f;

constexpr std::array<const char*, kPadProgramCount> kWorldNames{"Sculpt", "Reese", "Strata", "Disperse", "Abyss"};

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Play", Focus::play},
    {"Core", Focus::core},
    {"Filter 1", Focus::filt1},
    {"Drive", Focus::drive},
    {"Filter 2", Focus::filt2},
    {"Strata", Focus::strata},
    {"Sub", Focus::sub},
    {"Space", Focus::space},
}};

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string percentOf(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 100.0f)));
    return buf;
}

std::string stationValue(Context& ctx, Focus f) {
    switch (f) {
    case Focus::play:
        return choiceOf(ctx, ParamId::playMode) + "  " +
               ctx.model.format(ParamId::glide, ctx.model.get(ParamId::glide));
    case Focus::core:
        return choiceOf(ctx, ParamId::coreMode);
    case Focus::filt1:
        return choiceOf(ctx, ParamId::filt1Mode) + "  " +
               ctx.model.format(ParamId::filt1Hz, ctx.model.get(ParamId::filt1Hz));
    case Focus::drive:
        return choiceOf(ctx, ParamId::driveType) + "  " + percentOf(ctx.model.get(ParamId::drive));
    case Focus::filt2:
        return choiceOf(ctx, ParamId::filt2Mode) + "  " +
               ctx.model.format(ParamId::filt2Hz, ctx.model.get(ParamId::filt2Hz));
    case Focus::strata: {
        const auto& v = ctx.model.visuals();
        if (ctx.model.openPrint() > 0) { // what the open print reads: the one under it, or for the first nothing
            const bool stacked = ctx.model.inPlay(static_cast<int>(ParamId::strataPos));
            return stacked ? "Reads Gen " + std::to_string(ctx.model.openPrint() - 1) : std::string("First print");
        }
        return (v.hasPrint ? ("Gen " + std::to_string(v.generation) + "  ") : std::string("Live  ")) +
               percentOf(ctx.model.get(ParamId::genMix));
    }
    case Focus::sub:
        return percentOf(ctx.model.get(ParamId::subLevel)) + "  " +
               ctx.model.format(ParamId::subSplit, ctx.model.get(ParamId::subSplit));
    case Focus::space:
        return "D " + percentOf(ctx.model.get(ParamId::disperse)) + "  W " + percentOf(ctx.model.get(ParamId::width));
    default:
        return {};
    }
}

struct Rect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    bool contains(float px_, float py_) const { return px_ >= x && px_ <= x + w && py_ >= y && py_ <= y + h; }
};

// The Strata card's buttons.
enum class Act { print, stack, back, clear, solo, done, load, bounce, count };
constexpr auto kActs = static_cast<std::size_t>(Act::count);

using Hash64 = hba::core::Fnv1a;
using TouchChip = hba::kit::TouchAudition::Chip;

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::mod5), static_cast<int>(ModSource::mod6),
                                    static_cast<int>(ModSource::velocity), static_cast<int>(ModSource::note),
                                    static_cast<int>(ModSource::wheel), static_cast<int>(ModSource::pressure),
                                    static_cast<int>(ModSource::slide), static_cast<int>(ModSource::random),
                                    hba::kit::kNoSource})),
          touch_(ctx.model,
                 {.touchPlay = static_cast<int>(ParamId::touchPlay), .holdParam = static_cast<int>(ParamId::padHold)},
                 [this](bool on, int) { context_.model.setAudition(on); }) {
        setName("Stage");
        droneSpot_ = &add<hba::kit::Hotspot>(
            ctx, [this] { return std::string(touch_.held() ? "Drone, on" : "Drone, off"); },
            [this] {
                touch_.toggleHold();
                redraw();
            });
        playSpot_ = &add<hba::kit::Hotspot>(
            ctx, [this] { return std::string("Touch Play, ") + (touch_.enabled() ? "on" : "off"); },
            [this] {
                touch_.togglePlay();
                redraw();
            });
        prints_ = &add<PrintRow>(ctx);
        for (std::size_t i = 0; i < kActs; ++i)
            actSpots_[i] = &add<hba::kit::Hotspot>(
                ctx, [this, i] { return actName(static_cast<Act>(i)); },
                [this, i] { act(static_cast<Act>(i), 0.0f, 0.0f, visage::kMouseButtonNone); });
        stations_.fill(Smooth{});
        program_ = activeProgram();
        programBefore_ = program_;
        motion_.x = context_.model.get(ParamId::padX);
        motion_.y = context_.model.get(ParamId::padY);
    }

    ~Stage() override {
        touch_.silence();
        endPadDrag();
        endStrataScrub();
        endGenMixDrag();
        context_.leaveTip(*this);
    }

    void resized() override {
        sources_.setBounds(px(562.0f), px(12.0f), px(658.0f), px(26.0f));
        const Rect dr = droneRect();
        droneSpot_->setBounds(dr.x, dr.y, dr.w, dr.h);
        const Rect pr = playRect();
        playSpot_->setBounds(pr.x, pr.y, pr.w, pr.h);
        const Rect tiles = printRowRect();
        prints_->setBounds(tiles.x, tiles.y, tiles.w, tiles.h);
        placeActs();
    }

    void tick() override {
        touch_.sync();
        droneSpot_->sync();
        playSpot_->sync();
        if (const bool open = printOpen(); open != wasOpen_) {
            wasOpen_ = open;
            hoverAct_ = Act::count;
            placeActs();
        }
        for (auto* spot : actSpots_)
            spot->sync();
        const auto& v = context_.model.visuals();
        bool moving = false;

        for (std::size_t i = 0; i < stations_.size(); ++i) {
            stations_[i].target = static_cast<int>(i) == hoverStation_ ? 1.0f : 0.0f;
            moving = stations_[i].step(context_.dt, 0.05f) || moving;
        }

        const int nextProg = activeProgram();
        if (nextProg != program_) {
            programBefore_ = change_ >= 0.5f ? program_ : programBefore_;
            program_ = nextProg;
            change_ = 0.0f;
            moving = true;
        }
        if (change_ < 1.0f) {
            change_ = std::min(1.0f, change_ + context_.dt / 0.18f);
            moving = true;
        }
        if (ripple_ < 1.0f) {
            ripple_ = std::min(1.0f, ripple_ + context_.dt / 0.36f);
            moving = true;
        }

        const float tx = std::clamp(context_.model.get(ParamId::padX), 0.0f, 1.0f);
        const float ty = std::clamp(context_.model.get(ParamId::padY), 0.0f, 1.0f);
        if (std::abs(tx - motion_.x) > 1.0e-4f || std::abs(ty - motion_.y) > 1.0e-4f) {
            motion_.x += (tx - motion_.x) * std::min(1.0f, context_.dt * 20.0f);
            motion_.y += (ty - motion_.y) * std::min(1.0f, context_.dt * 20.0f);
            moving = true;
        } else {
            motion_.x = tx;
            motion_.y = ty;
        }

        const bool live = v.gate || draggingPad_;
        if (live) {
            motion_.phase += context_.dt * 1.45f;
            if (motion_.phase > 10000.0f)
                motion_.phase = std::fmod(motion_.phase, 62.831853f);
        }

        const std::uint64_t printRev = context_.model.printRevision();
        Hash64 h;
        h.add(static_cast<int>(context_.focus))
            .add(program_)
            .add(v.note)
            .add(v.hz)
            .add(v.hasPrint)
            .add(v.generation)
            .add(v.printRootMidi)
            .add(v.padActive)
            .add(v.loopStartNorm)
            .add(v.loopEndNorm)
            .add(v.playheadNorm)
            .add(v.activeGrainCount)
            .add(v.oversampling)
            .add(v.sampleRate)
            .add(static_cast<int>(context_.model.printState()))
            .add(static_cast<int>(context_.model.resampleState()))
            .add(context_.model.resampleNote())
            .add(context_.model.canStepBackPrint())
            .add(context_.model.hasClearablePrint())
            .add(hoverWorld_)
            .add(static_cast<int>(hoverAct_))
            .add(hoverStation_)
            .add(hoverDrone_)
            .add(hoverPlay_)
            .add(touch_.touching())
            .add(printRev);
        for (ParamId id : {ParamId::padX,         ParamId::padY,        ParamId::padProgram, ParamId::padHold,
                           ParamId::touchPlay,    ParamId::playMode,    ParamId::glide,      ParamId::coreMode,
                           ParamId::tone,         ParamId::filt1Mode,   ParamId::filt1Hz,    ParamId::filt1Res,
                           ParamId::drive,        ParamId::asym,        ParamId::filt2Mode,  ParamId::filt2Hz,
                           ParamId::filt2Res,     ParamId::genMix,      ParamId::strataDir,  ParamId::strataPos,
                           ParamId::strataSpan,   ParamId::strataRoute, ParamId::grainLen,   ParamId::grainOverlap,
                           ParamId::grainStretch, ParamId::grainShape,  ParamId::grainSpray, ParamId::grainReverse,
                           ParamId::grainSpread,  ParamId::grainSync,   ParamId::subLevel,   ParamId::subWarmth,
                           ParamId::subSplit,     ParamId::subPhase,    ParamId::disperse,   ParamId::density,
                           ParamId::width,        ParamId::attack,      ParamId::decay,      ParamId::sustain,
                           ParamId::release})
            h.add(context_.model.get(id));

        const std::uint64_t hash = h.value();
        const bool dirty = moving || live || wasSounding_ || scrubbingStrata_ || hash != hash_ || printRev != printRev_;

        if (dirty || !peaksPrimed_) {
            const auto eff = [&](ParamId id) { return v.gate ? context_.model.effective(id) : context_.model.get(id); };
            motion_.rms = v.rms;
            motion_.subPeak = v.subPeak;
            motion_.filt1Hz = eff(ParamId::filt1Hz);
            motion_.filt1Res = eff(ParamId::filt1Res);
            motion_.filt2Hz = eff(ParamId::filt2Hz);
            motion_.filt2Res = eff(ParamId::filt2Res);
            motion_.drive = eff(ParamId::drive);
            motion_.tone = eff(ParamId::tone);
            motion_.genMix = eff(ParamId::genMix);
            motion_.disperse = eff(ParamId::disperse);
            motion_.density = eff(ParamId::density);
            motion_.width = eff(ParamId::width);
            motion_.subWarmth = eff(ParamId::subWarmth);
            motion_.subSplit = eff(ParamId::subSplit);
            motion_.subPhase = eff(ParamId::subPhase);
            motion_.playheadNorm = v.playheadNorm;
            motion_.loopStart = v.loopStartNorm;
            motion_.loopEnd = v.loopEndNorm;
            motion_.generation = v.generation;
            motion_.hasPrint = v.hasPrint;
            motion_.sounding = v.gate;
            motion_.isFreeze = static_cast<int>(std::lround(context_.model.get(ParamId::strataDir))) ==
                               static_cast<int>(StrataDir::freeze);
            motion_.activeGrainCount = v.activeGrainCount;
            motion_.grains = v.grains;
            motion_.filt1Mode =
                static_cast<Filt1Mode>(std::clamp(static_cast<int>(std::lround(context_.model.get(ParamId::filt1Mode))),
                                                  0, static_cast<int>(choices::filt1Mode.size()) - 1));
            motion_.filt2Mode =
                static_cast<Filt2Mode>(std::clamp(static_cast<int>(std::lround(context_.model.get(ParamId::filt2Mode))),
                                                  0, static_cast<int>(choices::filt2Mode.size()) - 1));
            motion_.osRate = v.sampleRate * static_cast<double>(std::max(1, v.oversampling));
            motion_.scope = v.scope;
            motion_.spectrumDb = v.spectrumDb;
            motion_.voicePhases = v.voicePhases;
            if (printRev != printRev_ || !peaksPrimed_) {
                motion_.printPeaks = context_.model.printPeaks();
                peaksPrimed_ = true;
            }
        }

        if (dirty)
            redraw();
        wasSounding_ = live;
        hash_ = hash;
        printRev_ = printRev;
    }

    void draw(visage::Canvas& canvas) override {
        const auto& v = context_.model.visuals();
        drawTopStrip(canvas, v);
        drawWorldCanvas(canvas, v);
        drawStrataCard(canvas, v);
        drawMinis(canvas);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const float x = e.position.x, y = e.position.y;
        const int wTab = worldTabAt(x, y);
        const Act rawAct = actAt(x, y);
        const Act over = actEnabled(rawAct) ? rawAct : Act::count;
        const int st = stationAt(x, y);
        const bool overDrone = droneRect().contains(x, y);
        const bool overPlay = playRect().contains(x, y);
        const bool overNote = onReadout(x, y) || overDrone || overPlay;
        const bool overInteractive = overNote || wTab >= 0 || over != Act::count || st >= 0 ||
                                     worldRect().contains(x, y) || (waveScrubs() && strataWaveRect().contains(x, y)) ||
                                     genMixBarRect().contains(x, y);

        setCursorStyle(overInteractive ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        if (overPlay) {
            context_.hoverTip(*this, static_cast<int>(ParamId::touchPlay),
                              "When on, pressing the world sounds a note while held; right-click for menu.");
        } else if (overDrone) {
            context_.hoverTip(*this, static_cast<int>(ParamId::padHold),
                              "Latch the drone note hands-free; right-click for menu.");
        } else {
            context_.leaveTip(*this);
        }
        if (wTab != hoverWorld_ || over != hoverAct_ || st != hoverStation_ || overDrone != hoverDrone_ ||
            overPlay != hoverPlay_) {
            hoverWorld_ = wTab;
            hoverAct_ = over;
            hoverStation_ = st;
            hoverDrone_ = overDrone;
            hoverPlay_ = overPlay;
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        setCursorStyle(visage::MouseCursor::Arrow);
        context_.leaveTip(*this);
        if (hoverWorld_ != -1 || hoverAct_ != Act::count || hoverStation_ != -1 || hoverDrone_ || hoverPlay_) {
            hoverWorld_ = -1;
            hoverAct_ = Act::count;
            hoverStation_ = -1;
            hoverDrone_ = false;
            hoverPlay_ = false;
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const float x = e.position.x, y = e.position.y;
        if (droneRect().contains(x, y)) {
            touch_.chipDown(TouchChip::hold, e, context_, *this);
            return;
        }
        if (playRect().contains(x, y)) {
            touch_.chipDown(TouchChip::play, e, context_, *this);
            return;
        }
        if (touch_.touching() || draggingPad_ || scrubbingStrata_ || draggingGenMix_ || dragWavArmed_)
            return;
        if (e.shouldTriggerPopup()) {
            if (worldTabAt(x, y) >= 0)
                return hba::kit::showControlMenu(context_, *this, static_cast<int>(ParamId::padProgram), e.position);
            if (worldRect().contains(x, y))
                return hba::kit::showAxesMenu(context_, *this, static_cast<int>(ParamId::padX),
                                              static_cast<int>(ParamId::padY), e.position);
            if (strataWaveRect().contains(x, y) && waveScrubs())
                return hba::kit::showControlMenu(context_, *this, static_cast<int>(ParamId::strataPos), e.position);
            if (genMixBarRect().contains(x, y))
                return hba::kit::showControlMenu(context_, *this, static_cast<int>(ParamId::genMix), e.position);
            return;
        }

        if (onReadout(x, y)) {
            if (e.isLeftButton())
                touch_.audition();
            return;
        }
        if (const int wTab = worldTabAt(x, y); wTab >= 0) {
            context_.model.begin(ParamId::padProgram);
            context_.model.set(ParamId::padProgram, static_cast<float>(wTab));
            context_.model.end(ParamId::padProgram);
            ripple_ = 0.0f;
            redraw();
            return;
        }
        if (worldRect().contains(x, y)) {
            if (e.repeatClickCount() >= 2) {
                context_.model.beginPair(ParamId::padX, ParamId::padY);
                context_.model.set(ParamId::padX, 0.5f);
                context_.model.set(ParamId::padY, 0.5f);
                context_.model.endPair(ParamId::padX, ParamId::padY);
                ripple_ = 0.0f;
                redraw();
                return;
            }
            endPadDrag();
            draggingPad_ = true;
            pressButton_ = e.button_id;
            fineDrag_ = e.isShiftDown();
            dragOriginX_ = x;
            dragOriginY_ = y;
            dragStartX_ = context_.model.get(ParamId::padX);
            dragStartY_ = context_.model.get(ParamId::padY);
            context_.model.beginPair(ParamId::padX, ParamId::padY);
            updatePadPointer(x, y, e.isShiftDown());
            touchingPad_ = true;
            context_.model.begin(ParamId::padTouch);
            context_.model.set(ParamId::padTouch, 1.0f);
            context_.model.end(ParamId::padTouch);
            ripple_ = 0.0f;
            redraw();
            return;
        }
        if (strataWaveRect().contains(x, y)) {
            if (e.repeatClickCount() >= 2) {
                context_.setFocus(Focus::strata);
                return;
            }
            if (!waveScrubs())
                return;
            endStrataScrub();
            scrubbingStrata_ = true;
            pressButton_ = e.button_id;
            context_.model.begin(ParamId::strataPos);
            updateStrataScrub(x);
            redraw();
            return;
        }
        if (genMixBarRect().contains(x, y)) {
            endGenMixDrag();
            draggingGenMix_ = true;
            pressButton_ = e.button_id;
            context_.model.begin(ParamId::genMix);
            updateGenMixDrag(x);
            redraw();
            return;
        }
        if (const Act pressed = actAt(x, y); pressed != Act::count) {
            act(pressed, x, y, e.button_id);
            return;
        }
        if (strataCardRect().contains(x, y)) {
            context_.setFocus(Focus::strata);
            return;
        }
        if (const int st = stationAt(x, y); st >= 0) {
            context_.openStation(kStations[static_cast<std::size_t>(st)].focus);
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (draggingPad_) {
            updatePadPointer(e.position.x, e.position.y, e.isShiftDown());
            return;
        }
        if (scrubbingStrata_) {
            updateStrataScrub(e.position.x);
            return;
        }
        if (draggingGenMix_) {
            updateGenMixDrag(e.position.x);
            return;
        }
        if (dragWavArmed_ && std::hypot(e.position.x - dragWavStartX_, e.position.y - dragWavStartY_) > px(4.0f)) {
            dragWavArmed_ = false;
            pressButton_ = visage::kMouseButtonNone;
#if defined(__linux__)
            hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
            context_.model.dragResampledFile();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        touch_.mouseUp(e);
        if (pressButton_ != visage::kMouseButtonNone && e.button_id != pressButton_ && !e.isCancelled())
            return;
        pressButton_ = visage::kMouseButtonNone;
        if (draggingPad_)
            endPadDrag();
        if (scrubbingStrata_)
            endStrataScrub();
        if (draggingGenMix_)
            endGenMixDrag();
        if (dragWavArmed_ && !e.isCancelled() && actAt(e.position.x, e.position.y) == Act::bounce &&
            actEnabled(Act::bounce)) {
            context_.model.resample();
            redraw();
        }
        dragWavArmed_ = false;
    }

  private:
    int activeProgram() const {
        return std::clamp(static_cast<int>(std::lround(context_.model.get(ParamId::padProgram))), 0,
                          kPadProgramCount - 1);
    }

    bool onReadout(float x, float y) const { return x >= px(56.0f) && x < px(168.0f) && y < px(42.0f); }
    Rect droneRect() const { return {px(172.0f), px(14.0f), px(48.0f), px(22.0f)}; }
    Rect worldTabRect(int i) const {
        const float startX = px(228.0f);
        const float w = px(50.0f);
        const float gap = px(3.0f);
        return {startX + static_cast<float>(i) * (w + gap), px(14.0f), w, px(22.0f)};
    }
    int worldTabAt(float x, float y) const {
        for (int i = 0; i < kPadProgramCount; ++i)
            if (worldTabRect(i).contains(x, y))
                return i;
        return -1;
    }

    Rect worldRect() const { return {px(kWorldX), px(kHeroY), px(kWorldW), px(kHeroH)}; }
    Rect playRect() const {
        const Rect r = worldRect();
        return {r.x + px(10.0f), r.y + r.h - px(30.0f), px(56.0f), px(20.0f)};
    }
    Rect strataCardRect() const { return {px(kStrataX), px(kHeroY), px(kStrataW), px(kHeroH)}; }
    // The wave gives the row of prints its place once there are any.
    Rect strataWaveRect() const {
        return {px(kStrataX + 12.0f), px(kHeroY + 34.0f), px(kStrataW - 24.0f),
                px(context_.model.prints().empty() ? 112.0f : 72.0f)};
    }
    Rect printRowRect() const { return {px(kStrataX + 12.0f), px(kHeroY + 111.0f), px(kStrataW - 24.0f), px(36.0f)}; }
    Rect genMixBarRect() const { return {px(kStrataX + 68.0f), px(kHeroY + 151.0f), px(kStrataW - 120.0f), px(20.0f)}; }

    bool printOpen() const { return context_.model.openPrint() > 0; }
    // The first print reads no other, so while it is open its wave is only a picture.
    bool waveScrubs() const { return context_.model.inPlay(static_cast<int>(ParamId::strataPos)); }

    // Two rows: what the prints do (while one is open, SOLO and DONE), then audio in and out. Empty: not showing.
    Rect actRect(Act which) const {
        const float bx = px(kStrataX + 12.0f), bw = px(kStrataW - 24.0f), gap = px(6.0f), h = px(26.0f);
        const float first = px(kHeroY + 178.0f), second = px(kHeroY + 210.0f), half = (bw - gap) * 0.5f;
        const float room = bw - 3.0f * gap;
        const bool open = printOpen();
        switch (which) {
        case Act::print:
            return open ? Rect{} : Rect{bx, first, room * 0.30f, h};
        case Act::stack:
            return open ? Rect{} : Rect{bx + room * 0.30f + gap, first, room * 0.32f, h};
        case Act::back:
            return open ? Rect{} : Rect{bx + room * 0.62f + 2.0f * gap, first, room * 0.19f, h};
        case Act::clear:
            return open ? Rect{} : Rect{bx + room * 0.81f + 3.0f * gap, first, room * 0.19f, h};
        case Act::solo:
            return open ? Rect{bx, first, half, h} : Rect{};
        case Act::done:
            return open ? Rect{bx + half + gap, first, half, h} : Rect{};
        case Act::load:
            return {bx, second, half, h};
        case Act::bounce:
            return {bx + half + gap, second, half, h};
        default:
            return {};
        }
    }

    Act actAt(float x, float y) const {
        for (std::size_t i = 0; i < kActs; ++i)
            if (const Rect r = actRect(static_cast<Act>(i)); r.w > 0.0f && r.contains(x, y))
                return static_cast<Act>(i);
        return Act::count;
    }

    void placeActs() {
        for (std::size_t i = 0; i < kActs; ++i) {
            const Rect r = actRect(static_cast<Act>(i));
            actSpots_[i]->setVisible(r.w > 0.0f);
            actSpots_[i]->setBounds(r.x, r.y, r.w, r.h);
        }
    }

    std::string resampledNote() const { return hba::core::midiNoteName(context_.model.resampleNote(), false); }

    std::string actLabel(Act which) const {
        const auto wav = context_.model.resampleState();
        switch (which) {
        case Act::print:
            return "PRINT";
        case Act::stack:
            return "STACK +1";
        case Act::back:
            return "BACK";
        case Act::clear:
            return "CLEAR";
        case Act::solo:
            return "SOLO";
        case Act::done:
            return "DONE";
        case Act::load:
            return "LOAD AUDIO";
        case Act::bounce:
            return wav == ResampleState::rendering ? "RENDER..."
                   : wav == ResampleState::failed  ? "RETRY WAV"
                   : wav == ResampleState::ready   ? "DRAG " + resampledNote() + " WAV \xe2\x86\x97"
                                                   : "BOUNCE WAV";
        default:
            return {};
        }
    }

    std::string actName(Act which) const {
        switch (which) {
        case Act::print:
            return context_.model.printState() == PrintState::failed ? "Print failed. Make a new print" : "Print";
        case Act::stack:
            return "Stack a print";
        case Act::back:
            return "Remove the last print";
        case Act::clear:
            return "Clear the prints";
        case Act::solo:
            return context_.model.printSolo() ? "Solo the open print, on" : "Solo the open print, off";
        case Act::done:
            return "Close the open print";
        case Act::load:
            return "Load audio";
        default:
            if (context_.model.resampleState() == ResampleState::failed)
                return "WAV failed. Retry bounce";
            return context_.model.resampleState() == ResampleState::ready
                       ? resampledNote() + " WAV ready to drag. Press to bounce the note played now"
                       : "Bounce WAV";
        }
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

    void updatePadPointer(float x, float y, bool shiftDown) {
        const Rect r = worldRect();
        if (r.w <= 1.0f || r.h <= 1.0f)
            return;
        if (shiftDown && !fineDrag_) {
            dragOriginX_ = x;
            dragOriginY_ = y;
            dragStartX_ = context_.model.get(ParamId::padX);
            dragStartY_ = context_.model.get(ParamId::padY);
        }
        fineDrag_ = shiftDown;
        float nx = (x - r.x) / r.w;
        float ny = (r.y + r.h - y) / r.h;
        if (fineDrag_) {
            nx = dragStartX_ + (x - dragOriginX_) / r.w * 0.16f;
            ny = dragStartY_ + (dragOriginY_ - y) / r.h * 0.16f;
        }
        context_.model.set(ParamId::padX, std::clamp(nx, 0.0f, 1.0f));
        context_.model.set(ParamId::padY, std::clamp(ny, 0.0f, 1.0f));
        redraw();
    }

    void endPadDrag() {
        if (touchingPad_) {
            touchingPad_ = false;
            context_.model.begin(ParamId::padTouch);
            context_.model.set(ParamId::padTouch, 0.0f);
            context_.model.end(ParamId::padTouch);
        }
        if (draggingPad_) {
            draggingPad_ = false;
            context_.model.endPair(ParamId::padX, ParamId::padY);
            redraw();
        }
    }

    void updateStrataScrub(float x) {
        const Rect r = strataWaveRect();
        const float nx = std::clamp((x - r.x) / std::max(1.0f, r.w), 0.0f, 1.0f);
        context_.model.set(ParamId::strataPos, nx);
        redraw();
    }

    void endStrataScrub() {
        if (!scrubbingStrata_)
            return;
        scrubbingStrata_ = false;
        context_.model.end(ParamId::strataPos);
        redraw();
    }

    bool actEnabled(Act which) const {
        const auto& model = context_.model;
        switch (which) {
        case Act::stack:
            return !model.prints().empty() && model.canStackPrint();
        case Act::back:
            return model.canStepBackPrint();
        case Act::clear:
            return model.hasClearablePrint() || model.printState() == PrintState::printing;
        case Act::bounce:
            return model.resampleState() != ResampleState::rendering && model.canResample();
        default:
            return which != Act::count;
        }
    }

    void updateGenMixDrag(float x) {
        const float trackX = px(kStrataX + 72.0f);
        const float trackW = std::max(1.0f, px(kStrataW - 128.0f));
        const float nx = std::clamp((x - trackX) / trackW, 0.0f, 1.0f);
        context_.model.set(ParamId::genMix, nx);
        redraw();
    }

    void endGenMixDrag() {
        if (!draggingGenMix_)
            return;
        draggingGenMix_ = false;
        context_.model.end(ParamId::genMix);
        redraw();
    }

    void act(Act which, float x, float y, visage::MouseButton button) {
        if (!actEnabled(which))
            return;
        auto& model = context_.model;
        switch (which) {
        case Act::print:
            model.triggerPrint(false);
            if (model.get(ParamId::genMix) < 0.05f) {
                model.beginJoined(ParamId::genMix);
                model.set(ParamId::genMix, 0.78f);
                model.end(ParamId::genMix);
            }
            break;
        case Act::stack:
            model.triggerPrint(true);
            break;
        case Act::back:
            model.stepBackPrint();
            break;
        case Act::clear:
            model.clearPrint();
            break;
        case Act::solo:
            model.setPrintSolo(!model.printSolo());
            break;
        case Act::done:
            if (actSpots_[static_cast<std::size_t>(Act::done)]->hasKeyboardFocus())
                prints_->focusLive();
            model.setOpenPrint(0);
            break;
        case Act::load:
            model.loadAudioFile();
            break;
        case Act::bounce:
            // A file that is ready is dragged, and a press let go in place bounces the note played now.
            if (model.resampleState() != ResampleState::ready || button == visage::kMouseButtonNone) {
                model.resample();
            } else {
                dragWavArmed_ = true;
                pressButton_ = button;
                dragWavStartX_ = x;
                dragWavStartY_ = y;
            }
            break;
        default:
            break;
        }
        redraw();
    }

    void drawTopStrip(visage::Canvas& canvas, const Visuals& v) {
        const auto& t = context_.theme;
        caps(canvas, context_, "Note", px(60.0f), px(20.0f), px(12.0f), 0.44f);
        if (v.note < 0 || v.hz <= 0.0f) {
            text(canvas, context_, "\xe2\x80\x94", px(94.0f), px(14.0f), px(40.0f), px(22.0f), 14.0f, 0.42f);
        } else {
            const std::string note = hba::core::midiNoteName(v.note, false);
            const float w =
                tabular(canvas, context_, note, px(94.0f), px(14.0f), px(22.0f), 13.5f, 0.95f, Weight::medium);
            char hz[24];
            if (v.hz >= 100.0f)
                std::snprintf(hz, sizeof hz, "%.0fHz", static_cast<double>(v.hz));
            else
                std::snprintf(hz, sizeof hz, "%.1fHz", static_cast<double>(v.hz));
            tabular(canvas, context_, hz, px(94.0f) + w + px(5.0f), px(16.0f), px(20.0f), 10.0f, 0.52f);
        }

        const Rect dr = droneRect();
        const bool droneOn = touch_.held();
        canvas.setColor(droneOn ? t.accentA(0.22f) : t.inkA(hoverDrone_ ? 0.09f : 0.05f));
        canvas.roundedRectangle(dr.x, dr.y, dr.w, dr.h, px(4.0f));
        canvas.setColor(droneOn ? t.accentA(0.75f) : t.inkA(hoverDrone_ ? 0.24f : 0.14f));
        canvas.roundedRectangleBorder(dr.x, dr.y, dr.w, dr.h, px(4.0f), 1.0f);
        text(canvas, context_, "DRONE", dr.x, dr.y + px(4.0f), dr.w, dr.h - px(6.0f), 9.2f, droneOn ? 1.0f : 0.58f,
             Weight::semibold, visage::Font::kCenter);

        for (int i = 0; i < kPadProgramCount; ++i) {
            const Rect r = worldTabRect(i);
            const bool sel = (i == program_);
            const bool hov = (i == hoverWorld_);
            const unsigned col = worldColour::forProgram(i);
            canvas.setColor(sel ? hba::ui::colour::withAlpha(col, 0.20f) : t.inkA(hov ? 0.08f : 0.03f));
            canvas.roundedRectangle(r.x, r.y, r.w, r.h, px(4.0f));
            canvas.setColor(sel ? hba::ui::colour::withAlpha(col, 0.72f) : t.inkA(hov ? 0.22f : 0.08f));
            canvas.roundedRectangleBorder(r.x, r.y, r.w, r.h, px(4.0f), 1.0f);
            text(canvas, context_, kWorldNames[static_cast<std::size_t>(i)], r.x, r.y + px(3.5f), r.w, r.h - px(6.0f),
                 9.8f, sel ? 0.98f : (hov ? 0.80f : 0.52f), sel ? Weight::semibold : Weight::medium,
                 visage::Font::kCenter);
        }

        caps(canvas, context_, "Motion", px(508.0f), px(20.0f), px(12.0f), 0.42f);
    }

    void drawWorldCanvas(visage::Canvas& canvas, const Visuals& v) {
        const auto& t = context_.theme;
        const Rect r = worldRect();
        const float sc = context_.scale;
        const float blend = smoothstep(change_);
        const unsigned worldCol = hba::ui::colour::lerpArgb(worldColour::forProgram(programBefore_),
                                                            worldColour::forProgram(program_), blend);

        if (change_ < 0.995f)
            drawStrataArt(canvas, programBefore_, r.x, r.y, r.w, r.h, motion_, sc, 1.0f);
        drawStrataArt(canvas, program_, r.x, r.y, r.w, r.h, motion_, sc, blend);

        canvas.setColor(hba::ui::colour::withAlpha(worldCol, 0.28f));
        canvas.roundedRectangleBorder(r.x, r.y, r.w, r.h, px(6.0f), 1.0f);

        // Crosshair, ripple & luminous XY puck
        const float padX = std::clamp(context_.model.get(ParamId::padX), 0.0f, 1.0f);
        const float padY = std::clamp(context_.model.get(ParamId::padY), 0.0f, 1.0f);
        const float mx = r.x + padX * r.w;
        const float my = r.y + (1.0f - padY) * r.h;
        const bool engaged = v.padActive || draggingPad_;

        canvas.saveState();
        canvas.trimClampBounds(r.x, r.y, r.w, r.h);

        canvas.setColor(t.inkA(engaged ? 0.34f : 0.16f));
        canvas.rectangle(r.x, my - 0.5f, r.w, 1.0f);
        canvas.rectangle(mx - 0.5f, r.y, 1.0f, r.h);

        if (ripple_ < 0.995f) {
            const float rad = (10.0f + smoothstep(ripple_) * 44.0f) * sc;
            canvas.setColor(hba::ui::colour::withAlpha(worldCol, (1.0f - ripple_) * 0.75f));
            canvas.ring(mx - rad, my - rad, 2.0f * rad, 1.6f * sc);
        }

        const float dotR = (7.5f + 2.0f * std::clamp(v.subPeak, 0.0f, 1.0f)) * sc;
        canvas.setColor(hba::ui::colour::withAlpha(worldCol, engaged ? 0.38f : 0.22f));
        canvas.circle(mx - dotR * 2.1f, my - dotR * 2.1f, dotR * 4.2f);
        canvas.setColor(0xff09090bu);
        canvas.circle(mx - dotR, my - dotR, 2.0f * dotR);
        canvas.setColor(engaged ? 0xffffffffu : worldCol);
        canvas.ring(mx - dotR, my - dotR, 2.0f * dotR, 2.0f * sc);
        canvas.setColor(0xffffffffu);
        canvas.circle(mx - 2.2f * sc, my - 2.2f * sc, 4.4f * sc);

        // Corner axis labels (Y top-left, X bottom-right, subtitle top-right)
        const auto capsInfo = padCaptions(static_cast<PadProgram>(program_));
        const auto drawPill = [&](float px0, float py0, const std::string& label, const std::string& val) {
            const float pw = px(158.0f), ph = px(20.0f);
            canvas.setColor(0xb809090bu);
            canvas.roundedRectangle(px0, py0, pw, ph, px(4.0f));
            canvas.setColor(hba::ui::colour::withAlpha(worldCol, 0.35f));
            canvas.roundedRectangleBorder(px0, py0, pw, ph, px(4.0f), 1.0f);
            text(canvas, context_, label, px0 + px(8.0f), py0 + px(3.0f), pw - px(46.0f), ph - px(4.0f), 9.6f, 0.82f,
                 Weight::medium);
            text(canvas, context_, val, px0 + pw - px(40.0f), py0 + px(3.0f), px(34.0f), ph - px(4.0f), 9.6f, 0.96f,
                 Weight::semibold, visage::Font::kRight);
        };
        const std::string yCaption = (program_ == static_cast<int>(PadProgram::strata) && motion_.isFreeze)
                                         ? std::string("Mix & Length")
                                         : std::string(capsInfo.yLabel);
        drawPill(r.x + px(10.0f), r.y + px(10.0f), std::string("Y  ") + yCaption, percentOf(padY));
        drawPill(r.x + r.w - px(168.0f), r.y + r.h - px(30.0f), std::string("X  ") + std::string(capsInfo.xLabel),
                 percentOf(padX));

        const Rect pr = playRect();
        const bool playOn = touch_.enabled();
        canvas.setColor(playOn ? t.accentA(0.24f) : (hoverPlay_ ? 0xd014161cu : 0xb809090bu));
        canvas.roundedRectangle(pr.x, pr.y, pr.w, pr.h, px(4.0f));
        canvas.setColor(playOn ? t.accentA(0.78f) : t.inkA(hoverPlay_ ? 0.28f : 0.16f));
        canvas.roundedRectangleBorder(pr.x, pr.y, pr.w, pr.h, px(4.0f), 1.0f);
        text(canvas, context_, "PLAY", pr.x, pr.y + px(3.0f), pr.w, pr.h - px(4.0f), 9.2f,
             playOn ? 1.0f : (hoverPlay_ ? 0.85f : 0.60f), Weight::semibold, visage::Font::kCenter);

        const int open = context_.model.openPrint();
        text(canvas, context_, open > 0 ? "Editing Gen " + std::to_string(open) : std::string(capsInfo.subtitle),
             r.x + r.w - px(290.0f), r.y + px(12.0f), px(278.0f), px(16.0f), 9.6f, open > 0 ? 0.95f : 0.56f,
             open > 0 ? Weight::semibold : Weight::regular, visage::Font::kRight);

        canvas.restoreState();
    }

    void drawStrataCard(visage::Canvas& canvas, const Visuals& v) {
        const auto& t = context_.theme;
        const Rect card = strataCardRect();
        const float sc = context_.scale;

        canvas.setColor(0xff0d0e11u);
        canvas.roundedRectangle(card.x, card.y, card.w, card.h, px(6.0f));
        const bool open = printOpen();
        canvas.setColor(open         ? hba::ui::colour::withAlpha(worldColour::strata, 0.95f)
                        : v.hasPrint ? hba::ui::colour::withAlpha(worldColour::strata, 0.32f)
                                     : t.inkA(0.10f));
        canvas.roundedRectangleBorder(card.x, card.y, card.w, card.h, px(6.0f), open ? px(1.6f) : 1.0f);

        // Header: whose sound the controls show + route mode
        const auto& tiles = context_.model.prints();
        const auto state = context_.model.printState();
        caps(canvas, context_, open ? "EDITING" : "STRATA", card.x + px(12.0f), card.y + px(11.0f), px(12.0f),
             open ? 0.95f : 0.55f);
        const std::string badge =
            state == PrintState::failed ? std::string("PRINT FAILED")
            : open ? tiles[static_cast<std::size_t>(context_.model.openPrint() - tiles.front().generation)].label
                   : (state == PrintState::printing ? std::string("PRINTING...") : context_.model.printLabel());
        text(canvas, context_, badge, card.x + px(open ? 76.0f : 70.0f), card.y + px(9.0f), px(168.0f), px(16.0f),
             10.5f, 0.94f, Weight::semibold);
        const std::string routeLabel = open ? std::string{} : choiceOf(context_, ParamId::strataRoute);
        text(canvas, context_, routeLabel, card.x + card.w - px(90.0f), card.y + px(10.0f), px(78.0f), px(15.0f), 9.5f,
             0.56f, Weight::medium, visage::Font::kRight);

        const Rect wr = strataWaveRect();
        canvas.setColor(0xff07080bu);
        canvas.roundedRectangle(wr.x, wr.y, wr.w, wr.h, px(4.0f));
        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(wr.x, wr.y, wr.w, wr.h, px(4.0f), 1.0f);

        const float midY = wr.y + wr.h * 0.5f;
        hline(canvas, wr.x + px(4.0f), midY, wr.w - px(8.0f), 1.0f, t.inkA(0.08f));

        const bool scrubs = v.hasPrint && waveScrubs();
        const float lx0 = wr.x + v.loopStartNorm * wr.w;
        const float lx1 = wr.x + v.loopEndNorm * wr.w;
        if (scrubs) {
            canvas.setColor(hba::ui::colour::withAlpha(worldColour::strata, 0.14f));
            canvas.rectangle(lx0, wr.y + px(1.0f), std::max(px(2.0f), lx1 - lx0), wr.h - px(2.0f));
            canvas.setColor(hba::ui::colour::withAlpha(worldColour::strata, 0.60f));
            canvas.rectangle(lx0, wr.y + px(1.0f), 1.2f * sc, wr.h - px(2.0f));
            canvas.rectangle(lx1 - 1.2f * sc, wr.y + px(1.0f), 1.2f * sc, wr.h - px(2.0f));
        }

        canvas.saveState();
        canvas.trimClampBounds(wr.x + px(1.0f), wr.y + px(1.0f), wr.w - px(2.0f), wr.h - px(2.0f));

        const auto& peaks = motion_.printPeaks;
        constexpr int kN = PrintBuffer::kWaveformPoints;
        const float barStep = wr.w / static_cast<float>(kN);
        for (int i = 0; i < kN; i += 2) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const float pk =
                v.hasPrint ? peaks[static_cast<std::size_t>(i)] : (0.08f + 0.06f * std::abs(std::sin(u * 14.0f)));
            const bool inside = !v.hasPrint || (u >= v.loopStartNorm && u <= v.loopEndNorm);
            const float bh = std::max(1.5f * sc, pk * (wr.h * 0.44f));
            const unsigned col = v.hasPrint ? (inside ? hba::ui::colour::lerpArgb(worldColour::strata, t.accent, 0.25f)
                                                      : hba::ui::colour::withAlpha(worldColour::strata, 0.30f))
                                            : t.inkA(0.09f);
            canvas.setColor(col);
            canvas.rectangle(wr.x + u * wr.w, midY - bh, std::max(1.2f * sc, barStep * 1.4f), bh * 2.0f);
        }

        if (v.hasPrint) {
            if (motion_.isFreeze && v.activeGrainCount > 0) {
                const int cnt = std::clamp(v.activeGrainCount, 0, TelemetrySnapshot::kMaxVisualGrains);
                for (int gi = 0; gi < cnt; ++gi) {
                    const auto& gv = v.grains[static_cast<std::size_t>(gi)];
                    if (gv.env <= 0.01f)
                        continue;
                    const float gx = wr.x + std::clamp(gv.posNorm, 0.0f, 1.0f) * wr.w;
                    const float gy = midY - gv.pan * wr.h * 0.28f;
                    const float gh = wr.h * (0.16f + 0.36f * gv.env);
                    const unsigned gCol = gv.dir < 0.0f ? worldColour::abyss : t.accent;
                    canvas.setColor(hba::ui::colour::withAlpha(gCol, 0.28f * gv.env));
                    canvas.rectangle(gx - 2.2f * sc, gy - gh * 0.5f, 4.4f * sc, gh);
                    canvas.setColor(hba::ui::colour::withAlpha(gCol, 0.85f * gv.env));
                    canvas.rectangle(gx - 0.8f * sc, gy - gh * 0.5f, 1.6f * sc, gh);
                }
            }
            const float phX = wr.x + v.playheadNorm * wr.w;
            canvas.setColor(scrubs ? 0xffffffffu : 0u);
            canvas.rectangle(phX - 0.8f * sc, wr.y + px(2.0f), 1.6f * sc, wr.h - px(4.0f));
        } else if (tiles.empty()) {
            canvas.setColor(0xc807080bu);
            canvas.roundedRectangle(wr.x + wr.w * 0.5f - px(92.0f), wr.y + wr.h * 0.5f - px(11.0f), px(184.0f),
                                    px(22.0f), px(4.0f));
            text(canvas, context_, "Click PRINT to capture Gen 2", wr.x, wr.y + wr.h * 0.5f - px(8.0f), wr.w, px(16.0f),
                 10.2f, 0.68f, Weight::medium, visage::Font::kCenter);
        }

        canvas.restoreState();

        const float barY = card.y + px(156.0f);
        const float genSet = context_.model.get(ParamId::genMix);
        const float genLive = v.gate ? context_.model.effective(ParamId::genMix) : genSet;
        const float present = context_.model.inPlay(static_cast<int>(ParamId::genMix)) ? 1.0f : 0.45f;
        caps(canvas, context_, "GEN MIX", card.x + px(12.0f), barY, px(12.0f), 0.45f * present);
        text(canvas, context_, percentOf(genSet), card.x + card.w - px(52.0f), barY - px(2.0f), px(40.0f), px(14.0f),
             10.0f, 0.85f * present, Weight::medium, visage::Font::kRight);
        const float trackX = card.x + px(72.0f);
        const float trackW = card.w - px(128.0f);
        hline(canvas, trackX, barY + px(5.0f), trackW, px(2.0f), t.inkA(0.14f));
        const float fillW = trackW * std::clamp(genLive, 0.0f, 1.0f);
        canvas.setColor(v.hasPrint ? hba::ui::colour::withAlpha(worldColour::strata, present) : t.accentA(0.55f));
        canvas.rectangle(trackX, barY + px(4.0f), fillW, px(3.0f));
        const float thumbX = trackX + trackW * std::clamp(genSet, 0.0f, 1.0f);
        canvas.setColor(hba::ui::colour::withAlpha(0xffffffffu, present));
        canvas.circle(thumbX - px(3.5f), barY + px(2.0f), px(7.0f));

        for (std::size_t i = 0; i < kActs; ++i) {
            const Act which = static_cast<Act>(i);
            const Rect br = actRect(which);
            if (br.w <= 0.0f)
                continue;
            const bool en = actEnabled(which), hov = which == hoverAct_ && en;
            const bool solo = which == Act::solo && context_.model.printSolo();
            const bool pri = which == Act::print || which == Act::stack || which == Act::done || solo ||
                             (which == Act::bounce && context_.model.resampleState() == ResampleState::ready);
            const unsigned accent = which == Act::stack || solo ? worldColour::strata : t.accent;

            if (pri && en) {
                canvas.setColor(hba::ui::colour::withAlpha(accent, hov ? 0.34f : 0.22f));
                canvas.roundedRectangle(br.x, br.y, br.w, br.h, px(4.0f));
                canvas.setColor(hba::ui::colour::withAlpha(accent, hov ? 0.90f : 0.65f));
                canvas.roundedRectangleBorder(br.x, br.y, br.w, br.h, px(4.0f), 1.0f);
            } else {
                canvas.setColor(t.inkA(hov ? 0.11f : 0.045f));
                canvas.roundedRectangle(br.x, br.y, br.w, br.h, px(4.0f));
                canvas.setColor(t.inkA(hov ? 0.28f : (en ? 0.14f : 0.06f)));
                canvas.roundedRectangleBorder(br.x, br.y, br.w, br.h, px(4.0f), 1.0f);
            }
            text(canvas, context_, actLabel(which), br.x, br.y + px(5.5f), br.w, br.h - px(8.0f), 9.4f,
                 en ? (pri ? 0.98f : 0.84f) : 0.28f, pri ? Weight::semibold : Weight::medium, visage::Font::kCenter);
        }
    }

    void drawMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const bool played = m.sounding();
        const auto at = [&](ParamId id) { return played ? m.effective(id) : m.get(id); };
        const auto pick = [&](ParamId id) { return static_cast<int>(std::lround(m.get(id))); };
        const auto& v = m.visuals();
        const double osRate = v.sampleRate * static_cast<double>(std::max(1, v.oversampling));

        const auto fill = [](visage::GraphData& d, const float* vals, std::size_t n, float lo, float hi) {
            if (d.numPoints() != static_cast<int>(n))
                d.setNumPoints(static_cast<int>(n));
            for (std::size_t k = 0; k < n; ++k)
                d[static_cast<int>(k)] = std::clamp(1.0f - (vals[k] - lo) / (hi - lo), 0.02f, 0.98f);
        };

        for (int i = 0; i < kStationCount; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            const auto& st = kStations[idx];
            const bool on = context_.focus == st.focus;
            const float glow = stations_[idx].value;
            const float w = px(kStageW / static_cast<float>(kStationCount)) - px(24.0f), h = px(kMiniH);
            const float x = stationX(i) - w * 0.5f, y = px(kMiniY);
            auto& data = minis_[idx];
            auto& ghost = ghosts_[idx];

            Hash64 mh;
            switch (st.focus) {
            case Focus::play: {
                const float att = m.get(ParamId::attack), dec = m.get(ParamId::decay), sus = m.get(ParamId::sustain),
                            rel = m.get(ParamId::release);
                const auto hVal = mh.add(att).add(dec).add(sus).add(rel).value();
                if (hVal != miniHash_[idx]) {
                    miniHash_[idx] = hVal;
                    miniHasGhost_[idx] = false;
                    std::array<float, 96> env{};
                    const float a = 0.04f + 0.22f * std::sqrt(std::clamp(att / 800.0f, 0.0f, 1.0f));
                    const float d = 0.04f + 0.24f * std::sqrt(std::clamp(dec / 4000.0f, 0.0f, 1.0f));
                    const float r = 0.04f + 0.24f * std::sqrt(std::clamp(rel / 2500.0f, 0.0f, 1.0f));
                    const float s = std::clamp(sus, 0.0f, 1.0f);
                    for (std::size_t k = 0; k < env.size(); ++k) {
                        const float u = static_cast<float>(k) / static_cast<float>(env.size() - 1);
                        if (u < a)
                            env[k] = u / a;
                        else if (u < a + d)
                            env[k] = 1.0f - (1.0f - s) * (u - a) / d;
                        else if (u < 1.0f - r)
                            env[k] = s;
                        else
                            env[k] = s * (1.0f - (u - (1.0f - r)) / r);
                    }
                    fill(data, env.data(), env.size(), -0.05f, 1.1f);
                }
                break;
            }
            case Focus::core: {
                const int cmI = std::clamp(pick(ParamId::coreMode), 0, static_cast<int>(choices::coreMode.size()) - 1);
                const float tn = at(ParamId::tone);
                const auto hVal = mh.add(cmI).add(tn).value();
                if (hVal != miniHash_[idx]) {
                    miniHash_[idx] = hVal;
                    miniHasGhost_[idx] = true;
                    const auto cm = static_cast<CoreMode>(cmI);
                    const auto c1 = coreWaveCurve(cm, tn, 0.0f);
                    const auto c2 = coreWaveCurve(cm, tn, 0.14f);
                    fill(data, c1.data(), c1.size(), -1.25f, 1.25f);
                    fill(ghost, c2.data(), c2.size(), -1.25f, 1.25f);
                }
                break;
            }
            case Focus::filt1: {
                const int fmI =
                    std::clamp(pick(ParamId::filt1Mode), 0, static_cast<int>(choices::filt1Mode.size()) - 1);
                const float fc = at(ParamId::filt1Hz), res = at(ParamId::filt1Res), tn = at(ParamId::tone);
                const auto hVal = mh.add(fmI).add(fc).add(res).add(tn).add(osRate).value();
                if (hVal != miniHash_[idx]) {
                    miniHash_[idx] = hVal;
                    miniHasGhost_[idx] = false;
                    const auto c = filt1DbCurve(static_cast<Filt1Mode>(fmI), fc, res, tn, osRate);
                    fill(data, c.data(), c.size(), kFilterFloorDb, kFilterCeilingDb);
                }
                break;
            }
            case Focus::drive: {
                const int dtI =
                    std::clamp(pick(ParamId::driveType), 0, static_cast<int>(choices::driveType.size()) - 1);
                const float drv = at(ParamId::drive), asy = at(ParamId::asym);
                const auto hVal = mh.add(dtI).add(drv).add(asy).value();
                if (hVal != miniHash_[idx]) {
                    miniHash_[idx] = hVal;
                    miniHasGhost_[idx] = false;
                    const auto c = shaperTransferCurve(static_cast<DriveType>(dtI), drv, asy);
                    fill(data, c.data(), c.size(), -1.25f, 1.25f);
                }
                break;
            }
            case Focus::filt2: {
                const int fmI =
                    std::clamp(pick(ParamId::filt2Mode), 0, static_cast<int>(choices::filt2Mode.size()) - 1);
                const float fc = at(ParamId::filt2Hz), res = at(ParamId::filt2Res), wd = at(ParamId::width);
                const auto hVal = mh.add(fmI).add(fc).add(res).add(wd).add(osRate).value();
                if (hVal != miniHash_[idx]) {
                    miniHash_[idx] = hVal;
                    miniHasGhost_[idx] = true;
                    const auto fm = static_cast<Filt2Mode>(fmI);
                    const auto cL = filt2DbCurve(fm, fc, res, wd, false, osRate);
                    const auto cR = filt2DbCurve(fm, fc, res, wd, true, osRate);
                    fill(data, cL.data(), cL.size(), kFilterFloorDb, kFilterCeilingDb);
                    fill(ghost, cR.data(), cR.size(), kFilterFloorDb, kFilterCeilingDb);
                }
                break;
            }
            case Focus::strata: {
                const auto hVal = mh.add(v.hasPrint).add(printRev_).value();
                if (hVal != miniHash_[idx]) {
                    miniHash_[idx] = hVal;
                    miniHasGhost_[idx] = false;
                    std::array<float, 96> env{};
                    for (std::size_t k = 0; k < env.size(); ++k)
                        env[k] = v.hasPrint ? motion_.printPeaks[k * 2u]
                                            : (0.18f + 0.14f * std::sin(static_cast<float>(k) * 0.25f));
                    fill(data, env.data(), env.size(), -0.05f, 1.05f);
                }
                break;
            }
            case Focus::sub: {
                const float lvl = at(ParamId::subLevel), wm = at(ParamId::subWarmth), ph = at(ParamId::subPhase);
                const auto hVal = mh.add(lvl).add(wm).add(ph).value();
                if (hVal != miniHash_[idx]) {
                    miniHash_[idx] = hVal;
                    miniHasGhost_[idx] = false;
                    const auto sw = subWaveCurve(lvl, wm, ph);
                    fill(data, sw.data(), sw.size(), -1.15f, 1.15f);
                }
                break;
            }
            case Focus::space: {
                const float f1 = at(ParamId::filt1Hz), dp = at(ParamId::disperse), wd = at(ParamId::width);
                const auto hVal = mh.add(f1).add(dp).add(wd).add(v.sampleRate).value();
                if (hVal != miniHash_[idx]) {
                    miniHash_[idx] = hVal;
                    miniHasGhost_[idx] = true;
                    const auto phL = dispersePhaseNormCurve(f1, dp, wd, false, v.sampleRate);
                    const auto phR = dispersePhaseNormCurve(f1, dp, wd, true, v.sampleRate);
                    fill(data, phL.data(), phL.size(), -0.05f, 1.05f);
                    fill(ghost, phR.data(), phR.size(), -0.05f, 1.05f);
                }
                break;
            }
            default:
                continue;
            }

            const float bright = on ? 1.0f : lerp(0.54f, 0.86f, glow);
            const unsigned lineCol = (st.focus == Focus::strata && v.hasPrint) ? worldColour::strata : t.accent;
            if (miniHasGhost_[idx]) {
                canvas.setColor(t.inkA(0.32f * bright));
                canvas.graphLine(ghost, x, y, w, h, px(1.0f));
            }
            canvas.setColor(hba::ui::colour::withAlpha(lineCol, 0.14f * bright));
            canvas.graphLine(data, x, y, w, h, px(3.8f));
            canvas.setColor(hba::ui::colour::withAlpha(lineCol, 0.92f * bright));
            canvas.graphLine(data, x, y, w, h, px(1.3f));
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
            const float glow = stations_[static_cast<std::size_t>(i)].value;
            const float cx = stationX(i);
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(cx - colW * 0.36f, y - px(1.0f), colW * 0.72f, px(2.0f));
            }
            text(canvas, context_, st.name, cx - colW * 0.5f, y + px(7.0f), colW, px(16.0f), 11.2f,
                 on ? 0.98f : lerp(0.58f, 0.88f, glow), on ? Weight::semibold : Weight::medium, visage::Font::kCenter);
            text(canvas, context_, stationValue(context_, st.focus), cx - colW * 0.5f, y + px(24.0f), colW, px(14.0f),
                 9.5f, on ? 0.72f : 0.40f, Weight::regular, visage::Font::kCenter);
        }
    }

    hba::kit::SourceStrip& sources_;
    std::array<Smooth, kStationCount> stations_{};
    std::array<visage::GraphData, kStationCount> minis_{};
    std::array<visage::GraphData, kStationCount> ghosts_{};
    std::array<std::uint64_t, kStationCount> miniHash_{};
    std::array<bool, kStationCount> miniHasGhost_{};

    StrataMotion motion_{};
    int program_ = 1;
    int programBefore_ = 1;
    float change_ = 1.0f;
    float ripple_ = 1.0f;

    int hoverWorld_ = -1;
    Act hoverAct_ = Act::count;
    int hoverStation_ = -1;
    bool hoverDrone_ = false;
    bool hoverPlay_ = false;
    bool draggingPad_ = false;
    bool touchingPad_ = false;
    bool fineDrag_ = false;
    bool scrubbingStrata_ = false;
    bool draggingGenMix_ = false;
    bool dragWavArmed_ = false;
    visage::MouseButton pressButton_ = visage::kMouseButtonNone;
    float dragOriginX_ = 0.0f, dragOriginY_ = 0.0f;
    float dragStartX_ = 0.5f, dragStartY_ = 0.5f;
    float dragWavStartX_ = 0.0f, dragWavStartY_ = 0.0f;
    bool wasSounding_ = false;
    bool peaksPrimed_ = false;
    std::uint64_t hash_ = 0;
    std::uint64_t printRev_ = 0;
    hba::kit::Hotspot* droneSpot_ = nullptr;
    hba::kit::Hotspot* playSpot_ = nullptr;
    PrintRow* prints_ = nullptr;
    std::array<hba::kit::Hotspot*, kActs> actSpots_{};
    bool wasOpen_ = false;
    hba::kit::TouchAudition touch_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace ln::ui
