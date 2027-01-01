// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <hba/host/pending_wav.h>
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <memory>
#include <set>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <hba/host/held_touch_probe.h>
#include <hba/host/test/mpe_probe.h>
#include <hba/core/note_name.h>
#include <hba/core/wav.h>
#include <hba/host/message_thread.h>
#include <hba/dsp/pitch.h>
#include <hba/host/desktop_test.h>
#include <hba/host/offline_export.h>
#include <hba/host/recall_fixture.h>
#include <hba/host/render_quality_probe.h>
#include <hba/kit/text.h>

#include <embedded/ln_brand.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {
float peakAndFinite(const juce::AudioBuffer<float>& buf, bool& allFinite) {
    float peak = 0.0f;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch) {
        const float* p = buf.getReadPointer(ch);
        for (int i = 0; i < buf.getNumSamples(); ++i) {
            if (!std::isfinite(p[i]))
                allFinite = false;
            peak = std::max(peak, std::abs(p[i]));
        }
    }
    return peak;
}

void printNow(ln::PluginProcessor& proc, bool stack) {
    proc.triggerPrint(stack);
    REQUIRE(proc.printStore.waitForIdle(10000));
}

// Whether the bounce is dropped once what is set now has held still.
bool goesStale(ln::PluginModel& model) {
    return hba::host::runMessageThreadUntil(
        [&] {
            model.refreshVisuals();
            return model.resampleState() == ln::ui::ResampleState::idle;
        },
        20.0);
}

// Whether the bounce is still on offer after longer than a change needs to make it stale.
bool staysOffered(ln::PluginModel& model) {
    const double until = juce::Time::getMillisecondCounterHiRes() + 1.5 * ln::PluginModel::kExportSettleMs;
    hba::host::runMessageThreadUntil(
        [&] {
            model.refreshVisuals();
            return juce::Time::getMillisecondCounterHiRes() >= until;
        },
        20.0);
    model.refreshVisuals();
    return model.resampleState() == ln::ui::ResampleState::ready;
}
} // namespace

TEST_CASE("Subprint 2.0 exposes musical controls", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;

    int automatable = 0;
    const auto& params = proc.getParameters();
    for (int i = 0; i < params.size(); ++i) {
        if (params[i]->isAutomatable())
            ++automatable;
    }
    CHECK(automatable == ln::kAutomatableCount + hba::core::kDepthSlots);
}

TEST_CASE("Subprint JUCE parameter text round-trips for every parameter", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    for (std::size_t i = 0; i < ln::kParams.size(); ++i) {
        const auto& s = ln::kParams[i];
        auto* p = proc.state.getParameter(std::string(s.key));
        REQUIRE(p != nullptr);
        for (float norm : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
            const auto text = p->getText(norm, 64);
            const float back = p->getValueForText(text);
            CAPTURE(s.key, norm, text.toStdString(), back);
            if (s.kind == ln::ParamKind::continuous) {
                CHECK(std::abs(back - norm) < 0.06f);
            } else {
                const int idxA = static_cast<int>(std::lround(p->convertFrom0to1(norm)));
                const int idxB = static_cast<int>(std::lround(p->convertFrom0to1(back)));
                CHECK(idxA == idxB);
            }
        }
    }
}

TEST_CASE("Subprint processor loads all 100 factory presets cleanly with finite bounded audio", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    const auto& entries = proc.presets.all();
    REQUIRE(entries.size() == 100);
    CHECK(proc.getNumPrograms() == 100);
    std::set<std::string> firstNames;
    std::set<std::set<ln::ModDest>> gestures;

    // Preset #1 (Obsidian Crown) auto-bakes a Gen 2 Strata showcase on load!
    REQUIRE(proc.printStore.waitForIdle(10000));
    CHECK(proc.printStore.hasPrint());
    CHECK(proc.printStore.generation() == 2);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    bool checkedGen3 = false;

    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        proc.presets.load(i);
        REQUIRE(proc.printStore.waitForIdle(10000));
        if (entries[static_cast<std::size_t>(i)].name == "Gen 3 Neuro Stack") {
            CHECK(proc.printStore.hasPrint());
            CHECK(proc.printStore.generation() == 3);
            checkedGen3 = true;
        }

        // Verify at least 4 free matrix slots in every factory preset
        const auto routes = proc.matrix.routes();
        int activeRoutes = 0;
        const auto names = proc.matrix.macroNames();
        CAPTURE(i, names);
        CHECK(firstNames.insert(names.front()).second);
        const std::set<std::string> labels(names.begin(), names.end());
        CHECK(labels.size() == ln::kMacroCount);
        CHECK_FALSE(labels.contains(""));
        std::set<ln::ModSource> sources;
        std::set<ln::ModDest> targets;
        bool shaped = false;
        for (const auto& r : routes) {
            if (!r.active())
                continue;
            ++activeRoutes;
            sources.insert(r.source);
            if (r.source == ln::macroSource(0) && r.dest != ln::modDestFor(ln::ParamId::outputGain)) {
                targets.insert(r.dest);
                shaped |= !r.map.empty();
            }
        }
        CHECK(shaped);
        CHECK(targets.size() >= 2);
        CHECK(gestures.insert(targets).second);
        for (int k = 0; k < ln::kMacroCount; ++k)
            CHECK(sources.contains(ln::macroSource(k)));
        INFO("Preset " << i << ": " << entries[static_cast<std::size_t>(i)].name << " routes=" << activeRoutes);
        CHECK(activeRoutes <= ln::kModSlotCount - 4);

        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOn(1, 29, 0.92f), 0); // F1

        bool finite = true;
        float maxPeak = 0.0f;
        for (int blk = 0; blk < 24; ++blk) {
            audio.clear();
            proc.processBlock(audio, midi);
            midi.clear();
            maxPeak = std::max(maxPeak, peakAndFinite(audio, finite));
        }

        CHECK(finite);
        CHECK(maxPeak > 0.05f);
        CHECK(maxPeak <= 1.15f);

        midi.addEvent(juce::MidiMessage::noteOff(1, 29), 0);
        audio.clear();
        proc.processBlock(audio, midi);
    }
    REQUIRE(checkedGen3);
}

TEST_CASE("A fresh Subprint instance's engine reads the factory preset the host and editor show", "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    REQUIRE(proc.presets.currentIndex() == 0);
    const auto params = proc.currentParams();
    int changedFromDefault = 0;
    for (std::size_t i = 0; i < ln::kParams.size(); ++i) {
        const auto& spec = ln::kParams[i];
        CAPTURE(spec.key);
        auto* parameter = proc.state.getParameter(std::string(spec.key));
        REQUIRE(parameter != nullptr);
        const float shown = parameter->convertFrom0to1(parameter->getValue());
        CHECK(params[static_cast<ln::ParamId>(i)] == Catch::Approx(shown).margin(1e-3f));
        if (std::abs(shown - spec.def) > 1e-3f)
            ++changedFromDefault;
    }
    CHECK(changedFromDefault > 0);
}

TEST_CASE("Subprint live PrintStore Gen-2 bake and Gen-3 stack publish lock-free", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(proc.printStore.waitForIdle(10000));
    proc.printStore.clear();

    printNow(proc, false);
    REQUIRE(proc.printStore.generation() == 2);
    REQUIRE(proc.printStore.state() == ln::ui::PrintState::ready);

    // Switch Gen Mix to 100% and play note
    if (auto* p = proc.state.getParameter("genMix"))
        p->setValueNotifyingHost(1.0f);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 31, 0.9f), 0); // G1

    bool finite = true;
    float peak = 0.0f;
    for (int blk = 0; blk < 16; ++blk) {
        audio.clear();
        proc.processBlock(audio, midi);
        midi.clear();
        peak = std::max(peak, peakAndFinite(audio, finite));
    }
    CHECK(finite);
    CHECK(peak > 0.1f);
    ln::PluginModel model(proc);
    model.refreshVisuals();
    CHECK(model.visuals().hasPrint);
    CHECK(model.visuals().generation == 2);

    // Stack Gen 3, then test non-destructive generation Step-Back!
    printNow(proc, true);
    CHECK(proc.printStore.generation() == 3);
    REQUIRE(proc.printStore.canStepBack());

    REQUIRE(proc.printStore.stepBack());
    CHECK(proc.printStore.generation() == 2);
    CHECK_FALSE(proc.printStore.canStepBack());
}

