// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"

#include "tf/filter_law.h"
#include "tf/shaper_law.h"
#include "tf/spectrum.h"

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

namespace tf::ui {

namespace {

using TouchChip = hba::kit::TouchAudition::Chip;

using hba::ui::colour::lerpArgb;
using hba::ui::colour::withAlpha;
using Id = ParamId;

class FormantField final : public visage::Frame, public Live {
  public:
    explicit FormantField(Context& ctx)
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
                    if (ctx_.model.bounceState() == BounceState::failed)
                        return "WAV failed. Retry bounce";
                    return ctx_.model.bounceState() == BounceState::needsCapture ? "Open Fseq to capture for WAV export"
                                                                                 : "Bounce and drag WAV stem";
                },
                [this, ci]() { activateChip(ci); });
            spot->setRow(&chipRow_);
            chipRow_.push_back(spot.get());
            addChild(spot.get());
            chipSpots_[static_cast<std::size_t>(ci)] = std::move(spot);
        }
    }

    ~FormantField() override {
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
        for (const auto value : ctx_.model.restParams().values)
            k.add(value);
        const auto seq = ctx_.model.sequence();
        if (seq != drawnSequence_) {
            drawnSequence_ = seq;
            redraw();
        }
        if (ctx_.model.get(Id::follow) > 0.f) {
            k.add(snap.live.jaw);
            k.add(snap.live.tongue);
            k.add(snap.live.level);
            k.add(snap.live.breath);
        }
        k.add(ctx_.model.get(Id::focus));
        k.add(ctx_.model.get(Id::voiceMode));
        k.add(static_cast<float>(hover_));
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
    int at(float x, float y) const {
        if (y < px(36) || y > height() - px(15))
            return -1;
        if (x < px(882))
            return 0;
        return y < px(218) ? 1 : -1;
    }
    static Id horizontal(int part) { return part ? Id::algorithm : Id::throat; }
    static Id vertical(int part) { return part ? Id::index : Id::focus; }

    // The depth axis samples one Fseq, back to front. The last row is the
    // sounding voice, including the onset, at the current clock position.
    static constexpr int slices = 43, bins = 385;
    std::array<visage::GraphData, slices> ribbons_{};
    static double hzAt(double u) { return 87.5 * std::exp2(u * 7.); }
    static float unitAt(double hz) { return static_cast<float>(std::log2(hz / 87.5) / 7.); }
    void ribbon(visage::Canvas& c, const Params& p, const Fseq& seq, const TelemetrySnapshot& v, float phase) {
        const float left = px(30), base = px(302), span = px(716), dx = px(111), dy = px(131), rise = px(114);
        const auto& theme = ctx_.theme;
        constexpr std::array freqs{125, 250, 500, 1000, 2000, 4000, 8000};
        constexpr std::array labels{"125", "250", "500", "1k", "2k", "4k", "8k"};
        for (std::size_t i = 0; i < freqs.size(); ++i) {
            const float x = left + span * unitAt(freqs[i]);
            c.setColor(theme.inkA(.105f));
            c.segment(x, base, x + dx, base - dy, px(1), false);
            tabular(c, ctx_, labels[i], x - px(18), px(312), px(15), 10, .54f, Weight::regular, visage::Font::kCenter,
                    px(36));
        }
        caps(c, ctx_, "HZ", left + span + px(5), px(312), px(15), .46f, 9);
        const bool once = p.choice(Id::seqMode) == static_cast<int>(SequenceMode::once);
        const auto now = v.active ? v.played : articulate(p, seq, phase, v.live);
        const auto peaks = formants(p, now, v.active ? v.ageSeconds : 60.);
        static const auto hz = [] {
            std::array<double, bins> result{};
            for (int i = 0; i < bins; ++i)
                result[static_cast<std::size_t>(i)] = hzAt(static_cast<double>(i) / (bins - 1));
            return result;
        }();
        for (int row = slices - 1; row >= 0; --row) {
            const auto d = static_cast<float>(row) / (slices - 1);
            const float x = left + d * dx, y = base - d * dy;
            const auto atPhase = once ? std::min(1.f, phase + d) : phase - d;
            const auto articulation = row == 0 ? now : articulate(p, seq, atPhase, v.live);
            const auto bands = row == 0 ? peaks : formants(p, articulation);
            auto& line = ribbons_[static_cast<std::size_t>(row)];
            if (line.numPoints() != bins)
                line.setNumPoints(bins);
            std::array<double, bins> power{};
            for (const auto& band : bands) {
                const Skirt shape(band.skirt);
                for (std::size_t i = 0; i < power.size(); ++i) {
                    const auto a = band.voiced * profile(band, shape, hz[i]);
                    power[i] += a * a;
                }
            }
            for (int bin = 0; bin < bins; ++bin) {
                const auto sum = power[static_cast<std::size_t>(bin)];
                line[bin] = 1.f - static_cast<float>(std::min(
                                      1., .99 * std::pow(sum * articulation.level * articulation.level, .245)));
            }
            const auto colour = lerpArgb(0xff54fddau, 0xff8475fdu, d);
            c.setColor(0x7c060f16u);
            c.graphFill(line, x, y - rise, span, rise, 1.f);
            c.setColor(withAlpha(colour, row == 0 ? .2f : .043f));
            c.graphFill(line, x, y - rise, span, rise, 1.f);
            c.graphLine(line, x, y - rise, span, rise, px(row == 0 ? 7.f : 3.6f));
            c.setColor(row == 0 ? 0xffbbfff5u : withAlpha(colour, .77f - .43f * d));
            c.graphLine(line, x, y - rise, span, rise, px(row == 0 ? 2.f : 1.1f));
            if (articulation.breath > .045f || (row == 0 && v.active)) {
                for (std::size_t j = 0; j < 8; ++j) {
                    const auto& band = bands[j];
                    const auto density = static_cast<float>(band.noise) * articulation.level;
                    if (density < .01f)
                        continue;
                    const auto f = noiseCenter(band, frictionScale(p[Id::friction]), v.sampleRate);
                    const auto amplitude = std::min(1.f, density * 2.8f);
                    for (int n = 0; n < 5; ++n) {
                        const float seed = static_cast<float>(j * 313 + static_cast<std::size_t>(row * 47 + n * 17));
                        const float u = unitAt(f) + .04f * std::sin(seed * 1.831f);
                        if (u < 0 || u > 1)
                            continue;
                        const float lift = amplitude * (.64f + .35f * std::cos(seed * 2.345f));
                        c.setColor(withAlpha(0xffd5b9ffu, .22f + amplitude * .68f));
                        c.circle(x + span * u, y - lift * rise, px(.85f + 1.2f * amplitude));
                    }
                }
            }
        }
        if (!v.active || v.fundamentalHz <= 0.)
            return;
        // At the bottom of a bend several harmonics can land on one pixel.
        // Limit the number of projected partials per operator to the design width.
        const auto stride = std::max(1., std::ceil(11200. / v.fundamentalHz / 716.));
        for (std::size_t i = 0; i < peaks.size(); ++i) {
            const Skirt shape(peaks[i].skirt);
            const auto offset = p[Id::metal] * kMetalShifts[i] * v.fundamentalHz;
            for (int j = 0; j < 716; ++j) {
                const double f = (1. + j * stride) * v.fundamentalHz;
                if (f + offset > 11200. || f >= .45 * v.sampleRate)
                    break;
                if (f + offset < 87.5)
                    continue;
                const auto weight = peaks[i].voiced * profile(peaks[i], shape, f);
                if (weight < .008)
                    continue;
                const float magnitude = static_cast<float>(std::min(1., std::sqrt(weight * now.level)));
                vline(c, left + span * unitAt(f + offset), base - rise * magnitude, rise * magnitude, px(1.25f),
                      withAlpha(0xffbafff8u, .35f * magnitude));
            }
        }
    }

    // Two projected rows of nodes. Each connection uses the actual interpolation
    // weight of the noise source feeding that carrier.
    void constellation(visage::Canvas& c, const Params& p, const Peaks& peaks) {
        const auto& t = ctx_.theme;
        auto node = [this](int i, bool noise) {
            const float u = static_cast<float>(i) / 7.f;
            const float bend = std::sin(u * static_cast<float>(hba::dsp::kPi));
            return visage::Point{px(921 + u * 274), px(noise ? 162.f + 31 * bend : 102.f - 31 * bend)};
        };
        caps(c, ctx_, "VOICED", px(905), px(45), px(12), .82f, 8.5f, visage::Font::kLeft, 0, ember());
        caps(c, ctx_, "NOISE", px(905), px(201), px(12), .82f, 8.5f, visage::Font::kLeft, 0, ice());
        constexpr std::array names{"PAIRED", "NEIGHBOUR", "MIRROR", "SHARED"};
        const float alg = p[Id::algorithm];
        const int step = std::min(2, static_cast<int>(alg * 3.f));
        const auto a = static_cast<std::size_t>(step);
        const float mix = alg * 3.f - static_cast<float>(step);
        const auto label =
            mix < .015f ? std::string(names[a])
                        : (mix > .985f ? std::string(names[a + 1]) : std::string(names[a]) + "  /  " + names[a + 1]);
        // Beside NOISE: above, the longest pair of names runs through the numbers.
        caps(c, ctx_, label, px(1211), px(201), px(12), .66f, 8.5f, visage::Font::kRight, 0);
        for (int i = 0; i < 8; ++i) {
            const auto r = routing(i, alg);
            const auto point = node(i, false);
            const auto connect = [&](int source, float amount) {
                if (amount <= 0.f)
                    return;
                const auto from = node(source, true);
                const float strength = amount * (.3f + .68f * p[Id::index]);
                c.setColor(withAlpha(ice(), strength * .23f));
                c.segment(from.x, from.y, point.x, point.y, px(5.f), true);
                c.setColor(visage::Brush::vertical(
                    visage::Gradient(withAlpha(ember(), strength), withAlpha(ice(), strength))));
                c.segment(from.x, from.y, point.x, point.y, px(1.45f), true);
            };
            connect(r.from, 1.f - static_cast<float>(r.mix));
            connect(r.to, static_cast<float>(r.mix));
        }
        for (int i = 0; i < 8; ++i) {
            const auto& peak = peaks[static_cast<std::size_t>(i)];
            for (bool noise : {false, true}) {
                const auto pt = node(i, noise);
                const float amount = static_cast<float>(std::min(1., std::sqrt(noise ? peak.noise : peak.voiced)));
                const float size = px(3.f + 7.f * amount);
                const auto color = noise ? ice() : ember();
                for (int n = 3; n > 0; --n) {
                    c.setColor(withAlpha(color, .037f + .065f * amount));
                    const float radius = size + px(3.f * static_cast<float>(n));
                    c.circle(pt.x - radius, pt.y - radius, 2.f * radius);
                }
                c.setColor(withAlpha(color, .52f + .47f * amount));
                c.circle(pt.x - size, pt.y - size, 2.f * size);
                c.setColor(t.inkA(.89f));
                c.circle(pt.x - .44f * size, pt.y - .44f * size, .88f * size);
            }
            const auto v = node(i, false);
            tabular(c, ctx_, std::to_string(i + 1), v.x - px(9), v.y - px(28), px(13), 9.5f, .66f, Weight::regular,
                    visage::Font::kCenter, px(18));
        }
    }
    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float w = width(), h = height();
        const auto& snap = ctx_.model.visuals();
        const auto& p = ctx_.model.playedParams();
        const auto seq = ctx_.model.sequence();
        const float phase = snap.active ? snap.seqPhase : p[Id::seqPhase];
        const auto art = snap.active ? snap.played : articulate(p, seq, phase, snap.live);
        const auto peaks = formants(p, art, snap.active ? snap.ageSeconds : 60.);
        canvas.setColor(visage::Brush::vertical(visage::Gradient(0xff10161bu, 0xff080c10u)));
        canvas.roundedRectangle(0, 0, w, h, px(8));
        caps(canvas, ctx_, "FORMANT RIBBON", px(16), px(10), px(14), .8f, 9.3f);
        for (int i = 0; i < 3; i++) {
            const float x = px(158.f + 91.f * static_cast<float>(i));
            caps(canvas, ctx_, "F" + std::to_string(i + 1), x, px(10), px(14), .65f, 9.f, visage::Font::kLeft, 0,
                 ember());
            tabular(canvas, ctx_,
                    std::to_string(static_cast<int>(std::round(peaks[static_cast<std::size_t>(i)].hz))) + " Hz",
                    x + px(21), px(10), px(14), 11, .91f);
        }
        caps(canvas, ctx_, hover_ == 0 ? "THROAT   /   FOCUS" : (hover_ == 1 ? "ALGORITHM   /   FM INDEX" : "FSEQ"),
             px(470), px(10), px(14), .64f, 9.f);
        if (hover_ < 0) {
            hline(canvas, px(521), px(17), px(189), px(1), t.inkA(.22f));
            hline(canvas, px(521), px(17), px(189 * phase), px(1.4f), ember());
            canvas.setColor(ember());
            canvas.circle(px(518 + 189 * phase), px(14), px(6));
        }
        hline(canvas, 0, px(34), w, px(1), t.inkA(.1f));
        vline(canvas, px(882), px(45), px(286), px(1), t.inkA(.09f));
        ribbon(canvas, p, seq, snap, phase);
        constellation(canvas, p, peaks);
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
                if (bState == BounceState::needsCapture) {
                    label = "CAPTURE";
                } else if (bState == BounceState::rendering) {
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
        if (hoverChip_ == 0) {
            ctx_.hoverTip(
                *this, static_cast<int>(ParamId::touchPlay),
                "A press on the ribbon plays the chord when Touch Play is on. Shift-click or the wheel picks it "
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
                          "Pick the notes for Hold, Touch and WAV. Poly plays the chord together. An arp plays it one "
                          "note at a time.");
        } else if (hoverChip_ == barsChip) {
            ctx_.hoverTip(*this, -1,
                          "Choose how many bars WAV plays before release, using the host tempo and meter. Up to 120 "
                          "seconds before release.");
        } else if (hoverChip_ == 2 && ctx_.model.bounceState() == BounceState::needsCapture) {
            ctx_.hoverTip(
                *this, -1,
                "Open Fseq to capture a cycle. For offline WAV, Follow and any modulation to it must be off.");
        } else if (hoverChip_ == 2) {
            if (ctx_.model.bounceState() == BounceState::idle)
                ctx_.model.prepareWavBounce(false);
            ctx_.hoverTip(*this, -1,
                          "Drag the selected phrase as a stereo WAV, including its release. Click to render again.");
        } else if (hover_ >= 0) {
            ctx_.hoverTip(
                *this, static_cast<int>(horizontal(hover_)),
                hover_ == 1 ? "Drag across to change the noise routing and up for stronger FM."
                            : "Drag across to shift the throat and up to focus the peaks. Double-click to reset both.");
        } else
            ctx_.leaveTip(*this);
    }

    void mouseExit(const visage::MouseEvent&) override {
        hoverChip_ = -1;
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
                if (ctx_.model.bounceState() == BounceState::needsCapture) {
                    ctx_.setFocus(Focus::sequence);
                    return;
                }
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
            change(a, startX_ + dx / 274.f, xOpen_);
        if (yOpen_ || std::abs(dy) > 2.f)
            change(b, startY_ + dy / 182.f, yOpen_);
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
        const float delta = hba::kit::WheelSteps::notches(e) * .05f;
        ctx_.settle(id);
        ctx_.model.beginNudge(id);
        ctx_.model.set(id, clampValue(spec(id), ctx_.model.get(id) + delta));
        ctx_.model.end(id);
        return true;
    }

  private:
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
            if (ctx_.model.bounceState() == BounceState::needsCapture)
                ctx_.setFocus(Focus::sequence);
            else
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

    Fseq drawnSequence_{};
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
        static constexpr const char* kNames[kStationCount] = {"Fseq",     "Mouth", "Pairs", "Filter 1", "Shaper",
                                                              "Filter 2", "Play",  "Space", "Pattern"};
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
        for (auto id : summaryIds)
            k.add(ctx_.model.get(id));
        k.add(static_cast<float>(ctx_.pair));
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
        static constexpr const char* kTitles[kStationCount] = {"FSEQ",     "MOUTH", "PAIRS", "FILTER 1", "SHAPER",
                                                               "FILTER 2", "PLAY",  "SPACE", "PATTERN"};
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

    static constexpr std::array summaryIds{Id::seqLength,  Id::throat,    Id::index,   Id::filt1Model, Id::driveMode,
                                           Id::filt2Model, Id::voiceMode, Id::echoMix, Id::patternMode};
    std::string summaryFor(int i) const {
        if (i == 2)
            return "Pair " + std::to_string(ctx_.pair + 1);
        const auto id = summaryIds[static_cast<std::size_t>(i)];
        return ctx_.model.format(id, ctx_.model.get(id));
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
        : Panel(ctx), field_(add<FormantField>(ctx)), strip_(add<StationStrip>(ctx)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::fltEnv), static_cast<int>(ModSource::modEnv),
                                    static_cast<int>(ModSource::vel), static_cast<int>(ModSource::key),
                                    static_cast<int>(ModSource::wheel), static_cast<int>(ModSource::pressure),
                                    static_cast<int>(ModSource::slide), hba::kit::kNoSource})) {
        constexpr std::array ids{Id::algorithm, Id::index, Id::throat, Id::focus};
        constexpr std::array names{"ALGORITHM", "FM INDEX", "THROAT", "FOCUS"};
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto id = static_cast<int>(ids[i]);
            auto& tape = add<hba::kit::Tape>(ctx, id, names[i]);
            tape.setCompact(true);
            tape.setLive([&model = ctx.model, id] { return model.played(id); });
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
    FormantField& field_;
    StationStrip& strip_;
    hba::kit::SourceStrip& sources_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace tf::ui
