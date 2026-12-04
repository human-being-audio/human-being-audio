// SPDX-License-Identifier: GPL-3.0-or-later
// The stage (411 px): the phrase as it is cut, live. Across the top, the cuts in time: each block of cuts as a
// band, each cut a card as long as it lasts and as tall as its gain, holding the stretch of input it replays (the
// block's first cut plays the input as it arrives, in ink; its repeats replay that slice, in the light). Under them,
// the input as it was heard this phrase, with the slices the repeats read marked and threaded to them. The playhead
// is the host's beat, at the sample heard. Beyond what the engine has planned, the rest of the phrase is drawn as
// it will cut (the forecast), fainter. With Play: Held, pressing the phrase cuts while held. The stations along the
// foot open the deck's pages; the corner hands out the last whole phrase as a WAV.
#include "panels.h"
#include "phrase.h"

#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>
#include <hba/ui/controls.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace lc::ui {

using hba::kit::Hotspot;

namespace {

constexpr float kMarginX = 60.0f, kLaneW = 1160.0f;
constexpr float kLaneY = 74.0f, kLaneH = 160.0f;
constexpr float kInY = 252.0f, kInH = 46.0f;
constexpr float kStationLine = 330.0f, kStationsW = 1000.0f;
constexpr float kKeptX = 1090.0f, kKeptW = 130.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Phrase", Focus::phrase},
    {"Cut", Focus::cut},
    {"Shape", Focus::shape},
    {"Glitch", Focus::glitch},
    {"Impact", Focus::impact},
    {"Texture", Focus::texture},
    {"Resonance", Focus::resonance},
    {"Output", Focus::output},
}};