TEST_CASE("Subprint state round-trip, matrix routes, MapCurves, Undo/Redo and A/B persist", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(proc.printStore.waitForIdle(10000));
    ln::PluginModel model(proc);

    const float origHz = model.get(ln::ParamId::filt1Hz);
    model.begin(ln::ParamId::filt1Hz);
    model.set(ln::ParamId::filt1Hz, 2400.0f);
    model.end(ln::ParamId::filt1Hz);
    REQUIRE(model.get(ln::ParamId::filt1Hz) == Catch::Approx(2400.0f).margin(5.0f));
    REQUIRE(model.canUndo());

    model.undo();
    CHECK(model.get(ln::ParamId::filt1Hz) == Catch::Approx(origHz).margin(5.0f));
    REQUIRE(model.canRedo());

    model.redo();
    CHECK(model.get(ln::ParamId::filt1Hz) == Catch::Approx(2400.0f).margin(5.0f));

    // Edit a matrix route with a custom MapCurve and verify state round-trip
    ln::MapCurve curve;
    hba::dsp::addMapPoint(curve, {0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth});
    hba::dsp::addMapPoint(curve, {0.4f, 0.7f, 0.0f, hba::dsp::Segment::smooth});
    hba::dsp::addMapPoint(curve, {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line});
    model.beginMatrixEdit();
    model.setModRoute(31, {ln::ModSource::mod3, *ln::modDestFor(ln::ParamId::disperse), 0.65f, curve});
    model.endMatrixEdit();

    // A/B compare
    model.toggleAB();
    CHECK(model.isSlotB());
    model.begin(ln::ParamId::drive);
    model.set(ln::ParamId::drive, 0.85f);
    model.end(ln::ParamId::drive);
    model.toggleAB();
    CHECK_FALSE(model.isSlotB());

    // State round-trip
    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    ln::PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.currentParams()[ln::ParamId::filt1Hz] == Catch::Approx(2400.0f).margin(5.0f));
    const auto restoredRoutes = restored.matrix.routes();
    CHECK(restoredRoutes[31].source == ln::ModSource::mod3);
    CHECK(restoredRoutes[31].amount == Catch::Approx(0.65f).margin(1e-4f));
    CHECK(restoredRoutes[31].map.count == 3);
}

TEST_CASE("Subprint host session retains exact stacked PCM and the prints below it", "[plugin][recall]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000, 64);
    REQUIRE(proc.printStore.waitForIdle(10000));
    proc.printStore.clear();
    printNow(proc, false);
    printNow(proc, true);
    const auto expected = *proc.printStore.playing();
    REQUIRE(expected.generation == 3);
    juce::MemoryBlock saved;
    proc.getStateInformation(saved);
    ln::PluginProcessor restored;
    restored.prepareToPlay(44100, 256);
    restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    REQUIRE(restored.printStore.waitForIdle());
    const auto actual = *restored.printStore.playing();
    CHECK(actual.generation == expected.generation);
    CHECK(actual.length == expected.length);
    CHECK(actual.sampleRate == expected.sampleRate);
    CHECK(actual.rootMidiNote == expected.rootMidiNote);
    CHECK(actual.label == expected.label);
    CHECK(bool(actual.left == expected.left));
    CHECK(bool(actual.right == expected.right));
    CHECK(restored.printStore.canStepBack());
    ln::PluginModel model(proc);
    model.toggleAB();
    proc.printStore.clear();
    model.toggleAB();
    CHECK(proc.printStore.generation() == 3);
    model.toggleAB();
    CHECK_FALSE(proc.printStore.hasPrint());
}

TEST_CASE("Subprint migrates legacy host print metadata", "[plugin][recall][legacy]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000, 64);
    REQUIRE(proc.printStore.waitForIdle(10000));
    auto legacy = proc.state.copyState();
    legacy.setProperty("SubprintPrintGen", 2, nullptr);
    legacy.setProperty("SubprintPrintRoot", 36, nullptr);
    const auto open = [&] {
        juce::MemoryBlock blob;
        juce::AudioProcessor::copyXmlToBinary(*legacy.createXml(), blob);
        proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    };
    const auto savedTree = [&] {
        juce::MemoryBlock blob;
        proc.getStateInformation(blob);
        return juce::ValueTree::fromXml(
            *juce::AudioProcessor::getXmlFromBinary(blob.getData(), static_cast<int>(blob.getSize())));
    };

    SECTION("an existing imported file becomes a self-contained print with detected pitch") {
        juce::TemporaryFile wav(".wav");
        std::vector<float> samples(4096 * 2, 0.0f);
        const double hz = 65.406391; // C2 (MIDI 36)
        for (std::size_t i = 0; i < 4096; ++i) {
            const float v = static_cast<float>(
                0.5 * std::sin(2.0 * 3.14159265358979323846 * hz * static_cast<double>(i) / 44100.0));
            samples[i * 2] = v;
            samples[i * 2 + 1] = v;
        }
        REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 2, 44100));
        ln::PluginProcessor reference;
        REQUIRE(reference.printStore.waitForIdle(10000));
        REQUIRE(reference.printStore.loadAudioFile(wav.getFile(), 48000).empty());
        CHECK(reference.printStore.playing()->rootMidiNote == 36);
        legacy.setProperty("SubprintPrintFile", wav.getFile().getFullPathName(), nullptr);
        open();
        REQUIRE(proc.printStore.hasPrint());
        CHECK(bool(proc.printStore.playing()->left == reference.printStore.playing()->left));
        CHECK(bool(proc.printStore.playing()->right == reference.printStore.playing()->right));
        REQUIRE(wav.getFile().deleteFile());
        legacy = savedTree();
        REQUIRE(legacy.getChildWithName("Print").isValid());
        CHECK_FALSE(legacy.hasProperty("SubprintPrintFile"));
        open();
        CHECK(bool(proc.printStore.playing()->left == reference.printStore.playing()->left));
    }
    SECTION("a generation-two bake uses the previous reader's recipe") {
        const double bpm = GENERATE(123.0, 172.0);
        if (bpm != 172.0)
            legacy.setProperty("SubprintPrintBpm", bpm, nullptr);
        open();
        const auto expected =
            ln::Engine::renderPrint({{proc.currentParams(), proc.matrix.routes(), proc.curves.all()}, 48000, bpm, 36});
        REQUIRE(proc.printStore.hasPrint());
        CHECK(proc.printStore.playing()->rootMidiNote == 36);
        CHECK(bool(proc.printStore.playing()->left == expected.left));
        CHECK(savedTree().getChildWithName("Print").isValid());
    }
    SECTION("missing imports and unavailable stacked audio remain recoverable") {
        juce::TemporaryFile missing(".wav");
        const bool imported = GENERATE(false, true);
        if (imported)
            legacy.setProperty("SubprintPrintFile", missing.getFile().getFullPathName(), nullptr);
        else
            legacy.setProperty("SubprintPrintGen", 3, nullptr);
        open();
        CHECK_FALSE(proc.printStore.hasPrint());
        CHECK(proc.printStore.label() != "GEN 1 LIVE");
        const auto saved = savedTree();
        CHECK(saved["SubprintPrintGen"] == legacy["SubprintPrintGen"]);
        CHECK(saved["SubprintPrintFile"] == legacy["SubprintPrintFile"]);
        ln::PluginModel model(proc);
        model.toggleAB();
        proc.printStore.clear();
        CHECK_FALSE(savedTree().hasProperty("SubprintPrintGen"));
        model.toggleAB();
        CHECK(savedTree()["SubprintPrintGen"] == legacy["SubprintPrintGen"]);
        if (imported) {
            std::array<float, 256> samples{};
            samples[128] = 0.5f;
            REQUIRE(hba::core::writeWavFloat(missing.getFile().getFullPathName().toStdString(), samples, 2, 48000));
            legacy = savedTree();
            open();
            CHECK(proc.printStore.hasPrint());
            CHECK_FALSE(savedTree().hasProperty("SubprintPrintFile"));
        }
    }
}

