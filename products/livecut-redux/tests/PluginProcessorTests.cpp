// SPDX-License-Identifier: GPL-3.0-or-later

#include "Parameters.h"
#include "PluginProcessor.h"
#include "ProcessorTestSupport.h"
#include "engine/AllocationCounter.h"

#include <catch2/catch_test_macros.hpp>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <memory>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <cstring>
#include <numbers>
#include <string_view>

namespace
{
juce::AudioProcessor::BusesLayout makeLayout (const juce::AudioChannelSet& input,
                                              const juce::AudioChannelSet& output)
{
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (input);
    layout.outputBuses.add (output);
    return layout;
}

void fillWithTestSignal (juce::AudioBuffer<float>& buffer)
{
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
            buffer.setSample (channel, sample, std::sin (0.01f * (float) (sample + 100 * channel)));
}

bool sameAudio (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    for (int channel = 0; channel < a.getNumChannels(); ++channel)
        if (std::memcmp (a.getReadPointer (channel), b.getReadPointer (channel), sizeof (float) * (size_t) a.getNumSamples()) != 0)
            return false;

    return true;
}

struct TestPlayHead final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override { return info; }

    PositionInfo info;
};

void playFromBarOne (TestPlayHead& playHead)
{
    playHead.info.setIsPlaying (true);
    playHead.info.setPpqPosition (0.0);
    playHead.info.setPpqPositionOfLastBarStart (0.0);
    playHead.info.setBarCount (0);
    playHead.info.setBpm (120.0);
    playHead.info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
}
} // namespace

TEST_CASE ("Processor reports its identity", "[processor]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;

    CHECK (processor.getName() == "Livecut Redux");
    CHECK(processor.acceptsMidi());
    CHECK_FALSE (processor.producesMidi());
}

// Hosts find saved sessions by the four-character codes, never by the name:
// the VST3 class IDs are made from them (JUCE_VST3_CAN_REPLACE_VST2 would make
// them from the name instead), and so are the AU's subtype and manufacturer.
TEST_CASE ("Plug-in is Livecut Redux by Human Being Audio, with Livecut's codes", "[processor]")
{
    CHECK (juce::String (JucePlugin_Name) == "Livecut Redux");
    CHECK (juce::String (JucePlugin_Manufacturer) == "Human Being Audio");
    CHECK (JucePlugin_ManufacturerCode == juce::ByteOrder::bigEndianInt ("Sdrn"));
    CHECK (JucePlugin_PluginCode == juce::ByteOrder::bigEndianInt ("Lvct"));
    STATIC_CHECK (JUCE_VST3_CAN_REPLACE_VST2 == 0);
}

TEST_CASE("Processor reports a bar and its rings as the tail, and an infinite one while Hold or Freeze holds",
          "[processor][tail]") {
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    processor.prepareToPlay(48000.0, 512);
    const auto set = [&](const char* id, float value) {
        auto* parameter = processor.getParameterState().getParameter(id);
        REQUIRE(parameter != nullptr);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };

    // A 4/4 bar at the 120 BPM a new instance assumes, and no latency in Live mode.
    const double plain = processor.getTailLengthSeconds();
    REQUIRE(std::isfinite(plain));
    CHECK_THAT(plain, Catch::Matchers::WithinAbs(2.0, 1.0e-9));

    set("resonatorOn", 1.0f);
    set("resonatorDecay", 4000.0f);
    INFO("a 4 s resonator reaches -90 dB in 6 s");
    CHECK_THAT(processor.getTailLengthSeconds(), Catch::Matchers::WithinAbs(plain + 6.0, 1.0e-3));

    set("freeze", 1.0f);
    CHECK(std::isfinite(processor.getTailLengthSeconds())); // Freeze holds only the spectral engine
    set("spectral", 1.0f);
    CHECK(std::isinf(processor.getTailLengthSeconds()));
    set("freeze", 0.0f);
    CHECK(std::isfinite(processor.getTailLengthSeconds()));
    set("smear", 2000.0f);
    INFO("Smear is a time constant: the spectrum falls by e every 2 s, so it reaches -90 dB after 20.7 s");
    CHECK_THAT(processor.getTailLengthSeconds(),
               Catch::Matchers::WithinAbs(plain + 4.5 * std::numbers::ln10 * 2.0, 1.0e-3));

    set("hold", 1.0f);
    CHECK(std::isinf(processor.getTailLengthSeconds()));
    set("hold", 0.0f);
    CHECK(std::isfinite(processor.getTailLengthSeconds()));
    processor.releaseResources();
}

