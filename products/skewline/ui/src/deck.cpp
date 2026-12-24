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
#include <memory>
#include <string>

namespace sk::ui {

namespace {

using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using Page = hba::kit::PageOf<Context>;
using P = ParamId;

std::string choiceText(const Context& ctx, P id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::unique_ptr<Page> fieldPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "FIELD & REORDER", [&ctx] { return choiceText(ctx, P::reorderMode); });
    auto& p = *page;
    p.setRole("Capture a bar-locked window and cluster spectral peaks by group delay.");
    p.chooser(P::captureLen, "CAPTURE");
    p.chooser(P::reorderMode, "ORDER");
    p.tokens(P::padMode, "PAD", 11.0f, 10.0f);
    p.toggle(P::freeze, "Freeze capture");
    warpFieldGraph(ctx, p.display(), true);
    p.valueAt(P::focus, "FOCUS", 0, 0);
    p.valueAt(P::cohesion, "COHESION", 1, 0);
    p.valueAt(P::reorder, "REORDER", 0, 1);
    p.valueAt(P::seed, "SEED", 1, 1);
    p.valueAt(P::taper, "TAPER", 0, 2);
    return page;
}

std::unique_ptr<Page> phasePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PHASE & BOUNCE", [] { return std::string("Phase"); });
    auto& p = *page;
    p.setRole("Scale phase toward palindrome or reverse, unfold loud peaks, and bounce across log frequency.");
    auto& phase = p.display(kCentreX, kPlotTop, kCentreW * 0.48f, kPlotH);
    phaseScaleGraph(ctx, phase);
    bounceGraph(ctx, p.display(kCentreX + kCentreW * 0.52f, kPlotTop, kCentreW * 0.48f, kPlotH));
    p.group("Phase");
    p.narrowRow({&phase}, 120.f);
    p.tokens(P::snapDiv, "GRID", 11.0f, 10.0f);
    p.leftValue(P::bouncePhase, "B-PHASE");
    p.valueAt(P::phaseScale, "PHASE SCALE", 0, 0);
    p.valueAt(P::phaseMix, "PHASE MIX", 1, 0);
    p.valueAt(P::center, "CENTER", 0, 1);
    p.valueAt(P::shear, "SHEAR", 1, 1);
    p.valueAt(P::unfold, "UNFOLD", 0, 2);
    p.valueAt(P::snap, "SNAP", 1, 2);
    p.group("Bounce");
    p.valueAt(P::bounce, "BOUNCE", 0, 3);
    p.valueAt(P::bounceRate, "RATE", 1, 3);
    return page;
}

std::unique_ptr<Page> warpPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "LOG-FREQ WARP", [] { return std::string("Warp"); });
    auto& p = *page;
    p.setRole("Drag any of the 16 knots to pull specific frequency regions earlier or later in time.");
    auto& flatten = p.own<hba::kit::TextButton>(ctx, "FLATTEN CURVE", [&ctx] { ctx.model.flattenWarp(); }, 9.6f);
    flatten.setLook(hba::kit::TextButton::Look::framed);
    p.leftValue(P::stereoSpread, "SPREAD");
    p.leftValue(P::scrub, "SCRUB");
    p.narrowRow({&flatten}, 28.0f);
    p.onLayout = [&p, &flatten] {
        const float h = p.px(28.0f);
        flatten.setBounds(p.px(kLeftX), p.rowAfter(h), p.px(130.0f), h);
    };
    warpCurveGraph(ctx, p.display(kCentreX, kPlotTop, 306.0f, kPlotH));
    for (std::size_t i = 0; i < kWarps.size(); ++i) {
        const auto label = "K" + std::to_string(i + 1);
        p.value(kWarps[i], label.c_str(), 694.0f + 135.0f * static_cast<float>(i % 4),
                hba::kit::kValueTop + hba::kit::kValuePitch * static_cast<float>(i / 4), 121.0f);
    }
    return page;
}

std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SUB & TONE", [] { return std::string("Space"); });
    auto& p = *page;
    p.setRole("Protect the low end below Sub Pivot, control zero-phase crest spikes, and tilt the wet tone.");
    spaceGraph(ctx, p.display());
    p.toggle(P::subMono, "Sub Mono");
    p.valueAt(P::subPivot, "SUB PIVOT", 0, 0);
    p.valueAt(P::tilt, "TILT", 1, 0);
    p.valueAt(P::crestSafe, "CREST SAFE", 0, 1);
    p.valueAt(P::mix, "MIX", 1, 1);
    return page;
}

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT", [] { return std::string("Output"); });
    auto& p = *page;
    p.setRole("Set levels, FFT capacity, follower dynamics, and look-ahead safety ceiling.");
    hba::kit::voicingColumn(p, voicing());
    p.toggle(P::limit, "Limit");
    p.tokens(P::envSource, "ENV SRC", 11.0f, 10.0f);
    outputGraph(ctx, p.display());
    p.valueAt(P::inputGain, "INPUT", 0, 0);
    p.valueAt(P::outputGain, "OUTPUT", 1, 0);
    p.valueAt(P::ceiling, "CEILING", 0, 1);
    p.valueAt(P::envSens, "ENV SENS", 1, 1);
    p.valueAt(P::envAttack, "ATTACK", 0, 2);
    p.valueAt(P::envRelease, "RELEASE", 1, 2);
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
        const float half = (hba::kit::kLeftW - 16.0f) * 0.5f;
        const float y = p.rowAfter(p.px(22.0f));
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };
    hba::kit::MotionValues values;
    values.length = static_cast<int>(field(ModField::rate));
    values.hz = static_cast<int>(field(ModField::hz));
    auto& feel = p.own<hba::kit::Chooser>(ctx, field(ModField::feel), "FEEL");
    p.place(feel, hba::kit::kRightX, hba::kit::kValueTop + hba::kit::kValuePitch + 12.f, hba::kit::kValueW, 22.f);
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
        addPage(fieldPage(ctx));
        addPage(phasePage(ctx));
        addPage(warpPage(ctx));
        addPage(spacePage(ctx));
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

} // namespace sk::ui
