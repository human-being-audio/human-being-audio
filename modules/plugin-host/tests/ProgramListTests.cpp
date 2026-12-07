// SPDX-License-Identifier: GPL-3.0-or-later
// The host's program list (hba/host/host_programs.h), built by hba_product_tests against each product's plug-in.
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>
#include <studio/Product.h>

#include <algorithm>
#include <memory>
#include <string>

namespace {
std::unique_ptr<juce::AudioProcessor> plugin() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    processor->prepareToPlay(48000.0, 512);
    return processor;
}
} // namespace

TEST_CASE("The host's programs are the factory presets in programs.txt's order, and every one it picks loads",
          "[programs]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    const auto& programs = hba::product::programs;
    const int count = static_cast<int>(programs.size());
    REQUIRE(processor->getNumPrograms() == std::max(1, count));
    if (count == 0)
        SKIP("the product has no factory presets");
    for (int i = 0; i < count; ++i) {
        const std::string name(programs[static_cast<std::size_t>(i)]);
        INFO("program " << i << ", " << name);
        CHECK(processor->getProgramName(i).toStdString() == name);
        // A pick the product does not load leaves the program where it was (HostPrograms::apply).
        processor->setCurrentProgram(i);
        CHECK(processor->getCurrentProgram() == i);
    }

    // A session saved on a program comes back on it.
    const int last = count - 1;
    REQUIRE(processor->getCurrentProgram() == last);
    juce::MemoryBlock session;
    processor->getStateInformation(session);
    const auto restored = plugin();
    restored->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    CHECK(restored->getCurrentProgram() == last);
}
