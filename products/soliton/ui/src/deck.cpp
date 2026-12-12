// SPDX-License-Identifier: AGPL-3.0-or-later
#include "panels.h"

#include "hba/dsp/ensemble_space.h"
#include "so/spectrum.h"
#include "so/echo.h"

#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace so::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::kRightW;
using hba::kit::kRightX;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

constexpr float kLowHz = 20.0f;
constexpr float kHighHz = 20000.0f;
constexpr float kFloorDb = -24.0f;
constexpr float kCeilingDb = 18.0f;
inline const Axis kFreqAxis{kLowHz, kHighHz, true};

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::vector<hba::kit::GridLine> dbLines() {
    return {{+12.0f, "+12"}, {0.0f, "0 dB", true}, {-12.0f, "-12"}, {-24.0f, "-24"}};
}

void xy(Graph& g, Context& ctx, const char* name, ParamId a, ParamId b, std::function<bool()> shown = {}) {
    Graph::Handle h;
    h.name = name;
    h.shown = std::move(shown);
    h.x = static_cast<int>(a);
    h.y = static_cast<int>(b);
    h.place = [&ctx, a, b](bool played) {
        const auto& p = played ? ctx.model.playedParams() : ctx.model.restParams();
        return visage::Point{toNormalized(spec(a), p[a]), toNormalized(spec(b), p[b])};
    };
    h.pick = [&ctx, a, b](visage::Point u) {
        ctx.model.set(a, ctx.model.throughRoutes(a, fromNormalized(spec(a), u.x)));
        ctx.model.set(b, ctx.model.throughRoutes(b, fromNormalized(spec(b), u.y)));
    };
    g.addHandle(std::move(h));
}

using Id = ParamId;

void watchSpectrum(Graph& g, Context& ctx) {
    g.watch = [&ctx, previous = ImagePtr{}, generation = 0.f]() mutable {
        Key key;
        key.add(ctx.model.wiredKey());
        key.add(static_cast<float>(ctx.auditionNote));
        key.add(static_cast<float>(ctx.model.sampleRate()));
        for (float v : ctx.model.playedParams().values)
            key.add(v);
        const auto image = ctx.model.image();
        if (previous != image) {
            previous = image;
            generation += 1.f;
        }
        key.add(generation);
        return key.asFloat();
    };
}

void values(Page& p, std::initializer_list<Id> ids) {
    int i = 0;
    for (auto id : ids) {
        p.valueAt(id, spec(id).name.data(), i % 2, i / 2);
        ++i;
    }
}

std::unique_ptr<Page> flowPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FLOW   /   HARMONICS", [] { return "Wavefront"; });
    auto& p = *page;
    p.setRole("Louder partials push into their neighbours. Viscosity softens the crest.");
    p.leftValue(Id::shape, "SHAPE");
    p.leftValue(Id::tilt, "TILT");
    auto& g = p.display();
    g.setInsets(18, 28, 18, 21);
    xy(g, ctx, "Advection · Viscosity", Id::advection, Id::viscosity);
    watchSpectrum(g, ctx);
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& q = ctx.model.playedParams();
        const auto output = ctx.field(q);
        const auto input = beforeFlow(q, output, static_cast<float>(ctx.model.sampleRate()), ctx.model.image().get());
        hba::kit::drawCaption(canvas, graph, "FLOW   /   H2 – H49     ·     BEFORE AND AFTER");
        const float x = graph.plotX(), w = graph.plotW(), y = graph.plotY(), h = graph.plotH();
        for (int i = 0; i <= 4; i++)
            hline(canvas, x, y + h * .25f * static_cast<float>(i), w, 1, ctx.theme.inkA(.09f));
        for (std::size_t i = 1; i <= 48; ++i) {
            const float xx = x + (static_cast<float>(i) - .5f) * w / 48.f;
            auto tip = [&](float v) {
                return y + h * (1.f - std::clamp((20.f * std::log10(std::max(v, 1.e-4f)) + 66.f) / 72.f, 0.f, 1.f));
            };
            float a = tip(input.harmonics[i]), b = tip(output.harmonics[i]);
            vline(canvas, xx, b, y + h - b, w / 80.f, hba::ui::colour::withAlpha(violet(), .42f));
            hline(canvas, xx - w / 160.f, b, w / 80.f, graph.px(2), violet());
            hline(canvas, xx - w / 128.f, a, w / 64.f, graph.px(1.2f), ctx.theme.inkA(.7f));
        }
    };
    values(p, {Id::advection, Id::viscosity, Id::prism, Id::stretch, Id::breath, Id::grain, Id::ripple, Id::phase});
    return page;
}

