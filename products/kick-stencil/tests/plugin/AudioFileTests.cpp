// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the player is told when a click does not load.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>
#include <hba/host/desktop_test.h>
#include <hba/host/studio_dialog.h>

TEST_CASE("A click that does not load says why and changes nothing", "[plugin]") {
    const hba::host::DesktopTest desktop;
    dt::PluginProcessor processor;
    dt::PluginModel model(processor);
    juce::TemporaryFile damaged(".wav");
    REQUIRE(damaged.getFile().replaceWithText("not audio"));
    CHECK_FALSE(model.loadClickFile(damaged.getFile()));
    CHECK_FALSE(processor.clickStore.hasSample());
    CHECK(model.get(dt::ParamId::clickWavMix) < 0.05f);
    auto* dialog = dynamic_cast<hba::host::StudioDialog*>(juce::Component::getCurrentlyModalComponent());
    REQUIRE(dialog != nullptr);
    CHECK(dialog->getDescription() ==
          "Audio file not loaded. " + damaged.getFile().getFileName() + " is not an audio file that can be read.");
}
