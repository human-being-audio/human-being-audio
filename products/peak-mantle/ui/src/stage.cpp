// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Peak Mantle's stage:
//   - Left hero (Waveform Horizon Graph): rolling 128-column peak horizon plotting incoming raw spikes (faded ink,
//     with translucent shave cap above ceiling), post-chirp dispersed peaks (Ice Cyan), final clipped & limited
//     output ridge (Solar Amber), momentary BS.1770-4 loudness ribbon (Emerald), horizontal Ceiling & Clip Threshold
//     guides, and two direct-manipulation handles (Clip Drive x Threshold, and Ceiling).
//   - Right hero (24-Band Bark Masking & BS.1770-4 Loudness Panel): live 24-band critical-band level + Zwicker/
//     Johnston masking threshold ticks + Emerald-masked vs Amber/Alert audible distortion headroom bars, 4-cell
//     BS.1770-4 loudness strip (Short-Term, Integrated, PSR, Chirp Crest Delta), and tactile Auto-Gain & Delta toggles.
//   - Bottom strip: five live stations (Chirp, Multiband, Clip, Limit, Output) with mini curves and readouts.
#include "panels.h"
#include "pictures.h"

#include <hba/dsp/bark_masking.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace cr::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::Hotspot;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kHeroY = 50.0f, kHeroH = 246.0f;
constexpr float kHorizonX = kMarginX, kHorizonW = 816.0f;
constexpr float kBarkX = kHorizonX + kHorizonW + 16.0f, kBarkW = kMarginX + kStageW - kBarkX;
constexpr float kMiniY = 312.0f, kMiniH = 36.0f, kStationLine = 360.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Chirp", Focus::chirp},
    {"Multiband", Focus::multiband},
    {"Clip", Focus::clip},
    {"Limit", Focus::limit},
    {"Output", Focus::output},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

float linearPeakToDb(float p) { return p > 1.0e-5f ? 20.0f * std::log10(p) : -96.0f; }

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::chirp:
        if (!flagOf(ctx, ParamId::chirpOn))
            return "Bypassed";
        return choiceText(ctx, ParamId::chirpOrder) + "-ord  " + pct(m.get(ParamId::dispersion));
    case Focus::multiband:
        return "Depth " + pct(m.get(ParamId::ottDepth)) + "  " + m.format(ParamId::ottTilt, m.get(ParamId::ottTilt));
    case Focus::clip:
        if (!flagOf(ctx, ParamId::clipOn))
            return "Bypassed";
        return choiceText(ctx, ParamId::clipMode) + "  " + m.format(ParamId::clipDrive, m.get(ParamId::clipDrive));
    case Focus::limit:
        if (!flagOf(ctx, ParamId::limitOn))
            return "Bypassed";
        return m.format(ParamId::ceiling, m.get(ParamId::ceiling)) + "  " +
               m.format(ParamId::limRelease, m.get(ParamId::limRelease));
    case Focus::output:
        if (flagOf(ctx, ParamId::delta))
            return "Delta  " + m.format(ParamId::outputGain, m.get(ParamId::outputGain));
        return pct(m.get(ParamId::mix)) + (flagOf(ctx, ParamId::autoGain) ? " auto  " : " mix  ") +
               m.format(ParamId::outputGain, m.get(ParamId::outputGain));
    default:
        return {};
    }
}

void panelBackground(visage::Canvas& canvas, const Context& ctx, float x, float y, float w, float h) {
    const auto& t = ctx.theme;
    canvas.setColor(visage::Brush::vertical(visage::Color(t.inkA(0.035f)), visage::Color(t.inkA(0.012f))));
    canvas.roundedRectangle(x, y, w, h, ctx.px(6.0f));
    canvas.setColor(t.inkA(0.07f));
    canvas.roundedRectangleBorder(x, y, w, h, ctx.px(6.0f), 1.0f);
}

class HorizonPicture {
  public:
    HorizonPicture(Context& ctx, std::shared_ptr<Pictured> pictured) : ctx_(ctx), pictured_(std::move(pictured)) {}

