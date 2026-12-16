// SPDX-License-Identifier: AGPL-3.0-or-later
#include "SoundMenu.h"
#include <hba/host/external_file_drag.h>

namespace kd::ui {
namespace {
struct MenuStyle final : juce::LookAndFeel_V4 {
    MenuStyle() {
        setColour(juce::PopupMenu::backgroundColourId, well);
        setColour(juce::PopupMenu::textColourId, ink);
        setColour(juce::PopupMenu::headerTextColourId, secondary);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, Colour(0xff222226u));
        setColour(juce::PopupMenu::highlightedTextColourId, ink);
    }
    juce::Font getPopupMenuFont() override { return font(type::body); }
    void drawPopupMenuBackground(Canvas& g, int w, int h) override {
        g.fillAll(well);
        g.setColour(hairlineStrong);
        g.drawRect(0, 0, w, h, 1);
    }
    int getPopupMenuBorderSize() override { return 5; }
};
} // namespace

juce::LookAndFeel& menuStyle() {
    static MenuStyle style;
    return style;
}

Text revealLabel() {
#if JUCE_MAC
    return "Reveal in Finder";
#elif JUCE_WINDOWS
    return "Show in Explorer";
#else
    return "Show in folder";
#endif
}

juce::PopupMenu soundMenu(Browser& browser, Id id) {
    juce::PopupMenu menu;
    menu.setLookAndFeel(&menuStyle());
    const auto* s = browser.sound(id);
    if (!s)
        return menu;
    menu.addSectionHeader(s->caption());
    menu.addItem(pinItem, "Pin", id != browser.selected());
    menu.addItem(starItem, browser.starred(id) ? "Unstar" : "Star");
    menu.addSeparator();
    menu.addItem(revealItem, revealLabel(), s->path.exists());
    menu.addItem(copyItem, "Copy path");
    juce::PopupMenu pads;
    const auto& kit = browser.session().kit;
    for (Id pad = 0; pad < kPads; ++pad) {
        const auto* current = browser.padSource(pad);
        const auto name = Text(kRoles[pad].data()) + "  " + Text::charToString(0x2192) + "  " +
                          (current ? current->caption() : Text("empty"));
        const bool open =
            browser.hasKit() && !kit.locked[pad] && (id != browser.selected() || browser.canAssignPin(pad));
        pads.addItem(padItem + static_cast<int>(pad), name, open);
    }
    menu.addSubMenu("Use on pad", pads, browser.hasKit());
    return menu;
}

void chooseFromMenu(Browser& browser, Id id, int item) {
    const auto* s = browser.sound(id);
    if (!s || item == 0)
        return;
    if (item == pinItem)
        browser.pin(id);
    else if (item == starItem)
        browser.star(id, !browser.starred(id));
    else if (item == revealItem)
        s->path.revealToUser();
    else if (item == copyItem)
        juce::SystemClipboard::copyTextToClipboard(s->path.getFullPathName());
    else if (item >= padItem && item < padItem + static_cast<int>(kPads))
        useOnPad(browser, static_cast<Id>(item - padItem), id);
}

void showSoundMenu(Browser& browser, Id id, juce::Component& target, Rect area, juce::Component* parent) {
    if (!browser.sound(id))
        return;
    auto menu = soundMenu(browser, id);
    juce::Component::SafePointer<juce::Component> safe(&target);
    menu.showMenuAsync(juce::PopupMenu::Options()
                           .withTargetComponent(&target)
                           .withTargetScreenArea(target.localAreaToGlobal(area.getSmallestIntegerContainer()))
                           .withParentComponent(parent)
                           .withStandardItemHeight(26),
                       [&browser, id, safe](int item) {
                           if (safe)
                               chooseFromMenu(browser, id, item);
                       });
}

// Kept to one call so the kit's own assignment can replace it: Browser::assign(pad, sound).
void useOnPad(Browser& browser, Id pad, Id sound) {
    if (sound != browser.selected())
        browser.pin(sound, false);
    browser.assignPin(pad);
}

juce::File dragFile(const Browser& browser, Id id) {
    const auto* s = browser.sound(id);
    return s && s->path.existsAsFile() ? s->path : juce::File{};
}

bool dragSound(const Browser& browser, Id id, juce::Component& source) {
    const auto file = dragFile(browser, id);
    return file != juce::File{} && hba::host::dragExternalFile(file, &source);
}
} // namespace kd::ui
