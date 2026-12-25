// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The deck: one page per station, in the studio's grammar (choices left, the picture that is the control in
// the centre, compact values right), each drawing from the formulas the engine plays (dp/circuit.h): Filter 1 and
// Filter 2 (the model, its own response in both channels, and its six values, named for what they do on that
// model), Circuit (the routing, the link and the balance, with what comes out in magnitude or phase), Follow (the
// envelope follower) and Output (levels in and out, the limiter, latency and the voicing). Then the four Motion
// modulators, the matrix, the responses and the library.
#include "gallery.h"
#include "panels.h"
#include "pictures.h"

#include <hba/kit/deck.h>
#include <hba/kit/field.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace dp::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::kRightW;
using hba::kit::kRightX;
using hba::kit::Trace;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// A host restore may have changed the active selector since the menu opened.
// Commit the chosen sound through the same pair of parameters as a tile.
void bindPick(Context& ctx, hba::kit::Chooser& chooser, int filter, bool instrument) {
    chooser.setPick([&ctx, filter, instrument](int index) {
        const int studio = instrument ? choiceOf(ctx, filterParam(filter, FilterField::model)) : index;
        selectVoice(ctx, filter, FilterChoice::from(studio, instrument ? index : 0));
    });
}

std::unique_ptr<Page> filterPage(Context& ctx, int filter, std::shared_ptr<Pictured> pictured) {
    const auto id = [filter](FilterField field) { return filterParam(filter, field); };
    const std::string number = std::to_string(filter + 1);
    auto page = std::make_unique<Page>(ctx, "FILTER " + number,
                                       [&ctx, filter] { return std::string(voice(ctx, filter).title); });
    Page& p = *page;
    const auto description = [](FilterChoice choice) {
        const auto& v = voice(choice);
        if (v.source == Source::kymogram) {
            constexpr std::array<const char*, vn::kZModelCount> guide{
                "Turn Morph to trade a low peak for a dip while the upper bands rise.",
                "Sweep Morph from an open Ah to a bright Ee. Set the vocal register with Frequency.",
                "Move four deep notches up together. Raise Transform to narrow the cuts.",
                "Bring high and low bands towards each other with Morph. Try a slow triangle wave.",
                "Raise Morph to lift the vowel. Use Frequency to transpose the whole voice.",
                "Open the low-pass into a notch with Morph. Sweep Frequency across a bass line.",
                "Lift the sub and deepen the cut above it with Morph. Tune the scoop with Frequency.",
                "Bring two ringing peaks together with Morph. Lower Transform for a broader sound.",
                "Turn six peaks into six notches. Move Frequency to sweep the comb.",
                "Sweep Morph from low-pass to high-pass. Frequency sets the centre of the sweep.",
                "Strike the unevenly spaced peaks with drums. Raise Transform for a longer ring.",
                "Tune the odd harmonics with Frequency. Raise Morph to shorten the tube.",
                "Move the vocal peaks with Morph. Try routing the input envelope to it.",
                "Sweep Morph to raise the growl. Lower Transform to broaden the resonances.",
                "Raise Morph for a fuller low end and softer highs. Set the roll-off with Frequency.",
                "Blend with the dry signal to hear four allpasses sweep through cancellation."};
            return std::string(guide[static_cast<std::size_t>(choice.instrument() - kFirstKymogram)]);
        }
        if (v.source == Source::nitride) {
            constexpr std::array<const char*, 6> guide{
                "Shape the feedback with a sine wave. Raise Resonance to bring out its harmonics.",
                "Push the compensated ladder into saturation while keeping the low end.",
                "Blend the second pole into the fourth to let more high frequencies through.",
                "Increase Saturation to soften the feedback in this three-pole ladder.",
                "Sweep from low-pass through a notch to high-pass. The notch sits at 50%.",
                "Move six allpass stages together. Depth blends their shifting notches into the dry sound."};
            return std::string(guide[static_cast<std::size_t>(choice.instrument() - 1)]);
        }
        using M = hba::dsp::FilterModel;
        switch (choice.studio()) {
        case M::lp12:
        case M::lp24:
            return std::string("Roll off the highs. Raise Resonance to bring out a peak just before the cutoff.");
        case M::hp12:
        case M::hp24:
            return std::string("Cut the lows. Raise Resonance to give the new bottom edge more weight.");
        case M::bp12:
        case M::bp24:
            return std::string("Isolate one band. Raise Resonance to narrow the focus around the cutoff.");
        case M::notch:
            return std::string("Cut a hole in the sound. Turn up Resonance to make the cut narrower.");
        case M::peak:
            return std::string("Sweep the centre of the peak with Cutoff. Resonance tightens the band.");
        case M::allpass:
            return std::string("Rotate phase around the cutoff. Blend with a dry signal to hear the cancellation.");
        case M::morph:
            return std::string("Sweep from low-pass through band-pass to high-pass. The band sits at 50%.");
        case M::ladder6:
        case M::ladder12:
        case M::ladder18:
        case M::ladder24:
            return std::string(v.detail) + " of a saturating ladder. High resonance can sustain a tone on its own.";
        case M::ms20:
            return std::string("Drive a two-pole low-pass into saturation. High resonance can sustain a tone.");
        case M::variLp:
        case M::variHp:
            return std::string("Set the slope continuously from 6 to 36 dB per octave. Sweep it with a macro.");
        case M::variBp:
            return std::string("Start at a gentle low-pass. Raise Slope to blend in up to three band-pass stages.");
        case M::vowel:
            return std::string("Sweep through A, E, I, O and U. Focus sharpens the three formants.");
        case M::stagger5:
            return std::string("Sweep five resonant bands together. Resonance brings out the gaps between them.");
        case M::combPos:
        case M::combNeg:
            return std::string("Tune the delay to a note. Add feedback to stretch a short hit into a ringing tone.");
        case M::freqShift:
            return std::string("Shift centres at 1 kHz. Feedback widens the stereo detune except in Mid/Side.");
        case M::thru:
            break;
        }
        return std::string{};
    };
    p.setRole(description(selected(ctx, filter)));
    p.group("Controls");
    auto& bypass = p.own<hba::kit::Toggle>(ctx, id(FilterField::on), "On");
    p.place(bypass, kLeftX, 162, 68, 22);
    auto& studio = p.own<hba::kit::Chooser>(ctx, id(FilterField::model), "MODEL");
    auto& instrument = p.own<hba::kit::Chooser>(ctx, instrumentParam(filter), "INSTRUMENT");
    bindPick(ctx, studio, filter, false);
    bindPick(ctx, instrument, filter, true);
    p.place(studio, kLeftX + 78, 162, 210, 22);
    p.place(instrument, kLeftX + 78, 162, 210, 22);
    auto& browse = p.own<hba::kit::TextButton>(ctx, "Browse filters", [&ctx, filter] { ctx.browse(filter); }, 12.5f);
    browse.setActive(true);
    p.place(browse, kLeftX, 207, 158, 36);
    std::vector<visage::Frame*> buttons{&browse};
    for (const int direction : {-1, 1}) {
        auto& button = p.own<hba::kit::TextButton>(
            ctx, direction < 0 ? "‹" : "›", [&ctx, filter, direction] { stepVoice(ctx, filter, direction); }, 19.0f);
        button.setActive(true);
        button.setName(direction < 0 ? "Previous filter model" : "Next filter model");
        p.place(button, kLeftX + (direction < 0 ? 171.0f : 229.0f), 207, 54, 36);
        buttons.push_back(&button);
    }
    auto* gallery = p.adopt(makeGalleryCover(ctx, filter));
    p.cover(*gallery, 0.0f, 0.0f, 1280.0f, hba::kit::kDeckH);
    p.onDraw = [&ctx, filter, buttons](visage::Canvas& canvas) {
        const auto colour = filterColour(filter);
        if (ctx.narrow) { // the picture's caption names the filter
            for (const auto* button : buttons) {
                if (!button->isVisible())
                    continue;
                canvas.setColor(button == buttons.front() ? hba::ui::colour::withAlpha(colour, 0.11f)
                                                          : ctx.theme.inkA(0.06f));
                canvas.roundedRectangle(button->x(), button->y(), button->width(), button->height(), ctx.px(5));
            }
            return;
        }
        const auto& v = voice(ctx, filter);
        caps(canvas, ctx, brandName(v.source), ctx.px(kLeftX + 83), ctx.px(24), ctx.px(12), 0.96f, 9.5f,
             visage::Font::kLeft, 0, colour);
        for (const auto& [left, w] : {std::pair{0, 158}, std::pair{171, 54}, std::pair{229, 54}}) {
            const float x = ctx.px(kLeftX + static_cast<float>(left)), y = ctx.px(207);
            canvas.setColor(left == 0 ? hba::ui::colour::withAlpha(colour, 0.11f) : ctx.theme.inkA(0.06f));
            canvas.roundedRectangle(x, y, ctx.px(static_cast<float>(w)), ctx.px(36), ctx.px(5));
        }
    };

    auto& g = p.display();
    g.setName("Response");
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    g.addHandle(filterHandle(ctx, pictured, filter));
    const auto traces = std::make_shared<std::array<Trace, 4>>();
    g.watch = [&ctx, pictured, id] {
        return ctx.model.wiredKey() + pictured->key() + ctx.model.get(id(FilterField::model)) * 3.0f;
    };
    g.onPaint = [&ctx, pictured, traces, filter](visage::Canvas& canvas, Graph& graph) {
        const Pictures& now = pictured->now();
        const auto f = static_cast<std::size_t>(filter);
        const auto& info = modelInfo(ctx, filter);
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                           Axis{kFloorDb, kCeilingDb}, dbLines(graph));
        const auto& v = voice(ctx, filter);
        std::string caption = upper(v.detail);
        if (ctx.narrow) // where the page has no title to say it
            caption = upper(brandName(v.source)) + "  \xc2\xb7  " + upper(v.title) + "  \xc2\xb7  " + caption;
        if (!now.hasResponse[f])
            caption += "  \xc2\xb7  NO RESPONSE CURVE";
        else if (info.nonlinear)
            caption += "  \xc2\xb7  SMALL SIGNAL";
        hba::kit::drawCaption(canvas, graph, caption);
        if (!now.hasResponse[f])
            return;
        const unsigned light = filterColour(filter);
        const float presence = now.on[f] ? 1.0f : 0.3f;
        const int channel = now.channelOf(filter);
        const auto c = static_cast<std::size_t>(channel);
        // The other filter, faint, for where this one sits against it.
        const auto other = static_cast<std::size_t>(1 - filter);
        if (now.hasResponse[other] && now.on[other]) {
            (*traces)[3].set(now.filter[other][static_cast<std::size_t>(now.channelOf(1 - filter))], kFloorDb,
                             kCeilingDb);
            (*traces)[3].draw(canvas, graph, Look::ghost, -1.0f, 0.7f);
        }
        if (ctx.model.sounding()) { // where it sits at rest
            (*traces)[2].set(pictured->rest().filter[f][c], kFloorDb, kCeilingDb);
            (*traces)[2].draw(canvas, graph, Look::ghost);
        }
        // Set apart by Spread: the right channel's curve behind the left's.
        const bool apart =
            sharesChannels(now.routing) &&
            std::abs(ctx.model.played(static_cast<int>(filterParam(filter, FilterField::spread)))) > 0.001f;
        if (apart) {
            (*traces)[1].set(now.filter[f][1], kFloorDb, kCeilingDb);
            (*traces)[1].draw(canvas, graph, Look::ink, -1.0f, 0.5f * presence);
        }
        (*traces)[0].setTint(light);
        (*traces)[0].set(now.filter[f][c], kFloorDb, kCeilingDb);
        (*traces)[0].draw(canvas, graph, Look::light, dbUnit(kFloorDb), presence);
        if (now.on[f] && now.singsHz[f] >= kLowHz && now.singsHz[f] <= kHighHz) {
            const float x = graph.toX(kFreqAxis.unit(now.singsHz[f]));
            vline(canvas, x, graph.plotY(), graph.plotH(), std::max(1.0f, graph.px(1.0f)),
                  hba::ui::colour::withAlpha(light, 0.5f));
            caps(canvas, ctx, "SINGS  " + upper(hzText(static_cast<double>(now.singsHz[f]))), x + graph.px(4.0f),
                 graph.plotY() + graph.px(2.0f), graph.px(10.0f), 0.9f, 8.0f, visage::Font::kLeft, 0.0f, light);
        }
        if (apart || !sharesChannels(now.routing)) {
            const float x = graph.plotX() + graph.plotW();
            if (apart)
                caps(canvas, ctx, "L", x - graph.px(30.0f), graph.px(10.0f), graph.px(10.0f), 0.95f, 8.5f,
                     visage::Font::kLeft, 0.0f, light);
            caps(canvas, ctx, apart ? "R" : channelName(now.routing, channel), x - graph.px(16.0f), graph.px(10.0f),
                 graph.px(10.0f), apart ? 0.5f : 0.9f, 8.5f);
        }
    };
    g.describe = [pictured, filter](visage::Point unit) {
        const Pictures& now = pictured->now();
        const auto f = static_cast<std::size_t>(filter);
        const auto i = now.nearest(unit.x);
        const std::string hz = hzText(now.hz(i));
        if (!now.hasResponse[f])
            return hz;
        char buf[32];
        std::snprintf(buf, sizeof buf, "  %+.1f dB",
                      static_cast<double>(now.filter[f][static_cast<std::size_t>(now.channelOf(filter))][i]));
        return hz + buf;
    };

    // The six values, the first three named for what they do on this model (hba::dsp::FilterInfo).
    auto& cutoff = p.valueAt(id(FilterField::cutoff), "CUTOFF", 0, 0);
    auto& res = p.valueAt(id(FilterField::res), "RESONANCE", 1, 0);
    auto& shape = p.valueAt(id(FilterField::shape), "SHAPE", 0, 1);
    p.valueAt(id(FilterField::drive), "DRIVE", 1, 1);
    auto& spread = p.valueAt(id(FilterField::spread), "SPREAD", 0, 2);
    p.valueAt(id(FilterField::level), "LEVEL", 1, 2);
    cutoff.setRelevant([&ctx, filter] { return !modelInfo(ctx, filter).cutoff.empty(); });
    res.setRelevant([&ctx, filter] { return !modelInfo(ctx, filter).res.empty(); });
    shape.setRelevant([&ctx, filter] { return !modelInfo(ctx, filter).shape.empty(); });
    // Where each filter has a channel to itself there is nothing for Spread to set apart.
    spread.setRelevant([&ctx] { return sharesChannels(static_cast<Routing>(choiceOf(ctx, ParamId::routing))); });
    p.onTick = [&ctx, filter, &cutoff, &res, &shape, &p, &browse, &studio, &instrument, description,
                last = -1]() mutable {
        const auto choice = selected(ctx, filter);
        const int model = choice.index;
        browse.setLabel(ctx.browsing == filter ? "Show response" : "Browse filters");
        if (model == last)
            return false;
        last = model;
        auto& shown = choice.instrument() ? instrument : studio;
        auto& hidden = choice.instrument() ? studio : instrument;
        p.setShown(shown, true);
        if (hidden.hasKeyboardFocus())
            shown.requestKeyboardFocus();
        p.setShown(hidden, false);
        p.setRole(description(choice));
        p.resized();
        const auto& info = modelInfo(ctx, filter);
        const auto label = [filter](hba::kit::Tape& tape, std::string_view name) {
            tape.setLabel(upper(name));
            tape.setName("Filter " + std::to_string(filter + 1) + " " + std::string(name));
        };
        label(cutoff, info.cutoff.empty() ? "Cutoff" : info.cutoff);
        label(res, info.res.empty() ? "Resonance" : info.res);
        label(shape, info.shape.empty() ? "Shape" : info.shape);
        return true;
    };
    return page;
}

