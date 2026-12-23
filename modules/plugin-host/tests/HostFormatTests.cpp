// SPDX-License-Identifier: GPL-3.0-or-later
// What the plug-in formats read from the plug-in, built by hba_product_tests against each product's plug-in.
#include <catch2/catch_test_macros.hpp>
#include <hba/host/editor_scale.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <memory>
#include <string>
#include <vector>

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

std::unique_ptr<juce::XmlElement> sessionXml(juce::AudioProcessor& processor) {
    juce::MemoryBlock state;
    processor.getStateInformation(state);
    return juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
}

juce::String parameterId(juce::AudioProcessorParameter* parameter) {
    if (const auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(parameter))
        return withId->getParameterID();
    return {};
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

TEST_CASE("A session that leaves a parameter out opens it at its default, whatever the instance held",
          "[formats][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    std::vector<juce::RangedAudioParameter*> moved;
    for (auto* parameter : processor->getParameters()) {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
        if (ranged == nullptr)
            continue;
        const float away = ranged->getDefaultValue() < 0.5f ? 1.0f : 0.0f;
        ranged->setValueNotifyingHost(away);
        if (!juce::exactlyEqual(ranged->convertFrom0to1(ranged->getValue()),
                                ranged->convertFrom0to1(ranged->getDefaultValue())))
            moved.push_back(ranged);
    }
    REQUIRE_FALSE(moved.empty());

    juce::MemoryBlock saved;
    processor->getStateInformation(saved);
    const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
    REQUIRE(xml != nullptr);
    auto tree = juce::ValueTree::fromXml(*xml);
    for (const auto* ranged : moved) {
        // Only the parameters' own children: routes, macros, songs and the rest stay as saved.
        const auto child = tree.getChildWithProperty("id", ranged->getParameterID());
        if (child.hasType("PARAM"))
            tree.removeChild(child, nullptr);
    }
    juce::MemoryBlock sparse;
    juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), sparse);
    processor->setStateInformation(sparse.getData(), static_cast<int>(sparse.getSize()));

    for (const auto* ranged : moved) {
        INFO(ranged->getParameterID()
             << ": AudioProcessorValueTreeState::replaceState no longer opens a parameter the session leaves out at "
                "its default (JUCE changed): in setStateInformation, append a PARAM child holding each missing "
                "parameter's default before replaceState");
        CHECK(juce::exactlyEqual(ranged->convertFrom0to1(ranged->getValue()),
                                 ranged->convertFrom0to1(ranged->getDefaultValue())));
    }
}

TEST_CASE("The host sees eight macros first and records every Motion control", "[formats][parameters]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    const auto& parameters = processor->getParameters();
    for (auto* parameter : parameters) {
        const auto id = parameterId(parameter);
        for (const auto* prefix : {"mod", "motion", "lfo"}) {
            if (!id.startsWith(prefix))
                continue;
            const auto field = id.substring(juce::String(prefix).length());
            if ((field.isNotEmpty() && juce::CharacterFunctions::isDigit(field[0])) || id == "lfoPhase" ||
                id == "lfoRate" || id == "lfoDepth" || id == "lfoMode" || id == "lfoShape" || id == "lfoHz") {
                CAPTURE(id.toStdString());
                CHECK(parameter->isAutomatable());
            }
        }
    }

    REQUIRE(parameters.size() >= 8);
    for (int k = 0; k < 8; ++k) {
        INFO("macro" << k + 1 << " is the host's parameter " << k + 1
                     << " and automatable, so a controller's first bank is the macros: "
                     << "put macro1..macro8 first in the parameter table");
        CHECK(parameterId(parameters[k]) == "macro" + juce::String(k + 1));
        CHECK(parameters[k]->isAutomatable());
    }
}

TEST_CASE("Every parameter's text reads back through the host as the value it shows", "[formats][parameters]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    for (auto* parameter : processor->getParameters()) {
        for (const float normalised : {0.0f, 0.1f, 0.13f, 0.25f, 0.37f, 0.5f, 0.77f, 0.9f, 1.0f}) {
            const auto text = parameter->getText(normalised, 64);
            INFO(parameterId(parameter) << " at " << normalised << " reads \"" << text << "\": a host types what "
                                        << "it shows, so the parameter's parseValue (hba::host::makeParameterLayout) "
                                        << "must read its own text back");
            CHECK(text.isNotEmpty());
            CHECK(parameter->getText(parameter->getValueForText(text), 64) == text);
        }
    }
}

