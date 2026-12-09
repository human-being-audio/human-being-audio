// The stage: Tract Form's picture of its sound. The voice is phase-locked to the note, so its waveform
// stands still and can be drawn large: two periods of the output in Tract Form's light, the growl
// behind it, the locked sub sine beneath. Grab it to play it: sideways moves Morph (the talk), up and
// down moves Drive (the growl). Underneath, the signal path as stations, each with a small live
// picture of what it is doing; each opens its page.
#include "graph_curves.h"
#include "panels.h"

#include "tf/feel.h"
#include "tf/vocal_tract_law.h"

#include <hba/core/note_name.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>
#include <hba/kit/pads.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace tf::ui {

namespace {

// The waveform window and the station line, in design pixels within the stage.
constexpr float kWaveX = 150.0f, kWaveY = 58.0f, kWaveW = 980.0f, kWaveH = 206.0f;
constexpr float kBandsY = 274.0f, kMiniY = 292.0f, kMiniH = 40.0f, kStationLine = 346.0f;

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string percentOf(const Context& ctx, ParamId id) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(ctx.model.get(id) * 100.0f)));
    return buf;
}

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{{"Play", Focus::play},
                                                        {"Voices", Focus::voices},
                                                        {"Tract", Focus::tract},
                                                        {"Fold", Focus::fold},
                                                        {"Filter", Focus::filter},
                                                        {"Sculpt", Focus::sculpt},
                                                        {"Sub", Focus::sub},
                                                        {"Output", Focus::output}}};

