// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hatflux Deck: 6 Knob-Twister & Automation Station Pages:
//   0 = 6-Osc Metallic Matrix & Stick Exciter
//   1 = Bronze Plate & Foot-Clutch
//   2 = PhISEM Granular Shaker & Decay Shaping
//   3 = 4-Lane Polymetric Micro-Groove Sequencer
//   4 = Console Drive, 12-Bit Crunch & Overhead Room
//   5 = Envelopes, Kit Mapping & Studio Output Voicing
// Plus 4 Motion Curve Modulators, 32-Slot Via-Scaled Matrix, Route Responses, and Preset Library.
#include "panels.h"

#include "ss/dsp_law.h"

#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace ss::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotTop;
using Page = hba::kit::PageOf<Context>;

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

float logFreqToU(float hz, float loHz, float hiHz) {
    const float lo = std::log2(loHz);
    const float hi = std::log2(hiHz);
    return std::clamp((std::log2(std::clamp(hz, loHz, hiHz)) - lo) / (hi - lo), 0.0f, 1.0f);
}

float uToLogFreq(float u, float loHz, float hiHz) { return loHz * std::pow(hiHz / loHz, std::clamp(u, 0.0f, 1.0f)); }

// ============================================================================
// 0. 6-OSCILLATOR METALLIC MATRIX & STICK EXCITER PAGE
// ============================================================================
std::unique_ptr<Page> matrixStationPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "METALLIC MATRIX  ·  6-OSC & STICK",
                                       [&ctx] { return choiceText(ctx, ParamId::metalLogic); });
    Page& p = *page;
    p.setRole("Six PolyBLEP Schmitt-trigger square oscillators, logic combiners, bandpass resonator, stick & air.");
    p.chooser(ParamId::metalBank, "METAL BANK");
    p.chooser(ParamId::metalLogic, "LOGIC MODE");
    p.chooser(ParamId::stickType, "STICK TIP");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 184.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "Metal BP Freq · Q";
        h.x = static_cast<int>(ParamId::metalBpFreq);
        h.y = static_cast<int>(ParamId::metalBpQ);
        static constexpr const ParamSpec& kQ = spec(ParamId::metalBpQ);
        h.place = [&ctx](bool played) {
            const float f = played ? static_cast<float>(ctx.model.metalBandHz(ctx.model.playedParams()))
                                   : ctx.model.restParams()[ParamId::metalBpFreq];
            const float q = played ? ctx.model.played(static_cast<int>(ParamId::metalBpQ))
                                   : ctx.model.restParams()[ParamId::metalBpQ];
            return visage::Point{logFreqToU(f, 180.0f, 19000.0f),
                                 std::clamp((q - kQ.min) / (kQ.max - kQ.min), 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            const float hz = std::clamp(uToLogFreq(u.x, 180.0f, 19000.0f), 800.0f, 16000.0f);
            ctx.model.set(ParamId::metalBpFreq, ctx.model.throughRoutes(ParamId::metalBpFreq, hz));
            ctx.model.set(ParamId::metalBpQ, ctx.model.throughRoutes(
                                                 ParamId::metalBpQ, lerp(kQ.min, kQ.max, std::clamp(u.y, 0.0f, 1.0f))));
        };
        g.addHandle(std::move(h));
    }
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::metalBank));
        k.add(ctx.model.get(ParamId::metalLogic));
        k.add(ctx.model.get(ParamId::metalFreq));
        k.add(ctx.model.get(ParamId::metalSpread));
        k.add(ctx.model.get(ParamId::metalDetune));
        k.add(ctx.model.get(ParamId::metalBpFreq));
        k.add(ctx.model.get(ParamId::metalBpQ));
        k.add(ctx.model.get(ParamId::metalLevel));
        k.add(ctx.model.get(ParamId::pitchTune));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& v = ctx.model.visuals();
        const Params played = ctx.model.playedParams();
        const auto bank = static_cast<MetalBank>(played.choice(ParamId::metalBank));
        const auto logic = static_cast<MetalLogic>(played.choice(ParamId::metalLogic));

        char cap[112];
        std::snprintf(cap, sizeof cap, "%s  ·  %s  ·  BP %.0f Hz  ·  Q %.2f",
                      upper(choices::metalBank[static_cast<std::size_t>(bank)]).c_str(),
                      upper(choices::metalLogic[static_cast<std::size_t>(logic)]).c_str(),
                      ctx.model.metalBandHz(played), played[ParamId::metalBpQ]);
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        hline(canvas, px0, py0 + ph * 0.5f, pw, graph.px(1.0f), t.inkA(0.08f));

        // 6 Oscillator fundamental + upper intermodulation cluster bars
        const double baseHz = ctx.model.metalBaseHz(played);
        const double spread = played[ParamId::metalSpread];
        const double detune = played[ParamId::metalDetune];
        for (int i = 0; i < law::kMetalOscCount; ++i) {
            const double f0 = law::metalOscFreqHz(bank, i, baseHz, spread, detune);
            const float liveA = std::max(0.32f, v.metalAmps[static_cast<std::size_t>(i)]);
            for (int harm = 1; harm <= 5; harm += 2) {
                const float fH = static_cast<float>(f0 * static_cast<double>(harm));
                if (fH < 180.0f || fH > 19000.0f)
                    continue;
                const float x = px0 + logFreqToU(fH, 180.0f, 19000.0f) * pw;
                const float hFrac = (1.0f / static_cast<float>(harm)) * (0.45f + 0.55f * liveA);
                const float barH = ph * 0.85f * hFrac;
                const unsigned col = (harm == 1) ? bronzeLight() : brassLight();
                canvas.setColor(hba::ui::colour::withAlpha(col, harm == 1 ? 0.72f : 0.34f));
                canvas.roundedRectangle(x - graph.px(2.0f), py0 + ph - barH, graph.px(4.0f), barH, graph.px(1.5f));
            }
        }

        // Exact analytical SVF Bandpass overlay matching ss::law::svfBandpassResponse
        visage::Path bp;
        constexpr int kN = 96;
        for (int i = 0; i <= kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN);
            const float hz = uToLogFreq(u, 180.0f, 19000.0f);
            const float db = static_cast<float>(ctx.model.probeMetalBpDb(played, hz));
            const float yNorm = std::clamp((db + 28.0f) / 36.0f, 0.0f, 1.0f);
            const float x = px0 + u * pw;
            const float y = py0 + (1.0f - yNorm) * ph;
            if (i == 0)
                bp.moveTo(x, y);
            else
                bp.lineTo(x, y);
        }
        canvas.setColor(brassLight());
        canvas.stroke(bp, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(2.0f), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
    };

    constexpr float kSubW = 154.0f;
    constexpr float kSubY = 212.0f;
    p.value(ParamId::metalBpFreq, "METAL BP FREQ", kCentreX, kSubY, kSubW);
    p.value(ParamId::metalBpQ, "METAL BP Q", kCentreX + 166.0f, kSubY, kSubW);
    p.value(ParamId::metalLevel, "MATRIX LEVEL", kCentreX + 332.0f, kSubY, kSubW);

    p.valueAt(ParamId::metalFreq, "CLUSTER FREQ", 0, 0);
    p.valueAt(ParamId::metalSpread, "SPREAD", 1, 0);
    p.valueAt(ParamId::metalDetune, "DRIFT · DETUNE", 0, 1);
    p.valueAt(ParamId::stickLevel, "STICK LEVEL", 1, 1);
    p.valueAt(ParamId::stickHardness, "HARDNESS", 0, 2);
    p.valueAt(ParamId::airLevel, "AIR LEVEL", 1, 2);
    p.valueAt(ParamId::airColor, "AIR COLOR", 0, 3);
    p.valueAt(ParamId::pitchTune, "PITCH TUNE", 1, 3);
    return page;
}

