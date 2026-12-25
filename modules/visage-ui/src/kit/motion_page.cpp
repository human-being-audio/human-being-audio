// SPDX-License-Identifier: GPL-3.0-or-later
// A modulator page's values, laid out the same in every product: the cycle and its speed, its feel and
// phase, its swing (its sustain when it is an envelope) and depth, in the right-hand column's first three
// rows, with the shape strip under them. Which of a pair is showing follows the modulator's mode.
#include <hba/kit/motion.h>
#include <hba/kit/motion_pages.h>
#include <hba/kit/page.h>
#include <hba/ui/touch_router.h>

#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hba::kit {

void addMotionValues(Page& page, int curve, const MotionValues& ids) {
    Context& ctx = page.context();
    const auto timeOf = [&ctx, curve] { return ctx.model.curveTime(curve); };
    const auto tempo = [timeOf] {
        const auto t = timeOf();
        return !t || t->tempo();
    };
    const auto envelope = [timeOf] {
        const auto t = timeOf();
        return t && t->mode == hba::dsp::LaneMode::oneShot;
    };

    page.group("Time");
    Tape* length = ids.length >= 0 ? &page.valueAt(ids.length, "LENGTH", 0, 0) : nullptr;
    Tape* hz = ids.hz >= 0 ? &page.valueAt(ids.hz, "RATE", 0, 0) : nullptr;
    if (ids.speed >= 0) {
        // The speed's scale is its steps: every one a tick it lands on.
        auto& speed = page.valueAt(ids.speed, "SPEED", 1, 0);
        speed.setGrid([] {
            std::vector<Tape::GridTick> ticks;
            for (std::size_t i = 0; i < hba::dsp::kLaneSpeeds.size(); ++i)
                ticks.push_back(
                    {static_cast<float>(hba::dsp::kLaneSpeeds[i]), std::string(hba::dsp::kLaneSpeedLabels[i])});
            return ticks;
        });
    }
    if (ids.feel >= 0) {
        auto& feel = page.own<TokenRow>(ctx, ids.feel, 10.5f, 9.0f, 20.0f);
        page.place(feel, kRightX, kValueTop + kValuePitch + 18.0f, kValueW + 8.0f, 22.0f, 18.0f);
        // Under its label it stands low in its place: a design shown small brings the value below into a finger's
        // reach.
        page.onLayout = [&ctx, &feel, before = std::move(page.onLayout)] {
            if (before)
                before();
            constexpr float kToNextValue = 52.0f;
            if (ctx.touch && !ctx.narrow)
                feel.setTopLeft(feel.x(),
                                feel.y() - ctx.px(std::max(0.0f, (hba::ui::TouchRouter::kTarget + 0.5f) / ctx.scale -
                                                                     kToNextValue)));
        };
        page.onDraw = [&page, &ctx, &feel, before = std::move(page.onDraw), tempo](visage::Canvas& canvas) {
            if (before)
                before(canvas);
            if (ctx.narrow && !feel.isVisible())
                return;
            const float x = ctx.narrow ? feel.x() : page.px(kRightX);
            const float y = ctx.narrow ? feel.y() - page.px(17.0f) : page.px(kValueTop + kValuePitch + 1.0f);
            caps(canvas, ctx, "FEEL", x, y, page.px(12.0f), tempo() ? 0.5f : 0.25f, 8.5f);
        };
    }
    if (ids.phase >= 0)
        page.valueAt(ids.phase, "PHASE", 1, 1);
    Tape* swing = ids.swing >= 0 ? &page.valueAt(ids.swing, "SWING", 0, 2) : nullptr;
    Tape* sustain = ids.sustain >= 0 ? &page.valueAt(ids.sustain, "SUSTAIN", 0, 2) : nullptr;
    if (ids.depth >= 0)
        page.valueAt(ids.depth, "DEPTH", 1, 2);

    // A tempo cycle shows its length, a free one its rate; an envelope its sustain where the swing was.
    const auto show = [&page, length, hz, swing, sustain, tempo, envelope] {
        const bool t = tempo(), env = envelope();
        const auto setShown = [&page](Tape* tape, bool shown) {
            if (tape != nullptr)
                page.setShown(*tape, shown);
        };
        setShown(length, t || !hz);
        setShown(hz, !t || !length);
        setShown(swing, !env || !sustain);
        setShown(sustain, env || !swing);
        return (t ? 1 : 0) + (env ? 2 : 0);
    };
    show();
    if (swing) // swing moves the tempo clocks only: it recedes in Free, Free R and Envelope
        swing->setRelevant([timeOf] {
            const auto t = timeOf();
            return !t || (t->tempo() && t->mode != hba::dsp::LaneMode::oneShot);
        });
    page.onTick = [before = std::move(page.onTick), show, was = -1]() mutable {
        const bool dirty = before ? before() : false;
        const int now = show();
        const bool changed = now != was;
        was = now;
        return dirty || changed;
    };
    page.group("Mode"); // what a product adds beside them
}

MatrixParts addMatrix(Page& page, float responsesY) {
    Context& ctx = page.context();
    page.group("Routes");
    page.group("Motion");
    auto& responses = page.own<TextButton>(ctx, "Responses", [&ctx] {
        if (ctx.openMapping)
            ctx.openMapping(kNoSource, -1);
    });
    responses.setJustification(visage::Font::kLeft); // flush with the left column, not centred in its box
    page.place(responses, kLeftX, responsesY, 120.0f, 28.0f);
    auto* editor = static_cast<Panel*>(page.adopt(makeMatrixEditor(ctx)));
    const int slots = ctx.model.routeSlots();
    constexpr float kCaptionMiddle = 30.0f;
    // The caption sits above the matrix, never on its first row.
    page.group("Routes");
    page.place(*editor, kCentreX, 40.0f, kRightX + kRightW - kCentreX, 232.0f);
    // The deck grown for fingers gives its rows the room: sixteen still show.
    page.onLayout = [&page, &ctx, editor, slots, before = std::move(page.onLayout)] {
        if (before)
            before();
        if (!ctx.touch)
            return;
        // A page switch a finger's square tall shares the caption's line, so the rows give up little or nothing for it.
        const float top = slots > kMatrixPageSlots
                              ? std::max(0.0f, page.px(kCaptionMiddle) - 0.5f * hba::ui::TouchRouter::kSquare)
                              : editor->y();
        editor->setBounds(editor->x(), top, editor->width(),
                          std::max(editor->height(), page.height() - top - page.px(12.0f)));
    };
    const std::string caption = slots == 16   ? std::string("SIXTEEN ROUTES")
                                : slots == 32 ? std::string("THIRTY-TWO ROUTES")
                                              : std::to_string(slots) + " ROUTES";
    page.onDraw = [&page, &ctx, caption, before = std::move(page.onDraw)](visage::Canvas& canvas) {
        if (before)
            before(canvas);
        if (!ctx.narrow) // there the leaf's tab names it, and its own arrows count
            caps(canvas, ctx, caption, page.px(kCentreX), page.px(kCaptionMiddle - 6.0f), page.px(12.0f), 0.5f);
    };
    page.group("Motion"); // what a product adds beside it
    return {editor, &responses};
}

std::unique_ptr<Page> makeMatrixPage(Context& context, int motion, const std::function<void(Page&)>& addTabs) {
    auto page = std::make_unique<Page>(context, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    addTabs(*page);
    page->group("Routes");
    page->group("Motion");
    page->value(motion, "MOTION", kLeftX, 110.0f, 200.0f);
    addMatrix(*page, 176.0f);
    return page;
}

} // namespace hba::kit