TEST_CASE("Subprint imports a float file whose NaN reads as silence, at the host's rate", "[plugin][import]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    REQUIRE(proc.printStore.waitForIdle(10000));
    juce::TemporaryFile wav(".wav");
    std::vector<float> samples(2u * 4410u);
    for (std::size_t i = 0; i < samples.size() / 2u; ++i)
        samples[2u * i] = samples[2u * i + 1u] = 0.4f * std::sin(0.05f * static_cast<float>(i));
    samples[2u * 1000u] = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 2, 44100));
    REQUIRE(proc.printStore.loadAudioFile(wav.getFile(), 48000).empty());
    const auto print = *proc.printStore.playing();
    CHECK(print.sampleRate == 48000.0);
    CHECK(print.length == 4800);
    for (int i = 0; i < print.length; ++i)
        REQUIRE((std::isfinite(print.left[static_cast<std::size_t>(i)]) &&
                 std::isfinite(print.right[static_cast<std::size_t>(i)])));
}

TEST_CASE("Subprint recalls imported stereo audio without the file and prints four full bars", "[plugin][recall]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor source;
    REQUIRE(source.printStore.waitForIdle(10000));
    juce::TemporaryFile wav(".wav");
    std::array<float, 512> samples{};
    samples[96] = -0.5f;
    samples[145] = 0.25f;
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 2, 44100));
    REQUIRE(source.printStore.loadAudioFile(wav.getFile(), 48000).empty());
    juce::MemoryBlock state;
    source.getStateInformation(state);
    REQUIRE(wav.getFile().deleteFile());
    ln::PluginProcessor restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    const auto actual = *restored.printStore.playing();
    const auto expected = *source.printStore.playing();
    CHECK(bool(actual.left == expected.left));
    CHECK(bool(actual.right == expected.right));
    CHECK(actual.label == expected.label);

    auto params = source.currentParams();
    params[ln::ParamId::printBars] = 2;
    source.printStore.print({{params, source.matrix.routes(), source.curves.all()}, 48000, 120, 29}, false);
    REQUIRE(source.printStore.waitForIdle(20000));
    CHECK(source.printStore.playing()->length == 384000);
}

TEST_CASE("subprint renders a mono host block beyond the prepared size", "[plugin][oversized]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    auto layout = proc.getBusesLayout();
    layout.outputBuses.set(0, juce::AudioChannelSet::mono());
    REQUIRE(proc.setBusesLayout(layout));
    proc.prepareToPlay(48000, 64);
    REQUIRE(proc.printStore.waitForIdle(10000));
    juce::AudioBuffer<float> audio(1, 8192);
    audio.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.95f), 4096);
    midi.addEvent(juce::MidiMessage::noteOff(1, 36), 7800);
    proc.processBlock(audio, midi);
    CHECK(audio.getMagnitude(4096, 4096) > 0.001f);
}

TEST_CASE("Subprint wheel nudges on one control coalesce into one undo step; drags stay separate", "[plugin][undo]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    REQUIRE(proc.printStore.waitForIdle(10000));
    ln::PluginModel model(proc);
    const float start = model.get(ln::ParamId::drive);

    for (int i = 1; i <= 5; ++i) {
        model.beginNudge(ln::ParamId::drive);
        model.set(ln::ParamId::drive, start + 0.02f * static_cast<float>(i));
        model.end(ln::ParamId::drive);
    }
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(ln::ParamId::drive) == Catch::Approx(start).margin(1.0e-4));
    CHECK_FALSE(model.canUndo());

    model.redo();
    for (int i = 1; i <= 2; ++i) {
        model.begin(ln::ParamId::drive);
        model.set(ln::ParamId::drive, 0.5f + 0.1f * static_cast<float>(i));
        model.end(ln::ParamId::drive);
    }
    model.undo();
    CHECK(model.get(ln::ParamId::drive) == Catch::Approx(0.6f).margin(1.0e-4));
}

TEST_CASE("Subprint drawing a mod curve sets Custom shape in one undo step", "[plugin][undo]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    REQUIRE(proc.printStore.waitForIdle(10000));
    ln::PluginModel model(proc);
    const auto shapeId = ln::modParam(1, ln::ModField::shape);
    const float shapeBefore = model.get(shapeId);
    REQUIRE(static_cast<ln::ModShape>(static_cast<int>(shapeBefore + 0.5f)) != ln::ModShape::custom);
    const auto curveBefore = model.modCurve(1);

    auto curve = ln::curves::sine();
    curve.points[0].y = 0.9f;
    model.beginCurveEdit();
    model.setModCurve(1, curve);
    model.beginJoined(shapeId);
    model.set(shapeId, static_cast<float>(ln::ModShape::custom));
    model.end(shapeId);
    model.endCurveEdit();
    CHECK(static_cast<ln::ModShape>(static_cast<int>(model.get(shapeId) + 0.5f)) == ln::ModShape::custom);
    CHECK(model.modCurve(1) == curve);

    model.undo();
    CHECK(model.get(shapeId) == Catch::Approx(shapeBefore));
    CHECK(model.modCurve(1) == curveBefore);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("A library print is drawn again when a route's second source changes", "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    ln::PluginModel model(proc);
    std::uint64_t before = 0, after = 0;
    std::function<std::array<float, 24>()> job;
    REQUIRE(model.presetPrint(0, before, job));
    auto& presets = const_cast<std::vector<ln::Preset>&>(proc.presets.all()); // the processor's own, not const
    presets[0].routes[0].via = ln::ModSource::macro2;
    REQUIRE(model.presetPrint(0, after, job));
    CHECK(after != before);
}

TEST_CASE("Subprint audio load opens Gen Mix only when a file loads, as one undo step", "[plugin][undo]") {
    const hba::host::DesktopTest desktop; // a file that does not load says so in a dialog
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(proc.printStore.waitForIdle(10000));
    ln::PluginModel model(proc);
    model.begin(ln::ParamId::genMix);
    model.set(ln::ParamId::genMix, 0.0f);
    model.end(ln::ParamId::genMix);
    proc.history.clearHistory();
    proc.printStore.clear();

    // A file that does not load changes nothing and records nothing.
    CHECK_FALSE(model.loadAudioFile(
        juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("subprint-missing-file.wav")));
    CHECK(model.get(ln::ParamId::genMix) == Catch::Approx(0.0f));
    CHECK_FALSE(model.canUndo());

    juce::TemporaryFile wav(".wav");
    std::array<float, 1024> samples{};
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = 0.4f * std::sin(0.05f * static_cast<float>(i));
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 2, 48000));
    REQUIRE(model.loadAudioFile(wav.getFile()));
    CHECK(proc.printStore.hasPrint());
    CHECK(model.get(ln::ParamId::genMix) == Catch::Approx(0.85f).margin(1.0e-4));

    model.undo();
    CHECK(model.get(ln::ParamId::genMix) == Catch::Approx(0.0f));
    CHECK_FALSE(proc.printStore.hasPrint());
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Subprint beginPair pushes one undo step, no-op drags drop cleanly, and printRevision updates on import",
          "[plugin][undo]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(proc.printStore.waitForIdle(10000));
    ln::PluginModel model(proc);
    proc.history.clearHistory();

    // No-op gesture must not pollute Undo history.
    model.begin(ln::ParamId::filt1Hz);
    model.end(ln::ParamId::filt1Hz);
    CHECK_FALSE(model.canUndo());

    // 2D pair gesture must record ONE undo step restoring both parameters.
    const float hz0 = model.get(ln::ParamId::filt1Hz);
    const float res0 = model.get(ln::ParamId::filt1Res);
    model.beginPair(ln::ParamId::filt1Hz, ln::ParamId::filt1Res);
    model.set(ln::ParamId::filt1Hz, 3200.0f);
    model.set(ln::ParamId::filt1Res, 0.72f);
    model.endPair(ln::ParamId::filt1Hz, ln::ParamId::filt1Res);
    REQUIRE(model.canUndo());

    model.undo();
    CHECK(model.get(ln::ParamId::filt1Hz) == Catch::Approx(hz0).margin(5.0f));
    CHECK(model.get(ln::ParamId::filt1Res) == Catch::Approx(res0).margin(0.01f));
    CHECK_FALSE(model.canUndo());

    // Replacing a Gen 2 print with an external WAV increments printRevision even when generation stays 2.
    const auto revBefore = model.printRevision();
    juce::TemporaryFile wav(".wav");
    std::array<float, 1024> samples{};
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = 0.5f * std::sin(0.04f * static_cast<float>(i));
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 2, 48000));
    REQUIRE(model.loadAudioFile(wav.getFile()));
    CHECK(model.printRevision() > revBefore);
}

