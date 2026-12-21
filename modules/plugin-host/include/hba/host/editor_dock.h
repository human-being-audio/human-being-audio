// SPDX-License-Identifier: GPL-3.0-or-later
// What an iOS app puts under a product's editor: the playing surface its fingers play. StudioPluginEditor gives the
// dock the bottom of its area and shows the design in what is left: whole, or with its deck away (hba/kit/editor.h)
// where the dock asks for the room. The dock plays the processor through whatever that product offers
// (hba/host/played_midi.h).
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
    // An editor's area, and the heights its design takes across that width: whole, and with its deck away (the same
    // where the editor has no deck). An area narrow enough for the product's narrow column (hba::ui::kNarrowBelow)
    // says so: that column fills whatever height the dock leaves and scrolls, so whole and withoutDeck do not apply.
    struct Area {
        int width = 0;
        int height = 0;
        int whole = 0;
        int withoutDeck = 0;
        bool narrow = false;
    };
    // What the dock takes of it: its height at the bottom, 0 to hide it (an area too small to play in), and whether
    // the editor puts its deck away.
    struct Share {
        int height = 0;
        bool deckAway = false;
    };
    virtual Share shareOf(const Area& area) const = 0;

    // The editor's: the dock calls it when its share changes with the area unchanged (its keys folded away).
    std::function<void()> onShareChanged;
};

#if JUCE_IOS && defined(HBA_EDITOR_DOCK)
// The app's own. Null for no dock.
std::unique_ptr<EditorDock> makeEditorDock(juce::AudioProcessor& processor);
#endif

} // namespace hba::host
