// SPDX-License-Identifier: GPL-3.0-or-later
// The stage (411 px): one-click mode strip and performance pills across the top, the live phrase and input lanes
// beneath them, the Rolling Bar Capture strip (hover-frozen tiles, click-to-audition, pin, multi-bar WAV drag-out),
// and the six deck stations along the foot with per-station quick-bypass dots.
#include "cut_colours.h"
#include "deck.h"
#include "panels.h"
#include "phrase.h"
#include "performance.h"

#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/learn.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>
#include <hba/ui/controls.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace lc::ui {

using hba::kit::Hotspot;

namespace {

constexpr float kMarginX = 60.0f, kLaneW = 1160.0f;
constexpr float kModeY = 8.0f, kModeH = 26.0f;
constexpr float kPillY = 39.0f, kPillH = 24.0f;
constexpr float kLaneY = 82.0f, kLaneH = 104.0f;
constexpr float kInY = 194.0f, kInH = 32.0f;
constexpr float kBarHeaderY = 236.0f;
constexpr float kBarY = 252.0f, kBarH = 68.0f;
constexpr float kBarTrackW = 1012.0f;
constexpr float kExportX = 1084.0f, kExportW = 136.0f;
constexpr float kStationLine = 338.0f;

constexpr int kVisibleBarTiles = 8;
constexpr float kTileGap = 6.0f;

struct Station {
    const char* name;
    Focus focus;
    bool hasPower;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Cut", Focus::cut, false},
    {"Slice", Focus::slice, false},
    {"Impact", Focus::impact, true},
    {"Glitch", Focus::glitch, true},
    {"Resonance", Focus::resonance, true},
    {"Output", Focus::output, false},
}};

enum class Pill { seedBack, seed, seedFwd, grid, bars, declick, hold, mix, play, count };
constexpr int kPillCount = static_cast<int>(Pill::count);

struct RectD {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    bool contains(float px_, float py_) const { return px_ >= x && px_ <= x + w && py_ >= y && py_ <= y + h; }
};

constexpr std::array<RectD, kPillCount> kPillRects{{
    {60.0f, kPillY, 22.0f, kPillH},   // seedBack
    {84.0f, kPillY, 104.0f, kPillH},  // seed
    {190.0f, kPillY, 22.0f, kPillH},  // seedFwd
    {220.0f, kPillY, 86.0f, kPillH},  // grid
    {314.0f, kPillY, 86.0f, kPillH},  // bars
    {408.0f, kPillY, 124.0f, kPillH}, // declick
    {540.0f, kPillY, 58.0f, kPillH},  // hold
    {606.0f, kPillY, 84.0f, kPillH},  // mix
    {698.0f, kPillY, 74.0f, kPillH},  // play
}};

std::string joinOn(std::initializer_list<std::pair<bool, const char*>> parts) {
    std::string s;
    for (const auto& [on, name] : parts)
        if (on)
            s += (s.empty() ? "" : " + ") + std::string(name);
    return s.empty() ? std::string("Off") : s;
}

bool mixOpen(const Context& ctx, ParamId id) {
    return ctx.model.get(id) > 0 || ctx.model.played(static_cast<int>(id)) > 0;
}

bool stationPowerState(const Context& ctx, Focus f) {
    switch (f) {
    case Focus::impact:
        return flagOf(ctx, ParamId::filterOn) || flagOf(ctx, ParamId::driveOn) || flagOf(ctx, ParamId::transientOn);
    case Focus::glitch:
        return !flagOf(ctx, ParamId::glitchBypass) &&
               (flagOf(ctx, ParamId::crusher) || flagOf(ctx, ParamId::comb) || flagOf(ctx, ParamId::shiftOn) ||
                mixOpen(ctx, ParamId::grainMix) || mixOpen(ctx, ParamId::samplerMix));
    case Focus::resonance:
        return flagOf(ctx, ParamId::resonatorOn) || flagOf(ctx, ParamId::spectral);
    default:
        return false;
    }
}

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::cut: {
        if (flagOf(ctx, ParamId::padMode))
            return "Pads · " + name(ctx, ParamId::padClock);
        if (performanceOn(ctx))
            return name(ctx, ParamId::gesture) + " · 4 bars";
        if (fourBarGrid(ctx))
            return name(ctx, ParamId::procedure) + " · 4 bars";
        const int lo = static_cast<int>(std::lround(m.get(ParamId::phraseMin)));
        const int hi = static_cast<int>(std::lround(m.get(ParamId::phraseMax)));
        const std::string bars =
            lo == hi ? std::to_string(lo)
                     : std::to_string(std::min(lo, hi)) + "\xe2\x80\x93" + std::to_string(std::max(lo, hi));
        return hba::kit::choiceName(ctx, static_cast<int>(ParamId::procedure)) + " \xc2\xb7 " + bars +
               (std::max(lo, hi) == 1 ? " bar" : " bars");
    }
    case Focus::slice: {
        const float atk = m.get(ParamId::sliceAttack);
        const float rel = m.get(ParamId::sliceRelease);
        if (atk > 0.5f || rel > 0.5f)
            return "A " + m.format(ParamId::sliceAttack, atk) + " \xc2\xb7 R " + m.format(ParamId::sliceRelease, rel);
        return "De-click " + m.format(ParamId::declick, m.get(ParamId::declick)) + " \xc2\xb7 Gate " +
               m.format(ParamId::gate, m.get(ParamId::gate));
    }
    case Focus::impact:
        return joinOn({{flagOf(ctx, ParamId::filterOn), "Filter"},
                       {flagOf(ctx, ParamId::driveOn), "Drive"},
                       {flagOf(ctx, ParamId::transientOn), "Transient"}});
    case Focus::glitch:
        if (flagOf(ctx, ParamId::glitchBypass))
            return "Bypassed";
        return joinOn({{flagOf(ctx, ParamId::crusher), "Crusher"},
                       {flagOf(ctx, ParamId::comb), "Comb"},
                       {flagOf(ctx, ParamId::shiftOn), "Shift"},
                       {mixOpen(ctx, ParamId::samplerMix), "Sampler"},
                       {mixOpen(ctx, ParamId::grainMix), "Grain"}});
    case Focus::resonance:
        return joinOn({{flagOf(ctx, ParamId::resonatorOn), "Resonator"}, {flagOf(ctx, ParamId::spectral), "Spectral"}});
    case Focus::output: {
        const auto& v = m.visuals();
        char ms[32];
        std::snprintf(ms, sizeof ms, "%.0f ms", 1000.0 * v.latency / std::max(8000.0, v.sampleRate));
        return hba::kit::choiceName(ctx, static_cast<int>(ParamId::mode)) + ", " + ms;
    }
    default:
        return {};
    }
}

std::optional<ParamId> pillParam(Pill p) {
    switch (p) {
    case Pill::seed:
        return ParamId::seed;
    case Pill::grid:
        return ParamId::grid;
    case Pill::bars:
        return ParamId::phraseMax;
    case Pill::declick:
        return ParamId::declick;
    case Pill::hold:
        return ParamId::hold;
    case Pill::mix:
        return ParamId::mix;
    case Pill::play:
        return ParamId::play;
    default:
        return std::nullopt;
    }
}

float toNorm(const hba::kit::ParamInfo& p, float real) {
    const float span = std::max(1.0e-6f, p.max - p.min);
    const float linear = std::clamp((real - p.min) / span, 0.0f, 1.0f);
    return p.skew > 0.0f && p.skew != 1.0f ? std::pow(linear, 1.0f / p.skew) : linear;
}

float fromNorm(const hba::kit::ParamInfo& p, float norm) {
    const float n = std::clamp(norm, 0.0f, 1.0f);
    const float curved = p.skew > 0.0f && p.skew != 1.0f ? std::pow(n, p.skew) : n;
    return p.min + curved * (p.max - p.min);
}