// ============================================================================
// 1. BRONZE PLATE & PHYSICAL FOOT-CLUTCH PAGE
// ============================================================================
constexpr float kPlateLoHz = 100.0f;
constexpr float kPlateHiHz = 19500.0f;

struct PlateMark {
    std::string_view name;
    int number = 0;
    double hz = 0.0;
    double gain = 0.0; // as a hit at full velocity drives it
    unsigned colour = 0;
};

// Everything the plate sounds at within the plot. The FM carriers have no level of their own.
std::vector<PlateMark> plateMarks(const Context& ctx, const law::PlateHit& hit, double rivets) {
    const double fs = ctx.model.sampleRate();
    const auto drive = law::plateDriveAtHit(hit);
    std::vector<PlateMark> marks;
    const auto add = [&](std::string_view name, int i, double hz, double gain, unsigned colour) {
        if (hz >= kPlateLoHz && hz <= kPlateHiHz)
            marks.push_back({name, i + 1, hz, gain, colour});
    };
    for (int b = 0; b < law::kPlateBands; ++b) {
        const auto band = law::plateBand(hit, b, fs);
        add("Band", b, band.hz, law::kPlateWashGain * band.gain * drive.band[static_cast<std::size_t>(b)],
            brassLight());
    }
    for (int b = 0; b < law::kPlateStickBands; ++b) {
        const auto band = law::plateStickBand(hit, b, fs);
        add("Stick", b, band.hz, law::kPlateStickGain * band.gain * law::plateStickLevel(hit) * drive.stick,
            titaniumLight());
    }
    for (int r = 0; r < law::kPlateRivets && rivets > 0.005; ++r)
        add("Rivet", r, law::plateRivetHz(r, fs), law::kPlateRivetGain * law::plateRivetKick(r, rivets, 1.0),
            copperLight());
    for (int i = 0; i < law::kPlateFmPairs; ++i)
        add("FM pair", i, law::plateFmPair(hit, i, fs).carrierHz, 0.0, 0);
    return marks;
}

std::unique_ptr<Page> cymbalStationPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "BRONZE PLATE  ·  16 BANDS & CLUTCH",
                                       [&ctx] { return choiceText(ctx, ParamId::plateAlloy); });
    Page& p = *page;
    p.setRole(
        "Six FM pairs ring sixteen bands and the stick three more. The curve is a full hit, the bars what rings.");
    p.chooser(ParamId::plateAlloy, "CYMBAL ALLOY");
    p.chooser(ParamId::stickType, "STICK TIP");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 184.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "Strike Pos · Shimmer";
        h.x = static_cast<int>(ParamId::plateStrike);
        h.y = static_cast<int>(ParamId::plateShimmer);
        h.place = [&ctx](bool played) {
            const float sp = played ? ctx.model.played(static_cast<int>(ParamId::plateStrike))
                                    : ctx.model.restParams()[ParamId::plateStrike];
            const float sh = played ? ctx.model.played(static_cast<int>(ParamId::plateShimmer))
                                    : ctx.model.restParams()[ParamId::plateShimmer];
            return visage::Point{std::clamp(sp, 0.0f, 1.0f), std::clamp(sh, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::plateStrike,
                          ctx.model.throughRoutes(ParamId::plateStrike, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::plateShimmer,
                          ctx.model.throughRoutes(ParamId::plateShimmer, std::clamp(u.y, 0.0f, 1.0f)));
        };
        g.addHandle(std::move(h));
    }
    g.describe = [&ctx](visage::Point u) {
        const Params played = ctx.model.playedParams();
        const auto marks = plateMarks(ctx, ctx.model.plateHit(played), played[ParamId::plateRivets]);
        const PlateMark* nearest = nullptr;
        float reach = 0.02f;
        for (const auto& m : marks) {
            if ((m.gain <= 0.0) != (u.y < 0.06f))
                continue;
            const float away = std::abs(logFreqToU(static_cast<float>(m.hz), kPlateLoHz, kPlateHiHz) - u.x);
            if (away < reach) {
                reach = away;
                nearest = &m;
            }
        }
        if (!nearest)
            return std::string();
        char said[64];
        std::snprintf(said, sizeof said, "%s %d  ·  %.0f Hz", std::string(nearest->name).c_str(), nearest->number,
                      nearest->hz);
        return std::string(said);
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::plateAlloy));
        k.add(ctx.model.get(ParamId::platePitch));
        k.add(ctx.model.get(ParamId::plateStrike));
        k.add(ctx.model.get(ParamId::plateStretch));
        k.add(ctx.model.get(ParamId::plateShimmer));
        k.add(ctx.model.get(ParamId::plateRivets));
        k.add(ctx.model.get(ParamId::clutchOpen));
        k.add(ctx.model.get(ParamId::stickType));
        k.add(ctx.model.get(ParamId::stickHardness));
        k.add(ctx.model.get(ParamId::pitchTune));
        k.add(ctx.model.get(ParamId::panSpread));
        k.add(ctx.model.visuals().plateRings ? 1.0f : 0.0f);
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& v = ctx.model.visuals();
        const Params played = ctx.model.playedParams();
        const law::PlateHit hit = ctx.model.plateHit(played);
        const double fs = ctx.model.sampleRate();

        char cap[112];
        std::snprintf(cap, sizeof cap, "%s  ·  PITCH %.0f Hz  ·  STRIKE %.0f%%  ·  CLUTCH %.0f%%",
                      upper(choices::plateAlloy[static_cast<std::size_t>(hit.alloy)]).c_str(), law::platePitch(hit),
                      hit.strike * 100.0, hit.open * 100.0);
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        hline(canvas, px0, py0 + ph - graph.px(1.0f), pw, graph.px(1.0f), t.inkA(0.10f));

        const auto xOf = [&](double hz) {
            return px0 + logFreqToU(static_cast<float>(hz), kPlateLoHz, kPlateHiHz) * pw;
        };
        const auto heightOf = [&](double gain) {
            const double db = 20.0 * std::log10(std::max(gain, 1.0e-6));
            return ph * std::clamp(static_cast<float>((db + 36.0) / 42.0), 0.0f, 1.0f);
        };

        // The FM carriers stand along the foot. Each band has a dot where a full hit drives it and a bar as it rings.
        for (const auto& m : plateMarks(ctx, hit, played[ParamId::plateRivets])) {
            const float x = xOf(m.hz);
            if (m.gain <= 0.0) {
                canvas.setColor(t.inkA(0.42f));
                canvas.rectangle(x - graph.px(0.75f), py0 + ph - graph.px(7.0f), graph.px(1.5f), graph.px(7.0f));
                continue;
            }
            if (m.name == "Band") {
                const float level = v.plateBands[static_cast<std::size_t>(m.number - 1)];
                const float barH = heightOf(law::kPlateWashGain * static_cast<double>(level));
                canvas.setColor(
                    hba::ui::colour::withAlpha(alloyColor(hit.alloy, static_cast<float>(m.number) / 16.0f), 0.62f));
                canvas.roundedRectangle(x - graph.px(2.0f), py0 + ph - barH, graph.px(4.0f), barH, graph.px(1.5f));
            }
            canvas.setColor(m.colour);
            canvas.circle(x - graph.px(2.4f), py0 + ph - heightOf(m.gain) - graph.px(2.4f), graph.px(4.8f));
        }

        const law::PlateDrive drive = law::plateDriveAtHit(hit);
        visage::Path curve;
        constexpr int kN = 384; // fine enough for the bell's narrow bands
        const double spread = played[ParamId::panSpread];
        for (int i = 0; i <= kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN);
            const double hz = uToLogFreq(u, kPlateLoHz, kPlateHiHz);
            const double power = std::norm(law::plateResponse(hit, drive, 0, spread, hz, fs)) +
                                 std::norm(law::plateResponse(hit, drive, 1, spread, hz, fs));
            const float x = px0 + u * pw;
            const float y = py0 + ph - heightOf(std::sqrt(0.5 * power));
            if (i == 0)
                curve.moveTo(x, y);
            else
                curve.lineTo(x, y);
        }
        canvas.setColor(brassLight());
        canvas.stroke(curve, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(2.0f), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
    };

    constexpr float kSubW = 154.0f;
    constexpr float kSubY = 212.0f;
    p.value(ParamId::platePitch, "PLATE PITCH", kCentreX, kSubY, kSubW);
    p.value(ParamId::clutchOpen, "FOOT CLUTCH", kCentreX + 166.0f, kSubY, kSubW);
    p.value(ParamId::plateLevel, "PLATE LEVEL", kCentreX + 332.0f, kSubY, kSubW);

    p.valueAt(ParamId::plateStrike, "STRIKE POS", 0, 0);
    p.valueAt(ParamId::plateStretch, "HAMMER STRETCH", 1, 0);
    p.valueAt(ParamId::plateShimmer, "SHIMMER BLOOM", 0, 1);
    p.valueAt(ParamId::plateRivets, "SIZZLE RIVETS", 1, 1);
    p.valueAt(ParamId::plateDecay, "PLATE DECAY", 0, 2);
    p.valueAt(ParamId::chokeMs, "CHOKE TIME", 1, 2);
    p.valueAt(ParamId::velToOpen, "VEL → OPEN", 0, 3);
    p.valueAt(ParamId::velToBright, "VEL → BRIGHT", 1, 3);
    return page;
}

