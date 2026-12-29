// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"
#include "pictures.h"

#include <hba/kit/deck.h>
#include <hba/kit/field.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/voicing.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace tl::ui {

namespace {

using hba::kit::kLeftW;
using hba::kit::kLeftX;
using Page = hba::kit::PageOf<Context>;
using P = ParamId;

std::string choiceText(const Context& ctx, P id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

template <std::size_t N>
auto graphLanes(Context& ctx, Page& p, Graph& graph, int& axis, const std::array<const char*, N>& labels,
                ModSource source = ModSource::off, int lane = 0) {
    using Button = hba::kit::TextButton;
    std::array<Button*, N> lanes{};
    for (std::size_t i = 0; i < lanes.size(); ++i) {
        lanes[i] = &p.own<Button>(ctx, labels[i], [&axis, &graph, i] {
            if (!graph.held()) {
                axis = static_cast<int>(i);
                graph.redraw();
            }
        });
    }
    p.onTick = [&ctx, &axis, &graph, lanes, source, lane, drawn = -1]() mutable {
        if (source != ModSource::off && ctx.requested == source) {
            if (!graph.held())
                axis = lane;
            ctx.requested = ModSource::off;
        }
        if (drawn == axis)
            return false;
        drawn = axis;
        graph.redraw();
        for (std::size_t i = 0; i < lanes.size(); ++i) {
            const bool selected = static_cast<int>(i) == drawn;
            lanes[i]->setLook(selected ? Button::Look::primary : Button::Look::framed);
            lanes[i]->setActive(selected);
        }
        return true;
    };
    p.onTick();
    p.narrowRow({lanes.begin(), lanes.end()}, 44.0f);
    return lanes;
}

std::unique_ptr<Page> timePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "TIME & CLOCK", [&ctx] { return choiceText(ctx, P::readMode); });
    auto& p = *page;
    p.setRole("On Pitch, drag across in semitones and up to raise resonances. Use the values for fine tuning.");
    auto& graph = p.display();
    velocityGraph(ctx, graph);
    auto& mode = p.own<hba::kit::Chooser>(ctx, P::readMode, "MODE");
    auto& slotPick = p.own<hba::kit::Chooser>(ctx, P::slot, "SLOT");
    auto& len = p.own<hba::kit::Chooser>(ctx, P::cycleLen, "LENGTH");
    auto& feel = p.own<hba::kit::Chooser>(ctx, P::cycleFeel, "FEEL");
    auto& launch = p.own<hba::kit::Chooser>(ctx, P::launchQuant, "LAUNCH");
    auto& release = p.own<hba::kit::Chooser>(ctx, P::releaseQuant, "RELEASE");
    p.narrowRow({&mode, &slotPick}, 22.0f);
    p.narrowRow({&len, &feel}, 22.0f);
    p.narrowRow({&launch, &release}, 22.0f);
    const auto lanes = graphLanes(ctx, p, graph, ctx.timeAxis, std::array{"Speed", "Pitch"}, ModSource::platter);
    auto& body = p.value(P::bodyShift, "BODY SHIFT", kLeftX + 146.0f, 219.0f, kLeftW - 146.0f);
    p.onLayout = [layout = std::move(p.onLayout), &ctx, &p, &mode, &slotPick, &len, &feel, &launch, &release, &body,
                  lanes] {
        layout();
        const float half = (kLeftW - 14.0f) * 0.5f;
        const float modeW = (kLeftW - 14.0f) * 0.60f;
        const float slotW = (kLeftW - 14.0f) - modeW;
        const float h = ctx.touch ? 44.0f : p.px(22.0f);
        const float step = ctx.touch ? 46.0f : p.px(30.0f);
        const float y0 = p.rowAfter(h);
        mode.setBounds(p.px(kLeftX), y0, p.px(modeW), h);
        slotPick.setBounds(p.px(kLeftX + modeW + 14.0f), y0, p.px(slotW), h);
        const float y1 = y0 + step;
        len.setBounds(p.px(kLeftX), y1, p.px(half), h);
        feel.setBounds(p.px(kLeftX + half + 14.0f), y1, p.px(half), h);
        const float y2 = y1 + step;
        launch.setBounds(p.px(kLeftX), y2, p.px(half), h);
        release.setBounds(p.px(kLeftX + half + 14.0f), y2, p.px(half), h);
        const float y3 = y2 + step;
        const float buttonH = ctx.touch ? 44.0f : p.px(30.0f);
        for (std::size_t i = 0; i < lanes.size(); ++i) {
            lanes[i]->setBounds(p.px(kLeftX + 68.0f * static_cast<float>(i)), y3, p.px(64.0f), buttonH);
        }
        body.setBounds(p.px(kLeftX + 146.0f), y3 - (ctx.touch ? 0.0f : p.px(6.0f)), p.px(kLeftW - 146.0f),
                       ctx.touch ? 46.0f : p.px(46.0f));
    };
    p.valueAt(P::timeDepth, "TIME DEPTH", 0, 0);
    p.valueAt(P::cycleSpeed, "SPEED", 1, 0);
    p.valueAt(P::cycleSwing, "SWING", 0, 1);
    p.valueAt(P::cyclePhase, "PHASE", 1, 1);
    p.valueAt(P::pitchShift, "PITCH", 0, 2);
    p.valueAt(P::platterInertia, "INERTIA", 1, 2);
    p.valueAt(P::declickMs, "DE-CLICK", 0, 3);
    p.valueAt(P::transientKeep, "TRANSIENT", 1, 3);
    return page;
}