    void attach(Graph& g) {
        g.setInsets(38.0f, 30.0f, 16.0f, 20.0f);
        g.plotOnly = true;

        // Handle 1: Clip Drive (X) x Clip Threshold (Y)
        {
            auto h = hba::kit::handle(ctx_.model, "Clip Drive & Threshold", ParamId::clipDrive, ParamId::clipThresh);
            h.follow = true;
            h.place = [this](bool played) {
                const Pictures& p = played ? pictured_->now() : pictured_->rest();
                const float ux = std::clamp(0.10f + 0.56f * static_cast<float>(p.clipDriveDb / 24.0), 0.08f, 0.72f);
                const float uy = kHorizonAxis.unit(static_cast<float>(p.clipThreshDb));
                return visage::Point{ux, uy};
            };
            h.pick = [this](visage::Point u) {
                const double drive = std::clamp((static_cast<double>(u.x) - 0.10) / 0.56 * 24.0, 0.0, 24.0);
                const double thresh = std::clamp(static_cast<double>(kHorizonAxis.value(u.y)), -18.0, 0.0);
                ctx_.model.set(ParamId::clipDrive, ctx_.model.throughRoutes(ParamId::clipDrive, drive));
                ctx_.model.set(ParamId::clipThresh, ctx_.model.throughRoutes(ParamId::clipThresh, thresh));
            };
            g.addHandle(std::move(h));
        }

        // Handle 2: Mastering Ceiling Horizon (Y at right side of horizon)
        {
            auto h = hba::kit::handleY(ctx_.model, "Ceiling", ParamId::ceiling);
            h.follow = true;
            h.place = [this](bool played) {
                const Pictures& p = played ? pictured_->now() : pictured_->rest();
                return visage::Point{0.91f, kHorizonAxis.unit(static_cast<float>(p.ceilingDb))};
            };
            h.pick = [this](visage::Point u) {
                const double ceil = std::clamp(static_cast<double>(kHorizonAxis.value(u.y)), -12.0, 0.0);
                ctx_.model.set(ParamId::ceiling, ctx_.model.throughRoutes(ParamId::ceiling, ceil));
            };
            g.addHandle(std::move(h));
        }

        g.watch = [this] {
            const auto& e = ctx_.model.visuals().engine;
            const bool active = ctx_.model.sounding();
            Key k;
            k(ctx_.model.wiredKey())(pictured_->key())(active ? 1.0 : 0.0)(active ? static_cast<double>(e.horizonSeq)
                                                                                  : 0.0)(
                flagOf(ctx_, ParamId::delta) ? 1.0 : 0.0)(flagOf(ctx_, ParamId::autoGain) ? 1.0 : 0.0);
            return k.asFloat();
        };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paint(canvas, graph); };
        g.describe = [this](visage::Point unit) {
            const float db = kHorizonAxis.value(unit.y);
            const auto& e = ctx_.model.visuals().engine;
            if (!ctx_.model.sounding()) {
                char buf[64];
                std::snprintf(buf, sizeof buf, "%.1f dBFS  \xc2\xb7  Ceiling %.1f dB", static_cast<double>(db),
                              pictured_->now().ceilingDb);
                return std::string(buf);
            }
            const int col = std::clamp(static_cast<int>(std::lround(unit.x * static_cast<float>(kHorizonHistory - 1))),
                                       0, kHorizonHistory - 1);
            const int idx = (e.horizonHead + 1 + col) % kHorizonHistory;
            const float inDb = linearPeakToDb(e.horizonInPeak[static_cast<std::size_t>(idx)]);
            const float outDb = linearPeakToDb(e.horizonOutPeak[static_cast<std::size_t>(idx)]);
            char buf[80];
            std::snprintf(buf, sizeof buf, "in %.1f dB  \xe2\x86\x92  out %.1f dB  \xc2\xb7  %.1f LUFS",
                          static_cast<double>(inDb), static_cast<double>(outDb),
                          static_cast<double>(e.horizonLufs[static_cast<std::size_t>(idx)]));
            return std::string(buf);
        };
    }

  private:
    void paint(visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx_.theme;
        const Axis timeAxis{0.0f, 1.0f};
        const std::vector<hba::kit::GridLine> xLines{{0.0f, "-2s", true},
                                                     {0.25f, "-1.5s", false},
                                                     {0.5f, "-1s", false},
                                                     {0.75f, "-0.5s", false},
                                                     {1.0f, "NOW", true}};
        hba::kit::drawGrid(canvas, g, timeAxis, xLines, kHorizonAxis, horizonDbLines());
        hba::kit::drawCaption(
            canvas, g,
            "WAVEFORM HORIZON  \xc2\xb7  CHIRP  \xe2\x86\x92  OTT  \xe2\x86\x92  BARK CLIP  \xe2\x86\x92  CEILING");

        const Pictures& p = pictured_->now();
        const auto& eng = ctx_.model.visuals().engine;
        const bool sounding = ctx_.model.sounding();
        const bool deltaOn = flagOf(ctx_, ParamId::delta);

        // Soft ceiling headroom band (clipThresh .. ceiling)
        const float yCeil = g.toY(kHorizonAxis.unit(static_cast<float>(p.ceilingDb)));
        const float yThresh = g.toY(kHorizonAxis.unit(static_cast<float>(p.clipThreshDb)));
        const float yTop = g.plotY();
        if (p.limitOn) {
            canvas.setColor(hba::ui::colour::withAlpha(t.alert, 0.045f));
            canvas.rectangle(g.plotX(), yTop, g.plotW(), std::max(0.0f, yCeil - yTop));
        }
        if (p.clipOn && std::abs(yThresh - yCeil) > 1.0f) {
            const float yLo = std::min(yCeil, yThresh);
            const float yHi = std::max(yCeil, yThresh);
            canvas.setColor(hba::ui::colour::withAlpha(amberColour(), 0.055f));
            canvas.rectangle(g.plotX(), yLo, g.plotW(), yHi - yLo);
        }

        // Clip Threshold subtle dashed guide
        if (p.clipOn) {
            const float dash = g.px(5.0f), gap = g.px(4.0f);
            canvas.setColor(hba::ui::colour::withAlpha(amberColour(), 0.36f));
            for (float dx = g.plotX(); dx < g.plotX() + g.plotW(); dx += dash + gap) {
                const float w = std::min(dash, g.plotX() + g.plotW() - dx);
                canvas.rectangle(dx, yThresh - 0.5f, w, 1.0f);
            }
        }

        // Rolling 128-column waveform horizon when audio is playing
        if (sounding) {
            std::array<float, kHorizonHistory> inArr{}, chirpArr{}, outArr{}, lufsArr{};
            for (int i = 0; i < kHorizonHistory; ++i) {
                const auto idx = static_cast<std::size_t>((eng.horizonHead + 1 + i) % kHorizonHistory);
                const float inDb = std::clamp(linearPeakToDb(eng.horizonInPeak[idx]), kHorizonMinDb, kHorizonMaxDb);
                const float chDb = std::clamp(linearPeakToDb(eng.horizonChirpPeak[idx]), kHorizonMinDb, kHorizonMaxDb);
                const float outDb = std::clamp(linearPeakToDb(eng.horizonOutPeak[idx]), kHorizonMinDb, kHorizonMaxDb);
                const float lufs = std::clamp(eng.horizonLufs[idx], kHorizonMinDb, kHorizonMaxDb);
                inArr[static_cast<std::size_t>(i)] = inDb;
                chirpArr[static_cast<std::size_t>(i)] = chDb;
                outArr[static_cast<std::size_t>(i)] = outDb;
                lufsArr[static_cast<std::size_t>(i)] = lufs;

                // Translucent shaved peak bars wherever raw peak exceeded output ceiling
                if (inDb > outDb + 0.6f) {
                    const float x = g.toX(static_cast<float>(i) / static_cast<float>(kHorizonHistory - 1));
                    const float colW = std::max(1.5f, g.plotW() / static_cast<float>(kHorizonHistory));
                    const float yIn = g.toY(kHorizonAxis.unit(inDb));
                    const float yOut = g.toY(kHorizonAxis.unit(outDb));
                    canvas.setColor(hba::ui::colour::withAlpha(t.ink, 0.14f));
                    canvas.rectangle(x - colW * 0.5f, yIn, colW, std::max(1.0f, yOut - yIn));
                }
            }

            // 1. Raw input spikes (faded ghost outline)
            inTrace_.set(inArr, kHorizonMinDb, kHorizonMaxDb);
            inTrace_.draw(canvas, g, Look::ghost);

            // 2. Post-Chirp dispersed peaks (Ice Cyan)
            if (p.chirpOn && p.dispersion > 0.01) {
                chirpTrace_.setTint(chirpColour());
                chirpTrace_.set(chirpArr, kHorizonMinDb, kHorizonMaxDb);
                chirpTrace_.draw(canvas, g, Look::light, -1.0f, 0.78f);
            }

            // 3. Final output horizon crest (Solar Amber with warm fill)
            outTrace_.setTint(deltaOn ? t.alert : amberColour());
            outTrace_.set(outArr, kHorizonMinDb, kHorizonMaxDb);
            outTrace_.draw(canvas, g, Look::light, 0.0f, 0.96f);

            // 4. Momentary BS.1770-4 LUFS loudness ribbon (Emerald)
            lufsTrace_.setTint(maskColour());
            lufsTrace_.set(lufsArr, kHorizonMinDb, kHorizonMaxDb);
            lufsTrace_.draw(canvas, g, Look::light, -1.0f, 0.72f);
        }

        // Crisp horizontal Ceiling Horizon bar (always full prominence)
        hline(canvas, g.plotX(), yCeil, g.plotW(), std::max(1.2f, g.px(1.5f)),
              hba::ui::colour::withAlpha(p.limitOn ? amberColour() : t.ink, p.limitOn ? 0.88f : 0.35f));

        // Live stage reduction badges or Delta banner tucked cleanly along bottom-right floor
        const float badgeY = g.plotY() + g.plotH() - g.px(16.0f);
        if (deltaOn) {
            caps(canvas, ctx_, "DELTA  \xc2\xb7  AUDITIONING REMOVED PEAKS", g.plotX() + g.plotW() - g.px(250.0f),
                 badgeY, g.px(10.0f), 0.95f, 8.2f, visage::Font::kRight, g.px(244.0f), t.alert);
        } else if (sounding) {
            const float cRed = std::max(0.0f, eng.chirpCrestReductionDb);
            const float cShv = std::max(0.0f, eng.clipShaveDb);
            const float lGr = std::max(0.0f, eng.gainReductionDb);
            char badge[96];
            std::snprintf(badge, sizeof badge,
                          "CHIRP %s%.1f DB   \xc2\xb7   SHAVE %s%.1f DB   \xc2\xb7   LIM %s%.1f DB",
                          cRed >= 0.05f ? "-" : "", static_cast<double>(cRed), cShv >= 0.05f ? "-" : "",
                          static_cast<double>(cShv), lGr >= 0.05f ? "-" : "", static_cast<double>(lGr));
            caps(canvas, ctx_, badge, g.plotX() + g.plotW() - g.px(320.0f), badgeY, g.px(10.0f), 0.78f, 8.0f,
                 visage::Font::kRight, g.px(314.0f), t.ink);
        }

        // Handle tags
        const auto u0 = g.unitOf(0);
        text(canvas, ctx_, "CLIP", g.toX(u0.x) + g.px(9.0f), g.toY(u0.y) - g.px(16.0f), g.px(42.0f), g.px(13.0f), 9.0f,
             0.90f, Weight::semibold, visage::Font::kLeft, amberColour());
        const auto u1 = g.unitOf(1);
        text(canvas, ctx_, dbText(p.ceilingDb), g.toX(u1.x) - g.px(66.0f), g.toY(u1.y) - g.px(15.0f), g.px(56.0f),
             g.px(13.0f), 9.0f, 0.95f, Weight::semibold, visage::Font::kRight, amberColour());

        // Top-right trace legend
        float lx = g.plotX() + g.plotW();
        const auto legend = [&](const std::string& label, unsigned colour, float alpha) {
            const float w = hba::kit::capsWidth(ctx_, label, 8.0f);
            lx -= w;
            caps(canvas, ctx_, label, lx, g.px(10.0f), g.px(10.0f), alpha, 8.0f, visage::Font::kLeft, 0.0f, colour);
            lx -= g.px(12.0f);
        };
        legend("LUFS", maskColour(), 0.90f);
        legend("OUT", amberColour(), 0.95f);
        legend("CHIRP", chirpColour(), 0.92f);
        legend("RAW", hba::kit::kInk, 0.55f);
    }

    Context& ctx_;
    std::shared_ptr<Pictured> pictured_;
    Trace inTrace_, chirpTrace_, outTrace_, lufsTrace_;
};