// ============================================================================
// 2. PhISEM GRANULAR SHAKER & ENVELOPES PAGE
// ============================================================================
std::unique_ptr<Page> shakerStationPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PhISEM SHAKER  ·  GRANULAR PARTICLES & DECAYS",
                                       [&ctx] { return choiceText(ctx, ParamId::shakerModel); });
    Page& p = *page;
    p.setRole("Stochastic PhISEM particle collisions, wrist rebound back-flick, housing resonance & hat decays.");
    p.chooser(ParamId::shakerModel, "SHAKER BODY");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 184.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "Shaker Density · Tone";
        h.x = static_cast<int>(ParamId::shakerDensity);
        h.y = static_cast<int>(ParamId::shakerTone);
        static constexpr const ParamSpec& kTone = spec(ParamId::shakerTone);
        h.place = [&ctx](bool played) {
            const float d = played ? ctx.model.played(static_cast<int>(ParamId::shakerDensity))
                                   : ctx.model.restParams()[ParamId::shakerDensity];
            const float tn = played ? ctx.model.played(static_cast<int>(ParamId::shakerTone))
                                    : ctx.model.restParams()[ParamId::shakerTone];
            return visage::Point{std::clamp(d, 0.0f, 1.0f), logFreqToU(tn, kTone.min, kTone.max)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::shakerDensity,
                          ctx.model.throughRoutes(ParamId::shakerDensity, std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::shakerTone,
                          ctx.model.throughRoutes(ParamId::shakerTone, uToLogFreq(u.y, kTone.min, kTone.max)));
        };
        g.addHandle(std::move(h));
    }
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::shakerModel));
        k.add(ctx.model.get(ParamId::shakerDensity));
        k.add(ctx.model.get(ParamId::shakerTone));
        k.add(ctx.model.get(ParamId::shakerRes));
        k.add(ctx.model.get(ParamId::shakerFlick));
        k.add(ctx.model.get(ParamId::shakerDecay));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const int modelIdx = played.choice(ParamId::shakerModel);
        const float dens = played[ParamId::shakerDensity];
        const float flick = played[ParamId::shakerFlick];
        const float decMs = played[ParamId::shakerDecay];

        char cap[112];
        std::snprintf(cap, sizeof cap, "%s  ·  DENSITY %.0f%%  ·  FLICK %.0f%%  ·  %.0f ms",
                      upper(choices::shakerModel[static_cast<std::size_t>(modelIdx)]).c_str(), dens * 100.0f,
                      flick * 100.0f, decMs);
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        hline(canvas, px0, py0 + ph - graph.px(1.0f), pw, graph.px(1.0f), t.inkA(0.10f));

        // Raised-sine Forward Wrist Throw + Rebound Back-Flick gesture curve!
        visage::Path fwdPath;
        visage::Path backPath;
        constexpr int kN = 96;
        const float fwdFrac = 0.56f;
        const float backStart = 0.42f;
        for (int i = 0; i <= kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN);
            const float x = px0 + u * pw;
            float envF = 0.0f;
            if (u < fwdFrac) {
                const float w = std::pow(u / fwdFrac, 0.58f);
                envF = std::sin(3.14159265f * w);
            }
            const float yf = py0 + ph - envF * ph * 0.84f;
            if (i == 0)
                fwdPath.moveTo(x, yf);
            else
                fwdPath.lineTo(x, yf);

            float envB = 0.0f;
            if (flick > 0.04f && u > backStart) {
                const float ub = std::clamp((u - backStart) / (1.0f - backStart), 0.0f, 1.0f);
                envB = (0.35f + 0.55f * flick) * std::sin(3.14159265f * std::pow(ub, 0.65f));
            }
            const float yb = py0 + ph - envB * ph * 0.78f;
            if (i == 0)
                backPath.moveTo(x, yb);
            else
                backPath.lineTo(x, yb);
        }
        canvas.setColor(titaniumLight());
        canvas.stroke(fwdPath, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(2.1f), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
        if (flick > 0.04f) {
            canvas.setColor(hba::ui::colour::withAlpha(brassLight(), 0.75f));
            canvas.stroke(backPath, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(1.7f),
                          visage::Path::Join::Round, visage::Path::EndCap::Round);
        }

        // Stochastic particle dots sprinkled under the wrist-throw envelope
        const int numDots = 12 + static_cast<int>(dens * 36.0f);
        for (int i = 0; i < numDots; ++i) {
            const float u = static_cast<float>((i * 29 + 7) % 100) * 0.01f;
            const float r2 = static_cast<float>((i * 53 + 13) % 100) * 0.01f;
            float env = 0.0f;
            if (u < fwdFrac)
                env = std::sin(3.14159265f * std::pow(u / fwdFrac, 0.58f));
            if (flick > 0.04f && u > backStart) {
                const float ub = (u - backStart) / (1.0f - backStart);
                env = std::max(env, (0.35f + 0.55f * flick) * std::sin(3.14159265f * std::pow(ub, 0.65f)));
            }
            if (env < 0.05f)
                continue;
            const float x = px0 + u * pw;
            const float y = py0 + ph - r2 * env * ph * 0.78f;
            const float rad = graph.px(2.0f);
            canvas.setColor(hba::ui::colour::withAlpha(titaniumLight(), 0.40f + 0.50f * env));
            canvas.circle(x - rad, y - rad, 2.0f * rad);
        }
    };

    constexpr float kSubW = 154.0f;
    constexpr float kSubY = 212.0f;
    p.value(ParamId::shakerDensity, "DENSITY", kCentreX, kSubY, kSubW);
    p.value(ParamId::shakerTone, "GRAIN TONE", kCentreX + 166.0f, kSubY, kSubW);
    p.value(ParamId::shakerLevel, "SHAKER LEVEL", kCentreX + 332.0f, kSubY, kSubW);

    p.valueAt(ParamId::shakerRes, "RESONANCE", 0, 0);
    p.valueAt(ParamId::shakerFlick, "BACK-FLICK", 1, 0);
    p.valueAt(ParamId::shakerDecay, "THROW DECAY", 0, 1);
    p.valueAt(ParamId::attackMs, "HIT ATTACK", 1, 1);
    p.valueAt(ParamId::closedDecay, "CLOSED DECAY", 0, 2);
    p.valueAt(ParamId::openDecay, "OPEN DECAY", 1, 2);
    p.valueAt(ParamId::chokeMs, "CHOKE TIME", 0, 3);
    p.valueAt(ParamId::transPunch, "TRANS PUNCH", 1, 3);
    return page;
}

