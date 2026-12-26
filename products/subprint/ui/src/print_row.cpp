// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "print_row.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ln::ui {

namespace {
constexpr float kGap = 4.0f, kLiveW = 46.0f, kStepW = 16.0f, kWidest = 84.0f;
constexpr unsigned kStrata = worldColour::strata;

unsigned strataA(float alpha) { return hba::ui::colour::withAlpha(kStrata, alpha); }
} // namespace

PrintRow::PrintRow(Context& context) : Panel(context) {
    setName("Prints");
    for (int place = 0; place < placeCount; ++place) {
        auto& spot =
            add<hba::kit::Hotspot>(context, [this, place] { return nameOf(place); }, [this, place] { press(place); });
        spot.setRow(&row_);
        spots_[static_cast<std::size_t>(place)] = &spot;
    }
}

PrintRow::~PrintRow() { context_.leaveTip(*this); }

const PrintTile* PrintRow::tileAt(int place) const {
    const int at = first_ + place - firstTile;
    const bool isTile = place >= firstTile && place < firstTile + (windowed() ? kWindow : kTiles);
    return isTile && at < count() ? &context_.model.prints()[static_cast<std::size_t>(at)] : nullptr;
}

int PrintRow::placeAt(float x) const {
    for (int place = 0; place < placeCount; ++place)
        if (const auto& span = spans_[static_cast<std::size_t>(place)];
            span.shown() && x >= span.x && x < span.x + span.w)
            return place;
    return -1;
}

std::string PrintRow::nameOf(int place) const {
    if (place == earlier)
        return "Earlier prints";
    if (place == later)
        return "Later prints";
    if (place == live)
        return context_.model.openPrint() == 0 ? "Live sound, shown" : "Live sound";
    const auto* tile = tileAt(place);
    if (tile == nullptr)
        return "No print";
    return tile->label + (!tile->opens                                     ? ", audio only"
                          : tile->generation == context_.model.openPrint() ? ", open"
                                                                           : "");
}

std::string PrintRow::tipOf(int place) const {
    if (place == live)
        return "The sound you play. The controls change it while no print is open.";
    const auto* tile = tileAt(place);
    if (tile == nullptr)
        return {};
    return tile->opens ? tile->label + ". Open it to change the sound it was made from: every print after it is made "
                                       "again, and the live sound stays as it is."
                       : tile->label + ". Audio without the settings that made it, so it does not open. It plays and "
                                       "stacks as any print does.";
}

void PrintRow::press(int place) {
    auto& model = context_.model;
    if (place == earlier || place == later) {
        show(first_ + (place == earlier ? -kWindow : kWindow));
        if (!spans_[static_cast<std::size_t>(place)].shown() &&
            spots_[static_cast<std::size_t>(place)]->hasKeyboardFocus())
            spots_[static_cast<std::size_t>(place == earlier ? firstTile : firstTile + kWindow - 1)]
                ->requestKeyboardFocus();
    } else if (place == live) {
        model.setOpenPrint(0);
    } else if (const auto* tile = tileAt(place); tile != nullptr && tile->opens) {
        model.setOpenPrint(tile->generation == model.openPrint() ? 0 : tile->generation);
    }
}

void PrintRow::show(int first) {
    first_ = windowed() ? std::clamp(first, 0, count() - kWindow) : 0;
    arrange();
    redraw();
}

void PrintRow::arrange() {
    spans_ = {};
    row_.clear();
    const float gap = px(kGap);
    const int tiles = std::min(count(), windowed() ? kWindow : kTiles);
    float x = 0.0f;
    const auto place = [&](int at, float w) {
        spans_[static_cast<std::size_t>(at)] = {x, w};
        x += w + gap;
    };
    if (tiles > 0) {
        const float steps = windowed() ? 2.0f * (px(kStepW) + gap) : 0.0f;
        const float w = (width() - px(kLiveW) - steps) / static_cast<float>(tiles) - gap;
        if (windowed() && first_ > 0)
            place(earlier, px(kStepW));
        else if (windowed())
            x += px(kStepW) + gap;
        for (int k = 0; k < tiles; ++k)
            place(firstTile + k, std::min(w, px(kWidest)));
        if (windowed() && first_ + kWindow < count())
            place(later, px(kStepW));
        else if (windowed())
            x += px(kStepW) + gap;
        place(live, px(kLiveW));
    }
    for (std::size_t at = 0; at < spots_.size(); ++at) {
        auto& spot = *spots_[at];
        spot.setVisible(spans_[at].shown());
        spot.setBounds(spans_[at].x, 0.0f, spans_[at].w, height());
        if (spans_[at].shown())
            row_.push_back(&spot);
    }
}

void PrintRow::tick() {
    const auto& model = context_.model;
    const auto revision = model.printRevision();
    if (revision != revision_) {
        revision_ = revision;
        const int open = model.openPrint();
        if (count() != count_) {
            count_ = count();
            show(count_ - kWindow);
        }
        if (open != open_ && open > 0) {
            const int at = open - model.prints().front().generation;
            show(std::clamp(first_, at - kWindow + 1, at));
        }
        open_ = open;
        for (auto* spot : spots_)
            spot->sync();
        redraw();
    }
    if (isDrawing() && std::ranges::any_of(model.prints(), &PrintTile::rendering))
        redraw();
}

