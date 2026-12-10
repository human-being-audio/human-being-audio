// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <hba/host/editor_scale.h>
#include <memory>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/core/wav.h>
#include <hba/host/effect_bus_probe.h>

#include <juce_events/juce_events.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <vector>

using namespace cn;

TEST_CASE("JUCE host parameter contract: <= 64 automatable, macros first, host typed values work", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI init;
    PluginProcessor proc;

    const auto& params = proc.getParameters();
    REQUIRE(params.size() == static_cast<int>(kParamCount));

    int automatable = 0;
    for (int i = 0; i < params.size(); ++i)
        if (params[i]->isAutomatable())
            ++automatable;
    CHECK(automatable == 48);
    CHECK(automatable <= 64);
    CHECK(automatable % 8 == 0);

    for (int m = 0; m < kMacroCount; ++m) {
        CHECK(params[m]->isAutomatable());
        CHECK(params[m]->getName(32).startsWith("Macro"));
    }

    // Host typed value parsing via JUCE AudioParameterFloatAttributes::withValueFromStringFunction
    auto* filt = proc.state.getParameter("filterHz");
    REQUIRE(filt != nullptr);
    const float norm2400 = filt->getValueForText("2.4k");
    CHECK(filt->convertFrom0to1(norm2400) == Catch::Approx(2400.0f).margin(5.0f));
}

TEST_CASE("PluginProcessor processes stereo + sidechain, saves/restores state, and reports exact latency", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI init;
    PluginProcessor proc;

    // Stereo main + stereo sidechain supported
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    CHECK(proc.isBusesLayoutSupported(layout));

    proc.prepareToPlay(48000.0, 256);
    CHECK(proc.getLatencySamples() > 1000);

    PluginModel model(proc);
    model.begin(ParamId::morph);
    model.set(ParamId::morph, 0.88f);
    model.end(ParamId::morph);
    model.begin(ParamId::transportShift);
    model.set(ParamId::transportShift, -7.0f);
    model.end(ParamId::transportShift);

    juce::MemoryBlock stateBlock;
    proc.getStateInformation(stateBlock);
    REQUIRE(stateBlock.getSize() > 32);

    PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(stateBlock.getData(), static_cast<int>(stateBlock.getSize()));
    PluginModel restoredModel(restored);
    CHECK(restoredModel.get(ParamId::morph) == Catch::Approx(0.88f).margin(1e-3f));
    CHECK(restoredModel.get(ParamId::transportShift) == Catch::Approx(-7.0f).margin(1e-2f));

    juce::AudioBuffer<float> buf(2, 256);
    buf.clear();
    for (int i = 0; i < 256; ++i) {
        buf.setSample(0, i, 0.25f * std::sin(0.05f * static_cast<float>(i)));
        buf.setSample(1, i, 0.25f * std::cos(0.05f * static_cast<float>(i)));
    }
    juce::MidiBuffer midi;
    proc.processBlock(buf, midi);
    for (int i = 0; i < 256; ++i) {
        CHECK(std::isfinite(buf.getSample(0, i)));
        CHECK(std::isfinite(buf.getSample(1, i)));
    }

    CHECK(model.canUndo());
    model.undo();
    CHECK(model.get(ParamId::transportShift) == Catch::Approx(0.0f).margin(1e-2f));
    CHECK(model.canRedo());
    model.redo();
    CHECK(model.get(ParamId::transportShift) == Catch::Approx(-7.0f).margin(1e-2f));
}

