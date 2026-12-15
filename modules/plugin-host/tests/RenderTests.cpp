// SPDX-License-Identifier: GPL-3.0-or-later
// Every program played as hosts play it, built by hba_product_tests against each product's plug-in: at 44.1, 96 and
// 192 kHz, in blocks of 0, 1, 7 and 333 samples, through the plug-in and its bypass, with a rolling transport and MIDI
// that holds a note, controllers and a SysEx longer than a plug-in reserves. Built with RealtimeSanitizer
// (hba_realtime_probe, cmake/StudioHelpers.cmake), each block plays from a nonblocking function, so anything under
// processBlock or processBlockBypassed that allocates, locks or calls the system ends the test with its stack.
#include <hba/dsp/nonblocking.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {
constexpr std::array kBlocks{0, 1, 7, 333};
constexpr int kMaxBlock = 512;
// Rounds of kBlocks per program: 2046 samples, the next to last bypassed.
constexpr int kRounds = 6;
constexpr int kBypassedRound = kRounds - 2;
// Louder than this is a fault, not a loud preset: +18 dBFS.
constexpr float kCeiling = 8.0f;
// What a host's MIDI buffer holds: the SysEx and room for what the plug-in sends back.
constexpr int kSysExBytes = 8192;
constexpr int kMidiReserve = 4 * kSysExBytes;

// A host's transport rolling at 124 BPM in 4/4.
class Transport final : public juce::AudioPlayHead {
  public:
    void start(double rate) {
        rate_ = rate;
        sample_ = 0;
    }
    void advance(int samples) { sample_ += samples; }

    juce::Optional<PositionInfo> getPosition() const override {
        const double seconds = static_cast<double>(sample_) / rate_;
        const double ppq = seconds * kBpm / 60.0;
        PositionInfo info;
        info.setIsPlaying(true);
        info.setBpm(kBpm);
        info.setTimeSignature(TimeSignature{4, 4});
        info.setTimeInSamples(sample_);
        info.setTimeInSeconds(seconds);
        info.setPpqPosition(ppq);
        info.setPpqPositionOfLastBarStart(std::floor(ppq / 4.0) * 4.0);
        return info;
    }

  private:
    static constexpr double kBpm = 124.0;
    double rate_ = 48000.0;
    juce::int64 sample_ = 0;
};

#if defined(__clang__)
#pragma clang diagnostic push
// The plug-in's processBlock is not declared nonblocking: it is checked as it runs, under RealtimeSanitizer.
#pragma clang diagnostic ignored "-Wfunction-effects"
#endif
// The block a host's audio thread plays: under RealtimeSanitizer, a real-time context.
void playBlock(juce::AudioProcessor& processor, juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi,
               bool bypassed) HBA_NONBLOCKING {
    if (bypassed)
        processor.processBlockBypassed(audio, midi);
    else
        processor.processBlock(audio, midi);
}
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

// What a host sends in block `block` of round `round`: a note held from the first sample it can be played to the
// fifth round, the wheels and pressure beside it, and a SysEx dump in the round's longest block.
void hostMidi(juce::MidiBuffer& midi, int round, int block, int samples, const juce::MidiMessage& sysEx) {
    midi.clear();
    if (samples <= 0)
        return;
    if (round == 0 && block == 1) {
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<std::uint8_t>(100)), 0);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 64), 0);
        midi.addEvent(juce::MidiMessage::pitchWheel(1, 10240), 0);
        midi.addEvent(juce::MidiMessage::channelPressureChange(1, 80), 0);
    }
    if (block == 3) {
        midi.addEvent(sysEx, samples / 3);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 32 + 16 * round), samples / 2);
    }
    if (round == 4 && block == 3)
        midi.addEvent(juce::MidiMessage::noteOff(1, 60), samples - 1);
}

struct Fault {
    std::string where;
    float value = 0.0f;
};

