// SPDX-License-Identifier: GPL-3.0-or-later
// Every program played as hosts play it, built by hba_product_tests against each product's plug-in: at 44.1, 96 and
// 192 kHz, in blocks of 0, 1, 7 and 333 samples, through the plug-in and its bypass, with a rolling transport and MIDI
// that holds a note, controllers and a SysEx longer than a plug-in reserves. Built with RealtimeSanitizer
// (hba_realtime_probe, cmake/StudioHelpers.cmake), each block plays from a nonblocking function, so anything under
// processBlock or processBlockBypassed that allocates, locks or calls the system ends the test with its stack.
//
// Then what a player lets go of while the plug-in is bypassed, and what a host's reset or a new prepare leaves: none
// may leave a note sounding, a pedal down or a wheel moved. Last, notes and controllers a host sends in a block of no
// samples, as some do to pass changes on while nothing plays.
#include <hba/dsp/nonblocking.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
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

// A host's transport at 124 BPM in 4/4, rolling unless it is stopped.
class Transport final : public juce::AudioPlayHead {
  public:
    explicit Transport(bool rolling = true) : rolling_(rolling) {}
    void start(double rate) {
        rate_ = rate;
        sample_ = 0;
    }
    void advance(int samples) { sample_ += rolling_ ? samples : 0; }

