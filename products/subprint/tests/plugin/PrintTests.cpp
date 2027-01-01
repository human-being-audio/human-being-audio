// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The Strata's prints as a chain that opens again: what an edit makes, what the host and Undo see of it, and what a
// session, a preset and an offline render keep.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <hba/core/wav.h>
#include <hba/host/message_thread.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace {
using Id = ln::ParamId;

bool same(const ln::PrintHandle& a, const ln::PrintBuffer& b) {
    return a != nullptr && a->left == b.left && a->right == b.right && a->rootMidiNote == b.rootMidiNote &&
           a->generation == b.generation && a->label == b.label;
}

// A processor over three one-bar prints, each made from a sound of its own.
struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<ln::PluginProcessor> processor = std::make_unique<ln::PluginProcessor>();
    std::unique_ptr<ln::PluginModel> model;
    std::vector<ln::PrintRecipe> made;

    Session() {
        processor->prepareToPlay(48000.0, 256);
        settle();
        model = std::make_unique<ln::PluginModel>(*processor);
        set(Id::printBars, 0.0f);
        set(Id::strataPos, 0.0f);
        print(false, 900.0f);
        print(true, 2400.0f);
        print(true, 5200.0f);
        set(Id::filt1Hz, 700.0f);
        made = processor->printStore.recipes();
        REQUIRE(made.size() == 3);
        processor->history.clearHistory();
    }

    void settle() { REQUIRE(processor->printStore.waitForIdle(20000)); }
    void set(Id id, float value) {
        model->begin(id);
        model->set(id, value);
        model->end(id);
    }
    void print(bool stack, float cutoff) {
        set(Id::filt1Hz, cutoff);
        model->triggerPrint(stack);
        settle();
    }
    const ln::PrintHandle playing() const { return processor->printStore.playing(); }
    juce::MemoryBlock saved() const {
        juce::MemoryBlock blob;
        processor->getStateInformation(blob);
        return blob;
    }
};

// A session with three prints, saved with the second one open.
struct SavedSession {
    Session s;
    juce::MemoryBlock blob;

    SavedSession() {
        s.model->setOpenPrint(3);
        blob = s.saved();
    }
};

// An instance to open a session in, its own opening print made.
std::unique_ptr<ln::PluginProcessor> newInstance() {
    auto processor = std::make_unique<ln::PluginProcessor>();
    processor->prepareToPlay(44100.0, 256);
    REQUIRE(processor->printStore.waitForIdle(10000));
    return processor;
}

juce::ValueTree treeOf(const juce::MemoryBlock& blob) {
    return juce::ValueTree::fromXml(
        *juce::AudioProcessor::getXmlFromBinary(blob.getData(), static_cast<int>(blob.getSize())));
}

void openSession(ln::PluginProcessor& processor, const juce::ValueTree& tree) {
    juce::MemoryBlock blob;
    juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), blob);
    processor.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
}

std::vector<float> play(ln::PluginProcessor& processor, int blocks) {
    std::vector<float> out;
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 31, 0.9f), 0);
    for (int block = 0; block < blocks; ++block) {
        audio.clear();
        processor.processBlock(audio, midi);
        midi.clear();
        for (int channel = 0; channel < 2; ++channel)
            out.insert(out.end(), audio.getReadPointer(channel), audio.getReadPointer(channel) + 256);
    }
    return out;
}
} // namespace

TEST_CASE("Opening a print and closing it changes nothing: no sound, no host parameter, no undo step",
          "[plugin][prints]") {
    Session s;
    const auto before = s.playing();
    const auto live = s.processor->currentParams();
    for (const int generation : {2, 3, 4}) {
        s.model->setOpenPrint(generation);
        REQUIRE(s.model->openPrint() == generation);
        CHECK(s.model->get(Id::filt1Hz) == s.made[static_cast<std::size_t>(generation - 2)].params[Id::filt1Hz]);
        s.model->begin(Id::filt1Hz);
        s.model->end(Id::filt1Hz);
    }
    s.model->setOpenPrint(0);
    CHECK(s.model->printState() == ln::ui::PrintState::ready);
    CHECK(s.playing() == before);
    CHECK(s.processor->currentParams() == live);
    CHECK(s.model->get(Id::filt1Hz) == live[Id::filt1Hz]);
    CHECK_FALSE(s.model->canUndo());
}