// Steinberg's VST3 validator rejects a program list containing an unnamed program.
TEST_CASE("Processor exposes named factory presets", "[processor][programs]") {
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;

    REQUIRE(processor.getNumPrograms() >= 32);
    for (int i = 0; i < processor.getNumPrograms(); ++i)
        CHECK(processor.getProgramName(i).isNotEmpty());
}

TEST_CASE ("Processor defaults to a stereo input and output bus", "[processor][buses]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;

    CHECK (processor.getMainBusNumInputChannels() == 2);
    CHECK (processor.getMainBusNumOutputChannels() == 2);
}

TEST_CASE("Processor accepts stereo-to-stereo, mono-to-mono and mono-to-stereo layouts", "[processor][buses]") {
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    const auto stereo = juce::AudioChannelSet::stereo();
    const auto mono = juce::AudioChannelSet::mono();
    const auto surround = juce::AudioChannelSet::create5point1();

    CHECK (processor.checkBusesLayoutSupported (makeLayout (stereo, stereo)));
    CHECK(processor.checkBusesLayoutSupported(makeLayout(mono, mono)));
    CHECK(processor.checkBusesLayoutSupported(makeLayout(mono, stereo)));
    CHECK_FALSE (processor.checkBusesLayoutSupported (makeLayout (stereo, mono)));
    CHECK_FALSE (processor.checkBusesLayoutSupported (makeLayout (surround, surround)));
}

TEST_CASE ("Processor passes audio through when the host has no transport", "[processor][audio]")
{
    constexpr int blockSize = 512;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    processor.prepareToPlay (48000.0, blockSize);

    juce::AudioBuffer<float> buffer (2, blockSize);
    fillWithTestSignal (buffer);
    const juce::AudioBuffer<float> expected (buffer);
    juce::MidiBuffer midi;

    processor.processBlock (buffer, midi);

    CHECK (sameAudio (buffer, expected));
    processor.releaseResources();
}

TEST_CASE("A mono track plays through to its one output unchanged while nothing cuts", "[processor][buses]") {
    constexpr int blockSize = 512;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    const auto mono = juce::AudioChannelSet::mono();
    REQUIRE(processor.setBusesLayout(makeLayout(mono, mono)));
    processor.prepareToPlay(48000.0, blockSize);

    juce::AudioBuffer<float> buffer(1, blockSize);
    for (int i = 0; i < blockSize; ++i)
        buffer.setSample(0, i, 0.5f * std::sin(0.05f * static_cast<float>(i)));
    const juce::AudioBuffer<float> expected(buffer);
    juce::MidiBuffer midi;
    processor.processBlock(buffer, midi);
    CHECK(sameAudio(buffer, expected));
    processor.releaseResources();
}

TEST_CASE ("Processor passes audio through while the host is stopped", "[processor][audio]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    TestPlayHead playHead;
    playFromBarOne (playHead);
    playHead.info.setIsPlaying (false);
    processor.setPlayHead (&playHead);
    processor.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> buffer (2, 512);
    fillWithTestSignal (buffer);
    const juce::AudioBuffer<float> expected (buffer);
    juce::MidiBuffer midi;

    processor.processBlock (buffer, midi);

    CHECK (sameAudio (buffer, expected));
    CHECK_FALSE (processor.getCutter().isCutting());
}

TEST_CASE ("Processor cuts in time with a playing host", "[processor][audio]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useClassicSurface (processor);
    TestPlayHead playHead;
    playFromBarOne (playHead);
    processor.setPlayHead (&playHead);
    processor.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> buffer (2, 512);
    fillWithTestSignal (buffer);
    juce::MidiBuffer midi;

    processor.processBlock (buffer, midi);

    CHECK (processor.getCutter().isCutting());
    CHECK (processor.getCutter().phraseStartBar() == 0);
}