TEST_CASE("Undo preserves Strata step-back history when print is unchanged, and invalid WAV/preset names fail safely",
          "[plugin][regression]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(proc.printStore.waitForIdle(10000));
    proc.printStore.clear();
    printNow(proc, false);
    printNow(proc, true);
    REQUIRE(proc.printStore.generation() == 3);
    REQUIRE(proc.printStore.canStepBack());

    ln::PluginModel model(proc);
    proc.history.clearHistory();
    const float f0 = model.get(ln::ParamId::filt1Hz);
    model.begin(ln::ParamId::filt1Hz);
    model.set(ln::ParamId::filt1Hz, 2200.0f);
    model.end(ln::ParamId::filt1Hz);
    model.undo();
    CHECK(model.get(ln::ParamId::filt1Hz) == Catch::Approx(f0).margin(5.0f));
    CHECK(proc.printStore.generation() == 3);
    CHECK(proc.printStore.canStepBack());

    // setStateInformation must invalidate any previously rendered Resampler bounce
    juce::MemoryBlock stateBlob;
    proc.getStateInformation(stateBlob);
    model.resample();
    for (int i = 0; i < 200 && proc.resampler.state() == ln::ui::ResampleState::rendering; ++i)
        juce::Thread::sleep(10);
    REQUIRE(proc.resampler.state() == ln::ui::ResampleState::ready);
    CHECK(proc.resampler.file().deleteFile());
    proc.setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));
    CHECK(proc.resampler.state() == ln::ui::ResampleState::idle);

    // Corrupt WAV header (non-audio garbage) must be rejected cleanly without disturbing active print
    juce::TemporaryFile badWav(".wav");
    badWav.getFile().replaceWithData("RIFF\x24\x00\x00\x00WAVEfmt \x10\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00",
                                     32);
    CHECK_FALSE(proc.printStore.loadAudioFile(badWav.getFile(), 48000.0).empty());

    // Illegal punctuation-only preset names must fail safely without writing ".json"
    CHECK(proc.presets.save("////").status == hba::host::PresetSaveStatus::unusableName);
    CHECK(proc.presets.save("   ").status == hba::host::PresetSaveStatus::emptyName);
}

// The bounce worker (shared hba::host::OfflineWavWorker) is destroyed with the processor. A render still
// running then is told to stop and waited for: never killed, since a killed thread can hold the allocator's
// lock.
TEST_CASE("Destroying a bounce worker waits for its render instead of killing it", "[plugin][export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    enum class State { idle, rendering, ready, failed };
    std::atomic<bool> started{false}, finished{false};
    {
        hba::host::OfflineWavWorker<int, State> worker(
            "Subprint stop test", [&](int, const hba::host::RenderCancel& cancel) {
                started.store(true);
                for (int i = 0; i < 250; ++i)
                    juce::Thread::sleep(10); // 2.5 s of work that ignores `cancel`
                finished.store(cancel.requested());
                return std::vector<float>{};
            });
        juce::TemporaryFile target(".wav");
        REQUIRE(worker.start(0, target.getFile(), 48000));
        for (int i = 0; i < 500 && !started.load(); ++i)
            juce::Thread::sleep(2);
        REQUIRE(started.load());
    }
    CHECK(finished.load());
}

TEST_CASE("A resampled file is as long as its bars and ends at zero, whatever the preset", "[plugin][export]") {
    ln::PluginProcessor proc;
    const auto& presets = proc.presets.all();
    float loudest = 0.0f;
    int ending = 0;
    for (std::size_t i = 0; i < presets.size(); i += 7) {
        const auto& preset = presets[i];
        CAPTURE(preset.name);
        ln::ExportRequest request;
        request.params = preset.params;
        request.routes = preset.routes;
        request.curves = preset.curves;
        request.sampleRate = 44100.0;
        request.bars = 1;
        const auto audio = ln::renderResample(request);
        REQUIRE(audio.size() == 2 * static_cast<std::size_t>(std::lround(240.0 / request.bpm * request.sampleRate)));
        const float last = std::max(std::abs(audio.back()), std::abs(audio[audio.size() - 2]));
        loudest = std::max(loudest, last);
        ending += last != 0.0f;

        // Up to the fade it is the note as every other render has it.
        std::vector<float> left, right;
        REQUIRE(ln::Engine::renderOffline(request.params, request.routes, request.curves, request.sampleRate,
                                          request.bpm, request.note, request.bars, nullptr, left, right));
        const std::size_t kept = left.size() - 442;
        float off = 0.0f;
        for (std::size_t s = 0; s < kept; ++s)
            off = std::max({off, std::abs(audio[2 * s] - left[s]), std::abs(audio[2 * s + 1] - right[s])});
        CHECK(off == 0.0f);
    }
    CAPTURE(ending, loudest);
    CHECK(ending == 0);
}

TEST_CASE("A resampled file of an earlier Route Depth is not dragged out", "[plugin][export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    ln::PluginModel model(proc);
    model.set(ln::ParamId::printBars, 0.0f);
    const ln::ModRoute route{ln::ModSource::macro1, *ln::modDestFor(ln::ParamId::filt1Hz), 0.25f, {}};
    model.setModRoute(0, route);
    proc.midiLearn().depths.assign(0, hba::core::depthTarget(0, route), "Macro 1 to Cutoff", 0.25f);
    REQUIRE(proc.printStore.waitForIdle(20000));
    model.resample();
    REQUIRE(
        hba::host::runMessageThreadUntil([&] { return model.resampleState() == ln::ui::ResampleState::ready; }, 20.0));
    const auto file = proc.resampler.file();
    model.refreshVisuals();
    CHECK(model.resampleState() == ln::ui::ResampleState::ready);
    hba::host::setParameter(proc, hba::host::depthId(0), -0.5f);
    CHECK(goesStale(model));
    file.deleteFile();
}