TEST_CASE("A print changed inside the chain is the chain made from scratch", "[plugin][prints]") {
    Session s;
    const int generation = GENERATE(2, 3, 4);
    const auto at = static_cast<std::size_t>(generation - 2);
    s.model->setOpenPrint(generation);

    // A drag of many values, a route, a drawn curve and a macro name, as the editor makes them.
    s.model->begin(Id::drive);
    for (int i = 0; i <= 40; ++i)
        s.model->set(Id::drive, 0.9f - 0.01f * static_cast<float>(i));
    s.model->end(Id::drive);
    const ln::ModRoute route{ln::ModSource::mod1, *ln::modDestFor(Id::filt2Hz), 0.4f, {}};
    s.model->beginMatrixEdit();
    s.model->setModRoute(29, route);
    s.model->endMatrixEdit();
    const auto curve = ln::curves::triangle();
    s.model->beginCurveEdit();
    s.model->setModCurve(0, curve);
    s.model->endCurveEdit();
    s.set(Id::mod1Shape, static_cast<float>(ln::ModShape::custom));
    s.model->setMacroName(0, "Growl");
    s.settle();

    auto expected = s.made;
    expected[at].params[Id::drive] = s.model->get(Id::drive);
    expected[at].params[Id::mod1Shape] = static_cast<float>(ln::ModShape::custom);
    expected[at].routes[29] = route;
    expected[at].curves[0] = curve;
    expected[at].macroNames[0] = "Growl";
    CHECK(expected[at].params[Id::drive] == Catch::Approx(0.5f).margin(1.0e-3));
    CHECK(s.processor->printStore.recipes() == expected);
    CHECK(same(s.playing(), ln::Engine::renderPrints(expected)));
    CHECK(s.model->macroName(0) == "Growl");
    s.model->setOpenPrint(0);
    CHECK(s.model->macroName(0) != "Growl");
    CHECK(s.model->modRoute(29) != route);
}

TEST_CASE("An open print never moves the live sound, and automation never moves the print", "[plugin][prints]") {
    Session s;
    s.model->setOpenPrint(3);
    const auto live = s.processor->currentParams();
    s.set(Id::filt1Hz, 3100.0f);
    CHECK(s.processor->currentParams() == live);
    s.settle();
    const auto print = s.playing();

    auto* host = s.processor->state.getParameter("filt1Hz");
    host->setValueNotifyingHost(host->convertTo0to1(1500.0f));
    CHECK(s.model->get(Id::filt1Hz) == Catch::Approx(3100.0f).margin(1.0f));
    CHECK(s.processor->currentParams()[Id::filt1Hz] == Catch::Approx(1500.0f).margin(1.0f));
    // What no print holds is still the live sound's own control.
    s.set(Id::subLevel, 0.31f);
    CHECK(s.processor->currentParams()[Id::subLevel] == Catch::Approx(0.31f).margin(1.0e-3));
    CHECK(s.model->inPlay(static_cast<int>(Id::strataPos)));
    CHECK_FALSE(s.model->inPlay(static_cast<int>(Id::subLevel)));
    CHECK_FALSE(s.model->inPlay(static_cast<int>(Id::detune)));
    s.settle();
    CHECK(s.playing() == print);
    s.model->setOpenPrint(0);
    CHECK(s.model->get(Id::filt1Hz) == Catch::Approx(1500.0f).margin(1.0f));
    CHECK(s.model->inPlay(static_cast<int>(Id::subLevel)));
}