// ============================================================================
// 3. 4-LANE POLYMETRIC MICRO-GROOVE SEQUENCER EDITOR FRAME & PAGE
// ============================================================================
class GrooveEditorCanvas final : public visage::Frame, public Live {
  public:
    explicit GrooveEditorCanvas(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~GrooveEditorCanvas() override {
        auto& list = ctx_.live;
        list.erase(std::remove(list.begin(), list.end(), this), list.end());
    }

    void tick() override {
        const auto& v = ctx_.model.visuals();
        Key k;
        k.add(static_cast<float>(ctx_.model.grooveRevision()));
        k.add(static_cast<float>(ctx_.grooveLane));
        k.add(static_cast<float>(ctx_.grooveAttr));
        k.add(static_cast<float>(ctx_.groovePage));
        k.add(ctx_.model.get(laneLenParam(ctx_.grooveLane)));
        k.add(static_cast<float>(v.stepPos[static_cast<std::size_t>(ctx_.grooveLane)]));
        const float key = k.asFloat();
        if (key != drawnKey_) {
            drawnKey_ = key;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const auto pat = ctx_.model.groove();
        const float w = width();
        const float h = height();
        const int lane = std::clamp(ctx_.grooveLane, 0, kGrooveLanes - 1);
        const auto ul = static_cast<std::size_t>(lane);
        const unsigned lCol = laneColor(lane);
        const int loopLen =
            std::clamp(static_cast<int>(std::lround(ctx_.model.get(laneLenParam(lane)))), 1, kGrooveSteps);

        canvas.setColor(0xff0f0f13u);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, ctx_.px(6.0f));
        canvas.setColor(t.inkA(0.08f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, ctx_.px(6.0f), ctx_.px(1.0f));

        // Top toolbar row: Lane pills (HAT SHK CYM MET) | Attr pills (VEL OPEN TIM PROB) | Generators (UKG TEC DNB HSE)
        // | < > CLR
        layoutButtons();
        const std::array<const char*, 4> laneLbls{"HAT", "SHK", "CYM", "MET"};
        for (int i = 0; i < 4; ++i) {
            const bool act = (ctx_.grooveLane == i);
            const unsigned c = laneColor(i);
            drawBtn(canvas, laneBtns_[static_cast<std::size_t>(i)], laneLbls[static_cast<std::size_t>(i)], act, c);
        }
        const std::array<const char*, 4> attrLbls{"VEL", "OPN", "TIM", "PRB"};
        for (int i = 0; i < 4; ++i) {
            const bool act = (ctx_.grooveAttr == i);
            drawBtn(canvas, attrBtns_[static_cast<std::size_t>(i)], attrLbls[static_cast<std::size_t>(i)], act,
                    brassLight());
        }
        const std::array<const char*, 4> genLbls{"UKG", "TEC", "DNB", "HSE"};
        for (int i = 0; i < 4; ++i)
            drawBtn(canvas, genBtns_[static_cast<std::size_t>(i)], genLbls[static_cast<std::size_t>(i)], false,
                    titaniumLight());
        drawBtn(canvas, rotLeftBtn_, "<", false, t.ink);
        drawBtn(canvas, rotRightBtn_, ">", false, t.ink);
        drawBtn(canvas, clrBtn_, "CLR", false, copperLight());
        drawBtn(canvas, pageBtn_, ctx_.groovePage == 0 ? "1–16" : "17–32", ctx_.groovePage == 1, titaniumLight());

        // 16 Vertical Step Bars for Active Lane + Selected Attribute!
        const float gx = ctx_.px(10.0f);
        const float gy = ctx_.px(34.0f);
        const float gw = w - ctx_.px(20.0f);
        const float gh = h - gy - ctx_.px(22.0f);
        const float colW = gw / 16.0f;
        const int base = ctx_.groovePage * 16;

        if (ctx_.grooveAttr == 2)
            hline(canvas, gx, gy + gh * 0.5f, gw, ctx_.px(1.0f), t.inkA(0.16f));

        for (int s = 0; s < 16; ++s) {
            const int step = base + s;
            const bool inLoop = (step < loopLen);
            const bool isHead = (v.stepPos[ul] == step);
            const auto& st = pat.lanes[ul][static_cast<std::size_t>(step)];

            const float bx = gx + static_cast<float>(s) * colW + ctx_.px(2.0f);
            const float bw = colW - ctx_.px(4.0f);
            const bool beat = (s % 4 == 0);
            canvas.setColor(t.inkA(inLoop ? (beat ? 0.08f : 0.045f) : 0.02f));
            canvas.roundedRectangle(bx, gy, bw, gh, ctx_.px(3.5f));

            if (st.active && inLoop) {
                const bool isOpen = (lane == 0 && st.open >= 42);
                const unsigned fillCol = (ctx_.grooveAttr == 1 || isOpen) ? brassLight() : lCol;
                if (ctx_.grooveAttr == 2) {
                    // Bipolar Micro-Timing push/pull (-35..+35 ms around center!)
                    const float norm = std::clamp(static_cast<float>(st.timing) / 35.0f, -1.0f, 1.0f);
                    const float midY = gy + gh * 0.5f;
                    const float barH = std::max(ctx_.px(3.0f), std::abs(norm) * gh * 0.45f);
                    const float top = (norm >= 0.0f) ? (midY - barH) : midY;
                    canvas.setColor(hba::ui::colour::withAlpha(titaniumLight(), isHead ? 0.96f : 0.72f));
                    canvas.roundedRectangle(bx + ctx_.px(1.5f), top, bw - ctx_.px(3.0f), barH, ctx_.px(2.0f));
                } else {
                    float val01 = 0.5f;
                    if (ctx_.grooveAttr == 0)
                        val01 = static_cast<float>(st.vel) / 127.0f;
                    else if (ctx_.grooveAttr == 1)
                        val01 = static_cast<float>(st.open) / 100.0f;
                    else
                        val01 = static_cast<float>(st.prob) / 100.0f;
                    const float barH = std::max(ctx_.px(6.0f), std::clamp(val01, 0.05f, 1.0f) * gh);
                    canvas.setColor(hba::ui::colour::withAlpha(fillCol, isHead ? 0.96f : (0.45f + 0.40f * val01)));
                    canvas.roundedRectangle(bx + ctx_.px(1.5f), gy + gh - barH, bw - ctx_.px(3.0f), barH,
                                            ctx_.px(2.5f));
                }
                if (st.ratchet > 1) {
                    char rb[8];
                    std::snprintf(rb, sizeof rb, "%u×", static_cast<unsigned>(st.ratchet));
                    tabular(canvas, ctx_, rb, bx, gy + ctx_.px(2.0f), ctx_.px(13.0f), 7.6f, 0.90f, Weight::semibold,
                            visage::Font::kCenter, bw);
                }
            }
            if (isHead) {
                canvas.setColor(t.inkA(0.90f));
                canvas.roundedRectangleBorder(bx, gy, bw, gh, ctx_.px(3.5f), ctx_.px(1.4f));
            }
            // Step number caption below bar
            char sb[8];
            std::snprintf(sb, sizeof sb, "%d", step + 1);
            tabular(canvas, ctx_, sb, bx, gy + gh + ctx_.px(2.0f), ctx_.px(14.0f), 7.6f,
                    inLoop ? (beat ? 0.65f : 0.36f) : 0.16f, Weight::medium, visage::Font::kCenter, bw);
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        layoutButtons();
        for (int i = 0; i < 4; ++i) {
            if (inRect(e.position.x, e.position.y, laneBtns_[static_cast<std::size_t>(i)])) {
                ctx_.grooveLane = i;
                redraw();
                return;
            }
            if (inRect(e.position.x, e.position.y, attrBtns_[static_cast<std::size_t>(i)])) {
                ctx_.grooveAttr = i;
                redraw();
                return;
            }
            if (inRect(e.position.x, e.position.y, genBtns_[static_cast<std::size_t>(i)])) {
                ctx_.model.beginGrooveEdit();
                if (i == 0)
                    ctx_.model.setGroove(makeUkgGroovePattern());
                else if (i == 1)
                    ctx_.model.setGroove(makeTechnoGroovePattern());
                else if (i == 2)
                    ctx_.model.setGroove(makeDnbGroovePattern());
                else
                    ctx_.model.setGroove(makeHouseGroovePattern());
                ctx_.model.endGrooveEdit();
                redraw();
                return;
            }
        }
        if (inRect(e.position.x, e.position.y, pageBtn_)) {
            ctx_.groovePage = 1 - ctx_.groovePage;
            redraw();
            return;
        }
        if (inRect(e.position.x, e.position.y, rotLeftBtn_) || inRect(e.position.x, e.position.y, rotRightBtn_)) {
            const bool right = inRect(e.position.x, e.position.y, rotRightBtn_);
            const int lane = std::clamp(ctx_.grooveLane, 0, kGrooveLanes - 1);
            const int len =
                std::clamp(static_cast<int>(std::lround(ctx_.model.get(laneLenParam(lane)))), 1, kGrooveSteps);
            auto pat = ctx_.model.groove();
            auto& row = pat.lanes[static_cast<std::size_t>(lane)];
            ctx_.model.beginGrooveEdit();
            if (right) {
                const auto last = row[static_cast<std::size_t>(len - 1)];
                for (int s = len - 1; s > 0; --s)
                    row[static_cast<std::size_t>(s)] = row[static_cast<std::size_t>(s - 1)];
                row[0] = last;
            } else {
                const auto first = row[0];
                for (int s = 0; s < len - 1; ++s)
                    row[static_cast<std::size_t>(s)] = row[static_cast<std::size_t>(s + 1)];
                row[static_cast<std::size_t>(len - 1)] = first;
            }
            ctx_.model.setGroove(pat);
            ctx_.model.endGrooveEdit();
            redraw();
            return;
        }
        if (inRect(e.position.x, e.position.y, clrBtn_)) {
            const int lane = std::clamp(ctx_.grooveLane, 0, kGrooveLanes - 1);
            auto pat = ctx_.model.groove();
            ctx_.model.beginGrooveEdit();
            for (int s = 0; s < kGrooveSteps; ++s)
                pat.lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(s)].active = false;
            ctx_.model.setGroove(pat);
            ctx_.model.endGrooveEdit();
            redraw();
            return;
        }

        const int step = stepAt(e.position.x, e.position.y);
        if (step < 0)
            return;
        const int lane = std::clamp(ctx_.grooveLane, 0, kGrooveLanes - 1);
        auto pat = ctx_.model.groove();
        auto& st = pat.lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(step)];
        if (e.isRightButton()) {
            ctx_.model.beginGrooveEdit();
            st.active = true;
            st.ratchet = static_cast<std::uint8_t>((st.ratchet % 4) + 1);
            ctx_.model.setGroove(pat);
            ctx_.model.endGrooveEdit();
            redraw();
            return;
        }
        if (!e.isLeftButton())
            return;
        dragStep_ = step;
        ctx_.model.beginGrooveEdit();
        if (!st.active) {
            st.active = true;
            applyBarY(st, e.position.y);
        } else {
            applyBarY(st, e.position.y);
        }
        ctx_.model.setGroove(pat);
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragStep_ < 0)
            return;
        const int step = stepAt(e.position.x, e.position.y);
        const int target = (step >= 0) ? step : dragStep_;
        const int lane = std::clamp(ctx_.grooveLane, 0, kGrooveLanes - 1);
        auto pat = ctx_.model.groove();
        auto& st = pat.lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(target)];
        st.active = true;
        applyBarY(st, e.position.y);
        ctx_.model.setGroove(pat);
        redraw();
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (dragStep_ >= 0) {
            ctx_.model.endGrooveEdit();
            dragStep_ = -1;
            redraw();
        }
    }

  private:
    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };
    static bool inRect(float px, float py, const Rect& r) {
        return px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h;
    }

    static ParamId laneLenParam(int lane) {
        if (lane == 0)
            return ParamId::grooveHatLen;
        if (lane == 1)
            return ParamId::grooveShkLen;
        if (lane == 2)
            return ParamId::grooveCymLen;
        return ParamId::grooveMetLen;
    }

    void drawBtn(visage::Canvas& canvas, const Rect& rc, const char* lbl, bool active, unsigned col) const {
        const auto& t = ctx_.theme;
        canvas.setColor(active ? hba::ui::colour::withAlpha(col, 0.22f) : t.inkA(0.055f));
        canvas.roundedRectangle(rc.x, rc.y, rc.w, rc.h, ctx_.px(3.5f));
        canvas.setColor(active ? hba::ui::colour::withAlpha(col, 0.72f) : t.inkA(0.14f));
        canvas.roundedRectangleBorder(rc.x, rc.y, rc.w, rc.h, ctx_.px(3.5f), ctx_.px(1.0f));
        caps(canvas, ctx_, lbl, rc.x, rc.y, rc.h, active ? 1.0f : 0.76f, 7.0f, visage::Font::kCenter, rc.w,
             active ? col : hba::kit::kInk);
    }

    void layoutButtons() {
        const float y = ctx_.px(7.0f);
        const float bh = ctx_.px(18.0f);
        const float gap = ctx_.px(2.5f);
        float x = ctx_.px(8.0f);
        for (int i = 0; i < 4; ++i) {
            laneBtns_[static_cast<std::size_t>(i)] = {x, y, ctx_.px(26.0f), bh};
            x += ctx_.px(26.0f) + gap;
        }
        x += ctx_.px(5.0f);
        for (int i = 0; i < 4; ++i) {
            attrBtns_[static_cast<std::size_t>(i)] = {x, y, ctx_.px(26.0f), bh};
            x += ctx_.px(26.0f) + gap;
        }

        float rx = width() - ctx_.px(8.0f);
        pageBtn_ = {rx - ctx_.px(34.0f), y, ctx_.px(34.0f), bh};
        rx = pageBtn_.x - gap;
        clrBtn_ = {rx - ctx_.px(25.0f), y, ctx_.px(25.0f), bh};
        rx = clrBtn_.x - gap;
        rotRightBtn_ = {rx - ctx_.px(16.0f), y, ctx_.px(16.0f), bh};
        rx = rotRightBtn_.x - gap;
        rotLeftBtn_ = {rx - ctx_.px(16.0f), y, ctx_.px(16.0f), bh};
        rx = rotLeftBtn_.x - ctx_.px(5.0f);
        for (int i = 3; i >= 0; --i) {
            genBtns_[static_cast<std::size_t>(i)] = {rx - ctx_.px(25.0f), y, ctx_.px(25.0f), bh};
            rx = genBtns_[static_cast<std::size_t>(i)].x - gap;
        }
    }

    int stepAt(float mx, float my) const {
        const float gx = ctx_.px(10.0f);
        const float gy = ctx_.px(34.0f);
        const float gw = width() - ctx_.px(20.0f);
        const float gh = height() - gy - ctx_.px(22.0f);
        if (mx < gx || mx >= gx + gw || my < gy || my >= gy + gh)
            return -1;
        const int col = std::clamp(static_cast<int>((mx - gx) / (gw / 16.0f)), 0, 15);
        return ctx_.groovePage * 16 + col;
    }

    void applyBarY(GrooveStep& st, float my) const {
        const float gy = ctx_.px(34.0f);
        const float gh = std::max(1.0f, height() - gy - ctx_.px(22.0f));
        const float u = std::clamp(1.0f - (my - gy) / gh, 0.0f, 1.0f);
        if (ctx_.grooveAttr == 0)
            st.vel = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(15.0f + u * 112.0f)), 15, 127));
        else if (ctx_.grooveAttr == 1)
            st.open = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(u * 100.0f)), 0, 100));
        else if (ctx_.grooveAttr == 2)
            st.timing =
                static_cast<std::int8_t>(std::clamp(static_cast<int>(std::lround((u * 2.0f - 1.0f) * 35.0f)), -35, 35));
        else
            st.prob = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(u * 100.0f)), 5, 100));
    }

    Context& ctx_;
    std::array<Rect, 4> laneBtns_{};
    std::array<Rect, 4> attrBtns_{};
    std::array<Rect, 4> genBtns_{};
    Rect rotLeftBtn_{}, rotRightBtn_{}, clrBtn_{}, pageBtn_{};
    float drawnKey_ = -1.0f;
    int dragStep_ = -1;
};