TEST_CASE("A resampled file of an earlier tempo or sample rate is not dragged out", "[plugin][export]") {
    struct Host final : juce::AudioPlayHead {
        double bpm = 172.0;
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setBpm(bpm);
            info.setPpqPosition(0.0);
            return info;
        }
    } host;
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.setPlayHead(&host);
    double rate = 48000.0;
    proc.prepareToPlay(rate, 512);
    ln::PluginModel model(proc);
    model.set(ln::ParamId::printBars, 0.0f);
    REQUIRE(proc.printStore.waitForIdle(20000));
    const auto play = [&] {
        juce::AudioBuffer<float> audio(2, 512);
        juce::MidiBuffer midi;
        proc.processBlock(audio, midi);
        model.refreshVisuals();
    };
    // The file made now, one bar long at the host's tempo and rate.
    const auto offered = [&] {
        CHECK(goesStale(model));
        model.resample();
        REQUIRE(hba::host::runMessageThreadUntil([&] { return model.resampleState() == ln::ui::ResampleState::ready; },
                                                 20.0));
        const auto file = proc.resampler.file();
        const auto wav = hba::core::readWav(file.getFullPathName().toStdString());
        file.deleteFile();
        REQUIRE(wav);
        const double seconds = 240.0 / std::min(host.bpm, ln::kMaxBpm);
        CHECK(std::abs(static_cast<double>(wav->interleaved.size() / 2) - seconds * rate) <= 1.0);
        // The host plays on, and starts again at the same rate: the file is still this sound.
        play();
        proc.prepareToPlay(rate, 512);
        play();
        CHECK(staysOffered(model));
    };
    play();
    offered();
    host.bpm = 140.0;
    play();
    offered();
    rate = 96000.0;
    proc.prepareToPlay(rate, 512);
    play();
    offered();
    // Both past the fastest tempo a file is made at, so they make the same file.
    host.bpm = 500.0;
    play();
    offered();
    host.bpm = 600.0;
    play();
    CHECK(staysOffered(model));
}

TEST_CASE("Automation never cancels a bounce; a change that holds makes it stale", "[plugin][export]") {
    using ln::ui::ResampleState;
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    ln::PluginModel model(proc);
    model.set(ln::ParamId::printBars, 0.0f);
    const ln::ModRoute route{ln::ModSource::macro1, *ln::modDestFor(ln::ParamId::filt1Hz), 0.25f, {}};
    model.setModRoute(0, route);
    proc.midiLearn().depths.assign(0, hba::core::depthTarget(0, route), "Macro 1 to Cutoff", 0.25f);
    REQUIRE(proc.printStore.waitForIdle(20000));
    // One of the sound's own parameters and a Route Depth, each automated every frame while the file renders.
    for (const auto& lane : {juce::String("macro8"), hba::host::depthId(0)}) {
        CAPTURE(lane.toStdString());
        float moving = 0.3f;
        const auto frame = [&] {
            moving = moving < 0.6f ? moving + 0.002f : 0.3f;
            hba::host::setParameter(proc, lane, moving);
            model.refreshVisuals();
        };
        model.resample();
        REQUIRE(hba::host::runMessageThreadUntil(
            [&] {
                frame();
                return model.resampleState() != ResampleState::rendering;
            },
            20.0));
        CHECK(model.resampleState() == ResampleState::ready);
        const auto file = proc.resampler.file();
        // Once it holds still, what was rendered is not what is set.
        CHECK(goesStale(model));
        file.deleteFile();
    }
}

TEST_CASE("Dragging a resampled file that is gone bounces it again", "[plugin][export]") {
    using ln::ui::ResampleState;
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    ln::PluginModel model(proc);
    model.set(ln::ParamId::printBars, 0.0f);
    REQUIRE(proc.printStore.waitForIdle(20000));
    const auto rendered = [&] {
        return hba::host::runMessageThreadUntil([&] { return model.resampleState() == ResampleState::ready; }, 20.0);
    };
    model.resample();
    REQUIRE(rendered());
    REQUIRE(proc.resampler.file().deleteFile());
    {
        const hba::host::PendingWav pending(proc.resampler);
        model.dragResampledFile();
        CHECK(model.resampleState() == ResampleState::rendering);
    }
    REQUIRE(rendered());
    CHECK(proc.resampler.file().deleteFile());
}

TEST_CASE("A bounce keeps the note it was made from while others play, and the next one is of the note played last",
          "[plugin][export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    ln::PluginModel model(proc);
    model.set(ln::ParamId::printBars, 0.0f);
    REQUIRE(proc.printStore.waitForIdle(20000));
    const auto play = [&](int note) {
        for (const auto& message : {juce::MidiMessage::noteOn(1, note, 0.95f), juce::MidiMessage::noteOff(1, note)}) {
            juce::AudioBuffer<float> audio(2, 512);
            juce::MidiBuffer midi;
            midi.addEvent(message, 0);
            proc.processBlock(audio, midi);
            model.refreshVisuals();
        }
    };
    // A bassline goes on under the render and after it, as a playing track does.
    const auto bounceWhilePlaying = [&](int note) {
        play(note);
        const int sounding = ln::soundingMidiFor(note, proc.currentParams());
        {
            const hba::host::PendingWav pending(proc.resampler);
            model.resample();
            REQUIRE(model.resampleState() == ln::ui::ResampleState::rendering);
        }
        REQUIRE(hba::host::runMessageThreadUntil(
            [&] {
                play(43);
                play(36);
                REQUIRE(model.resampleState() != ln::ui::ResampleState::idle);
                return model.resampleState() == ln::ui::ResampleState::ready;
            },
            20.0));
        play(43);
        CHECK(model.resampleState() == ln::ui::ResampleState::ready);
        CHECK(model.resampleNote() == sounding);
        const auto file = proc.resampler.file();
        CHECK(file.getFileName().contains(juce::String(hba::core::midiNoteName(sounding, true))));
        return file;
    };
    const auto first = bounceWhilePlaying(40);
    const auto second = bounceWhilePlaying(45);
    CHECK(second != first);
    // The note on offer, played again harder, bent or not, is the file already there.
    play(45);
    model.resample();
    CHECK(model.resampleState() == ln::ui::ResampleState::ready);
    CHECK(proc.resampler.file() == second);
    first.deleteFile();
    second.deleteFile();
}

TEST_CASE("A resampled file plays the mod wheel where the player has it", "[plugin][export]") {
    using P = ln::ParamId;
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    ln::PluginModel model(proc);
    model.set(P::printBars, 0.0f);
    for (int slot = 0; slot < ln::kModSlotCount; ++slot)
        model.setModRoute(slot, {});
    const auto cutoff = *ln::modDestFor(P::filt1Hz);
    model.setModRoute(0, {ln::ModSource::wheel, cutoff, 0.5f, {}});
    REQUIRE(proc.printStore.waitForIdle(20000));
    const auto wheel = [&](int value) {
        juce::AudioBuffer<float> audio(2, 512);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, value), 0);
        proc.processBlock(audio, midi);
        model.refreshVisuals();
    };
    juce::Array<juce::File> files;
    const auto resample = [&] {
        proc.resampler.invalidate();
        model.resample();
        REQUIRE(hba::host::runMessageThreadUntil([&] { return model.resampleState() == ln::ui::ResampleState::ready; },
                                                 20.0));
        const auto file = proc.resampler.file();
        files.add(file);
        const auto wav = hba::core::readWav(file.getFullPathName().toStdString());
        REQUIRE(wav);
        return wav->interleaved;
    };
    wheel(0);
    const auto atRest = resample();
    model.refreshVisuals();
    REQUIRE(model.resampleState() == ln::ui::ResampleState::ready);
    wheel(127);
    CHECK(goesStale(model));
    const auto routed = resample();
    CHECK(bool(routed != atRest));
    {
        // The same note and print from an engine whose wheel is up, lined up by its latency.
        const auto performance = proc.lastPerformance();
        ln::Engine live;
        live.prepare(48000.0, 512, 8);
        live.setModCurves(proc.curves.all());
        live.setRoutes(proc.routes());
        if (const auto print = proc.printStore.playing())
            live.publishPrint(*print);
        live.setModWheel(1.0f);
        live.noteOn(performance.note, 0.95f);
        std::vector<float> l(32 * 512), r(32 * 512);
        for (std::size_t at = 0; at < l.size(); at += 512)
            live.process(proc.currentParams(),
                         {performance.bpm, static_cast<double>(at) * performance.bpm / (60.0 * 48000.0), true},
                         l.data() + at, r.data() + at, 512);
        const auto latency = static_cast<std::size_t>(live.latencySamples());
        float off = 0.0f;
        for (std::size_t i = 0; i + latency < l.size(); ++i)
            off = std::max(off, std::abs(routed[2 * i] - l[i + latency]));
        CHECK(off < 1.0e-6f);
    }
    wheel(0);
    CHECK(bool(resample() == atRest));

    // With no route from the wheel, it plays Macro 1.
    model.setModRoute(0, {ln::macroSource(0), cutoff, 0.5f, {}});
    model.set(ln::macroParam(0), 0.0f);
    wheel(127);
    const auto wheelUp = resample();
    CHECK(bool(wheelUp != atRest));
    wheel(0);
    model.set(ln::macroParam(0), 1.0f);
    CHECK(bool(resample() == wheelUp));
    for (const auto& file : files)
        file.deleteFile();
}

