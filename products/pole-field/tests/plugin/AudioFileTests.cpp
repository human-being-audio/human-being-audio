// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the player is told when a file cannot imprint.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>
#include <hba/host/desktop_test.h>
#include <hba/host/studio_dialog.h>

#include <memory>

TEST_CASE("A file that cannot imprint says why and changes nothing", "[plugin]") {
    const hba::host::DesktopTest desktop;
    const auto proc = std::make_unique<pf::PluginProcessor>();
    pf::PluginModel model(*proc);
    juce::TemporaryFile damaged(".wav");
    REQUIRE(damaged.getFile().replaceWithText("not audio"));
    CHECK_FALSE(model.imprintFileToSlot(damaged.getFile(), 0));
    CHECK_FALSE(model.imprint().slotEnabled(0));
    CHECK_FALSE(model.canUndo());
    auto* dialog = dynamic_cast<hba::host::StudioDialog*>(juce::Component::getCurrentlyModalComponent());
    REQUIRE(dialog != nullptr);
    CHECK(dialog->getDescription() ==
          "Audio file not loaded. " + damaged.getFile().getFileName() + " is not an audio file that can be read.");
}