std::unique_ptr<Page> circuitPage(Context& ctx, std::shared_ptr<Pictured> pictured) {
    auto page = std::make_unique<Page>(ctx, "CIRCUIT", [&ctx] { return choiceText(ctx, ParamId::routing); });
    Page& p = *page;
    p.setRole("How the two are wired, which of them the sound leans on, and whether Filter 2 follows Filter 1.");
    p.group("Circuit");
    p.tokens(ParamId::routing, "ROUTING", 11.5f, 12.0f);
    p.toggle(ParamId::link, "Link Filter 2 to Filter 1");
    p.narrowOnly([&ctx, pictured] { return makeCircuitPicture(ctx, pictured); }, {112.0f, 150.0f});
    const auto view = std::make_shared<int>(0); // 0 magnitude, 1 phase

    auto& g = p.display();
    g.setName("Response of both filters");
    g.setInsets(34.0f, 24.0f, 10.0f, 20.0f);
    for (int f = 0; f < kFilterCount; ++f) {
        Graph::Handle h = filterHandle(ctx, pictured, f);
        // On the phase view there is no curve of its own to sit on: along the foot of the plot.
        auto onCurve = h.place;
        h.place = [onCurve, view](bool played) {
            const visage::Point at = onCurve(played);
            return *view == 0 ? at : visage::Point{at.x, 0.04f};
        };
        g.addHandle(std::move(h));
    }
    auto& show = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"Magnitude", "Phase"}; }, [view] { return *view; },
        [view](int i) { *view = i; }, 10.5f, 10.0f, 20.0f);
    p.place(show, kCentreX + kCentreW - 150.0f, 4.0f, 150.0f, 20.0f);
    // With fingers the two words have a row of their own over the picture, which would take the presses beside them.
    p.onLayout = [&ctx, &show, &g, before = std::move(p.onLayout)] {
        before();
        if (!ctx.touch)
            return;
        const float row = hba::ui::TouchRouter::kSquare;
        show.setBounds(show.x(), 0.5f * (row - show.height()), show.width(), show.height());
        g.setBounds(g.x(), row, g.width(), g.bottom() - row);
    };
    const auto traces = std::make_shared<std::array<Trace, 5>>();
    g.watch = [&ctx, pictured, view] {
        return ctx.model.wiredKey() + pictured->key() + static_cast<float>(*view) * 7.0f;
    };
    g.onPaint = [&ctx, pictured, traces, view](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Pictures& now = pictured->now();
        const std::string channels = now.parts ? std::string("  \xc2\xb7  ") + channelName(now.routing, 0) + " AND " +
                                                     channelName(now.routing, 1)
                                               : std::string();
        if (*view == 0) {
            hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                               Axis{kFloorDb, kCeilingDb}, dbLines(graph));
            hba::kit::drawCaption(canvas, graph, "IN TO OUT" + channels);
            for (int f = 0; f < kFilterCount; ++f) {
                const auto i = static_cast<std::size_t>(f);
                if (!now.hasResponse[i] || !now.on[i])
                    continue;
                auto& own = (*traces)[2 + i];
                own.setTint(filterColour(f));
                own.set(now.filter[i][static_cast<std::size_t>(now.channelOf(f))], kFloorDb, kCeilingDb);
                own.draw(canvas, graph, Look::light, -1.0f,
                         lerp(0.2f, 0.6f, static_cast<float>(std::clamp(now.in[i], 0.0, 1.0))));
            }
            if (ctx.model.sounding() && pictured->rest().drawable[0]) {
                (*traces)[4].set(pictured->rest().total[0], kFloorDb, kCeilingDb);
                (*traces)[4].draw(canvas, graph, Look::ghost);
            }
            if (now.parts && now.drawable[1]) {
                (*traces)[1].set(now.total[1], kFloorDb, kCeilingDb);
                (*traces)[1].draw(canvas, graph, Look::ink, -1.0f, 0.42f);
            }
            if (now.drawable[0]) {
                (*traces)[0].set(now.total[0], kFloorDb, kCeilingDb);
                (*traces)[0].draw(canvas, graph, Look::ink, dbUnit(kFloorDb));
            }
        } else {
            std::vector<hba::kit::GridLine> ys;
            for (float deg : {-180.0f, -90.0f, 0.0f, 90.0f, 180.0f}) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "%+.0f", static_cast<double>(deg));
                ys.push_back({deg, deg == 0.0f ? "0" : buf, deg == 0.0f});
            }
            hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz),
                               Axis{-180.0f, 180.0f}, ys);
            hba::kit::drawCaption(canvas, graph, "PHASE  \xc2\xb7  IN TO OUT" + channels);
            // Wrapped phase drawn as dots so a wrap reads as a jump, not a line across the plot.
            const float dot = graph.px(1.6f);
            for (int channel = now.parts ? 1 : 0; channel >= 0; --channel) {
                const auto c = static_cast<std::size_t>(channel);
                if (!now.drawable[c])
                    continue;
                canvas.setColor(t.inkA(channel == 0 ? 0.9f : 0.4f));
                for (int i = 0; i < now.points(); ++i) {
                    const float x = graph.toX(static_cast<float>(i) / static_cast<float>(now.points() - 1));
                    const float y = graph.toY((now.phase[c][static_cast<std::size_t>(i)] + 180.0f) / 360.0f);
                    canvas.circle(x - dot, y - dot, 2.0f * dot);
                }
            }
        }
        if (!now.drawable[0] || !now.drawable[1])
            caps(canvas, ctx, "FREQSHIFT MOVES EVERY FREQUENCY: IT HAS NO CURVE", graph.plotX(),
                 graph.plotY() + graph.plotH() - graph.px(18.0f), graph.px(10.0f), 0.5f, 8.5f, visage::Font::kCenter,
                 graph.plotW());
    };
    g.describe = [pictured, view](visage::Point unit) {
        const Pictures& now = pictured->now();
        const auto i = now.nearest(unit.x);
        std::string out = hzText(now.hz(i));
        char buf[48];
        if (now.parts) {
            for (int c = 0; c < 2; ++c) {
                const auto cu = static_cast<std::size_t>(c);
                if (!now.drawable[cu])
                    continue;
                if (*view == 0)
                    std::snprintf(buf, sizeof buf, "  %s %+.1f dB", channelName(now.routing, c),
                                  static_cast<double>(now.total[cu][i]));
                else
                    std::snprintf(buf, sizeof buf, "  %s %+.0f\xc2\xb0", channelName(now.routing, c),
                                  static_cast<double>(now.phase[cu][i]));
                out += buf;
            }
        } else if (now.drawable[0]) {
            if (*view == 0)
                std::snprintf(buf, sizeof buf, "  %+.1f dB", static_cast<double>(now.total[0][i]));
            else
                std::snprintf(buf, sizeof buf, "  %+.0f\xc2\xb0", static_cast<double>(now.phase[0][i]));
            out += buf;
        }
        return out;
    };
    p.valueAt(ParamId::balance, "BALANCE", 0, 0);
    p.valueAt(ParamId::mix, "MIX", 1, 0);
    p.group("Filters");
    p.valueAt(ParamId::f1Cutoff, "CUTOFF 1", 0, 1);
    p.valueAt(ParamId::f2Cutoff, "CUTOFF 2", 1, 1);
    p.valueAt(ParamId::f1Res, "RESONANCE 1", 0, 2);
    p.valueAt(ParamId::f2Res, "RESONANCE 2", 1, 2);
    p.group("Circuit");
    p.valueAt(ParamId::motion, "MOTION", 0, 3);
    return page;
}