TEST_CASE("Bypassed, the plug-in plays its input late by its latency, and silence where it has no input",
          "[formats][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    constexpr int kBlock = 512;
    const int latency = processor->getLatencySamples();
    REQUIRE(latency >= 0);
    // Four blocks of input played out past the latency, however long it is.
    const int blocks = latency / kBlock + 5, frames = kBlock * blocks;
    const int inputs = processor->getTotalNumInputChannels();
    const int outputs = processor->getTotalNumOutputChannels();
    const int dry = std::min(processor->getMainBusNumInputChannels(), outputs);

    juce::Random random(4242);
    std::vector<std::vector<float>> in(static_cast<std::size_t>(inputs), std::vector<float>(frames));
    for (auto& channel : in)
        for (auto& sample : channel)
            sample = random.nextFloat() - 0.5f;
    std::vector<std::vector<float>> out(static_cast<std::size_t>(outputs), std::vector<float>(frames));
    juce::AudioBuffer<float> buffer(std::max(inputs, outputs), kBlock);
    juce::MidiBuffer midi;
    for (int block = 0; block < blocks; ++block) {
        buffer.clear();
        for (int ch = 0; ch < inputs; ++ch)
            buffer.copyFrom(ch, 0, in[static_cast<std::size_t>(ch)].data() + block * kBlock, kBlock);
        processor->processBlockBypassed(buffer, midi);
        for (int ch = 0; ch < outputs; ++ch)
            std::copy_n(buffer.getReadPointer(ch), kBlock, out[static_cast<std::size_t>(ch)].data() + block * kBlock);
    }

    for (int ch = 0; ch < outputs; ++ch) {
        const auto& played = out[static_cast<std::size_t>(ch)];
        for (int i = 0; i < frames; ++i) {
            const float expected = ch < dry && i >= latency
                                       ? in[static_cast<std::size_t>(ch)][static_cast<std::size_t>(i - latency)]
                                       : 0.0f;
            const float sample = played[static_cast<std::size_t>(i)];
            if (std::isfinite(sample) && sample == expected)
                continue;
            INFO("output " << ch << ", sample " << i << " of a bypass reporting " << latency << " samples of latency "
                           << "is " << sample << ", not " << expected << ": a bypassed effect plays its input "
                           << "delayed by its latency (hba::host::StereoDryDelay), and an output with no input is "
                           << "silent");
            CHECK(sample == expected);
            break;
        }
    }
}

namespace {
// A host's stream for the bypass cases: one input played block by block, each block through the effect or its bypass,
// and what came out.
struct BypassRun {
    juce::AudioProcessor& processor;
    std::vector<std::vector<float>> in, out;
    int played = 0;

    static constexpr int kBlock = 512;

    BypassRun(juce::AudioProcessor& p, int frames) : processor(p) {
        in.assign(static_cast<std::size_t>(p.getTotalNumInputChannels()), std::vector<float>(frames, 0.0f));
        out.assign(static_cast<std::size_t>(p.getTotalNumOutputChannels()), std::vector<float>(frames, 0.0f));
    }

    void noise(int from, int to, float level, int seed) {
        juce::Random random(seed);
        for (auto& channel : in)
            for (int i = from; i < to; ++i)
                channel[static_cast<std::size_t>(i)] = level * (random.nextFloat() - 0.5f);
    }

    void play(int blocks, bool bypassed) {
        juce::AudioBuffer<float> buffer(std::max(static_cast<int>(in.size()), static_cast<int>(out.size())), kBlock);
        juce::MidiBuffer midi;
        for (int block = 0; block < blocks; ++block, played += kBlock) {
            buffer.clear();
            for (std::size_t ch = 0; ch < in.size(); ++ch)
                buffer.copyFrom(static_cast<int>(ch), 0, in[ch].data() + played, kBlock);
            if (bypassed)
                processor.processBlockBypassed(buffer, midi);
            else
                processor.processBlock(buffer, midi);
            midi.clear();
            for (std::size_t ch = 0; ch < out.size(); ++ch)
                std::copy_n(buffer.getReadPointer(static_cast<int>(ch)), kBlock, out[ch].data() + played);
        }
    }

    // The first sample in [from, to) of a main output that is not the input `latency` samples late, or -1.
    int firstNotLate(int from, int to, int latency, int& channel) const {
        const int dry = std::min(processor.getMainBusNumInputChannels(), static_cast<int>(out.size()));
        for (channel = 0; channel < dry; ++channel)
            for (int i = from; i < to; ++i) {
                const float expected =
                    i >= latency ? in[static_cast<std::size_t>(channel)][static_cast<std::size_t>(i - latency)] : 0.0f;
                if (out[static_cast<std::size_t>(channel)][static_cast<std::size_t>(i)] != expected)
                    return i;
            }
        return -1;
    }