TEST_CASE("A Route Depth the host holds stays the live sound's while a print is open", "[plugin][prints][depth]") {
    Session s;
    const ln::ModRoute route{ln::ModSource::mod1, *ln::modDestFor(Id::filt2Hz), 0.2f, {}};
    s.model->setModRoute(29, route);
    auto& depths = s.processor->midiLearn().depths;
    depths.assign(0, s.model->depthKey(29), "Depth", route.amount);
    depths.move(0, 0.7f);
    depths.finish();
    REQUIRE(s.model->route(29).amount == Catch::Approx(0.7f).margin(1.0e-4));

    // The same route in the print plays at the print's own depth, which an edit there moves.
    s.model->setOpenPrint(3);
    s.model->setModRoute(29, route);
    CHECK(s.model->route(29).amount == Catch::Approx(0.2f).margin(1.0e-4));
    auto deeper = s.model->route(29);
    deeper.amount = 0.4f;
    s.model->setRoute(29, deeper);
    CHECK(s.model->modRoute(29).amount == Catch::Approx(0.4f).margin(1.0e-4));
    CHECK(depths.amount(0) == Catch::Approx(0.7f).margin(1.0e-4));

    s.model->setOpenPrint(0);
    CHECK(s.model->modRoute(29).amount == Catch::Approx(0.2f).margin(1.0e-4));
    CHECK(s.model->route(29).amount == Catch::Approx(0.7f).margin(1.0e-4));
}

TEST_CASE("Undo, Redo and A/B take a print's edits back in the print they were made in", "[plugin][prints][undo]") {
    Session s;
    const auto first = s.playing();
    s.model->setOpenPrint(2);
    s.set(Id::drive, 0.83f);
    s.settle();
    const auto edited = *s.playing();
    REQUIRE_FALSE(same(first, edited));
    s.model->setOpenPrint(0);

    s.model->undo();
    CHECK(s.model->openPrint() == 2);
    CHECK(s.model->get(Id::drive) == s.made[0].params[Id::drive]);
    s.settle();
    CHECK(same(s.playing(), *first));
    CHECK_FALSE(s.model->canUndo());
    s.model->redo();
    s.settle();
    CHECK(same(s.playing(), edited));

    s.model->toggleAB();
    s.model->setOpenPrint(3);
    s.set(Id::drive, 0.12f);
    s.model->toggleAB();
    s.settle();
    CHECK(same(s.playing(), edited));

    // A drag that ends where it began is no step.
    s.model->setOpenPrint(2);
    s.processor->history.clearHistory();
    const float drive = s.model->get(Id::drive);
    s.model->begin(Id::drive);
    s.model->set(Id::drive, 0.2f);
    s.model->set(Id::drive, drive);
    s.model->end(Id::drive);
    CHECK_FALSE(s.model->canUndo());
}

TEST_CASE("A session opens with its last print as saved, and any of its prints opens", "[plugin][prints][recall]") {
    SavedSession saved;
    auto& s = saved.s;
    const auto instance = newInstance();
    auto& restored = *instance;
    restored.setStateInformation(saved.blob.getData(), static_cast<int>(saved.blob.getSize()));
    CHECK(same(restored.printStore.playing(), *s.playing()));
    CHECK(restored.printStore.openGeneration() == 0);
    CHECK(restored.printStore.recipes() == s.made);
    const auto tiles = restored.printStore.tiles(), were = s.processor->printStore.tiles();
    REQUIRE(tiles.size() == 3);
    for (std::size_t i = 0; i < tiles.size(); ++i) {
        CHECK(tiles[i].opens);
        CHECK_FALSE(tiles[i].rendering);
        CHECK(tiles[i].label == were[i].label);
        CHECK(tiles[i].peaks == were[i].peaks);
    }
    ln::PluginModel model(restored);
    model.setOpenPrint(3);
    model.begin(Id::drive);
    model.set(Id::drive, 0.77f);
    model.end(Id::drive);
    REQUIRE(restored.printStore.waitForIdle(20000));
    auto expected = s.made;
    expected[1].params[Id::drive] = model.get(Id::drive);
    CHECK(same(restored.printStore.playing(), ln::Engine::renderPrints(expected)));
}

