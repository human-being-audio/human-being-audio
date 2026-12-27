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

namespace wk::ui {

namespace {

using hba::kit::kLeftX;
using Page = hba::kit::PageOf<Context>;
using P = ParamId;

std::string choiceText(const Context& ctx, P id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::unique_ptr<Page> surfacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "NONLINEAR SURFACE", [&ctx] { return choiceText(ctx, P::surfaceMode); });
    auto& p = *page;
    p.setRole("Shape 2D wave tension, von Kármán plate stiffness, nonlinear crash stiffening, and decay.");
    p.chooser(P::surfaceMode, "SURFACE");
    p.toggle(P::edgeAbsorb, "Absorb edges");
    p.leftValue(P::keyTrack, "KEY TRACK");
    surfacePhysicsGraph(ctx, p.display());
    p.valueAt(P::tension, "TENSION", 0, 0);
    p.valueAt(P::stiffness, "STIFFNESS", 1, 0);
    p.valueAt(P::crash, "CRASH", 0, 1);
    p.valueAt(P::buckle, "BUCKLE", 1, 1);
    p.valueAt(P::decay, "DECAY", 0, 2);
    p.valueAt(P::damping, "DAMPING", 1, 2);
    p.valueAt(P::inputWarp, "INPUT WARP", 0, 3);
    return page;
}

std::unique_ptr<Page> kineticPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "KINETIC & MACH WAKE", [] { return std::string("Kinetic"); });
    auto& p = *page;
    p.setRole("Turn exciter motion and DAW automation speed into Stribeck bowing and supersonic shockwaves.");
    p.toggle(P::stereoInject, "Mirror stereo inject");
    p.toggle(P::freeze, "Freeze surface");
    auto& strike = p.own<hba::kit::TextButton>(ctx, "STRIKE", [&ctx] { ctx.model.strike(1.65f); }, 9.6f);
    strike.setLook(hba::kit::TextButton::Look::framed);
    auto& damp = p.own<hba::kit::TextButton>(ctx, "DAMP", [&ctx] { ctx.model.damp(); }, 9.6f);
    damp.setLook(hba::kit::TextButton::Look::framed);
    p.narrowRow({&strike, &damp}, 28.0f);
    p.onLayout = [&p, &strike, &damp] {
        const float h = p.px(28.0f);
        const float y = p.rowAfter(h);
        strike.setBounds(p.px(kLeftX), y, p.px(92.0f), h);
        damp.setBounds(p.px(kLeftX + 100.0f), y, p.px(92.0f), h);
    };
    kineticMachGraph(ctx, p.display());
    p.valueAt(P::excX, "EXCITER X", 0, 0);
    p.valueAt(P::excY, "EXCITER Y", 1, 0);
    p.valueAt(P::bow, "BOW", 0, 1);
    p.valueAt(P::machWake, "MACH WAKE", 1, 1);
    p.valueAt(P::grain, "GRAIN", 0, 2);
    p.valueAt(P::excWidth, "FOOTPRINT", 1, 2);
    p.valueAt(P::strikeGain, "MIDI STRIKE", 0, 3);
    return page;
}

std::unique_ptr<Page> clampPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "CLAMP & FLOQUET VORTEX", [&ctx] { return choiceText(ctx, P::clampShape); });
    auto& p = *page;
    p.setRole("Squeeze the continuum with moving clamps, spin chiral wave-speed vortices, or orbit the exciter.");
    p.chooser(P::clampShape, "CLAMP");
    p.chooser(P::floquetOrder, "VORTEX");
    p.chooser(P::orbitMode, "ORBIT");
    clampGeometryGraph(ctx, p.display());
    p.valueAt(P::clampPos, "CLAMP POS", 0, 0);
    p.valueAt(P::clampStiff, "CLAMP STIFF", 1, 0);
    p.valueAt(P::clampDamp, "CLAMP DAMP", 0, 1);
    p.valueAt(P::floquetDepth, "VORTEX DEPTH", 1, 1);
    p.valueAt(P::floquetRate, "VORTEX RATE", 0, 2);
    p.valueAt(P::orbitRate, "ORBIT RATE", 1, 2);
    return page;
}

std::unique_ptr<Page> pickupsPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PICKUPS & TONE", [] { return std::string("Pickups"); });
    auto& p = *page;
    p.setRole("Position stereo bicubic pickups on the plate, lock low end mono below Sub Pivot, and tilt wet tone.");
    p.toggle(P::subMono, "Sub Mono");
    p.leftValue(P::pickupBlend, "VELOCITY MIX");
    pickupsToneGraph(ctx, p.display());
    p.valueAt(P::pickLX, "PICKUP L X", 0, 0);
    p.valueAt(P::pickLY, "PICKUP L Y", 1, 0);
    p.valueAt(P::pickRX, "PICKUP R X", 0, 1);
    p.valueAt(P::pickRY, "PICKUP R Y", 1, 1);
    p.valueAt(P::subPivot, "SUB PIVOT", 0, 2);
    p.valueAt(P::tilt, "TILT", 1, 2);
    p.valueAt(P::mix, "MIX", 0, 3);
    return page;
}

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUTPUT & GPU ENGINE", [] { return std::string("Output"); });
    auto& p = *page;
    p.setRole("Configure GPU grid resolution, compute backend, follower dynamics, and safety ceiling.");
    hba::kit::voicingColumn(p, voicing());
    p.chooser(P::computeMode, "COMPUTE");
    p.toggle(P::limit, "Limit");
    p.tokens(P::envSource, "ENV SRC", 10.5f, 10.0f);
    outputGraph(ctx, p.display());
    p.valueAt(P::inputGain, "INPUT", 0, 0);
    p.valueAt(P::outputGain, "OUTPUT", 1, 0);
    p.valueAt(P::ceiling, "CEILING", 0, 1);
    p.valueAt(P::envSens, "ENV SENS", 1, 1);
    p.valueAt(P::envAttack, "ATTACK", 0, 2);
    p.valueAt(P::envRelease, "RELEASE", 1, 2);
    p.valueAt(P::glide, "KEY GLIDE", 0, 3);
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
        addPage(surfacePage(ctx));
        addPage(kineticPage(ctx));
        addPage(clampPage(ctx));
        addPage(pickupsPage(ctx));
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

} // namespace wk::ui