TEST_CASE ("Processor tells the display the host's tempo and its place in quarter notes", "[processor][display]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useClassicSurface (processor);
    for (const auto* id : {"phraseMin", "phraseMax"}) {
        auto* bars = processor.getParameterState().getParameter (id);
        bars->setValueNotifyingHost (bars->convertTo0to1 (1.0f)); // one bar to the phrase
    }

    // 7/8 at 150 beats a minute, from the start of the fourth bar. A bar is three and a half quarter notes, so
    // the phrase starts again on the host's beat and then half way between two of them, by turns.
    constexpr auto bpm = 150.0, quartersPerBar = 3.5, sampleRate = 48000.0;
    constexpr int blockSize = 512;
    TestPlayHead playHead;
    playHead.info.setIsPlaying (true);
    playHead.info.setBpm (bpm);
    playHead.info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 7, 8 });
    processor.setPlayHead (&playHead);
    processor.prepareToPlay (sampleRate, blockSize);
    const auto& display = processor.getDisplayState();

    juce::AudioBuffer<float> buffer (2, blockSize);
    juce::MidiBuffer midi;
    auto ppq = 3 * quartersPerBar;
    auto lastPosition = 0.0;
    int phrasesStarted = 0;

    // Three bars and a little more.
    for (int block = 0; block < 420; ++block)
    {
        const auto bar = std::floor (ppq / quartersPerBar);
        playHead.info.setPpqPosition (ppq);
        playHead.info.setPpqPositionOfLastBarStart (bar * quartersPerBar);
        playHead.info.setBarCount (static_cast<std::int64_t> (bar));
        buffer.clear();
        processor.processBlock (buffer, midi);
        ppq += blockSize * bpm / 60.0 / sampleRate;

        // Wherever the phrase is, the display has the host's place at the end of the block.
        REQUIRE (std::abs (display.beat.load() - ppq) < 1.0e-6);

        if (display.position.load() < lastPosition)
            ++phrasesStarted;

        lastPosition = display.position.load();
    }

    CHECK (phrasesStarted >= 3);
    CHECK (juce::exactlyEqual (display.bpm.load(), bpm));
}

TEST_CASE ("Processor applies parameter changes to the cutter", "[processor][parameters]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useClassicSurface (processor);
    TestPlayHead playHead;
    playFromBarOne (playHead);
    processor.setPlayHead (&playHead);
    processor.prepareToPlay (48000.0, 512);
    auto* subdivision = processor.getParameterState().getParameter("grid");
    REQUIRE (subdivision != nullptr);
    subdivision->setValueNotifyingHost (subdivision->convertTo0to1 (5.0f)); // "24"

    juce::AudioBuffer<float> buffer (2, 512);
    buffer.clear();
    juce::MidiBuffer midi;
    processor.processBlock (buffer, midi);

    CHECK (processor.getCutter().activeUnitsPerBar() == 24);
}

TEST_CASE ("Processor state restores every parameter", "[processor][state]")
{
    auto originalStorage = std::make_unique<LivecutAudioProcessor>();
    auto& original = *originalStorage;
    REQUIRE (original.getParameters().size() > 0);

    // A legal, non-default value for every parameter, switches included.
    for (auto* parameter : original.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);
        REQUIRE (ranged != nullptr);
        ranged->setValueNotifyingHost (ranged->convertTo0to1 (ranged->convertFrom0to1 (0.63f)));
    }

    juce::MemoryBlock state;
    original.getStateInformation (state);

    auto restoredStorage = std::make_unique<LivecutAudioProcessor>();

    auto& restored = *restoredStorage;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));

    const auto originalParameters = original.getParameters();
    const auto restoredParameters = restored.getParameters();
    REQUIRE (originalParameters.size() == restoredParameters.size());

    for (int i = 0; i < originalParameters.size(); ++i)
    {
        INFO (originalParameters[i]->getName (64));
        CHECK_THAT (restoredParameters[i]->getValue(), Catch::Matchers::WithinAbs (originalParameters[i]->getValue(), 1.0e-6));
    }

}

