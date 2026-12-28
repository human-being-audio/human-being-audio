// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"

#include <hba/kit/controls.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/page.h>
#include <hba/ui/touch_router.h>

#include <array>
#include <vector>

namespace tl::ui {
namespace {
using Button = hba::kit::TextButton;
using Page = hba::kit::PageOf<Context>;
using hba::ui::colour::withAlpha;

int editSlot(const Context& ctx) { return hba::kit::choiceOf(ctx, ParamId::slot); }

class ShapeTile final : public hba::kit::Hotspot, public hba::ui::HasNoMenu {
  public:
    ShapeTile(Context& ctx, int column)
        : Hotspot(
              ctx,
              [&ctx, column] {
                  const int index = ctx.shapeBank * kShapesPerBank + column;
                  std::string name(shapeName(ctx.gateLayer, index));
                  if (ctx.paired)
                      name += " and " + std::string(shapeName(true, index));
                  return name + " on slot " + std::to_string(editSlot(ctx) + 1);
              },
              [&ctx, column] {
                  ctx.model.applyShapes(editSlot(ctx), ctx.shapeBank * kShapesPerBank + column, ctx.gateLayer,
                                        ctx.paired, false);
              }),
          ctx_(ctx), column_(column) {
        setIgnoresMouseEvents(false, false);
    }

    void update(const SlotData& slot) {
        const int index = ctx_.shapeBank * kShapesPerBank + column_;
        if (index != index_) {
            index_ = index;
            time_ = bankShape(false, index);
            gate_ = bankShape(true, index);
        }
        selected_ = (ctx_.gateLayer || slot.timeCurve == time_) &&
                    ((!ctx_.gateLayer && !ctx_.paired) || slot.gateCurve == gate_);
        sync();
        redraw();
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hover_ = true;
        setCursorStyle(visage::MouseCursor::Pointing);
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = false;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.isLeftButton() && !e.shouldTriggerPopup() && !ctx_.model.slotEditing()) {
            focusChanged(true, true);
            held_ = target();
            press_.hold(e);
        }
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isCancelled() && e.button_id != visage::kMouseButtonLeft)
            return;
        if (press_.lift(*this, e) && held_ == target())
            activate();
    }
    void focusChanged(bool focused, bool clicked) override {
        Hotspot::focusChanged(focused, clicked);
        if (focused && (clicked || hba::ui::FocusVisibility::pressing))
            ctx_.pointerTile = column_;
        else if (focused && hba::ui::FocusVisibility::tabbing)
            ctx_.pointerTile = -1;
    }
    bool keyPress(const visage::KeyEvent& key) override {
        using K = visage::KeyCode;
        const auto code = key.keyCode();
        if (ctx_.pointerTile == column_ && (code == K::Space || code == K::Return))
            return false;
        if (!key.isMainModifier() && (code == K::Left || code == K::Right || code == K::Up || code == K::Down))
            ctx_.pointerTile = -1;
        return Hotspot::keyPress(key);
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto px = [this](float x) { return ctx_.px(x); };
        const float w = width(), h = height();
        const float pad = std::min(px(13.0f), w * 0.09f);
        const float labelH = std::min(h * 0.38f, px(28.0f));
        const float top = std::min(px(15.0f), h * 0.14f);
        const float traceH = std::max(1.0f, h - top - labelH - px(4.0f));
        const auto col = ctx_.gateLayer ? gateColour() : t.accent;
        canvas.setColor(selected_ ? withAlpha(col, 0.13f) : t.inkA(hover_ ? 0.09f : 0.037f));
        canvas.roundedRectangle(0, 0, w, h, px(5));
        if (selected_ || hover_) {
            canvas.setColor(withAlpha(col, selected_ ? 0.85f : 0.36f));
            canvas.roundedRectangleBorder(0, 0, w, h, px(5), std::max(1.0f, px(1.4f)));
        }
        const float span = w - 2 * pad;
        for (int beat = 1; beat < 4; ++beat)
            vline(canvas, pad + span * 0.25f * static_cast<float>(beat), top, traceH, 1.0f, t.inkA(0.075f));
        const auto trace = [&](const hba::dsp::Curve& curve, bool gate, unsigned ink) {
            visage::Path path;
            constexpr int samples = 128;
            for (int i = 0; i <= samples; ++i) {
                const float u = static_cast<float>(i) / samples;
                const float value = hba::dsp::evaluate(curve, std::min(0.99999f, u));
                const float x = pad + u * span, y = top + (1.0f - value) * 0.5f * traceH;
                if (i == 0)
                    path.moveTo(x, y);
                else
                    path.lineTo(x, y);
            }
            canvas.setColor(withAlpha(ink, selected_ || hover_ ? 1.0f : (ctx_.paired && gate ? 0.7f : 0.83f)));
            canvas.stroke(path, 0, 0, w, h, std::max(1.15f, px(1.6f)), visage::Path::Join::Round,
                          visage::Path::EndCap::Round);
            const float base = gate ? top + traceH : top;
            path.lineTo(w - pad, base);
            path.lineTo(pad, base);
            path.close();
            canvas.setColor(withAlpha(ink, ctx_.paired ? 0.07f : 0.12f));
            canvas.fill(path, 0, 0, w, h);
        };
        if (ctx_.gateLayer || ctx_.paired)
            trace(gate_, true, gateColour());
        if (!ctx_.gateLayer)
            trace(time_, false, t.accent);
        const auto name = shapeName(ctx_.gateLayer, index_);
        text(canvas, ctx_, hba::kit::fitText(ctx_, name, w - 6.0f, 11.5f, Weight::medium), 3.0f, h - labelH, w - 6.0f,
             labelH, 11.5f, selected_ || hover_ ? 1.0f : 0.80f, Weight::medium, visage::Font::kCenter);
        Hotspot::draw(canvas);
    }