std::unique_ptr<Page> grooveStationPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MICRO-GROOVE  ·  TOP-LOOP",
                                       [&ctx] { return choiceText(ctx, ParamId::grooveMode); });
    Page& p = *page;
    p.setRole("Four polymetric percussion lanes with velocity, clutch openness, micro-timing, ratchets & probability.");
    p.tokens(ParamId::grooveMode, "LOOP MODE", 11.0f, 11.0f);
    p.choices([] { return std::vector<std::string>{"Follow Preset", "Hold Sequence"}; },
              [&ctx] { return ctx.model.grooveLocked() ? 1 : 0; },
              [&ctx](int choice) { ctx.model.setGrooveLocked(choice == 1); }, "ON PRESET CHANGE", 11.0f, 11.0f);
    p.chooser(ParamId::grooveRate, "STEP RATE");
    p.toggle(ParamId::grooveChoke, "Auto-Choke Open Hats");

    auto& editor = p.own<GrooveEditorCanvas>(ctx);
    p.place(editor, kCentreX, kPlotTop, kCentreW, 240.0f);

    p.valueAt(ParamId::grooveSwing, "CLUB SWING", 0, 0);
    p.valueAt(ParamId::grooveHuman, "HUMANIZE", 1, 0);
    p.valueAt(ParamId::grooveHatLen, "HAT LENGTH", 0, 1);
    p.valueAt(ParamId::grooveShkLen, "SHAKER LEN", 1, 1);
    p.valueAt(ParamId::grooveCymLen, "CYMBAL LEN", 0, 2);
    p.valueAt(ParamId::grooveMetLen, "METAL LEN", 1, 2);
    p.valueAt(ParamId::clutchOpen, "BASE CLUTCH", 0, 3);
    p.valueAt(ParamId::panSpread, "LANE SPREAD", 1, 3);
    return page;
}

