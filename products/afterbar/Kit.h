// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Studio.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <atomic>
#include <optional>

namespace afterbar {
inline juce::String kitName(drums::Kit kind) { return juce::String(drums::names.at(static_cast<size_t>(kind)).data()); }

// Every voice menu numbers its items alike: Polyphonic, Mono, then a drum part on each kit of drums::layouts, so drums
// on Live Rack / GM keep item 3.
inline constexpr int firstKitItem = 3;
inline int voiceItem(Voice voice, drums::Kit kit) {
    return voice == Voice::drums ? firstKitItem + int(kit) : 1 + int(voice);
}
inline int voiceItem(const Lane& lane) { return voiceItem(lane.voice, lane.kit.kit); }
inline std::optional<drums::Kit> itemKit(int item) {
    if (item < firstKitItem || item >= firstKitItem + drums::count)
        return std::nullopt;
    return drums::Kit(item - firstKitItem);
}
inline Voice itemVoice(int item) { return itemKit(item) ? Voice::drums : item == 2 ? Voice::mono : Voice::poly; }
// Custom keys stay with the part through a kit change: they name the player's instrument, not the layout.
inline void useVoice(Lane& lane, int item) {
    if (auto kit = itemKit(item))
        lane.kit.kit = *kit;
    lane.setVoice(itemVoice(item));
}
inline void addVoices(juce::ComboBox& box) {
    box.addItem("Polyphonic", 1);
    box.addItem("Mono", 2);
    box.addSeparator();
    box.addSectionHeading("Drums");
    for (int i = 0; i < drums::count; ++i)
        box.addItem(kitName(drums::Kit(i)), firstKitItem + i);
}
inline int customCount(const drums::Map& map) {
    return int(std::count_if(map.custom.begin(), map.custom.end(), [](auto key) { return key >= 0; }));
}
inline juce::String keysName(const Lane& lane) {
    const int custom = customCount(lane.kit);
    return kitName(lane.kit.kit) + " keys" + (custom ? ", " + juce::String(custom) + " custom" : juce::String{});
}

// New drum parts play the kit chosen last. The first screen still sees a new project as untouched.
inline Song withKit(Song song, drums::Kit kit) {
    for (auto& lane : song.lanes)
        if (lane.voice == Voice::drums)
            lane.kit.kit = kit;
    return song;
}
inline Song newSong(drums::Kit kit) { return withKit(Song{}, kit); }
inline bool untouched(Song song) {
    for (auto& lane : song.lanes)
        lane.kit.kit = drums::Kit::liveRack;
    return song == Song{};
}

// The kit chosen last on this computer. Whoever makes it names the file, so only the plug-in reaches the player's
// settings; without a file it lasts as long as this object.
class KitMemory {
    const juce::File file;
    // A host may restore an empty session off the message thread while the player chooses a kit.
    std::atomic<drums::Kit> last{drums::Kit::liveRack};
    std::atomic<bool> written{true};
    static constexpr const char* key = "drumKit";
    static juce::PropertiesFile::Options options() {
        juce::PropertiesFile::Options o;
        o.millisecondsBeforeSaving = -1;
        return o;
    }

  public:
    explicit KitMemory(juce::File settings = {}) : file(std::move(settings)) {}
    // Read each time, so a kit chosen in another instance reaches this one.
    drums::Kit get() const {
        if (written && file.existsAsFile()) {
            juce::PropertiesFile settings(file, options());
            const int stored = settings.getIntValue(key, -1);
            if (stored >= 0 && stored < drums::count)
                return drums::Kit(stored);
        }
        return last;
    }
    // False if the file could not be written: the kit still holds here.
    bool set(drums::Kit kit) {
        last = kit;
        if (file == juce::File{})
            return true;
        juce::PropertiesFile settings(file, options());
        settings.setValue(key, int(kit));
        written = settings.saveIfNeeded();
        return written;
    }
};

// A part's voice menu. On a drum part it ends with Custom keys, and it can open from the kit named above the roll.
class VoiceMenu final : public juce::ComboBox {
    juce::Component* anchor = nullptr;

  public:
    std::function<void()> customKeys;
    void open(juce::Component& target) {
        anchor = &target;
        showPopup();
    }
    void showPopup() override {
        if (!isEnabled())
            return;
        auto menu = *getRootMenu();
        const int selected = getSelectedId();
        for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
            if (auto& item = it.getItem(); item.itemID != 0)
                item.isTicked = item.itemID == selected;
        if (customKeys) {
            menu.addSeparator();
            menu.addItem(juce::String::fromUTF8("Custom keys…"), bool(itemKit(selected)), false,
                         [safe = SafePointer<VoiceMenu>(this)] {
                             if (safe != nullptr && safe->customKeys)
                                 safe->customKeys();
                         });
        }
        auto& target = anchor ? *anchor : static_cast<juce::Component&>(*this);
        anchor = nullptr;
        menu.setLookAndFeel(&getLookAndFeel());
        menu.showMenuAsync(juce::PopupMenu::Options()
                               .withTargetComponent(&target)
                               .withItemThatMustBeVisible(selected)
                               .withInitiallySelectedItem(selected)
                               .withMinimumWidth(std::max(getWidth(), target.getWidth()))
                               .withMaximumNumColumns(1)
                               .withStandardItemHeight(getHeight() - 2),
                           [safe = SafePointer<VoiceMenu>(this)](int result) {
                               if (!safe)
                                   return;
                               safe->hidePopup();
                               if (result > 0)
                                   safe->setSelectedId(result);
                           });
    }
};

// The kit a drum part plays, named in the line above the roll.
class KitLink final : public juce::TextButton {
    static constexpr int pad = 9, mark = 9;
    juce::Font face() { return getLookAndFeel().getTextButtonFont(*this, getHeight()); }

  public:
    int bestWidth() { return juce::GlyphArrangement::getStringWidthInt(face(), getButtonText()) + 3 * pad + mark; }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        const auto colour = findColour(textColourOffId);
        const auto area = getLocalBounds().toFloat();
        g.setColour(colour.withAlpha(down ? .26f : over ? .2f : .13f));
        g.fillRoundedRectangle(area, 4);
        if (hasKeyboardFocus(false)) {
            g.setColour(colour);
            g.drawRoundedRectangle(area.reduced(.5f), 4, 1);
        }
        auto text = getLocalBounds().reduced(pad, 0);
        const auto chevron = text.removeFromRight(mark).toFloat();
        g.setColour(colour);
        g.setFont(face());
        g.drawText(getButtonText(), text.withTrimmedRight(pad), juce::Justification::centredLeft, true);
        juce::Path v;
        const float x = chevron.getCentreX(), y = chevron.getCentreY();
        v.startNewSubPath(x - 4, y - 2);
        v.lineTo(x, y + 2);
        v.lineTo(x + 4, y - 2);
        g.strokePath(v, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
};
} // namespace afterbar