  private:
    struct Target {
        int slot, bank;
        bool gate, paired;
        std::uint64_t revision;
        bool operator==(const Target&) const = default;
    };
    Target target() const {
        return {editSlot(ctx_), ctx_.shapeBank, ctx_.gateLayer, ctx_.paired, ctx_.model.slotsRevision()};
    }
    Target held_{};
    Context& ctx_;
    int column_;
    int index_ = -1;
    bool selected_ = false, hover_ = false;
    hba::kit::LiftedPress press_;
    hba::dsp::Curve time_, gate_;
};

struct ShapeControls {
    Button* fill = nullptr;
    std::array<Button*, 3> modes{};
    std::array<Button*, kShapeBanks> banks{};
    std::array<ShapeTile*, kShapesPerBank> tiles{};
    std::vector<hba::kit::Hotspot*> row;
    int mode = -1, bank = -1, slot = -1;
    std::uint64_t revision = 0;

    bool refresh(Context& ctx) {
        const int layer = ctx.paired ? 2 : (ctx.gateLayer ? 1 : 0);
        const auto rev = ctx.model.slotsRevision();
        if (mode == layer && bank == ctx.shapeBank && slot == editSlot(ctx) && revision == rev)
            return false;
        mode = layer;
        bank = ctx.shapeBank;
        slot = editSlot(ctx);
        revision = rev;
        for (std::size_t i = 0; i < modes.size(); ++i) {
            modes[i]->setLook(static_cast<int>(i) == mode ? Button::Look::primary : Button::Look::framed);
            modes[i]->setActive(static_cast<int>(i) == mode);
        }
        for (std::size_t i = 0; i < banks.size(); ++i) {
            banks[i]->setLabel(std::string(bankName(ctx.gateLayer, static_cast<int>(i))));
            banks[i]->setLook(static_cast<int>(i) == bank ? Button::Look::primary : Button::Look::text);
            banks[i]->setActive(static_cast<int>(i) == bank);
        }
        const auto current = ctx.model.slotData(slot);
        for (auto* tile : tiles)
            tile->update(current);
        return true;
    }
};
} // namespace