// ============================================================================
// 4. TONE, ADAA1 CONSOLE DRIVE, 12-BIT CRUNCH & OVERHEAD ROOM PAGE
// ============================================================================
std::unique_ptr<Page> toneFxStationPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "TONE · FX  ·  CONSOLE DRIVE, 12-BIT CRUNCH & ROOM", [&ctx] {
        return ctx.model.format(ParamId::drive, ctx.model.get(ParamId::drive));
    });
    Page& p = *page;
    p.setRole(
        "Resonant high-pass cleanup, 2.2 kHz studio tilt, ADAA1 console saturation, 12-bit crunch & overhead room.");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 184.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "HP Cutoff · Tone Tilt";
        h.x = static_cast<int>(ParamId::hpCutoff);
        h.y = static_cast<int>(ParamId::toneTilt);
        h.place = [&ctx](bool played) {
            const float hp = played ? ctx.model.played(static_cast<int>(ParamId::hpCutoff))
                                    : ctx.model.restParams()[ParamId::hpCutoff];
            const float tl = played ? ctx.model.played(static_cast<int>(ParamId::toneTilt))
                                    : ctx.model.restParams()[ParamId::toneTilt];
            return visage::Point{logFreqToU(std::max(20.0f, hp), 20.0f, 14000.0f),
                                 std::clamp((tl + 12.0f) / 24.0f, 0.0f, 1.0f)};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::hpCutoff,
                          ctx.model.throughRoutes(ParamId::hpCutoff, uToLogFreq(u.x, 20.0f, 14000.0f)));
            ctx.model.set(ParamId::toneTilt,
                          ctx.model.throughRoutes(ParamId::toneTilt, -12.0f + std::clamp(u.y, 0.0f, 1.0f) * 24.0f));
        };
        g.addHandle(std::move(h));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::hpCutoff));
        k.add(ctx.model.get(ParamId::hpRes));
        k.add(ctx.model.get(ParamId::toneTilt));
        k.add(ctx.model.get(ParamId::drive));
        k.add(ctx.model.get(ParamId::crunch));
        k.add(ctx.model.get(ParamId::roomMix));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        char cap[112];
        std::snprintf(cap, sizeof cap, "HP %.0f Hz  ·  TILT %+.1f dB  ·  DRIVE %.0f%%  ·  12-BIT %.0f%%",
                      played[ParamId::hpCutoff], played[ParamId::toneTilt], played[ParamId::drive] * 100.0f,
                      played[ParamId::crunch] * 100.0f);
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        hline(canvas, px0, py0 + ph * 0.5f, pw, graph.px(1.0f), t.inkA(0.10f));

        // Left 65%: Analytical Master Tone Curve; Right 35%: ADAA1 Console Saturation Transfer Curve!
        const float eqW = pw * 0.64f;
        const float drvX = px0 + eqW + graph.px(14.0f);
        const float drvW = pw - eqW - graph.px(14.0f);
        vline(canvas, drvX - graph.px(7.0f), py0, ph, graph.px(1.0f), t.inkA(0.08f));

        visage::Path eqPath;
        constexpr int kN = 72;
        for (int i = 0; i <= kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN);
            const float hz = uToLogFreq(u, 20.0f, 20000.0f);
            const float db = static_cast<float>(ctx.model.probeMasterToneDb(played, hz));
            const float yNorm = std::clamp((db + 24.0f) / 42.0f, 0.0f, 1.0f);
            const float x = px0 + u * eqW;
            const float y = py0 + (1.0f - yNorm) * ph;
            if (i == 0)
                eqPath.moveTo(x, y);
            else
                eqPath.lineTo(x, y);
        }
        canvas.setColor(bronzeLight());
        canvas.stroke(eqPath, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(2.0f), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);

        // ADAA1 Console Transfer F0(g * x)
        const double gDrv = law::consoleDriveGain(played[ParamId::drive]);
        visage::Path satPath;
        constexpr int kS = 48;
        for (int i = 0; i <= kS; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kS);
            const double xin = (static_cast<double>(u) * 2.0 - 1.0) * 1.15;
            const double yOut = law::consoleTransfer(xin * gDrv) / std::max(1.0, law::consoleTransfer(1.15 * gDrv));
            const float x = drvX + u * drvW;
            const float y = py0 + (0.5f - static_cast<float>(yOut) * 0.44f) * ph;
            if (i == 0)
                satPath.moveTo(x, y);
            else
                satPath.lineTo(x, y);
        }
        canvas.setColor(brassLight());
        canvas.stroke(satPath, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(1.8f), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
    };

    constexpr float kSubW = 154.0f;
    constexpr float kSubY = 212.0f;
    p.value(ParamId::drive, "CONSOLE DRIVE", kCentreX, kSubY, kSubW);
    p.value(ParamId::crunch, "12-BIT CRUNCH", kCentreX + 166.0f, kSubY, kSubW);
    p.value(ParamId::transPunch, "TRANS PUNCH", kCentreX + 332.0f, kSubY, kSubW);

    p.valueAt(ParamId::hpCutoff, "HP CUTOFF", 0, 0);
    p.valueAt(ParamId::hpRes, "HP RES", 1, 0);
    p.valueAt(ParamId::toneTilt, "TONE TILT", 0, 1);
    p.valueAt(ParamId::roomMix, "ROOM MIX", 1, 1);
    p.valueAt(ParamId::roomSize, "ROOM SIZE", 0, 2);
    p.valueAt(ParamId::stereoWidth, "STEREO WIDTH", 1, 2);
    p.valueAt(ParamId::motion, "MOTION DEPTH", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT GAIN", 1, 3);
    return page;
}

