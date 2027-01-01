// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The stage: the harmonic field, whose three ribbons set each band's beats and gain and whose partials set Shear and
// Split, over the stations that open the deck's pages and the modulation sources. A narrow window keeps the stations'
// tabs and the sources, and the Clocks page's picture is the ribbons.
#include "panels.h"

#include "hx/filter_law.h"
#include "hx/shaper_law.h"
#include "hx/spectrum.h"

#include <hba/kit/controls.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/narrow.h>
#include <hba/kit/station_tabs.h>
#include <hba/kit/touch.h>
#include <hba/ui/controls.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hx::ui {

namespace {

using TouchChip = hba::kit::TouchAudition::Chip;

using hba::ui::TouchRouter;
using hba::ui::colour::lerpArgb;
using hba::ui::colour::withAlpha;
using Id = ParamId;

// A chip with nothing to hold for: a slow tap still presses it.
class PlainChip final : public hba::kit::Hotspot, public hba::ui::KeepsToRow, public hba::ui::HasNoMenu {
  public:
    using Hotspot::Hotspot;
};

class HarmonicField final : public visage::Frame, public Live, public hba::ui::TakesFingers {
  public:
    explicit HarmonicField(Context& ctx)
        : ctx_(ctx), touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = 4, .chord = 0},
                            [this](bool on, int chord) { ctx_.model.setTouchPlay(on, root_, chord); }) {
        ctx_.live.push_back(this);
        setName("Harmonic clocks");
        for (int ci = 0; ci < static_cast<int>(chips_.size()); ++ci) {
            auto spot = makeChip(
                ci == playChip,
                [this, ci]() -> std::string {
                    if (ci == playChip)
                        return std::string("Touch Play, ") + (touch_.enabled() ? "on, " : "off, ") +
                               chordNames[static_cast<std::size_t>(touch_.chord())];
                    if (ci == holdChip)
                        return touch_.held() ? "Hold audition chord, on" : "Hold audition chord, off";
                    if (ci == pitchChip)
                        return "Audition root " + hba::core::midiNoteName(root_);
                    if (ci == chordChip)
                        return std::string("Audition chord, ") + chordNames[static_cast<std::size_t>(touch_.chord())];
                    if (ci == barsChip)
                        return "Export length, " + lengthLabel();
                    return ctx_.model.bounceState() == BounceState::failed ? "WAV failed. Retry bounce"
                                                                           : "Bounce and drag WAV stem";
                },
                [this, ci]() { activateChip(ci); });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(ci)] = std::move(spot);
        }
    }

    ~HarmonicField() override {
        for (int part = 0; part < kParts; ++part)
            letGo(part);
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        layoutChips();
        for (std::size_t i = 0; i < chipSpots_.size(); ++i) {
            const auto& c = chips_[i];
            chipSpots_[i]->setVisible(c.w > 0.0f);
            chipSpots_[i]->setBounds(c.x, c.y, c.w, c.h);
        }
    }

    // The least the ribbons need in a narrow window: the chips' row and a finger for each.
    float narrowLeast() const { return kChipsRow + px(4 + 6) + 3.0f * TouchRouter::kTarget; }
    // Where the stage's tapes stand under the partials, in the field.
    visage::Bounds tapes() const {
        const float tall = ctx_.touchPx(46);
        return {partialX(0), height() - px(6) - tall, px(partialsW()), tall};
    }

    void tick() override {
        touch_.sync();
        updateSelection();
        const auto& snap = ctx_.model.visuals();
        Key k;
        k.add(ctx_.model.wiredKey());
        for (int i = static_cast<int>(Id::oscAShape); i <= static_cast<int>(Id::highGain); ++i)
            k.add(ctx_.model.get(static_cast<Id>(i)));
        k.add(ctx_.model.get(Id::focus));
        k.add(ctx_.model.get(Id::voiceMode));
        k.add(static_cast<float>(hover_));
        k.add(static_cast<float>(probe_));
        k.add(static_cast<float>(lastHeld_));
        k.add(snap.active ? 1.f : 0.f);
        k.add(ctx_.model.get(ParamId::touchPlay));
        k.add(static_cast<float>(ctx_.model.bounceState()));
        k.add(static_cast<float>(hoverChip_));
        k.add(touch_.held() ? 1.0f : 0.0f);
        k.add(static_cast<float>(touch_.chord()));
        k.add(static_cast<float>(root_));
        k.add(static_cast<float>(bars_));
        const float keyNow = k.asFloat();
        if (keyNow != drawnKey_ || snap.active) {
            drawnKey_ = keyNow;
            for (auto& spot : chipSpots_)
                if (spot)
                    spot->sync();
            redraw();
        }
    }

    float px(float size) const { return ctx_.px(size); }
    // With fingers the stage is shorter: the legend goes before a ribbon is lower than a finger, and the partials give
    // the tapes under them their room. In a narrow window the chips have a finger's row to themselves.
    static constexpr float kChipsRow = TouchRouter::kSquare;
    float ribbonsTop() const {
        if (!ctx_.narrow)
            return px(38);
        return chipsBeside() ? px(4) : kChipsRow + px(4);
    }
    // On a phone on its side the row would leave the ribbons less than a finger each, so the chips stand beside them.
    bool chipsBeside() const { return ctx_.narrow && height() < narrowLeast() && width() >= px(480); }
    float chipsLeft() const { return width() - px(2 * 92 + 5 + 8); }
    bool legend() const { return !ctx_.touch || height() - ribbonsTop() - px(30) >= 3.0f * TouchRouter::kTarget; }
    float laneHeight() const {
        if (!ctx_.touch)
            return (height() - px(68)) / 3;
        return (height() - ribbonsTop() - px(legend() ? 30.f : 6.f)) / 3;
    }
    float laneTop(std::size_t band) const { return ribbonsTop() + static_cast<float>(band) * laneHeight(); }
    // With fingers, wide enough for the names of the four tapes under them at any scale.
    float partialsW() const { return ctx_.touch ? std::max(400.f, 272.f / ctx_.scale) : 310.f; }
    // The partials start under the chips, which have a finger's height however small the design is drawn.
    float chipsMiddle() const { return ctx_.touch ? std::max(px(19.f), .5f * TouchRouter::kSquare) : px(17.f); }
    float partialsTop() const {
        return ctx_.touch ? std::max(px(38.f), chipsMiddle() + .5f * TouchRouter::kSquare) : px(38.f);
    }
    bool chipsLow() const { return !ctx_.narrow && partialsTop() > px(39.f); }
    float fieldEnd() const {
        if (ctx_.narrow)
            return chipsBeside() ? chipsLeft() - px(4) : width();
        return width() - px(partialsW() + 40.f);
    }
    float partialsEnd() const { return ctx_.touch ? tapes().y() - px(6) : px(225); }
    // Where the ribbons' curves start, right of their words.
    float curvesX() const { return px(ctx_.narrow ? 124.f : 158.f); }
    int at(float x, float y) const {
        if (y < ribbonsTop() || y >= ribbonsTop() + 3.0f * laneHeight())
            return -1;
        if (x >= fieldEnd())
            return y >= partialsTop() && y < partialsEnd() ? kPartials : -1;
        return std::clamp(static_cast<int>((y - ribbonsTop()) / laneHeight()), 0, 2);
    }
    static Id horizontal(int part) { return part == kPartials ? Id::shear : kRateIds[static_cast<std::size_t>(part)]; }
    static Id vertical(int part) { return part == kPartials ? Id::split : kGainIds[static_cast<std::size_t>(part)]; }

    // The outside threads show the magnitude. The inner threads project the
    // complex pair onto two fans of axes, so their crossings follow the phase.
    struct Mesh {
        static constexpr int points = 513;
        static constexpr std::size_t strands = 9;
        int rate = -1;
        float span = 0, shear = 0, split = 0;
        std::array<visage::GraphData, 2 * strands + 2> lines{};

        void update(int beats, float bend, float share, float depth) {
            if (rate == beats && shear == bend && split == share && span == depth)
                return;
            rate = beats;
            shear = bend;
            split = share;
            span = depth;
            std::array<ClockPair, points> pairs{};
            for (auto& line : lines)
                if (line.numPoints() != points)
                    line.setNumPoints(points);
            for (int i = 0; i < points; ++i) {
                const auto pair = clockPair(beatPhase(double(i) / (points - 1), rate, shear), split);
                pairs[static_cast<std::size_t>(i)] = pair;
                const float extent = .5f * span * static_cast<float>(pair.magnitude());
                lines[0][i] = .5f - extent;
                lines[1][i] = .5f + extent;
            }
            for (std::size_t j = 0; j < strands; ++j) {
                const double angle = hba::dsp::kPi * (.045 + .63 * static_cast<double>(j) / (strands - 1));
                const double x = std::cos(angle), y = std::sin(angle);
                for (int i = 0; i < points; ++i) {
                    const auto pair = pairs[static_cast<std::size_t>(i)];
                    const float v = .5f * span * static_cast<float>(pair.real * x + pair.imag * y);
                    lines[2 + 2 * j][i] = .5f - v;
                    lines[3 + 2 * j][i] = .5f + v;
                }
            }
        }
    };

    void drawBand(visage::Canvas& c, std::size_t band, const Params& p, const TelemetrySnapshot& snap) {
        const auto& t = ctx_.theme;
        const auto colour = bandInk(band);
        const float y = laneTop(band), h = laneHeight(), cy = y + h * 0.5f;
        const bool hot = lastHeld_ >= 0 ? holds_[band].finger >= 0 : hover_ == static_cast<int>(band);
        const auto rate = static_cast<int>(std::round(p[kRateIds[band]]));
        const float gain = p[kGainIds[band]];
        const float share = p[Id::split];
        const float x0 = curvesX(), w = fieldEnd() - x0 - px(ctx_.narrow ? 10.f : 22.f);
        const float words = px(ctx_.narrow ? 10.f : 16.f), numbers = ctx_.narrow ? 56.f : 74.f;
        if (hot) {
            c.setColor(withAlpha(colour, .052f));
            c.roundedRectangle(px(5), y, fieldEnd() - px(10), h, px(5));
        }
        constexpr std::array labels{"LOW", "MID", "HIGH"};
        constexpr std::array hints{"3 – 7", "8 – 20", "21 – 128"};
        const bool low = h < px(54); // a ribbon no taller than a finger: its words closer, clear of the next one's
        caps(c, ctx_, labels[band], words, cy - px(low ? 15.f : 18.f), px(13), .92f, 10, visage::Font::kLeft, 0,
             colour);
        text(c, ctx_, hints[band], words, cy + px(low ? 0.f : 2.f), px(56), px(16), 11, .60f);
        tabular(c, ctx_, std::to_string(rate), px(numbers), cy - px(low ? 21.f : 26.f), px(low ? 26.f : 32.f),
                low ? 21.f : 27.f, .99f, Weight::medium, visage::Font::kCenter, px(65));
        tabular(c, ctx_, ctx_.model.format(kGainIds[band], gain), px(numbers - 1.f), cy + px(low ? 5.f : 9.f), px(15),
                10.5f, .72f, Weight::regular, visage::Font::kCenter, px(67), colour);
        for (int i = 0; i <= 16; ++i) {
            const float x = x0 + w * static_cast<float>(i) / 16;
            vline(c, x, y + px(2), h - px(4), px(1), t.inkA(i % 4 == 0 ? .10f : .034f));
        }
        hline(c, x0, cy, w, px(1), t.inkA(.10f));
        const float presence = (hot ? 1.f : .91f) * (.45f + .55f * share);
        const float span = .97f * std::exp2((gain - 12.f) / 35.f);
        auto& mesh = meshes_[band];
        mesh.update(rate, p[Id::shear], share, span);
        const auto pearl = lerpArgb(colour, t.ink, .71f);
        for (std::size_t side = 0; side < 2; ++side) {
            auto& edge = mesh.lines[side];
            c.setColor(withAlpha(colour, .10f * presence));
            c.graphFill(edge, x0, y, w, h, .5f);
            c.graphLine(edge, x0, y, w, h, px(5));
            c.setColor(withAlpha(colour, .68f * presence));
            c.graphLine(edge, x0, y, w, h, px(1.1f));
            for (std::size_t j = 0; j < Mesh::strands; ++j) {
                const float v = static_cast<float>(j) / (Mesh::strands - 1);
                auto& thread = mesh.lines[2 + 2 * j + side];
                const auto ink = side == 0 ? lerpArgb(pearl, colour, v) : lerpArgb(colour, pearl, v * .32f);
                c.setColor(withAlpha(ink, presence * (.96f - .69f * v)));
                c.graphLine(thread, x0, y, w, h, px(j == 0 ? 2.f : 1.3f));
            }
        }
        if (snap.active) {
            const float x = x0 + w * std::clamp(snap.barPhase, 0.f, 1.f);
            const auto a = static_cast<float>(clockPair(snap.beatPhases[band], share).magnitude());
            vline(c, x, y, h, px(1), t.inkA(.65f));
            for (float s : {-1.f, 1.f}) {
                const float py = cy + s * .5f * span * a * h;
                c.setColor(withAlpha(colour, .22f));
                c.circle(x - px(7), py - px(7), px(14));
                c.setColor(t.ink);
                c.circle(x - px(2.6f), py - px(2.6f), px(5.2f));
            }
        }
    }

    float partialX(int i) const {
        static const auto positions = [] {
            std::array<float, kHarmonics + 1> values{};
            for (std::size_t n = 0; n < values.size(); ++n)
                values[n] =
                    static_cast<float>(std::log2(1. + static_cast<double>(n) / 12.) / std::log2(1. + kHarmonics / 12.));
            return values;
        }();
        return fieldEnd() + px(22 + partialsW() * positions[static_cast<std::size_t>(i)]);
    }

    void drawHarmonics(visage::Canvas& c, const Params& p, const TelemetrySnapshot& snap) {
        const auto& t = ctx_.theme;
        const float left = partialX(0), span = partialX(kHarmonics) - left;
        const float end = partialsEnd();
        const float titles = partialsTop() + px(5);
        const float top = ctx_.touch ? partialsTop() + px(25) : px(69), base = ctx_.touch ? end - px(42) : px(176),
                    h = base - top;
        vline(c, fieldEnd(), chipsLow() ? 0.f : px(46), height() - px(chipsLow() ? 0.f : 62.f), px(1), t.inkA(.12f));
        const bool voice = snap.activeVoices > 0;
        const auto peaks = voice ? snap.harmonics : previewHarmonics(p, 0.);
        caps(c, ctx_, "PARTIALS", left, titles, px(16), .9f, 10);
        if (probe_ >= 0) {
            const float value = peaks[static_cast<std::size_t>(probe_)];
            char readout[40];
            if (value > 0)
                std::snprintf(readout, sizeof(readout), "#%d    %+.1f dB", probe_ + 1, 20. * std::log10(double(value)));
            else
                std::snprintf(readout, sizeof(readout), "#%d    Silent", probe_ + 1);
            tabular(c, ctx_, readout, left, titles, px(16), 12, 1, Weight::medium, visage::Font::kRight, span);
            vline(c, (partialX(probe_) + partialX(probe_ + 1)) * .5f, top, h, px(1), t.inkA(.55f));
        } else {
            caps(c, ctx_, voice ? "VOICE  /  A + B" : "PREVIEW  /  A + B", left, titles, px(16), .62f, 9,
                 visage::Font::kRight, span);
        }
        for (int i = 0; i <= 4; ++i)
            hline(c, left, base - static_cast<float>(i) * h * .25f, span, px(1), t.inkA(.075f));
        for (int i = 0; i < kHarmonics; ++i) {
            const int band = harmonicBand(i + 1);
            const unsigned col = i == probe_ || band < 0 ? t.ink : bandInk(static_cast<std::size_t>(band));
            const float x = partialX(i), w = std::max(px(.6f), .74f * (partialX(i + 1) - x));
            const float db = 20.f * std::log10(std::max(peaks[static_cast<std::size_t>(i)], 1.e-5f));
            const float bh = h * std::clamp((db + 72.f) / 78.f, 0.f, 1.f);
            if (bh < px(.5f))
                continue;
            c.setColor(visage::Brush::vertical(visage::Gradient(withAlpha(col, .79f), withAlpha(col, .08f))));
            c.rectangle(x, base - bh, w, bh);
            c.setColor(col);
            c.rectangle(x, base - bh, w, px(1.6f));
        }
        for (const int n : {1, 3, 8, 21, 48, 96})
            tabular(c, ctx_, std::to_string(n), partialX(n - 1), base + px(6), px(13), 9.5f, .62f);
        const float cy = ctx_.touch ? end - px(18) : px(205);
        caps(c, ctx_, "SHEAR", left, cy, px(14), .64f, 9);
        caps(c, ctx_, "SPLIT", left + span * .53f, cy, px(14), .64f, 9);
        tabular(c, ctx_, ctx_.model.format(Id::shear, p[Id::shear]), left + px(54), cy, px(14), 13, .96f,
                Weight::medium);
        tabular(c, ctx_, ctx_.model.format(Id::split, p[Id::split]), left + span * .53f + px(47), cy, px(14), 13, .96f,
                Weight::medium);
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float w = width(), h = height();
        const auto& snap = ctx_.model.visuals();
        const auto p = ctx_.model.playedParams();
        canvas.setColor(visage::Brush::vertical(visage::Gradient(0xff121215u, 0xff09090bu)));
        canvas.roundedRectangle(0, 0, w, h, px(8));
        if (!ctx_.narrow) {
            caps(canvas, ctx_, "HARMONICS", px(16), px(10), px(14), .64f, 9);
            caps(canvas, ctx_, "BEATS PER BAR", px(158), px(10), px(14), .85f, 10);
        }
        if (snap.active && !ctx_.narrow) {
            hline(canvas, px(541), px(17), px(148), px(1), t.inkA(.17f));
            for (std::size_t i = 0; i < scope_.size(); ++i) {
                auto& line = scope_[i];
                const auto& wave = i == 0 ? snap.outWaveL : snap.outWaveR;
                if (line.numPoints() != kTelemetryWavePts)
                    line.setNumPoints(kTelemetryWavePts);
                for (int j = 0; j < kTelemetryWavePts; ++j)
                    line[j] = .5f - .5f * std::clamp(wave[static_cast<std::size_t>(j)], -1.f, 1.f);
                canvas.setColor(withAlpha(i == 0 ? ember() : ice(), .86f));
                canvas.graphLine(line, px(541), px(3), px(148), px(28), px(1.35f));
            }
            char corr[16];
            std::snprintf(corr, sizeof(corr), "%+.2f", double(snap.stereoCorr));
            caps(canvas, ctx_, "L/R", px(698), px(10), px(14), .65f, 9);
            tabular(canvas, ctx_, corr, px(724), px(10), px(14), 11, .92f);
        }
        // What a drag moves is always said where there is no pointer to ask with.
        const int shown = lastHeld_ >= 0 ? lastHeld_ : hover_;
        const char* moves = shown == kPartials ? "↔  SHEAR      ↕  SPLIT" : "↔  RATE      ↕  GAIN";
        if (!ctx_.narrow && (shown >= 0 || (ctx_.touch && snap.activeVoices == 0)))
            caps(canvas, ctx_, moves, px(334), px(10), px(14), .80f, 9, visage::Font::kLeft, 0, t.ink);
        if (chipsBeside())
            vline(canvas, fieldEnd(), px(8), h - px(16), px(1), t.inkA(.10f));
        else
            hline(canvas, 0, ctx_.narrow ? kChipsRow : px(34), chipsLow() ? fieldEnd() : w, px(1), t.inkA(.10f));
        for (std::size_t b = 0; b < 3; ++b)
            drawBand(canvas, b, p, snap);
        if (!ctx_.narrow)
            drawHarmonics(canvas, p, snap);
        const float by = h - px(23);
        if (ctx_.narrow && legend()) {
            caps(canvas, ctx_, moves, curvesX(), by, px(14), .65f, 9);
        } else if (legend()) {
            caps(canvas, ctx_, p[Id::split] >= .999f ? "BAR SYNC" : (p[Id::split] > .001f ? "BLEND" : "FREE DETUNE"),
                 px(16), by, px(14), .65f, 9);
            for (int i = 0; i <= 4; ++i) {
                const float x = px(158) + (fieldEnd() - px(180)) * static_cast<float>(i) / 4;
                tabular(canvas, ctx_, std::to_string(i * 25) + "%", x - px(20), by, px(15), 10, .52f, Weight::regular,
                        visage::Font::kCenter, px(40));
            }
        }
        if (snap.activeVoices > 0 && !ctx_.narrow) {
            const bool poly = p.choice(Id::voiceMode) == static_cast<int>(VoiceMode::poly);
            const std::string count = poly ? std::to_string(snap.activeVoices) + " / 12" : "";
            caps(canvas, ctx_, count, px(773), px(10), px(14), .78f, 9);
            float x = px(532);
            for (const auto& voice : snap.voices) {
                if (!voice.active || voice.ampEnv <= .01f || x < px(368) || shown >= 0)
                    continue;
                x -= px(33);
                tabular(canvas, ctx_, hba::core::midiNoteName(voice.midiNote), x, px(10), px(14), 10, .78f,
                        Weight::medium, visage::Font::kRight, px(32), ice());
            }
        }
        canvas.setColor(t.inkA(.08f));
        canvas.roundedRectangleBorder(0, 0, w, h, px(8), px(1));
        layoutChips();
        const bool touchOn = touch_.enabled();
        const auto bState = ctx_.model.bounceState();

        for (int ci = 0; ci < static_cast<int>(chips_.size()); ++ci) {
            const auto& c = chips_[static_cast<std::size_t>(ci)];
            if (c.w <= 0.0f)
                continue;
            bool active = false;
            unsigned activeCol = t.accent;
            std::string label = c.label;
            if (ci == playChip) {
                active = touchOn;
                label = touchOn ? "TOUCH ON" : "TOUCH OFF";
            } else if (ci == holdChip) {
                active = touch_.held();
                activeCol = ice();
            } else if (ci == wavChip) {
                if (bState == BounceState::rendering) {
                    label = "BOUNCING…";
                    active = true;
                } else if (bState == BounceState::failed) {
                    label = "RETRY WAV";
                } else if (bState == BounceState::ready) {
                    label = "DRAG WAV ↗";
                    active = true;
                    activeCol = ember();
                }
            }
            if (ci == pitchChip)
                label = hba::core::midiNoteName(root_);
            if (ci == chordChip)
                label = chordLabels[static_cast<std::size_t>(touch_.chord())];
            if (ci == barsChip)
                label = lengthLabel();
            const bool selector = ci >= pitchChip;
            const bool hov = (hoverChip_ == ci);
            const unsigned bg =
                active ? hba::ui::colour::withAlpha(activeCol, 0.22f) : (hov ? t.inkA(0.11f) : t.inkA(0.045f));
            const unsigned bd = active ? hba::ui::colour::withAlpha(activeCol, 0.60f) : t.inkA(hov ? 0.22f : 0.10f);
            canvas.setColor(bg);
            canvas.roundedRectangle(c.x, c.y, c.w, c.h, ctx_.px(4.0f));
            canvas.setColor(bd);
            canvas.roundedRectangleBorder(c.x, c.y, c.w, c.h, ctx_.px(4.0f), ctx_.px(1.0f));
            if (selector) {
                const float cx = c.x + c.w - px(10), cy = c.y + c.h * .5f;
                canvas.setColor(t.inkA(hov ? .96f : .6f));
                canvas.segment(cx - px(3), cy - px(1), cx, cy + px(2), px(1.f), true);
                canvas.segment(cx, cy + px(2), cx + px(3), cy - px(1), px(1.f), true);
                tabular(canvas, ctx_, label, c.x, c.y, c.h, 10.f, .92f, Weight::medium, visage::Font::kCenter,
                        c.w - px(13));
                continue;
            }
            // With fingers the type stops shrinking before the chip does, so its box is the whole chip.
            caps(canvas, ctx_, label, c.x, c.y + (ctx_.touch ? 0.f : px(5.f)), ctx_.touch ? c.h : px(10.f),
                 active ? 0.98f : (hov ? 0.88f : 0.62f), 8.0f, visage::Font::kCenter, c.w, active ? activeCol : t.ink);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverChip_ = chipAt(e.position.x, e.position.y);
        hover_ = at(e.position.x, e.position.y);
        probe_ = -1;
        if (hover_ == kPartials && e.position.y >= px(64) && e.position.y <= px(196) && e.position.x >= partialX(0) &&
            e.position.x < partialX(kHarmonics)) {
            probe_ = 0;
            while (probe_ + 1 < kHarmonics && e.position.x >= partialX(probe_ + 1))
                ++probe_;
        }
        if (hoverChip_ == playChip) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::touchPlay),
                          "A press on a band plays the chord when Touch Play is on. Shift-click or the wheel picks it "
                          "(Note / m7 / M7 / 9th).");
        } else if (hoverChip_ == holdChip) {
            ctx_.hoverTip(*this, -1,
                          "Click to hold or release the audition chord hands-free while sculpting, whatever Touch "
                          "Play says. Shift-click or the wheel picks the chord.");
        } else if (hoverChip_ == pitchChip) {
            ctx_.hoverTip(*this, -1,
                          "Set the root for Touch, Hold and WAV. Scroll by semitones or Shift-scroll by octaves. "
                          "Middle C is C4.");
        } else if (hoverChip_ == chordChip) {
            ctx_.hoverTip(*this, -1,
                          "Choose what Hold, Touch and WAV play. In Mono, turn on Arp to hear the whole chord.");
        } else if (hoverChip_ == barsChip) {
            ctx_.hoverTip(*this, -1,
                          "Choose how many bars WAV plays before release, using the host tempo and meter. Up to 120 "
                          "seconds before release.");
        } else if (hoverChip_ == wavChip) {
            if (ctx_.model.bounceState() == BounceState::idle)
                ctx_.model.prepareWavBounce(false);
            ctx_.hoverTip(*this, -1,
                          "Drag the selected phrase as a stereo WAV, including its release. Click to render again.");
        } else if (hover_ >= 0) {
            ctx_.hoverTip(*this, static_cast<int>(horizontal(hover_)),
                          hover_ == kPartials
                              ? "Drag across for Shear and up for Split. Hover a partial for its combined A + B weight "
                                "before the filters. The playing voice includes pitch and band limiting."
                              : "Drag across or scroll to change the beat count. Drag up for more gain. "
                                "Double-click to restore both.");
        } else
            ctx_.leaveTip(*this);
    }

    void mouseExit(const visage::MouseEvent&) override {
        hoverChip_ = -1;
        probe_ = -1;
        hover_ = -1;
        ctx_.leaveTip(*this);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (held(kPointer) || wavPressed_)
            return;
        ctx_.hideTip();
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip >= 0) {
            if (chip == playChip || chip == holdChip) {
                touch_.chipDown(chip == playChip ? TouchChip::play : TouchChip::hold, e, ctx_, *this);
                return;
            }
            if (!e.isLeftButton())
                return;
            if (chip == wavChip) {
                wavPressed_ = true;
                wavDragged_ = false;
                wavPressAt_ = e.position;
                if (ctx_.model.bounceState() == BounceState::idle)
                    ctx_.model.prepareWavBounce(false);
                redraw();
                return;
            }
            activateChip(chip);
            return;
        }
        press(kPointer, e);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (wavPressed_) {
            if (!wavDragged_ && ctx_.model.bounceState() == BounceState::ready &&
                std::hypot(e.position.x - wavPressAt_.x, e.position.y - wavPressAt_.y) >= ctx_.px(5.0f)) {
                wavDragged_ = true;
                wavPressed_ = false;
                redraw();
#if defined(__linux__)
                hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
                ctx_.model.startWavDrag();
            }
            return;
        }
        drag(kPointer, e);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (wavPressed_) {
            const bool click = !wavDragged_ && !e.isCancelled() && chipAt(e.position.x, e.position.y) == wavChip;
            wavPressed_ = false;
            wavDragged_ = false;
            if (click)
                ctx_.model.prepareWavBounce(true);
            redraw();
            return;
        }
        release(kPointer);
    }

    // A finger on each ribbon and on the partials, all at once; a chip acts as its finger lifts.
    bool fingerDown(int finger, const visage::MouseEvent& e) override {
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip < 0)
            return press(finger, e);
        if (chipFinger_ >= 0)
            return false;
        chipFinger_ = finger;
        chipHeld_ = chip;
        return true;
    }
    void fingerDrag(int finger, const visage::MouseEvent& e) override {
        if (finger != chipFinger_)
            drag(finger, e);
    }
    void fingerUp(int finger, const visage::MouseEvent& e) override {
        if (finger != chipFinger_)
            return release(finger);
        chipFinger_ = -1;
        if (!e.isCancelled() && chipSquare(chipHeld_).contains(e.position))
            activateChip(chipHeld_);
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (lastHeld_ >= 0 || wavPressed_)
            return true;
        if (std::abs(e.wheel_delta_y) < 1.e-5f)
            return false;
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip == pitchChip) {
            pitchWheel_ += e.wheel_delta_y;
            const int steps = static_cast<int>(std::trunc(pitchWheel_));
            pitchWheel_ -= static_cast<float>(steps);
            if (steps)
                setRoot(e.isShiftDown() ? 12 * std::clamp(root_ / 12 + steps, 2, 5) + root_ % 12 : root_ + steps);
            return true;
        }
        if (chip == playChip || chip == holdChip || chip == chordChip) {
            if (touch_.wheel(e.wheel_delta_y))
                redraw();
            return true;
        }
        const int part = at(e.position.x, e.position.y);
        if (part < 0)
            return false;
        const auto id = e.isShiftDown() ? vertical(part) : horizontal(part);
        const bool counted = part != kPartials && !e.isShiftDown(); // a band's beats a bar are whole
        const float turn = counted ? static_cast<float>(wheelSteps_.step(e)) : hba::kit::WheelSteps::notches(e);
        if (turn == 0.f)
            return true;
        const float delta = turn * (part == kPartials ? .05f : 1.f);
        ctx_.settle(id);
        ctx_.model.beginNudge(id);
        ctx_.model.set(id, clampValue(spec(id), ctx_.model.get(id) + delta));
        ctx_.model.end(id);
        return true;
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
    struct Chip {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        const char* label = "";
    };

    static constexpr int kPartials = 3, kParts = 4; // after the three ribbons
    static constexpr int kPointer = 0;              // the router's fingers count from 1
    struct Hold {
        int finger = -1;
        visage::Point start{};
        float x = 0, y = 0;
        bool fine = false, xOpen = false, yOpen = false;
    };
    bool held(int finger) const {
        return std::any_of(holds_.begin(), holds_.end(), [finger](const Hold& h) { return h.finger == finger; });
    }

    bool press(int finger, const visage::MouseEvent& e) {
        const int part = at(e.position.x, e.position.y);
        if (part < 0 || holds_[static_cast<std::size_t>(part)].finger >= 0)
            return false;
        const auto a = horizontal(part), b = vertical(part);
        if (e.shouldTriggerPopup()) {
            hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(a), static_cast<int>(b), e.position);
            return false;
        }
        if (!e.isLeftButton())
            return false;
        ctx_.settle(a);
        ctx_.settle(b);
        if (e.repeat_click_count >= 2) {
            ctx_.model.beginPair(a, b);
            ctx_.model.set(a, spec(a).def);
            ctx_.model.set(b, spec(b).def);
            ctx_.model.endPair(a, b);
            return false;
        }
        holds_[static_cast<std::size_t>(part)] = {.finger = finger,
                                                  .start = e.position,
                                                  .x = ctx_.model.get(a),
                                                  .y = ctx_.model.get(b),
                                                  .fine = e.isShiftDown()};
        lastHeld_ = part;
        touch_.press();
        if (touch_.touching()) // the first finger's note is this one's too, so neither opens a menu
            hba::ui::HeldPress::sounds = true;
        return true;
    }

    void drag(int finger, const visage::MouseEvent& e) {
        for (int part = 0; part < kParts; ++part) {
            Hold& hold = holds_[static_cast<std::size_t>(part)];
            if (hold.finger != finger)
                continue;
            const float scale = px(hold.fine ? 5.f : 1.f);
            const float dx = (e.position.x - hold.start.x) / scale;
            const float dy = (hold.start.y - e.position.y) / scale;
            const auto change = [this](Id id, float value, bool& open) {
                const float next = clampValue(spec(id), value);
                if (!open) {
                    if (next == ctx_.model.get(id))
                        return;
                    if (std::any_of(holds_.begin(), holds_.end(), [](const Hold& h) { return h.xOpen || h.yOpen; }))
                        ctx_.model.beginJoined(id);
                    else
                        ctx_.model.begin(id);
                    open = true;
                }
                ctx_.model.set(id, next);
            };
            if (hold.xOpen || std::abs(dx) > 2.f)
                change(horizontal(part), hold.x + dx / (part == kPartials ? 128.f : 30.f), hold.xOpen);
            if (hold.yOpen || std::abs(dy) > 2.f)
                change(vertical(part), hold.y + dy / (part == kPartials ? 162.f : 5.f), hold.yOpen);
        }
    }

    void release(int finger) {
        for (int part = 0; part < kParts; ++part)
            if (holds_[static_cast<std::size_t>(part)].finger == finger)
                letGo(part);
        if (lastHeld_ < 0)
            touch_.release();
    }

    void letGo(int part) {
        const Hold hold = std::exchange(holds_[static_cast<std::size_t>(part)], Hold{});
        if (hold.xOpen)
            ctx_.model.end(horizontal(part));
        if (hold.yOpen)
            ctx_.model.end(vertical(part));
        lastHeld_ = -1;
        for (int i = 0; i < kParts; ++i)
            if (holds_[static_cast<std::size_t>(i)].finger >= 0)
                lastHeld_ = i;
    }

    std::unique_ptr<hba::kit::Hotspot> makeChip(bool menu, std::function<std::string()> name,
                                                std::function<void()> activate) {
        if (menu)
            return std::make_unique<hba::kit::RowHotspot>(ctx_, std::move(name), std::move(activate));
        return std::make_unique<PlainChip>(ctx_, std::move(name), std::move(activate));
    }

    // From the right. A finger has nowhere to drag a WAV to, so with fingers that chip and its length are not there.
    void layoutChips() {
        struct Size {
            int chip;
            float width;
            const char* label;
        };
        constexpr std::array<Size, 6> kRow{{{wavChip, 68.f, "WAV"},
                                            {holdChip, 44.f, "HOLD"},
                                            {playChip, 80.f, "PLAY"},
                                            {barsChip, 57.f, ""},
                                            {chordChip, 62.f, ""},
                                            {pitchChip, 47.f, ""}}};
        const float ch = ctx_.narrow ? px(26.f) : std::max(px(20.f), ctx_.touch ? 16.f : 0.f), gap = px(5.f);
        if (chipsBeside()) {
            constexpr std::array<Size, 4> kBlock{
                {{pitchChip, 0.f, ""}, {chordChip, 0.f, ""}, {playChip, 0.f, "PLAY"}, {holdChip, 0.f, "HOLD"}}};
            chips_ = {};
            for (std::size_t i = 0; i < kBlock.size(); ++i) {
                const float column = static_cast<float>(i % 2), row = static_cast<float>(i / 2);
                chips_[static_cast<std::size_t>(kBlock[i].chip)] = {chipsLeft() + column * px(92 + 5),
                                                                    height() * (.27f + .46f * row) - .5f * ch, px(92),
                                                                    ch, kBlock[i].label};
            }
            return;
        }
        // With fingers a little lower, for their squares to clear the top bar's.
        const float cy = ctx_.narrow ? .5f * (kChipsRow - ch) : (ctx_.touch ? chipsMiddle() - .5f * ch : px(7.f));
        const float edge = px(ctx_.narrow ? 6.f : 10.f);
        float grow = 1.f;
        if (ctx_.narrow) { // across the whole row
            constexpr float kFingers = 44.f + 80.f + 62.f + 47.f;
            grow = (width() - 2.f * edge - 3.f * gap) / px(kFingers);
        }
        float right = width() - edge, between = 0.f;
        for (const auto& [chip, wide, label] : kRow) {
            auto& c = chips_[static_cast<std::size_t>(chip)];
            if (ctx_.touch && (chip == wavChip || chip == barsChip)) {
                c = {};
                continue;
            }
            const float words = chip == playChip ? 66.f : TouchRouter::kSquare; // "TOUCH OFF" in the least type
            const float w = ctx_.touch ? std::max(px(wide * grow), words) : px(wide);
            right -= std::exchange(between, gap) + w;
            c = {right, cy, w, ch, label};
        }
    }

    // Where a finger that pressed a chip still lifts on it.
    visage::Bounds chipSquare(int chip) const {
        const auto& c = chips_[static_cast<std::size_t>(chip)];
        const float tall = std::max(c.h, TouchRouter::kSquare), wide = std::max(c.w, TouchRouter::kSquare);
        return {c.x + .5f * (c.w - wide), c.y + .5f * (c.h - tall), wide, tall};
    }

    static constexpr int playChip = 0, holdChip = 1, wavChip = 2;
    static constexpr int pitchChip = 3, chordChip = 4, barsChip = 5;
    static constexpr std::array chordNames{"Single note", "Minor 7", "Major 7", "Open 9"};
    static constexpr std::array chordLabels{"Note", "Min 7", "Maj 7", "Open 9"};
    std::string lengthLabel() const { return std::to_string(bars_) + (bars_ == 1 ? " bar" : " bars"); }
    void updateSelection() { ctx_.model.selectAudition({root_, touch_.chord(), bars_}); }
    void setRoot(int note) {
        // All four notes of the open ninth must fit the audition engine's 24…96 range.
        const auto next = std::clamp(note, 24, 71);
        if (next == root_)
            return;
        root_ = next;
        if (touch_.sounding())
            ctx_.model.setTouchPlay(true, root_, touch_.chord());
        updateSelection();
        redraw();
    }
    void auditionMenu(int chip) {
        visage::PopupMenu menu;
        if (chip == pitchChip) {
            pitchWheel_ = 0;
            for (int i = 0; i < 12; ++i) {
                const int note = (root_ / 12) * 12 + i;
                menu.addOption(note, hba::core::midiNoteName(note)).select(root_ == note);
            }
            menu.addBreak();
            for (int i = 1; i <= 4; ++i)
                menu.addOption(100 + i, "Octave " + std::to_string(i)).select(i == root_ / 12 - 1);
        } else if (chip == chordChip) {
            for (int i = 0; i < touch_.chords(); ++i)
                menu.addOption(i, chordNames[static_cast<std::size_t>(i)]).select(i == touch_.chord());
        } else {
            for (int bars : {1, 2, 4})
                menu.addOption(bars, std::to_string(bars) + (bars == 1 ? " bar" : " bars")).select(bars == bars_);
        }
        menu.onSelection() = [this, chip](int index) {
            if (chip == pitchChip)
                setRoot(index >= 100 ? 12 * (index - 99) + root_ % 12 : index);
            else if (chip == chordChip)
                touch_.stepChord(index - touch_.chord());
            else
                bars_ = index;
            updateSelection();
            redraw();
        };
        ctx_.showMenu(menu, *chipSpots_[static_cast<std::size_t>(chip)]);
    }
    void activateChip(int chip) {
        if (chip == playChip) {
            touch_.togglePlay();
            redraw();
        } else if (chip == holdChip) {
            touch_.toggleHold();
            redraw();
        } else if (chip >= pitchChip) {
            auditionMenu(chip);
        } else if (chip == wavChip) {
            ctx_.model.prepareWavBounce(true);
        }
    }

    int chipAt(float x, float y) {
        layoutChips();
        for (int i = 0; i < static_cast<int>(chips_.size()); ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (c.w > 0.0f && x >= c.x && x <= c.x + c.w && y >= c.y && y <= c.y + c.h)
                return i;
        }
        return -1;
    }

    int probe_ = -1;
    std::array<visage::GraphData, 2> scope_{};
    std::array<Mesh, 3> meshes_{};
    std::array<Hold, kParts> holds_{};
    int lastHeld_ = -1, hover_ = -1;
    int chipFinger_ = -1, chipHeld_ = -1;
    Context& ctx_;
    int root_ = Audition{}.note, bars_ = 1;
    float pitchWheel_ = 0;
    hba::kit::TouchAudition touch_;
    std::array<Chip, 6> chips_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, 6> chipSpots_{};
    std::vector<hba::kit::Hotspot*> chipRow_{};
    int hoverChip_ = -1;
    bool wavPressed_ = false;
    bool wavDragged_ = false;
    visage::Point wavPressAt_{};
    float drawnKey_ = -1.0f;
};