TEST_CASE("A macro on a Sculpt bake parameter re-renders the sculpture in the plug-in, as offline", "[plugin]") {
    // Endless Phase Cloud's Cloud macro (2) routes only to sculptSpread and delayWarp, which act when a
    // sculpture is rendered. The plug-in must render from the macros' effect, as the offline renderer (and the macro
    // audit) does, or Cloud does nothing in a DAW.
    juce::ScopedJuceInitialiser_GUI init;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    int cloud = -1;
    for (int i = 0; i < static_cast<int>(proc.presets.all().size()); ++i)
        if (proc.presets.all()[static_cast<std::size_t>(i)].name == "Endless Phase Cloud")
            cloud = i;
    REQUIRE(cloud >= 0);
    proc.presets.load(cloud); // auto-captures: with no audio yet, the built-in stem
    REQUIRE(proc.sculptStore.waitForIdle(30000));
    proc.servicePendingTasks();
    REQUIRE(proc.sculptStore.waitForIdle(30000));
    const auto atRest = proc.sculptStore.currentSculpt();
    REQUIRE(atRest);
    REQUIRE(atRest->valid());

    auto setMacro = [&](int macro, float value) {
        proc.state.getParameter("macro" + juce::String(macro))->setValueNotifyingHost(value);
        proc.servicePendingTasks();
        REQUIRE(proc.sculptStore.waitForIdle(30000));
    };

    // Filter (5) reaches no bake parameter: no render.
    setMacro(5, 1.0f);
    CHECK(proc.sculptStore.currentSculpt() == atRest);
    setMacro(5, 0.0f);

    // Cloud (2): a new sculpture, rendered with the settings the offline renderer would use.
    setMacro(2, 1.0f);
    const auto moved = proc.sculptStore.currentSculpt();
    REQUIRE(moved);
    CHECK(moved != atRest);
    const auto bake = sculptBakeAtMacros(proc.currentParams(), proc.matrix.routes());
    const auto base = proc.currentParams();
    CHECK(bake.sculptSpread < base[ParamId::sculptSpread] - 0.5);
    CHECK(bake.delayWarp < base[ParamId::delayWarp] - 0.4);
    double diff = 0.0;
    for (int i = 0; i < std::min(moved->length, atRest->length); ++i)
        diff = std::max(diff, static_cast<double>(std::abs(moved->left[static_cast<std::size_t>(i)] -
                                                           atRest->left[static_cast<std::size_t>(i)])));
    CHECK(diff > 0.01);

    // Back at rest the sculpture is the first one again, sample for sample.
    setMacro(2, 0.0f);
    const auto again = proc.sculptStore.currentSculpt();
    REQUIRE(again);
    REQUIRE(again->length == atRest->length);
    CHECK(again->left == atRest->left);
    CHECK(again->right == atRest->right);
}

TEST_CASE("A sculpture captured from the input comes back when the session is reopened", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI init;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    // A second and a half of input in the capture ring, so the capture is live audio and not the built-in stem.
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    for (int block = 0, n = 0; block < 288; ++block) {
        for (int i = 0; i < 256; ++i, ++n) {
            const double t = static_cast<double>(n) / 48000.0;
            const auto v = static_cast<float>(0.3 * std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t) +
                                              0.2 * std::sin(2.0 * juce::MathConstants<double>::pi * 331.0 * t));
            buf.setSample(0, i, v);
            buf.setSample(1, i, v);
        }
        proc.processBlock(buf, midi);
    }
    proc.triggerCaptureSculpt();

    // The capture is written to the user's Captures folder before the session refers to it, so a session saved
    // (or the plug-in closed) while the sculpture is still being made finds it. This test's own file goes when it
    // ends.
    const auto path = proc.state.state.getProperty("ContinuumCapturePath").toString();
    struct RemoveWhenDone {
        juce::String path;
        ~RemoveWhenDone() {
            if (juce::File::isAbsolutePath(path))
                juce::File(path).deleteFile();
        }
    } removeWhenDone{path};
    REQUIRE(juce::File::isAbsolutePath(path));
    CHECK(juce::File(path).existsAsFile());

    REQUIRE(proc.sculptStore.waitForIdle(30000));
    const auto captured = proc.sculptStore.currentSculpt();
    REQUIRE(captured);
    REQUIRE(captured->valid());
    CHECK(captured->label == "2b Live");

    juce::MemoryBlock session;
    proc.getStateInformation(session);

    PluginProcessor reopened;
    reopened.prepareToPlay(48000.0, 256);
    reopened.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    REQUIRE(reopened.sculptStore.waitForIdle(30000));
    const auto back = reopened.sculptStore.currentSculpt();
    REQUIRE(back);
    CHECK(back->label == captured->label);
    REQUIRE(back->length == captured->length);
    CHECK(back->left == captured->left);
    CHECK(back->right == captured->right);

    // Without the file the session reopens with no sculpture.
    REQUIRE(juce::File::isAbsolutePath(path));
    REQUIRE(juce::File(path).deleteFile());
    PluginProcessor missing;
    missing.prepareToPlay(48000.0, 256);
    missing.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    REQUIRE(missing.sculptStore.waitForIdle(30000));
    CHECK(missing.sculptStore.currentSculpt() == nullptr);
}