std::unique_ptr<visage::Frame> makeShapes(Context& ctx) {
    using namespace hba::kit;
    auto page = std::make_unique<Page>(ctx, "SHAPE BANKS",
                                       [&ctx] { return std::string(bankName(ctx.gateLayer, ctx.shapeBank)); });
    auto& p = *page;
    p.setRole("Stamp a shape on the selected pad.");
    const auto controls = std::make_shared<ShapeControls>();
    auto& c = *controls;
    constexpr std::array labels{"Time", "Gate", "Pair"};
    for (std::size_t i = 0; i < c.modes.size(); ++i) {
        c.modes[i] = &p.own<Button>(ctx, labels[i], [&ctx, i] {
            ctx.gateLayer = i == 1;
            ctx.paired = i == 2;
        });
        c.modes[i]->setLook(Button::Look::framed);
    }
    p.narrowRow({c.modes.begin(), c.modes.end()}, 44.0f);
    auto& load = p.own<Button>(ctx, "Fill 12 pads", [&ctx, controls] {
        const bool gate = ctx.gateLayer, paired = ctx.paired;
        const int start = ctx.shapeBank * kShapesPerBank;
        visage::PopupMenu menu;
        const std::string layer = paired ? "Time and Gate" : gate ? "Gate" : "Time";
        menu.addOption(1, "Replace " + layer + " on all 12 pads with " + std::string(bankName(gate, ctx.shapeBank)));
        menu.onSelection() += [&ctx, gate, paired, start, rev = ctx.model.slotsRevision()](int id) {
            if (id == 1 && rev == ctx.model.slotsRevision() && ctx.gateLayer == gate && ctx.paired == paired &&
                start == ctx.shapeBank * kShapesPerBank)
                ctx.model.applyShapes(0, start, gate, paired, true);
        };
        ctx.showMenu(menu, *controls->fill);
    });
    c.fill = &load;
    load.setMenu(true);
    auto& pad = p.own<Chooser>(ctx, ParamId::slot, "PAD");
    p.narrowRow({&pad, &load}, 44.0f);
    auto& timeDepth = p.value(ParamId::timeDepth, "TIME DEPTH", kLeftX, 211.0f, 130.0f);
    auto& gateDepth = p.value(ParamId::gateDepth, "GATE DEPTH", kLeftX + 151.0f, 211.0f, 130.0f);
    p.group("Bank");
    for (std::size_t i = 0; i < c.banks.size(); ++i) {
        c.banks[i] = &p.own<Button>(
            ctx, std::string(bankName(false, static_cast<int>(i))), [&ctx, i] { ctx.shapeBank = static_cast<int>(i); },
            11.0f);
    }
    for (int i = 0; i < kShapeBanks; i += 4)
        p.narrowRow({c.banks.begin() + i, c.banks.begin() + i + 4}, 44.0f);
    p.group("Shapes");
    for (std::size_t i = 0; i < c.tiles.size(); ++i) {
        c.tiles[i] = &p.own<ShapeTile>(ctx, static_cast<int>(i));
        c.tiles[i]->setRow(&c.row);
        c.row.push_back(c.tiles[i]);
    }
    for (int i = 0; i < kShapesPerBank; i += 3)
        p.narrowRow({c.tiles.begin() + i, c.tiles.begin() + i + 3}, 73.0f);
    p.onLayout = [&p, &ctx, controls, &load, &pad, &timeDepth, &gateDepth, layout = std::move(p.onLayout)] {
        layout();
        const auto& buttons = *controls;
        const float row = ctx.touch ? 46.0f : p.px(32.0f);
        const float left = p.px(kLeftX), w = p.px(kLeftW);
        const float top = ctx.touch ? p.rowAfter(row) : p.px(205.0f) - 2 * row;
        for (std::size_t i = 0; i < buttons.modes.size(); ++i)
            buttons.modes[i]->setBounds(left + static_cast<float>(i) * w / 3.0f, top, w / 3.0f - p.px(5.0f), row - 2);
        if (ctx.touch) {
            timeDepth.setBounds(left, top + row * 2 + 4, w * 0.46f, 46);
            gateDepth.setBounds(left + w * 0.53f, top + row * 2 + 4, w * 0.46f, 46);
        }
        pad.setBounds(left, top + row, w * 0.48f, row);
        load.setBounds(left + w * 0.5f, top + row, w * 0.5f, row);
        const float x = p.px(kCentreX), span = p.px(kRightX + kRightW - kCentreX);
        const float bankH = ctx.touch ? 46.0f : p.px(36);
        const float y = p.px(10.0f);
        for (std::size_t i = 0; i < buttons.banks.size(); ++i)
            buttons.banks[i]->setBounds(x + static_cast<float>(i) * span / kShapeBanks, y, span / kShapeBanks, bankH);
        const float gap = p.px(7.0f), cellW = (span + gap) / 6, cellH = (p.height() - y - bankH - p.px(16.0f)) / 2;
        for (std::size_t i = 0; i < buttons.tiles.size(); ++i)
            buttons.tiles[i]->setBounds(x + static_cast<float>(i % 6) * cellW,
                                        y + bankH + gap + static_cast<float>(i / 6) * cellH, cellW - gap, cellH - gap);
    };
    p.onTick = [&ctx, controls] { return controls->refresh(ctx); };
    c.refresh(ctx);
    return page;
}
} // namespace tl::ui
