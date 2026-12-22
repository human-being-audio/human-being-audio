// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/ui/menu.h"

#include "hba/ui/theme.h"

#include <memory>
#include <string>
#include <utility>

namespace hba::ui {

namespace {

// Visage's own padding between a row's edge and its highlight (its PopupSelectionPadding).
constexpr float kInset = 4.0f;

struct Measures {
    float row, font, padding, minWidth;
};
// Visage's row for a mouse. The padding leaves the mark its column.
constexpr Measures kPointer{22.0f, 13.0f, 20.0f, 175.0f};
constexpr Measures kFinger{Menu::kFingerRow, 17.0f, 28.0f, 220.0f};

constexpr const Measures& measures(bool fingers) { return fingers ? kFinger : kPointer; }

// Visage keeps a menu's colours and measures in its theme, by name.
visage::Palette menuPalette(const Menu::Look& look, const Measures& m) {
    static const auto colours = visage::theme::ColorId::nameIdMap();
    static const auto values = visage::theme::ValueId::nameIdMap();
    visage::Palette palette;
    const std::pair<const char*, unsigned> drawn[] = {
        {"PopupMenuBackground", look.ground},
        {"PopupMenuBorder", colour::withAlpha(look.ink, 0.16f)},
        {"PopupMenuText", colour::withAlpha(look.ink, 0.88f)},
        {"PopupMenuDisabledText", colour::withAlpha(look.ink, 0.42f)},
        {"PopupMenuSelection", look.accent},
        {"PopupMenuSelectionText", look.onAccent},
    };
    for (const auto& [name, argb] : drawn)
        if (const auto id = colours.find(name); id != colours.end())
            palette.setColor(id->second, visage::Color(argb));
    const std::pair<const char*, float> laidOut[] = {{"PopupOptionHeight", m.row},
                                                     {"PopupFontSize", m.font},
                                                     {"PopupTextPadding", m.padding},
                                                     {"PopupMinWidth", m.minWidth},
                                                     {"PopupSelectionPadding", kInset}};
    for (const auto& [name, value] : laidOut)
        if (const auto id = values.find(name); id != values.end())
            palette.setValue(id->second, value);
    return palette;
}

} // namespace

Menu::Menu(const visage::PopupMenu& menu, const Look& look, bool fingers)
    : visage::PopupMenuFrame(menu), look_(look), fingers_(fingers), palette_(menuPalette(look, measures(fingers))) {
    setPalette(&palette_);
    dressLists();
}

void Menu::show(const visage::PopupMenu& menu, visage::Frame& anchor, const Look& look, bool fingers,
                visage::Point at) {
    auto frame = std::make_unique<Menu>(menu, look, fingers);
    Menu* shown = frame.get();
    shown->setFont(fontPx(measures(fingers).font, anchor.dpiScale()));
    shown->visage::PopupMenuFrame::show(std::move(frame), &anchor, at);
}

void Menu::dressLists() {
    for (; dressed_ < children().size(); ++dressed_)
        if (auto* list = dynamic_cast<visage::PopupList*>(children()[dressed_]))
            list->onDraw() += [this, list](visage::Canvas& canvas) { drawMarks(canvas, *list); };
}

void Menu::drawMarks(visage::Canvas& canvas, const visage::PopupList& list) const {
    const Measures& m = measures(fingers_);
    const float textLeft = kInset + m.padding, size = m.font / kPointer.font;
    const float x = kInset + m.padding * 0.5f;
    for (int i = 0; i < list.numOptions(); ++i) {
        const float top = static_cast<float>(list.yForIndex(i)) - list.yPosition();
        if (top + m.row <= 0.0f || top >= list.height())
            continue;
        const auto& option = list.option(i);
        if (option.isBreak()) {
            // Visage draws a break in the colour of the row above it: this covers it.
            canvas.setColor(colour::withAlpha(colour::lerpArgb(look_.ground, look_.ink, 0.14f), opacity()));
            canvas.rectangle(textLeft, top + m.row * 0.5f, list.width() - 2.0f * textLeft, 1.0f);
            continue;
        }
        if (!option.selected())
            continue;
        canvas.setColor(colour::withAlpha(i == list.hoverIndex() ? look_.onAccent : look_.accent, opacity()));
        const float y = top + m.row * 0.5f;
        if (!option.hasOptions()) {
            const float thickness = 1.5f * size;
            canvas.segment(x - 3.6f * size, y + 0.2f * size, x - 1.0f * size, y + 2.8f * size, thickness, true);
            canvas.segment(x - 1.0f * size, y + 2.8f * size, x + 3.6f * size, y - 2.8f * size, thickness, true);
        } else {
            canvas.circle(x - 2.0f * size, y - 2.0f * size, 4.0f * size);
        }
    }
}

Menu* Menu::over(const visage::Frame& root) {
    const auto& children = root.children();
    for (auto it = children.rbegin(); it != children.rend(); ++it)
        if (auto* menu = dynamic_cast<Menu*>(*it); menu != nullptr && menu->isOpen())
            return menu;
    return nullptr;
}

std::vector<visage::PopupList*> Menu::lists() const {
    std::vector<visage::PopupList*> showing;
    for (auto* child : children())
        if (auto* list = dynamic_cast<visage::PopupList*>(child); list != nullptr && list->isVisible())
            showing.push_back(list);
    return showing;
}

visage::PopupList* Menu::listAt(visage::Point at) const {
    const auto showing = lists();
    // The submenu first: where there is no room beside its list it lies over it.
    const auto it = std::find_if(showing.rbegin(), showing.rend(), [&](const visage::PopupList* list) {
        return list->localBounds().contains(at - list->positionInWindow());
    });
    return it == showing.rend() ? nullptr : *it;
}

void Menu::highlight(visage::Point at) {
    const visage::PopupList* under = listAt(at);
    for (auto* list : lists()) {
        if (list == under)
            list->setHoverFromPosition(at - list->positionInWindow() + visage::Point(0.0f, list->yPosition()));
        else if (list->openMenuIndex() < 0)
            list->setNoHover();
        list->redraw();
    }
}

void Menu::highlightNone() {
    for (auto* list : lists()) {
        if (list->openMenuIndex() < 0)
            list->setNoHover();
        list->redraw();
    }
}

void Menu::pick(visage::Point at) {
    auto* list = listAt(at);
    if (list == nullptr)
        return;
    list->redraw();
    list->selectFromPosition(at - list->positionInWindow());
}

void Menu::scroll(visage::PopupList& list, float down) {
    list.setYPosition(std::clamp(list.yPosition() + down, 0.0f, std::max(0.0f, list.renderHeight() - list.height())));
}

void Menu::close() {
    closing_ = true;
    if (!fingers_)
        return;
    // Its timer has yet to remove it from over the whole window, and the next finger is for what is under it.
    setIgnoresMouseEvents(true, false);
    setAcceptsKeystrokes(false);
}

void Menu::dismiss() {
    close();
    PopupMenuFrame::focusChanged(false, false); // Visage's own cancel
    exit();
}

void Menu::optionSelected(const visage::PopupMenu& option, visage::PopupList* list) {
    close();
    PopupMenuFrame::optionSelected(option, list);
}

void Menu::subMenuSelected(const visage::PopupMenu& option, int y, visage::PopupList* list) {
    PopupMenuFrame::subMenuSelected(option, y, list);
    dressLists();
    if (!fingers_)
        return;
    // Visage puts a submenu with no room on the right on its list's left, past the edge of a narrow window. A mouse's
    // stays there: Visage looks for the row under its release in the list below first.
    auto& opened = *lists().back();
    opened.setTopLeft(std::clamp(opened.x(), 0.0f, std::max(0.0f, width() - opened.width())), opened.y());
}

void Menu::focusChanged(bool focused, bool clicked) {
    if (!focused)
        close();
    PopupMenuFrame::focusChanged(focused, clicked);
}

} // namespace hba::ui