struct DisplayTile {
    bool isPin = false;
    std::uint64_t id = 0; // pinId when isPin, else bar.serial
    BarSummary bar{};
    RectD rect{};
    RectD pinRect{};
};

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx) : Panel(ctx) {
        setName("Stage");
        std::vector<int> list;
        for (int s = 1; s < ctx.model.sourceCount(); ++s)
            if (!ctx.model.isMacro(s))
                list.push_back(s);
        list.push_back(hba::kit::kNoSource);
        sources_ = &add<hba::kit::SourceStrip>(ctx, std::move(list));

        for (int i = 0; i < kGestures; ++i) {
            auto* spot = &add<Hotspot>(
                ctx, [this, i] { return modeLabel(i) + " mode" + (activeMode() == i ? ", active" : ""); },
                [this, i] { chooseMode(i); });
            allModes_.push_back(spot);
            spot->setRow(&modeSpots_);
        }
        for (int i = 1; i < 16; ++i) {
            if (i % 4 == 0)
                continue;
            auto* spot = &add<Hotspot>(ctx, [&ctx, i] { return beatName(ctx, i); }, [&ctx, i] { cycleBeat(ctx, i); });
            beats_.push_back(spot);
            spot->setRow(&beats_);
        }
        classic_ = &add<hba::kit::TextButton>(ctx, "Classic", [this] { chooseSurface(false); });
        player_ = &add<hba::kit::TextButton>(ctx, "Phrase Player", [this] { chooseSurface(true); });

        pads_ = &add<hba::kit::TextButton>(ctx, "Pads", [&ctx] {
            ctx.writing = ctx.recording = false;
            if (!flagOf(ctx, ParamId::padMode))
                setOnce(ctx, ParamId::padMode, 1.f);
            ctx.setFocus(Focus::cut);
        });
        clock_ = &add<hba::kit::TokenRow>(ctx, ParamId::padClock);
        trigger_ = &add<hba::kit::TokenRow>(ctx, ParamId::padTrigger);
        for (int i = 0; i < 8; ++i) {
            auto& pad = add<Hotspot>(
                ctx,
                [this, i] {
                    return "Pad " + std::to_string(i + 1) + ", MIDI " + std::to_string(36 + i) + ", " +
                           lc::ui::name(context_, padMove(i));
                },
                [this, i] {
                    press(i);
                    padTap_ = .22f;
                });
            padSpots_.push_back(&pad);
            pad.setRow(&padSpots_);
        }
        for (int i = 0; i < 16; ++i) {
            auto& step = add<Hotspot>(
                ctx,
                [this, i] {
                    return "Pad " + std::to_string(context_.selectedPad + 1) + ", step " + std::to_string(i + 1) +
                           ((mask(context_.selectedPad) & (1 << i)) ? ", cut" : ", dry");
                },
                [this, i] { flipStep(i); });
            steps_.push_back(&step);
            step.setRow(&steps_);
        }

        // Keyboard/screen-reader reach for Stage-only controls (Seed history, Reseed, Grid, Hold, Play).
        pillSpots_.push_back(&add<Hotspot>(
            ctx, [&ctx] { return std::string("Previous seed") + (ctx.model.canStepSeed(-1) ? "" : ", unavailable"); },
            [&ctx] {
                if (ctx.model.canStepSeed(-1))
                    ctx.model.stepSeed(-1);
            }));
        pillSpots_.push_back(&add<Hotspot>(
            ctx,
            [&ctx] {
                return "Reseed, seed " + std::to_string(static_cast<int>(std::lround(ctx.model.get(ParamId::seed))));
            },
            [&ctx] { ctx.model.reseed(); }));
        pillSpots_.push_back(&add<Hotspot>(
            ctx, [&ctx] { return std::string("Next seed") + (ctx.model.canStepSeed(1) ? "" : ", unavailable"); },
            [&ctx] {
                if (ctx.model.canStepSeed(1))
                    ctx.model.stepSeed(1);
            }));
        pillSpots_.push_back(&add<Hotspot>(
            ctx,
            [&ctx] {
                return "Grid step, 1/" +
                       std::to_string(kGridUnits[static_cast<std::size_t>(choiceOf(ctx, ParamId::grid))]);
            },
            [&ctx] {
                const int cur = choiceOf(ctx, ParamId::grid);
                setOnce(ctx, ParamId::grid, static_cast<float>((cur + 1) % static_cast<int>(choices::grid.size())));
            }));
        pillSpots_.push_back(&add<Hotspot>(
            ctx, [&ctx] { return std::string("Hold audio, ") + (flagOf(ctx, ParamId::hold) ? "on" : "off"); },
            [&ctx] { setOnce(ctx, ParamId::hold, flagOf(ctx, ParamId::hold) ? 0.0f : 1.0f); }));
        pillSpots_.push_back(&add<Hotspot>(
            ctx,
            [&ctx] {
                return std::string("Play mode, ") +
                       (choiceOf(ctx, ParamId::play) == static_cast<int>(Play::held) ? "Held" : "Always");
            },
            [&ctx] { setOnce(ctx, ParamId::play, choiceOf(ctx, ParamId::play) == 0 ? 1.0f : 0.0f); }));
        for (auto* spot : pillSpots_)
            spot->setRow(&pillSpots_);

        cut_ = &add<Hotspot>(
            ctx,
            [this] {
                return std::string(held_ ? "Cut, held" : "Cut") +
                       (choiceOf(context_, ParamId::play) == static_cast<int>(Play::held) ? "" : " (Play: Always)");
            },
            [this] {
                if (choiceOf(context_, ParamId::play) != static_cast<int>(Play::held))
                    return;
                tapLeft_ = 0.5f;
                updateHold();
            });

        barsSpot_ = &add<Hotspot>(
            ctx,
            [&ctx] {
                const auto view = ctx.model.barHistory();
                return view.rolling.empty() && view.pinned.empty()
                           ? std::string("Rolling bar capture, empty")
                           : std::string("Rolling bar capture, ") + std::to_string(view.rolling.size()) +
                                 " recent bars, " + std::to_string(view.pinned.size()) +
                                 " pinned. Click a bar to audition or drag out as WAV";
            },
            [&ctx] {
                const auto view = ctx.model.barHistory();
                if (view.auditionId != 0) {
                    ctx.model.stopAudition();
                    return;
                }
                for (auto it = view.rolling.rbegin(); it != view.rolling.rend(); ++it) {
                    if (!it->recording && it->serial != 0) {
                        ctx.model.auditionBar(it->serial, false);
                        return;
                    }
                }
                if (!view.pinned.empty() && view.pinned.back().pinId != 0)
                    ctx.model.auditionBar(view.pinned.back().pinId, true);
            });

        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            if (st.hasPower) {
                powerSpots_.push_back(&add<Hotspot>(
                    ctx,
                    [&ctx, st] {
                        return std::string(st.name) + " power, " +
                               (stationPowerState(ctx, st.focus) ? "on" : "bypassed");
                    },
                    [this, st] { toggleStationPower(st.focus); }));
                powerSpotStations_.push_back(i);
            }
            stations_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, st] {
                    return std::string(st.name) + " page" + (ctx.focus == st.focus ? ", open" : "") + ", " +
                           stationValue(ctx, st.focus);
                },
                [&ctx, st] { ctx.openStation(st.focus); }));
            stations_.back()->setRow(&stations_);
        }
        for (auto* spot : powerSpots_)
            spot->setRow(&powerSpots_);

        // Register modulatable stage pills so sources from the strip can drop straight onto them.
        for (const Pill p : {Pill::declick, Pill::mix}) {
            const auto param = *pillParam(p);
            const auto r = kPillRects[static_cast<std::size_t>(p)];
            context_.modTargets.push_back({this, static_cast<int>(param), [this, r](float lx, float ly) {
                                               return lx >= px(r.x) && lx <= px(r.x + r.w) && ly >= px(r.y) &&
                                                      ly <= px(r.y + r.h);
                                           }});
        }
    }

    ~Stage() override {
        releasePad();
        endPillDrag();
        endHoldGesture(true);
        if (held_)
            context_.model.setCutHeld(false);
        context_.eraseModTargets(this);
        context_.leaveTip(*this);
    }

    void resized() override {
        sources_->setBounds(px(868.0f), px(kModeY), px(352.0f), px(kModeH));
        layoutModes();
        constexpr std::array<Pill, 6> kPillSpotIds{Pill::seedBack, Pill::seed, Pill::seedFwd,
                                                   Pill::grid,     Pill::hold, Pill::play};
        for (std::size_t i = 0; i < pillSpots_.size() && i < kPillSpotIds.size(); ++i) {
            const auto& r = kPillRects[static_cast<std::size_t>(kPillSpotIds[i])];
            pillSpots_[i]->setBounds(px(r.x), px(r.y), px(r.w), px(r.h));
        }
        cut_->setBounds(px(kMarginX), px(kLaneY), px(kLaneW), px(kInY + kInH - kLaneY));
        barsSpot_->setBounds(px(kMarginX), px(kBarY), px(kBarTrackW), px(kBarH));
        const float colW = px(kLaneW / static_cast<float>(kStationCount));
        for (std::size_t p = 0; p < powerSpots_.size(); ++p) {
            const float colX = px(kMarginX) + colW * static_cast<float>(powerSpotStations_[p]);
            powerSpots_[p]->setBounds(colX + px(2.0f), px(kStationLine + 2.0f), px(24.0f), px(28.0f));
        }
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(px(kMarginX) + colW * static_cast<float>(i),
                                                              px(kStationLine - 4.0f), colW, px(64.0f));
    }

    void tick() override {
        if (padTap_ > 0 && (padTap_ -= context_.dt) <= 0)
            releasePad();
        if (showingPlayer_ != performanceOn(context_) || showingGrid_ != fourBarGrid(context_) ||
            showingPads_ != flagOf(context_, ParamId::padMode) ||
            stepCount_ != (4 << choiceOf(context_, ParamId::padLength)))
            layoutModes();
        if (showingPads_) {
            for (auto* p : padSpots_)
                p->sync();
            for (auto* p : steps_)
                p->sync();
        } else
            tickWrite(context_);
        if (showingPlayer_) {
            for (auto* b : beats_)
                b->sync();
        }
        if (tapLeft_ > 0.0f) {
            tapLeft_ -= context_.dt;
            if (tapLeft_ <= 0.0f) {
                tapLeft_ = 0.0f;
                updateHold();
            }
        }
        for (auto* s : modeSpots_)
            s->sync();
        for (auto* s : pillSpots_)
            s->sync();
        cut_->sync();
        const auto barRev = context_.model.barHistoryRevision();
        if (barRev != lastBarRev_) {
            lastBarRev_ = barRev;
            barsSpot_->sync();
            pruneSelection();
        }
        for (auto* s : powerSpots_)
            s->sync();
        for (auto* s : stations_)
            s->sync();
        bool moving = false;
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == hoverStation_ ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.08f) || moving;
        }
        const auto k = drawKey();
        if (k != key_ || moving) {
            key_ = k;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        if (modeRects_[0].w <= 0.0f)
            layoutModes();
        auto& f = forecaster(context_);
        const auto& picture = f.now(context_);
        const auto& v = context_.model.visuals();

        const auto barView = activeBarView();
        drawModeStrip(canvas);
        drawPillStrip(canvas, picture, barView);
        if (showingPads_) {
            drawPads(canvas);
            drawBarStrip(canvas, barView);
            drawQuickExport(canvas);
            drawStations(canvas);
            return;
        }

        PhraseLayout L;
        L.x = px(kMarginX);
        L.w = px(kLaneW);
        L.y = px(kLaneY);
        L.h = px(kLaneH);
        L.inY = px(kInY);
        L.inH = px(kInH);
        L.units = std::max(1.0f, picture.phrase.units());
        PhraseStyle style;
        style.playhead = picture.live ? v.position : -1.0;
        style.presence = picture.live ? 1.0f : 0.8f;
        drawPhrase(canvas, context_, L, picture, style);
        if (!fourBarGrid(context_) && picture.live && !picture.exact)
            caps(canvas, context_, "THE REST, AS IT PLAYS", L.x + L.w - px(220.0f), L.y - px(15.0f), px(12.0f), 0.38f,
                 8.0f, visage::Font::kRight, px(220.0f));
        caps(canvas, context_, "CUTS", px(14.0f), L.y + L.h * 0.5f - px(6.0f), px(12.0f), 0.38f, 8.0f);
        caps(canvas, context_, "INPUT", px(14.0f), L.inY + L.inH * 0.5f - px(6.0f), px(12.0f), 0.38f, 8.0f);
        if (heldMode())
            drawHold(canvas, L);

        drawBarStrip(canvas, barView);
        drawQuickExport(canvas);
        drawStations(canvas);

        if (hoveringPhrase_ && fourBarGrid(context_)) {
            const auto beat = beatAt(pointerX_, pointerY_);
            if (beat >= 0 && beat % 4)
                hba::kit::drawDescription(canvas, context_, beatName(context_, beat), pointerX_, pointerY_, width());
        } else if (hoveringPhrase_) {
            const double units = (pointerX_ - L.x) / L.w * L.units;
            if (const auto cut = cutAt(picture.phrase, units))
                hba::kit::drawDescription(canvas, context_, describeCut(picture.phrase, *cut), pointerX_, pointerY_,
                                          width());
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const float x = e.position.x, y = e.position.y;
        const int mode = modeAt(x, y);
        const int pill = pillAt(x, y);
        const int st = stationAt(x, y);
        const int power = stationPowerAt(x, y);
        const bool overPhrase = onPhrase(x, y);
        const bool overBarTrack = onBarTrack(x, y);
        const int exportSpan = exportSpanAt(x, y);
        const bool overExportPad = onExportPad(x, y);

        if (overBarTrack && !barStripFrozen_) {
            frozenBars_ = context_.model.barHistory();
            barStripFrozen_ = true;
        } else if (!overBarTrack && barStripFrozen_) {
            barStripFrozen_ = false;
        }

        int tileHit = -1;
        bool pinHit = false;
        if (overBarTrack) {
            const auto tiles = computeTiles();
            for (int i = 0; i < static_cast<int>(tiles.size()); ++i) {
                if (tiles[static_cast<std::size_t>(i)].rect.contains(x, y)) {
                    tileHit = i;
                    pinHit = tiles[static_cast<std::size_t>(i)].pinRect.contains(x, y);
                    break;
                }
            }
        }

        // Hover tip & modulation highlighting across Stage sub-controls.
        const int tipKey = pill >= 0         ? (100 + pill)
                           : mode >= 0       ? (200 + mode)
                           : power >= 0      ? (300 + power)
                           : tileHit >= 0    ? (400 + tileHit * 2 + (pinHit ? 1 : 0))
                           : overExportPad   ? 500
                           : exportSpan >= 0 ? (510 + exportSpan)
                                             : -1;
        if (tipKey != hoverTipKey_) {
            context_.leaveTip(*this);
            hoverTipKey_ = tipKey;
        }
        if (pill >= 0) {
            if (const auto p = pillParam(static_cast<Pill>(pill))) {
                context_.hoverParam = static_cast<int>(*p);
                context_.hoverTip(*this, static_cast<int>(*p), context_.model.param(*p).description);
            } else {
                context_.hoverParam = -1;
                context_.hoverTip(*this, -1,
                                  static_cast<Pill>(pill) == Pill::seedBack ? "Step back to the previous cut seed."
                                                                            : "Step forward to the next cut seed.");
            }
        } else {
            if (context_.hoverParam >= 0 && hoverPill_ >= 0)
                context_.hoverParam = -1;
            if (showingPads_ && overPhrase)
                context_.hoverTip(*this, -1,
                                  y < px(kInY)
                                      ? "Play or slide across pads. Right-click to select without playing."
                                      : "Toggle cuts for the selected pad. Dark steps pass the input through.");
            else if (mode >= 0 && performanceOn(context_))
                context_.hoverTip(*this, static_cast<int>(ParamId::gesture),
                                  "Choose the move for unpinned beats. Chance and End bias keep their positions.");
            else if (mode >= 0)
                context_.hoverTip(*this, static_cast<int>(ParamId::procedure),
                                  context_.model.param(ParamId::procedure).description);
            else if (power >= 0)
                context_.hoverTip(*this, -1, "Click to bypass or restore this station's active effects.");
            else if (tileHit >= 0)
                context_.hoverTip(
                    *this, -1,
                    pinHit ? "Pin or unpin this bar so rolling playback cannot overwrite it."
                           : "Click when stopped to audition. Shift-drag a hit, drag across for a range, drag up "
                             "or out to export WAV.");
            else if (overExportPad)
                context_.hoverTip(*this, -1,
                                  showingPads_ && quickSpan_ == 4 && !selFrom_
                                      ? "Drag the last played pad bar to a MIDI track. Replay with Hold."
                                      : "Drag the captured 32-bit float WAV to a track.");
            else if (exportSpan >= 0)
                context_.hoverTip(
                    *this, -1,
                    showingPads_ ? "Choose complete bars of audio, or MID for the pad notes of the last played 4/4 bar."
                                 : "Choose complete bars or the kept phrase.");
            else
                context_.leaveTip(*this);
        }

        const bool changed = mode != hoverMode_ || pill != hoverPill_ || st != hoverStation_ || power != hoverPower_ ||
                             overPhrase != hoveringPhrase_ || tileHit != hoverTile_ || pinHit != hoverPin_ ||
                             exportSpan != hoverExportSpan_ || overExportPad != hoverExportPad_ ||
                             (overPhrase && (x != pointerX_ || y != pointerY_));
        hoverMode_ = mode;
        hoverPill_ = pill;
        hoverStation_ = st;
        hoverPower_ = power;
        hoveringPhrase_ = overPhrase;
        hoverTile_ = tileHit;
        hoverPin_ = pinHit;
        hoverExportSpan_ = exportSpan;
        hoverExportPad_ = overExportPad;
        pointerX_ = x;
        pointerY_ = y;
        if (changed)
            redraw();
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hoverPill_ >= 0)
            context_.hoverParam = -1;
        context_.leaveTip(*this);
        hoverMode_ = -1;
        hoverPill_ = -1;
        hoverStation_ = -1;
        hoverPower_ = -1;
        hoveringPhrase_ = false;
        hoverTile_ = -1;
        hoverPin_ = false;
        hoverExportSpan_ = -1;
        hoverExportPad_ = false;
        hoverTipKey_ = -1;
        barStripFrozen_ = false;
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        context_.hideTip();
        if (button_ != visage::kMouseButtonNone)
            return;
        const float x = e.position.x, y = e.position.y;

        if (showingPads_ && onPhrase(x, y)) {
            const auto frac = (x - px(kMarginX)) / px(kLaneW);
            if (y >= px(kInY))
                flipStep(std::clamp(static_cast<int>(frac * static_cast<float>(stepCount_)), 0, stepCount_ - 1));
            else {
                const int i = std::clamp(static_cast<int>(frac * 8), 0, 7);
                if (e.shouldTriggerPopup()) {
                    context_.selectedPad = i;
                    context_.setFocus(Focus::cut);
                } else {
                    button_ = e.button_id;
                    padTap_ = 0;
                    press(i);
                }
            }
            return;
        }
        if (e.shouldTriggerPopup()) {
            if (const int pill = pillAt(x, y); pill >= 0) {
                if (const auto p = pillParam(static_cast<Pill>(pill)))
                    hba::kit::showControlMenu(context_, *this, static_cast<int>(*p), e.position);
            }
            return;
        }

        // 1. Mode Strip.
        if (const int mode = modeAt(x, y); mode >= 0) {
            chooseMode(mode);
            return;
        }

        if (const int beat = beatAt(x, y); performanceOn(context_) && beat >= 0 && beat % 4) {
            cycleBeat(context_, beat);
            return;
        }

        // 2. Live Idea & Performance Pills.
        if (const int pillIdx = pillAt(x, y); pillIdx >= 0) {
            const auto pill = static_cast<Pill>(pillIdx);
            const bool resettable = pill == Pill::declick || pill == Pill::mix || pill == Pill::bars;
            if (e.repeat_click_count >= 2 && resettable) {
                handlePillDoubleClick(pill);
                return;
            }
            handlePillDown(pill, e);
            return;
        }

        // 3. Phrase lane (Play: Held pad).
        if (heldMode() && onPhrase(x, y)) {
            button_ = e.button_id;
            mouseHeld_ = true;
            updateHold();
            return;
        }

        // 4. Rolling Bar Capture tiles.
        if (onBarTrack(x, y)) {
            if (!barStripFrozen_) {
                frozenBars_ = context_.model.barHistory();
                barStripFrozen_ = true;
            }
            const auto tiles = computeTiles();
            for (int i = 0; i < static_cast<int>(tiles.size()); ++i) {
                const auto& tile = tiles[static_cast<std::size_t>(i)];
                if (!tile.rect.contains(x, y))
                    continue;
                if (tile.bar.recording && !tile.isPin)
                    return; // cannot pin/audition/drag an incomplete live recording tile
                if (tile.pinRect.contains(x, y)) {
                    if (tile.isPin)
                        context_.model.unpinBar(tile.id);
                    else
                        context_.model.togglePinBar(tile.id);
                    frozenBars_ = context_.model.barHistory();
                    selFrom_ = selTo_ = 0;
                    redraw();
                    return;
                }
                button_ = e.button_id;
                downX_ = x;
                downY_ = y;
                barPressed_ = true;
                barPressedTile_ = tile;
                barDragSelecting_ = false;
                return;
            }
            // Clicked empty area in bar track: clear selection.
            if (selFrom_ != 0 || selTo_ != 0) {
                selFrom_ = selTo_ = 0;
                redraw();
            }
            return;
        }

        // 5. Quick Export corner (span selector + WAV drag pad).
        if (const int span = exportSpanAt(x, y); span >= 0) {
            quickSpan_ = span;
            selFrom_ = selTo_ = 0;
            redraw();
            return;
        }
        if (onExportPad(x, y)) {
            if (canQuickExport()) {
                button_ = e.button_id;
                downX_ = x;
                downY_ = y;
                exportDragArmed_ = true;
            }
            return;
        }

        // 6. Stations + power-dot quick bypass.
        if (const int pwr = stationPowerAt(x, y); pwr >= 0) {
            toggleStationPower(kStations[static_cast<std::size_t>(pwr)].focus);
            return;
        }
        if (const int st = stationAt(x, y); st >= 0)
            context_.openStation(kStations[static_cast<std::size_t>(st)].focus);
    }

    void handlePillDoubleClick(Pill pill) {
        endPillDrag();
        if (pill == Pill::declick || pill == Pill::mix) {
            const auto id = *pillParam(pill);
            setOnce(context_, id, spec(id).def);
        } else if (pill == Pill::bars) {
            context_.settle(ParamId::phraseMin);
            context_.settle(ParamId::phraseMax);
            context_.model.beginPair(ParamId::phraseMin, ParamId::phraseMax);
            context_.model.set(ParamId::phraseMin, spec(ParamId::phraseMin).def);
            context_.model.set(ParamId::phraseMax, spec(ParamId::phraseMax).def);
            context_.model.endPair(ParamId::phraseMin, ParamId::phraseMax);
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        const float x = e.position.x, y = e.position.y;

        if (pressedPad_ >= 0) {
            const int i = std::clamp(static_cast<int>((x - px(kMarginX)) / px(kLaneW) * 8), 0, 7);
            if (i != pressedPad_)
                press(i);
            return;
        }
        // Pill drag (Seed, Bars, De-click, Mix).
        if (pillDragActive_) {
            const float dy = downY_ - y;
            if (!pillDragMoved_ && std::abs(dy) >= px(4.0f)) {
                pillDragMoved_ = true;
                if (!pillGestureOpen_ && pillDragParam_) {
                    context_.settle(*pillDragParam_);
                    context_.model.begin(*pillDragParam_);
                    pillGestureOpen_ = true;
                }
            }
            if (pillDragMoved_ && pillDragParam_) {
                const auto id = *pillDragParam_;
                const auto& info = context_.model.param(id);
                const float fine = e.isShiftDown() ? 0.25f : 1.0f;
                if (id == ParamId::seed) {
                    const float delta = std::round(dy / px(2.5f) * fine);
                    context_.model.set(id, std::clamp(pillDragStartVal_ + delta, info.min, info.max));
                } else if (id == ParamId::phraseMin || id == ParamId::phraseMax) {
                    const float delta = std::round(dy / px(18.0f) * fine);
                    context_.model.set(id, std::clamp(pillDragStartVal_ + delta, info.min, info.max));
                } else {
                    const float startNorm = toNorm(info, pillDragStartVal_);
                    const float nextNorm = std::clamp(startNorm + (dy / px(160.0f)) * fine, 0.0f, 1.0f);
                    context_.model.set(id, fromNorm(info, nextNorm));
                }
                redraw();
            }
            return;
        }

        // Bar tile drag: horizontal = select contiguous range; vertical/out = OS WAV file drag-out!
        if (barPressed_) {
            const float dx = x - downX_;
            const float dy = y - downY_;
            const bool inMultiRange = !barPressedTile_.isPin && selFrom_ != 0 && selTo_ > selFrom_ &&
                                      barPressedTile_.id >= selFrom_ && barPressedTile_.id <= selTo_;
            const float vertThresh = inMultiRange ? px(10.0f) : px(14.0f);
            const bool draggedOut = std::abs(dy) >= vertThresh || y < px(kBarY - 10.0f) ||
                                    y > px(kBarY + kBarH + 10.0f) ||
                                    (barPressedTile_.isPin && std::hypot(dx, dy) >= px(6.0f));
            if (draggedOut) {
                const auto tile = barPressedTile_;
                const auto rangeFrom = selFrom_;
                const auto rangeTo = selTo_;
                barPressed_ = false;
                barDragSelecting_ = false;
                barStripFrozen_ = false;
                hoverTile_ = -1;
                hoverPin_ = false;
                button_ = visage::kMouseButtonNone;
                redraw();
#if defined(__linux__)
                hba::ui::releasePointerForFileDrag(*this, e);
#endif
                if (e.isShiftDown()) {
                    context_.model.dragHit(tile.id, tile.isPin,
                                           static_cast<double>((downX_ - tile.rect.x) / tile.rect.w));
                } else if (tile.isPin) {
                    context_.model.dragPinnedBar(tile.id);
                } else if (rangeFrom != 0 && rangeTo != 0 && tile.id >= rangeFrom && tile.id <= rangeTo) {
                    context_.model.dragBarRange(rangeFrom, rangeTo);
                } else {
                    context_.model.dragBarRange(tile.id, tile.id);
                }
                return;
            }
            const bool horizIntent = inMultiRange ? (std::abs(dx) >= px(14.0f) && std::abs(dx) > std::abs(dy) * 1.6f)
                                                  : (std::abs(dx) >= px(8.0f));
            if (!barPressedTile_.isPin && horizIntent) {
                const auto tiles = computeTiles();
                for (const auto& t : tiles) {
                    if (t.isPin || t.bar.recording || t.id == 0)
                        continue;
                    if (x >= t.rect.x - px(kTileGap) && x <= t.rect.x + t.rect.w + px(kTileGap)) {
                        barDragSelecting_ = true;
                        selFrom_ = std::min(barPressedTile_.id, t.id);
                        selTo_ = std::max(barPressedTile_.id, t.id);
                        redraw();
                        break;
                    }
                }
            }
            return;
        }

        // Quick export pad drag-out.
        if (exportDragArmed_ && std::hypot(x - downX_, y - downY_) > px(5.0f)) {
            exportDragArmed_ = false;
            barStripFrozen_ = false;
            hoverExportPad_ = false;
            button_ = visage::kMouseButtonNone;
            redraw();
#if defined(__linux__)
            hba::ui::releasePointerForFileDrag(*this, e);
#endif
            launchQuickExportDrag();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (button_ != visage::kMouseButtonNone && e.button_id != button_ && !e.isCancelled())
            return;
        button_ = visage::kMouseButtonNone;

        releasePad();
        if (holdTracking_) {
            const bool momentary = !e.isCancelled() && (holdWasOn_ || (context_.now - holdPressedAt_) >= 0.22);
            if (holdWasOn_) {
                holdTracking_ = false;
                if (!e.isCancelled())
                    setOnce(context_, ParamId::hold, 0.0f);
            } else {
                endHoldGesture(e.isCancelled() || momentary);
            }
        }

        if (pillDragActive_) {
            const auto pill = pillDrag_;
            const bool moved = pillDragMoved_;
            endPillDrag();
            if (!moved && !e.isCancelled()) {
                if (pill == Pill::seed) {
                    context_.model.reseed();
                } else if (pill == Pill::bars) {
                    const ParamId id = e.isShiftDown() ? ParamId::phraseMin : ParamId::phraseMax;
                    const int cur = static_cast<int>(std::lround(context_.model.get(id)));
                    const int next = cur < 2 ? 2 : cur < 4 ? 4 : cur < 8 ? 8 : 1;
                    setOnce(context_, id, static_cast<float>(next));
                }
            }
            redraw();
        }

        if (barPressed_) {
            const auto tile = barPressedTile_;
            const bool wasSelecting = barDragSelecting_;
            barPressed_ = false;
            barDragSelecting_ = false;
            if (!wasSelecting && !e.isCancelled()) {
                selFrom_ = selTo_ = 0;
                const auto liveView = context_.model.barHistory();
                if (liveView.auditionId != 0 && liveView.auditionIsPin == tile.isPin && liveView.auditionId == tile.id)
                    context_.model.stopAudition();
                else
                    context_.model.auditionBar(tile.id, tile.isPin);
                redraw();
            }
        }

        exportDragArmed_ = false;

        if (mouseHeld_) {
            mouseHeld_ = false;
            updateHold();
        }
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const bool sideways = e.wheel_delta_y == 0.0f;
        const float wheel = sideways ? e.wheel_delta_x : e.wheel_delta_y;
        const float precise = sideways ? e.precise_wheel_delta_x : e.precise_wheel_delta_y;
        const float turn = hba::kit::WheelSteps::notches(wheel, precise);
        if (turn == 0.0f)
            return false;
        const float x = e.position.x, y = e.position.y;

        if (modeAt(x, y) >= 0) {
            const int dir = wheelSteps_.step(wheel, precise);
            if (dir == 0)
                return true;
            if (performanceOn(context_)) {
                chooseMode(std::clamp(activeMode() - dir, 0, kGestures - 1));
                return true;
            }
            const int cur = choiceOf(context_, ParamId::procedure);
            const int next = std::clamp(cur - dir, 0, kProcedureCount - 1);
            if (next != cur) {
                context_.settle(ParamId::procedure);
                context_.model.beginNudge(ParamId::procedure);
                context_.model.set(ParamId::procedure, static_cast<float>(next));
                context_.model.end(ParamId::procedure);
            }
            return true;
        }

        const int pillIdx = pillAt(x, y);
        if (pillIdx < 0)
            return false;
        const auto pill = static_cast<Pill>(pillIdx);
        const auto step = [&] { return static_cast<float>(wheelSteps_.step(wheel, precise)); };
        switch (pill) {
        case Pill::seed:
            nudgeParam(ParamId::seed, step());
            return true;
        case Pill::grid:
            nudgeParam(ParamId::grid, step());
            return true;
        case Pill::bars:
            nudgeParam(e.isShiftDown() ? ParamId::phraseMin : ParamId::phraseMax, step());
            return true;
        case Pill::declick:
            nudgeParam(ParamId::declick, (e.isShiftDown() ? 0.2f : 0.5f) * turn);
            return true;
        case Pill::mix:
            nudgeParam(ParamId::mix, (e.isShiftDown() ? 0.01f : 0.05f) * turn);
            return true;
        default:
            return false;
        }
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
    void nudgeParam(ParamId id, float step) {
        const auto& info = context_.model.param(id);
        const float cur = context_.model.get(id);
        const float next = std::clamp(cur + step, info.min, info.max);
        if (next == cur)
            return;
        context_.settle(id);
        context_.model.beginNudge(id);
        context_.model.set(id, next);
        context_.model.end(id);
        redraw();
    }

    void endPillDrag() {
        if (pillGestureOpen_ && pillDragParam_)
            context_.model.end(*pillDragParam_);
        pillGestureOpen_ = false;
        pillDragActive_ = false;
        pillDragMoved_ = false;
        pillDragParam_.reset();
    }

    void endHoldGesture(bool releaseToOff) {
        if (holdGestureOpen_) {
            if (releaseToOff)
                context_.model.set(ParamId::hold, 0.0f);
            context_.model.end(ParamId::hold);
            holdGestureOpen_ = false;
        }
        holdTracking_ = false;
    }

    void pruneSelection() {
        if (selFrom_ == 0 && selTo_ == 0)
            return;
        const auto view = context_.model.barHistory();
        bool hasFrom = false, hasTo = false;
        for (const auto& b : view.rolling) {
            if (b.recording)
                continue;
            if (b.serial == selFrom_)
                hasFrom = true;
            if (b.serial == selTo_)
                hasTo = true;
        }
        if (!hasFrom || !hasTo) {
            selFrom_ = selTo_ = 0;
            redraw();
        }
    }

    void handlePillDown(Pill pill, const visage::MouseEvent& e) {
        switch (pill) {
        case Pill::seedBack:
            if (context_.model.canStepSeed(-1))
                context_.model.stepSeed(-1);
            return;
        case Pill::seedFwd:
            if (context_.model.canStepSeed(1))
                context_.model.stepSeed(1);
            return;
        case Pill::grid: {
            const int cur = choiceOf(context_, ParamId::grid);
            const int n = static_cast<int>(choices::grid.size());
            const int next = (cur + (e.isShiftDown() ? n - 1 : 1)) % n;
            setOnce(context_, ParamId::grid, static_cast<float>(next));
            return;
        }
        case Pill::play: {
            const int next = choiceOf(context_, ParamId::play) == 0 ? 1 : 0;
            setOnce(context_, ParamId::play, static_cast<float>(next));
            return;
        }
        case Pill::hold:
            button_ = e.button_id;
            holdTracking_ = true;
            holdPressedAt_ = context_.now;
            holdWasOn_ = flagOf(context_, ParamId::hold);
            if (!holdWasOn_) {
                context_.settle(ParamId::hold);
                context_.model.begin(ParamId::hold);
                context_.model.set(ParamId::hold, 1.0f);
                holdGestureOpen_ = true;
            }
            return;
        case Pill::seed:
        case Pill::bars:
        case Pill::declick:
        case Pill::mix: {
            const ParamId id =
                pill == Pill::bars ? (e.isShiftDown() ? ParamId::phraseMin : ParamId::phraseMax) : *pillParam(pill);
            button_ = e.button_id;
            downX_ = e.position.x;
            downY_ = e.position.y;
            pillDragActive_ = true;
            pillDragMoved_ = false;
            pillDrag_ = pill;
            pillDragParam_ = id;
            pillDragStartVal_ = context_.model.get(id);
            if (pill == Pill::declick || pill == Pill::mix) {
                context_.settle(id);
                context_.model.begin(id);
                pillGestureOpen_ = true;
            }
            return;
        }
        default:
            return;
        }
    }

    void toggleStationPower(Focus f) {
        auto applyMask = [this](const std::vector<ParamId>& ids, std::uint8_t& savedMask) {
            std::uint8_t cur = 0;
            for (std::size_t i = 0; i < ids.size(); ++i)
                if (flagOf(context_, ids[i]))
                    cur |= static_cast<std::uint8_t>(1u << i);
            const std::uint8_t target = cur != 0 ? 0u : (savedMask != 0 ? savedMask : 1u);
            if (cur != 0)
                savedMask = cur;
            bool opened = false;
            std::vector<ParamId> changed;
            for (std::size_t i = 0; i < ids.size(); ++i) {
                const float want = (target & (1u << i)) != 0 ? 1.0f : 0.0f;
                if (context_.model.get(ids[i]) == want)
                    continue;
                context_.settle(ids[i]);
                if (!opened) {
                    context_.model.begin(ids[i]);
                    opened = true;
                } else {
                    context_.model.beginJoined(ids[i]);
                }
                context_.model.set(ids[i], want);
                changed.push_back(ids[i]);
            }
            for (const auto id : changed)
                context_.model.end(id);
            redraw();
        };
        if (f == Focus::impact)
            applyMask({ParamId::filterOn, ParamId::driveOn, ParamId::transientOn}, impactMask_);
        else if (f == Focus::glitch) {
            const bool bypassed = flagOf(context_, ParamId::glitchBypass);
            if (bypassed || stationPowerState(context_, f))
                setOnce(context_, ParamId::glitchBypass, bypassed ? 0.f : 1.f);
            else
                setOnce(context_, ParamId::crusher, 1.f);
        } else if (f == Focus::resonance)
            applyMask({ParamId::resonatorOn, ParamId::spectral}, resonanceMask_);
    }

    bool heldMode() const { return choiceOf(context_, ParamId::play) == static_cast<int>(Play::held); }

    void updateHold() {
        const bool on = mouseHeld_ || tapLeft_ > 0.0f;
        if (on == held_)
            return;
        held_ = on;
        context_.model.setCutHeld(on);
        redraw();
    }

    std::string modeLabel(int i) const {
        if (performanceOn(context_))
            return std::string(choices::gestures[static_cast<std::size_t>(i + 1)]);
        return i < kProcedureCount ? std::string(choices::procedure[static_cast<std::size_t>(i)]) : std::string();
    }

    int activeMode() const {
        return performanceOn(context_) ? choiceOf(context_, ParamId::gesture) - 1
                                       : choiceOf(context_, ParamId::procedure);
    }

    void chooseMode(int i) {
        if (performanceOn(context_))
            selectGesture(context_, i);
        else if (i < kProcedureCount)
            setOnce(context_, ParamId::procedure, static_cast<float>(i));
    }

    int beatAt(float x, float y) const {
        if (!fourBarGrid(context_) || y < px(kLaneY) || y > px(kLaneY + kLaneH) || x < px(kMarginX) ||
            x >= px(kMarginX + kLaneW))
            return -1;
        return static_cast<int>((x - px(kMarginX)) / px(kLaneW / 16));
    }

    void chooseSurface(bool phrase) {
        releasePad();
        auto& c = context_;
        if (!flagOf(c, ParamId::padMode) && performanceOn(c) == phrase) {
            c.cutTab = 0;
            c.setFocus(Focus::cut);
        }
        switchPlayer(c, phrase);
        layoutModes();
        redraw();
    }

    void layoutModes() {
        showingPlayer_ = performanceOn(context_);
        showingGrid_ = fourBarGrid(context_);
        showingPads_ = flagOf(context_, ParamId::padMode);
        if (!showingPads_)
            releasePad();
        stepCount_ = 4 << choiceOf(context_, ParamId::padLength);
        cut_->setVisible(!showingPads_);
        pads_->setBounds(px(790), px(kModeY), px(72), px(kModeH));
        pads_->setActive(showingPads_);
        clock_->setVisible(showingPads_);
        trigger_->setVisible(showingPads_);
        clock_->setBounds(px(60), px(kModeY), px(250), px(kModeH));
        trigger_->setBounds(px(335), px(kModeY), px(246), px(kModeH));
        for (int i = 0; i < 8; ++i) {
            auto* p = padSpots_[static_cast<std::size_t>(i)];
            p->setVisible(showingPads_);
            p->setBounds(px(kMarginX + 145.f * static_cast<float>(i)), px(kLaneY), px(141), px(kLaneH));
        }
        const float stepWidth = kLaneW / static_cast<float>(stepCount_);
        for (int i = 0; i < 16; ++i) {
            auto* p = steps_[static_cast<std::size_t>(i)];
            p->setVisible(showingPads_ && i < stepCount_);
            p->setBounds(px(kMarginX + stepWidth * static_cast<float>(i)), px(kInY), px(stepWidth - 4), px(kInH));
        }
        const int count = showingPads_ ? 0 : showingPlayer_ ? kGestures : kProcedureCount;
        modeSpots_.assign(allModes_.begin(), allModes_.begin() + count);
        float x = px(kMarginX);
        for (int i = 0; i < kGestures; ++i) {
            auto* spot = allModes_[static_cast<std::size_t>(i)];
            spot->setVisible(i < count);
            if (i >= count)
                continue;
            const float w =
                hba::kit::textWidth(context_, modeLabel(i), 11.5f, Weight::semibold) + px(showingPlayer_ ? 7.f : 16.f);
            auto& r = modeRects_[static_cast<std::size_t>(i)];
            r = {x, px(kModeY), w, px(kModeH)};
            spot->setBounds(r.x, r.y, r.w, r.h);
            x += w + px(4);
        }
        classic_->setBounds(px(627), px(kModeY), px(60), px(kModeH));
        player_->setBounds(px(689), px(kModeY), px(99), px(kModeH));
        classic_->setActive(!showingPads_ && !showingPlayer_);
        player_->setActive(!showingPads_ && showingPlayer_);
        std::size_t j = 0;
        for (int i = 1; i < 16; ++i) {
            if (i % 4 == 0)
                continue;
            auto* spot = beats_[j++];
            spot->setVisible(!showingPads_ && showingPlayer_);
            spot->setBounds(px(kMarginX + kLaneW * static_cast<float>(i) / 16), px(kLaneY), px(kLaneW / 16),
                            px(kLaneH));
        }
        pillSpots_[3]->setVisible(!showingGrid_ && !showingPads_);
        pillSpots_[4]->setVisible(!showingPads_);
    }

    int modeAt(float x, float y) const {
        for (int i = 0; i < static_cast<int>(modeSpots_.size()); ++i)
            if (modeRects_[static_cast<std::size_t>(i)].contains(x, y))
                return i;
        return -1;
    }

    int pillAt(float x, float y) const {
        for (int i = 0; i < kPillCount; ++i) {
            if (showingPads_ && (i == static_cast<int>(Pill::bars) || i == static_cast<int>(Pill::grid) ||
                                 i == static_cast<int>(Pill::hold)))
                continue;
            if (showingGrid_ && (i == static_cast<int>(Pill::grid) || i == static_cast<int>(Pill::bars)))
                continue;
            const auto& r = kPillRects[static_cast<std::size_t>(i)];
            if (x >= px(r.x) && x <= px(r.x + r.w) && y >= px(r.y) && y <= px(r.y + r.h))
                return i;
        }
        return -1;
    }

    bool onPhrase(float x, float y) const {
        return x >= px(kMarginX) && x <= px(kMarginX + kLaneW) && y >= px(kLaneY - 14.0f) && y <= px(kInY + kInH);
    }

    bool onBarTrack(float x, float y) const {
        return x >= px(kMarginX) && x <= px(kMarginX + kBarTrackW) && y >= px(kBarHeaderY) && y <= px(kBarY + kBarH);
    }

    RectD exportSpanRect(int idx) const {
        const float gap = px(2.0f);
        const float w = (px(kExportW) - 4.0f * gap) * .2f;
        return {px(kExportX) + static_cast<float>(idx) * (w + gap), px(kBarY), w, px(24.0f)};
    }

    int exportSpanAt(float x, float y) const {
        for (int i = 0; i < 5; ++i)
            if (exportSpanRect(i).contains(x, y))
                return i;
        return -1;
    }

    RectD exportPadRect() const { return {px(kExportX), px(kBarY + 30.0f), px(kExportW), px(38.0f)}; }
    bool onExportPad(float x, float y) const { return exportPadRect().contains(x, y); }

    bool canQuickExport() const {
        if (selFrom_ != 0 && selTo_ != 0)
            return true;
        if (quickSpan_ == 4)
            return showingPads_ ? context_.model.visuals().hasTake : context_.model.phraseKept();
        return latestBars(context_.model.barHistory().rolling, 1 << quickSpan_).has_value();
    }

    void launchQuickExportDrag() {
        if (selFrom_ != 0 && selTo_ != 0) {
            context_.model.dragBarRange(selFrom_, selTo_);
            return;
        }
        if (quickSpan_ == 4) {
            if (showingPads_)
                context_.model.dragPadTake();
            else
                context_.model.dragKeptPhrase();
            return;
        }
        context_.model.dragRecentBars(1 << quickSpan_);
    }

    int stationAt(float x, float y) const {
        if (y < px(kStationLine - 4.0f) || y > px(kStationLine + 60.0f) || x < px(kMarginX) ||
            x >= px(kMarginX + kLaneW))
            return -1;
        return std::clamp(static_cast<int>((x - px(kMarginX)) / px(kLaneW / static_cast<float>(kStationCount))), 0,
                          kStationCount - 1);
    }

    int stationPowerAt(float x, float y) const {
        const int st = stationAt(x, y);
        if (st < 0 || !kStations[static_cast<std::size_t>(st)].hasPower)
            return -1;
        const float colW = px(kLaneW / static_cast<float>(kStationCount));
        const float colX = px(kMarginX) + colW * static_cast<float>(st);
        if (x >= colX + px(2.0f) && x <= colX + px(26.0f) && y >= px(kStationLine + 2.0f) &&
            y <= px(kStationLine + 30.0f))
            return st;
        return -1;
    }

    BarHistoryView activeBarView() const {
        auto live = context_.model.barHistory();
        if (!barStripFrozen_)
            return live;
        auto view = frozenBars_;
        view.auditionId = live.auditionId;
        view.auditionIsPin = live.auditionIsPin;
        view.auditionProgress = live.auditionProgress;
        return view;
    }

    std::vector<DisplayTile> computeTiles() const { return computeTiles(activeBarView()); }

    std::vector<DisplayTile> computeTiles(const BarHistoryView& view) const {
        std::vector<DisplayTile> out;
        out.reserve(kVisibleBarTiles);
        const int pinCount = std::min<int>(static_cast<int>(view.pinned.size()), kMaxPinnedBars);
        const int availRolling = std::max(0, kVisibleBarTiles - pinCount);
        const int totalRolling = static_cast<int>(view.rolling.size());
        const int rollTake = std::min(availRolling, totalRolling);
        const int rollStart = std::max(0, totalRolling - rollTake);

        const float gap = px(kTileGap);
        const float extraDiv = (pinCount > 0 && rollTake > 0) ? px(8.0f) : 0.0f;
        const float tileW =
            (px(kBarTrackW) - static_cast<float>(kVisibleBarTiles - 1) * gap - extraDiv) / kVisibleBarTiles;
        const float tileH = px(kBarH);
        const float top = px(kBarY);

        float x = px(kMarginX);
        for (int i = 0; i < pinCount; ++i) {
            const auto& pin = view.pinned[static_cast<std::size_t>(i)];
            DisplayTile dt;
            dt.isPin = true;
            dt.id = pin.pinId;
            dt.bar = pin;
            dt.rect = {x, top, tileW, tileH};
            dt.pinRect = {x + tileW - px(18.0f), top + px(2.0f), px(16.0f), px(16.0f)};
            out.push_back(dt);
            x += tileW + gap;
        }
        if (pinCount > 0 && rollTake > 0)
            x += extraDiv;
        for (int i = rollStart; i < totalRolling; ++i) {
            const auto& b = view.rolling[static_cast<std::size_t>(i)];
            DisplayTile dt;
            dt.isPin = false;
            dt.id = b.serial;
            dt.bar = b;
            dt.rect = {x, top, tileW, tileH};
            dt.pinRect = {x + tileW - px(18.0f), top + px(2.0f), px(16.0f), px(16.0f)};
            out.push_back(dt);
            x += tileW + gap;
        }
        return out;
    }

    std::uint64_t drawKey() {
        const auto& v = context_.model.visuals();
        Key k;
        k(showingPads_ ? 1 : 0)(pressedPad_)(context_.selectedPad)(stepCount_)(v.activePad)(v.pendingPad)(v.padStep)(
            v.hasTake ? 1 : 0);
        if (showingPads_)
            for (int i = 0; i < 8; ++i)
                k(mask(i))(choiceOf(context_, padMove(i)));
        k(context_.writing ? 1. : 0.);
        k(static_cast<double>(forecaster(context_).key(context_)));
        k(v.cutting ? v.position : -1.0)(static_cast<double>(v.status))(v.engaged ? 1.0 : 0.0)(
            static_cast<double>(v.gateGain))(held_ ? 1.0 : 0.0)(static_cast<double>(context_.focus))(
            context_.model.phraseKept() ? 1.0 : 0.0)(static_cast<double>(v.latency))(v.bpm)(
            hoveringPhrase_ ? 1.0 : 0.0)(hoverMode_)(hoverPill_)(hoverPower_)(hoverTile_)(hoverPin_ ? 1.0 : 0.0)(
            hoverExportSpan_)(hoverExportPad_ ? 1.0 : 0.0)(quickSpan_)(barStripFrozen_ ? 1.0 : 0.0)(static_cast<double>(
            selFrom_))(static_cast<double>(selTo_))(static_cast<double>(context_.model.barHistoryRevision()))(
            context_.model.canStepSeed(-1) ? 1.0 : 0.0)(context_.model.canStepSeed(1) ? 1.0 : 0.0)(static_cast<double>(
            hba::kit::learnKey(context_)))(context_.hoverSource)(context_.dragSource)(context_.dropTarget);
        if (hoveringPhrase_)
            k(pointerX_)(pointerY_);
        for (const auto s : kStations)
            for (const char c : stationValue(context_, s.focus))
                k(static_cast<double>(c));
        return k.value();
    }

    int mask(int i) const { return static_cast<int>(std::lround(context_.model.get(padMask(i)))); }
    void flipStep(int i) {
        const int p = context_.selectedPad;
        setOnce(context_, padMask(p), static_cast<float>(mask(p) ^ (1 << i)));
    }
    void press(int i) {
        context_.selectedPad = pressedPad_ = i;
        context_.model.setPad(i);
        redraw();
    }
    void releasePad() {
        if (pressedPad_ >= 0)
            context_.model.setPad(-1);
        pressedPad_ = -1;
        padTap_ = 0;
    }
    void drawPads(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        for (int i = 0; i < 8; ++i) {
            const float x = px(kMarginX + 145.f * static_cast<float>(i)), y = px(kLaneY), w = px(140);
            const bool on = v.activePad == i, selected = context_.selectedPad == i, pressed = pressedPad_ == i,
                       pending = v.pendingPad == i;
            const auto family = padFamily(context_, i);
            canvas.setColor(tint(family, on || pressed ? .29f : selected ? .14f : .066f));
            canvas.roundedRectangle(x, y, w, px(kLaneH), px(6));
            canvas.setColor(selected || pending || on ? t.accent : tint(family, .27f));
            canvas.roundedRectangleBorder(x, y, w, px(kLaneH), px(6), px(1));
            caps(canvas, context_, "0" + std::to_string(i + 1), x + px(12), y + px(11), px(13), .95f, 10,
                 visage::Font::kLeft, px(34), tint(family));
            caps(canvas, context_,
                 pending ? "QUEUED"
                 : on    ? "PLAYING"
                         : "MIDI  " + std::to_string(36 + i),
                 x + px(40), y + px(11), px(13), on || pending ? 1.f : .7f, 8.5f, visage::Font::kRight, w - px(52));
            text(canvas, context_, lc::ui::name(context_, padMove(i)), x, y + px(34), w, px(24), 15.f, 1.f,
                 Weight::semibold, visage::Font::kCenter);
            const float cell = px(116) / static_cast<float>(stepCount_);
            for (int j = 0; j < stepCount_; ++j) {
                canvas.setColor(on && v.padStep == j   ? hba::kit::kInk
                                : (mask(i) & (1 << j)) ? tint(family, selected || on ? 1.f : .82f)
                                                       : t.inkA(.12f));
                canvas.rectangle(x + px(12) + cell * static_cast<float>(j), y + px(j % 4 ? 80 : 76), cell - px(2),
                                 px(j % 4 ? 8 : 12));
            }
        }
        const auto selectedFamily = padFamily(context_, context_.selectedPad);
        caps(canvas, context_, "P" + std::to_string(context_.selectedPad + 1), px(19), px(kInY + 10), px(12), 1.f, 10,
             visage::Font::kLeft, px(35), tint(selectedFamily));
        const auto width = px(kLaneW) / static_cast<float>(stepCount_);
        for (int j = 0; j < stepCount_; ++j) {
            const float x = px(kMarginX) + width * static_cast<float>(j);
            const bool cut = (mask(context_.selectedPad) & (1 << j)) != 0;
            canvas.setColor(cut ? tint(selectedFamily, j % 4 ? .15f : .28f) : t.inkA(.04f));
            canvas.roundedRectangle(x, px(kInY), width - px(4), px(kInH), px(3));
            if (v.activePad == context_.selectedPad && v.padStep == j) {
                canvas.setColor(t.accent);
                canvas.rectangle(x, px(kInY + kInH - 3), width - px(4), px(3));
            }
            text(canvas, context_, std::to_string(j + 1), x, px(kInY), width - px(4), px(kInH), 12.f, cut ? .96f : .44f,
                 Weight::semibold, visage::Font::kCenter);
        }
    }
    void drawModeStrip(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const int active = activeMode();
        canvas.setColor(t.inkA(.065f));
        canvas.roundedRectangle(px(625), px(kModeY - 2), px(239), px(kModeH + 4), px(5));
        canvas.setColor(t.accentA(.24f));
        canvas.roundedRectangle(px(showingPads_     ? 790
                                   : showingPlayer_ ? 689
                                                    : 627),
                                px(kModeY),
                                px(showingPads_     ? 72
                                   : showingPlayer_ ? 99
                                                    : 60),
                                px(kModeH), px(4));
        const float r = px(3.0f);
        for (int i = 0; i < static_cast<int>(modeSpots_.size()); ++i) {
            const auto& rect = modeRects_[static_cast<std::size_t>(i)];
            const bool isOn = i == active;
            const bool isHover = i == hoverMode_;
            if (isOn) {
                canvas.setColor(t.accentA(0.14f));
                canvas.roundedRectangle(rect.x, rect.y, rect.w, rect.h, r);
                canvas.setColor(t.accent);
                canvas.rectangle(rect.x + px(4.0f), rect.y + rect.h - px(2.0f), rect.w - px(8.0f), px(2.0f));
            } else if (isHover) {
                canvas.setColor(t.inkA(0.06f));
                canvas.roundedRectangle(rect.x, rect.y, rect.w, rect.h, r);
            }
            text(canvas, context_, modeLabel(i), rect.x, rect.y + px(5.0f), rect.w, px(16.0f), 11.5f,
                 isOn ? 0.98f : (isHover ? 0.85f : 0.50f), isOn ? Weight::semibold : Weight::medium,
                 visage::Font::kCenter);
        }
    }

    void drawPillStrip(visage::Canvas& canvas, const PhrasePicture& picture, const BarHistoryView& bv) {
        const auto& t = context_.theme;
        const auto& m = context_.model;
        const float r = px(3.0f);
        const float one = std::max(1.0f, px(1.0f));
        const auto* landing = context_.landingTarget();

        auto drawPillBox = [&](Pill p, bool lit, bool dim, const std::string& label, const std::string& val = {},
                               bool hasLearn = false) {
            const int idx = static_cast<int>(p);
            const auto d = kPillRects[static_cast<std::size_t>(idx)];
            const float x = px(d.x), y = px(d.y), w = px(d.w), h = px(d.h);
            const bool hover = hoverPill_ == idx;
            const auto param = pillParam(p);
            const bool dropHere =
                landing && landing->frame == this && param && landing->param == static_cast<int>(*param);

            canvas.setColor(lit ? t.accentA(0.22f) : (hover ? t.inkA(0.08f) : t.inkA(0.035f)));
            canvas.roundedRectangle(x, y, w, h, r);
            canvas.setColor(dropHere ? t.accent : (lit ? t.accentA(0.75f) : (hover ? t.inkA(0.24f) : t.inkA(0.11f))));
            canvas.roundedRectangleBorder(x, y, w, h, r, one);

            if (val.empty()) {
                caps(canvas, context_, label, x, y + px(6.5f), px(12.0f),
                     dim ? 0.30f : (lit ? 0.98f : (hover ? 0.92f : 0.78f)), 8.8f, visage::Font::kCenter, w,
                     lit ? t.accent : hba::kit::kInk);
            } else {
                caps(canvas, context_, label, x + px(7.0f), y + px(6.5f), px(12.0f), 0.50f, 8.0f);
                tabular(canvas, context_, val, x, y + px(4.5f), px(15.0f), 10.5f, lit ? 0.98f : (hover ? 0.95f : 0.88f),
                        Weight::medium, visage::Font::kRight, w - px(7.0f));
            }
            if (hasLearn && param) {
                const auto mark = hba::kit::learnMark(context_, static_cast<int>(*param));
                if (!mark.empty())
                    hba::kit::drawLearnMark(canvas, context_, static_cast<int>(*param), x + px(4.0f), y - px(9.0f),
                                            px(10.0f));
            }
        };

        drawPillBox(Pill::seedBack, false, !m.canStepSeed(-1), "\xe2\x80\xb9");
        char seedBuf[32];
        std::snprintf(seedBuf, sizeof seedBuf, "%d", static_cast<int>(std::lround(m.get(ParamId::seed))));
        drawPillBox(Pill::seed, false, false, "\xe2\x86\xbb SEED", seedBuf);
        drawPillBox(Pill::seedFwd, false, !m.canStepSeed(1), "\xe2\x80\xba");

        if (showingPads_) {
            caps(canvas, context_,
                 "PAD  " + std::to_string(context_.selectedPad + 1) + "   /   " + std::to_string(stepCount_) + " STEPS",
                 px(229), px(kPillY + 6), px(13), .75f, 9);
        } else {
            const int gridUnits = kGridUnits[static_cast<std::size_t>(choiceOf(context_, ParamId::grid))];
            if (showingGrid_)
                caps(canvas, context_, context_.writing ? "WRITING  /  FOUR BARS" : "4 BARS   /   16 BEATS", px(235),
                     px(kPillY + 6), px(13), .7f, 9);
            else
                drawPillBox(Pill::grid, false, false, "GRID", "1/" + std::to_string(gridUnits));

            const int lo = static_cast<int>(std::lround(m.get(ParamId::phraseMin)));
            const int hi = static_cast<int>(std::lround(m.get(ParamId::phraseMax)));
            const std::string barsVal =
                lo == hi ? std::to_string(lo)
                         : std::to_string(std::min(lo, hi)) + "\xe2\x80\x93" + std::to_string(std::max(lo, hi));
            if (!showingGrid_)
                drawPillBox(Pill::bars, false, false, "BARS", barsVal);

            drawPillBox(Pill::hold, flagOf(context_, ParamId::hold), false, "HOLD");
        }
        drawPillBox(Pill::declick, false, false, "DE-CLICK", m.format(ParamId::declick, m.get(ParamId::declick)), true);
        drawPillBox(Pill::mix, false, false, "MIX", m.format(ParamId::mix, m.get(ParamId::mix)), true);
        drawPillBox(Pill::play, heldMode(), false, heldMode() ? "HELD" : "ALWAYS");

        // Right-aligned live status message.
        const auto& v = m.visuals();
        std::string status;
        bool accentStatus = false;
        if (bv.auditionId != 0) {
            status = "AUDITIONING BAR  \xc2\xb7  CLICK TILE TO STOP";
            accentStatus = true;
        } else if (selFrom_ != 0 && selTo_ != 0) {
            status = "RANGE SELECTED  \xc2\xb7  DRAG UP OR OUT AS WAV";
            accentStatus = true;
        } else if (barStripFrozen_) {
            status = "BARS PAUSED  \xc2\xb7  DRAG WAV   /   SHIFT-DRAG HIT";
            accentStatus = true;
        } else {
            if (showingPads_ && v.status == CutStatus::cutting) {
                status = v.pendingPad >= 0  ? "QUEUED   /   PAD " + std::to_string(v.pendingPad + 1)
                         : v.activePad >= 0 ? "PLAYING   /   PAD " + std::to_string(v.activePad + 1)
                                            : "PLAY A PAD OR SEND MIDI";
                accentStatus = v.pendingPad >= 0 || v.activePad >= 0;
            } else
                switch (v.status) {
                case CutStatus::waiting:
                    status = !bv.rolling.empty() ? "STOPPED  \xc2\xb7  CLICK ANY BAR BELOW TO AUDITION"
                                                 : "STOPPED  \xc2\xb7  PLAY HOST TO CUT & CAPTURE";
                    break;
                case CutStatus::barTooLong:
                    status = "BAR LONGER THAN 8 S  \xc2\xb7  PASSING THROUGH";
                    break;
                case CutStatus::starting:
                    status = "STARTING ON NEXT UNIT";
                    break;
                case CutStatus::released:
                    status = "HOLD THE PHRASE OR A MIDI NOTE TO CUT";
                    break;
                case CutStatus::error:
                    status = "INPUT COULD NOT BE READ";
                    break;
                case CutStatus::cutting: {
                    accentStatus = true;
                    const auto cut = cutAt(picture.phrase, v.position);
                    if (cut) {
                        const auto& c = picture.phrase.cuts[static_cast<std::size_t>(*cut)];
                        const auto& b = picture.phrase.blocks[std::min<std::size_t>(c.block, kMaxPhraseBlocks - 1)];
                        status = blockLabel(picture.phrase, c.block);
                        if (b.cutCount > 1)
                            status +=
                                "  \xc2\xb7  " + std::to_string(c.repeat + 1) + " OF " + std::to_string(b.cutCount);
                    } else {
                        status = "CUTTING";
                    }
                    break;
                }
                }
        }
        for (auto& ch : status)
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        caps(canvas, context_, status, px(784.0f), px(kPillY + 6.5f), px(12.0f), accentStatus ? 0.85f : 0.48f, 8.5f,
             visage::Font::kRight, px(436.0f), accentStatus ? t.accent : hba::kit::kInk);
    }

    void drawBarStrip(visage::Canvas& canvas, const BarHistoryView& view) {
        const auto& t = context_.theme;
        const float one = std::max(1.0f, px(1.0f));
        const auto tiles = computeTiles(view);

        // Header line.
        std::string head = "RECENT BARS";
        if (!view.rolling.empty() || !view.pinned.empty()) {
            head += "  \xc2\xb7  " + std::to_string(view.rolling.size()) + " CAPTURED";
            if (!view.pinned.empty())
                head += "  \xc2\xb7  " + std::to_string(view.pinned.size()) + " PINNED";
        }
        caps(canvas, context_, head, px(kMarginX), px(kBarHeaderY), px(12.0f), 0.48f, 8.2f);
        if (barStripFrozen_) {
            caps(canvas, context_, "PAUSED", px(kMarginX + kBarTrackW - 120.0f), px(kBarHeaderY), px(12.0f), 0.85f,
                 8.2f, visage::Font::kRight, px(120.0f), t.accent);
        } else if (selFrom_ != 0 && selTo_ != 0) {
            caps(canvas, context_, "DRAG UP TO EXPORT RANGE", px(kMarginX + kBarTrackW - 220.0f), px(kBarHeaderY),
                 px(12.0f), 0.85f, 8.2f, visage::Font::kRight, px(220.0f), t.accent);
        }

        if (tiles.empty()) {
            const float x = px(kMarginX), y = px(kBarY), w = px(kBarTrackW), h = px(kBarH);
            canvas.setColor(t.inkA(0.025f));
            canvas.roundedRectangle(x, y, w, h, px(4.0f));
            canvas.setColor(t.inkA(0.08f));
            canvas.roundedRectangleBorder(x, y, w, h, px(4.0f), one);
            caps(canvas, context_, "PLAY TRANSPORT TO CAPTURE BARS  \xc2\xb7  DRAG WAV   /   SHIFT-DRAG HIT AS WAV", x,
                 y + h * 0.5f - px(5.0f), px(12.0f), 0.34f, 8.5f, visage::Font::kCenter, w);
            return;
        }

        const int pinCount = std::min<int>(static_cast<int>(view.pinned.size()), kMaxPinnedBars);
        if (pinCount > 0 && static_cast<int>(tiles.size()) > pinCount) {
            const auto& lastPin = tiles[static_cast<std::size_t>(pinCount - 1)];
            const float divX = lastPin.rect.x + lastPin.rect.w + px(kTileGap + 3.0f);
            vline(canvas, divX, px(kBarY + 6.0f), px(kBarH - 12.0f), one, t.accentA(0.28f));
        }

        for (int i = 0; i < static_cast<int>(tiles.size()); ++i) {
            const auto& tile = tiles[static_cast<std::size_t>(i)];
            const bool isHover = hoverTile_ == i;
            const bool isSelected = !tile.isPin && selFrom_ != 0 && tile.id >= selFrom_ && tile.id <= selTo_;
            const bool isAudition =
                view.auditionId != 0 && view.auditionIsPin == tile.isPin && view.auditionId == tile.id;
            const float x = tile.rect.x, y = tile.rect.y, w = tile.rect.w, h = tile.rect.h;
            const float rr = px(3.0f);

            canvas.setColor(isAudition || isSelected ? t.accentA(0.14f) : (isHover ? t.inkA(0.075f) : t.inkA(0.035f)));
            canvas.roundedRectangle(x, y, w, h, rr);
            canvas.setColor(isAudition || isSelected
                                ? t.accentA(0.75f)
                                : (tile.isPin ? t.accentA(0.40f) : (isHover ? t.inkA(0.24f) : t.inkA(0.10f))));
            canvas.roundedRectangleBorder(x, y, w, h, rr, one);

            if (tile.isPin) {
                canvas.setColor(t.accent);
                canvas.rectangle(x + px(4.0f), y, w - px(8.0f), px(2.0f));
            }
            if (isSelected) {
                canvas.setColor(t.accent);
                canvas.rectangle(x, y + h - px(2.0f), w, px(2.0f));
            }

            // Tile header: bar number + short mode name.
            char barLbl[24];
            if (tile.bar.recording && !tile.isPin)
                std::snprintf(barLbl, sizeof barLbl, "LIVE");
            else
                std::snprintf(barLbl, sizeof barLbl, "B%lld", static_cast<long long>(tile.bar.hostBar + 1));
            const std::string meta = std::string(barLbl) + "  " + std::string(choices::captureName(tile.bar.procedure));
            caps(canvas, context_, meta, x + px(6.0f), y + px(5.0f), px(11.0f),
                 tile.bar.recording ? 0.90f : (isAudition || tile.isPin ? 0.92f : 0.60f), 7.8f, visage::Font::kLeft,
                 w - px(24.0f), tile.bar.recording ? t.accent : hba::kit::kInk);

            // Pin corner dot (for completed tiles).
            if (!tile.bar.recording || tile.isPin) {
                const bool pinHov = isHover && hoverPin_;
                const float cx = tile.pinRect.x + tile.pinRect.w * 0.5f;
                const float cy = tile.pinRect.y + tile.pinRect.h * 0.5f;
                const float dr = px(3.0f);
                if (tile.isPin || tile.bar.pinned) {
                    canvas.setColor(pinHov ? t.ink : t.accent);
                    canvas.circle(cx - dr, cy - dr, dr * 2.0f);
                } else if (isHover) {
                    canvas.setColor(pinHov ? t.accent : t.inkA(0.45f));
                    canvas.ring(cx - dr, cy - dr, dr * 2.0f, one);
                }
            }

            // 48-bin waveform silhouette.
            const float wx = x + px(5.0f), wy = y + px(19.0f), ww = w - px(10.0f), wh = h - px(25.0f);
            const float mid = wy + wh * 0.5f;
            const float binW = ww / static_cast<float>(kBarPeakBins);
            const unsigned waveCol = (tile.isPin || isAudition || isSelected) ? t.accentA(0.85f)
                                     : tile.bar.recording                     ? t.accentA(0.55f)
                                                                              : t.inkA(0.62f);
            canvas.setColor(waveCol);
            for (int b = 0; b < kBarPeakBins; ++b) {
                const float amp = std::clamp(tile.bar.peaks[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                if (amp < 0.004f)
                    continue;
                const float bh = std::max(one, amp * wh * 0.94f);
                canvas.rectangle(wx + static_cast<float>(b) * binW, mid - bh * 0.5f, std::max(one, binW - 0.5f), bh);
            }
            hline(canvas, wx, mid, ww, one, t.inkA(0.08f));

            // Audition playhead.
            if (isAudition) {
                const float pxHead = wx + ww * std::clamp(view.auditionProgress, 0.0f, 1.0f);
                canvas.setColor(t.ink);
                canvas.rectangle(pxHead - one * 0.5f, wy, one * 1.5f, wh);
            }
        }
    }

    void drawQuickExport(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float one = std::max(1.0f, px(1.0f));
        const float rr = px(3.0f);
        caps(canvas, context_, "QUICK EXPORT", px(kExportX), px(kBarHeaderY), px(12.0f), 0.48f, 8.2f);

        const std::array<const char*, 5> kSpans{"1B", "2B", "4B", "8B", showingPads_ ? "MID" : "PHR"};
        for (int i = 0; i < 5; ++i) {
            const auto r = exportSpanRect(i);
            const bool active = selFrom_ == 0 && quickSpan_ == i;
            const bool hover = hoverExportSpan_ == i;
            canvas.setColor(active ? t.accentA(0.20f) : (hover ? t.inkA(0.08f) : t.inkA(0.035f)));
            canvas.roundedRectangle(r.x, r.y, r.w, r.h, rr);
            canvas.setColor(active ? t.accentA(0.70f) : t.inkA(0.10f));
            canvas.roundedRectangleBorder(r.x, r.y, r.w, r.h, rr, one);
            caps(canvas, context_, kSpans[static_cast<std::size_t>(i)], r.x, r.y + px(6.5f), px(11.0f),
                 active ? 0.96f : (hover ? 0.85f : 0.52f), 8.2f, visage::Font::kCenter, r.w,
                 active ? t.accent : hba::kit::kInk);
        }

        const auto pad = exportPadRect();
        const bool ready = canQuickExport();
        const bool hover = hoverExportPad_ && ready;
        canvas.setColor(ready ? (hover ? t.accentA(0.26f) : t.accentA(0.14f)) : t.inkA(0.025f));
        canvas.roundedRectangle(pad.x, pad.y, pad.w, pad.h, rr);
        canvas.setColor(ready ? (hover ? t.accent : t.accentA(0.55f)) : t.inkA(0.09f));
        canvas.roundedRectangleBorder(pad.x, pad.y, pad.w, pad.h, rr, one);

        std::string label;
        if (selFrom_ != 0 && selTo_ != 0) {
            const int count = static_cast<int>(selTo_ - selFrom_ + 1);
            label = "DRAG " + std::to_string(count) + (count == 1 ? " BAR \xe2\x86\x97" : " BARS \xe2\x86\x97");
        } else if (quickSpan_ == 4 && showingPads_) {
            label = ready ? "DRAG MIDI ↗" : "PLAY A BAR";
        } else if (quickSpan_ == 4) {
            label = ready ? "DRAG PHRASE \xe2\x86\x97" : "NO PHRASE YET";
        } else {
            constexpr std::array<const char*, 4> kDragLbl{"DRAG 1 BAR \xe2\x86\x97", "DRAG 2 BARS \xe2\x86\x97",
                                                          "DRAG 4 BARS ↗", "DRAG 8 BARS ↗"};
            label = ready
                        ? kDragLbl[static_cast<std::size_t>(quickSpan_)]
                        : "NEED " + std::to_string(1 << quickSpan_) + ((quickSpan_ == 0) ? " FULL BAR" : " FULL BARS");
        }
        caps(canvas, context_, label, pad.x, pad.y + px(13.0f), px(12.0f), ready ? 0.95f : 0.34f, 8.6f,
             visage::Font::kCenter, pad.w, ready ? t.accent : hba::kit::kInk);
    }

    void drawHold(visage::Canvas& canvas, const PhraseLayout& L) {
        const auto& v = context_.model.visuals();
        const float g = held_ || v.engaged ? 1.0f : 0.0f;
        canvas.setColor(context_.theme.accentA(0.05f + 0.10f * g * std::max(0.3f, v.gateGain)));
        const float one = std::max(1.0f, px(1.0f));
        canvas.rectangle(L.x, L.y - px(14.0f), L.w, one);
        canvas.rectangle(L.x, L.inY + L.inH + px(3.0f), L.w, one);
        caps(canvas, context_,
             held_ || v.engaged ? (flagOf(context_, ParamId::latch) ? "LATCHED" : "HELD")
             : showingPlayer_   ? "HOLD INPUT TO CUT"
                                : "HOLD PHRASE TO CUT",
             L.x + L.w - px(206.0f), L.y + px(4.0f), px(12.0f), held_ || v.engaged ? 0.9f : 0.45f, 8.0f,
             visage::Font::kRight, px(200.0f), held_ || v.engaged ? context_.theme.accent : hba::kit::kInk);
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float y = px(kStationLine);
        const float one = std::max(1.0f, px(1.0f));
        hline(canvas, px(kMarginX), y, px(kLaneW), one, t.inkA(0.08f));
        const float colW = px(kLaneW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float g = glow_[static_cast<std::size_t>(i)].value;
            const float x = px(kMarginX) + colW * static_cast<float>(i);
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(x + px(10.0f), y - px(1.0f), colW - px(20.0f), px(2.0f));
            }
            float nameX = x + px(10.0f);
            if (st.hasPower) {
                const bool pwrOn = stationPowerState(context_, st.focus);
                const bool pwrHover = hoverPower_ == i;
                const float cx = x + px(14.0f), cy = y + px(16.0f), dr = px(3.5f);
                if (pwrHover) {
                    canvas.setColor(t.inkA(0.14f));
                    canvas.circle(cx - px(7.0f), cy - px(7.0f), px(14.0f));
                }
                if (pwrOn) {
                    canvas.setColor(t.accent);
                    canvas.circle(cx - dr, cy - dr, dr * 2.0f);
                } else {
                    canvas.setColor(t.inkA(pwrHover ? 0.65f : 0.30f));
                    canvas.ring(cx - dr, cy - dr, dr * 2.0f, one);
                }
                nameX = x + px(25.0f);
            }
            text(canvas, context_, st.name, nameX, y + px(8.0f), colW - (nameX - x) - px(8.0f), px(16.0f), 11.5f,
                 on ? 0.98f : lerp(0.58f, 0.88f, g), on ? Weight::semibold : Weight::medium);
            const auto& slice = context_.model.visuals().slice;
            if (st.focus == Focus::slice && slice.cursor.frames > 0) {
                const float start = x + px(54), width = colW - px(70);
                const float step = width / 64;
                canvas.setColor(t.inkA(on ? .7f : .48f));
                for (std::size_t bin = 0; bin < 64; ++bin) {
                    const auto it = slice.peaks.begin() + static_cast<std::ptrdiff_t>(4 * bin);
                    const float h = px(6) * std::min(1.f, *std::max_element(it, it + 4));
                    if (h > 0.f)
                        canvas.rectangle(start + step * static_cast<float>(bin), y + px(16) - h, step, 2 * h);
                }
                const float progress =
                    static_cast<float>(slice.cursor.age + 1) / static_cast<float>(slice.cursor.frames);
                canvas.setColor(t.accentA(.88f));
                canvas.rectangle(start + progress * width, y + px(9), one, px(14));
            }
            text(canvas, context_, stationValue(context_, st.focus), x + px(10.0f), y + px(27.0f), colW - px(16.0f),
                 px(14.0f), 9.5f, on ? 0.72f : 0.42f);
        }
    }

    hba::kit::SourceStrip* sources_ = nullptr;
    bool showingPlayer_ = false, showingGrid_ = false;
    int pressedPad_ = -1, stepCount_ = 16;
    float padTap_ = 0;
    bool showingPads_ = false;
    hba::kit::TokenRow *clock_ = nullptr, *trigger_ = nullptr;
    hba::kit::TextButton* pads_ = nullptr;
    std::vector<Hotspot*> padSpots_, steps_;
    hba::kit::TextButton *classic_ = nullptr, *player_ = nullptr;
    std::vector<Hotspot*> allModes_, modeSpots_, beats_;
    std::vector<Hotspot*> pillSpots_;
    std::vector<Hotspot*> powerSpots_;
    std::vector<int> powerSpotStations_;
    Hotspot *cut_ = nullptr, *barsSpot_ = nullptr;
    std::vector<Hotspot*> stations_;
    std::array<RectD, kGestures> modeRects_{};
    std::array<Smooth, kStationCount> glow_{};

    int hoverMode_ = -1, hoverPill_ = -1, hoverStation_ = -1, hoverPower_ = -1;
    int hoverTile_ = -1, hoverExportSpan_ = -1, hoverTipKey_ = -1;
    bool hoverPin_ = false, hoverExportPad_ = false;
    bool hoveringPhrase_ = false, mouseHeld_ = false, held_ = false;
    float pointerX_ = 0.0f, pointerY_ = 0.0f;
    float tapLeft_ = 0.0f, downX_ = 0.0f, downY_ = 0.0f;
    visage::MouseButton button_ = visage::kMouseButtonNone;

    // Pill drag & Hold tap/momentary state.
    bool pillDragActive_ = false, pillDragMoved_ = false, pillGestureOpen_ = false;
    Pill pillDrag_ = Pill::seed;
    std::optional<ParamId> pillDragParam_;
    float pillDragStartVal_ = 0.0f;
    bool holdTracking_ = false, holdWasOn_ = false, holdGestureOpen_ = false;
    double holdPressedAt_ = 0.0;

    // Rolling bar capture hover-freeze, multi-bar range selection, and export span.
    bool barStripFrozen_ = false;
    BarHistoryView frozenBars_{};
    bool barPressed_ = false, barDragSelecting_ = false, exportDragArmed_ = false;
    DisplayTile barPressedTile_{};
    std::uint64_t selFrom_ = 0, selTo_ = 0;
    std::uint64_t lastBarRev_ = std::numeric_limits<std::uint64_t>::max();
    int quickSpan_ = 0; // 0: 1B, 1: 2B, 2: 4B, 3: 8B, 4: MID or PHR

    // Station quick-bypass remembered effect masks (default bit 0: Filter / Crusher / Resonator).
    std::uint8_t impactMask_ = 1, resonanceMask_ = 1;

    std::uint64_t key_ = 0;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace lc::ui
