// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/ui/menu.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

namespace hba::ui {

namespace {

// Visage keeps a menu's measures in its theme, by name.
visage::Palette* fingerPalette() {
    static visage::Palette palette = [] {
        visage::Palette p;
        const auto ids = visage::theme::ValueId::nameIdMap();
        const std::pair<const char*, float> values[] = {{"PopupOptionHeight", Menu::kFingerRow},
                                                        {"PopupFontSize", 17.0f},
                                                        {"PopupTextPadding", 14.0f},
                                                        {"PopupMinWidth", 220.0f}};
        for (const auto& [name, value] : values)
            if (const auto id = ids.find(name); id != ids.end())
                p.setValue(id->second, value);
        return p;
    }();
    return &palette;
}

} // namespace

void Menu::show(const visage::PopupMenu& menu, visage::Frame& anchor, bool fingers, visage::Point at) {
    auto frame = std::make_unique<Menu>(menu, fingers);
    Menu* shown = frame.get();
    if (fingers)
        shown->setPalette(fingerPalette());
    shown->visage::PopupMenuFrame::show(std::move(frame), &anchor, at);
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