// What each station is doing, in a few words.
std::string stationValue(Context& ctx, Focus f) {
    switch (f) {
    case Focus::play:
        return choiceOf(ctx, ParamId::playMode) + "  " +
               ctx.model.format(ParamId::glide, ctx.model.get(ParamId::glide));
    case Focus::voices: {
        const std::string a = choiceOf(ctx, ParamId::aModel), b = choiceOf(ctx, ParamId::bModel);
        const std::string stack = choiceOf(ctx, ParamId::stack);
        return (a == b ? a : a + " + " + b) + (stack == "1" ? std::string() : "  \xc3\x97" + stack);
    }
    case Focus::tract: {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%s  %d/%d", choiceOf(ctx, ParamId::tractMode).c_str(),
                      static_cast<int>(std::lround(ctx.model.get(ParamId::morphX) * 100.0f)),
                      static_cast<int>(std::lround(ctx.model.get(ParamId::morphY) * 100.0f)));
        return buf;
    }
    case Focus::fold:
        return choiceOf(ctx, ParamId::foldType) + "  " + percentOf(ctx, ParamId::drive);
    case Focus::filter: {
        const int f2 = static_cast<int>(std::lround(ctx.model.get(ParamId::filter2Type)));
        const std::string f1 = choiceOf(ctx, ParamId::filterType);
        if (f2 > 0)
            return f1 + " + " + choiceOf(ctx, ParamId::filter2Type);
        return f1 + "  " + ctx.model.format(ParamId::cutoff, ctx.model.get(ParamId::cutoff));
    }
    case Focus::sculpt: {
        const float ch = ctx.model.get(ParamId::chorus);
        if (ch > 0.02f && std::abs(ctx.model.get(ParamId::sculptDepth)) < 0.02f)
            return "Dim  " + percentOf(ctx, ParamId::chorus);
        return choiceOf(ctx, ParamId::sculptMode) + "  \xc3\x97" + choiceOf(ctx, ParamId::sculptCount);
    }
    case Focus::sub:
        return percentOf(ctx, ParamId::subLevel) + (ctx.model.get(ParamId::subFuse) > 0.02f ? "  Split" : "  Fused");
    case Focus::output:
        return ctx.model.format(ParamId::ceiling, ctx.model.get(ParamId::ceiling));
    default:
        return {};
    }
}

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::mod5), static_cast<int>(ModSource::mod6),
                                    static_cast<int>(ModSource::filterEnv), static_cast<int>(ModSource::padX),
                                    static_cast<int>(ModSource::padY), static_cast<int>(ModSource::velocity),
                                    static_cast<int>(ModSource::note), static_cast<int>(ModSource::wheel),
                                    static_cast<int>(ModSource::pressure), static_cast<int>(ModSource::slide),
                                    static_cast<int>(ModSource::random), hba::kit::kNoSource})),
          pad_(add<hba::kit::DragPad>(
              ctx, [] { return std::optional<int>(static_cast<int>(ParamId::morphX)); },
              [] { return std::optional<int>(static_cast<int>(ParamId::morphY)); }, 1.0f, 1.0f)) {
        setName("Stage");
        stations_.fill(Smooth{});
    }

    void resized() override {
        sources_.setBounds(px(396.0f), px(14.0f), px(844.0f), px(26.0f));
        pad_.setBounds(px(kWaveX), px(kWaveY), px(kWaveW), px(kWaveH));
    }

    void tick() override {
        const auto& v = context_.model.visuals();
        bool moving = false;
        for (std::size_t i = 0; i < stations_.size(); ++i) {
            stations_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = stations_[i].step(context_.dt, 0.05f) || moving;
        }
        // Repaint while it sounds (the picture moves), once more as it stops, and when anything it
        // shows has changed.
        float key = static_cast<float>(context_.focus) * 7.0f + static_cast<float>(v.note) * 3.1f +
                    (context_.dragSource != hba::kit::kNoSource ? 0.5f : 0.0f);
        for (ParamId id : {ParamId::playMode,      ParamId::glide,       ParamId::aModel,         ParamId::bModel,
                           ParamId::stack,         ParamId::morphX,      ParamId::morphY,         ParamId::oscBalance,
                           ParamId::foldType,      ParamId::drive,       ParamId::filterType,     ParamId::sculptMode,
                           ParamId::sculptCount,   ParamId::subLevel,    ParamId::subFuse,        ParamId::subOctave,
                           ParamId::ceiling,       ParamId::ampAttack,   ParamId::ampDecay,       ParamId::ampSustain,
                           ParamId::ampRelease,    ParamId::fEnvAttack,  ParamId::fEnvDecay,      ParamId::fEnvSustain,
                           ParamId::fEnvRelease,   ParamId::fEnvCutoff,  ParamId::fEnvTract,      ParamId::aShape,
                           ParamId::aPhase,        ParamId::bShape,      ParamId::bPhase,         ParamId::aPm,
                           ParamId::bPm,           ParamId::coupling,    ParamId::tractShift,     ParamId::tractQ,
                           ParamId::asym,          ParamId::cutoff,      ParamId::filterKeytrack, ParamId::filterRes,
                           ParamId::sculpt,        ParamId::sculptDepth, ParamId::sculptSpread,   ParamId::sculptRes,
                           ParamId::chorus,        ParamId::chorusRate,  ParamId::subWarmth,      ParamId::fit,
                           ParamId::growlLevel,    ParamId::subSplit,    ParamId::xover,          ParamId::sideGain,
                           ParamId::midGain,       ParamId::aRatio,      ParamId::bRatio,         ParamId::tract,
                           ParamId::filterDrive,   ParamId::width,       ParamId::quality,        ParamId::reeseCross,
                           ParamId::crossFm,       ParamId::drift,       ParamId::unvoiced,       ParamId::tractMode,
                           ParamId::vowelA,        ParamId::vowelB,      ParamId::filterRouting,  ParamId::filter2Type,
                           ParamId::filter2Cutoff, ParamId::filter2Res,  ParamId::filterMix,      ParamId::air,
                           ParamId::glideCurve})
            key += context_.model.get(id) * (static_cast<float>(id) + 1.0f);
        // The filter, the bank and the tract are drawn at the rate the engine runs, for the note it plays.
        key += v.hz * 0.017f + static_cast<float>(v.sampleRate) * 1.0e-4f + static_cast<float>(v.oversampling) * 0.37f;
        if (moving || v.gate || wasSounding_ || key != key_)
            redraw();
        wasSounding_ = v.gate;
        key_ = key;
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        auto& v = context_.model.visuals();

        // Ambient stage light centered softly behind the Hero X/Y Vocal Field.
        canvas.setColor(visage::Brush::radial(visage::Gradient(t.accentA(0.08f), t.accentA(0.0f)),
                                              {px(kWaveX + kWaveW * 0.5f), px(kWaveY + kWaveH * 0.5f)},
                                              px(kWaveW * 0.62f), px(kWaveH * 1.15f)));
        canvas.rectangle(0.0f, 0.0f, width(), height());

        drawReadout(canvas, v);
        caps(canvas, context_, "Motion", px(330.0f), px(21.0f), px(12.0f), 0.42f);
        drawTractSilhouette(canvas, v);
        drawWave(canvas, v);
        drawBands(canvas, v);
        drawPuck(canvas);
        drawMinis(canvas);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const bool readout = onReadout(e.position.x, e.position.y);
        const int at = stationAt(e.position.x, e.position.y);
        const bool pointing = readout || at >= 0;
        if (pointing != (overReadout_ || hover_ >= 0))
            setCursorStyle(pointing ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        overReadout_ = readout;
        if (at != hover_) {
            hover_ = at;
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        overReadout_ = false;
        setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }

    ~Stage() override { stopAudition(); }

    void mouseDown(const visage::MouseEvent& e) override {
        if (onReadout(e.position.x, e.position.y) && !e.shouldTriggerPopup()) {
            auditioning_ = true; // held, the note readout plays the patch
            context_.model.setAudition(true);
            return;
        }
        const int at = stationAt(e.position.x, e.position.y);
        if (at >= 0)
            context_.setFocus(kStations[static_cast<std::size_t>(at)].focus);
    }

    void mouseUp(const visage::MouseEvent&) override { stopAudition(); }

  private:
    bool onReadout(float x, float y) const { return x >= px(56.0f) && x < px(300.0f) && y < px(46.0f); }
    void stopAudition() {
        if (!auditioning_)
            return;
        auditioning_ = false;
        context_.model.setAudition(false);
    }

    float stationX(int i) const {
        return px(kWaveX + kWaveW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }

    int stationAt(float x, float y) const {
        if (y < px(kMiniY - 4.0f)) // a station's picture opens it too
            return -1;
        const float half = px(kWaveW / static_cast<float>(kStationCount) * 0.5f);
        for (int i = 0; i < kStationCount; ++i) {
            if (std::abs(x - stationX(i)) < half)
                return i;
        }
        return -1;
    }

    void drawReadout(visage::Canvas& canvas, const Visuals& v) {
        caps(canvas, context_, "Note", px(60.0f), px(21.0f), px(12.0f), 0.42f);
        if (v.note < 0 || v.hz <= 0.0f) {
            text(canvas, context_, "\xe2\x80\x94", px(104.0f), px(15.0f), px(36.0f), px(24.0f), 15.0f, 0.4f);
        } else {
            const std::string note = hba::core::midiNoteName(v.note, false);
            const float w =
                tabular(canvas, context_, note, px(104.0f), px(15.0f), px(24.0f), 15.0f, 0.95f, Weight::medium);
            char hz[24];
            std::snprintf(hz, sizeof hz, "%.1f Hz", static_cast<double>(v.hz));
            tabular(canvas, context_, hz, px(104.0f) + w + px(8.0f), px(17.0f), px(22.0f), 11.0f, 0.5f);
        }
        // Subtle live X/Y coordinate readout beside Note.
        auto& m = context_.model;
        const float mx = m.sounding() ? m.effective(ParamId::morphX) : m.get(ParamId::morphX);
        const float my = m.sounding() ? m.effective(ParamId::morphY) : m.get(ParamId::morphY);
        char xy[32];
        std::snprintf(xy, sizeof xy, "X %d  Y %d", static_cast<int>(std::lround(std::clamp(mx, 0.0f, 1.0f) * 100.0f)),
                      static_cast<int>(std::lround(std::clamp(my, 0.0f, 1.0f) * 100.0f)));
        tabular(canvas, context_, xy, px(228.0f), px(17.0f), px(22.0f), 10.5f, 0.46f);
    }

    // Live 10-section physical vocal-tract tube silhouette + four vowel-field corner anchors behind the wave.
    void drawTractSilhouette(visage::Canvas& canvas, const Visuals& v) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const float x0 = px(kWaveX), y0 = px(kWaveY), w = px(kWaveW), h = px(kWaveH);
        const float mid = y0 + h * 0.5f;
        const float mx = std::clamp(v.gate ? m.effective(ParamId::morphX) : m.get(ParamId::morphX), 0.0f, 1.0f);
        const float my = std::clamp(v.gate ? m.effective(ParamId::morphY) : m.get(ParamId::morphY), 0.0f, 1.0f);
        const float tractAmt = std::clamp(v.gate ? m.effective(ParamId::tract) : m.get(ParamId::tract), 0.0f, 1.0f);
        const float presence = (0.30f + 0.70f * tractAmt) * (v.gate ? 1.0f : 0.62f);

        const int va = std::clamp(static_cast<int>(std::lround(m.get(ParamId::vowelA))), 0, 5);
        const int vb = std::clamp(static_cast<int>(std::lround(m.get(ParamId::vowelB))), 0, 5);
        const auto areas = tubeAreasAt(static_cast<double>(mx), static_cast<double>(my), va, vb);
        constexpr int kSamples = 72;
        const auto radiusAt = [&](float u) {
            const float pos = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(kTubeSections - 1);
            const int i0 = std::min(static_cast<int>(std::floor(pos)), static_cast<int>(kTubeSections) - 2);
            const float f = pos - static_cast<float>(i0);
            const float sf = 0.5f - 0.5f * std::cos(3.14159265f * f); // smooth cosine profile between sections
            const float a = static_cast<float>(areas[static_cast<std::size_t>(i0)] * (1.0 - sf) +
                                               areas[static_cast<std::size_t>(i0 + 1)] * sf);
            // sqrt(area) maps physical cross-section area to anatomical tube half-width.
            return std::clamp(std::sqrt(std::max(a, 0.25f)) / 3.45f, 0.12f, 0.92f) * (h * 0.44f);
        };

        visage::Path topWall, botWall, body;
        for (int i = 0; i < kSamples; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kSamples - 1);
            const float x = x0 + w * u;
            const float r = radiusAt(u);
            if (i == 0) {
                topWall.moveTo(x, mid - r);
                botWall.moveTo(x, mid + r);
                body.moveTo(x, mid - r);
            } else {
                topWall.lineTo(x, mid - r);
                botWall.lineTo(x, mid + r);
                body.lineTo(x, mid - r);
            }
        }
        for (int i = kSamples - 1; i >= 0; --i) {
            const float u = static_cast<float>(i) / static_cast<float>(kSamples - 1);
            body.lineTo(x0 + w * u, mid + radiusAt(u));
        }
        body.close();

        // Translucent cavity fill + delicate upper/lower acoustic wall contours.
        canvas.setColor(visage::Brush::linear(
            visage::Gradient(t.accentA(0.065f * presence), t.accentA(0.015f * presence)), {0.0f, y0}, {0.0f, y0 + h}));
        canvas.fill(body, 0.0f, 0.0f, width(), height());
        canvas.setColor(t.accentA(0.18f * presence));
        canvas.stroke(topWall, 0.0f, 0.0f, width(), height(), px(1.1f));
        canvas.stroke(botWall, 0.0f, 0.0f, width(), height(), px(1.1f));

        // Four subtle vowel-field corner anchors that gently brighten as the puck approaches them.
        const auto cornerAlpha = [&](float cx, float cy) {
            const float d = std::hypot(mx - cx, my - cy);
            return 0.22f + 0.36f * std::clamp(1.0f - d * 1.15f, 0.0f, 1.0f);
        };
        constexpr std::array<const char*, 6> kVowelTags{"AH", "AE", "EH", "EE", "OH", "OO"};
        const std::string tagA = kVowelTags[static_cast<std::size_t>(va)];
        const std::string tagB = kVowelTags[static_cast<std::size_t>(vb)];
        const float padIn = px(12.0f), labelW = px(108.0f), labelH = px(12.0f);
        caps(canvas, context_, tagA + " \xc2\xb7 OPEN", x0 + padIn, y0 + px(8.0f), labelH, cornerAlpha(0.0f, 1.0f),
             8.5f, visage::Font::kLeft, labelW);
        caps(canvas, context_, tagB + " \xc2\xb7 OPEN", x0 + w - padIn - labelW, y0 + px(8.0f), labelH,
             cornerAlpha(1.0f, 1.0f), 8.5f, visage::Font::kRight, labelW);
        caps(canvas, context_, tagA + " \xc2\xb7 CLOSED", x0 + padIn, y0 + h - px(18.0f), labelH,
             cornerAlpha(0.0f, 0.0f), 8.5f, visage::Font::kLeft, labelW);
        caps(canvas, context_, tagB + " \xc2\xb7 CLOSED", x0 + w - padIn - labelW, y0 + h - px(18.0f), labelH,
             cornerAlpha(1.0f, 0.0f), 8.5f, visage::Font::kRight, labelW);
    }

    // Two periods of the voice, phase-locked to the note.
    void drawWave(visage::Canvas& canvas, const Visuals& v) {
        const auto& t = context_.theme;
        const float x0 = px(kWaveX), y0 = px(kWaveY), w = px(kWaveW), h = px(kWaveH);
        const float mid = y0 + h * 0.5f, amp = h * 0.46f;
        const float line = std::max(1.0f, px(0.8f));
        hline(canvas, x0, mid, w, line, t.inkA(0.1f));
        for (float level : {-1.0f, 1.0f})
            hline(canvas, x0, mid - level * amp, w, line, t.inkA(0.04f));
        for (int k = 1; k < 8; ++k)
            vline(canvas, x0 + w * static_cast<float>(k) / 8.0f, y0, h, line, t.inkA(k == 4 ? 0.09f : 0.035f));

        const float presence = v.gate ? 1.0f : 0.38f; // the last note, held, when nothing plays
        const auto path = [&](const auto& points) {
            visage::Path p;
            const auto n = points.size();
            for (std::size_t i = 0; i < n; ++i) {
                const float x = x0 + w * static_cast<float>(i) / static_cast<float>(n - 1);
                const float y = mid - std::clamp(points[i], -1.1f, 1.1f) * amp;
                if (i == 0)
                    p.moveTo(x, y);
                else
                    p.lineTo(x, y);
            }
            return p;
        };
        const visage::Path sub = path(v.scopeSub), growl = path(v.scopeGrowl), out = path(v.scopeOut);
        canvas.setColor(t.inkA(0.3f * presence));
        canvas.stroke(sub, 0.0f, 0.0f, width(), height(), px(1.0f));
        canvas.setColor(t.accentA(0.28f * presence));
        canvas.stroke(growl, 0.0f, 0.0f, width(), height(), px(1.1f));

        // The output, lit: a fill down to the centre line, a wide soft glow, and a hot core.
        visage::Path fill = out;
        fill.lineTo(x0 + w, mid);
        fill.lineTo(x0, mid);
        fill.close();
        canvas.setColor(visage::Brush::linear(visage::Gradient(t.accentA(0.12f * presence), t.accentA(0.0f)),
                                              {0.0f, y0}, {0.0f, mid}));
        canvas.fill(fill, 0.0f, 0.0f, width(), height());
        canvas.setColor(t.accentA(0.07f * presence));
        canvas.stroke(out, 0.0f, 0.0f, width(), height(), px(9.0f));
        canvas.setColor(t.accentA(0.2f * presence));
        canvas.stroke(out, 0.0f, 0.0f, width(), height(), px(3.6f));
        canvas.setColor(hba::ui::colour::withAlpha(hba::ui::colour::lerpArgb(t.accent, t.ink, 0.45f), presence));
        canvas.stroke(out, 0.0f, 0.0f, width(), height(), px(1.6f));
    }

    // The output's spectrum as a line of light under the waveform.
    void drawBands(visage::Canvas& canvas, const Visuals& v) {
        const auto& t = context_.theme;
        const float x0 = px(kWaveX), w = px(kWaveW), y = px(kBandsY), bh = px(8.0f);
        const auto n = v.spectrumDb.size();
        const float bw = w / static_cast<float>(n);
        for (std::size_t i = 0; i < n; ++i) {
            const float level = std::clamp((v.spectrumDb[i] + 72.0f) / 72.0f, 0.0f, 1.0f);
            if (level <= 0.02f)
                continue;
            canvas.setColor(t.accentA(0.85f * level * level * (v.gate ? 1.0f : 0.4f)));
            canvas.rectangle(x0 + bw * static_cast<float>(i), y, std::max(1.0f, bw - px(0.6f)), bh);
        }
    }

    // Hero X/Y Vocal-Tone Field cursor: glowing spotlight halo, crisp set ring + crosshairs,
    // and live modulated cursor dot + tether when LFOs, Env 2, or Macros sweep X/Y.
    void drawPuck(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const auto place = [&](float mx, float my) {
            return std::pair{px(kWaveX) + px(kWaveW) * std::clamp(mx, 0.0f, 1.0f),
                             px(kWaveY + kWaveH) - px(kWaveH) * std::clamp(my, 0.0f, 1.0f)};
        };
        const auto [sx, sy] = place(m.get(ParamId::morphX), m.get(ParamId::morphY));
        const auto [lx, ly] = place(m.effective(ParamId::morphX), m.effective(ParamId::morphY));
        const float haloR = px(26.0f);
        const float cx = m.visuals().gate ? lx : sx;
        const float cy = m.visuals().gate ? ly : sy;
        canvas.setColor(
            visage::Brush::radial(visage::Gradient(t.accentA(0.24f), t.accentA(0.0f)), {cx, cy}, haloR, haloR));
        canvas.circle(cx - haloR, cy - haloR, 2.0f * haloR);

        const float r = px(7.0f);
        const float arm = px(13.0f);
        const float thin = std::max(1.0f, px(0.9f));
        hline(canvas, sx - arm, sy, arm - r - px(1.5f), thin, t.inkA(0.25f));
        hline(canvas, sx + r + px(1.5f), sy, arm - r - px(1.5f), thin, t.inkA(0.25f));
        vline(canvas, sx, sy - arm, arm - r - px(1.5f), thin, t.inkA(0.25f));
        vline(canvas, sx, sy + r + px(1.5f), arm - r - px(1.5f), thin, t.inkA(0.25f));

        if (std::hypot(lx - sx, ly - sy) > px(1.5f) && m.visuals().gate) {
            canvas.setColor(t.accentA(0.65f));
            canvas.segment(sx, sy, lx, ly, px(1.2f), true);
            canvas.setColor(t.accent);
            canvas.circle(lx - px(3.0f), ly - px(3.0f), px(6.0f));
        }
        canvas.setColor(t.accentA(0.25f));
        canvas.circle(sx - r, sy - r, 2.0f * r);
        canvas.setColor(t.inkA(0.88f));
        canvas.ring(sx - r, sy - r, 2.0f * r, px(1.5f));
        canvas.setColor(t.accent);
        canvas.circle(sx - px(2.0f), sy - px(2.0f), px(4.0f));
    }

    // One small picture per station, as played: the envelope, the two voices, the formants, the
    // shaper, the filter, the bank, the sub against the growl, the stereo field. GPU graph lines, so
    // eight live curves cost eight draws.
    void drawMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const bool played = m.sounding();
        const auto at = [&](ParamId id) { return played ? m.effective(id) : m.get(id); };
        const auto pick = [&](ParamId id) { return static_cast<int>(std::lround(m.get(id))); };
        const auto rate = engineRate(m.visuals().hz, m.visuals().sampleRate, m.visuals().oversampling);
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float glow = stations_[static_cast<std::size_t>(i)].value;
            const float w = px(kWaveW / static_cast<float>(kStationCount)) - px(26.0f), h = px(kMiniH);
            const float x = stationX(i) - w * 0.5f, y = px(kMiniY);
            auto& data = minis_[static_cast<std::size_t>(i)];
            auto& ghost = ghosts_[static_cast<std::size_t>(i)];
            bool withGhost = false;
            // Fills `d` from values mapped lo..hi to bottom..top.
            const auto fill = [](visage::GraphData& d, const float* values, std::size_t n, float lo, float hi) {
                if (d.numPoints() != static_cast<int>(n))
                    d.setNumPoints(static_cast<int>(n));
                for (std::size_t k = 0; k < n; ++k)
                    d[static_cast<int>(k)] = std::clamp(1.0f - (values[k] - lo) / (hi - lo), 0.02f, 0.98f);
            };
            switch (st.focus) {
            case Focus::play: {
                // Amp ADSR (bright) + Env 2 Filter/Tract ADSR (ghost).
                const auto makeEnv = [&](ParamId pa, ParamId pd, ParamId ps, ParamId pr) {
                    std::array<float, 96> env{};
                    const float a = 0.04f + 0.22f * std::sqrt(std::clamp(m.get(pa) / 2000.0f, 0.0f, 1.0f));
                    const float d = 0.04f + 0.22f * std::sqrt(std::clamp(m.get(pd) / 4000.0f, 0.0f, 1.0f));
                    const float r = 0.04f + 0.22f * std::sqrt(std::clamp(m.get(pr) / 4000.0f, 0.0f, 1.0f));
                    const float s = std::clamp(m.get(ps), 0.0f, 1.0f);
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
                    return env;
                };
                const auto amp =
                    makeEnv(ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain, ParamId::ampRelease);
                const auto fenv =
                    makeEnv(ParamId::fEnvAttack, ParamId::fEnvDecay, ParamId::fEnvSustain, ParamId::fEnvRelease);
                fill(data, amp.data(), amp.size(), -0.05f, 1.1f);
                fill(ghost, fenv.data(), fenv.size(), -0.05f, 1.1f);
                withGhost = true;
                break;
            }
            case Focus::voices: {
                const auto model = static_cast<VoiceModel>(
                    std::clamp(pick(ParamId::aModel), 0, static_cast<int>(choices::voiceModel.size()) - 1));
                const auto wave =
                    voicePeriod(model, at(ParamId::aRatio), at(ParamId::aPhase),
                                feel::pmIndex(at(ParamId::aPm), at(ParamId::coupling)), at(ParamId::aShape));
                fill(data, wave.data(), wave.size(), -1.2f, 1.2f);
                const auto bModel = static_cast<VoiceModel>(
                    std::clamp(pick(ParamId::bModel), 0, static_cast<int>(choices::voiceModel.size()) - 1));
                const auto b = voicePeriod(bModel, at(ParamId::bRatio), at(ParamId::bPhase),
                                           feel::pmIndex(at(ParamId::bPm), at(ParamId::coupling)), at(ParamId::bShape));
                fill(ghost, b.data(), b.size(), -1.2f, 1.2f);
                withGhost = true;
                break;
            }
            case Focus::tract: {
                TractSettings tract;
                tract.mode = static_cast<VocalTractMode>(
                    std::clamp(pick(ParamId::tractMode), 0, static_cast<int>(choices::tractMode.size()) - 1));
                tract.vowelA = std::clamp(pick(ParamId::vowelA), 0, 5);
                tract.vowelB = std::clamp(pick(ParamId::vowelB), 0, 5);
                tract.x = at(ParamId::morphX);
                tract.y = at(ParamId::morphY);
                tract.shift = at(ParamId::tractShift);
                tract.q = at(ParamId::tractQ);
                tract.amount = at(ParamId::tract);
                const auto curve = formantResponse(tract, rate);
                fill(data, curve.data(), curve.size(), kTractFloorDb, kTractCeilingDb);
                break;
            }
            case Focus::fold: {
                const auto type = static_cast<FoldType>(std::clamp(pick(ParamId::foldType), 0, 10));
                const auto curve = foldTransfer(type, at(ParamId::drive), at(ParamId::asym), 1.08f);
                fill(data, curve.data(), curve.size(), -1.2f, 1.2f);
                break;
            }
            case Focus::filter: {
                FilterSettings filter;
                filter.type = static_cast<FilterType>(
                    std::clamp(pick(ParamId::filterType), 0, static_cast<int>(choices::filterType.size()) - 1));
                filter.cutoff = at(ParamId::cutoff);
                filter.keytrack = at(ParamId::filterKeytrack);
                filter.resonance = at(ParamId::filterRes);
                filter.drive = at(ParamId::filterDrive);
                filter.routing = static_cast<FilterRouting>(
                    std::clamp(pick(ParamId::filterRouting), 0, static_cast<int>(choices::filterRouting.size()) - 1));
                filter.type2 = static_cast<Filter2Type>(
                    std::clamp(pick(ParamId::filter2Type), 0, static_cast<int>(choices::filter2Type.size()) - 1));
                filter.cutoff2 = at(ParamId::filter2Cutoff);
                filter.res2 = at(ParamId::filter2Res);
                filter.mix = at(ParamId::filterMix);
                const auto curve = filter.type2 != Filter2Type::off ? filterCompositeResponse(filter, rate)
                                                                    : filterResponse(filter, rate);
                fill(data, curve.data(), curve.size(), kFilterFloorDb, kFilterCeilingDb);
                break;
            }
            case Focus::sculpt: {
                SculptSettings sculpt;
                sculpt.mode = static_cast<SculptMode>(
                    std::clamp(pick(ParamId::sculptMode), 0, static_cast<int>(choices::sculptMode.size()) - 1));
                sculpt.first = at(ParamId::sculpt);
                sculpt.count = std::clamp(pick(ParamId::sculptCount), 0, 5) + 1;
                sculpt.spread = at(ParamId::sculptSpread);
                sculpt.depth = at(ParamId::sculptDepth);
                sculpt.resonance = at(ParamId::sculptRes);
                sculpt.width = at(ParamId::width);
                if (sculpt.mode == SculptMode::disperse) {
                    const auto curve = sculptDisperseMs(sculpt, rate);
                    fill(data, curve.data(), curve.size(), 0.0f, kDisperseTopMs);
                } else {
                    const auto curve = sculptResponse(sculpt, rate);
                    fill(data, curve.data(), curve.size(), -kSculptRangeDb, kSculptRangeDb);
                }
                break;
            }
            case Focus::sub: {
                // Full-range fused body (subFuse = 0) smoothly morphing into the split crossover (subFuse = 1).
                std::array<float, 96> low{}, high{};
                const float split = splitHarmonic(at(ParamId::subSplit), m.visuals().hz);
                const float sub = at(ParamId::subLevel), growl = at(ParamId::growlLevel);
                const float fuse = std::clamp(at(ParamId::subFuse), 0.0f, 1.0f);
                const bool downOct = pick(ParamId::subOctave) == static_cast<int>(SubOctave::downOct);
                for (std::size_t k = 0; k < low.size(); ++k) {
                    const float hmn =
                        0.5f * std::pow(32.0f, static_cast<float>(k) / static_cast<float>(low.size() - 1));
                    low[k] = sub * lerp(subGainAt(downOct ? hmn * 2.0f : hmn, 1.8f), subGainAt(hmn, split), fuse);
                    high[k] = growl * lerp(1.0f, growlGainAt(hmn, split), fuse);
                }
                fill(data, high.data(), high.size(), -0.05f, 1.15f);
                fill(ghost, low.data(), low.size(), -0.05f, 1.15f);
                withGhost = true;
                break;
            }
            case Focus::output: {
                // The side's level over frequency: nothing below the crossover, then up to its gain.
                std::array<float, 96> side{}, mid{};
                const float xover = at(ParamId::xover), sideGain = at(ParamId::sideGain);
                for (std::size_t k = 0; k < side.size(); ++k) {
                    const float f =
                        20.0f * std::pow(1000.0f, static_cast<float>(k) / static_cast<float>(side.size() - 1));
                    side[k] = sideGain + 20.0f * std::log10(std::max(sideGainAt(f, xover), 1.0e-6f));
                    mid[k] = at(ParamId::midGain);
                }
                fill(data, side.data(), side.size(), -24.0f, 12.0f);
                fill(ghost, mid.data(), mid.size(), -24.0f, 12.0f);
                withGhost = true;
                break;
            }
            default:
                continue;
            }
            const float bright = on ? 1.0f : lerp(0.55f, 0.85f, glow);
            if (withGhost) {
                canvas.setColor(t.inkA(0.32f * bright));
                canvas.graphLine(ghost, x, y, w, h, px(1.0f));
            }
            canvas.setColor(t.accentA(0.12f * bright));
            canvas.graphLine(data, x, y, w, h, px(4.0f));
            canvas.setColor(on ? hba::ui::colour::lerpArgb(t.accent, t.ink, 0.35f) : t.accentA(0.8f * bright));
            canvas.graphLine(data, x, y, w, h, px(on ? 1.5f : 1.2f));
        }
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float line = std::max(1.0f, px(0.8f));
        hline(canvas, px(kWaveX), px(kStationLine), px(kWaveW), line, t.inkA(0.14f));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float glow = stations_[static_cast<std::size_t>(i)].value;
            const float x = stationX(i), cw = px(kWaveW / static_cast<float>(kStationCount));
            if (on) {
                canvas.setColor(t.ink);
                canvas.rectangle(x - px(14.0f), px(kStationLine) - px(2.0f), px(28.0f), px(4.0f));
            } else {
                vline(canvas, x, px(kStationLine) - px(4.0f), px(8.0f), line, t.inkA(0.35f + 0.4f * glow));
            }
            caps(canvas, context_, st.name, x - cw * 0.5f, px(kStationLine + 10.0f), px(12.0f),
                 on ? 0.95f : lerp(0.5f, 0.85f, glow), 9.5f, visage::Font::kCenter, cw);
            text(canvas, context_, stationValue(context_, st.focus), x - cw * 0.5f, px(kStationLine + 25.0f), cw,
                 px(16.0f), 11.0f, on ? 0.75f : lerp(0.42f, 0.7f, glow), Weight::regular, visage::Font::kCenter);
        }
    }

    hba::kit::SourceStrip& sources_;
    hba::kit::DragPad& pad_;
    std::array<Smooth, kStationCount> stations_{};
    std::array<visage::GraphData, kStationCount> minis_{}, ghosts_{};
    int hover_ = -1;
    float key_ = -1.0f;
    bool wasSounding_ = false, auditioning_ = false, overReadout_ = false;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace tf::ui