std::unique_ptr<Page> sourcePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SOURCE   /   RESYNTHESIS", [] { return "Imprint"; });
    auto& p = *page;
    p.setRole("Drop a WAV or PNG to play its spectrum. Scan from left to right.");
    auto& load = p.own<hba::kit::TextButton>(ctx, "Import WAV or PNG…", [&ctx] { ctx.model.chooseImage(); });
    auto& clear = p.own<hba::kit::TextButton>(ctx, "Clear", [&ctx] { ctx.model.clearImage(); });
    p.place(load, kLeftX, 143, 156, 28);
    p.place(clear, kLeftX + 170, 143, 64, 28);
    p.value(Id::subLevel, "ANCHOR", kLeftX, 193, 118);
    p.value(Id::width, "WIDTH", kLeftX + 140, 193, 118);
    auto& g = p.display();
    g.setInsets(14, 30, 14, 21);
    watchSpectrum(g, ctx);
    xy(g, ctx, "Position · Import mix", Id::position, Id::importMix, [&ctx] { return ctx.model.image() != nullptr; });
    xy(g, ctx, "Shape · Tilt", Id::shape, Id::tilt, [&ctx] { return !ctx.model.image(); });
    g.onPaint = [&ctx, &clear](visage::Canvas& canvas, Graph& graph) {
        const auto im = ctx.model.image();
        clear.setEnabled(im != nullptr);
        const auto& q = ctx.model.playedParams();
        const float x = graph.plotX(), w = graph.plotW(), y = graph.plotY(), h = graph.plotH();
        if (!im) {
            hba::kit::drawCaption(canvas, graph, "INTERNAL   /   SHAPE");
            const auto frame = ctx.field(q);
            for (std::size_t i = 0; i < 96; ++i) {
                float v = std::clamp(std::sqrt(frame.harmonics[i]), 0.f, 1.f);
                vline(canvas, x + w * (.5f + static_cast<float>(i)) / 96.f, y + h * (1.f - v), v * h, w / 145.f,
                      violet());
            }
            return;
        }
        hba::kit::drawCaption(canvas, graph, hba::kit::fitText(ctx, im->name, w - graph.px(40), 11.f));
        constexpr int rows = 64;
        const float dx = w / SpectralImage::columns, dy = h / rows;
        for (int i = 0; i < SpectralImage::columns; ++i) {
            const auto& column = im->amplitudes[static_cast<std::size_t>(i)];
            std::size_t start = 1;
            for (int j = 0; j < rows; ++j) {
                const auto stop =
                    static_cast<std::size_t>(std::round(std::exp2(1.f + 8.f * static_cast<float>(j + 1) / rows)));
                float a = 0.f;
                for (auto k = start; k < stop; ++k)
                    a = std::max(a, column[k]);
                start = stop;
                const float light = std::clamp(std::sqrt(a), 0.f, 1.f);
                if (light < .01f)
                    continue;
                canvas.setColor(hba::ui::colour::withAlpha(hba::ui::colour::lerpArgb(violet(), ice(), light), light));
                canvas.rectangle(x + dx * static_cast<float>(i), y + h - dy * static_cast<float>(j + 1), dx + .2f,
                                 dy + .2f);
            }
        }
        const auto& v = ctx.model.visuals();
        const float pos = v.activeVoices > 0 ? v.scanPosition : q[Id::position];
        vline(canvas, x + pos * w, y, h, graph.px(1.5f), ctx.theme.ink);
    };
    values(p, {Id::shape, Id::tilt, Id::odd, Id::detune});
    int index = 4;
    for (auto id : {Id::position, Id::importMix, Id::scanRate, Id::scanDepth}) {
        p.valueAt(id, spec(id).name.data(), index % 2, index / 2).setRelevant([&ctx] {
            return ctx.model.image() != nullptr;
        });
        ++index;
    }
    return page;
}