std::unique_ptr<Page> splicePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPLICE", [&ctx] {
        const auto pads = scanPosition(ctx);
        if (blending(pads))
            return "Pads " + scanLabel(pads);
        const auto slot = ctx.model.slotData(pads.mix >= 0.995 ? pads.second : pads.first);
        return hba::kit::fitText(ctx, slot.name.view(), ctx.px(kLeftW), 31.0f, Weight::semibold);
    });
    auto& p = *page;
    auto& graph = p.display();
    spliceGraph(ctx, graph);
    p.setRole("Drag across for position, up for the selected lane.");
    const auto lanes = graphLanes(ctx, p, graph, ctx.spliceAxis, std::array{"Time", "Gate", "Scan"});
    auto& split = p.own<hba::kit::Toggle>(ctx, P::multiband, "Split low, mid and high");
    p.narrowRow({&split}, 44.0f);
    auto& from = p.own<hba::kit::Chooser>(ctx, P::spliceSlot, "FROM");
    auto& play = p.own<hba::kit::Chooser>(ctx, P::slot, "PLAY");
    p.narrowRow({&from, &play}, 44.0f);
    auto& scan = p.value(P::padScan, "PAD SCAN", kLeftX, 212.0f, kLeftW);
    p.onLayout = [layout = std::move(p.onLayout), &ctx, &p, &from, &play, &scan, &split, lanes] {
        layout();
        const float row = ctx.touch ? 46.0f : p.px(32.0f);
        const float y = p.rowAfter(row);
        const float left = p.px(kLeftX);
        const float w = p.px(kLeftW);
        for (std::size_t i = 0; i < lanes.size(); ++i)
            lanes[i]->setBounds(left + static_cast<float>(i) * w / 3, y, w / 3 - p.px(5.0f), row - 2);
        split.setBounds(left, y + row, w, row);
        from.setBounds(left, y + 2 * row, 0.5f * w, row);
        play.setBounds(left + 0.5f * w, y + 2 * row, 0.5f * w, row);
        scan.setBounds(left, y + 3 * row, w, ctx.touch ? 46.0f : p.px(46.0f));
    };
    p.valueAt(P::spliceAmount, "SPLICE TIME", 0, 0);
    p.valueAt(P::spliceGate, "SPLICE GATE", 1, 0);
    p.valueAt(P::spliceCenter, "CENTER", 0, 1);
    p.valueAt(P::spliceWidth, "WIDTH", 1, 1);
    p.valueAt(P::spliceEdge, "EDGE", 0, 2);
    p.valueAt(P::spliceOffset, "OFFSET", 1, 2);
    p.valueAt(P::spliceSpread, "BAND SPREAD", 0, 3).setRelevant([&ctx] { return ctx.model.get(P::multiband) >= 0.5f; });
    p.valueAt(P::gateDepth, "GATE DEPTH", 1, 3);
    return page;
}

