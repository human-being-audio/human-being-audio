// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The hit picture: Kick Stencil's kick as frequency over time, the way it is built.
// - The ground is the next hit as set, rendered and measured (dt/hit.h, dt/hit_render.h): its energy cell by cell,
//   the layer in focus in Kick Stencil's light over the rest of the hit in faint ink. The core and the impact are each
//   rendered alone through the whole chain; they add up to the sum except where the ceiling holds its peaks.
// - Over it, the lines dt/kick.h draws, as played: the fundamental's sweep with its Berger glide, the partials or
//   modes, the cavity, the beater's partials, the FM knock's carrier and the noise band, each fading to its -60 dB
//   point, with handles on them: the sweep's end for Length and Tune, its start for Punch, the noise's band for
//   its tone and decay.
// - A playhead at the engine's own time since the hit.
#include "hit_view.h"

#include "played.h"

#include <hba/kit/hit.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace dt::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::hit::dbText;
using hba::kit::hit::hzText;
using hba::kit::hit::timeText;
using Layer = HitPicture::Layer;

constexpr double kFloorDb = -60.0; // what the lines show: 60 dB under their own peak

// A level in dB above the floor as an opacity, 0..1.
float presence(double db) {
    const double t = std::clamp((db - kFloorDb) / -kFloorDb, 0.0, 1.0);
    return static_cast<float>(std::pow(t, 1.4));
}

double toDb(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-9)); }

// Click x the slot's click x Force x the Click band: whether the impact plays at all.
double impactAmount(const Hit& h) { return h.v(ParamId::clickAmt) * h.slot.click * h.force * h.v(ParamId::clickLevel); }

class HitView final : public Panel {
  public:
    HitView(Context& ctx, std::function<Layer()> focus)
        : Panel(ctx), focus_(std::move(focus)),
          ground_(add<hba::kit::hit::Layer>(
              ctx, [this](visage::Canvas& canvas) { paintGround(canvas); },
              [this] {
                  const auto picture = context_.model.hitPicture();
                  return static_cast<float>(focus_()) * 13.0f + axisSeconds() * 101.0f +
                         (picture ? static_cast<float>(picture->key % 1000003u) : -1.0f);
              })),
          graph_(add<Graph>(ctx)), playhead_(add<hba::kit::hit::Playhead>(
                                       ctx, graph_, [this] { return axisSeconds(); },
                                       [&ctx] {
                                           const auto& v = ctx.model.visuals(); // the engine's own clock
                                           return v.sounding ? v.sinceHit : -1.0f;
                                       })) {
        setName("The hit");
        build();
    }

    void resized() override {
        ground_.setBounds(0.0f, 0.0f, width(), height());
        graph_.setBounds(0.0f, 0.0f, width(), height());
        playhead_.setBounds(0.0f, 0.0f, width(), height());
    }

  private:
    // The time axis: long enough for the next hit as set (everything stops at its end), in the kit's steps; it
    // holds still while a handle is dragged, so the pointer and the value keep agreeing.
    float unfrozenAxisSeconds() const {
        return hba::kit::hit::axisSeconds(static_cast<float>(restHit(context_).lengthSec * 1.08 + 0.005));
    }
    float axisSeconds() const {
        if (!graph_.held() && context_.now - frozenAt_ >= 0.25)
            frozenSeconds_ = unfrozenAxisSeconds();
        return frozenSeconds_;
    }
    Axis timeAxis() const { return hba::kit::hit::timeAxis(axisSeconds()); }
    // Keep the drag's axis briefly after release so a rapid follow-up click lands on the same scale.
    void hold() { frozenAt_ = context_.now; }

    void build() {
        auto& g = graph_;
        auto& ctx = context_;
        g.setInsets(40.0f, 22.0f, 6.0f, 18.0f);
        g.plotOnly = true;
        g.animate = [&ctx] { return ctx.model.sounding(); };
        g.watch = [this] { return playedKey(context_) + static_cast<float>(focus_()) * 13.0f + axisSeconds() * 7.0f; };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paintLines(canvas, graph); };
        g.describe = [this](visage::Point u) { return describeAt(u); };
        const Axis freq = hba::kit::hit::frequencyAxis();