    juce::Optional<PositionInfo> getPosition() const override {
        const double seconds = static_cast<double>(sample_) / rate_;
        const double ppq = seconds * kBpm / 60.0;
        PositionInfo info;
        info.setIsPlaying(rolling_);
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
    bool rolling_;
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

// Below this nothing is heard: -60 dBFS.
constexpr float kSilence = 1.0e-3f;
constexpr double kHeldSeconds = 0.1;
constexpr double kListenSeconds = 0.25;
constexpr double kLongestTail = 10.0;

// How a host bypasses: its wrappers switch the plug-in's own Bypass parameter, and call processBlockBypassed where it
// has none. A host built on JUCE's graph calls that one whichever the plug-in has.
enum class Bypass { parameter, block };

// How a host starts a plug-in afresh: its reset, or a new prepare, as when its sample rate or its buffer changes.
enum class Afresh { reset, prepare };

// One instance as it opens, its transport stopped and every bus on, a sidechain included. One that opens on a program
// that rings for longer than a test can wait, or for ever, plays its first that does not. An effect may have none: one
// that feeds itself back in every program never has to fall silent.
class Take {
  public:
    explicit Take(Bypass way, bool rolling = false) : way_(way), transport_(rolling), processor_(createPluginFilter()) {
        instrument_ = processor_->getMainBusNumInputChannels() == 0;
        processor_->enableAllBuses();
        for (int program = 0; !fallsSilent() && program < processor_->getNumPrograms(); ++program)
            processor_->setCurrentProgram(program);
        REQUIRE((fallsSilent() || !instrument_));
        transport_.start(kRate);
        processor_->setPlayHead(&transport_);
        startAfresh(Afresh::prepare);
        midi_.ensureSize(static_cast<std::size_t>(kMidiReserve));
        audio_.setSize(std::max(processor_->getTotalNumInputChannels(), processor_->getTotalNumOutputChannels()),
                       kMaxBlock);
    }
    ~Take() { processor_->setPlayHead(nullptr); }

    juce::AudioProcessor& plugin() { return *processor_; }
    bool instrument() const { return instrument_; }
    void startAfresh(Afresh how) {
        if (how == Afresh::reset)
            processor_->reset();
        else
            processor_->prepareToPlay(kRate, kMaxBlock);
    }

    void press() {
        midi_.addEvent(juce::MidiMessage::noteOn(1, kNote, static_cast<std::uint8_t>(100)), 0);
        midi_.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 1);
    }
    void letGo() {
        midi_.addEvent(juce::MidiMessage::noteOff(1, kNote), 0);
        midi_.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 1);
    }
    // A key struck and let go with no word of the pedal, so one still down holds it.
    void strike() {
        midi_.addEvent(juce::MidiMessage::noteOn(1, kNote, static_cast<std::uint8_t>(100)), 0);
        midi_.addEvent(juce::MidiMessage::noteOff(1, kNote), kMaxBlock - 1);
    }
    void moveWheels(bool away) {
        midi_.addEvent(juce::MidiMessage::pitchWheel(1, away ? 16383 : 8192), 0);
        midi_.addEvent(juce::MidiMessage::controllerEvent(1, 1, away ? 127 : 0), 0);
        midi_.addEvent(juce::MidiMessage::controllerEvent(1, 74, away ? 127 : 64), 0);
        midi_.addEvent(juce::MidiMessage::channelPressureChange(1, away ? 127 : 0), 0);
    }
    void resetControllers() { midi_.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0); }
    void bypass(bool on) {
        if (auto* parameter = processor_->getBypassParameter(); parameter != nullptr && way_ == Bypass::parameter)
            parameter->setValueNotifyingHost(on ? 1.0f : 0.0f);
        else
            bypassed_ = on;
    }
    // Plays for `seconds` and returns the loudest sample heard. `fed` puts noise in every input.
    float play(double seconds, bool fed = false) {
        float peak = 0.0f;
        for (int left = blocksOf(seconds); left > 0; --left) {
            playNext(fed);
            for (int ch = 0; ch < processor_->getTotalNumOutputChannels(); ++ch)
                peak = std::max(peak, audio_.getMagnitude(ch, 0, kMaxBlock));
        }
        return peak;
    }
    // The same noise with silence where the bad samples would be, which is what a plug-in hears of them.
    float playAroundBadSamples(double seconds) {
        odd_ = {0.0f, 0.0f};
        return play(seconds, true);
    }
    // A block of no samples, with whatever was sent since the last one.
    void playEmpty() {
        juce::AudioBuffer<float> empty(audio_.getArrayOfWritePointers(), audio_.getNumChannels(), 0);
        playBlock(*processor_, empty, midi_, bypassed_);
        midi_.clear();
    }
    // Plays noise in every input for `seconds`, the first block holding a NaN and an infinity on each side as a plug-in
    // that failed ahead of this one would send. Returns the loudest sample heard, or nothing once one is not finite.
    std::optional<float> playThroughBadSamples(double seconds) {
        float peak = 0.0f;
        odd_ = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()};
        for (int left = blocksOf(seconds); left > 0; --left) {
            playNext(true);
            for (int ch = 0; ch < processor_->getTotalNumOutputChannels(); ++ch)
                for (int i = 0; i < kMaxBlock; ++i) {
                    const float sample = audio_.getSample(ch, i);
                    if (!std::isfinite(sample))
                        return std::nullopt;
                    peak = std::max(peak, std::abs(sample));
                }
        }
        return peak;
    }
    // Plays beside `other` for `seconds` and returns the loudest difference between them.
    float playBeside(Take& other, double seconds) {
        float apart = 0.0f;
        for (int left = blocksOf(seconds); left > 0; --left) {
            playNext(false);
            other.playNext(false);
            for (int ch = 0; ch < processor_->getTotalNumOutputChannels(); ++ch)
                for (int i = 0; i < kMaxBlock; ++i)
                    apart = std::max(apart, std::abs(audio_.getSample(ch, i) - other.audio_.getSample(ch, i)));
        }
        return apart;
    }
    // What is still heard once everything has been let go for as long as the plug-in says it rings.
    float afterTail() {
        if (!fallsSilent())
            return 0.0f;
        play(processor_->getTailLengthSeconds());
        return play(kListenSeconds);
    }

  private:
    static constexpr double kRate = 48000.0;
    static constexpr int kNote = 36; // a kit's first pad, and a key every synth plays

    bool fallsSilent() const { return processor_->getTailLengthSeconds() <= kLongestTail; }
    static int blocksOf(double seconds) { return static_cast<int>(std::ceil(seconds * kRate / kMaxBlock)); }
    void playNext(bool fed) {
        audio_.clear();
        for (int ch = 0; fed && ch < processor_->getTotalNumInputChannels(); ++ch)
            for (int i = 0; i < kMaxBlock; ++i)
                audio_.setSample(ch, i, 0.5f * (noise_.nextFloat() - 0.5f));
        for (int ch = 0; odd_ && ch < processor_->getTotalNumInputChannels(); ++ch) {
            audio_.setSample(ch, kMaxBlock / 4, (*odd_)[0]);
            audio_.setSample(ch, kMaxBlock / 2, (*odd_)[1]);
        }
        odd_.reset();
        playBlock(*processor_, audio_, midi_, bypassed_);
        transport_.advance(kMaxBlock);
        midi_.clear();
    }

    Bypass way_;
    bool bypassed_ = false, instrument_ = true;
    std::optional<std::array<float, 2>> odd_; // what the next block's two marked samples hold on each side
    Transport transport_;
    std::unique_ptr<juce::AudioProcessor> processor_;
    juce::AudioBuffer<float> audio_;
    juce::MidiBuffer midi_;
    juce::Random noise_{523};
};