TEST_CASE ("A set saved by 0.1.0 reloads with its procedure and Bounce's defaults", "[processor][state]")
{
    auto originalStorage = std::make_unique<LivecutAudioProcessor>();
    auto& original = *originalStorage;
    auto* procedure = original.getParameterState().getParameter("procedure");
    REQUIRE (procedure != nullptr);
    const auto sqPusher = static_cast<float> (livecut::engine::Procedure::sqPusher);
    procedure->setValueNotifyingHost (procedure->convertTo0to1 (sqPusher));

    juce::MemoryBlock state;
    original.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);

    // A 0.1.0 set has no Bounce parameters.
    for (const auto* id : {"bounce", "ratchet", "climb", "halftime"}) {
        auto* child = xml->getChildByAttribute ("id", id);
        REQUIRE (child != nullptr);
        REQUIRE (child->hasTagName ("PARAM"));
        xml->removeChildElement (child, true);
    }
    juce::AudioProcessor::copyXmlToBinary (*xml, state);

    auto restoredStorage = std::make_unique<LivecutAudioProcessor>();

    auto& restored = *restoredStorage;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    const auto& restoredState = restored.getParameterState();
    CHECK_THAT(restoredState.getRawParameterValue("procedure")->load(), Catch::Matchers::WithinAbs(sqPusher, 1.0e-6));
    CHECK_THAT(restoredState.getRawParameterValue("bounce")->load(), Catch::Matchers::WithinAbs(0.4, 1.0e-6));
    CHECK_THAT(restoredState.getRawParameterValue("ratchet")->load(), Catch::Matchers::WithinAbs(0.7, 1.0e-6));
    CHECK_THAT(restoredState.getRawParameterValue("climb")->load(), Catch::Matchers::WithinAbs(7.0, 1.0e-6));
    CHECK_THAT(restoredState.getRawParameterValue("halftime")->load(), Catch::Matchers::WithinAbs(0.15, 1.0e-6));
}

TEST_CASE ("The display says the host isn't playing", "[processor][display]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    processor.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    buffer.clear();
    juce::MidiBuffer midi;

    processor.processBlock (buffer, midi);

    CHECK (processor.getDisplayState().status.load() == livecut::DisplayState::Status::waitingForHost);
}

TEST_CASE ("The display follows the phrase while cutting", "[processor][display]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    TestPlayHead playHead;
    playFromBarOne (playHead);
    processor.setPlayHead (&playHead);
    processor.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    buffer.clear();
    juce::MidiBuffer midi;

    processor.processBlock (buffer, midi);

    const auto& display = processor.getDisplayState();
    CHECK (display.status.load() == livecut::DisplayState::Status::cutting);
    CHECK (display.phraseBars.load() >= 1);
    CHECK (display.unitsPerBar.load() == 8);
    CHECK (display.blockEnd.load() > display.blockStart.load());
    CHECK (display.position.load() > 0.0);
}

TEST_CASE ("The display says when a bar is too long to cut", "[processor][display]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    TestPlayHead playHead;
    playFromBarOne (playHead);
    playHead.info.setBpm (20.0);
    processor.setPlayHead (&playHead);
    processor.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    buffer.clear();
    juce::MidiBuffer midi;

    processor.processBlock (buffer, midi);

    CHECK (processor.getDisplayState().status.load() == livecut::DisplayState::Status::barTooLong);
}

TEST_CASE("Saved state holds the parameters and the preset name, and no unread version stamps",
          "[processor][state][capture]") {
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    CHECK(xml->getStringAttribute("presetName") == livecut::Presets::defaultName);
    CHECK_FALSE(xml->hasAttribute("schemaVersion"));
    CHECK_FALSE(xml->hasAttribute("algorithmVersion"));
    CHECK(xml->getChildByAttribute("id", "seed") != nullptr);
}

TEST_CASE("A session without the mixer controls resets them even on an adjusted instance",
          "[processor][state][capture]") {
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    xml->removeAttribute ("schemaVersion");
    xml->removeAttribute ("algorithmVersion");
    for (const auto* id : {"mix", "output"}) {
        auto* child = xml->getChildByAttribute ("id", id);
        REQUIRE (child != nullptr);
        xml->removeChildElement (child, true);
        auto* parameter = processor.getParameterState().getParameter (id);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(std::string_view(id) == "mix" ? 0.0f : 12.0f));
    }
    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK(processor.getParameterState().getRawParameterValue("mix")->load() == 1.0f);
    CHECK(processor.getParameterState().getRawParameterValue("output")->load() == 0.0f);
}

