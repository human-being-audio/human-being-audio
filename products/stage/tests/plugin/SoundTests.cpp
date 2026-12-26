// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "SoundProcessor.h"
#include "fake_screen.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <memory>
#include <thread>

namespace {
juce::AudioBuffer<float> noiseOf(int channels, int samples) {
    juce::AudioBuffer<float> buffer(channels, samples);
    juce::Random random(7);
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < samples; ++i)
            buffer.setSample(ch, i, random.nextFloat() * 2.0f - 1.0f);
    return buffer;
}
bool same(const juce::AudioBuffer<float>& a, int ca, const juce::AudioBuffer<float>& b, int cb) {
    for (int i = 0; i < a.getNumSamples(); ++i)
        if (a.getSample(ca, i) != b.getSample(cb, i))
            return false;
    return true;
}
} // namespace

TEST_CASE("Stage Sound passes the mix through bit for bit, bypassed or not", "[sound]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    st::SoundProcessor processor(st::test::noScreen());
    processor.setRateAndBufferSizeDetails(48000.0, 512);
    processor.prepareToPlay(48000.0, 512);
    juce::MidiBuffer midi;
    for (const bool bypassed : {false, true}) {
        const auto before = noiseOf(2, 512);
        juce::AudioBuffer<float> played;
        played.makeCopyOf(before);
        if (bypassed)
            processor.processBlockBypassed(played, midi);
        else
            processor.processBlock(played, midi);
        CHECK(same(before, 0, played, 0));
        CHECK(same(before, 1, played, 1));
    }
    CHECK(processor.getLatencySamples() == 0);
    CHECK(processor.getTailLengthSeconds() == 0.0);
    CHECK(processor.getName() == "Stage Sound");
}

TEST_CASE("On a mono track with a stereo output both sides play the input", "[sound]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    st::SoundProcessor processor(st::test::noScreen());
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::mono());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(processor.setBusesLayout(layout));
    processor.prepareToPlay(48000.0, 256);
    const auto before = noiseOf(1, 256);
    juce::AudioBuffer<float> played(2, 256);
    played.clear();
    played.copyFrom(0, 0, before, 0, 0, 256);
    juce::MidiBuffer midi;
    processor.processBlock(played, midi);
    CHECK(same(before, 0, played, 0));
    CHECK(same(before, 0, played, 1));
}

TEST_CASE("Bypassed, the Screen hears nothing of the song, and hears it again after", "[sound][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const st::test::Screen screen;
    screen.announce();
    st::SoundProcessor processor(screen.file.getFile());
    processor.setRateAndBufferSizeDetails(48000.0, 512);
    processor.prepareToPlay(48000.0, 512);
    auto song = noiseOf(2, 512);
    juce::MidiBuffer midi;
    const auto sent = [&] { return screen.lines->lines().size(); };
    processor.processBlock(song, midi);
    REQUIRE(st::test::waitFor([&] { return sent() == 1; }));
    CHECK(processor.screenConnected());
    for (int i = 0; i < 8; ++i)
        processor.processBlockBypassed(song, midi);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK(sent() == 1);
    processor.processBlock(song, midi);
    CHECK(st::test::waitFor([&] { return sent() == 2; }));
}

TEST_CASE("With nothing to set, its session is still never empty", "[sound][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    st::SoundProcessor processor(st::test::noScreen());
    INFO("factory/release/clap-validator.sh leaves param-conversions out for Stage Sound because it has no parameters: "
         "with one, take that exception out");
    CHECK(processor.getParameters().isEmpty());
    juce::MemoryBlock saved, again;
    processor.getStateInformation(saved);
    CHECK(saved.getSize() > 0);
    processor.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    processor.getStateInformation(again);
    CHECK(again == saved);
}

TEST_CASE("Its editor opens, and closes before its processor", "[sound][editor]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    st::SoundProcessor processor(st::test::noScreen());
    const std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    REQUIRE(editor != nullptr);
    CHECK(editor->getWidth() == 420);
    CHECK(editor->getTitle() == "Stage Sound");
}
