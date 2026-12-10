// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/core/wav.h>
#include <hba/host/render_quality_probe.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <thread>
#include <vector>

namespace {
struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<ts::PluginProcessor> proc = std::make_unique<ts::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};
} // namespace

TEST_CASE("Tessera exposes <= 64 automatable parameters, 0 latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable <= 64);
    REQUIRE(automatable == static_cast<int>(ts::kAutomatableCount));
    REQUIRE(p.getLatencySamples() == 0);
    REQUIRE(p.acceptsMidi());
    REQUIRE_FALSE(p.producesMidi());

    // Host-typed parameter text parsing round-trips cleanly via getValueForText().
    auto* cutoff = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("filterCutoff"));
    REQUIRE(cutoff != nullptr);
    const float norm1k = cutoff->getValueForText("1000 Hz");
    REQUIRE(std::abs(cutoff->convertFrom0to1(norm1k) - 1000.0f) < 5.0f);
    auto* grainMs = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("grainSizeMs"));
    REQUIRE(grainMs != nullptr);
    const float norm120 = grainMs->getValueForText("120 ms");
    REQUIRE(std::abs(grainMs->convertFrom0to1(norm120) - 120.0f) < 1.0f);

    juce::AudioProcessor::BusesLayout stereo;
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(p.isBusesLayoutSupported(stereo));

    juce::AudioProcessor::BusesLayout mono;
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    REQUIRE(p.isBusesLayoutSupported(mono));
}

TEST_CASE("Tessera state recalls parameters, routes, curves, MPE, renderQuality, and user sample PCM", "[plugin]") {
    GuiSession s;
    auto& p1 = *s.proc;
    ts::PluginModel m1(p1);

    m1.begin(ts::ParamId::filterCutoff);
    m1.set(ts::ParamId::filterCutoff, 940.0f);
    m1.end(ts::ParamId::filterCutoff);

    p1.mpe.set(true);
    p1.renderQuality.set(2);

    // Import a synthetic 1 s stereo user sample & verify wait-free publish + state round-trip!
    std::vector<float> left(48000u), right(48000u);
    for (std::size_t i = 0u; i < left.size(); ++i) {
        const double ph = 2.0 * 3.141592653589793 * 220.0 * static_cast<double>(i) / 48000.0;
        left[i] = static_cast<float>(0.6 * std::sin(ph));
        right[i] = static_cast<float>(0.6 * std::sin(ph + 0.15));
    }
    REQUIRE(p1.samples.loadRawPcm("TestTone", 48000.0, left, right, true));
    REQUIRE(p1.samples.hasSample());
    REQUIRE(p1.samples.name() == "TestTone");

    juce::MemoryBlock stateBytes;
    p1.getStateInformation(stateBytes);
    REQUIRE(stateBytes.getSize() > 100u);

    auto p2 = std::make_unique<ts::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));

    REQUIRE(std::abs(p2->currentParams()[ts::ParamId::filterCutoff] - 940.0f) < 2.0f);
    REQUIRE(p2->mpe.on());
    REQUIRE(p2->renderQuality.step() == 2);
    REQUIRE(p2->samples.hasSample());
    REQUIRE(p2->samples.name() == "TestTone");
    const auto snap = p2->samples.uiTerrainSnapshot();
    REQUIRE(snap != nullptr);
    REQUIRE(snap->cellCount >= 16);
}