// What is heard that should not be, in the order it is played; empty when nothing is.
std::vector<Fault> whatHangs(Bypass way) {
    std::vector<Fault> faults;
    // What it plays with nothing asked of it: a tape hisses.
    const float alone = Take(way).play(kListenSeconds);
    const auto silent = [&faults, alone](const std::string& when, float peak) {
        if (!(peak < kSilence + alone))
            faults.push_back({when, peak});
    };
    {
        Take take(way);
        take.press();
        const float held = take.play(kHeldSeconds, true);
        INFO("the note plays before anything is asked of it");
        REQUIRE(held > kSilence);
        take.bypass(true);
        const float passed = take.play(kHeldSeconds, true);
        if (take.instrument())
            silent("an instrument while bypassed, a sidechain playing into it", passed);
        else if (!(passed > kSilence))
            faults.push_back({"an effect while bypassed, which passes its input", passed});
        take.letGo();
        take.play(kHeldSeconds);
        take.bypass(false);
        silent("a tail after a bypass in which the key and the pedal were let go", take.afterTail());
        take.strike();
        silent("a tail after a key struck and let go since the bypass", take.afterTail());
    }
    for (const auto how : {Afresh::reset, Afresh::prepare}) {
        const std::string started = how == Afresh::reset ? "a reset" : "a new prepare";
        Take take(way);
        take.press();
        take.play(kHeldSeconds, true);
        take.startAfresh(how);
        silent("after " + started + " with the key and the pedal down", take.play(kListenSeconds));
        take.strike();
        silent("a tail after a key struck and let go since " + started, take.afterTail());
    }
    {
        // Told twice to let go, wheels that heard it the first time change nothing.
        Take once(way), twice(way);
        for (auto* take : {&once, &twice}) {
            take->moveWheels(true);
            take->play(kHeldSeconds);
            take->bypass(true);
            take->moveWheels(false);
            take->play(kHeldSeconds);
            take->bypass(false);
        }
        twice.moveWheels(false);
        once.press();
        twice.press();
        silent("what the wheels, let go in a bypass, change when let go again after it",
               once.playBeside(twice, kListenSeconds));
    }
    for (const auto how : {Afresh::reset, Afresh::prepare}) {
        Take once(way), twice(way);
        for (auto* take : {&once, &twice}) {
            take->moveWheels(true);
            take->play(kHeldSeconds);
            take->startAfresh(how);
        }
        twice.moveWheels(false);
        twice.resetControllers();
        once.press();
        twice.press();
        silent(std::string("what the wheels, moved before ") + (how == Afresh::reset ? "a reset" : "a new prepare") +
                   ", change when let go after it",
               once.playBeside(twice, kListenSeconds));
    }
    return faults;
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

TEST_CASE("Nothing let go in a bypass, or held at a reset or a new prepare, sounds on", "[render][bypass][reset]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const std::unique_ptr<juce::AudioProcessor> plugin(createPluginFilter());
    REQUIRE(plugin != nullptr);
    const auto name = plugin->getName().toStdString();
    if (name == "Kindred")
        SKIP("its pads play the player's own sounds, so it opens silent; its own tests bypass and reset a kit");
    if (name == "Stage")
        SKIP("it plays pictures and makes no sound; its own tests bypass and reset what it sends");
    std::string heard;
    for (const auto way : {Bypass::parameter, Bypass::block}) {
        if (way == Bypass::parameter && plugin->getBypassParameter() == nullptr)
            continue;
        for (const auto& [where, value] : whatHangs(way))
            heard += "\n  " + where + (way == Bypass::parameter ? " (by its Bypass parameter)" : "") + ": " +
                     std::to_string(value);
    }
    INFO(name << " is heard where it should be silent, or silent where it should be heard:" << heard);
    CHECK(heard.empty());
}

// How much louder than silence in its place a sample that is not a number may play: 6 dB.
constexpr float kBadSampleRise = 2.0f;

TEST_CASE("A NaN or an infinity in the input is gone from the output, and every program plays on", "[render][input]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    {
        const std::unique_ptr<juce::AudioProcessor> plugin(createPluginFilter());
        REQUIRE(plugin != nullptr);
        if (plugin->getBusCount(true) == 0)
            SKIP("the plug-in takes no audio in");
    }
    // The second hears silence in their place: a hit may have rung out by the last listen.
    Take take(Bypass::block, true), clean(Bypass::block, true);
    std::string faults;
    for (int program = 0; program < std::max(1, take.plugin().getNumPrograms()); ++program) {
        for (Take* each : {&take, &clean}) {
            each->plugin().setCurrentProgram(program);
            each->press();
            each->play(kHeldSeconds, true);
        }
        const auto through = take.playThroughBadSamples(kListenSeconds);
        const float around = clean.playAroundBadSamples(kListenSeconds);
        const float after = take.play(kListenSeconds, true);
        const float expected = clean.play(kListenSeconds, true);
        take.letGo();
        clean.letGo();
        const bool plays = std::isfinite(after) && !(expected > kSilence && after < 0.05f * expected);
        if (through && plays && *through < kSilence + kBadSampleRise * around)
            continue;
        faults += "\n  program " + std::to_string(program) + " (" +
                  take.plugin().getProgramName(program).toStdString() + "): ";
        if (!through)
            faults += "a sample that is not finite comes out";
        else if (!plays)
            faults += std::to_string(after) + " after them, " + std::to_string(expected) + " without them";
        else
            faults += "a peak of " + std::to_string(*through) + " with them, " + std::to_string(around) +
                      " with silence in their place";
        break;
    }
    INFO("one NaN and one infinity in each input:" << faults);
    CHECK(faults.empty());
}

TEST_CASE("Notes and controllers in a block of no samples play as at the start of the next", "[render][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const std::unique_ptr<juce::AudioProcessor> plugin(createPluginFilter());
    REQUIRE(plugin != nullptr);
    if (const auto name = plugin->getName(); name == "Kindred" || name == "Stage")
        SKIP("it opens silent; its own tests play it");
    Take empty(Bypass::block), next(Bypass::block);
    // What its own random parts set apart between two instances told the same.
    float alike = 0.0f;
    {
        Take one(Bypass::block), other(Bypass::block);
        one.press();
        other.press();
        alike = one.playBeside(other, kListenSeconds);
    }
    empty.press();
    empty.playEmpty();
    next.press();
    CHECK(empty.playBeside(next, kHeldSeconds) <= kSilence + 2.0f * alike);
    empty.moveWheels(true);
    empty.playEmpty();
    next.moveWheels(true);
    CHECK(empty.playBeside(next, kHeldSeconds) <= kSilence + 2.0f * alike);
    empty.moveWheels(false);
    empty.letGo();
    empty.playEmpty();
    if (empty.instrument())
        CHECK(empty.afterTail() < kSilence);
}