TEST_CASE("Subprint 2.2 finds a session's print where it reads it, and saving there drops the recipes with it",
          "[plugin][prints][recall]") {
    SavedSession saved;
    auto& s = saved.s;
    auto tree = treeOf(saved.blob);
    const auto asset = tree.getChildWithName("Print");
    REQUIRE(asset.isValid());
    CHECK(static_cast<int>(asset["version"]) == 1);
    CHECK(static_cast<int>(asset["generation"]) == 4);
    CHECK(asset["pcm"].getBinaryData()->getSize() == s.playing()->left.size() * 2 * sizeof(float));
    CHECK_FALSE(tree.getChildWithName("Prints").isValid());
}

TEST_CASE("A session whose recipes cannot be read keeps the print it holds, which stacks but does not open",
          "[plugin][prints][recall]") {
    SavedSession saved;
    auto& s = saved.s;
    for (const int unreadable : {0, 1, 2, 3}) {
        CAPTURE(unreadable);
        const auto instance = newInstance();
        auto& restored = *instance;
        auto tree = treeOf(saved.blob);
        auto made = tree.getChildWithName("Print").getChildWithName("Prints").getChild(1);
        switch (unreadable) {
        case 0:
            made.setProperty("patch", "{\"filt1Hz\": ", nullptr);
            break;
        case 1:
            made.setProperty("patch", "{\"noSuchControl\": 1}", nullptr);
            break;
        case 2:
            made.setProperty("bpm", -3.0, nullptr);
            break;
        default:
            made.getParent().removeChild(made, nullptr);
        }
        openSession(restored, tree);
        CHECK(same(restored.printStore.playing(), *s.playing()));
        REQUIRE(restored.printStore.tiles().size() == 1);
        CHECK_FALSE(restored.printStore.tiles()[0].opens);
        CHECK_FALSE(restored.printStore.open(4));
        restored.triggerPrint(true);
        REQUIRE(restored.printStore.waitForIdle(20000));
        CHECK(restored.printStore.generation() == 5);
        CHECK(restored.printStore.open(5));
    }
}

TEST_CASE("A session saved while its prints were still being made opens with them made", "[plugin][prints][recall]") {
    SavedSession saved;
    auto& s = saved.s;
    const auto instance = newInstance();
    auto& restored = *instance;
    s.processor->printStore.setPrints(s.made);
    s.model->setOpenPrint(2);
    s.set(Id::drive, 0.61f);
    const auto early = treeOf(s.saved());
    s.settle();
    const auto expected = *s.playing();
    openSession(restored, early);
    const auto made = restored.printStore.playing();
    CHECK(same(made, expected));

    juce::MemoryBlock again;
    restored.getStateInformation(again);
    CHECK(treeOf(again).isEquivalentTo(early));
    openSession(restored, early);
    CHECK(restored.printStore.playing() == made); // the same audio, not made a second time

    ln::PluginModel model(restored);
    model.setOpenPrint(4);
    model.begin(Id::drive);
    model.set(Id::drive, 0.33f);
    model.end(Id::drive);
    REQUIRE(restored.printStore.waitForIdle(20000));
    restored.getStateInformation(again);
    CHECK(treeOf(again).getChildWithName("Print").isValid());
}