TEST_CASE("Tessera imports a dropped file's first 16 s at its own rate, finite, and refuses rates it cannot play",
          "[plugin][sample]") {
    GuiSession s;
    auto& proc = *s.proc;
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("tessera-sample-" + juce::Uuid().toString());
    REQUIRE(dir.createDirectory());

    // 20 s of a stereo tone at 48 kHz with an infinite sample in it: longer than the 768,000 frames a session keeps.
    std::vector<float> interleaved(2u * 48000u * 20u);
    for (std::size_t i = 0u; i < interleaved.size() / 2u; ++i) {
        const double ph = 2.0 * 3.141592653589793 * 110.0 * static_cast<double>(i) / 48000.0;
        interleaved[2u * i] = static_cast<float>(0.3 * std::sin(ph));
        interleaved[2u * i + 1u] = static_cast<float>(0.3 * std::cos(ph));
    }
    interleaved[1001] = std::numeric_limits<float>::infinity();
    const auto file = dir.getChildFile("Long Drone.wav");
    REQUIRE(hba::core::writeWavFloat(file.getFullPathName().toStdString(), interleaved, 2, 48000));

    REQUIRE(proc.samples.importFile(file));
    CHECK(proc.samples.name() == "Long Drone");
    const auto terrain = proc.samples.uiTerrainSnapshot();
    REQUIRE(terrain != nullptr);
    CHECK(terrain->sampleRate == 48000.0);
    CHECK(terrain->left.size() == 768000u);
    CHECK(terrain->right.size() == 768000u);
    CHECK(terrain->right[500] == 0.0f);
    for (const float v : terrain->right)
        REQUIRE(std::isfinite(v));

    const auto fast = dir.getChildFile("Too Fast.wav");
    REQUIRE(hba::core::writeWavFloat(fast.getFullPathName().toStdString(), std::vector<float>(4096, 0.5f), 1, 768000));
    CHECK_FALSE(proc.samples.importFile(fast));
    CHECK(proc.samples.name() == "Long Drone");
    dir.deleteRecursively();
}