// The kit's note for a frequency (Subprint's editor links the kit) is note_name.h's: every MIDI note reads
// as before, and below MIDI 0 the octave floors (MIDI -1 reads "B-2").
TEST_CASE("The kit names a frequency's note as note_name.h does, below MIDI 0 too", "[plugin][ui]") {
    for (int midi = -24; midi <= 127; ++midi) {
        INFO("midi " << midi);
        CHECK(hba::kit::noteName(static_cast<float>(hba::dsp::midiToHz(midi))) == hba::core::midiNoteName(midi));
    }
    CHECK(hba::kit::noteName(static_cast<float>(hba::dsp::midiToHz(0))) == "C-1");
    CHECK(hba::kit::noteName(static_cast<float>(hba::dsp::midiToHz(-1))) == "B-2");
    CHECK(hba::kit::noteName(440.0f) == "A4");
    CHECK(hba::kit::noteName(1.0f).empty());
}

TEST_CASE("The About page's logotype aspect is the logotype file's viewBox", "[plugin][ui]") {
    const std::string svg(reinterpret_cast<const char*>(ln::ui::brand::subprint_logotype_on_dark_svg.data),
                          static_cast<std::size_t>(ln::ui::brand::subprint_logotype_on_dark_svg.size));
    const auto viewBox =
        "viewBox=\"0 0 " + std::to_string(ln::kLogotypeWidth) + " " + std::to_string(ln::kLogotypeHeight) + "\"";
    CHECK(svg.find(viewBox) != std::string::npos);
}

namespace {
void setReal(ln::PluginProcessor& proc, const char* key, float value) {
    auto* param = proc.state.getParameter(key);
    REQUIRE(param != nullptr);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

struct TailRun {
    double reported = 0.0;
    double measured = 0.0;
    float held = 0.0f;
};

// Holds a note, lets it go, and renders until a second past the tail the processor reports: `measured` is how
// long after the note-off the output last stood above -90 dBFS.
TailRun measureTail(ln::PluginProcessor& proc, int rate, int block) {
    juce::AudioBuffer<float> audio(2, block);
    juce::MidiBuffer midi;
    TailRun run;
    midi.addEvent(juce::MidiMessage::noteOn(1, 29, 0.92f), 0);
    for (int i = 0; i < 40; ++i) {
        audio.clear();
        proc.processBlock(audio, midi);
        midi.clear();
        run.held = std::max(run.held, audio.getMagnitude(0, block));
    }
    run.reported = proc.getTailLengthSeconds();
    REQUIRE(std::isfinite(run.reported));
    REQUIRE(run.reported < 60.0);
    const auto floor = static_cast<float>(std::pow(10.0, -90.0 / 20.0));
    const auto end = static_cast<long long>(std::ceil((run.reported + 1.0) * rate));
    long long last = -1;
    midi.addEvent(juce::MidiMessage::noteOff(1, 29), 0);
    for (long long start = 0; start < end; start += block) {
        audio.clear();
        proc.processBlock(audio, midi);
        midi.clear();
        for (int ch = 0; ch < audio.getNumChannels(); ++ch) {
            const float* p = audio.getReadPointer(ch);
            for (int i = 0; i < block; ++i) {
                if (std::abs(p[i]) > floor)
                    last = std::max(last, start + i);
            }
        }
    }
    run.measured = static_cast<double>(last + 1) / rate;
    return run;
}

ln::ModRoute releaseRoute(float amount) {
    return {ln::ModSource::macro1, *ln::modDestFor(ln::ParamId::release), amount};
}
} // namespace

TEST_CASE("Subprint rings out inside the tail it reports", "[plugin][tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int rate = 22050, block = 256;
    ln::PluginProcessor proc;
    setReal(proc, "quality", 0.0f);
    proc.setRateAndBufferSizeDetails(rate, block);
    proc.prepareToPlay(rate, block);
    proc.setRoutes(ln::ModRoutes{});
    setReal(proc, "release", 300.0f);

    SECTION("Mono, a 300 ms release") {
        setReal(proc, "playMode", 0.0f);
        const TailRun run = measureTail(proc, rate, block);
        INFO("Mono, 300 ms release: rang " << run.measured << " s after the note-off, reported " << run.reported
                                           << " s; Engine::tailSeconds must cover the release and the latency");
        REQUIRE(run.held > 0.01f);
        CHECK(run.measured > 0.3);
        CHECK(run.measured <= run.reported);
    }

    SECTION("Poly 4, the release a macro lengthens, the macro all the way up") {
        setReal(proc, "playMode", 2.0f);
        setReal(proc, "macro1", 1.0f);
        ln::ModRoutes routes{};
        routes[0] = releaseRoute(1.0f);
        proc.setRoutes(routes);
        const TailRun run = measureTail(proc, rate, block);
        INFO("Poly 4, routed release: rang " << run.measured << " s after the note-off, reported " << run.reported
                                             << " s; Engine::tailSeconds must cover the routed release and Poly 4's "
                                                "ringing filters");
        REQUIRE(run.held > 0.01f);
        CHECK(run.measured > 1.0);
        CHECK(run.measured <= run.reported);
    }
}

TEST_CASE("Subprint's reported tail follows Release as far as its routes can move it", "[plugin][tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    setReal(proc, "playMode", 0.0f);
    proc.setRoutes(ln::ModRoutes{});
    const double freeAt = -std::log(1.0e-5);
    const double latency = static_cast<double>(proc.getLatencySamples()) / 48000.0;
    INFO("Engine::tailSeconds must read Release at its routes' highest: a one-pole of that time constant, freed "
         "100 dB down");

    setReal(proc, "release", 300.0f);
    const double release = static_cast<double>(proc.currentParams()[ln::ParamId::release]) * 0.001;
    CHECK(proc.getTailLengthSeconds() == Catch::Approx(release * freeAt + latency).epsilon(1e-9));

    // A macro only rises from rest, so a negative amount never lengthens the tail; a full one adds its reach.
    ln::ModRoutes routes{};
    routes[0] = releaseRoute(-1.0f);
    proc.setRoutes(routes);
    CHECK(proc.getTailLengthSeconds() == Catch::Approx(release * freeAt + latency).epsilon(1e-9));
    routes[0] = releaseRoute(1.0f);
    proc.setRoutes(routes);
    const double reach = ln::modDestInfo(*ln::modDestFor(ln::ParamId::release)).reach * 0.001;
    CHECK(proc.getTailLengthSeconds() == Catch::Approx((release + reach) * freeAt + latency).epsilon(1e-9));

    // At the longest Release a route holds it at the top of its range.
    setReal(proc, "release", 2500.0f);
    const double longest = static_cast<double>(ln::spec(ln::ParamId::release).max) * 0.001;
    CHECK(proc.getTailLengthSeconds() == Catch::Approx(longest * freeAt + latency).epsilon(1e-9));
}

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one",
          "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<ln::PluginProcessor>();
    const auto keyOf = [](const auto& p) { return p.category + "/" + p.name; };
    const auto& shipped = proc->presets.all();
    for (const auto& renamed : ln::kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.is; }));
        CHECK(std::ranges::none_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.was; }));
    }
    for (const auto& renamed : ln::kRenamedPresets) {
        INFO(renamed.was);
        juce::MemoryBlock saved;
        {
            const auto saving = std::make_unique<ln::PluginProcessor>();
            saving->presets.setCurrentName(std::string(renamed.was));
            saving->getStateInformation(saved);
        }
        const auto restored = std::make_unique<ln::PluginProcessor>();
        restored->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(restored->presets.currentName() == renamed.is);
        const int index = restored->presets.currentIndex();
        REQUIRE(index >= 0);
        const auto& preset = shipped[static_cast<std::size_t>(index)];
        CHECK(preset.name == renamed.is);
        // A star on it by its old name, in whichever category it shipped, follows it.
        const std::string was = "/" + std::string(renamed.was);
        const std::string is = preset.category + "/" + std::string(renamed.is);
        CHECK(std::ranges::any_of(ln::kRenamedFavourites,
                                  [&](const auto& r) { return r.was.ends_with(was) && r.is == is; }));
    }
}