// Plays every program at `rate`, block by block, and returns the first output that is not a finite sample within
// kCeiling, or nothing.
std::optional<Fault> playEveryProgram(juce::AudioProcessor& processor, Transport& transport, double rate) {
    const int inputs = processor.getTotalNumInputChannels();
    const int outputs = processor.getTotalNumOutputChannels();
    const int channels = std::max(inputs, outputs);
    juce::AudioBuffer<float> scratch(std::max(1, channels), kMaxBlock);
    juce::MidiBuffer midi;
    midi.ensureSize(static_cast<std::size_t>(kMidiReserve));
    std::vector<std::uint8_t> dump(static_cast<std::size_t>(kSysExBytes - 2), 0x11);
    const auto sysEx = juce::MidiMessage::createSysExMessage(dump.data(), static_cast<int>(dump.size()));
    juce::Random noise(4246);

    transport.start(rate);
    processor.setPlayHead(&transport);
    processor.prepareToPlay(rate, kMaxBlock);
    const int programs = std::max(1, processor.getNumPrograms());
    for (int program = 0; program < programs; ++program) {
        processor.setCurrentProgram(program);
        for (int round = 0; round < kRounds; ++round) {
            for (int block = 0; block < static_cast<int>(kBlocks.size()); ++block) {
                const int samples = kBlocks[static_cast<std::size_t>(block)];
                juce::AudioBuffer<float> audio(scratch.getArrayOfWritePointers(), channels, samples);
                audio.clear();
                for (int ch = 0; ch < inputs; ++ch)
                    for (int i = 0; i < samples; ++i)
                        audio.setSample(ch, i, 0.5f * (noise.nextFloat() - 0.5f));
                hostMidi(midi, round, block, samples, sysEx);
                playBlock(processor, audio, midi, round == kBypassedRound);
                transport.advance(samples);
                for (int ch = 0; ch < outputs; ++ch)
                    for (int i = 0; i < samples; ++i)
                        if (const float sample = audio.getSample(ch, i);
                            !std::isfinite(sample) || std::abs(sample) > kCeiling)
                            return Fault{"program " + std::to_string(program) + " (" +
                                             processor.getProgramName(program).toStdString() + "), round " +
                                             std::to_string(round) + (round == kBypassedRound ? " (bypassed)" : "") +
                                             ", a block of " + std::to_string(samples) + ", output " +
                                             std::to_string(ch) + ", sample " + std::to_string(i),
                                         sample};
            }
        }
    }
    processor.releaseResources();
    processor.setPlayHead(nullptr);
    return std::nullopt;
}

void playsEveryProgramAt(double rate) {
    const juce::ScopedJuceInitialiser_GUI gui;
    const std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    Transport transport;
    const auto fault = playEveryProgram(*processor, transport, rate);
    INFO("at " << rate << " Hz, " << (fault ? fault->where : std::string{}) << " is " << (fault ? fault->value : 0.0f)
               << ": a block of any length, none at all included, plays finite and below +18 dBFS");
    CHECK_FALSE(fault.has_value());
}
} // namespace

TEST_CASE("Every program plays at 44.1 kHz in blocks of 0, 1, 7 and 333 samples, and through its bypass", "[render]") {
    playsEveryProgramAt(44100.0);
}

TEST_CASE("Every program plays at 96 kHz in blocks of 0, 1, 7 and 333 samples, and through its bypass", "[render]") {
    playsEveryProgramAt(96000.0);
}

TEST_CASE("Every program plays at 192 kHz in blocks of 0, 1, 7 and 333 samples, and through its bypass", "[render]") {
    playsEveryProgramAt(192000.0);
}

TEST_CASE("An effect plays a mono input onto its stereo output in blocks of every length", "[render]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    auto layout = processor->getBusesLayout();
    if (layout.inputBuses.isEmpty() || layout.getMainInputChannelSet() != juce::AudioChannelSet::stereo())
        SKIP("the plug-in takes no stereo input");
    layout.inputBuses.getReference(0) = juce::AudioChannelSet::mono();
    if (!processor->setBusesLayout(layout))
        SKIP("the plug-in takes no mono input");
    Transport transport;
    const auto fault = playEveryProgram(*processor, transport, 48000.0);
    INFO("from a mono input, " << (fault ? fault->where : std::string{}) << " is " << (fault ? fault->value : 0.0f));
    CHECK_FALSE(fault.has_value());
}