std::unique_ptr<Page> maskPage(Context& ctx, bool vowel) {
    auto page = std::make_unique<Page>(ctx, "SPECTRUM   /   AMPLITUDE",
                                       [vowel] { return vowel ? "Vowels" : "Spectral filter"; });
    auto& p = *page;
    p.setRole(vowel ? "Move three resonances through A, E, I, O and U."
                    : "Carve the upper partials with a pair of slopes and moving notches.");
    p.leftValue(Id::subLevel, "ANCHOR");
    p.leftValue(Id::tilt, "TILT");
    auto& g = p.display();
    g.setInsets(34, 26, 12, 20);
    watchSpectrum(g, ctx);
    if (vowel) {
        xy(g, ctx, "Vowel · Focus", Id::formant, Id::focus);
        values(p, {Id::formant, Id::focus, Id::formantMix, Id::breath, Id::grain, Id::odd, Id::width, Id::orbit});
    } else {
        xy(g, ctx, "Cutoff · Resonance", Id::cutoff, Id::resonance);
        values(p, {Id::cutoff, Id::resonance, Id::highpass, Id::fltEnvAmt, Id::phaserMix, Id::phaserRate,
                   Id::phaserOffset, Id::phaserSpacing});
    }
    g.onPaint = [&ctx, vowel, trace = std::make_shared<Trace>(),
                 reference = std::make_shared<Trace>()](visage::Canvas& canvas, Graph& graph) {
        const auto& v = ctx.model.visuals();
        const auto& q = ctx.model.playedParams();
        const float cutoff = v.activeVoices > 0 ? v.effectiveCutoffHz : q[Id::cutoff];
        hba::kit::drawCaption(canvas, graph,
                              vowel ? "VOWEL   /   WHITE AT FULL MIX" : "FILTER   +   PHASER   +   VOWEL");
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines());
        std::array<float, 1024> db{}, full{};
        auto wet = q;
        wet[Id::formantMix] = 1.f;
        const auto phase = v.activeVoices > 0 ? v.phaserPhase : 0.f;
        const spectral::Mask playedMask(q, cutoff, phase);
        const spectral::Mask wetMask(wet, cutoff, phase);
        const auto decibels = [](float a) {
            return std::clamp(20.f * std::log10(std::max(a, .0001f)), kFloorDb, kCeilingDb);
        };
        for (std::size_t i = 0; i < db.size(); ++i) {
            const float hz = kFreqAxis.value(static_cast<float>(i) / (db.size() - 1));
            db[i] = decibels(playedMask.gain(hz));
            if (vowel)
                full[i] = decibels(wetMask.gain(hz));
        }
        if (vowel) {
            reference->set(full, kFloorDb, kCeilingDb);
            reference->draw(canvas, graph, Look::ghost);
            for (auto band : wetMask.bands) {
                const float x = graph.plotX() + kFreqAxis.unit(band) * graph.plotW();
                vline(canvas, x, graph.plotY(), graph.plotH(), graph.px(1), ctx.theme.accentA(.21f));
            }
        }
        trace->set(db, kFloorDb, kCeilingDb);
        trace->draw(canvas, graph, Look::light, 0.f, 1.f);
    };
    return page;
}

std::unique_ptr<Page> envelopesPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "ENVELOPES   /   PER NOTE", [] { return "Contours"; });
    auto& p = *page;
    p.setRole("Shape loudness, filter movement and a third assignable envelope.");
    p.leftValue(Id::velToAmp, "VELOCITY");
    p.leftValue(Id::fltEnvAmt, "FILTER DEPTH");
    auto& ampGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain,
                                               ParamId::ampRelease, [&ctx] { return ctx.model.visuals().ampEnvPeak; });
    auto& fltGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::fltAttack, ParamId::fltDecay, ParamId::fltSustain,
                                               ParamId::fltRelease, [&ctx] { return ctx.model.visuals().fltEnvPeak; });
    auto& modGraph = p.own<hba::kit::EnvGraph>(ctx, ParamId::modAttack, ParamId::modDecay, ParamId::modSustain,
                                               ParamId::modRelease, [&ctx] { return ctx.model.visuals().modEnvPeak; });
    p.place(ampGraph, kCentreX, 34.0f, 156.0f, 155.0f);
    p.place(fltGraph, kCentreX + 166.0f, 34.0f, 156.0f, 155.0f);
    p.place(modGraph, kCentreX + 332.0f, 34.0f, 156.0f, 155.0f);

    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "AMP ENVELOPE", p.px(kCentreX), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f);
        caps(canvas, ctx, "FILTER ENVELOPE", p.px(kCentreX + 166.0f), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f,
             visage::Font::kLeft, 0.0f, violet());
        caps(canvas, ctx, "MOD ENVELOPE", p.px(kCentreX + 332.0f), p.px(12.0f), p.px(11.0f), 0.58f, 8.2f,
             visage::Font::kLeft, 0.0f, ice());
    };

    for (int i = 0; i < 4; ++i) {
        const auto id = static_cast<Id>(static_cast<int>(Id::modAttack) + i);
        p.value(id, spec(id).name.data(), kCentreX + static_cast<float>(i) * 124, 210, 108);
    }
    values(p, {Id::ampAttack, Id::ampDecay, Id::ampSustain, Id::ampRelease, Id::fltAttack, Id::fltDecay, Id::fltSustain,
               Id::fltRelease});
    return page;
}

