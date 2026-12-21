// SPDX-License-Identifier: GPL-3.0-or-later
// What an iOS app puts under a product's editor: the playing surface its fingers play. StudioPluginEditor gives the
// dock the bottom of its area and shows the design whole in what is left. The dock plays the processor through
// whatever that product offers (hba/host/played_midi.h).
//
// An app that has one defines HBA_EDITOR_DOCK on its plug-in target and defines makeEditorDock; every other build has
// no dock and no call to one.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

namespace hba::host {

class EditorDock : public juce::Component {
  public:
    // The height the dock takes of an editor this size. 0 hides it: an area too small to play in.
    virtual int heightIn(int editorWidth, int editorHeight) const = 0;
};

#if JUCE_IOS && defined(HBA_EDITOR_DOCK)
// The app's own. Null for no dock.
std::unique_ptr<EditorDock> makeEditorDock(juce::AudioProcessor& processor);
#endif

} // namespace hba::host