TEST_CASE("A session keeps an import under the print stacked over it", "[plugin][prints][recall]") {
    SavedSession saved;
    auto& s = saved.s;
    const auto instance = newInstance();
    auto& restored = *instance;
    juce::TemporaryFile wav(".wav");
    std::vector<float> samples(2 * 9600);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = 0.4f * std::sin(0.004f * static_cast<float>(i));
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 2, 48000));
    s.model->setOpenPrint(0);
    REQUIRE(s.model->loadAudioFile(wav.getFile()));
    const auto imported = *s.playing();
    s.model->triggerPrint(true);
    s.settle();
    const auto over = treeOf(s.saved());
    REQUIRE(wav.getFile().deleteFile());
    openSession(restored, over);
    CHECK(same(restored.printStore.playing(), *s.playing()));
    REQUIRE(restored.printStore.tiles().size() == 2);
    CHECK_FALSE(restored.printStore.tiles()[0].opens);
    CHECK(restored.printStore.tiles()[1].opens);
    REQUIRE(restored.printStore.stepBack());
    CHECK(same(restored.printStore.playing(), imported));
}

TEST_CASE("A session whose prints are numbered past what it can hold opens with none", "[plugin][prints][recall]") {
    const SavedSession saved;
    const auto instance = newInstance();
    auto& restored = *instance;
    auto tree = treeOf(saved.blob);
    const auto asset = tree.getChildWithName("Print");
    auto prints = asset.getChildWithName("Prints").createCopy();
    juce::ValueTree base("Generation");
    base.copyPropertiesFrom(asset, nullptr);
    base.setProperty("generation", std::numeric_limits<int>::max() - 1, nullptr);
    prints.removeChild(0, nullptr);
    prints.addChild(base, 0, nullptr);
    tree.removeChild(asset, nullptr);
    tree.appendChild(prints, nullptr);
    openSession(restored, tree);
    CHECK(restored.printStore.tiles().empty());
    CHECK_FALSE(restored.printStore.hasPrint());
}

TEST_CASE("An offline render plays the finished sound whatever was left open", "[plugin][prints]") {
    Session s;
    s.set(Id::genMix, 1.0f);
    s.model->setOpenPrint(2);
    s.model->setPrintSolo(true);
    s.set(Id::drive, 0.91f); // still being made as the render starts
    const auto blob = s.saved();
    ln::PluginProcessor reference;
    reference.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    for (auto* processor : {s.processor.get(), &reference}) {
        processor->setNonRealtime(true);
        processor->prepareToPlay(48000.0, 256);
    }
    CHECK_FALSE(s.model->printSolo());
    CHECK(bool(play(*s.processor, 40) == play(reference, 40)));
}

TEST_CASE("Solo plays the open print alone, at once, over the print it was made from", "[plugin][prints]") {
    Session s;
    const int generation = GENERATE(2, 3);
    CHECK_FALSE(s.model->printSolo());
    s.model->setPrintSolo(true);
    CHECK_FALSE(s.model->printSolo()); // nothing is open
    s.model->setOpenPrint(generation);
    s.model->setPrintSolo(true);
    REQUIRE(s.model->printSolo());
    s.settle();
    s.set(Id::drive, 0.88f);
    s.processor->prepareToPlay(48000.0, 256);
    const auto heard = play(*s.processor, 24);

    const auto kind = generation == 2 ? ln::PrintKind::first : ln::PrintKind::stacked;
    auto recipe = s.made[static_cast<std::size_t>(generation - 2)];
    recipe.params[Id::drive] = s.model->get(Id::drive);
    ln::Engine engine;
    engine.prepare(48000.0, 256,
                   ln::kQualityFactors[static_cast<std::size_t>(s.processor->currentParams().choice(Id::quality))]);
    engine.setModCurves(recipe.curves);
    engine.setRoutes(ln::printedRoutes(recipe.routes));
    if (generation == 3)
        engine.publishPrint(ln::Engine::renderPrint(s.made[0]));
    engine.noteOn(31, juce::MidiMessage::noteOn(1, 31, 0.9f).getFloatVelocity());
    const auto params = ln::soloParams(recipe.params, s.processor->currentParams(), kind);
    std::vector<float> expected, left(256), right(256);
    for (int block = 0; block < 24; ++block) {
        engine.process(params, {}, left.data(), right.data(), 256);
        expected.insert(expected.end(), left.begin(), left.end());
        expected.insert(expected.end(), right.begin(), right.end());
    }
    CHECK(std::ranges::max(heard) > 0.05f);
    CHECK(bool(heard == expected));
    s.model->setOpenPrint(0);
    CHECK_FALSE(s.model->printSolo());

    s.model->setOpenPrint(generation);
    s.model->setPrintSolo(true);
    s.model = nullptr;
    CHECK_FALSE(s.processor->printStore.isSolo());
}