std::unique_ptr<Page> followPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FOLLOWER", [&ctx] { return choiceText(ctx, ParamId::envSource); });
    Page& p = *page;
    p.setRole("How loud what comes in is (or the sidechain), as the Env source: route it to anything that moves.");
    p.group("Follow");
    p.tokens(ParamId::envSource, "LISTENS TO", 11.5f, 12.0f);

    // The follower's last second and a half, and its rise and fall drawn at the times set (each 90% of the way).
    auto& g = p.display();
    g.setName("Follower envelope");
    g.setInsets(30.0f, 24.0f, 10.0f, 20.0f);
    const Axis time{0.0f, 2.0f, false, true}, level{0.0f, 1.05f};
    Graph::Handle attack = hba::kit::handleX(ctx.model, "Attack", ParamId::envAttack);
    throughRoutesX(
        ctx, attack, ParamId::envAttack, [time](float ms) { return time.unit(ms * 0.001f) * 0.5f; },
        [time](float u) { return std::clamp(time.value(u * 2.0f) * 1000.0f, 1.0f, 250.0f); }, 0.9f / 1.05f);
    g.addHandle(std::move(attack));
    Graph::Handle release = hba::kit::handleX(ctx.model, "Release", ParamId::envRelease);
    throughRoutesX(
        ctx, release, ParamId::envRelease, [time](float ms) { return 0.5f + time.unit(ms * 0.001f) * 0.5f; },
        [time](float u) { return std::clamp(time.value(std::max(0.0f, u - 0.5f) * 2.0f) * 1000.0f, 10.0f, 2000.0f); },
        0.1f / 1.05f);
    g.addHandle(std::move(release));
    const auto trace = std::make_shared<Trace>();
    g.watch = [&ctx] { return ctx.model.wiredKey(); };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    g.onPaint = [&ctx, trace, time, level](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        hba::kit::drawCaption(canvas, graph, "RISE  \xc2\xb7  FALL  \xc2\xb7  90% OF THE WAY");
        const float line = std::max(1.0f, graph.px(0.8f));
        vline(canvas, graph.toX(0.5f), graph.plotY(), graph.plotH(), line, t.inkA(0.10f));
        const double a = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::envAttack))) * 0.001;
        const double r = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::envRelease))) * 0.001;
        std::array<float, 160> curve{};
        for (std::size_t i = 0; i < curve.size(); ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(curve.size() - 1);
            if (u < 0.5f) {
                const double s = static_cast<double>(time.value(u * 2.0f));
                curve[i] = static_cast<float>(1.0 - std::exp(-s * kFollowerTimeConstants / std::max(a, 1e-4)));
            } else {
                const double s = static_cast<double>(time.value((u - 0.5f) * 2.0f));
                curve[i] = static_cast<float>(std::exp(-s * kFollowerTimeConstants / std::max(r, 1e-3)));
            }
        }
        trace->set(curve, level.min, level.max);
        trace->draw(canvas, graph, Look::light, 0.0f);
        // Where the follower is now: the Env source's level.
        if (ctx.model.sounding()) {
            const float lv = std::clamp(ctx.model.visuals().engine.envLevel, 0.0f, 1.0f);
            const float y = graph.toY(level.unit(lv));
            hline(canvas, graph.plotX(), y, graph.plotW(), std::max(1.0f, graph.px(1.0f)), t.accentA(0.35f));
            caps(canvas, ctx, "NOW", graph.plotX() + graph.plotW() - graph.px(30.0f), y - graph.px(14.0f),
                 graph.px(10.0f), 0.6f, 8.0f);
        }
        for (const auto& [u, label] : {std::pair{0.25f, "RISE"}, std::pair{0.75f, "FALL"}})
            caps(canvas, ctx, label, graph.toX(u) - graph.px(30.0f), graph.plotY() + graph.plotH() + graph.px(4.0f),
                 graph.px(10.0f), 0.4f, 8.0f, visage::Font::kCenter, graph.px(60.0f));
    };
    p.valueAt(ParamId::envSens, "SENS", 0, 0);
    p.valueAt(ParamId::envAttack, "ATTACK", 1, 0);
    p.valueAt(ParamId::envRelease, "RELEASE", 0, 1);
    return page;
}