        // The sweep's end: across sets Length, up and down Tune, each as it plays (through the slot, Tight, Zero-X
        // and the routes), so the stored values are the ones that land the end where the pointer is.
        auto end = hba::kit::handle(ctx.model, "Length  \xc2\xb7  Tune", ParamId::lengthMs, ParamId::tuneHz);
        end.place = [this, freq](bool played) {
            const Hit h = played ? playedHit(context_) : restHit(context_);
            return visage::Point{timeAxis().unit(static_cast<float>(h.lengthSec)),
                                 freq.unit(static_cast<float>(h.baseHz))};
        };
        end.pick = [this, freq](visage::Point u) {
            hold();
            const double semis = restHit(context_).slot.tuneSt;
            context_.model.set(ParamId::tuneHz,
                               storeFor(context_, ParamId::tuneHz, freq.value(u.y) * std::exp2(-semis / 12.0)));
            // After Tune: with Zero-X the end snaps to the new pitch's crossings.
            context_.model.set(ParamId::lengthMs, lengthForEnd(context_, timeAxis().value(u.x)));
        };
        g.addHandle(std::move(end));

        // The sweep's start (with its glide at the first sample): Punch.
        auto punch = hba::kit::handleY(ctx.model, "Punch", ParamId::punchAmt);
        punch.place = [this, freq](bool played) {
            const Hit h = played ? playedHit(context_) : restHit(context_);
            return visage::Point{timeAxis().unit(0.0004f), freq.unit(static_cast<float>(h.pitchAt(0.0)))};
        };
        punch.pick = [this, freq](visage::Point u) {
            hold();
            const Hit h = restHit(context_);
            const double target = freq.value(u.y) / h.glideAt(0.0);
            double lo = 0.0, hi = 1.0;
            for (int i = 0; i < 40; ++i) {
                const double mid = 0.5 * (lo + hi);
                const double start = kick::pitchHz(h.pitch, 0.0, h.baseHz, h.endY,
                                                   kick::sweepOctaves(h.v(ParamId::pitchDepth), mid, h.force));
                (start < target ? lo : hi) = mid;
            }
            context_.model.set(ParamId::punchAmt, storeFor(context_, ParamId::punchAmt, 0.5 * (lo + hi)));
        };
        g.addHandle(std::move(punch));

