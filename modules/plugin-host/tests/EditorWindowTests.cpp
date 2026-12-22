// SPDX-License-Identifier: GPL-3.0-or-later
// An editor on an X11 screen, opened and closed as a host does (hba/host/plugin_editor.h): an X error over a window
// already destroyed ends the test, as it ends a host that has no error handler of its own.
#include <hba/host/desktop_test.h>
#include <hba/host/message_thread.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

TEST_CASE("An editor taken out of its host's window, put back and closed leaves the host running", "[editor-window]") {
    const hba::host::DesktopTest desktop;
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    processor->prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditorAndMakeActive());
    REQUIRE(editor != nullptr);
    juce::Component window; // the wrapper's, which holds the editor
    window.setSize(editor->getWidth(), editor->getHeight());
    window.addToDesktop(0);
    window.setVisible(true);
    window.addAndMakeVisible(*editor);
    hba::host::runMessageThread(0.3);
    window.removeChildComponent(editor.get());
    hba::host::runMessageThread(0.1);
    window.addAndMakeVisible(*editor);
    hba::host::runMessageThread(0.3);
    CHECK(editor->isShowing());
    editor.reset();
    hba::host::runMessageThread(0.1);
}