// ============================================================================
// 5. VOICING, KIT MAPPING & STUDIO OUTPUT PAGE
// ============================================================================
std::unique_ptr<Page> voicingStationPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "VOICING  ·  KIT MAPPING, CHOKE & OUTPUT",
                                       [&ctx] { return choiceText(ctx, ParamId::midiMap); });
    Page& p = *page;
    p.setRole("MIDI kit mapping, oversampling quality, physical hi-hat choke response, limiter & Touch Play.");
    p.chooser(ParamId::midiMap, "MIDI MAP");
    p.chooser(ParamId::quality, "LIVE QUALITY");
    p.toggle(ParamId::limit, "Soft Output Limiter");
    p.toggle(ParamId::touchPlay, "Touch Play Cymbal Disc");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 184.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.get(ParamId::attackMs));
        k.add(ctx.model.get(ParamId::closedDecay));
        k.add(ctx.model.get(ParamId::openDecay));
        k.add(ctx.model.get(ParamId::chokeMs));
        k.add(ctx.model.get(ParamId::midiMap));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        char cap[112];
        std::snprintf(cap, sizeof cap, "ATK %.1f ms  ·  CLOSED %.0f ms  ·  OPEN %.0f ms  ·  CHOKE %.0f ms",
                      played[ParamId::attackMs], played[ParamId::closedDecay], played[ParamId::openDecay],
                      played[ParamId::chokeMs]);
        hba::kit::drawCaption(canvas, graph, cap);

        const float px0 = graph.plotX();
        const float py0 = graph.plotY();
        const float pw = graph.plotW();
        const float ph = graph.plotH();
        hline(canvas, px0, py0 + ph - graph.px(1.0f), pw, graph.px(1.0f), t.inkA(0.10f));

        // Draw Open Decay curve (brass), Choked cut-off curve (copper dashed), and Closed Decay curve (bronze)!
        const double maxMs = 1800.0;
        const double atk = std::max(0.2, static_cast<double>(played[ParamId::attackMs]));
        const double cDec = std::max(15.0, static_cast<double>(played[ParamId::closedDecay]));
        const double oDec = std::max(80.0, static_cast<double>(played[ParamId::openDecay]));
        const double chk = std::max(4.0, static_cast<double>(played[ParamId::chokeMs]));
        const double chokeAtMs = 450.0;

        visage::Path openP, closedP, chokeP;
        constexpr int kN = 96;
        for (int i = 0; i <= kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN);
            const double tMs = static_cast<double>(u) * maxMs;
            const double rise = std::min(1.0, tMs / atk);
            const double envO = rise * std::exp(-tMs / (oDec * 0.42));
            const double envC = rise * std::exp(-tMs / (cDec * 0.42));
            const double envK = (tMs < chokeAtMs) ? envO : (envO * std::exp(-(tMs - chokeAtMs) / (chk * 0.45)));
            const float x = px0 + u * pw;
            const float yo = py0 + ph - static_cast<float>(envO) * ph * 0.86f;
            const float yc = py0 + ph - static_cast<float>(envC) * ph * 0.86f;
            const float yk = py0 + ph - static_cast<float>(envK) * ph * 0.86f;
            if (i == 0) {
                openP.moveTo(x, yo);
                closedP.moveTo(x, yc);
                chokeP.moveTo(x, yk);
            } else {
                openP.lineTo(x, yo);
                closedP.lineTo(x, yc);
                chokeP.lineTo(x, yk);
            }
        }
        canvas.setColor(hba::ui::colour::withAlpha(brassLight(), 0.55f));
        canvas.stroke(openP, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(1.6f), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
        canvas.setColor(copperLight());
        canvas.stroke(chokeP, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(1.8f), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);
        canvas.setColor(bronzeLight());
        canvas.stroke(closedP, 0.0f, 0.0f, graph.width(), graph.height(), graph.px(2.2f), visage::Path::Join::Round,
                      visage::Path::EndCap::Round);

        // Choke trigger vertical marker
        const float kx = px0 + static_cast<float>(chokeAtMs / maxMs) * pw;
        vline(canvas, kx, py0, ph, graph.px(1.2f), hba::ui::colour::withAlpha(copperLight(), 0.50f));
    };

    constexpr float kSubW = 154.0f;
    constexpr float kSubY = 212.0f;
    p.value(ParamId::bendRange, "BEND RANGE", kCentreX, kSubY, kSubW);
    p.value(ParamId::ceiling, "LIMIT CEILING", kCentreX + 166.0f, kSubY, kSubW).setRelevant([&ctx] {
        return flagOf(ctx, ParamId::limit);
    });
    p.value(ParamId::outputGain, "OUTPUT", kCentreX + 332.0f, kSubY, kSubW);

    p.valueAt(ParamId::attackMs, "ATTACK", 0, 0);
    p.valueAt(ParamId::chokeMs, "CHOKE TIME", 1, 0);
    p.valueAt(ParamId::closedDecay, "CLOSED DECAY", 0, 1);
    p.valueAt(ParamId::openDecay, "OPEN DECAY", 1, 1);
    p.valueAt(ParamId::velToOpen, "VEL → OPEN", 0, 2);
    p.valueAt(ParamId::velToBright, "VEL → BRIGHT", 1, 2);
    p.valueAt(ParamId::panSpread, "PAN SPREAD", 0, 3);
    p.valueAt(ParamId::stereoWidth, "WIDTH", 1, 3);
    return page;
}