class LevelPicture final : public visage::Frame, public Live {
  public:
    static constexpr float kTall = 256.0f; // as designed
    explicit LevelPicture(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~LevelPicture() override { std::erase(ctx_.live, static_cast<Live*>(this)); }
    void tick() override {
        if (!isDrawing())
            return;
        const auto& v = ctx_.model.visuals();
        Key k;
        k(v.peakDbLeft)(v.peakDbRight)(v.inPeakDbLeft)(v.inPeakDbRight)(v.gainReductionDb)(static_cast<double>(
            v.latencySamples))(ctx_.model.played(static_cast<int>(ParamId::ceiling)))(ctx_.model.get(ParamId::limit));
        if (k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            redraw();
        }
    }
    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const float lo = -60.0f, hi = 6.0f;
        // The scale and its bars share the height the frame has. Shorter than the design (a narrow window), what is
        // said under them goes.
        constexpr float kWordsH = 62.0f, kScaleH = kTall - 42.0f - kWordsH;
        const float tall = height() / ctx_.scale;
        const bool whole = tall > kTall - 0.5f;
        const float share =
            std::abs(tall - kTall) < 0.5f ? 1.0f : std::max(0.0f, tall - 42.0f - (whole ? kWordsH : 0.0f)) / kScaleH;
        const auto down = [&](float y) { return ctx_.px(24.0f + (y - 24.0f) * share); };
        const auto thick = [&](float h) { return ctx_.px(h * share); };
        const auto under = [&](float y) { return down(176.0f) + ctx_.px(y - 176.0f); };
        const float x0 = ctx_.px(40.0f), x1 = width() - ctx_.px(10.0f);
        const auto xAt = [&](float db) { return x0 + (x1 - x0) * (std::clamp(db, lo, hi) - lo) / (hi - lo); };
        caps(canvas, ctx_, "LEVELS  \xc2\xb7  SAMPLE PEAK, DBFS", 0.0f, ctx_.px(4.0f), ctx_.px(12.0f), 0.5f, 8.5f);
        for (float db : {-60.0f, -48.0f, -36.0f, -24.0f, -12.0f, -6.0f, 0.0f}) {
            vline(canvas, xAt(db), ctx_.px(24.0f), thick(150.0f), 1.0f, t.inkA(db == 0.0f ? 0.2f : 0.06f));
            char buf[8];
            std::snprintf(buf, sizeof buf, "%.0f", static_cast<double>(db));
            text(canvas, ctx_, buf, xAt(db) - ctx_.px(16.0f), down(176.0f), ctx_.px(32.0f), ctx_.px(12.0f), 8.5f, 0.4f,
                 Weight::regular, visage::Font::kCenter);
        }
        const bool limiting = ctx_.model.get(ParamId::limit) >= 0.5f;
        const float ceiling = ctx_.model.played(static_cast<int>(ParamId::ceiling));
        if (limiting) {
            vline(canvas, xAt(ceiling), ctx_.px(24.0f), thick(150.0f), std::max(1.0f, ctx_.px(1.2f)), t.accentA(0.6f));
            if (whole)
                caps(canvas, ctx_, "CEILING", xAt(ceiling) - ctx_.px(60.0f), under(194.0f), ctx_.px(10.0f), 0.55f, 8.0f,
                     visage::Font::kRight, ctx_.px(56.0f));
        }
        // A bar over its track, and its label.
        const auto bar = [&](float y, float h, float to, const char* label, unsigned colour) {
            caps(canvas, ctx_, label, 0.0f, down(y) + thick(1.0f), ctx_.px(10.0f), 0.5f, 8.0f);
            canvas.setColor(t.inkA(0.06f));
            canvas.rectangle(x0, down(y), x1 - x0, thick(h));
            canvas.setColor(colour);
            canvas.rectangle(x0, down(y), to - x0, thick(h));
        };
        const auto out = [&](float db) { return db >= 0.0f ? t.alert : t.accentA(0.9f); }; // red only for a real over
        bar(34.0f, 10.0f, xAt(v.inPeakDbLeft), "IN L", t.inkA(0.6f));
        bar(50.0f, 10.0f, xAt(v.inPeakDbRight), "IN R", t.inkA(0.6f));
        bar(84.0f, 10.0f, xAt(v.peakDbLeft), "OUT L", out(v.peakDbLeft));
        bar(100.0f, 10.0f, xAt(v.peakDbRight), "OUT R", out(v.peakDbRight));
        // The limiter's gain reduction, read from the limiter, as its own mark.
        const float gr = std::clamp(v.gainReductionDb, 0.0f, 24.0f);
        bar(130.0f, 6.0f, x0 + (x1 - x0) * gr / 24.0f, "GR", t.inkA(0.75f));
        if (!whole)
            return;
        char buf[96];
        const double rate = ctx_.model.sampleRate();
        std::snprintf(buf, sizeof buf, "GAIN REDUCTION %.1f DB   \xc2\xb7   LATENCY %d SAMPLES (%.2f MS AT %.1f KHZ)",
                      static_cast<double>(gr), v.latencySamples, 1000.0 * v.latencySamples / rate, rate / 1000.0);
        caps(canvas, ctx_, buf, 0.0f, under(212.0f), ctx_.px(12.0f), 0.55f, 8.5f);
        caps(canvas, ctx_,
             limiting ? "LIMITER ON: LOOK-AHEAD, THEN A SOFT CLIP AT THE CEILING"
                      : "LIMITER OFF: A SOFT CLIP FROM +6 DBFS",
             0.0f, under(232.0f), ctx_.px(12.0f), 0.4f, 8.5f);
    }