TEST_CASE("Subprint bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // One voice on the note, filters open, nothing moving it or spreading it, driven hard: what is off its
    // harmonics is folding.
    hba::host::BounceSetup setup;
    setup.note = 84; // the highest Subprint sounds
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        // The opening preset's print would be ready for a bounce, which waits for it, and maybe not for the live take.
        dynamic_cast<ln::PluginProcessor&>(p).printStore.clear();
        for (const auto* id : {"unison", "detune", "motion", "subLevel", "disperse", "density", "width", "mod1On",
                               "mod2On", "mod3On", "mod4On", "mod5On", "mod6On"})
            setParameter(p, id, 0.0f);
        setParameter(p, "filt1Hz", 18000.0f);
        setParameter(p, "filt2Hz", 16000.0f);
        setParameter(p, "drive", 1.0f);
    };
    const double f0 = 440.0 * std::pow(2.0, (setup.note - 69) / 12.0);
    const auto make = [] { return std::make_unique<ln::PluginProcessor>(); };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, f0);
    INFO("folded partials: live 2x " << found.liveFoldDb << " dB, bounced 8x " << found.bounceFoldDb << " dB");
    CHECK(found.finite);
    CHECK(found.liveUntouched);
    CHECK(found.asLiveBouncesLive);
    CHECK(found.bounceIsThatStep);
    CHECK(found.switchesBack);
    CHECK(found.bounceFoldDb < found.liveFoldDb - 10.0);

    const auto session = hba::host::checkRenderQualitySession(make, 2);
    CHECK(session.restored == 2);
    CHECK(session.oldSession == hba::core::kRenderAsLive);
}

namespace {
std::vector<std::pair<ln::ParamId, float>> routesFromMod(const ln::ModRoutes& routes, int mod) {
    std::vector<std::pair<ln::ParamId, float>> out;
    for (const auto& route : routes)
        if (route.source == ln::modulatorSource(mod))
            out.emplace_back(ln::ModMatrix::kDests[static_cast<std::size_t>(route.dest)].param, route.amount);
    return out;
}
} // namespace

TEST_CASE("A session Subprint 1 saved plays its four lanes as Mod 1-4 with their targets as routes",
          "[plugin][recall]") {
    using ln::ModField;
    using ln::modParam;
    using ln::ParamId;
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    hba::host::openFixture(proc, hba::host::recallFixture("subprint.vststate"));
    const auto params = proc.currentParams();
    // Its lanes: Filter 1 at 1 bar, Filter 2 at 2 bars, Tone at 1/2 and Strata Pos at 2 bars, the last two off.
    const std::array<int, 4> length{5, 4, 6, 4};
    const std::array<float, 4> on{1.0f, 1.0f, 0.0f, 0.0f};
    const std::array<float, 4> depth{0.38f, 0.46f, 0.30f, 0.45f};
    for (int mod = 0; mod < 4; ++mod) {
        INFO("Mod " << mod + 1);
        const auto at = static_cast<std::size_t>(mod);
        CHECK(params[modParam(mod, ModField::on)] == on[at]);
        CHECK(params.choice(modParam(mod, ModField::rate)) == length[at]);
        CHECK(params[modParam(mod, ModField::depth)] == Catch::Approx(depth[at]));
    }
    CHECK(params[modParam(1, ModField::phase)] == Catch::Approx(90.0f));
    const auto routes = proc.routes();
    using Moves = std::vector<std::pair<ParamId, float>>;
    // Each target moved by its span then over its reach now: three octaves of three, 0.55 of 0.65, half of 0.65.
    CHECK(routesFromMod(routes, 0) == Moves{{ParamId::filt1Hz, 1.0f}});
    CHECK(routesFromMod(routes, 1) == Moves{{ParamId::filt2Hz, 1.0f}});
    CHECK(routesFromMod(routes, 2) == Moves{{ParamId::tone, static_cast<float>(0.55 / 0.65)}});
    CHECK(routesFromMod(routes, 3) == Moves{{ParamId::strataPos, static_cast<float>(0.5 / 0.65)}});
    CHECK(routesFromMod(routes, 4).empty());
    CHECK(routesFromMod(routes, 5).empty());
    CHECK(hba::host::savedParamsStartingWith(proc, "lane").isEmpty());
}

TEST_CASE("A Subprint 1 session saved again by 2.0 to 2.1.3, its lanes kept beside Motion, opens as it was saved",
          "[plugin][recall]") {
    using ln::ModField;
    using ln::modParam;
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto fixture = hba::host::recallFixture("subprint.vststate");
    ln::PluginProcessor first;
    hba::host::openFixture(first, fixture);
    // What the player did with it in 2.x: a route of their own, and Mod 1 deeper than its lane was.
    auto routes = first.routes();
    routes.back() = routes[0];
    routes.back().source = ln::modulatorSource(3);
    routes.back().amount = 0.25f;
    first.setRoutes(routes);
    auto session = hba::host::savedWithLegacyLanes(first, fixture);
    REQUIRE(session->getChildByAttribute("id", "lane1Target") != nullptr);
    session->getChildByAttribute("id", "mod1Depth")->setAttribute("value", 0.11);

    ln::PluginProcessor reopened;
    hba::host::openSession(reopened, *session);
    CHECK(reopened.routes() == routes);
    CHECK(reopened.currentParams()[modParam(0, ModField::depth)] == Catch::Approx(0.11f));
    CHECK(hba::host::savedParamsStartingWith(reopened, "lane").isEmpty());
}