TEST_CASE("A dropped file at another rate sculpts and builds the user corpus, finite; an 8 kHz file at its own rate",
          "[plugin][import]") {
    juce::ScopedJuceInitialiser_GUI init;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("continuum-import-" + juce::Uuid().toString());
    REQUIRE(dir.createDirectory());

    const auto write = [&dir](const juce::String& name, int rate, int frames) {
        std::vector<float> interleaved(2u * static_cast<std::size_t>(frames));
        for (int i = 0; i < frames; ++i) {
            const double t = static_cast<double>(i) / rate;
            interleaved[2u * static_cast<std::size_t>(i)] = interleaved[2u * static_cast<std::size_t>(i) + 1u] =
                static_cast<float>(0.4 * std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * t));
        }
        interleaved[2u * 100u] = std::numeric_limits<float>::quiet_NaN();
        const auto file = dir.getChildFile(name);
        REQUIRE(hba::core::writeWavFloat(file.getFullPathName().toStdString(), interleaved, 2, rate));
        return file;
    };

    REQUIRE(proc.loadAudioFile(write("Pad 44k.wav", 44100, 44100)));
    REQUIRE(proc.sculptStore.waitForIdle(30000));
    CHECK(proc.sculptStore.userCorpusLabel() == "Pad 44k");
    const auto sculpt = proc.sculptStore.currentSculpt();
    REQUIRE(sculpt);
    REQUIRE(sculpt->valid());
    CHECK(sculpt->label == "Pad 44k");

    // Below 8 kHz a file's rate is not one a sculpture can be made at.
    CHECK_FALSE(proc.loadAudioFile(write("Phone.wav", 6000, 6000)));
    CHECK(proc.loadAudioFile(write("Lo-Fi.wav", 8000, 8000)));
    REQUIRE(proc.sculptStore.waitForIdle(30000));
    CHECK(proc.sculptStore.userCorpusLabel() == "Lo-Fi");
    dir.deleteRecursively();
}

TEST_CASE("A sculpture of the built-in stem comes back rendered again, with no file written", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI init;
    const auto filesInCaptures = [] {
        juce::StringArray names;
        for (const auto& f : SculptStore::captureDirectory().findChildFiles(juce::File::findFiles, false))
            names.add(f.getFullPathName());
        names.sort(false);
        return names;
    };
    const auto before = filesInCaptures();

    // No audio has flowed, so Endless Phase Cloud's auto-capture sculpts the built-in stem.
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    int cloud = -1;
    for (int i = 0; i < static_cast<int>(proc.presets.all().size()); ++i)
        if (proc.presets.all()[static_cast<std::size_t>(i)].name == "Endless Phase Cloud")
            cloud = i;
    REQUIRE(cloud >= 0);
    proc.presets.load(cloud);
    REQUIRE(proc.sculptStore.waitForIdle(30000));
    const auto captured = proc.sculptStore.currentSculpt();
    REQUIRE(captured);
    REQUIRE(captured->valid());
    CHECK(captured->label == "2b Stem");

    juce::MemoryBlock session;
    proc.getStateInformation(session);
    CHECK(proc.state.state.getProperty("ContinuumCapturePath").toString().isEmpty());

    PluginProcessor reopened;
    reopened.prepareToPlay(48000.0, 256);
    reopened.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    REQUIRE(reopened.sculptStore.waitForIdle(30000));
    const auto back = reopened.sculptStore.currentSculpt();
    REQUIRE(back);
    CHECK(back->label == captured->label);
    REQUIRE(back->length == captured->length);
    CHECK(back->left == captured->left);
    CHECK(back->right == captured->right);

    CHECK(filesInCaptures() == before);
}