        // The noise: its band's centre (its tone) where it has fallen 60 dB (its decay).
        auto noise = hba::kit::handle(ctx.model, "Noise  \xc2\xb7  decay", ParamId::noiseDecayMs, ParamId::noiseHz);
        noise.place = [this, freq](bool played) {
            const Hit h = played ? playedHit(context_) : restHit(context_);
            const double fc = kick::noiseFilterHz(h.v(ParamId::noiseHz), context_.model.sampleRate());
            // Where its band ends: its decay, or the hit's end if that comes first (everything stops there).
            return visage::Point{
                timeAxis().unit(static_cast<float>(std::min(h.v(ParamId::noiseDecayMs) * 0.001, h.lengthSec))),
                freq.unit(static_cast<float>(fc))};
        };
        noise.pick = [this, freq](visage::Point u) {
            hold();
            context_.model.set(ParamId::noiseDecayMs,
                               storeFor(context_, ParamId::noiseDecayMs, timeAxis().value(u.x) * 1000.0));
            context_.model.set(ParamId::noiseHz, storeFor(context_, ParamId::noiseHz, freq.value(u.y)));
        };
        g.addHandle(std::move(noise));
    }

    // The ground: the hit as rendered and measured, as a heat map, the layer in focus in the light; then the grid
    // and its labels over it.
    void paintGround(visage::Canvas& canvas) {
        const Graph& g = graph_;
        const float seconds = axisSeconds();
        const Axis time = hba::kit::hit::timeAxis(seconds);
        const auto picture = context_.model.hitPicture();
        const Layer focus = focus_();
        if (picture) {
            const auto& p = *picture;
            if (focus == HitPicture::sum) {
                hba::kit::hit::paintHeat(canvas, g, time, p.db[HitPicture::sum], p.seconds, ramp_);
            } else {
                hba::kit::hit::paintHeat(canvas, g, time, p.db[HitPicture::sum], p.seconds, hba::kit::hit::faintRamp());
                hba::kit::hit::paintHeat(canvas, g, time, p.db[static_cast<std::size_t>(focus)], p.seconds, ramp_);
            }
        }
        hba::kit::drawGrid(canvas, g, time, hba::kit::hit::timeLines(seconds), hba::kit::hit::frequencyAxis(),
                           hba::kit::frequencyLines(30.0f, 20000.0f));
        std::string caption = "The hit";
        if (!picture) {
            caption += "  \xc2\xb7  rendering";
        } else if (focus != HitPicture::sum) {
            caption +=
                focus == HitPicture::core ? "  \xc2\xb7  core alone, through the shaper" : "  \xc2\xb7  impact alone";
            // The layers add to the sum only where the ceiling lets them: say how closely, when it holds.
            if (picture->residualDb > -60.0f) {
                char buf[96];
                std::snprintf(buf, sizeof buf,
                              "  \xc2\xb7  the ceiling holds the sum: the layers add to it within %.0f dB",
                              static_cast<double>(picture->residualDb));
                caption += buf;
            }
        }
        hba::kit::drawCaption(canvas, g, caption);
    }

    // The lines the formulas draw, as played while a hit sounds; the layer in focus in full ink.
    void paintLines(visage::Canvas& canvas, Graph& g) {
        const auto& t = context_.theme;
        const Hit h = playedHit(context_);
        const double fs = context_.model.sampleRate();
        const Axis time = timeAxis(), freq = hba::kit::hit::frequencyAxis();
        const Layer focus = focus_();
        const float line = std::max(1.0f, px(1.6f));
        const auto weight = [focus](Layer layer, float whole) {
            return focus == HitPicture::sum ? whole : (focus == layer ? 0.95f : 0.16f);
        };
        // The envelope's peak, so each line fades by its level under its own start.
        constexpr int kSteps = 180;
        const double end = std::min(h.lengthSec, static_cast<double>(time.max));
        double envPeak = 1.0e-9;
        for (int i = 0; i <= 200; ++i)
            envPeak = std::max(envPeak, h.envelopeAt(h.lengthSec * i / 200.0));

        // The core: the fundamental, its partials or modes, and the cavity.
        const float coreWeight = weight(HitPicture::core, 0.62f), partialWeight = weight(HitPicture::core, 0.3f);
        {
            const float endU = time.unit(static_cast<float>(end));
            float x0 = 0.0f, y0 = 0.0f;
            std::vector<Line> before;
            std::vector<float> beforeY;
            for (int i = 0; i <= kSteps; ++i) {
                const double s = time.value(endU * static_cast<float>(i) / kSteps);
                const float x = g.toX(time.unit(static_cast<float>(s)));
                const float y = g.toY(freq.unit(static_cast<float>(h.pitchAt(s))));
                const double env = h.envelopeAt(s) / envPeak;
                const auto lines = coreLines(h, s, fs);
                if (i > 0) {
                    const float level = presence(toDb(env));
                    if (level > 0.01f) {
                        canvas.setColor(t.inkA(coreWeight * level));
                        canvas.segment(x0, y0, x, y, line * 1.15f, true);
                    }
                    for (std::size_t j = 0; j < std::min(lines.size(), before.size()); ++j) {
                        if (lines[j].index != before[j].index)
                            continue;
                        const float partial = presence(toDb(lines[j].level * env));
                        if (partial < 0.02f)
                            continue;
                        canvas.setColor(t.inkA(partialWeight * partial));
                        canvas.segment(x0, beforeY[j], x, g.toY(freq.unit(static_cast<float>(lines[j].hz))),
                                       line * 0.8f, true);
                    }
                }
                x0 = x;
                y0 = y;
                before = lines;
                beforeY.clear();
                for (const auto& l : lines)
                    beforeY.push_back(g.toY(freq.unit(static_cast<float>(l.hz))));
            }
            const double cavity = h.v(ParamId::cavityQ);
            if (cavity > 0.01) {
                const float y = g.toY(freq.unit(static_cast<float>(h.v(ParamId::cavityHz))));
                for (int i = 0; i < 48; ++i) {
                    const double s0 = end * i / 48.0, s1 = end * (i + 1) / 48.0;
                    const float level = presence(toDb(h.envelopeAt(s0) / envPeak)) * static_cast<float>(cavity);
                    if (level < 0.01f)
                        continue;
                    canvas.setColor(t.inkA(partialWeight * level));
                    const float xa = g.toX(time.unit(static_cast<float>(s0))),
                                xb = g.toX(time.unit(static_cast<float>(s1)));
                    canvas.rectangle(xa, y - line * 0.4f, std::max(1.0f, xb - xa), line * 0.8f);
                }
            }
        }

        // The impact: the beater's partials, the FM knock's carrier and the noise band, each to its -60 dB point.
        if (impactAmount(h) > 1.0e-4) {
            const float impactWeight = weight(HitPicture::impact, 0.42f);
            const auto beater = kick::beaterSpectrum(static_cast<BeaterType>(h.p.choice(ParamId::beaterType)),
                                                     h.v(ParamId::beaterHard));
            const double beaterEnd = std::min(h.lengthSec, kick::beaterSeconds(beater));
            const double beaterFc = kick::beaterFilterHz(h.v(ParamId::beaterTone), fs);
            for (int i = 0; i < beater.count; ++i) {
                const auto& part = beater.partials[static_cast<std::size_t>(i)];
                const float y = g.toY(freq.unit(static_cast<float>(part.hz)));
                // As loud as the beater's low-pass lets it through, and fading at its own rate.
                const double through = toDb(std::abs(kick::svfLowpass(part.hz, beaterFc, kick::kBeaterQ, fs)));
                constexpr int kParts = 16;
                for (int k = 0; k < kParts; ++k) {
                    const double s0 = beaterEnd * k / kParts, s1 = beaterEnd * (k + 1) / kParts;
                    const double db =
                        through + (beater.diracWidthMs > 0.0 ? 0.0 : toDb(std::exp(-s0 * 1000.0 / part.tauMs)));
                    const float level = presence(db);
                    if (level < 0.01f)
                        break;
                    canvas.setColor(t.inkA(impactWeight * level));
                    const float xa = g.toX(time.unit(static_cast<float>(s0))),
                                xb = g.toX(time.unit(static_cast<float>(s1)));
                    canvas.rectangle(xa, y - line * 0.5f, std::max(1.0f, xb - xa), line);
                }
            }
            const double fmEnd =
                h.v(ParamId::fmDepth) > 1.0e-4 ? std::min(h.lengthSec, h.v(ParamId::fmDecayMs) * 0.001) : 0.0;
            if (fmEnd > 0.0) {
                constexpr int kParts = 48;
                float x0 = 0.0f, y0 = 0.0f;
                for (int k = 0; k <= kParts; ++k) {
                    const double s = fmEnd * k / kParts;
                    const float x = g.toX(time.unit(static_cast<float>(s)));
                    const float y = g.toY(
                        freq.unit(static_cast<float>(kick::fmCarrierHz(h.sweepAt(s), s, h.v(ParamId::fmDecayMs), fs))));
                    const float level = presence(-60.0 * s / std::max(1.0e-4, h.v(ParamId::fmDecayMs) * 0.001));
                    if (k > 0 && level > 0.01f) {
                        canvas.setColor(t.inkA(impactWeight * 0.8f * level));
                        canvas.segment(x0, y0, x, y, line * 0.8f, true);
                    }
                    x0 = x;
                    y0 = y;
                }
            }
            if (h.v(ParamId::noiseLevel) > 1.0e-4) {
                const double noiseEnd = std::min(h.lengthSec, h.v(ParamId::noiseDecayMs) * 0.001);
                const auto [lo, hi] = noiseBand(h);
                constexpr int kParts = 40;
                for (int k = 0; k < kParts; ++k) {
                    const double s0 = noiseEnd * k / kParts, s1 = noiseEnd * (k + 1) / kParts;
                    const float level = presence(-60.0 * s0 / std::max(1.0e-4, h.v(ParamId::noiseDecayMs) * 0.001));
                    if (level < 0.01f)
                        break;
                    canvas.setColor(t.inkA(impactWeight * 0.7f * level));
                    const float xa = g.toX(time.unit(static_cast<float>(s0))),
                                xb = g.toX(time.unit(static_cast<float>(s1)));
                    for (const double f : {lo, hi}) {
                        if (f <= hba::dsp::hit::kLowHz * 1.01 || f >= hba::dsp::hit::kHighHz * 0.99)
                            continue; // an open end (LP's bottom, HP's top) is no edge
                        canvas.rectangle(xa, g.toY(freq.unit(static_cast<float>(f))) - line * 0.3f,
                                         std::max(1.0f, xb - xa), line * 0.6f);
                    }
                }
            }
        }
    }

    std::pair<double, double> noiseBand(const Hit& h) const {
        const double fs = context_.model.sampleRate();
        return kick::noiseBandHz(static_cast<NoiseMode>(h.p.choice(ParamId::noiseMode)),
                                 kick::noiseFilterHz(h.v(ParamId::noiseHz), fs),
                                 kick::noiseFilterQ(h.v(ParamId::noiseQ)), fs);
    }

    // What is under the pointer, named with its numbers from the formulas the lines are drawn from, so the picture
    // explains how the kick is built; elsewhere, what the render measured there.
    std::string describeAt(visage::Point u) {
        const Hit h = playedHit(context_);
        const double fs = context_.model.sampleRate();
        const Axis time = timeAxis(), freq = hba::kit::hit::frequencyAxis();
        const double s = time.value(u.x), f = freq.value(u.y);
        const auto near = [f](double target, double octaves) {
            return target > 0.0 && std::abs(std::log2(f / target)) < octaves;
        };
        char buf[192];
        if (s <= h.lengthSec) {
            const double f0 = h.pitchAt(s);
            if (near(f0, 0.14)) {
                std::snprintf(buf, sizeof buf,
                              "Pitch at %s  %s %s  \xc2\xb7  from %s to %s %s, within a semitone by %s",
                              timeText(s).c_str(), hzText(f0).c_str(), noteNameForHz(static_cast<float>(f0)).c_str(),
                              hzText(h.pitchAt(0.0)).c_str(), hzText(h.baseHz).c_str(),
                              noteNameForHz(static_cast<float>(h.baseHz)).c_str(), timeText(settleSeconds(h)).c_str());
                return buf;
            }
            for (const auto& l : coreLines(h, s, fs))
                if (l.level > kick::kMinus60 && near(l.hz, 0.06)) {
                    std::snprintf(buf, sizeof buf, "%s at %s  %s  %s against the fundamental's sine (before the bands)",
                                  lineName(h.core(), l.index).c_str(), timeText(s).c_str(), hzText(l.hz).c_str(),
                                  dbText(toDb(l.level)).c_str());
                    return buf;
                }
            if (h.v(ParamId::cavityQ) > 0.01 && near(h.v(ParamId::cavityHz), 0.06)) {
                std::snprintf(buf, sizeof buf, "Cavity  %s %s  \xc2\xb7  Q %.1f, %.0f%% into the body",
                              hzText(h.v(ParamId::cavityHz)).c_str(),
                              noteNameForHz(static_cast<float>(h.v(ParamId::cavityHz))).c_str(),
                              kick::cavityQ(h.v(ParamId::cavityQ)), 100.0 * kick::cavityMix(h.v(ParamId::cavityQ)));
                return buf;
            }
            if (impactAmount(h) > 1.0e-4) {
                const auto beater = kick::beaterSpectrum(static_cast<BeaterType>(h.p.choice(ParamId::beaterType)),
                                                         h.v(ParamId::beaterHard));
                const double beaterEnd = std::min(h.lengthSec, kick::beaterSeconds(beater));
                for (int i = 0; i < beater.count; ++i)
                    if (s <= beaterEnd * 1.2 && near(beater.partials[static_cast<std::size_t>(i)].hz, 0.08)) {
                        std::snprintf(buf, sizeof buf, "%s beater  %s  \xc2\xb7  the attack's first %s",
                                      hba::kit::choiceName(context_, static_cast<int>(ParamId::beaterType)).c_str(),
                                      hzText(beater.partials[static_cast<std::size_t>(i)].hz).c_str(),
                                      timeText(beaterEnd).c_str());
                        return buf;
                    }
                const double fmEnd = std::min(h.lengthSec, h.v(ParamId::fmDecayMs) * 0.001);
                if (h.v(ParamId::fmDepth) > 1.0e-4 && s <= fmEnd &&
                    near(kick::fmCarrierHz(h.sweepAt(s), s, h.v(ParamId::fmDecayMs), fs), 0.08)) {
                    std::snprintf(buf, sizeof buf, "FM knock  %s at %s  \xc2\xb7  gone by %s",
                                  hzText(kick::fmCarrierHz(h.sweepAt(s), s, h.v(ParamId::fmDecayMs), fs)).c_str(),
                                  timeText(s).c_str(), timeText(fmEnd).c_str());
                    return buf;
                }
                const double noiseEnd = std::min(h.lengthSec, h.v(ParamId::noiseDecayMs) * 0.001);
                if (h.v(ParamId::noiseLevel) > 1.0e-4 && s <= noiseEnd) {
                    const auto [lo, hi] = noiseBand(h);
                    if (f >= lo && f <= hi) {
                        std::snprintf(buf, sizeof buf, "Noise  %s to %s  \xc2\xb7  %s at %s, gone by %s",
                                      hzText(lo).c_str(), hzText(hi).c_str(),
                                      dbText(-60.0 * s / std::max(1.0e-4, h.v(ParamId::noiseDecayMs) * 0.001)).c_str(),
                                      timeText(s).c_str(), timeText(noiseEnd).c_str());
                        return buf;
                    }
                }
            }
        }
        // Nothing drawn there: what the render measured, in the layer in focus.
        const auto picture = context_.model.hitPicture();
        if (!picture || s > picture->seconds)
            return {};
        const auto& p = *picture;
        const int column =
            std::clamp(static_cast<int>(std::sqrt(s / p.seconds) * HitPicture::kColumns), 0, HitPicture::kColumns - 1);
        const int row =
            std::clamp(static_cast<int>(std::log(f / hba::dsp::hit::kLowHz) /
                                        std::log(hba::dsp::hit::kHighHz / hba::dsp::hit::kLowHz) * HitPicture::kRows),
                       0, HitPicture::kRows - 1);
        const Layer focus = focus_();
        const double db = p.at(focus, column, row);
        if (db <= kFloorDb)
            return {};
        static constexpr std::array<const char*, HitPicture::layerCount> kNames{"Core", "Impact", "The hit"};
        std::snprintf(buf, sizeof buf, "%s  %s at %s, %s", kNames[static_cast<std::size_t>(focus)], dbText(db).c_str(),
                      hzText(f).c_str(), timeText(s).c_str());
        return buf;
    }

    std::function<Layer()> focus_;
    const visage::Gradient ramp_ = hba::kit::hit::heatRamp(kHue);
    hba::kit::hit::Layer& ground_;
    Graph& graph_;
    hba::kit::hit::Playhead& playhead_;
    double frozenAt_ = -1.0e9;
    mutable float frozenSeconds_ = 0.25f;
};

} // namespace

std::unique_ptr<Panel> makeHitView(Context& context, std::function<HitPicture::Layer()> focus) {
    return std::make_unique<HitView>(context, std::move(focus));
}

} // namespace dt::ui