    double rms(int from, int to) const {
        double sum = 0.0;
        for (const auto& channel : out)
            for (int i = from; i < to; ++i)
                sum += static_cast<double>(channel[static_cast<std::size_t>(i)]) * channel[static_cast<std::size_t>(i)];
        return std::sqrt(sum / std::max(1, static_cast<int>(out.size()) * (to - from)));
    }
};

int blocksFor(int samples) { return (samples + BypassRun::kBlock - 1) / BypassRun::kBlock; }
} // namespace

TEST_CASE("A host's reset as it turns the bypass on leaves the bypass playing its input late, with no gap",
          "[formats][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    if (processor->getMainBusNumInputChannels() == 0)
        return;
    const int latency = processor->getLatencySamples();
    const int before = blocksFor(latency) + 2, after = blocksFor(latency) + 2;
    BypassRun run(*processor, (before + after) * BypassRun::kBlock);
    run.noise(0, (before + after) * BypassRun::kBlock, 1.0f, 4243);
    run.play(before, false);
    // JUCE's AU wrapper resets the plug-in as the host turns its bypass on (kAudioUnitProperty_BypassEffect).
    processor->reset();
    run.play(after, true);
    int channel = 0;
    const int at = run.firstNotLate(before * BypassRun::kBlock, run.played, latency, channel);
    INFO("output " << channel << ", sample " << at - before * BypassRun::kBlock << " of the bypass after a reset is "
                   << "not the input " << latency << " samples late: reset() must leave the bypass's delay "
                   << "(hba::host::StereoDryDelay) as it is; only prepareToPlay empties it");
    CHECK(at == -1);
}

TEST_CASE("Back from a bypass, the effect plays its input late by its latency before its own sound takes over",
          "[formats][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    if (processor->getMainBusNumInputChannels() == 0)
        return;
    const int latency = processor->getLatencySamples();
    const int effect = 4, bypassed = blocksFor(latency) + 2, back = blocksFor(latency) + 2;
    BypassRun run(*processor, (effect + bypassed + back) * BypassRun::kBlock);
    run.noise(0, (effect + bypassed + back) * BypassRun::kBlock, 1.0f, 4244);
    run.play(effect, false);
    run.play(bypassed, true);
    const int returned = run.played;
    run.play(back, false);
    int channel = 0;
    const int at = run.firstNotLate(returned, returned + latency, latency, channel);
    INFO("output " << channel << ", sample " << at - returned << " after the bypass ended is not the input " << latency
                   << " samples late: what the host sent before the bypass ended still plays, through "
                   << "hba::host::StereoDryDelay's advance() and blend()");
    CHECK(at == -1);
}

TEST_CASE("Back from a bypass on silence, nothing the effect held from before it plays", "[formats][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    if (processor->getMainBusNumInputChannels() == 0)
        return;
    const int latency = processor->getLatencySamples();
    const int loud = blocksFor(24000), bypassed = blocksFor(latency) + 2, back = blocksFor(latency + 12000);
    BypassRun run(*processor, (loud + bypassed + back) * BypassRun::kBlock);
    run.noise(0, loud * BypassRun::kBlock, 1.0f, 4245);
    run.play(loud, false);
    run.play(bypassed, true);
    const int returned = run.played;
    run.play(back, false);

    const auto fresh = plugin();
    BypassRun quiet(*fresh, back * BypassRun::kBlock);
    quiet.play(back, false);
    const double heard = run.rms(returned, run.played), rest = quiet.rms(0, quiet.played);
    INFO("back from a bypass on silence the effect plays "
         << juce::Decibels::gainToDecibels(heard, -200.0) << " dBFS, a fresh one "
         << juce::Decibels::gainToDecibels(rest, -200.0) << " dBFS: the effect's tails and "
         << "delays are from before the bypass. Empty them on the first block after it, when "
         << "hba::host::StereoDryDelay::advance() says so (the engine's clearAudio())");
    CHECK(heard <= 2.0 * rest + 1.0e-5);
}

TEST_CASE("The editor's size survives a save and reload of the session", "[formats][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto saver = plugin();
    const auto xml = sessionXml(*saver);
    REQUIRE(xml != nullptr);
    REQUIRE_FALSE(xml->hasAttribute(hba::host::kEditorScaleProperty.toString()));
    xml->setAttribute(hba::host::kEditorScaleProperty, 1.25);
    juce::MemoryBlock sized;
    juce::AudioProcessor::copyXmlToBinary(*xml, sized);

    const auto reloaded = plugin();
    reloaded->setStateInformation(sized.getData(), static_cast<int>(sized.getSize()));
    const auto again = sessionXml(*reloaded);
    REQUIRE(again != nullptr);
    INFO("The editor keeps its size in the session's state tree (hba/host/editor_scale.h): restore that tree whole");
    CHECK(again->getDoubleAttribute(hba::host::kEditorScaleProperty) == 1.25);
}