TEST_CASE ("Default mixer preserves exact classic output across host buffers", "[processor][capture][mixer]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    TestPlayHead playHead;
    playFromBarOne (playHead);
    processor.setPlayHead (&playHead);
    processor.prepareToPlay (8000.0, 137);
    const auto procedure = GENERATE (0.0f, 1.0f, 2.0f, 3.0f);
    auto* choice = processor.getParameterState().getParameter("procedure");
    choice->setValueNotifyingHost (choice->convertTo0to1 (procedure));
    livecut::engine::Cutter classic;
    classic.prepare (8000.0);
    const auto settings = livecut::engine::settingsFrom(processor.currentParams());
    livecut::engine::apply(classic, settings);
    juce::MidiBuffer midi;
    for (int block = 0; block < 500; ++block)
    {
        const auto beats = block * 137.0 / 4000.0;
        const auto bar = static_cast<std::int64_t> (std::floor (beats / 4.0));
        playHead.info.setPpqPosition (beats);
        playHead.info.setPpqPositionOfLastBarStart (static_cast<double> (bar) * 4.0);
        playHead.info.setBarCount (bar);
        juce::AudioBuffer<float> actual (2, 137);
        fillWithTestSignal (actual);
        juce::AudioBuffer<float> expected (actual);
        classic.process (expected.getWritePointer (0), expected.getWritePointer (1), 137, { 120.0, 4.0 }, { bar, beats - static_cast<double> (bar) * 4.0 });
        processor.processBlock (actual, midi);
        REQUIRE (sameAudio (actual, expected));
    }
}

TEST_CASE ("Final output capture spans multiple phrases in one host buffer and survives stop", "[processor][capture]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useClassicSurface (processor);
    auto& state = processor.getParameterState();
    for (const auto* id : {"phraseMin", "phraseMax"}) {
        auto* parameter = state.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (1.0f));
    }
    auto* wet = state.getParameter("mix");
    auto* trim = state.getParameter("output");
    wet->setValueNotifyingHost (wet->convertTo0to1 (0.0f));
    trim->setValueNotifyingHost (trim->convertTo0to1 (-6.0f));
    TestPlayHead playHead;
    playFromBarOne (playHead);
    processor.setPlayHead (&playHead);
    processor.prepareToPlay (8000.0, 44000); // 16000 samples/bar, two boundaries inside the host buffer
    juce::AudioBuffer<float> buffer (2, 44000);
    fillWithTestSignal (buffer);
    juce::MidiBuffer midi;
    processor.processBlock (buffer, midi);
    auto phrase = processor.getCaptureService().rolling().acquireLatest();
    REQUIRE (phrase);
    REQUIRE (phrase.channel (0).size() == 16000);
    for (int i = 0; i < 16000; ++i)
    {
        REQUIRE(juce::exactlyEqual(phrase.channel(0)[static_cast<std::size_t>(i)], buffer.getSample(0, 16000 + i)));
        REQUIRE(juce::exactlyEqual(phrase.channel(1)[static_cast<std::size_t>(i)], buffer.getSample(1, 16000 + i)));
    }
    phrase = {};
    playHead.info.setIsPlaying (false);
    fillWithTestSignal (buffer);
    processor.processBlock (buffer, midi);
    CHECK (processor.getCaptureService().rolling().hasLatest());
    CHECK_THAT (buffer.getSample (0, 100), Catch::Matchers::WithinAbs (std::sin (1.0f) * juce::Decibels::decibelsToGain (-6.0f), 1.0e-6));
    auto stopped = processor.getCaptureService().rolling().acquireLatest();
    REQUIRE (stopped);
    CHECK (stopped.channel (0).size() == 16000);
}

TEST_CASE ("A phrase completed at the buffer end is retained before stop or loop", "[processor][capture][exact-end]")
{
    for (const auto blockSize : { 1, 73, 16000 })
    {
        INFO (blockSize);
        auto processorStorage = std::make_unique<LivecutAudioProcessor>();
        auto& processor = *processorStorage;
        useClassicSurface (processor);
        auto& state = processor.getParameterState();
        for (const auto* id : {"phraseMin", "phraseMax"}) {
            auto* parameter = state.getParameter (id);
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (1.0f));
        }
        TestPlayHead playHead;
        playFromBarOne (playHead);
        processor.setPlayHead (&playHead);
        processor.prepareToPlay (8000.0, blockSize);
        juce::MidiBuffer midi;
        for (int done = 0; done < 16000; done += blockSize)
        {
            const auto count = std::min (blockSize, 16000 - done);
            playHead.info.setPpqPosition (done / 4000.0);
            juce::AudioBuffer<float> buffer (2, count);
            fillWithTestSignal (buffer);
            processor.processBlock (buffer, midi);
        }
        CHECK (processor.getCaptureService().rolling().hasLatest());
        juce::AudioBuffer<float> buffer (2, 32);
        buffer.clear();
        playHead.info.setIsPlaying (false);
        processor.processBlock (buffer, midi);
        auto stopped = processor.getCaptureService().rolling().acquireLatest();
        REQUIRE (stopped);
        CHECK (stopped.channel (0).size() == 16000);
        stopped = {};
        playHead.info.setIsPlaying (true);
        playHead.info.setPpqPosition (0.25); // loop/seek into a partial phrase
        processor.processBlock (buffer, midi);
        auto looped = processor.getCaptureService().rolling().acquireLatest();
        REQUIRE (looped);
        CHECK (looped.channel (0).size() == 16000);
    }
}