// The stations as tabs. A narrow window has no room for nine a finger wide, so the filters and the Shaper between them
// share one there, and their pages have tabs of their own.
class StationStrip final : public visage::Frame, public Live {
  public:
    explicit StationStrip(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr const char* kNames[kStationCount] = {
            "Clocks", "Oscillators", "Filter 1", "Shaper", "Filter 2", "Envelopes", "Space", "Arpeggiator", "Vowel"};
        for (int i = 0; i < kStationCount; ++i) {
            auto spot = std::make_unique<hba::kit::RowHotspot>(
                ctx_,
                [this, i]() -> std::string {
                    const char* name = ctx_.narrow && i == kFilters ? "Filters" : kNames[i];
                    return std::string(name) + " deck" + (isOpen(i) ? ", open" : "");
                },
                [this, i]() { open(i); });
            spot->setRow(&tabRow_);
            tabRow_.push_back(spot.get());
            addChild(spot.get());
            tabSpots_[static_cast<std::size_t>(i)] = std::move(spot);
        }
    }
    ~StationStrip() override {
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    float narrowHeight() const { return narrowTabs_.height(); }
    // Whether each tab of the design has a finger's width in this much.
    static bool fits(const Context& ctx, float width) {
        return width + ctx.px(kGap) >= static_cast<float>(kStationCount) * TouchRouter::kTarget;
    }

    void resized() override {
        std::vector<hba::kit::Hotspot*> shown;
        for (int i = 0; i < kStationCount; ++i) {
            hba::kit::Hotspot& spot = *tabSpots_[static_cast<std::size_t>(i)];
            spot.setVisible(!folded(i));
            if (!folded(i))
                shown.push_back(&spot);
        }
        tabRow_ = shown;
        if (ctx_.narrow) {
            narrowTabs_.place({0.0f, 0.0f, width(), height()}, shown);
            return;
        }
        layoutTabs();
        const float h = height();
        for (std::size_t i = 0; i < tabSpots_.size(); ++i) {
            const auto& tab = tabs_[i];
            tabSpots_[i]->setBounds(tab.x, ctx_.px(2.0f), tab.w, h - ctx_.px(4.0f));
        }
    }

    void tick() override {
        if (filterFocus(static_cast<int>(ctx_.focus)))
            lastFilter_ = ctx_.focus;
        Key k;
        k.add(static_cast<float>(ctx_.focus));
        k.add(static_cast<float>(hovered_));
        for (auto id : kRateIds)
            k.add(ctx_.model.get(id));
        k.add(ctx_.model.get(ParamId::oscBShape));
        k.add(ctx_.model.get(ParamId::oscAShape));
        k.add(ctx_.model.get(ParamId::filt1Model));
        k.add(ctx_.model.get(ParamId::filt2Model));
        k.add(ctx_.model.get(Id::driveMode));
        k.add(ctx_.model.get(ParamId::voiceMode));
        k.add(ctx_.model.get(ParamId::echoMix));
        k.add(ctx_.model.get(Id::vowelMix));
        k.add(ctx_.model.get(Id::arpMode));
        k.add(ctx_.model.get(Id::arpRate));
        k.add(ctx_.model.get(Id::arpLength));
        k.add(static_cast<float>(ctx_.model.visuals().arp.note));
        const float now = k.asFloat();
        if (now != drawnKey_) {
            drawnKey_ = now;
            for (auto& spot : tabSpots_)
                if (spot)
                    spot->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float h = height();
        if (ctx_.narrow) {
            for (std::size_t slot = 0; slot < tabRow_.size(); ++slot) {
                const int i = stationOf(slot);
                static constexpr const char* kShort[kStationCount] = {"Clocks", "Osc",   "Filters", "",     "",
                                                                      "Env",    "Space", "Arp",     "Vowel"};
                narrowTabs_.draw(canvas, slot,
                                 {.name = kShort[i],
                                  .brief = briefFor(i),
                                  .light = i == static_cast<int>(Focus::voices) ? ice() : t.accent,
                                  .open = isOpen(i)});
            }
            return;
        }
        layoutTabs();
        for (int i = 0; i < kStationCount; ++i) {
            const auto& tab = tabs_[static_cast<std::size_t>(i)];
            const bool active = isOpen(i);
            const bool hov = (hovered_ == i);
            const std::string sub = summaryFor(i);
            const unsigned accent = (i == 1 || i == 4) ? ice() : t.accent;

            if (i == static_cast<int>(Focus::arp) && choiceOf(ctx_, Id::arpMode) != 0) {
                canvas.setColor(withAlpha(ice(), ctx_.model.visuals().arp.note >= 0 ? 1.f : .48f));
                canvas.circle(tab.x + tab.w - ctx_.px(13), ctx_.px(10), ctx_.px(5));
            }
            if (active || hov) {
                canvas.setColor(active ? hba::ui::colour::withAlpha(accent, 0.12f) : t.inkA(0.05f));
                canvas.roundedRectangle(tab.x, ctx_.px(2.0f), tab.w, h - ctx_.px(4.0f), ctx_.px(5.0f));
            }
            caps(canvas, ctx_, tab.title, tab.x + ctx_.px(8.0f), ctx_.px(7.5f), ctx_.px(10.0f),
                 active ? 0.98f : (hov ? 0.85f : 0.60f), 8.6f, visage::Font::kLeft, 0.0f, active ? accent : t.ink);
            const float room = tab.w - ctx_.px(ctx_.touch ? 10.0f : 12.0f);
            const bool shorten = ctx_.touch && hba::kit::textWidth(ctx_, sub, 9.5f) > room;
            text(canvas, ctx_, shorten ? hba::kit::fitText(ctx_, briefFor(i), room, 9.5f) : sub, tab.x + ctx_.px(8.0f),
                 ctx_.px(19.0f), room, ctx_.px(13.0f), 9.5f, active ? 0.78f : 0.42f);
            if (active) {
                canvas.setColor(accent);
                canvas.rectangle(tab.x + ctx_.px(6.0f), h - ctx_.px(2.5f), tab.w - ctx_.px(12.0f), ctx_.px(2.0f));
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hovered_ = tabAt(e.position.x);
        if (hovered_ >= 0)
            ctx_.hoverTip(*this, -1,
                          "Click to open the " + std::string(tabs_[static_cast<std::size_t>(hovered_)].title) +
                              " deck page.");
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = -1;
        ctx_.leaveTip(*this);
    }
    void mouseDown(const visage::MouseEvent& e) override {
        ctx_.hideTip();
        const int idx = tabAt(e.position.x);
        if (e.isLeftButton() && idx >= 0)
            open(idx);
    }

  private:
    static constexpr float kGap = 5.0f;
    struct Tab {
        float x = 0.0f, w = 0.0f;
        const char* title = "";
    };

    void layoutTabs() {
        const float w = width();
        const float gap = ctx_.px(kGap);
        const float tabW = (w - static_cast<float>(kStationCount - 1) * gap) / static_cast<float>(kStationCount);
        static constexpr const char* kTitles[kStationCount] = {"CLOCKS", "OSC A + B", "FILTER 1", "SHAPER", "FILTER 2",
                                                               "ENV",    "SPACE",     "ARP",      "VOWEL"};
        // Beside a finger's square for every source, the tabs can be too tight for their names.
        static constexpr const char* kTight[kStationCount] = {"CLOCKS", "OSC",   "FILT 1", "SHAPE", "FILT 2",
                                                              "ENV",    "SPACE", "ARP",    "VOWEL"};
        const bool tight = ctx_.touch && tabW < ctx_.px(64.0f);
        float x = 0.0f;
        for (int i = 0; i < kStationCount; ++i) {
            tabs_[static_cast<std::size_t>(i)] = {x, tabW, (tight ? kTight : kTitles)[i]};
            x += tabW + gap;
        }
    }

    static constexpr int kFilters = static_cast<int>(Focus::filter1);
    static bool filterFocus(int i) { return i >= kFilters && i <= static_cast<int>(Focus::filter2); }
    bool folded(int i) const { return ctx_.narrow && i != kFilters && filterFocus(i); }
    bool isOpen(int i) const {
        const int focus = static_cast<int>(ctx_.focus);
        return focus == i || (ctx_.narrow && i == kFilters && filterFocus(focus));
    }
    // The filters' shared tab goes back to the page it was left on.
    void open(int i) {
        ctx_.openStation(ctx_.narrow && i == kFilters ? lastFilter_ : static_cast<Focus>(i));
        redraw();
    }
    int stationOf(std::size_t slot) const {
        for (int i = 0; i < kStationCount; ++i)
            if (tabSpots_[static_cast<std::size_t>(i)].get() == tabRow_[slot])
                return i;
        return -1;
    }

    int tabAt(float px) {
        if (ctx_.narrow) {
            for (std::size_t slot = 0; slot < tabRow_.size(); ++slot)
                if (px >= tabRow_[slot]->x() && px <= tabRow_[slot]->right())
                    return stationOf(slot);
            return -1;
        }
        layoutTabs();
        for (int i = 0; i < kStationCount; ++i)
            if (px >= tabs_[static_cast<std::size_t>(i)].x &&
                px <= tabs_[static_cast<std::size_t>(i)].x + tabs_[static_cast<std::size_t>(i)].w)
                return i;
        return -1;
    }

    // What a narrow tab has room for.
    std::string briefFor(int i) const {
        if (i == static_cast<int>(Focus::clocks)) {
            std::string rates;
            for (const auto id : kRateIds)
                rates += (rates.empty() ? "" : "/") + std::to_string(static_cast<int>(ctx_.model.get(id)));
            return rates;
        }
        if (i == static_cast<int>(Focus::voices))
            return ctx_.model.format(Id::oscAShape, ctx_.model.get(Id::oscAShape));
        if (i == static_cast<int>(Focus::arp) && choiceOf(ctx_, Id::arpMode) != 0)
            return ctx_.model.format(Id::arpRate, ctx_.model.get(Id::arpRate));
        return summaryFor(i);
    }

    std::string summaryFor(int i) const {
        if (i == 0)
            return std::to_string(static_cast<int>(ctx_.model.get(Id::lowRate))) + "   /   " +
                   std::to_string(static_cast<int>(ctx_.model.get(Id::midRate))) + "   /   " +
                   std::to_string(static_cast<int>(ctx_.model.get(Id::highRate)));
        if (i == 1)
            return ctx_.model.format(Id::oscAShape, ctx_.model.get(Id::oscAShape)) + "   " +
                   ctx_.model.format(Id::oscBShape, ctx_.model.get(Id::oscBShape));
        if (i == 2)
            return std::string(choices::filt1Model[static_cast<std::size_t>(choiceOf(ctx_, ParamId::filt1Model))]);
        if (i == 3)
            return std::string(choices::driveMode[static_cast<std::size_t>(choiceOf(ctx_, Id::driveMode))]);
        if (i == 4)
            return std::string(choices::filt2Model[static_cast<std::size_t>(choiceOf(ctx_, ParamId::filt2Model))]);
        if (i == 5)
            return std::string(choices::voiceMode[static_cast<std::size_t>(choiceOf(ctx_, ParamId::voiceMode))]);
        if (i == static_cast<int>(Focus::vowel))
            return ctx_.model.format(Id::vowelMix, ctx_.model.get(Id::vowelMix));
        if (i == static_cast<int>(Focus::arp)) {
            const int mode = choiceOf(ctx_, Id::arpMode);
            if (!mode)
                return "Off";
            return ctx_.model.format(Id::arpRate, ctx_.model.get(Id::arpRate)) + " ×" +
                   std::to_string(1 + choiceOf(ctx_, Id::arpLength));
        }
        return ctx_.model.format(ParamId::echoMix, ctx_.model.get(ParamId::echoMix));
    }

    Context& ctx_;
    std::array<Tab, kStationCount> tabs_{};
    std::array<std::unique_ptr<hba::kit::Hotspot>, kStationCount> tabSpots_{};
    std::vector<hba::kit::Hotspot*> tabRow_{}; // those shown
    hba::kit::StationTabs narrowTabs_{ctx_, {.tabs = 2.0f}};
    Focus lastFilter_ = Focus::filter1;
    int hovered_ = -1;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// STAGE CONTAINER PANEL
// ============================================================================
class StagePanel final : public Panel, public hba::kit::NarrowStage {
  public:
    explicit StagePanel(Context& ctx)
        : Panel(ctx), field_(add<HarmonicField>(ctx)), strip_(add<StationStrip>(ctx)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::fltEnv), static_cast<int>(ModSource::modEnv),
                                    static_cast<int>(ModSource::vel), static_cast<int>(ModSource::key),
                                    static_cast<int>(ModSource::wheel), static_cast<int>(ModSource::pressure),
                                    static_cast<int>(ModSource::slide), hba::kit::kNoSource})) {
        constexpr std::array ids{Id::oscAShape, Id::oscBShape, Id::filt1Cutoff, Id::driveAmt};
        constexpr std::array names{"A SHAPE", "B SHAPE", "CUTOFF 1", "DRIVE"};
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto id = static_cast<int>(ids[i]);
            auto& tape = add<hba::kit::Tape>(ctx, id, names[i]);
            tape.setCompact(true);
            tape.setLive([&model = ctx.model, id] { return model.played(id); });
            if (ids[i] == Id::driveAmt)
                tape.setRelevant([&ctx] { return choiceOf(ctx, Id::driveMode) != 0; });
            tone_[i] = &tape;
        }
    }

    // Designed 411 tall; shorter (a deck grown for fingers) the field gives up the difference, the strips keep theirs.
    void resized() override {
        if (context_.narrow)
            return; // placeNarrow
        const Places at = places();
        // With fingers each source is a finger's square across, and the stations' tabs share what that leaves.
        const float sw = context_.touch ? sources_.touchWidth() : std::min(px(590.0f), sources_.contentWidth());
        const float trail = context_.touch ? px(10.0f) : 0.0f;
        const float tabs = std::min(px(707.f), px(1218.f) - sw);
        // Upright, the tabs would have less than a finger each. Their pages are out of sight with the deck away, and
        // the narrow layout that brings them back has tabs of its own, so the sources have the row.
        const bool tabbed = !at.deckAway || StationStrip::fits(context_, tabs);
        for (visage::Frame* frame : frames())
            show(*frame, frame != &strip_ || tabbed);
        field_.setBounds(px(24), at.field, px(1232), at.fieldH);
        if (context_.touch) { // in one row, the partials over them
            const auto row = field_.tapes();
            const float gap = px(8), wide = (row.width() - 3.0f * gap) / 4.0f;
            for (std::size_t i = 0; i < tone_.size(); ++i)
                tone_[i]->setBounds(field_.x() + row.x() + static_cast<float>(i) * (wide + gap), field_.y() + row.y(),
                                    wide, row.height());
        } else {
            for (std::size_t i = 0; i < tone_.size(); ++i)
                tone_[i]->setBounds(px(i % 2 == 0 ? 928 : 1096), px(i < 2 ? 242 : 297), px(142), px(46));
        }
        strip_.setBounds(px(24.0f), at.row - px(20.0f), tabs, px(38.0f));
        sources_.setTrail(trail);
        const float left = tabbed ? px(1256.0f) - sw : 0.5f * (width() - sw);
        sources_.setBounds(left, at.row - px(13.0f), sw + trail, px(26.0f));
    }

    // In a narrow window: the stations' tabs, the ribbons as the Clocks page's picture, and the sources.
    float stationsHeight() const override { return strip_.narrowHeight(); }
    std::optional<hba::kit::NarrowPicture> narrowPicture(float width) const override {
        if (context_.focus != Focus::clocks)
            return std::nullopt;
        const float least = field_.narrowLeast();
        return hba::kit::NarrowPicture{"Ribbons", {least, std::max(least, 0.75f * width)}};
    }
    float sourcesHeight(float width) override { return sources_.narrowHeight(width); }
    void placeNarrow(visage::Bounds stations, std::optional<visage::Bounds> picture,
                     std::optional<visage::Bounds> sources) override {
        const auto place = [](visage::Frame& frame, const visage::Bounds& at) {
            frame.setBounds(at.x(), at.y(), at.width(), at.height());
        };
        place(strip_, stations);
        if (picture)
            place(field_, *picture);
        if (sources)
            place(sources_, *sources);
        for (visage::Frame* frame : frames())
            show(*frame, frame == &strip_ || (frame == &field_ && picture) || (frame == &sources_ && sources));
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    // Down the stage: the field, and the middle of the row the tabs and the sources share.
    struct Places {
        float field, fieldH, row;
        bool deckAway = false;
    };
    Places places() const {
        const float cut = std::max(0.0f, 411.0f - height() / context_.scale);
        Places at{px(12), px(346 - cut), px(386.0f - cut)};
        if (!context_.touch)
            return at;
        constexpr float kFinger = TouchRouter::kSquare;
        at.deckAway = cut < 1.0f; // a deck shown to fingers has grown into the stage
        if (!at.deckAway) {
            // The deck under it has rows of its own: at a small scale all of the stage moves up for them to part by a
            // finger.
            const float up = std::max(0.0f, 0.5f * kFinger + 1.0f - px(25.0f));
            at.field -= up;
            at.row -= up;
            return at;
        }
        // Over the macros. Drawn small (an iPad upright), the top bar and the macro bar are lower than a finger, and
        // the stage leaves them what they lack.
        const float foot = at.field + at.fieldH;
        at.field = std::max(at.field, kFinger - px(56.0f));
        at.row = std::min(at.row, height() + px(52.0f) - 1.5f * kFinger);
        at.fieldH = std::min(foot, at.row - 0.5f * kFinger) - at.field;
        return at;
    }

    std::array<visage::Frame*, 7> frames() {
        return {&field_, &strip_, &sources_, tone_[0], tone_[1], tone_[2], tone_[3]};
    }
    static void show(visage::Frame& frame, bool shown) {
        if (frame.isVisible() != shown)
            frame.setVisible(shown);
    }

    std::array<hba::kit::Tape*, 4> tone_{};
    HarmonicField& field_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace hx::ui