// 24-Band Zwicker/Johnston Bark Masking Headroom Visualizer inside the right Stage hero.
// Clicking jumps straight to the Clip page.
class BarkMeter final : public visage::Frame, public Live {
  public:
    explicit BarkMeter(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        spot_ = std::make_unique<Hotspot>(
            ctx_,
            [this] {
                return "24-band Bark masking meter, open Clip page, Drive " +
                       ctx_.model.format(ParamId::clipDrive, ctx_.model.get(ParamId::clipDrive));
            },
            [this] { ctx_.setFocus(Focus::clip); });
        addChild(spot_.get());
    }
    ~BarkMeter() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void resized() override { spot_->setBounds(0.0f, 0.0f, width(), height()); }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = key();
        if (k != drawnKey_ || ctx_.model.sounding()) {
            spot_->sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = key();
        const auto& t = ctx_.theme;
        const auto& eng = ctx_.model.visuals().engine;
        const bool sounding = ctx_.model.sounding();
        const float maskBias = ctx_.model.played(static_cast<int>(ParamId::clipMasking));

        const float padL = ctx_.px(2.0f);
        const float padR = ctx_.px(2.0f);
        const float plotX = padL;
        const float plotW = std::max(1.0f, width() - padL - padR);
        const float plotY = ctx_.px(2.0f);
        const float plotH = std::max(1.0f, height() - ctx_.px(16.0f));
        const float gap = ctx_.px(2.0f);
        const float barW = std::max(2.0f, (plotW - gap * static_cast<float>(hba::dsp::kBarkCount - 1)) /
                                              static_cast<float>(hba::dsp::kBarkCount));

        // Subtle horizontal dB guides (-60, -30, 0 dBFS)
        for (float db : {-60.0f, -30.0f, 0.0f}) {
            const float u = std::clamp((db + 78.0f) / 78.0f, 0.0f, 1.0f);
            const float y = plotY + plotH * (1.0f - u);
            hline(canvas, plotX, y, plotW, 1.0f, t.inkA(db == 0.0f ? 0.14f : 0.05f));
        }

        for (int b = 0; b < hba::dsp::kBarkCount; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const float x = plotX + static_cast<float>(b) * (barW + gap);

            // Background well
            canvas.setColor(t.inkA(0.045f));
            canvas.rectangle(x, plotY, barW, plotH);

            if (sounding) {
                const float sigDb = std::clamp(eng.barkBandDb[ub], -78.0f, 0.0f);
                const float mskDb = std::clamp(eng.barkMaskDb[ub], -78.0f, 0.0f);
                const float headDb = eng.barkHeadroomDb[ub]; // > 0 means distortion is masked below threshold!

                const float sigU = (sigDb + 78.0f) / 78.0f;
                const float mskU = (mskDb + 78.0f) / 78.0f;

                // Signal bar (neutral ink)
                const float sigH = plotH * sigU;
                canvas.setColor(t.inkA(0.24f));
                canvas.rectangle(x, plotY + plotH - sigH, barW, sigH);

                // Masking headroom fill: Emerald when masked (>= 0 dB), Amber -> Alert if unmasked (< 0 dB)
                const float mskH = plotH * mskU;
                unsigned fillCol = maskColour();
                if (headDb < 0.0f) {
                    const float severity = std::clamp(-headDb / 10.0f, 0.0f, 1.0f);
                    fillCol = hba::ui::colour::lerpArgb(amberColour(), t.alert, severity);
                }
                canvas.setColor(hba::ui::colour::withAlpha(fillCol, 0.58f));
                canvas.rectangle(x, plotY + plotH - mskH, barW, mskH);

                // Crisp horizontal simultaneous masking threshold tick
                const float tickY = plotY + plotH - mskH;
                canvas.setColor(hba::ui::colour::withAlpha(fillCol, 0.96f));
                canvas.rectangle(x, tickY - ctx_.px(1.0f), barW, std::max(1.5f, ctx_.px(1.8f)));
            } else {
                // Calm resting view: exact Terhardt Absolute Threshold of Hearing curve across 24 Bark bands
                const double athDb = hba::dsp::terhardtAthDbfs(hba::dsp::kBarkCentersHz[ub]);
                const float u = std::clamp((static_cast<float>(athDb) + 78.0f) / 78.0f, 0.04f, 0.95f);
                const float h = plotH * u;
                canvas.setColor(hba::ui::colour::withAlpha(maskColour(), 0.16f + 0.14f * maskBias));
                canvas.rectangle(x, plotY + plotH - h, barW, h);
                canvas.setColor(hba::ui::colour::withAlpha(maskColour(), 0.45f + 0.25f * maskBias));
                canvas.rectangle(x, plotY + plotH - h - ctx_.px(0.8f), barW, std::max(1.0f, ctx_.px(1.2f)));
            }
        }

        // The centre frequencies of five of the bands
        const float labelY = plotY + plotH + ctx_.px(3.0f);
        for (const auto& [band, label] : {std::pair{0, "50"}, std::pair{5, "570"}, std::pair{12, "1.85k"},
                                          std::pair{18, "4.8k"}, std::pair{23, "15.5k"}}) {
            const float x = plotX + static_cast<float>(band) * (barW + gap);
            const auto align =
                band == 0 ? visage::Font::kLeft : (band == 23 ? visage::Font::kRight : visage::Font::kCenter);
            const float bx =
                band == 0 ? x : (band == 23 ? x + barW - ctx_.px(28.0f) : x + barW * 0.5f - ctx_.px(14.0f));
            text(canvas, ctx_, label, bx, labelY, ctx_.px(28.0f), ctx_.px(11.0f), 8.0f, 0.42f, Weight::regular, align);
        }
    }