TEST_CASE("A resampled file plays the patch's own mod wheel while a print is on Solo", "[plugin][prints][export]") {
    Session s;
    const bool printRouted = GENERATE(false, true);
    CAPTURE(printRouted);
    const auto route = [&](bool wheel) {
        for (int slot = 0; slot < ln::kModSlotCount; ++slot)
            s.model->setModRoute(slot, {});
        s.model->setModRoute(1, {ln::ModSource::macro1, *ln::modDestFor(Id::drive), 0.6f, {}});
        if (wheel)
            s.model->setModRoute(0, {ln::ModSource::wheel, *ln::modDestFor(Id::filt1Hz), 0.5f, {}});
    };
    s.set(Id::macro1, 0.0f);
    route(printRouted);
    s.print(false, 900.0f);
    route(!printRouted);

    const auto resampled = [&](bool solo, int wheel) {
        s.model->setOpenPrint(solo ? 2 : 0);
        s.model->setPrintSolo(solo);
        REQUIRE(s.model->printSolo() == solo);
        s.settle();
        juce::AudioBuffer<float> audio(2, 256);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, wheel), 0);
        s.processor->processBlock(audio, midi);
        s.processor->resampler.invalidate();
        s.model->resample();
        REQUIRE(hba::host::runMessageThreadUntil(
            [&] { return s.model->resampleState() == ln::ui::ResampleState::ready; }, 20.0));
        s.model->refreshVisuals();
        CHECK(s.model->resampleState() == ln::ui::ResampleState::ready);
        const auto file = s.processor->resampler.file();
        const auto wav = hba::core::readWav(file.getFullPathName().toStdString());
        file.deleteFile();
        REQUIRE(wav);
        return wav->interleaved;
    };
    const auto patch = resampled(false, 127);
    CHECK(bool(patch != resampled(false, 0)));
    CHECK(bool(resampled(true, 127) == patch));
}

TEST_CASE("A preset keeps its prints, and the factory presets are saved as they were", "[plugin][prints][presets]") {
    Session s;
    SECTION("prints of their own") {
        s.model->setOpenPrint(2); // a preset is the live sound whatever is open
        auto preset = ln::PresetTraits::capture(
            {s.processor->state, s.processor->curves, s.processor->matrix, {}, [&](ln::Preset& p) {
                 ln::keepPrints(p, s.processor->printStore.recipes());
             }});
        CHECK(preset.params[Id::filt1Hz] == Catch::Approx(700.0f).margin(0.5f));
        REQUIRE(preset.prints.size() == 3);
        std::string error;
        const auto read = ln::parsePreset(ln::serialisePreset(preset), &error);
        INFO(error);
        REQUIRE(read);
        const auto last = ln::Engine::renderPrints(ln::printRecipes(*read, 48000.0, s.made[0].bpm));
        CHECK(same(s.playing(), last));
    }
    SECTION("prints that differ from its own sound only in a macro's name") {
        ln::Preset preset;
        preset.autoPrint = true;
        auto prints = ln::printRecipes(preset, 48000.0, 172.0);
        prints.front().macroNames[0] = "Growl";
        ln::keepPrints(preset, prints);
        const auto read = ln::parsePreset(ln::serialisePreset(preset));
        REQUIRE(read);
        REQUIRE(read->prints.size() == 1);
        CHECK(read->prints.front().macroNames[0] == "Growl");
    }
    SECTION("prints the preset's own sound makes") {
        const auto& all = s.processor->presets.all();
        for (int i = 0; i < static_cast<int>(all.size()); i += 3) {
            const auto& factory = all[static_cast<std::size_t>(i)];
            auto preset = factory;
            ln::keepPrints(preset, ln::printRecipes(factory, 44100.0, 140.0));
            INFO(factory.name);
            CHECK(ln::serialisePreset(preset) == ln::serialisePreset(factory));
        }
    }
}

