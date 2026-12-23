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
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace st::ui {

namespace {

using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using Page = hba::kit::PageOf<Context>;

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::unique_ptr<Page> knobsPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SCENE", [] { return std::string("Knobs"); });
    Page& p = *page;
    p.setRole("Eight controls the playing scene names for itself. At 50% each is where the scene set it.");
    lanesGraph(ctx, p.display(), Lanes::knobs);
    for (int k = 0; k < kKnobCount; ++k)
        p.valueAt(knobParam(k), ("KNOB " + std::to_string(k + 1)).c_str(), k % 2, k / 2);
    return page;
}

std::unique_ptr<Page> soundPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SOUND", [] { return std::string("Sound"); });
    Page& p = *page;
    p.setRole("What Stage hears in the track. Carry any of these onto a knob to let the sound move it.");
    lanesGraph(ctx, p.display(), Lanes::heard);
    p.valueAt(ParamId::sens, "SENS", 0, 0);
    p.valueAt(ParamId::threshold, "THRESHOLD", 1, 0);
    p.valueAt(ParamId::lowSplit, "LOW SPLIT", 0, 1);
    p.valueAt(ParamId::highSplit, "HIGH SPLIT", 1, 1);
    p.valueAt(ParamId::rise, "RISE", 0, 2);
    p.valueAt(ParamId::fall, "FALL", 1, 2);
    p.valueAt(ParamId::onsetFall, "ONSET FALL", 0, 3);
    return page;
}

// Whether the Screen hears this track, and what to do when it does not.
class LinkPicture final : public visage::Frame, public Live {
  public:
    explicit LinkPicture(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~LinkPicture() override { std::erase(ctx_.live, static_cast<Live*>(this)); }
    void tick() override {
        const int key = ctx_.model.trackRole() * 2 + (ctx_.model.visuals().connected ? 1 : 0);
        if (isDrawing() && key != drawnKey_) {
            drawnKey_ = key;
            redraw();
        }
    }
    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const bool on = ctx_.model.visuals().connected;
        const int role = std::clamp(ctx_.model.trackRole(), 0, 4);
        const float x = ctx_.px(28.0f), w = width() - x;
        canvas.setColor(on ? t.accent : t.inkA(0.35f));
        canvas.circle(0.0f, ctx_.px(17.0f), ctx_.px(12.0f));
        text(canvas, ctx_, on ? "On screen" : "The Stage Screen is closed", x, ctx_.px(8.0f), w, ctx_.px(30.0f), 21.0f,
             0.96f, Weight::semibold, visage::Font::kLeft);
        const auto line = [&](float y, const char* words) {
            text(canvas, ctx_, words, x, ctx_.px(y), w, ctx_.px(20.0f), 13.0f, 0.72f, Weight::regular,
                 visage::Font::kLeft);
        };
        line(48.0f, on ? "This track's notes, sound and knobs reach the picture."
                       : "Open it and this track connects by itself, within a second.");
        line(74.0f, role == 0 ? "Kick, snare and hat notes become hits every scene can follow."
                              : "Each note plays the scene on its pad. Overlap two to cut between them.");
        line(100.0f, "Put Stage Sound last on the main track and scenes hear the whole song.");
    }

  private:
    Context& ctx_;
    int drawnKey_ = -1;
};

std::unique_ptr<Page> trackPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "TRACK", [&ctx] {
        return std::string(kRoles[static_cast<std::size_t>(std::clamp(ctx.model.trackRole(), 0, 4))]);
    });
    Page& p = *page;
    p.setRole("What this track plays on the Stage Screen. The project keeps it; presets leave it alone.");
    p.choices([] { return std::vector<std::string>(kRoles.begin(), kRoles.end()); },
              [&ctx] { return ctx.model.trackRole(); }, [&ctx](int role) { ctx.model.setTrackRole(role); }, "PLAYS");
    auto& link = p.own<LinkPicture>(ctx);
    p.place(link, kCentreX, 40.0f, kCentreW, 130.0f);
    auto& open = p.own<hba::kit::TextButton>(ctx, "Open Stage Screen", [&ctx] { ctx.model.openScreen(); }, 13.0f);
    open.setLook(hba::kit::TextButton::Look::framed);
    open.setEnabled(ctx.model.canOpenScreen());
    p.place(open, kCentreX + 28.0f, 184.0f, 168.0f, 34.0f);
    p.valueAt(ParamId::glide, "GLIDE", 0, 0);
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
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");

    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (hba::kit::kLeftW - 16.0f) * 0.5f;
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
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    hba::kit::addMatrix(p, 176.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(knobsPage(ctx));
        addPage(soundPage(ctx));
        addPage(trackPage(ctx));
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

} // namespace st::ui