  private:
    float key() {
        const auto& eng = ctx_.model.visuals().engine;
        const bool active = ctx_.model.sounding();
        Key k;
        k(ctx_.model.wiredKey())(active ? 1.0 : 0.0)(static_cast<double>(ctx_.model.played(
            static_cast<int>(ParamId::clipMasking))))(active ? static_cast<double>(eng.horizonSeq) : 0.0);
        return k.asFloat();
    }

    Context& ctx_;
    std::unique_ptr<Hotspot> spot_;
    float drawnKey_ = -1.0f;
};

class Stage final : public Panel {
  public:
    Stage(Context& ctx, std::shared_ptr<Pictured> pictured)
        : Panel(ctx), pictured_(std::move(pictured)), horizonPic_(ctx, pictured_) {
        setName("Stage");
        horizonGraph_ = &add<Graph>(ctx);
        horizonPic_.attach(*horizonGraph_);
        horizonGraph_->animate = [&ctx] { return ctx.model.sounding(); };

        barkMeter_ = &add<BarkMeter>(ctx);
        autoGain_ = &add<hba::kit::Toggle>(ctx, ParamId::autoGain, "Auto-Gain");
        delta_ = &add<hba::kit::Toggle>(ctx, ParamId::delta, "Delta");

        {
            std::vector<int> list;
            for (int m = 0; m < kModCount; ++m)
                list.push_back(static_cast<int>(modulatorSource(m)));
            for (const auto s : {ModSource::env, ModSource::key, ModSource::bend, ModSource::wheel, ModSource::slide,
                                 ModSource::pressure})
                list.push_back(static_cast<int>(s));
            list.push_back(hba::kit::kNoSource);
            sources_ = &add<hba::kit::SourceStrip>(ctx, std::move(list));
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

    void resized() override {
        horizonGraph_->setBounds(px(kHorizonX), px(kHeroY), px(kHorizonW), px(kHeroH));
        barkMeter_->setBounds(px(kBarkX + 14.0f), px(kHeroY + 26.0f), px(kBarkW - 28.0f), px(108.0f));
        autoGain_->setBounds(px(kBarkX + 14.0f), px(kHeroY + 212.0f), px(142.0f), px(22.0f));
        delta_->setBounds(px(kBarkX + 174.0f), px(kHeroY + 212.0f), px(140.0f), px(22.0f));
        sources_->setBounds(px(560.0f), px(12.0f), px(660.0f), px(26.0f));
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i)
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - colW * 0.5f, px(kMiniY - 4.0f), colW,
                                                              px(kStationLine + 44.0f - kMiniY));
    }