TEST_CASE("A bounce waits for the print being edited", "[plugin][prints][export]") {
    Session s;
    s.model->setOpenPrint(2);
    s.set(Id::filt1Hz, 3100.0f);
    REQUIRE(s.model->printState() == ln::ui::PrintState::printing);
    s.model->resample();
    CHECK(s.model->resampleState() == ln::ui::ResampleState::idle);
    s.settle();
    s.model->resample();
    CHECK(s.model->resampleState() != ln::ui::ResampleState::idle);
}

TEST_CASE("Mutate varies the open print and leaves the live sound", "[plugin][prints][mutate]") {
    Session s;
    s.model->setOpenPrint(2);
    const auto live = s.processor->currentParams();
    REQUIRE(s.model->mutate(7u));
    CHECK(s.processor->currentParams() == live);
    const auto now = s.processor->printStore.recipes();
    CHECK(now[0] != s.made[0]);
    for (std::size_t i = 0; i < ln::kParams.size(); ++i)
        if (!ln::printHears(static_cast<Id>(i), ln::PrintKind::first))
            CHECK(now[0].params.values[i] == s.made[0].params.values[i]);
    s.model->undo();
    CHECK(s.processor->printStore.recipes() == s.made);
}

TEST_CASE("An open print's picture is that print's settings over the wave it reads", "[plugin][prints]") {
    Session s;
    s.model->setOpenPrint(3);
    s.set(Id::strataPos, 0.5f);
    s.set(Id::strataSpan, 0.4f);
    s.settle();
    s.model->refreshVisuals();
    const auto& v = s.model->visuals();
    const auto& tiles = s.model->prints();
    REQUIRE(tiles.size() == 3);
    CHECK(s.model->printPeaks() == tiles[0].peaks);
    CHECK(s.model->printLabel() == tiles[0].label);
    CHECK(v.loopStartNorm == Catch::Approx(0.3f).margin(1e-4));
    CHECK(v.loopEndNorm == Catch::Approx(0.7f).margin(1e-4));
    CHECK(v.mod.effective[static_cast<std::size_t>(Id::filt1Hz)] == Catch::Approx(2400.0f));

    s.model->setOpenPrint(2); // made from the oscillators: the wave is its own
    s.model->refreshVisuals();
    CHECK(s.model->printPeaks() == s.model->prints()[0].peaks);
    CHECK(s.model->visuals().mod.effective[static_cast<std::size_t>(Id::filt1Hz)] == Catch::Approx(900.0f));
    CHECK_FALSE(s.model->inPlay(static_cast<int>(Id::strataPos)));
    s.model->setOpenPrint(0);
    CHECK(s.model->printPeaks() == s.model->prints()[2].peaks);
}

TEST_CASE("Prints asked for faster than they are made are all made, in order", "[plugin][prints]") {
    Session s;
    for (int i = 0; i < 4; ++i)
        s.model->triggerPrint(i > 0);
    s.settle();
    const auto recipes = s.processor->printStore.recipes();
    REQUIRE(recipes.size() == 4);
    CHECK(same(s.playing(), ln::Engine::renderPrints(recipes)));

    s.processor->printStore.setPrints(std::vector(static_cast<std::size_t>(ln::kMaxPresetPrints), recipes[0]));
    CHECK_FALSE(s.model->canStackPrint());
    s.model->triggerPrint(true);
    CHECK(s.model->prints().size() == static_cast<std::size_t>(ln::kMaxPresetPrints));
    s.model->clearPrint();
    s.settle();
    CHECK_FALSE(s.processor->printStore.hasPrint());
}

