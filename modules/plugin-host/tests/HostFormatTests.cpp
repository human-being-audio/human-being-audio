// SPDX-License-Identifier: GPL-3.0-or-later
// What the plug-in formats read from the plug-in, built by hba_product_tests against each product's plug-in.
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <iomanip>
#include <memory>
#include <string>

namespace {
std::unique_ptr<juce::AudioProcessor> plugin() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    processor->prepareToPlay(48000.0, 512);
    return processor;
}

std::string session(const juce::MemoryBlock& state) {
    if (const auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize())))
        return xml->toString().toStdString();
    return state.toBase64Encoding().toStdString();
}
} // namespace

TEST_CASE("The main output is stereo, as the CLAP's features say", "[formats]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    REQUIRE(processor->getBusCount(false) > 0);
    INFO("hba_clap_plugins (cmake/StudioProduct.cmake) gives every CLAP the stereo feature: make the plug-in's main "
         "output stereo, or give that function a way to leave the feature out");
    CHECK(processor->getBus(false, 0)->getDefaultLayout() == juce::AudioChannelSet::stereo());
}

TEST_CASE("Every value a parameter takes converts to 0..1 and back as itself", "[formats]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    constexpr int kSteps = 4096;
    for (auto* parameter : processor->getParameters()) {
        const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
        if (ranged == nullptr)
            continue;
        INFO(ranged->getParameterID() << ": make its range with hba::host::makeParameterLayout, whose "
                                         "withRoundTripSnap snaps each value to one that loads back exactly");
        for (int step = 0; step <= kSteps; ++step) {
            const float value = ranged->convertFrom0to1(static_cast<float>(step) / kSteps);
            const float back = ranged->convertFrom0to1(ranged->convertTo0to1(value));
            if (!juce::exactlyEqual(back, value)) {
                INFO("value " << std::setprecision(9) << value << " comes back as " << back);
                CHECK(juce::exactlyEqual(back, value));
                break;
            }
        }
    }
}

TEST_CASE("A session loads back as itself, so saving it again writes the same bytes", "[formats]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    juce::Random random(1337);
    for (auto* parameter : processor->getParameters())
        parameter->setValueNotifyingHost(random.nextFloat());
    juce::MemoryBlock saved;
    processor->getStateInformation(saved);

    const auto restored = plugin();
    restored->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    juce::MemoryBlock again;
    restored->getStateInformation(again);
    // A host compares the two to see whether the session changed; clap-validator's state-reproducibility-binary does.
    INFO("A parameter's range snaps each value to one that loads back exactly (hba::host::withRoundTripSnap); state "
         "saved beside the parameters must load back as itself too");
    CHECK(session(again) == session(saved));
    const bool sameBytes = again == saved;
    CHECK(sameBytes);
}
