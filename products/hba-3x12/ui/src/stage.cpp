// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"

#include "hx/filter_law.h"
#include "hx/shaper_law.h"
#include "hx/spectrum.h"

#include <hba/kit/controls.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/touch.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace hx::ui {

namespace {

using TouchChip = hba::kit::TouchAudition::Chip;

using hba::ui::colour::lerpArgb;
using hba::ui::colour::withAlpha;
using Id = ParamId;

class HarmonicField final : public visage::Frame, public Live {
  public:
    explicit HarmonicField(Context& ctx)
        : ctx_(ctx), touch_(ctx.model, {.touchPlay = static_cast<int>(ParamId::touchPlay), .chords = 4, .chord = 0},
                            [this](bool on, int chord) { ctx_.model.setTouchPlay(on, root_, chord); }) {
        ctx_.live.push_back(this);
        for (int ci = 0; ci < static_cast<int>(chips_.size()); ++ci) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, ci]() -> std::string {
                    if (ci == 0)
                        return std::string("Touch Play, ") + (touch_.enabled() ? "on, " : "off, ") +
                               chordNames[static_cast<std::size_t>(touch_.chord())];
                    if (ci == 1)
                        return touch_.held() ? "Hold audition chord, on" : "Hold audition chord, off";
                    if (ci == pitchChip)
                        return "Audition root " + hba::core::midiNoteName(root_);
                    if (ci == chordChip)
                        return std::string("Audition chord, ") + chordNames[static_cast<std::size_t>(touch_.chord())];
                    if (ci == barsChip)
                        return "Export length, " + lengthLabel();
                    return "Bounce and drag WAV stem";
                },
                [this, ci]() { activateChip(ci); });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(ci)] = std::move(spot);
        }
    }

    ~HarmonicField() override {
        endDrag();
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void resized() override {
        layoutChips();
        for (std::size_t i = 0; i < chipSpots_.size(); ++i) {
            const auto& c = chips_[i];
            if (chipSpots_[i])
                chipSpots_[i]->setBounds(c.x, c.y, c.w, c.h);
        }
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
        k.add(static_cast<float>(drag_));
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
    float laneHeight() const { return (height() - px(68)) / 3; }
    float laneTop(std::size_t band) const { return px(38) + static_cast<float>(band) * laneHeight(); }
    float fieldEnd() const { return width() - px(350); }
    int at(float x, float y) const {
        if (y < px(38) || y >= height() - px(30))
            return -1;
        if (x >= fieldEnd())
            return y < px(225) ? 3 : -1;
        return std::clamp(static_cast<int>((y - px(38)) / laneHeight()), 0, 2);
    }
    static Id horizontal(int part) { return part == 3 ? Id::shear : kRateIds[static_cast<std::size_t>(part)]; }
    static Id vertical(int part) { return part == 3 ? Id::split : kGainIds[static_cast<std::size_t>(part)]; }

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
        const bool hot = (drag_ >= 0 ? drag_ : hover_) == static_cast<int>(band);
        const auto rate = static_cast<int>(std::round(p[kRateIds[band]]));
        const float gain = p[kGainIds[band]];
        const float share = p[Id::split];
        const float x0 = px(158), w = fieldEnd() - x0 - px(22);
        if (hot) {
            c.setColor(withAlpha(colour, .052f));
            c.roundedRectangle(px(5), y, fieldEnd() - px(10), h, px(5));
        }
        constexpr std::array labels{"LOW", "MID", "HIGH"};
        constexpr std::array hints{"3 – 7", "8 – 20", "21 – 128"};
        caps(c, ctx_, labels[band], px(16), cy - px(18), px(13), .92f, 10, visage::Font::kLeft, 0, colour);
        text(c, ctx_, hints[band], px(16), cy + px(2), px(56), px(16), 11, .60f);
        tabular(c, ctx_, std::to_string(rate), px(74), cy - px(26), px(32), 27, .99f, Weight::medium,
                visage::Font::kCenter, px(65));
        tabular(c, ctx_, ctx_.model.format(kGainIds[band], gain), px(73), cy + px(9), px(15), 10.5f, .72f,
                Weight::regular, visage::Font::kCenter, px(67), colour);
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
        return fieldEnd() + px(22 + 310 * positions[static_cast<std::size_t>(i)]);
    }

    void drawHarmonics(visage::Canvas& c, const Params& p, const TelemetrySnapshot& snap) {
        const auto& t = ctx_.theme;
        const float left = partialX(0), span = partialX(kHarmonics) - left;
        const float top = px(69), base = px(176), h = base - top;
        vline(c, fieldEnd(), px(46), height() - px(62), px(1), t.inkA(.12f));
        const bool voice = snap.activeVoices > 0;
        const auto peaks = voice ? snap.harmonics : previewHarmonics(p, 0.);
        caps(c, ctx_, "PARTIALS", left, px(43), px(16), .9f, 10);
        if (probe_ >= 0) {
            const float value = peaks[static_cast<std::size_t>(probe_)];
            char readout[40];
            if (value > 0)
                std::snprintf(readout, sizeof(readout), "#%d    %+.1f dB", probe_ + 1, 20. * std::log10(double(value)));
            else
                std::snprintf(readout, sizeof(readout), "#%d    Silent", probe_ + 1);
            tabular(c, ctx_, readout, left, px(43), px(16), 12, 1, Weight::medium, visage::Font::kRight, span);
            vline(c, (partialX(probe_) + partialX(probe_ + 1)) * .5f, top, h, px(1), t.inkA(.55f));
        } else {
            caps(c, ctx_, voice ? "VOICE  /  A + B" : "PREVIEW  /  A + B", left, px(43), px(16), .62f, 9,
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
        const float cy = px(205);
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
        caps(canvas, ctx_, "HARMONICS", px(16), px(10), px(14), .64f, 9);
        caps(canvas, ctx_, "BEATS PER BAR", px(158), px(10), px(14), .85f, 10);
        if (snap.active) {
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
        if (hover_ >= 0 || drag_ >= 0) {
            const bool spectrum = (drag_ >= 0 ? drag_ : hover_) == 3;
            caps(canvas, ctx_, spectrum ? "↔  SHEAR      ↕  SPLIT" : "↔  RATE      ↕  GAIN", px(334), px(10), px(14),
                 .80f, 9, visage::Font::kLeft, 0, t.ink);
        }
        hline(canvas, 0, px(34), w, px(1), t.inkA(.10f));
        for (std::size_t b = 0; b < 3; ++b)
            drawBand(canvas, b, p, snap);
        drawHarmonics(canvas, p, snap);
        const float by = h - px(23);
        caps(canvas, ctx_, p[Id::split] >= .999f ? "BAR SYNC" : (p[Id::split] > .001f ? "BLEND" : "FREE DETUNE"),
             px(16), by, px(14), .65f, 9);
        for (int i = 0; i <= 4; ++i) {
            const float x = px(158) + (fieldEnd() - px(180)) * static_cast<float>(i) / 4;
            tabular(canvas, ctx_, std::to_string(i * 25) + "%", x - px(20), by, px(15), 10, .52f, Weight::regular,
                    visage::Font::kCenter, px(40));
        }
        if (snap.activeVoices > 0) {
            const bool poly = p.choice(Id::voiceMode) == static_cast<int>(VoiceMode::poly);
            const std::string count = poly ? std::to_string(snap.activeVoices) + " / 12" : "";
            caps(canvas, ctx_, count, px(773), px(10), px(14), .78f, 9);
            float x = px(532);
            for (const auto& voice : snap.voices) {
                if (!voice.active || voice.ampEnv <= .01f || x < px(368) || hover_ >= 0 || drag_ >= 0)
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
            bool active = false;
            unsigned activeCol = t.accent;
            std::string label = c.label;
            if (ci == 0) {
                active = touchOn;
                label = touchOn ? "TOUCH ON" : "TOUCH OFF";
            } else if (ci == 1) {
                active = touch_.held();
                activeCol = ice();
            } else if (ci == 2) {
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
            caps(canvas, ctx_, label, c.x, c.y + ctx_.px(5.0f), ctx_.px(10.0f), active ? 0.98f : (hov ? 0.88f : 0.62f),
                 8.0f, visage::Font::kCenter, c.w, active ? activeCol : t.ink);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverChip_ = chipAt(e.position.x, e.position.y);
        hover_ = at(e.position.x, e.position.y);
        probe_ = -1;
        if (hover_ == 3 && e.position.y >= px(64) && e.position.y <= px(196) && e.position.x >= partialX(0) &&
            e.position.x < partialX(kHarmonics)) {
            probe_ = 0;
            while (probe_ + 1 < kHarmonics && e.position.x >= partialX(probe_ + 1))
                ++probe_;
        }
        if (hoverChip_ == 0) {
            ctx_.hoverTip(*this, static_cast<int>(ParamId::touchPlay),
                          "A press on a band plays the chord when Touch Play is on. Shift-click or the wheel picks it "
                          "(Note / m7 / M7 / 9th).");
        } else if (hoverChip_ == 1) {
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
        } else if (hoverChip_ == 2) {
            if (ctx_.model.bounceState() == BounceState::idle)
                ctx_.model.prepareWavBounce(false);
            ctx_.hoverTip(*this, -1,
                          "Drag the selected phrase as a stereo WAV, including its release. Click to render again.");
        } else if (hover_ >= 0) {
            ctx_.hoverTip(*this, static_cast<int>(horizontal(hover_)),
                          hover_ == 3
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
        if (drag_ >= 0 || wavPressed_)
            return;
        ctx_.hideTip();
        const int chip = chipAt(e.position.x, e.position.y);
        if (chip >= 0) {
            if (chip == 0 || chip == 1) {
                touch_.chipDown(chip == 0 ? TouchChip::play : TouchChip::hold, e, ctx_, *this);
                return;
            }
            if (!e.isLeftButton())
                return;
            if (chip == 2) {
                wavPressed_ = true;
                wavDragged_ = false;
                wavPressAt_ = e.position;
                if (ctx_.model.bounceState() == BounceState::idle || ctx_.model.bounceState() == BounceState::failed)
                    ctx_.model.prepareWavBounce(false);
                redraw();
                return;
            }
            activateChip(chip);
            return;
        }

        const int zone = at(e.position.x, e.position.y);
        if (zone < 0)
            return;
        const auto a = horizontal(zone), b = vertical(zone);
        if (e.shouldTriggerPopup())
            return hba::kit::showAxesMenu(ctx_, *this, static_cast<int>(a), static_cast<int>(b), e.position);
        if (!e.isLeftButton())
            return;
        drag_ = zone;
        ctx_.settle(a);
        ctx_.settle(b);
        if (e.repeat_click_count >= 2) {
            ctx_.model.beginPair(a, b);
            ctx_.model.set(a, spec(a).def);
            ctx_.model.set(b, spec(b).def);
            ctx_.model.endPair(a, b);
            drag_ = -1;
            return;
        }
        start_ = e.position;
        startX_ = ctx_.model.get(a);
        startY_ = ctx_.model.get(b);
        fine_ = e.isShiftDown();
        touch_.press();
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
        if (drag_ < 0)
            return;
        const float scale = px(fine_ ? 5.f : 1.f);
        const float dx = (e.position.x - start_.x) / scale;
        const float dy = (start_.y - e.position.y) / scale;
        const auto a = horizontal(drag_), b = vertical(drag_);
        const auto change = [this](Id id, float value, bool& open) {
            const float next = clampValue(spec(id), value);
            if (!open) {
                if (next == ctx_.model.get(id))
                    return;
                if (xOpen_ || yOpen_)
                    ctx_.model.beginJoined(id);
                else
                    ctx_.model.begin(id);
                open = true;
            }
            ctx_.model.set(id, next);
        };
        if (xOpen_ || std::abs(dx) > 2.f)
            change(a, startX_ + dx / (drag_ == 3 ? 128.f : 30.f), xOpen_);
        if (yOpen_ || std::abs(dy) > 2.f)
            change(b, startY_ + dy / (drag_ == 3 ? 162.f : 5.f), yOpen_);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        touch_.mouseUp(e);
        if (!e.isLeftButton() && !e.isCancelled())
            return;
        if (wavPressed_) {
            const bool click = !wavDragged_ && !e.isCancelled() && chipAt(e.position.x, e.position.y) == 2;
            wavPressed_ = false;
            wavDragged_ = false;
            if (click)
                ctx_.model.prepareWavBounce(true);
            redraw();
            return;
        }
        endDrag();
    }

    void endDrag() {
        if (drag_ < 0)
            return;
        if (xOpen_)
            ctx_.model.end(horizontal(drag_));
        if (yOpen_)
            ctx_.model.end(vertical(drag_));
        xOpen_ = yOpen_ = false;
        drag_ = -1;
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (drag_ >= 0 || wavPressed_)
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
        if (chip == 0 || chip == 1 || chip == chordChip) {
            if (touch_.wheel(e.wheel_delta_y))
                redraw();
            return true;
        }
        const int part = at(e.position.x, e.position.y);
        if (part < 0)
            return false;
        const auto id = e.isShiftDown() ? vertical(part) : horizontal(part);
        const bool counted = part != 3 && !e.isShiftDown(); // a band's beats a bar are whole
        const float turn = counted ? static_cast<float>(wheelSteps_.step(e)) : hba::kit::WheelSteps::notches(e);
        if (turn == 0.f)
            return true;
        const float delta = turn * (part == 3 ? .05f : 1.f);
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

    void layoutChips() {
        const float ch = ctx_.px(20.0f);
        const float cy = ctx_.px(7.0f);
        const float gap = ctx_.px(5.0f);
        float rx = width() - ctx_.px(10.0f);
        const float wWav = ctx_.px(68.0f);
        const float wHold = ctx_.px(44.0f);
        const float wPlay = ctx_.px(80.0f);
        rx -= wWav;
        chips_[2] = {rx, cy, wWav, ch, "WAV"};
        rx -= (gap + wHold);
        chips_[1] = {rx, cy, wHold, ch, "HOLD"};
        rx -= (gap + wPlay);
        chips_[0] = {rx, cy, wPlay, ch, "PLAY"};
        for (int i = barsChip; i >= pitchChip; --i) {
            const float w = px(i == chordChip ? 62.f : (i == barsChip ? 57.f : 47.f));
            rx -= gap + w;
            chips_[static_cast<std::size_t>(i)] = {rx, cy, w, ch};
        }
    }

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
        if (chip == 0) {
            touch_.togglePlay();
            redraw();
        } else if (chip == 1) {
            touch_.toggleHold();
            redraw();
        } else if (chip >= pitchChip) {
            auditionMenu(chip);
        } else if (chip == 2) {
            ctx_.model.prepareWavBounce(true);
        }
    }

    int chipAt(float x, float y) {
        layoutChips();
        for (int i = 0; i < static_cast<int>(chips_.size()); ++i) {
            const auto& c = chips_[static_cast<std::size_t>(i)];
            if (x >= c.x && x <= c.x + c.w && y >= c.y && y <= c.y + c.h)
                return i;
        }
        return -1;
    }

    int probe_ = -1;
    std::array<visage::GraphData, 2> scope_{};
    std::array<Mesh, 3> meshes_{};
    visage::Point start_{};
    int drag_ = -1, hover_ = -1;
    float startX_ = 0, startY_ = 0;
    bool fine_ = false, xOpen_ = false, yOpen_ = false;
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

class StationStrip final : public visage::Frame, public Live {
  public:
    explicit StationStrip(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        static constexpr const char* kNames[kStationCount] = {
            "Clocks", "Oscillators", "Filter 1", "Shaper", "Filter 2", "Envelopes", "Space", "Arpeggiator", "Vowel"};
        for (int i = 0; i < kStationCount; ++i) {
            auto spot = std::make_unique<hba::kit::Hotspot>(
                ctx_,
                [this, i]() -> std::string {
                    const bool active = (static_cast<int>(ctx_.focus) == i);
                    return std::string(kNames[i]) + " deck" + (active ? ", open" : "");
                },
                [this, i]() {
                    ctx_.openStation(static_cast<Focus>(i));
                    redraw();
                });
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

    void resized() override {
        layoutTabs();
        const float h = height();
        for (std::size_t i = 0; i < tabSpots_.size(); ++i) {
            const auto& tab = tabs_[i];
            if (tabSpots_[i])
                tabSpots_[i]->setBounds(tab.x, ctx_.px(2.0f), tab.w, h - ctx_.px(4.0f));
        }
    }

    void tick() override {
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
        layoutTabs();
        for (int i = 0; i < kStationCount; ++i) {
            const auto& tab = tabs_[static_cast<std::size_t>(i)];
            const bool active = (static_cast<int>(ctx_.focus) == i);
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
            text(canvas, ctx_, sub, tab.x + ctx_.px(8.0f), ctx_.px(19.0f), tab.w - ctx_.px(12.0f), ctx_.px(13.0f), 9.5f,
                 active ? 0.78f : 0.42f);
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
        if (e.isLeftButton() && idx >= 0 && idx < kStationCount) {
            ctx_.openStation(static_cast<Focus>(idx));
            redraw();
        }
    }

  private:
    struct Tab {
        float x = 0.0f, w = 0.0f;
        const char* title = "";
    };

    void layoutTabs() {
        const float w = width();
        const float gap = ctx_.px(5.0f);
        const float tabW = (w - static_cast<float>(kStationCount - 1) * gap) / static_cast<float>(kStationCount);
        static constexpr const char* kTitles[kStationCount] = {"CLOCKS", "OSC A + B", "FILTER 1", "SHAPER", "FILTER 2",
                                                               "ENV",    "SPACE",     "ARP",      "VOWEL"};
        float x = 0.0f;
        for (int i = 0; i < kStationCount; ++i) {
            tabs_[static_cast<std::size_t>(i)] = {x, tabW, kTitles[i]};
            x += tabW + gap;
        }
    }

    int tabAt(float px) {
        layoutTabs();
        for (int i = 0; i < kStationCount; ++i)
            if (px >= tabs_[static_cast<std::size_t>(i)].x &&
                px <= tabs_[static_cast<std::size_t>(i)].x + tabs_[static_cast<std::size_t>(i)].w)
                return i;
        return -1;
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
    std::vector<hba::kit::Hotspot*> tabRow_{};
    int hovered_ = -1;
    float drawnKey_ = -1.0f;
};

// ============================================================================
// STAGE CONTAINER PANEL
// ============================================================================
class StagePanel final : public Panel {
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

    void resized() override {
        field_.setBounds(px(24), px(12), px(1232), px(346));
        for (std::size_t i = 0; i < tone_.size(); ++i)
            tone_[i]->setBounds(px(i % 2 == 0 ? 928 : 1096), px(i < 2 ? 242 : 297), px(142), px(46));
        const float sw = std::min(px(590.0f), sources_.contentWidth());
        strip_.setBounds(px(24.0f), px(366.0f), std::min(px(707.f), px(1218.f) - sw), px(38.0f));
        sources_.setBounds(px(1256.0f) - sw, px(373.0f), sw, px(26.0f));
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    std::array<hba::kit::Tape*, 4> tone_{};
    HarmonicField& field_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace hx::ui