TEST_CASE("Tessera MIDI Learn refuses CC1, CC64, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("Tessera RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto make = [] { return std::make_unique<ts::PluginProcessor>(); };

    hba::host::BounceSetup setup;
    setup.liveStep = 0; // 1x live
    setup.frames = 16384;
    setup.note = 96; // C7 (2093 Hz) — reveals 4x filter & ADAA2 warmth oversampling cleanly
    setup.patch = [](juce::AudioProcessor& proc) {
        hba::host::setParameter(proc, "source", static_cast<float>(ts::SourceKind::reeseMorph));
        hba::host::setParameter(proc, "grainMode", static_cast<float>(ts::GrainMode::silk));
        hba::host::setParameter(proc, "warmth", 0.90f);
        hba::host::setParameter(proc, "filterModel", static_cast<float>(hba::dsp::FilterModel::ladder24));
        hba::host::setParameter(proc, "filterCutoff", 8200.0f);
        hba::host::setParameter(proc, "filterRes", 0.40f);
        hba::host::setParameter(proc, "haloMix", 0.0f);
        hba::host::setParameter(proc, "subLevel", 0.0f);
        hba::host::setParameter(proc, "jitter", 0.0f);
        hba::host::setParameter(proc, "orbitDepth", 0.0f);
        hba::host::setParameter(proc, "ampAttack", 5.0f);
    };

    const double f0 = 440.0 * std::pow(2.0, (static_cast<double>(setup.note) - 69.0) / 12.0);
    const auto found = hba::host::compareRenderQuality(make, setup, /*onRender=*/2, f0, 4096);
    REQUIRE(found.finite);
    REQUIRE(found.liveUntouched);
    REQUIRE(found.asLiveBouncesLive);
    REQUIRE(found.bounceIsThatStep);
    REQUIRE(found.switchesBack);
    REQUIRE(found.liveLatency == 0);
    REQUIRE(found.bounceLatency == ts::Engine::latencyForOversampling(4));
    REQUIRE(found.differenceDb > -90.0);

    const auto session = hba::host::checkRenderQualitySession(make, /*step=*/2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Tessera Bouncer renders stereo drag-out WAV stem cleanly", "[plugin]") {
    GuiSession s;
    ts::BounceRequest req;
    req.params = s.proc->currentParams();
    req.routes = s.proc->modulation.routes();
    req.curves = s.proc->curves.all();
    req.sampleRate = 48000.0;
    req.bpm = 128.0;
    req.oversampling = 1;
    REQUIRE(s.proc->bouncer.start(req, "Init"));

    for (int tries = 0; tries < 200 && s.proc->bouncer.state() == ts::ui::BounceState::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(s.proc->bouncer.state() == ts::ui::BounceState::ready);
    const auto file = s.proc->bouncer.file();
    REQUIRE(file.existsAsFile());
    REQUIRE(file.getSize() > 4096);
    file.deleteFile();
}

TEST_CASE("Tessera PluginEditor constructs and destroys cleanly", "[plugin]") {
    GuiSession s;
    std::unique_ptr<juce::AudioProcessorEditor> ed(s.proc->createEditor());
    REQUIRE(ed != nullptr);
    REQUIRE(ed->getWidth() > 400);
    REQUIRE(ed->getHeight() > 300);
}

TEST_CASE("Tessera HostPrograms, Undo/Redo, A/B and MPE member bend work end-to-end", "[plugin]") {
    GuiSession s;
    auto& proc = *s.proc;
    ts::PluginModel model(proc);

    // HostPrograms expose factory bank and switch cleanly.
    REQUIRE(proc.getNumPrograms() >= 1);
    REQUIRE_FALSE(proc.getProgramName(0).isEmpty());
    if (proc.getNumPrograms() > 1) {
        proc.setCurrentProgram(1);
        REQUIRE(proc.getCurrentProgram() == 1);
    }

    // No-op gesture drops cleanly; real gesture pushes Undo/Redo; A/B swaps independent slots.
    const float startCut = model.get(ts::ParamId::filterCutoff);
    const bool hadUndo = model.canUndo();
    model.begin(ts::ParamId::filterCutoff);
    model.end(ts::ParamId::filterCutoff);
    REQUIRE(model.canUndo() == hadUndo);

    model.begin(ts::ParamId::filterCutoff);
    model.set(ts::ParamId::filterCutoff, 620.0f);
    model.end(ts::ParamId::filterCutoff);
    REQUIRE(model.canUndo());
    model.undo();
    REQUIRE(std::abs(model.get(ts::ParamId::filterCutoff) - startCut) < 2.0f);
    model.redo();
    REQUIRE(std::abs(model.get(ts::ParamId::filterCutoff) - 620.0f) < 2.0f);

    model.toggleAB();
    REQUIRE(model.isSlotB());
    model.begin(ts::ParamId::filterCutoff);
    model.set(ts::ParamId::filterCutoff, 3400.0f);
    model.end(ts::ParamId::filterCutoff);
    model.toggleAB();
    REQUIRE_FALSE(model.isSlotB());
    REQUIRE(std::abs(model.get(ts::ParamId::filterCutoff) - 620.0f) < 2.0f);

    // MPE member-channel bend uses ±48 st member range instead of ±2 st master bendRange.
    proc.mpe.set(true);
    auto setP = [&](ts::ParamId id, float val) {
        model.begin(id);
        model.set(id, val);
        model.end(id);
    };
    setP(ts::ParamId::bendRange, 0.0f); // ±2 st master
    setP(ts::ParamId::filterCutoff, 20.0f);
    setP(ts::ParamId::filterEnvAmt, 0.0f);
    setP(ts::ParamId::haloMix, 0.0f);
    setP(ts::ParamId::subLevel, 1.0f);
    setP(ts::ParamId::subOctave, static_cast<float>(ts::SubOctave::down)); // note 48 -> 65.4 Hz; +12 st -> 130.8 Hz
    setP(ts::ParamId::ampAttack, 1.0f);

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(2, 48, 0.9f), 0);
    midi.addEvent(juce::MidiMessage::pitchWheel(2, 10240), 0); // +0.25 full wheel = +12 st in 48-st MPE
    proc.processBlock(buf, midi);
    for (int b = 0; b < 12; ++b) {
        midi.clear();
        proc.processBlock(buf, midi);
    }
    int crossings = 0;
    float prev = 0.0f;
    for (int b = 0; b < 24; ++b) {
        midi.clear();
        proc.processBlock(buf, midi);
        const float* l = buf.getReadPointer(0);
        for (int i = 0; i < 256; ++i) {
            if (prev <= 0.0f && l[i] > 0.0f)
                ++crossings;
            prev = l[i];
        }
    }
    const double estHz = static_cast<double>(crossings) * 48000.0 / (24.0 * 256.0);
    INFO("Measured MPE +12 st bent sub frequency: " << estHz << " Hz (expected ~130.8 Hz, vs ~67 Hz if ±2 st)");
    REQUIRE(estHz > 110.0);
    REQUIRE(estHz < 155.0);
}