TEST_CASE("A failed print keeps the last good sound and the worker accepts a retry", "[plugin][prints]") {
    std::atomic<int> attempts{0};
    ln::PrintStore store([&](const ln::PrintStore::Playing&) {
        if (++attempts == 2)
            throw std::bad_alloc{};
    });
    ln::PrintRecipe recipe;
    recipe.bpm = 300.0;
    recipe.params[Id::printBars] = 0.0f;
    store.print(recipe, false);
    REQUIRE(store.waitForIdle(5000));
    const auto first = store.playing();
    REQUIRE(first);
    recipe.params[Id::drive] = 0.9f;
    store.print(recipe, false);
    REQUIRE(store.waitForIdle(5000));
    CHECK(store.state() == ln::ui::PrintState::failed);
    CHECK(store.playing() == first);
    REQUIRE(store.tiles().size() == 1);
    CHECK_FALSE(store.tiles().front().rendering);
    CHECK(attempts.load() == 2);

    store.print(recipe, false);
    REQUIRE(store.waitForIdle(5000));
    CHECK(store.state() == ln::ui::PrintState::ready);
    CHECK(store.playing() != first);
    CHECK(attempts.load() == 3);
}

TEST_CASE("Sounds past what Undo keeps are made again, the same", "[plugin][prints]") {
    std::vector<ln::PrintStore::Playing> played;
    ln::PrintStore store([&](const ln::PrintStore::Playing& playing) { played.push_back(playing); }, 1);
    ln::PrintRecipe recipe;
    recipe.bpm = 300.0;
    recipe.params[Id::printBars] = 0.0f;
    store.print(recipe, false);
    REQUIRE(store.waitForIdle(20000));
    const auto before = store.snapshot();
    const auto first = *store.playing();
    for (const float drive : {0.2f, 0.9f}) {
        recipe.params[Id::drive] = drive;
        store.print(recipe, false);
        REQUIRE(store.waitForIdle(20000));
    }
    CHECK_FALSE(same(store.playing(), first));
    store.restore(before);
    CHECK(store.state() == ln::ui::PrintState::printing);
    REQUIRE(store.waitForIdle(20000));
    CHECK(same(store.playing(), first));
    CHECK(played.size() == 4);
}

TEST_CASE("A print made again counts once towards what Undo keeps", "[plugin][prints]") {
    ln::PrintRecipe recipe;
    recipe.bpm = 300.0;
    recipe.params[Id::printBars] = 0.0f;
    const auto print = ln::Engine::renderPrint(recipe, nullptr);
    std::size_t samples = print.left.size() + print.right.size();
    for (std::size_t level = 0; level < print.mipLeft.size(); ++level)
        samples += print.mipLeft[level].size() + print.mipRight[level].size();

    ln::PrintStore store([](const ln::PrintStore::Playing&) {}, 3 * samples * sizeof(float));
    std::vector<ln::PrintStore::Snapshot> made;
    for (const float drive : {0.1f, 0.3f, 0.5f, 0.7f}) {
        recipe.params[Id::drive] = drive;
        store.print(recipe, false);
        REQUIRE(store.waitForIdle(20000));
        made.push_back(store.snapshot());
    }
    store.restore(made[0]);
    REQUIRE(store.state() == ln::ui::PrintState::printing); // the oldest of four, and three fit
    REQUIRE(store.waitForIdle(20000));
    store.restore(made[2]);
    CHECK(store.state() == ln::ui::PrintState::ready);
}