void PrintRow::hover(int place) {
    const auto* tile = tileAt(place);
    const bool presses = place == earlier || place == later || place == live || (tile != nullptr && tile->opens);
    setCursorStyle(presses ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
    if (const auto tip = tipOf(place); !tip.empty())
        context_.hoverTip(*this, -1, tip);
    else
        context_.leaveTip(*this);
    if (place != hovered_) {
        hovered_ = place;
        redraw();
    }
}

void PrintRow::mouseDown(const visage::MouseEvent& e) {
    if (const int place = placeAt(e.position.x); e.isLeftButton() && !e.shouldTriggerPopup() && place >= 0)
        press(place);
}

bool PrintRow::mouseWheel(const visage::MouseEvent& e) {
    if (!windowed() || hba::kit::WheelSteps::notches(e) == 0.0f)
        return false;
    if (const int by = wheelSteps_.step(e); by != 0)
        show(first_ - by);
    return true;
}

void PrintRow::drawTile(visage::Canvas& canvas, const Span& span, const PrintTile& tile, bool open,
                        bool hovered) const {
    const auto& t = context_.theme;
    const float h = height(), labelH = px(13.0f);
    canvas.setColor(open ? strataA(0.24f) : t.inkA(hovered ? 0.09f : 0.04f));
    canvas.roundedRectangle(span.x, 0.0f, span.w, h, px(4.0f));
    canvas.setColor(open ? strataA(0.95f) : t.inkA(hovered ? 0.28f : 0.12f));
    canvas.roundedRectangleBorder(span.x, 0.0f, span.w, h, px(4.0f), open ? px(1.4f) : 1.0f);
    const std::string name = tile.opens ? "GEN " + std::to_string(tile.generation) : "AUDIO";
    text(canvas, context_, name, span.x, px(2.0f), span.w, labelH, 8.6f,
         open      ? 1.0f
         : hovered ? 0.86f
                   : 0.62f,
         open ? Weight::semibold : Weight::medium, visage::Font::kCenter);

    const float left = span.x + px(5.0f), room = span.w - px(10.0f);
    const float mid = (labelH + px(1.0f) + h - px(4.0f)) * 0.5f, reach = (h - px(5.0f) - labelH) * 0.5f;
    // While it is made again its wave is still the last one's, breathing.
    const float breath =
        tile.rendering ? 0.45f + 0.25f * std::sin(static_cast<float>(std::fmod(context_.now, 1.0)) * 6.2831853f) : 1.0f;
    canvas.setColor(strataA((open ? 0.95f : hovered ? 0.78f : 0.52f) * breath));
    const int bars = std::max(4, static_cast<int>(room / px(2.6f)));
    const int points = static_cast<int>(tile.peaks.size());
    for (int bar = 0; bar < bars; ++bar) {
        const auto from = tile.peaks.begin() + bar * points / bars;
        const auto to = tile.peaks.begin() + std::max(bar * points / bars + 1, (bar + 1) * points / bars);
        const float peak = std::max(px(0.7f), *std::max_element(from, to) * reach);
        canvas.rectangle(left + room * static_cast<float>(bar) / static_cast<float>(bars), mid - peak, px(1.5f),
                         2.0f * peak);
    }
}

void PrintRow::draw(visage::Canvas& canvas) {
    const auto& t = context_.theme;
    const int open = context_.model.openPrint();
    for (int place = 0; place < placeCount; ++place) {
        const auto& span = spans_[static_cast<std::size_t>(place)];
        const bool hovered = place == hovered_;
        if (!span.shown())
            continue;
        if (const auto* tile = tileAt(place)) {
            drawTile(canvas, span, *tile, tile->generation == open, hovered);
        } else if (place == live) {
            const bool lit = open == 0;
            canvas.setColor(lit ? t.accentA(0.20f) : t.inkA(hovered ? 0.09f : 0.04f));
            canvas.roundedRectangle(span.x, 0.0f, span.w, height(), px(4.0f));
            canvas.setColor(lit ? t.accentA(0.70f) : t.inkA(hovered ? 0.28f : 0.12f));
            canvas.roundedRectangleBorder(span.x, 0.0f, span.w, height(), px(4.0f), 1.0f);
            text(canvas, context_, "LIVE", span.x, height() * 0.5f - px(7.0f), span.w, px(14.0f), 9.2f,
                 lit       ? 1.0f
                 : hovered ? 0.86f
                           : 0.62f,
                 lit ? Weight::semibold : Weight::medium, visage::Font::kCenter);
        } else {
            text(canvas, context_, place == earlier ? "\xe2\x80\xb9" : "\xe2\x80\xba", span.x,
                 height() * 0.5f - px(11.0f), span.w, px(20.0f), 15.0f, hovered ? 0.95f : 0.55f, Weight::medium,
                 visage::Font::kCenter);
        }
    }
}

} // namespace ln::ui