TEST_CASE ("Processing with mix capture boundaries and a leased export never allocates", "[processor][capture][allocations]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useClassicSurface (processor);
    auto& state = processor.getParameterState();
    for (const auto* id : {"phraseMin", "phraseMax"}) {
        auto* parameter = state.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (1.0f));
    }
    processor.prepareToPlay (8000.0, 1016);
    TestPlayHead playHead;
    playFromBarOne (playHead);
    processor.setPlayHead (&playHead);
    juce::AudioBuffer<float> buffer (2, 1016);
    fillWithTestSignal (buffer);
    juce::MidiBuffer midi;
    livecut::PhraseCapture::Lease exportLease;
    std::size_t allocationCount = 0;
    for (int block = 0; block < 100; ++block)
    {
        const auto ppq = block * 1016.0 / 4000.0;
        playHead.info.setPpqPosition (ppq);
        playHead.info.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        playHead.info.setBarCount (static_cast<std::int64_t> (ppq / 4.0));
        if (block == 25)
            exportLease = processor.getCaptureService().rolling().acquireLatest();
        const livecut::engine::testing::AllocationCounter allocations;
        processor.processBlock (buffer, midi);
        allocationCount += allocations.count();
    }
    CHECK (allocationCount == 0);
    CHECK (processor.getCaptureService().rolling().status() == livecut::PhraseCapture::Status::busy);
    REQUIRE (exportLease);
    CHECK (exportLease.channel (0).size() == 16000);
}

TEST_CASE ("Capture follows real-rate tempo changes and discards meter-interrupted candidates", "[processor][capture][timing]")
{
    const auto rate = GENERATE (44100, 48000, 96000);
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useClassicSurface (processor);
    auto& state = processor.getParameterState();
    for (const auto* id : {"phraseMin", "phraseMax"}) {
        auto* parameter = state.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (1.0f));
    }
    TestPlayHead playHead;
    playFromBarOne (playHead);
    processor.setPlayHead (&playHead);
    processor.prepareToPlay (rate, 511);
    juce::MidiBuffer midi;
    double ppq = 0.0;
    std::array<std::vector<float>, 2> heard;
    auto render = [&] (int count, double bpm, int meter, double meterOrigin, int originBar, bool remember)
    {
        for (int done = 0; done < count; done += 511)
        {
            const auto frames = std::min (511, count - done);
            const auto bars = std::floor ((ppq - meterOrigin) / meter);
            playHead.info.setBpm (bpm);
            playHead.info.setTimeSignature (juce::AudioPlayHead::TimeSignature { meter, 4 });
            playHead.info.setPpqPosition (ppq);
            playHead.info.setPpqPositionOfLastBarStart (meterOrigin + bars * meter);
            playHead.info.setBarCount (originBar + static_cast<std::int64_t> (bars));
            juce::AudioBuffer<float> buffer (2, frames);
            fillWithTestSignal (buffer);
            processor.processBlock (buffer, midi);
            if (remember)
                for (std::size_t channel = 0; channel < 2; ++channel)
                    heard[channel].insert (heard[channel].end(), buffer.getReadPointer (static_cast<int> (channel)),
                                          buffer.getReadPointer (static_cast<int> (channel)) + frames);
            ppq += frames * bpm / 60.0 / rate;
        }
    };
    render (rate, 120.0, 4, 0.0, 0, true); // first two beats
    render (rate * 4 / 3, 90.0, 4, 0.0, 0, true); // remaining two beats at the new tempo
    auto complete = processor.getCaptureService().rolling().acquireLatest();
    REQUIRE (complete);
    REQUIRE (complete.channel (0).size() == heard[0].size());
    CHECK(juce::exactlyEqual(complete.sampleRate(), static_cast<double>(rate)));
    for (std::size_t channel = 0; channel < 2; ++channel)
        CHECK (std::memcmp (complete.channel (channel).data(), heard[channel].data(), heard[channel].size() * sizeof (float)) == 0);
    complete = {};

    ppq = 4.0;
    render (rate / 2, 120.0, 4, 0.0, 0, false); // first beat of the next candidate
    ppq = 5.0;
    render (rate, 120.0, 3, 4.0, 1, false); // meter changes mid-phrase; discard the candidate
    auto retained = processor.getCaptureService().rolling().acquireLatest();
    REQUIRE (retained);
    CHECK (retained.channel (0).size() == heard[0].size());
    retained = {};
    ppq = 7.0;
    render (rate * 3 / 2, 120.0, 3, 4.0, 1, false); // next whole 3/4 phrase
    auto newMeter = processor.getCaptureService().rolling().acquireLatest();
    REQUIRE (newMeter);
    CHECK (newMeter.channel (0).size() == static_cast<std::size_t> (rate * 3 / 2));
}