std::string joinOn(std::initializer_list<std::pair<bool, const char*>> parts) {
    std::string s;
    for (const auto& [on, name] : parts)
        if (on)
            s += (s.empty() ? "" : " + ") + std::string(name);
    return s.empty() ? std::string("Off") : s;
}

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::phrase: {
        const int lo = static_cast<int>(std::lround(m.get(ParamId::phraseMin)));
        const int hi = static_cast<int>(std::lround(m.get(ParamId::phraseMax)));
        const std::string bars =
            lo == hi ? std::to_string(lo)
                     : std::to_string(std::min(lo, hi)) + "\xe2\x80\x93" + std::to_string(std::max(lo, hi));
        return bars + (std::max(lo, hi) == 1 ? " bar, " : " bars, ") +
               hba::kit::choiceName(ctx, static_cast<int>(ParamId::grid)) + " a bar";
    }
    case Focus::cut:
        return hba::kit::choiceName(ctx, static_cast<int>(ParamId::procedure));
    case Focus::shape: {
        const float lo = m.get(ParamId::pitchMin), hi = m.get(ParamId::pitchMax);
        if (lo != 0.0f || hi != 0.0f)
            return "Pitch " + m.format(ParamId::pitchMin, lo) + " .. " + m.format(ParamId::pitchMax, hi);
        return "Pan " + m.format(ParamId::panMin, m.get(ParamId::panMin)) + " .. " +
               m.format(ParamId::panMax, m.get(ParamId::panMax));
    }
    case Focus::glitch:
        return joinOn({{flagOf(ctx, ParamId::crusher), "Crusher"}, {flagOf(ctx, ParamId::comb), "Comb"}});
    case Focus::impact:
        return joinOn({{flagOf(ctx, ParamId::filterOn), "Filter"},
                       {flagOf(ctx, ParamId::driveOn), "Drive"},
                       {flagOf(ctx, ParamId::transientOn), "Transient"}});
    case Focus::texture: {
        std::string s = hba::kit::choiceName(ctx, static_cast<int>(ParamId::reader));
        if (flagOf(ctx, ParamId::shiftOn))
            s += " + " + hba::kit::choiceName(ctx, static_cast<int>(ParamId::shiftMode));
        return s;
    }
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
        cut_ = &add<Hotspot>(
            ctx,
            [this] {
                return std::string(held_ ? "Cut, held" : "Cut") +
                       (choiceOf(context_, ParamId::play) == static_cast<int>(Play::held) ? "" : " (Play: Always)");
            },
            [this] { // the keyboard taps it: a beat's or a bar's cut
                if (choiceOf(context_, ParamId::play) != static_cast<int>(Play::held))
                    return;
                tapLeft_ = 0.5f;
                updateHold();
            });
        kept_ = &add<Hotspot>(
            ctx,
            [&ctx] {
                return std::string(ctx.model.phraseKept() ? "Last phrase, drag it out with the pointer"
                                                          : "No phrase kept yet");
            },
            [] {}); // a file drag needs the pointer: the keyboard only hears what it is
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

    ~Stage() override {
        if (held_)
            context_.model.setCutHeld(false);
    }

    void resized() override {
        sources_->setBounds(px(800.0f), px(12.0f), px(420.0f), px(26.0f));
        cut_->setBounds(px(kMarginX), px(kLaneY), px(kLaneW), px(kInY + kInH - kLaneY));
        kept_->setBounds(px(kKeptX), px(kStationLine - 4.0f), px(kKeptW), px(56.0f));
        const float colW = px(kStationsW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(px(kMarginX) + colW * static_cast<float>(i),
                                                              px(kStationLine - 4.0f), colW, px(56.0f));
    }

    void tick() override {
        if (tapLeft_ > 0.0f) {
            tapLeft_ -= context_.dt;
            if (tapLeft_ <= 0.0f) {
                tapLeft_ = 0.0f;
                updateHold();
            }
        }
        cut_->sync();
        kept_->sync();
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
        auto& f = forecaster(context_);
        const auto& picture = f.now(context_);
        const auto& v = context_.model.visuals();
        drawHeader(canvas, picture);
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
        if (picture.live && !picture.exact) // a value moved since the phrase began: the rest is drawn as it is planned
            caps(canvas, context_, "THE REST, AS IT PLAYS", L.x + L.w - px(220.0f), L.y - px(15.0f), px(12.0f), 0.38f,
                 8.0f, visage::Font::kRight, px(220.0f));
        // The lanes' names, in the margin.
        caps(canvas, context_, "CUTS", px(14.0f), L.y + L.h * 0.5f - px(6.0f), px(12.0f), 0.38f, 8.0f);
        caps(canvas, context_, "INPUT", px(14.0f), L.inY + L.inH * 0.5f - px(6.0f), px(12.0f), 0.38f, 8.0f);
        if (heldMode()) // the phrase is the pad
            drawHold(canvas, L);
        drawStations(canvas);
        drawKept(canvas);
        // The cut under the pointer, as the phrase stands now.
        if (hovering_) {
            const double units = (pointerX_ - L.x) / L.w * L.units;
            if (const auto cut = cutAt(picture.phrase, units))
                hba::kit::drawDescription(canvas, context_, describeCut(picture.phrase, *cut), pointerX_, pointerY_,
                                          width());
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int st = stationAt(e.position.x, e.position.y);
        const bool over = onPhrase(e.position.x, e.position.y);
        if (st != hoverStation_ || over != hovering_ ||
            (over && (e.position.x != pointerX_ || e.position.y != pointerY_))) {
            hoverStation_ = st;
            hovering_ = over;
            pointerX_ = e.position.x;
            pointerY_ = e.position.y;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hoverStation_ = -1;
        hovering_ = false;
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup() || button_ != visage::kMouseButtonNone)
            return;
        const float x = e.position.x, y = e.position.y;
        if (heldMode() && onPhrase(x, y)) {
            button_ = e.button_id;
            mouseHeld_ = true;
            updateHold();
            return;
        }
        if (onKept(x, y)) {
            dragArmed_ = context_.model.phraseKept();
            downX_ = x;
            downY_ = y;
            button_ = e.button_id;
            return;
        }
        if (const int st = stationAt(x, y); st >= 0)
            context_.setFocus(kStations[static_cast<std::size_t>(st)].focus);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragArmed_ && std::hypot(e.position.x - downX_, e.position.y - downY_) > px(5.0f)) {
            // The operating system takes the drag from here, and the release it ends with never reaches this frame:
            // let go now, or the next press would find the stage still held.
            dragArmed_ = false;
            button_ = visage::kMouseButtonNone;
#if defined(__linux__)
            hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
            context_.model.dragKeptPhrase();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (button_ != visage::kMouseButtonNone && e.button_id != button_ && !e.isCancelled())
            return;
        button_ = visage::kMouseButtonNone;
        dragArmed_ = false;
        if (mouseHeld_) {
            mouseHeld_ = false;
            updateHold();
        }
    }

  private:
    bool heldMode() const { return choiceOf(context_, ParamId::play) == static_cast<int>(Play::held); }

    // Cut is held while the pointer holds the phrase or a key's tap lasts (half a second).
    void updateHold() {
        const bool on = mouseHeld_ || tapLeft_ > 0.0f;
        if (on == held_)
            return;
        held_ = on;
        context_.model.setCutHeld(on);
        redraw();
    }

    bool onPhrase(float x, float y) const {
        return x >= px(kMarginX) && x <= px(kMarginX + kLaneW) && y >= px(kLaneY - 16.0f) && y <= px(kInY + kInH);
    }
    bool onKept(float x, float y) const {
        return x >= px(kKeptX) && x <= px(kKeptX + kKeptW) && y >= px(kStationLine - 4.0f) &&
               y <= px(kStationLine + 52.0f);
    }
    int stationAt(float x, float y) const {
        if (y < px(kStationLine - 4.0f) || y > px(kStationLine + 52.0f) || x < px(kMarginX) ||
            x >= px(kMarginX + kStationsW))
            return -1;
        return std::clamp(static_cast<int>((x - px(kMarginX)) / px(kStationsW / static_cast<float>(kStationCount))), 0,
                          kStationCount - 1);
    }

    std::uint64_t drawKey() {
        const auto& v = context_.model.visuals();
        Key k;
        k(static_cast<double>(forecaster(context_).key(context_)));
        k(v.cutting ? v.position
                    : -1.0)(static_cast<double>(v.status))(v.engaged ? 1.0 : 0.0)(static_cast<double>(v.gateGain))(
            held_ ? 1.0 : 0.0)(static_cast<double>(context_.focus))(context_.model.phraseKept() ? 1.0 : 0.0)(
            static_cast<double>(v.latency))(v.bpm)(hovering_ ? 1.0 : 0.0)(pointerX_)(pointerY_);
        for (const auto s : kStations)
            for (const char c : stationValue(context_, s.focus))
                k(static_cast<double>(c));
        return k.value();
    }

    void drawHeader(visage::Canvas& canvas, const PhrasePicture& picture) {
        const auto& v = context_.model.visuals();
        const auto& phrase = picture.phrase;
        const std::string name(
            choices::procedure[static_cast<std::size_t>(std::min<int>(phrase.procedure, kProcedureCount - 1))]);
        text(canvas, context_, name, px(kMarginX - 1.0f), px(10.0f), px(300.0f), px(30.0f), 21.0f, 1.0f,
             Weight::semibold);
        const float nameW = hba::kit::textWidth(context_, name, 21.0f, Weight::semibold);
        char line[160];
        std::snprintf(line, sizeof line, "%d %s  \xc2\xb7  %d A BAR  \xc2\xb7  SEED %d", std::max<int>(1, phrase.bars),
                      phrase.bars == 1 ? "BAR" : "BARS", static_cast<int>(phrase.unitsPerBar),
                      static_cast<int>(std::lround(context_.model.get(ParamId::seed))));
        caps(canvas, context_, line, px(kMarginX) + nameW + px(14.0f), px(19.0f), px(12.0f), 0.5f, 9.0f);
        // What is happening, in a few words.
        std::string status;
        switch (v.status) {
        case CutStatus::waiting:
            status = "THE HOST IS STOPPED  \xc2\xb7  THE FIRST PHRASE, AS IT WILL CUT";
            break;
        case CutStatus::barTooLong:
            status = "A BAR LASTS LONGER THAN 8 S: PASSING THROUGH";
            break;
        case CutStatus::starting:
            status = "STARTING ON THE NEXT UNIT";
            break;
        case CutStatus::released:
            status = "HOLD THE PHRASE (OR A MIDI NOTE) TO CUT";
            break;
        case CutStatus::error:
            status = "STOPPED: THE INPUT COULD NOT BE READ";
            break;
        case CutStatus::cutting: {
            const auto cut = cutAt(phrase, v.position);
            if (cut) {
                const auto& c = phrase.cuts[static_cast<std::size_t>(*cut)];
                const auto& b = phrase.blocks[std::min<std::size_t>(c.block, kMaxPhraseBlocks - 1)];
                status = blockLabel(phrase, c.block);
                if (b.cutCount > 1)
                    status += "  \xc2\xb7  " + std::to_string(c.repeat + 1) + " OF " + std::to_string(b.cutCount);
            } else {
                status = "CUTTING";
            }
            break;
        }
        }
        for (auto& ch : status)
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        caps(canvas, context_, status, px(kMarginX), px(44.0f), px(12.0f),
             v.status == CutStatus::cutting ? 0.8f : 0.45f, 9.0f, visage::Font::kLeft, px(700.0f),
             v.status == CutStatus::cutting ? context_.theme.accent : hba::kit::kInk);
    }

    void drawHold(visage::Canvas& canvas, const PhraseLayout& L) {
        const auto& v = context_.model.visuals();
        const float g = held_ || v.engaged ? 1.0f : 0.0f;
        canvas.setColor(context_.theme.accentA(0.05f + 0.10f * g * std::max(0.3f, v.gateGain)));
        const float one = std::max(1.0f, px(1.0f));
        canvas.rectangle(L.x, L.y - px(16.0f), L.w, one);
        canvas.rectangle(L.x, L.inY + L.inH + px(4.0f), L.w, one);
        caps(canvas, context_,
             held_ || v.engaged ? (flagOf(context_, ParamId::latch) ? "LATCHED" : "HELD") : "HOLD TO CUT",
             L.x + L.w - px(200.0f), L.inY + L.inH + px(7.0f), px(12.0f), held_ || v.engaged ? 0.9f : 0.4f, 8.5f,
             visage::Font::kRight, px(200.0f), held_ || v.engaged ? context_.theme.accent : hba::kit::kInk);
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float y = px(kStationLine);
        hline(canvas, px(kMarginX), y, px(kStationsW), 1.0f, t.inkA(0.08f));
        const float colW = px(kStationsW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float g = glow_[static_cast<std::size_t>(i)].value;
            const float x = px(kMarginX) + colW * static_cast<float>(i);
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(x + px(10.0f), y - px(1.0f), colW - px(20.0f), px(2.0f));
            }
            text(canvas, context_, st.name, x + px(10.0f), y + px(8.0f), colW - px(14.0f), px(16.0f), 11.5f,
                 on ? 0.98f : lerp(0.58f, 0.88f, g), on ? Weight::semibold : Weight::medium);
            text(canvas, context_, stationValue(context_, st.focus), x + px(10.0f), y + px(26.0f), colW - px(14.0f),
                 px(14.0f), 9.5f, on ? 0.72f : 0.4f);
        }
    }

    void drawKept(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const bool kept = context_.model.phraseKept();
        const float x = px(kKeptX), y = px(kStationLine);
        hline(canvas, x, y, px(kKeptW), 1.0f, t.inkA(0.08f));
        text(canvas, context_, "Last phrase", x, y + px(8.0f), px(kKeptW), px(16.0f), 11.5f, kept ? 0.88f : 0.4f,
             Weight::medium, visage::Font::kRight);
        caps(canvas, context_, kept ? "DRAG OUT AS WAV \xe2\x86\x97" : "NOT YET CUT", x, y + px(27.0f), px(12.0f),
             kept ? 0.6f : 0.3f, 8.5f, visage::Font::kRight, px(kKeptW), kept ? t.accent : hba::kit::kInk);
    }

    hba::kit::SourceStrip* sources_ = nullptr;
    Hotspot *cut_ = nullptr, *kept_ = nullptr;
    std::vector<Hotspot*> stations_;
    std::array<Smooth, kStationCount> glow_{};
    int hoverStation_ = -1;
    bool hovering_ = false, mouseHeld_ = false;
    float pointerX_ = 0.0f, pointerY_ = 0.0f;
    bool held_ = false, dragArmed_ = false;
    float tapLeft_ = 0.0f, downX_ = 0.0f, downY_ = 0.0f;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    std::uint64_t key_ = 0;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace lc::ui