    void tick() override {
        const float k = drawKey();
        if (k != syncedKey_) {
            syncedKey_ = k;
            for (auto* s : stations_)
                s->sync();
        }
        bool moving = false;
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.06f) || moving;
        }
        if (moving || k != drawnKey_ || context_.model.sounding())
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = drawKey();
        for (const auto& [x, w] : {std::pair{kHorizonX, kHorizonW}, std::pair{kBarkX, kBarkW}})
            panelBackground(canvas, context_, px(x), px(kHeroY), px(w), px(kHeroH));

        caps(canvas, context_, "24-BAND BARK MASKING  \xc2\xb7  BS.1770-4", px(kBarkX + 14.0f), px(kHeroY + 10.0f),
             px(10.0f), 0.5f, 8.2f);
        drawLoudnessStrip(canvas);
        drawSummary(canvas);
        drawMinis(canvas);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = stationAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        if (hover_ != -1) {
            hover_ = -1;
            redraw();
        }
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const int st = stationAt(e.position.x, e.position.y);
        if (st >= 0)
            context_.setFocus(kStations[static_cast<std::size_t>(st)].focus);
    }

  private:
    float stationX(int i) const {
        return px(kMarginX + kStageW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }
    int stationAt(float x, float y) const {
        if (y < px(kMiniY - 6.0f) || y > px(kStationLine + 44.0f))
            return -1;
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const int i = static_cast<int>(std::floor((x - px(kMarginX)) / colW));
        return i >= 0 && i < kStationCount ? i : -1;
    }

    float drawKey() {
        auto& m = context_.model;
        Key k;
        k(static_cast<double>(context_.focus))(m.wiredKey())(m.sounding() ? 1.0 : 0.0)(pictured_->key());
        for (const auto id : {ParamId::chirpOn, ParamId::chirpOrder, ParamId::chirpPolarity, ParamId::clipMode,
                              ParamId::clipOn, ParamId::limitOn, ParamId::limAutoRel, ParamId::autoGain, ParamId::delta,
                              ParamId::latencyMode, ParamId::oversample, ParamId::mixLock})
            k(static_cast<double>(m.get(id)));
        const auto& v = m.visuals();
        for (const float db :
             {v.peakDbLeft, v.peakDbRight, v.inPeakDbLeft, v.inPeakDbRight, v.gainReductionDb, v.engine.shortTermLufs,
              v.engine.integratedLufs, v.engine.psrDb, v.engine.chirpCrestReductionDb})
            k(std::round(static_cast<double>(std::max(db, -90.0f)) * 10.0));
        return k.asFloat();
    }

    void drawLoudnessStrip(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const auto& eng = context_.model.visuals().engine;
        const bool sounding = context_.model.sounding();
        const float x0 = px(kBarkX + 14.0f);
        const float w = px(kBarkW - 28.0f);
        const float yTop = px(kHeroY + 144.0f);
        const float yBot = px(kHeroY + 200.0f);
        hline(canvas, x0, yTop, w, 1.0f, t.inkA(0.08f));
        hline(canvas, x0, yBot, w, 1.0f, t.inkA(0.08f));

        const float cellW = w * 0.25f;
        const auto fmtLufs = [&](float v) {
            if (!sounding || v <= -70.0f)
                return std::string("--");
            char buf[16];
            std::snprintf(buf, sizeof buf, "%.1f", static_cast<double>(v));
            return std::string(buf);
        };
        const auto fmtPos = [&](float v, bool minusIfPositive) {
            if (!sounding)
                return std::string("--");
            const float val = std::max(0.0f, v);
            char buf[16];
            std::snprintf(buf, sizeof buf, "%s%.1f", (minusIfPositive && val >= 0.05f) ? "-" : "",
                          static_cast<double>(val));
            return std::string(buf);
        };

        struct Metric {
            const char* label;
            std::string value;
            unsigned colour;
        };
        const std::array<Metric, 4> metrics{{
            {"ST LUFS", fmtLufs(eng.shortTermLufs), amberColour()},
            {"INT LUFS", fmtLufs(eng.integratedLufs), hba::kit::kInk},
            {"PSR DB", fmtPos(eng.psrDb, false), maskColour()},
            {"CHIRP \xce\x94", fmtPos(eng.chirpCrestReductionDb, true), chirpColour()},
        }};

        for (int i = 0; i < 4; ++i) {
            const auto& met = metrics[static_cast<std::size_t>(i)];
            const float cx = x0 + static_cast<float>(i) * cellW;
            if (i > 0)
                vline(canvas, cx, yTop + px(8.0f), yBot - yTop - px(16.0f), 1.0f, t.inkA(0.07f));
            caps(canvas, context_, met.label, cx, yTop + px(9.0f), px(10.0f), 0.48f, 7.6f, visage::Font::kCenter,
                 cellW);
            tabular(canvas, context_, met.value, cx, yTop + px(24.0f), px(18.0f), 13.5f, sounding ? 0.95f : 0.40f,
                    Weight::semibold, visage::Font::kCenter, cellW, sounding ? met.colour : hba::kit::kInk);
        }
    }

    void drawSummary(visage::Canvas& canvas) {
        auto& m = context_.model;
        std::string line;
        if (flagOf(context_, ParamId::chirpOn) && m.get(ParamId::dispersion) > 0.01f)
            line = "Chirp " + choiceText(context_, ParamId::chirpOrder) + " " + pct(m.get(ParamId::dispersion));
        else
            line = "Chirp Ready";
        if (m.get(ParamId::ottDepth) > 0.01f)
            line += "  \xc2\xb7  OTT " + pct(m.get(ParamId::ottDepth));
        if (flagOf(context_, ParamId::clipOn))
            line += "  \xc2\xb7  " + choiceText(context_, ParamId::clipMode) + " " +
                    m.format(ParamId::clipDrive, m.get(ParamId::clipDrive));
        if (flagOf(context_, ParamId::limitOn))
            line += "  \xc2\xb7  " + m.format(ParamId::ceiling, m.get(ParamId::ceiling));
        if (flagOf(context_, ParamId::delta))
            line += "  \xc2\xb7  Delta";
        text(canvas, context_, line, px(kMarginX), px(16.0f), px(485.0f), px(18.0f), 13.0f, 0.82f, Weight::medium);
    }

    void drawMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const Pictures& p = pictured_->now();
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const float w = colW - px(60.0f), h = px(kMiniH);
        const float line = std::max(1.0f, px(1.3f));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float bright = on ? 1.0f : lerp(0.5f, 0.85f, glow_[static_cast<std::size_t>(i)].value);
            const float x = stationX(i) - w * 0.5f, y = px(kMiniY);
            const auto curve = [&](const auto& values, float lo, float hi, unsigned colour) {
                auto& d = minis_[static_cast<std::size_t>(i)];
                const int n = static_cast<int>(values.size());
                if (d.numPoints() != n)
                    d.setNumPoints(n);
                for (int k = 0; k < n; ++k)
                    d[k] = std::clamp(1.0f - (values[static_cast<std::size_t>(k)] - lo) / (hi - lo), 0.04f, 0.96f);
                canvas.setColor(colour);
                canvas.graphLine(d, x, y, w, h, line);
            };
            switch (st.focus) {
            case Focus::chirp:
                curve(p.chirpGdMs, 0.0f, p.chirpMaxGdMs,
                      hba::ui::colour::withAlpha(p.chirpOn ? chirpColour() : t.ink, 0.92f * bright));
                break;
            case Focus::multiband: {
                // 3-band OTT live bidirectional bars (upward lift Emerald, downward compress Amber)
                const auto& eng = m.visuals().engine;
                const float midY = y + h * 0.5f;
                hline(canvas, x, midY, w, 1.0f, t.inkA(0.14f));
                const float bw = (w - px(16.0f)) / 3.0f;
                for (int b = 0; b < 3; ++b) {
                    const float bx = x + static_cast<float>(b) * (bw + px(8.0f));
                    const float gDb = m.sounding() ? eng.ottGainDb[static_cast<std::size_t>(b)]
                                                   : static_cast<float>(p.bandGainDb[static_cast<std::size_t>(b)]);
                    const float norm = std::clamp(gDb / 14.0f, -1.0f, 1.0f);
                    const float bh = std::max(px(2.0f), std::abs(norm) * (h * 0.46f));
                    const unsigned col = norm >= 0.0f ? maskColour() : amberColour();
                    canvas.setColor(hba::ui::colour::withAlpha(col, 0.85f * bright));
                    if (norm >= 0.0f)
                        canvas.rectangle(bx, midY - bh, bw, bh);
                    else
                        canvas.rectangle(bx, midY, bw, bh);
                }
                break;
            }
            case Focus::clip:
                curve(p.clipTransfer, -1.0f, 1.0f,
                      hba::ui::colour::withAlpha(p.clipOn ? amberColour() : t.ink, 0.92f * bright));
                break;
            case Focus::limit:
                curve(p.limiterTransferDb, kLimMinDb, kLimMaxDb,
                      hba::ui::colour::withAlpha(p.limitOn ? amberColour() : t.ink, 0.88f * bright));
                break;
            case Focus::output: {
                const auto& v = m.visuals();
                const auto bar = [&](float db, float row, unsigned colour) {
                    const float u = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
                    canvas.setColor(t.inkA(0.10f));
                    canvas.rectangle(x, y + row, w, px(3.0f));
                    canvas.setColor(colour);
                    canvas.rectangle(x, y + row, w * u, px(3.0f));
                };
                bar(std::max(v.inPeakDbLeft, v.inPeakDbRight), h * 0.25f, t.inkA(0.6f * bright));
                bar(std::max(v.peakDbLeft, v.peakDbRight), h * 0.62f,
                    hba::ui::colour::withAlpha(t.accent, 0.9f * bright));
                break;
            }
            default:
                break;
            }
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
            const float glow = glow_[static_cast<std::size_t>(i)].value;
            const float cx = stationX(i);
            if (on) {
                const unsigned accent = st.focus == Focus::chirp       ? chirpColour()
                                        : st.focus == Focus::multiband ? maskColour()
                                                                       : t.accent;
                canvas.setColor(accent);
                canvas.rectangle(cx - colW * 0.36f, y - px(1.0f), colW * 0.72f, px(2.0f));
            }
            text(canvas, context_, st.name, cx - colW * 0.5f, y + px(7.0f), colW, px(16.0f), 11.2f,
                 on ? 0.98f : lerp(0.58f, 0.88f, glow), on ? Weight::semibold : Weight::medium, visage::Font::kCenter);
            text(canvas, context_, stationValue(context_, st.focus), cx - colW * 0.5f, y + px(24.0f), colW, px(14.0f),
                 9.5f, on ? 0.72f : 0.40f, Weight::regular, visage::Font::kCenter);
        }
    }

    std::shared_ptr<Pictured> pictured_;
    HorizonPicture horizonPic_;
    Graph* horizonGraph_ = nullptr;
    BarkMeter* barkMeter_ = nullptr;
    hba::kit::Toggle* autoGain_ = nullptr;
    hba::kit::Toggle* delta_ = nullptr;
    hba::kit::SourceStrip* sources_ = nullptr;
    std::vector<Hotspot*> stations_;
    float syncedKey_ = -1.0f;
    std::array<Smooth, kStationCount> glow_{};
    std::array<visage::GraphData, kStationCount> minis_{};
    int hover_ = -1;
    float drawnKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context, std::shared_ptr<Pictured> pictured) {
    return std::make_unique<Stage>(context, std::move(pictured));
}

} // namespace cr::ui