// ============================================================================
// MOTION (M1..M4) & 32-SLOT VIA-SCALED MATRIX PAGES
// ============================================================================
std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string heading = "MOTION  ·  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, heading, [&ctx, field] { return choiceText(ctx, field(ModField::shape)); });
    Page& p = *page;
    p.setTabs(
        {"M1", "M2", "M3", "M4", "MATRIX"}, [&ctx] { return std::clamp(ctx.motionTab, 0, kMatrixTab); },
        [&ctx](int tab) { ctx.setMotion(tab); });
    p.toggle(field(ModField::on), "On");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");

    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (kLeftW - 16.0f) * 0.5f;
        const float y = p.leftBottom() + p.px(2.0f);
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };

    hba::kit::MotionValues values;
    values.length = static_cast<int>(field(ModField::rate));
    values.hz = static_cast<int>(field(ModField::hz));
    values.feel = static_cast<int>(field(ModField::feel));
    values.speed = static_cast<int>(field(ModField::speed));
    values.phase = static_cast<int>(field(ModField::phase));
    values.swing = static_cast<int>(field(ModField::swing));
    values.sustain = static_cast<int>(field(ModField::sustain));
    values.depth = static_cast<int>(field(ModField::depth));
    hba::kit::addMotionValues(p, mod, values);
    hba::kit::addMotion(p, mod);
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  ·  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.setTabs(
        {"M1", "M2", "M3", "M4", "MATRIX"}, [&ctx] { return std::clamp(ctx.motionTab, 0, kMatrixTab); },
        [&ctx](int tab) { ctx.setMotion(tab); });
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    hba::kit::addMatrix(p, 176.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(matrixStationPage(ctx));
        addPage(cymbalStationPage(ctx));
        addPage(shakerStationPage(ctx));
        addPage(grooveStationPage(ctx));
        addPage(toneFxStationPage(ctx));
        addPage(voicingStationPage(ctx));
        for (int m = 0; m < kModCount; ++m)
            addPage(modPage(ctx, m));
        addPage(matrixPage(ctx));
        addPage(hba::kit::makeResponsesPage(ctx));
        addPage(makeLibrary(ctx));
        showInitialPage();
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    std::size_t wanted() const override {
        switch (context_.focus) {
        case Focus::motion:
            return static_cast<std::size_t>(kStationCount + std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pageCount() - 1;
        default:
            return static_cast<std::size_t>(context_.focus);
        }
    }
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace ss::ui
