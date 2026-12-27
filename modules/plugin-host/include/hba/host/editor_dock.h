// SPDX-License-Identifier: GPL-3.0-or-later
// What an iOS app puts beside a product's editor: the playing surface its fingers play. StudioPluginEditor asks the
// dock how the two share the part of the screen nothing covers, and shows the design in the editor's part: whole, with
// its deck away (hba/kit/editor.h) where the dock asks for the room, or as the product's narrow layout. The dock plays
// the processor through whatever that product offers (hba/host/played_midi.h).
//
// An app that has one defines HBA_EDITOR_DOCK on its plug-in target and defines makeEditorDock; every other build has
// no dock and no call to one.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>

namespace hba::host {

class EditorDock : public juce::Component {
  public:
    // The editor's area, clear of the camera, the home indicator and the system's bars, and the heights its design
    // takes across that width: whole, and with its deck away (the same where the editor has no deck). An area that
    // shows the product's narrow layout (hba::ui::partShown) says so: that fills whatever part it is given, so whole
    // and withoutDeck do not apply.
    struct Area {
        int width = 0;
        int height = 0;
        int whole = 0;
        int withoutDeck = 0;
        bool narrow = false;
        // Whether the design is big enough here to be used with its deck (hba::ui::kDeckMinScale).
        bool deck = true;
        // Whether the product has a narrow layout at all: a part of a wider area narrow enough for it shows it.
        bool column = false;
        // Where a folding screen is bent, in the area, from one side of it to the other: empty while it is flat.
        juce::Rectangle<int> fold{};
    };
    // How the two share it, both in the area: the dock's part, empty to hide it (an area too small to play in), the
    // editor's, and whether the editor puts its deck away.
    struct Share {
        juce::Rectangle<int> dock{};
        juce::Rectangle<int> editor{};
        bool deckAway = false;
    };
    virtual Share shareOf(const Area& area) const = 0;

    // The player opened a page of the editor while its share puts the deck away: it makes room for the deck, as its
    // own control for that does, with whatever notes it holds sounding on, and says so (onShareChanged). Not called of
    // a dock that never puts the deck away.
    virtual void showDeck() {}

    // The editor's: the dock calls it when its share changes with the area unchanged (its keys folded away).
    std::function<void()> onShareChanged;
};

#if JUCE_IOS && defined(HBA_EDITOR_DOCK)
// The app's own. Null for no dock.
std::unique_ptr<EditorDock> makeEditorDock(juce::AudioProcessor& processor);
#endif

} // namespace hba::host
