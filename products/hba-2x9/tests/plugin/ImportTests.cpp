// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/core/wav.h>
#include <hba/host/desktop_test.h>
#include <hba/host/message_thread.h>
#include <hba/host/studio_dialog.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <utility>
#include <vector>

TEST_CASE("HBA-2X9 says why a dropped file did not load", "[plugin][import]") {
    const hba::host::DesktopTest desktop;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("hba-2x9-refused-" + juce::Uuid().toString());
    REQUIRE(dir.createDirectory());
    const auto wav = [&dir](const juce::String& name, std::size_t frames, int rate) {
        const auto file = dir.getChildFile(name);
        REQUIRE(
            hba::core::writeWavFloat(file.getFullPathName().toStdString(), std::vector<float>(frames, 0.5f), 1, rate));
        return file;
    };
    const auto notAudio = dir.getChildFile("notes.wav");
    REQUIRE(notAudio.replaceWithText("not audio"));

    const std::pair<juce::File, juce::String> refused[] = {
        {notAudio, "notes.wav is not an audio file that can be read."},
        {wav("fast.wav", 4096u, 768000),
         "fast.wav has a sample rate above 384 kHz; HBA-2X9 loads files from 8 kHz to 384 kHz."},
        {wav("brief.wav", 15u, 48000), "brief.wav is too short to load."},
    };
    for (const auto& [file, reason] : refused) {
        INFO(reason);
        CHECK_FALSE(model.importUserWav(file));
        hba::host::StudioDialog* dialog = nullptr;
        REQUIRE(hba::host::runMessageThreadUntil([&] {
            dialog = dynamic_cast<hba::host::StudioDialog*>(juce::Component::getCurrentlyModalComponent());
            return dialog != nullptr;
        }));
        CHECK(dialog->getName() == "Audio file not loaded");
        CHECK(dialog->getDescription().endsWith(reason));
        CHECK(dialog->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        REQUIRE(
            hba::host::runMessageThreadUntil([] { return juce::Component::getCurrentlyModalComponent() == nullptr; }));
    }
    CHECK(model.importUserWav(wav("Pad.wav", 48000u, 48000)));
    CHECK(juce::Component::getCurrentlyModalComponent() == nullptr);
    dir.deleteRecursively();
}