std::unique_ptr<Page> bandsPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MULTIBAND & SLIP", [&ctx] {
        return ctx.model.get(P::multiband) >= 0.5f ? std::string("3-Band LR4") : std::string("Full Band");
    });
    auto& p = *page;
    p.setRole("Split audio into three phase-coherent bands with independent scale, stereo slip and grains.");
    p.toggle(P::multiband, "Multiband 3-way split");
    p.toggle(P::subMono, "Sub Mono below Low Split");
    auto& loSc = p.own<hba::kit::Chooser>(ctx, P::lowScale, "LOW SCALE");
    auto& midSc = p.own<hba::kit::Chooser>(ctx, P::midScale, "MID SCALE");
    auto& hiSc = p.own<hba::kit::Chooser>(ctx, P::highScale, "HIGH SCALE");
    loSc.setRelevant([&ctx] { return ctx.model.get(P::multiband) >= 0.5f; });
    midSc.setRelevant([&ctx] { return ctx.model.get(P::multiband) >= 0.5f; });
    hiSc.setRelevant([&ctx] { return ctx.model.get(P::multiband) >= 0.5f; });
    p.narrowRow({&loSc, &midSc}, 22.0f);
    p.narrowRow({&hiSc}, 22.0f);
    p.onLayout = [&ctx, &p, &loSc, &midSc, &hiSc] {
        const float half = (kLeftW - 14.0f) * 0.5f;
        const float h = ctx.touch ? 44.0f : p.px(22.0f);
        const float step = ctx.touch ? 46.0f : p.px(32.0f);
        const float y1 = p.rowAfter(h);
        loSc.setBounds(p.px(kLeftX), y1, p.px(half), h);
        midSc.setBounds(p.px(kLeftX + half + 14.0f), y1, p.px(half), h);
        const float y2 = y1 + step;
        hiSc.setBounds(p.px(kLeftX), y2, p.px(kLeftW), h);
    };
    crossoverGraph(ctx, p.display());
    p.valueAt(P::lowSplit, "LOW SPLIT", 0, 0);
    p.valueAt(P::highSplit, "HIGH SPLIT", 1, 0);
    p.valueAt(P::lowTime, "LOW TIME", 0, 1);
    p.valueAt(P::midTime, "MID TIME", 1, 1);
    p.valueAt(P::highTime, "HIGH TIME", 0, 2);
    p.valueAt(P::stereoSlip, "STEREO SLIP", 1, 2);
    p.valueAt(P::grainSize, "GRAIN SIZE", 0, 3);
    p.valueAt(P::grainDensity, "SHIMMER", 1, 3);
    return page;
}

std::unique_ptr<Page> gatePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "GATE & PLAY", [&ctx] {
        return ctx.gateAxis == 1 ? std::string("Tape Hit") : choiceText(ctx, P::playMode);
    });
    auto& p = *page;
    p.setRole("Drag Hit onto a control to pulse it on each attack.");
    p.tokens(P::playMode, "PLAY MODE", 10.5f, 8.0f);
    p.toggle(P::midiNotes, "MIDI C3-B3 slot triggers");

    const auto stampBtn = [&](const char* label, GateMove move) -> hba::kit::TextButton& {
        auto& btn = p.own<hba::kit::TextButton>(
            ctx, label,
            [&ctx, move] {
                const int idx = std::clamp(static_cast<int>(std::lround(ctx.model.get(P::slot))), 0, kSlotCount - 1);
                ctx.model.stampGateMove(idx, move);
            },
            9.0f);
        btn.setLook(hba::kit::TextButton::Look::framed);
        return btn;
    };
    auto& bPump = stampBtn("PUMP", GateMove::sidechainPump);
    auto& bTrance = stampBtn("TRANCE", GateMove::trance16);
    auto& bChop = stampBtn("CHOP", GateMove::transformCut);
    auto& bOpen = stampBtn("OPEN", GateMove::open);
    p.narrowRow({&bPump, &bTrance, &bChop, &bOpen}, 26.0f);
    auto& graph = p.display();
    gateGraph(ctx, graph);
    const auto lanes = graphLanes(ctx, p, graph, ctx.gateAxis, std::array{"Fader", "Tape Hit"}, ModSource::tapeHit, 1);
    auto& lead = p.value(P::hitLead, "HIT LEAD", kLeftX + 146.0f, 219.0f, kLeftW - 146.0f);
    p.onLayout = [layout = std::move(p.onLayout), &ctx, &p, &bPump, &bTrance, &bChop, &bOpen, &lead, lanes] {
        layout();
        const float h = ctx.touch ? 44.0f : p.px(26.0f);
        const float y = p.rowAfter(h);
        const float gap = 6.0f;
        const float w = (kLeftW - 3.0f * gap) * 0.25f;
        std::array<hba::kit::TextButton*, 4> btns{&bPump, &bTrance, &bChop, &bOpen};
        for (std::size_t i = 0; i < btns.size(); ++i)
            btns[i]->setBounds(p.px(kLeftX + static_cast<float>(i) * (w + gap)), y, p.px(w), h);
        const float row = y + h + (ctx.touch ? 2.0f : p.px(10.0f));
        for (std::size_t i = 0; i < lanes.size(); ++i)
            lanes[i]->setBounds(p.px(kLeftX + 68.0f * static_cast<float>(i)), row, p.px(64.0f),
                                ctx.touch ? 44.0f : p.px(30.0f));
        lead.setBounds(p.px(kLeftX + 146.0f), row - (ctx.touch ? 0.0f : p.px(6.0f)), p.px(kLeftW - 146.0f),
                       ctx.touch ? 46.0f : p.px(46.0f));
    };

    p.valueAt(P::gateDepth, "GATE DEPTH", 0, 0);
    p.valueAt(P::gateSmooth, "SMOOTH", 1, 0);
    p.valueAt(P::lowGate, "LOW GATE", 0, 1);
    p.valueAt(P::midGate, "MID GATE", 1, 1);
    p.valueAt(P::highGate, "HIGH GATE", 0, 2);
    p.valueAt(P::scrubOffset, "SCRUB", 1, 2);
    p.valueAt(P::tapeFlutter, "FLUTTER", 0, 3);
    p.valueAt(P::hitTail, "HIT TAIL", 1, 3);
    return page;
}