std::unique_ptr<Page> voicingPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PLAY   /   VOICING", [&ctx] { return choiceText(ctx, Id::voiceMode); });
    auto& p = *page;
    p.setRole("Set how notes connect.");
    hba::kit::voicingColumn(p, voicing());
    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 24, kCentreW, 224);
    glide.animate = [&ctx] { return ctx.model.sounding(); };
    values(p,
           {Id::glideMs, Id::velToAmp, Id::subLevel, Id::width, Id::orbit, Id::motion, Id::ampAttack, Id::ampRelease});
    return page;
}

std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  ·  OUTPUT", [] { return std::string("Crystal Space"); });
    Page& p = *page;
    p.setRole("Spread the overtones into a stereo ensemble and a diffused echo.");
    p.toggle(ParamId::echoSync, "Sync Echo to Tempo");
    auto& divChooser = p.chooser(ParamId::echoDiv, "ECHO DIVISION");
    divChooser.setRelevant([&ctx] { return flagOf(ctx, ParamId::echoSync); });
    p.toggle(ParamId::limit, "Output Ceiling Limiter");
    p.toggle(ParamId::touchPlay, "Stage Touch Play");

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, 186.0f);
    g.setInsets(16.0f, 24.0f, 16.0f, 18.0f);
    {
        Graph::Handle eh;
        eh.name = "Echo Time · Feedback";
        eh.x = static_cast<int>(ParamId::echoTime);
        eh.y = static_cast<int>(ParamId::echoFeedback);
        eh.shown = [&ctx] { return !flagOf(ctx, ParamId::echoSync); };
        eh.place = [&ctx](bool played) {
            const float tm = played ? ctx.model.played(static_cast<int>(ParamId::echoTime))
                                    : ctx.model.restParams()[ParamId::echoTime];
            const float fb = played ? ctx.model.played(static_cast<int>(ParamId::echoFeedback))
                                    : ctx.model.restParams()[ParamId::echoFeedback];
            return visage::Point{toNormalized(spec(ParamId::echoTime), tm), std::clamp(fb / 0.90f, 0.0f, 1.0f)};
        };
        eh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::echoTime, fromNormalized(spec(ParamId::echoTime), std::clamp(u.x, 0.0f, 1.0f)));
            ctx.model.set(ParamId::echoFeedback, std::clamp(u.y * 0.90f, 0.0f, 0.90f));
        };
        g.addHandle(std::move(eh));
    }
    {
        Graph::Handle sh;
        sh.name = "Diffusion · Feedback";
        sh.x = static_cast<int>(ParamId::echoDiffusion);
        sh.y = static_cast<int>(ParamId::echoFeedback);
        sh.shown = [&ctx] { return flagOf(ctx, ParamId::echoSync); };
        sh.place = [&ctx](bool played) {
            const float diff = played ? ctx.model.played(static_cast<int>(ParamId::echoDiffusion))
                                      : ctx.model.restParams()[ParamId::echoDiffusion];
            const float fb = played ? ctx.model.played(static_cast<int>(ParamId::echoFeedback))
                                    : ctx.model.restParams()[ParamId::echoFeedback];
            return visage::Point{std::clamp(diff, 0.0f, 1.0f), std::clamp(fb / 0.90f, 0.0f, 1.0f)};
        };
        sh.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::echoDiffusion, std::clamp(u.x, 0.0f, 1.0f));
            ctx.model.set(ParamId::echoFeedback, std::clamp(u.y * 0.90f, 0.0f, 0.90f));
        };
        g.addHandle(std::move(sh));
    }
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::echoMix));
        k.add(ctx.model.get(ParamId::echoTime));
        k.add(ctx.model.get(ParamId::echoFeedback));
        k.add(ctx.model.get(ParamId::echoDiffusion));
        k.add(ctx.model.get(ParamId::echoSync));
        k.add(ctx.model.get(ParamId::echoDiv));
        return k.asFloat();
    };
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        using Echo = hba::dsp::HadamardCrystalEcho;
        const float mix = played[ParamId::echoMix];
        const auto feedback =
            static_cast<float>(echoFeedback(played[ParamId::echoFeedback], played[ParamId::echoDiffusion]));
        const float direct = 1.f - static_cast<float>(Echo::kDirectFade) * played[ParamId::echoDiffusion];
        const bool sync = played.on(ParamId::echoSync);
        const auto div = static_cast<std::size_t>(played.choice(ParamId::echoDiv));
        const float period = sync ? static_cast<float>(kEchoDivQuarters[div]) : played[ParamId::echoTime];
        const float window = sync ? std::exp2(std::ceil(std::log2(4.f * period))) : 4800.f;
        const float interval = period / window;
        const auto time =
            sync ? upper(choices::echoDiv[div]) : ctx.model.format(ParamId::echoTime, played[ParamId::echoTime]);
        const std::string mode =
            sync ? std::to_string(static_cast<int>(window)) + (window == 1.f ? " BEAT" : " BEATS") + "  ·  DIFF / FB"
                 : "4.8 S  ·  TIME / FB";
        hba::kit::drawCaption(canvas, graph, "DIRECT ECHO  ·  " + time + "  ·  " + (mix > 1.e-5f ? mode : "DRY"));

        const float x = graph.plotX(), y = graph.plotY(), w = graph.plotW(), h = graph.plotH();
        for (int i = 0; i <= 4; ++i) {
            hline(canvas, x, y + h * .25f * static_cast<float>(i), w, graph.px(1.f), t.inkA(.09f));
            canvas.setColor(t.inkA(.06f));
            canvas.rectangle(x + w * .25f * static_cast<float>(i), y, graph.px(1.f), h);
        }
        // Small-signal direct component, before the diffusion network and feedback damping.
        for (bool startsRight : {false, true}) {
            float position = 0.f;
            float level = mix * static_cast<float>(Echo::kReturnGain) * direct;
            float prevX = x, prevY = y;
            bool right = startsRight;
            for (int i = 0; i < 64 && level > .001f; ++i) {
                position += interval * (right ? static_cast<float>(Echo::kRightTime) : 1.f);
                if (position > 1.f)
                    break;
                const float tipX = x + position * w + graph.px(right ? -1.6f : 1.6f);
                const float tipY = y - h * std::log10(level) / 3.f;
                const unsigned col = right ? ice() : violet();
                if (i > 0) {
                    canvas.setColor(hba::ui::colour::withAlpha(col, .29f));
                    canvas.segment(prevX, prevY, tipX, tipY, graph.px(1.1f), true);
                }
                canvas.setColor(hba::ui::colour::withAlpha(col, .54f));
                canvas.rectangle(tipX - graph.px(1.f), tipY, graph.px(2.f), y + h - tipY);
                canvas.setColor(col);
                canvas.circle(tipX - graph.px(1.6f), tipY - graph.px(1.6f), graph.px(3.2f));
                prevX = tipX;
                prevY = tipY;
                level *= feedback * direct;
                right = !right;
            }
        }
    };

    constexpr float kSubW = 91.0f;
    constexpr float kSubPitch = 99.2f;
    constexpr float kSubY = 214.0f;
    p.value(ParamId::chorusRate, "ENS RATE", kCentreX, kSubY, kSubW);
    p.value(ParamId::orbit, "ORBIT", kCentreX + kSubPitch, kSubY, kSubW);
    p.value(ParamId::echoDiffusion, "DIFFUSE", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::echoDamp, "DAMP", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::ceiling, "CEILING", kCentreX + 4.0f * kSubPitch, kSubY, kSubW).setRelevant([&ctx] {
        return flagOf(ctx, ParamId::limit);
    });

    p.valueAt(ParamId::chorusMix, "ENSEMBLE", 0, 0);
    p.valueAt(ParamId::chorusDepth, "ENS DEPTH", 1, 0);
    p.valueAt(ParamId::phaserMix, "PHASER", 0, 1);
    p.valueAt(ParamId::phaserRate, "PHASER RATE", 1, 1);
    p.valueAt(ParamId::echoMix, "ECHO MIX", 0, 2);
    auto& echoTimeTape = p.valueAt(ParamId::echoTime, "ECHO TIME", 1, 2);
    echoTimeTape.setRelevant([&ctx] { return !flagOf(ctx, ParamId::echoSync); });
    p.valueAt(ParamId::echoFeedback, "ECHO FB", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

// ============================================================================
// 7. SHARED MOTION MODULATOR & MATRIX PAGES
// ============================================================================
std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  ·  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
    });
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
        addPage(flowPage(ctx));
        addPage(sourcePage(ctx));
        addPage(maskPage(ctx, false));
        addPage(maskPage(ctx, true));
        addPage(envelopesPage(ctx));
        addPage(voicingPage(ctx));
        addPage(spacePage(ctx));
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

} // namespace so::ui
