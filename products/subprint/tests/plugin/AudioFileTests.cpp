// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the player is told when a print does not load from a file.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>
#include <hba/host/desktop_test.h>
#include <hba/host/studio_dialog.h>

#include <hba/core/wav.h>

#include <string>
#include <vector>

TEST_CASE("Subprint says why an audio file did not load", "[plugin]") {
    const hba::host::DesktopTest desktop;
    ln::PluginProcessor proc;
    ln::PluginModel model(proc);
    REQUIRE(proc.printStore.waitForIdle(20000));
    const auto opening = proc.printStore.playing();
    REQUIRE(opening != nullptr);
    juce::TemporaryFile wav(".wav");
    const auto path = wav.getFile().getFullPathName().toStdString();
    std::string why;
    SECTION("damaged") {
        REQUIRE(wav.getFile().replaceWithText("not audio"));
        why = " is not an audio file that can be read.";
    }
    SECTION("too short") {
        REQUIRE(hba::core::writeWavFloat(path, std::vector<float>(2 * 32, 0.3f), 2, 48000));
        why = " is too short to play.";
    }
    SECTION("too high a sample rate") {
        REQUIRE(hba::core::writeWavFloat(path, std::vector<float>(2 * 4096, 0.3f), 2, 705600));
        why = " has a sample rate above 384 kHz; Subprint plays files from 8 kHz to 384 kHz.";
    }
    CHECK_FALSE(model.loadAudioFile(wav.getFile()));
    CHECK(proc.printStore.playing() == opening);
    auto* dialog = dynamic_cast<hba::host::StudioDialog*>(juce::Component::getCurrentlyModalComponent());
    REQUIRE(dialog != nullptr);
    CHECK(dialog->getDescription().toStdString() ==
          "Audio file not loaded. " + wav.getFile().getFileName().toStdString() + why);
}