TEST_CASE("All embedded factory presets load cleanly into PluginProcessor", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI init;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    // Every presets/*.json is embedded and must parse. Presets saved on this machine append after the
    // factory bank under "User", so only the factory entries are counted.
    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(CN_PRESETS_DIR))
        if (entry.path().extension() == ".json")
            ++files;
    REQUIRE(files == 36);
    CHECK(proc.programs.factoryCount() == files);

    for (int i = 0; i < static_cast<int>(proc.presets.all().size()); ++i) {
        proc.presets.load(i);
        CHECK(!proc.presets.currentName().empty());
    }
}

TEST_CASE("The About page lays the logotype out by the viewBox of the logotype SVG", "[plugin]") {
    std::ifstream in(std::filesystem::path(CN_BRAND_DIR) / "logo" / "continuum-logotype-on-dark.svg");
    REQUIRE(in.good());
    std::ostringstream text;
    text << in.rdbuf();
    const std::string svg = text.str();
    const auto at = svg.find("viewBox=\"0 0 ");
    REQUIRE(at != std::string::npos);
    const char* numbers = svg.c_str() + at + 13;
    char* end = nullptr;
    const float width = std::strtof(numbers, &end);
    REQUIRE(end != numbers);
    const char* heightStart = end;
    const float height = std::strtof(heightStart, &end);
    REQUIRE(end != heightStart);
    INFO(
        "The logotype was redrawn: set kLogotypeWidth and kLogotypeHeight in plugin/src/PluginEditor.h to its viewBox");
    CHECK(width == Catch::Approx(kLogotypeWidth).margin(1e-3f));
    CHECK(height == Catch::Approx(kLogotypeHeight).margin(1e-3f));
}

TEST_CASE("Continuum tells the host the engine's tail at its current settings", "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI init;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.matrix.setRoutes(ModRoutes{});
    const auto set = [&](const char* id, float value) {
        auto* param = proc.state.getParameter(id);
        REQUIRE(param != nullptr);
        param->setValueNotifyingHost(param->convertTo0to1(value));
    };
    set("feedback", 0.0f);
    const double finite = proc.getTailLengthSeconds();
    CHECK(std::isfinite(finite));
    CHECK(finite > 0.35);
    set("freeze", 1.0f);
    CHECK(std::isinf(proc.getTailLengthSeconds()));
    set("freeze", 0.0f);
    set("feedback", 0.5f);
    CHECK(std::isinf(proc.getTailLengthSeconds()));
}

TEST_CASE("The editor's size survives a save and reload of the session", "[plugin][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::MemoryBlock saved;
    {
        const auto edited = std::make_unique<cn::PluginProcessor>();
        hba::host::setSessionEditorScale(hba::host::sessionTree(*edited), 1.25);
        edited->getStateInformation(saved);
    }
    const auto reloaded = std::make_unique<cn::PluginProcessor>();
    REQUIRE_FALSE(hba::host::sessionEditorScale(hba::host::sessionTree(*reloaded)).has_value());
    reloaded->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(hba::host::sessionEditorScale(hba::host::sessionTree(*reloaded)) == 1.25);
}

TEST_CASE("Continuum on a mono track outputs stereo, with or without its sidechain", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    using Set = juce::AudioChannelSet;
    for (const auto& sidechain : {Set::disabled(), Set::mono(), Set::stereo()}) {
        INFO("sidechain " << sidechain.getDescription());
        auto proc = std::make_unique<PluginProcessor>();
        const auto take = hba::host::playMonoToStereo(*proc, sidechain);
        CHECK(take.auListsIt);
        REQUIRE(take.accepted);
        CHECK(take.outputChannels == 2);
        CHECK(take.finite);
        CHECK(take.rmsLeft > 1.0e-3);
        CHECK(take.rmsRight > 1.0e-3);
    }
}