std::unique_ptr<Page> tonePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "TONE", [&ctx] {
        return ctx.toneAxis == 1 ? std::string("Air Return") : choiceText(ctx, P::filterModel);
    });
    auto& p = *page;
    p.setRole("Drag to shape the filter or bring back detail as the tape slows.");
    p.toggle(P::filterOn, "Filter active");
    p.chooser(P::filterModel, "MODEL");
    auto& graph = p.display();
    toneGraph(ctx, graph);
    const auto lanes = graphLanes(ctx, p, graph, ctx.toneAxis, std::array{"Filter", "Air Return"}, ModSource::brake, 1);
    p.onLayout = [layout = std::move(p.onLayout), &ctx, &p, lanes] {
        layout();
        const float h = ctx.touch ? 44.0f : p.px(30.0f);
        const float half = p.px(kLeftW) * 0.5f;
        const float y = p.rowAfter(h);
        lanes[0]->setBounds(p.px(kLeftX), y, half - p.px(5.0f), h);
        lanes[1]->setBounds(p.px(kLeftX) + half, y, half, h);
    };
    p.valueAt(P::filterCutoff, "CUTOFF", 0, 0);
    p.valueAt(P::filterRes, "RESONANCE", 1, 0);
    auto& shapeTape = p.valueAt(P::filterShape, "SHAPE", 0, 1);
    shapeTape.setRelevant([&ctx] {
        const auto m = filterModelAt(static_cast<int>(std::lround(ctx.model.get(P::filterModel))));
        return !hba::dsp::filterInfo(m).shape.empty();
    });
    p.valueAt(P::filterVelTrack, "VEL TRACK", 1, 1);
    p.valueAt(P::drive, "DRIVE", 0, 2);
    p.valueAt(P::tilt, "TILT", 1, 2);
    p.valueAt(P::airReturn, "AIR RETURN", 0, 3);
    p.valueAt(P::airEdge, "AIR EDGE", 1, 3);
    return page;
}

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT", [] { return std::string("Output"); });
    auto& p = *page;
    p.setRole("Set mix, oversampling quality, levels, envelope follower dynamics and look-ahead ceiling.");
    hba::kit::voicingColumn(p, voicing());
    p.toggle(P::limit, "Limit");
    p.tokens(P::envSource, "ENV SRC", 11.0f, 10.0f);
    outputGraph(ctx, p.display());
    p.valueAt(P::mix, "MIX", 0, 0);
    p.valueAt(P::ceiling, "CEILING", 1, 0);
    p.valueAt(P::inputGain, "INPUT", 0, 1);
    p.valueAt(P::outputGain, "OUTPUT", 1, 1);
    p.valueAt(P::envSens, "ENV SENS", 0, 2);
    p.valueAt(P::envAttack, "ATTACK", 1, 2);
    p.valueAt(P::envRelease, "RELEASE", 0, 3);
    return page;
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
    });
    Page& p = *page;
    p.toggle(field(ModField::on), "On");
    p.chooser(field(ModField::shape), "SHAPE");
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");
    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.narrowRow({&follow, &ratio}, 22.0f);
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (kLeftW - 16.0f) * 0.5f;
        const float y = p.rowAfter(p.px(22.0f));
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };
    hba::kit::MotionValues values;
    values.length = static_cast<int>(field(ModField::rate));
    values.hz = static_cast<int>(field(ModField::hz));
    auto& feel = p.own<hba::kit::Chooser>(ctx, field(ModField::feel), "FEEL");
    p.place(feel, hba::kit::kRightX, hba::kit::kValueTop + hba::kit::kValuePitch + 12.0f, hba::kit::kValueW, 22.0f);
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
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    hba::kit::addMatrix(p, 176.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(timePage(ctx));
        addPage(bandsPage(ctx));
        addPage(gatePage(ctx));
        addPage(tonePage(ctx));
        addPage(outputPage(ctx));
        addPage(makeShapes(ctx));
        addPage(splicePage(ctx));
        addPage(makeTraces(ctx));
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

} // namespace tl::ui
