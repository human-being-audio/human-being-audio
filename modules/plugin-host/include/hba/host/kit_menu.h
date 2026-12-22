// SPDX-License-Identifier: GPL-3.0-or-later
// A JUCE menu as the kit's (hba/ui/menu.h), which a finger can play: JUCE's opens a submenu only for a finger held on
// its row. Each option keeps its id, its state and its place.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <visage/ui.h>

#include <utility>

namespace hba::host {

inline visage::PopupMenu kitMenu(const juce::PopupMenu& menu, const juce::String& name = {}) {
    visage::PopupMenu kit(name.toStdString());
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
        const auto& item = it.getItem();
        if (item.isSeparator)
            kit.addBreak();
        else if (item.subMenu != nullptr)
            kit.addSubMenu(std::move(kitMenu(*item.subMenu, item.text).select(item.isTicked)));
        else
            kit.addOption(item.itemID, item.text.toStdString()).enable(item.isEnabled).select(item.isTicked);
    }
    return kit;
}

} // namespace hba::host
