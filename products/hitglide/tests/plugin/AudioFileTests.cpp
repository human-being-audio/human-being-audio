// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the player is told when a dropped hit does not load.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/desktop_test.h>
#include <hba/host/studio_dialog.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("A sound file that does not load says why and changes nothing", "[plugin][sample]") {
    const hba::host::DesktopTest desktop;
    rc::PluginProcessor processor;
    rc::PluginModel model(processor);
    juce::TemporaryFile damaged(".wav");
    REQUIRE(damaged.getFile().replaceWithText("not audio"));
    const float source = model.get(rc::ParamId::source);
    CHECK_FALSE(model.loadSampleFile(damaged.getFile()));
    CHECK_FALSE(processor.samples.hasSample());
    CHECK(model.get(rc::ParamId::source) == source);
    auto* dialog = dynamic_cast<hba::host::StudioDialog*>(juce::Component::getCurrentlyModalComponent());
    REQUIRE(dialog != nullptr);
    CHECK(dialog->getDescription() ==
          "Audio file not loaded. " + damaged.getFile().getFileName() + " is not an audio file that can be read.");
}