TEST_CASE ("Audio Hold uses pre-mix wet audio and current live dry then releases on a bar", "[processor][perform][hold]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    auto& state = processor.getParameterState();
    const auto set = [&] (const char* id, float value)
    {
        auto* parameter = state.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    };
    set("procedure", 1.0f);
    set("warpSlices", 1.0f);
    set("phraseMin", 1.0f);
    set("phraseMax", 1.0f);
    set("mix", 0.5f);
    set("output", -6.0f);
    processor.prepareToPlay (8000.0, 16000);
    TestPlayHead head;
    playFromBarOne (head);
    processor.setPlayHead (&head);
    juce::MidiBuffer midi;
    const auto render = [&] (int frame, int count, float input)
    {
        const auto beats = frame / 4000.0;
        head.info.setPpqPosition (beats);
        head.info.setPpqPositionOfLastBarStart (std::floor (beats / 4.0) * 4.0);
        head.info.setBarCount (static_cast<std::int64_t> (beats / 4.0));
        juce::AudioBuffer<float> buffer (2, count);
        for (int channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::fill (buffer.getWritePointer (channel), input, count);
        processor.processBlock (buffer, midi);
        return buffer;
    };
    render (0, 16000, 0.25f);
    set("hold", 1.0f);
    const auto held = render (16000, 8800, 0.75f);
    CHECK (processor.getDisplayState().hold.load() == livecut::engine::WetHold::State::held);
    const auto gain = juce::Decibels::decibelsToGain (-6.0f);
    CHECK_THAT (held.getSample (0, 8424), Catch::Matchers::WithinAbs (0.5f * gain, 1.0e-6));
    set("hold", 0.0f);
    render (24800, 7200, 0.75f);
    CHECK (processor.getDisplayState().hold.load() == livecut::engine::WetHold::State::pendingRelease);
    const auto released = render (32000, 800, 0.75f);
    CHECK (processor.getDisplayState().hold.load() == livecut::engine::WetHold::State::live);
    CHECK_THAT (released.getSample (0, 424), Catch::Matchers::WithinAbs (0.75f * gain, 1.0e-6));
    set("hold", 1.0f);
    head.info.setIsPlaying (false);
    render (32800, 800, 0.75f);
    CHECK(processor.getDisplayState().hold.load() == livecut::engine::WetHold::State::waiting);
}

TEST_CASE("Restoring a Hold request waits for fresh PCM and a session without Perform controls resets them",
          "[processor][state][perform]") {
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useClassicSurface (processor);
    auto& parameters = processor.getParameterState();
    for (const auto* id : {"swing", "accent", "hold"})
        parameters.getParameter (id)->setValueNotifyingHost (1.0f);
    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
    REQUIRE (xml != nullptr);
    for (const auto* id : {"swing", "accent", "hold"}) {
        auto* child = xml->getChildByAttribute ("id", id);
        REQUIRE (child != nullptr);
        xml->removeChildElement (child, true);
    }
    juce::AudioProcessor::copyXmlToBinary (*xml, saved);
    processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    const auto settings = livecut::engine::settingsFrom(processor.currentParams());
    CHECK_THAT (settings.swingPercent, Catch::Matchers::WithinAbs (50.0, 0.0));
    CHECK_THAT (settings.accent, Catch::Matchers::WithinAbs (0.0, 0.0));
    CHECK_FALSE (settings.hold);
    parameters.getParameter("hold")->setValueNotifyingHost(1.0f);
    processor.getStateInformation (saved);
    processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    processor.prepareToPlay (8000.0, 1016);
    juce::AudioBuffer<float> buffer (2, 1016);
    juce::MidiBuffer midi;
    buffer.clear();
    processor.processBlock (buffer, midi);
    CHECK (processor.getDisplayState().hold.load() == livecut::engine::WetHold::State::waiting);
}

TEST_CASE ("Swing Hold entry release and leased final capture do not allocate in the callback", "[processor][perform][allocations]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useClassicSurface (processor);
    auto& state = processor.getParameterState();
    const auto set = [&] (const char* id, float value)
    {
        auto* parameter = state.getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    };
    set("phraseMin", 1.0f);
    set("phraseMax", 1.0f);
    set("swing", 0.75f);
    set("accent", 1.0f);
    processor.prepareToPlay (8000.0, 1024);
    TestPlayHead head;
    playFromBarOne (head);
    processor.setPlayHead (&head);
    juce::AudioBuffer<float> buffer (2, 1024);
    juce::MidiBuffer midi;
    livecut::PhraseCapture::Lease lease;
    std::size_t total = 0;
    bool pending = false, held = false, release = false;
    for (int block = 0; block < 90; ++block)
    {
        const auto beats = block * 1024.0 / 4000.0;
        head.info.setPpqPosition (beats);
        head.info.setPpqPositionOfLastBarStart (std::floor (beats / 4.0) * 4.0);
        head.info.setBarCount (static_cast<std::int64_t> (beats / 4.0));
        fillWithTestSignal (buffer);
        if (block == 20)
            set("hold", 1.0f);
        if (block == 25)
            lease = processor.getCaptureService().rolling().acquireLatest();
        if (block == 60)
            set("hold", 0.0f);
        {
            const livecut::engine::testing::AllocationCounter allocations;
            processor.processBlock (buffer, midi);
            total += allocations.count();
        }
        const auto status = processor.getDisplayState().hold.load();
        pending |= status == livecut::engine::WetHold::State::pendingEntry;
        held |= status == livecut::engine::WetHold::State::held;
        release |= status == livecut::engine::WetHold::State::pendingRelease;
    }
    CHECK (total == 0);
    CHECK (pending);
    CHECK (held);
    CHECK (release);
    REQUIRE (lease);
}

TEST_CASE("A bypassed Livecut Redux in Live mode meters the audio passing", "[plugin][bypass][meter]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = std::make_unique<LivecutAudioProcessor>();
    useLayoutDefaults(*proc);
    REQUIRE(proc->activeMode() == livecut::ProcessingMode::live);
    const auto db = [](float linear) { return linear > 1.0e-5f ? 20.0f * std::log10(linear) : -100.0f; };
    const auto take = hba::host::meterBypassed(*proc, [&](float) {
        const auto v = proc->telemetry.read();
        hba::host::MeterFrame shown;
        shown.inLeftDb = db(v.inPeakL);
        shown.inRightDb = db(v.inPeakR);
        shown.outLeftDb = db(v.outPeakL);
        shown.outRightDb = db(v.outPeakR);
        shown.gainReductionDb = v.limiterGr;
        shown.sounding = v.cutting;
        return shown;
    });
    REQUIRE(take.played.outLeftDb > -100.0f);
    CHECK(take.faults() == "");
}

TEST_CASE("Livecut Redux on a mono track outputs stereo", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = std::make_unique<LivecutAudioProcessor>();
    useLayoutDefaults(*proc);
    const auto take = hba::host::playMonoToStereo(*proc);
    CHECK(take.auListsIt);
    REQUIRE(take.accepted);
    CHECK(take.outputChannels == 2);
    CHECK(take.finite);
    CHECK(take.rmsLeft > 1.0e-3);
    CHECK(take.rmsRight > 1.0e-3);
}