TEST_CASE("A Subprint 1 lane with a negative depth turns its route over, and a triplet rate plays as a triplet feel",
          "[plugin][recall]") {
    using ln::ModField;
    using ln::modParam;
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    auto session = hba::host::fixtureXml(hba::host::recallFixture("subprint.vststate"));
    session->getChildByAttribute("id", "lane1Depth")->setAttribute("value", -0.5);
    session->getChildByAttribute("id", "lane2Rate")->setAttribute("value", 10.0); // 1/16T
    hba::host::openSession(proc, *session);
    const auto params = proc.currentParams();
    CHECK(params[modParam(0, ModField::depth)] == Catch::Approx(0.5f));
    CHECK(routesFromMod(proc.routes(), 0) == std::vector<std::pair<ln::ParamId, float>>{{ln::ParamId::filt1Hz, -1.0f}});
    CHECK(params.choice(modParam(1, ModField::rate)) == 9);
    CHECK(params.choice(modParam(1, ModField::feel)) == 2);
}

TEST_CASE("Subprint MPE switch persists in session state and isolates member channel bends", "[plugin][mpe]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(proc.printStore.waitForIdle(10000));
    CHECK_FALSE(proc.mpe.on());

    proc.mpe.set(true);
    CHECK(proc.mpe.on());

    juce::MemoryBlock blob;
    proc.getStateInformation(blob);

    ln::PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    REQUIRE(restored.printStore.waitForIdle(10000));
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.mpe.on());

    // Process two Poly 4 notes on member channels 2 and 3 with an independent bend on channel 2.
    ln::PluginModel model(restored);
    model.set(ln::ParamId::playMode, static_cast<float>(ln::PlayMode::poly4));
    model.set(ln::ParamId::octave, 2.0f); // 0 oct
    model.set(ln::ParamId::subLevel, 0.0f);
    model.set(ln::ParamId::genMix, 0.0f);
    model.set(ln::ParamId::motion, 0.0f);
    model.set(ln::ParamId::unison, 0.0f);
    model.set(ln::ParamId::detune, 0.0f);
    model.set(ln::ParamId::drive, 0.0f);
    model.set(ln::ParamId::postDrive, 0.0f);
    model.set(ln::ParamId::disperse, 0.0f);
    model.set(ln::ParamId::density, 0.0f);
    model.set(ln::ParamId::filt1Hz, 16000.0f);
    model.set(ln::ParamId::filt1Res, 0.0f);
    model.set(ln::ParamId::filt2Mode, 2.0f); // LP 12
    model.set(ln::ParamId::filt2Hz, 16000.0f);
    model.set(ln::ParamId::filt2Res, 0.0f);
    model.set(ln::ParamId::attack, 2.0f);
    model.set(ln::ParamId::sustain, 1.0f);

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    // Member bend range defaults to 48 st in MPE; bend ch 2 by +2 st (+2/48 of half-range 8192 = +341 -> 8533).
    midi.addEvent(juce::MidiMessage::noteOn(2, 48, 0.9f), 0);
    midi.addEvent(juce::MidiMessage::noteOn(3, 64, 0.9f), 0);
    midi.addEvent(juce::MidiMessage::pitchWheel(2, 8192 + 341), 16);
    buf.clear();
    restored.processBlock(buf, midi);

    std::vector<float> out;
    out.reserve(16384);
    for (int b = 0; b < 64; ++b) {
        buf.clear();
        midi.clear();
        restored.processBlock(buf, midi);
        if (b >= 32) {
            const float* lp = buf.getReadPointer(0);
            out.insert(out.end(), lp, lp + 256);
        }
    }
    const auto dftDb = [&](double hz) {
        double re = 0.0, im = 0.0;
        const std::size_t n = out.size();
        for (std::size_t i = 0; i < n; ++i) {
            const double w =
                0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * static_cast<double>(i) / static_cast<double>(n));
            const double ph = 2.0 * 3.14159265358979323846 * hz * static_cast<double>(i) / 48000.0;
            re += static_cast<double>(out[i]) * w * std::cos(ph);
            im -= static_cast<double>(out[i]) * w * std::sin(ph);
        }
        return 20.0 * std::log10(std::max(2.0 * std::hypot(re, im) / static_cast<double>(n), 1.0e-12));
    };
    const auto midiHz = [](double m) { return 440.0 * std::pow(2.0, (m - 69.0) / 12.0); };
    // Ch 2 bent from MIDI 48 -> 50 while Ch 3 stayed at MIDI 64.
    CHECK(dftDb(midiHz(50.0)) > dftDb(midiHz(48.0)) + 10.0);
    CHECK(dftDb(midiHz(64.0)) > dftDb(midiHz(66.0)) + 10.0);
}

TEST_CASE("MPE sustain and panic belong to the sending member", "[plugin][mpe]") {
    hba::host::test::probeMemberIsolation<ln::PluginProcessor>();
}

TEST_CASE("Subprint's meter falls while the host bypasses it", "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto owned = std::make_unique<ln::PluginProcessor>();
    auto& proc = *owned;
    proc.prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(110)), 0);
    for (int block = 0; block < 32; ++block)
        proc.processBlock(audio, midi);
    ln::ui::Visuals heard;
    proc.analysis.update(heard, 0.0f);
    REQUIRE(heard.peakDbLeft > -40.0f);
    REQUIRE(heard.rms > 0.01f);

    proc.processBlockBypassed(audio, midi);
    ln::ui::Visuals passed;
    proc.analysis.update(passed, 5.0f); // 5 s of the meter's fall, past its floor
    CHECK(passed.peakDbLeft == ln::ui::Visuals{}.peakDbLeft);
    CHECK(passed.peakDbRight == ln::ui::Visuals{}.peakDbRight);
    CHECK(passed.rms == 0.0f);
    CHECK(passed.subPeak == 0.0f);
    CHECK(passed.gainReductionDb == 0.0f);
}

TEST_CASE("Subprint comes back from a bypass where its notes have got to, with none of an old tail",
          "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    enum class Key { letGoBefore, letGoDuring, held };
    for (const Key key : {Key::letGoBefore, Key::letGoDuring, Key::held}) {
        CAPTURE(static_cast<int>(key));
        const auto bypassed = std::make_unique<ln::PluginProcessor>();
        const auto played = std::make_unique<ln::PluginProcessor>();
        for (auto* proc : {bypassed.get(), played.get()}) {
            proc->prepareToPlay(48000.0, 480);
            REQUIRE(proc->printStore.waitForIdle(10000)); // the opening sound's print, or a note changes when it lands
        }
        const int bypassFrom = 51, bypassTo = 251; // blocks of 10 ms: 2 s of bypass
        const int letGo = key == Key::letGoBefore ? 50 : (key == Key::letGoDuring ? 60 : -1);
        float before = 0.0f, after = 0.0f, apart = 0.0f;
        for (int block = 0; block < bypassTo + 10; ++block) {
            juce::AudioBuffer<float> heard(2, 480), expected(2, 480);
            for (auto [proc, audio] : {std::pair{bypassed.get(), &heard}, std::pair{played.get(), &expected}}) {
                juce::MidiBuffer midi;
                if (block == 0)
                    midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(110)), 0);
                if (block == letGo)
                    midi.addEvent(juce::MidiMessage::noteOff(1, 36), 0);
                if (proc == bypassed.get() && block >= bypassFrom && block < bypassTo)
                    proc->processBlockBypassed(*audio, midi);
                else
                    proc->processBlock(*audio, midi);
            }
            if (block < bypassFrom)
                before = std::max(before, heard.getMagnitude(0, 480));
            if (block < bypassTo)
                continue;
            after = std::max(after, heard.getMagnitude(0, 480));
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 480; ++i)
                    apart = std::max(apart, std::abs(heard.getSample(ch, i) - expected.getSample(ch, i)));
        }
        CAPTURE(before, after, apart);
        REQUIRE(before > 0.05f);
        CHECK(apart < 1.0e-5f);
        CHECK((key == Key::held ? after > 0.05f : after < 1.0e-3f * before));
    }
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<ln::PluginProcessor>();
    ln::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setAudition(on); }) == "");
}