  private:
    Context& ctx_;
    float drawnKey_ = -1.0f;
};

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT", [] { return std::string("Output"); });
    Page& p = *page;
    p.setRole("What goes in and comes out, the dry and wet mix, the limiter, and the voicing MIDI plays with.");
    p.group("Output");
    hba::kit::voicingColumn(p, voicing());
    p.group("Output");
    p.toggle(ParamId::limit, "Limit");
    auto& levels = p.own<LevelPicture>(ctx);
    p.place(levels, kCentreX, 12.0f, kCentreW, LevelPicture::kTall);
    p.picture(levels, "Levels");
    p.toFoot(levels);
    p.valueAt(ParamId::inputGain, "INPUT", 0, 0);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 0);
    p.valueAt(ParamId::mix, "MIX", 0, 1);
    p.valueAt(ParamId::ceiling, "CEILING", 1, 1);
    p.group(hba::kit::kVoiceGroup);
    p.valueAt(ParamId::glide, "GLIDE", 0, 2);
    return page;
}

// A narrow window's way between the modulators and the matrix: its sources are on a leaf of their own.
void motionTabs(Context& ctx, Page& p) {
    std::vector<std::string> names;
    for (int m = 1; m <= kModCount; ++m)
        names.push_back("MOD " + std::to_string(m));
    names.push_back("MATRIX");
    p.setNarrowTabs(
        std::move(names), [&ctx] { return ctx.motionTab; }, [&ctx](int tab) { ctx.setMotion(tab); }, "Motion");
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
    });
    Page& p = *page;
    motionTabs(ctx, p);
    for (const char* part : {"Time", "Shape", "Mode"})
        p.group(part);
    p.group("Time");
    p.toggle(field(ModField::on), "On");
    p.group("Shape");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.group("Mode");
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");

    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (hba::kit::kLeftW - 16.0f) * 0.5f;
        const float y = p.rowAfter(p.px(22.0f));
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };
    p.narrowRow({&follow, &ratio}, 22.0f);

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
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    motionTabs(ctx, p);
    p.group("Routes");
    p.group("Motion");
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    hba::kit::addMatrix(p, 176.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    Deck(Context& ctx, std::shared_ptr<Pictured> pictured) : DeckPages(ctx) {
        addPage(filterPage(ctx, 0, pictured));
        addPage(filterPage(ctx, 1, pictured));
        addPage(circuitPage(ctx, pictured));
        addPage(followPage(ctx));
        addPage(outputPage(ctx));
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
        if (!context_.narrow)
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

std::unique_ptr<Panel> makeDeck(Context& context, std::shared_ptr<Pictured> pictured) {
    return std::make_unique<Deck>(context, std::move(pictured));
}

} // namespace dp::ui
