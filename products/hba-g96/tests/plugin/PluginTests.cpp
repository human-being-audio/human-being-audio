// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/held_touch_probe.h>
#include <hba/host/test/mpe_probe.h>
#include <hba/core/wav.h>
#include <hba/host/message_thread.h>
#include <hba/host/model_edits.h>
#include <hba/host/preset_files.h>
#include <hba/host/recall_fixture.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/test/tuning_probe.h>
#include <hba/host/wheel_export_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<ts::PluginProcessor> proc = std::make_unique<ts::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};
} // namespace

TEST_CASE("HBAG96 exposes musical controls, 0 latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable == ts::kAutomatableCount + hba::core::kDepthSlots);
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

TEST_CASE("HBAG96 state recalls parameters, routes, curves, MPE, renderQuality, and user sample PCM", "[plugin]") {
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

    const auto edits = hba::host::editModel(m1);
    REQUIRE(hba::host::missingEdits(m1, edits).empty());

    juce::MemoryBlock stateBytes;
    p1.getStateInformation(stateBytes);
    REQUIRE(stateBytes.getSize() > 100u);

    auto p2 = std::make_unique<ts::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));
    CHECK(hba::host::missingEdits(ts::PluginModel(*p2), edits).empty());

    REQUIRE(std::abs(p2->currentParams()[ts::ParamId::filterCutoff] - 940.0f) < 2.0f);
    REQUIRE(p2->mpe.on());
    REQUIRE(p2->renderQuality.step() == 2);
    REQUIRE(p2->samples.hasSample());
    REQUIRE(p2->samples.name() == "TestTone");
    const auto snap = p2->samples.uiTerrainSnapshot();
    REQUIRE(snap != nullptr);
    REQUIRE(snap->cellCount >= 16);
}

TEST_CASE("A sample loaded while the host restores a session on its own thread leaves one whole sample",
          "[plugin][sample]") {
    GuiSession s;
    auto& store = s.proc->samples;
    std::vector<float> tone(512u);
    for (std::size_t i = 0u; i < tone.size(); ++i)
        tone[i] = static_cast<float>(0.5 * std::sin(0.05 * static_cast<double>(i)));
    constexpr std::uint64_t kLoads = 200;
    const auto before = store.generation();
    std::jthread host([&] {
        for (std::uint64_t i = 0; i < kLoads; ++i)
            store.reloadFromState();
    });
    for (std::uint64_t i = 0; i < kLoads; ++i)
        REQUIRE(store.loadRawPcm("Loaded", 48000.0, tone, tone, false));
    host.join();
    // Two that overlapped would share a number, and the engine's slot with it.
    CHECK(store.generation() == before + 2u * kLoads);
    const auto terrain = store.uiTerrainSnapshot();
    REQUIRE(terrain->valid());
    CHECK(terrain->generation == store.generation());
    CHECK(terrain->left.size() == tone.size());
    CHECK(terrain->right.size() == tone.size());
}

TEST_CASE("HBAG96 imports a dropped file's first 16 s at its own rate, finite, and refuses rates it cannot play",
          "[plugin][sample]") {
    GuiSession s;
    auto& proc = *s.proc;
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("hba-g96-sample-" + juce::Uuid().toString());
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

TEST_CASE("HBAG96 MIDI Learn refuses CC1, CC64, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("HBAG96 RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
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

TEST_CASE("HBAG96 Bouncer renders stereo drag-out WAV stem cleanly", "[plugin]") {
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

TEST_CASE("HBAG96 PluginEditor constructs and destroys cleanly", "[plugin]") {
    GuiSession s;
    std::unique_ptr<juce::AudioProcessorEditor> ed(s.proc->createEditor());
    REQUIRE(ed != nullptr);
    REQUIRE(ed->getWidth() > 400);
    REQUIRE(ed->getHeight() > 300);
}

TEST_CASE("HBAG96 HostPrograms, Undo/Redo, A/B and MPE member bend work end-to-end", "[plugin]") {
    GuiSession s;
    auto& proc = *s.proc;
    ts::PluginModel model(proc);

    // HostPrograms expose factory bank and switch cleanly.
    REQUIRE(proc.getNumPrograms() == 100);
    CHECK(proc.getProgramName(0) == "Init");
    CHECK(proc.getProgramName(60) == "Dockside Fog Horn");
    CHECK(proc.getProgramName(99) == "Last Light on Earth");
    proc.setCurrentProgram(1);
    REQUIRE(proc.getCurrentProgram() == 1);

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

namespace {
using ts::ModSource;
using ts::ParamId;

std::unique_ptr<ts::PluginProcessor> prepared() {
    auto proc = std::make_unique<ts::PluginProcessor>();
    proc->prepareToPlay(48000.0, 64);
    return proc;
}

juce::MemoryBlock savedInit() { return hba::host::fixtureComponentState(hba::host::recallFixture("hba-g96.vststate")); }

void repeatProgramZero(ts::PluginProcessor& proc) {
    struct Listener final : juce::AudioProcessorListener {
        int gestures = 0, edits = 0, reports = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { ++edits; }
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
            if (details.programChanged)
                ++reports;
        }
        void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int) override { ++gestures; }
        void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int) override { ++gestures; }
    } host;
    proc.addListener(&host);
    proc.setCurrentProgram(0);
    // A refused program can be reported asynchronously, after the host's own call returns.
    const auto drained = std::make_shared<bool>(false);
    juce::MessageManager::callAsync([drained] { *drained = true; });
    const bool ran = hba::host::runMessageThreadUntil([&] { return *drained; }, 1.0);
    proc.removeListener(&host);
    REQUIRE(ran);
    CHECK(host.gestures == 0);
    CHECK(host.edits == 0);
    CHECK(host.reports == 0);
}

std::size_t routeSlot(const ts::ModRoutes& routes, ModSource source, ParamId param, float amount) {
    const auto it = std::find_if(routes.begin(), routes.end(), [=](const auto& r) {
        return r.active() && r.source == source && ts::Matrix::destInfo(r.dest).param == param;
    });
    REQUIRE(it != routes.end());
    REQUIRE(it->amount == Catch::Approx(amount));
    return static_cast<std::size_t>(it - routes.begin());
}

struct Take {
    std::array<float, 3> cutoff{};
    ts::TelemetrySnapshot last;
    std::vector<float> audio;

    bool rises() const { return cutoff[0] < cutoff[1] && cutoff[1] < cutoff[2]; }
    bool falls() const { return cutoff[0] > cutoff[1] && cutoff[1] > cutoff[2]; }
};

struct Gesture {
    bool sweep = false;
    int wheel = 0, pressure = 0;
};

// Each take starts on the same stopped transport. The first third plays the note alone.
// A quarter turn stays inside the filter's range for both directions from 6200 Hz.
Take play(ts::PluginProcessor& proc, Gesture gesture) {
    Take take;
    auto* macro = proc.state.getParameter("macro5");
    REQUIRE(macro != nullptr);
    REQUIRE(macro->isAutomatable());
    juce::AudioBuffer<float> block(2, 64);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 72, 0.85f), 0);
    double power = 0.0;
    for (std::size_t step = 0; step < take.cutoff.size(); ++step) {
        if (gesture.sweep)
            macro->setValueNotifyingHost(0.125f * static_cast<float>(step));
        if (step == 1) {
            if (gesture.wheel)
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, gesture.wheel), 0);
            if (gesture.pressure)
                midi.addEvent(juce::MidiMessage::channelPressureChange(1, gesture.pressure), 0);
        }
        for (int b = 0; b < 128; ++b) {
            block.clear();
            proc.processBlock(block, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 64; ++i) {
                    const float sample = block.getSample(ch, i);
                    take.audio.push_back(sample);
                    power += static_cast<double>(sample) * sample;
                }
        }
        take.last = proc.telemetry.read();
        take.cutoff[step] = take.last.modulated[ParamId::filterCutoff];
    }
    const double rms = std::sqrt(power / static_cast<double>(take.audio.size()));
    REQUIRE(std::isfinite(rms));
    REQUIRE(rms > 1.0e-5);
    return take;
}

double difference(const Take& a, const Take& b) {
    REQUIRE(a.audio.size() == b.audio.size());
    double power = 0.0;
    for (std::size_t i = 0; i < a.audio.size(); ++i) {
        const double delta = static_cast<double>(a.audio[i]) - b.audio[i];
        power += delta * delta;
    }
    return std::sqrt(power / static_cast<double>(a.audio.size()));
}

void checkAudibleChange(const char* name, const Take& played, const Take& repeat, const Take& muted) {
    const double spread = difference(played, repeat);
    const double change = difference(played, muted);
    std::cout << name << " stereo RMS difference, repeat " << spread << ", muted " << change << '\n';
    CHECK(spread < 1.0e-6);
    CHECK(change > spread + 1.0e-6);
}

std::size_t checkInitRoutes(ts::PluginProcessor& proc, bool factory) {
    REQUIRE(proc.getCurrentProgram() == 0);
    REQUIRE(proc.presets.currentName() == "Init");
    const auto routes = proc.modulation.routes();
    REQUIRE(std::count_if(routes.begin(), routes.end(), [](const auto& r) { return r.active(); }) ==
            (factory ? 16 : 11));
    if (factory) {
        routeSlot(routes, ModSource::pressure, ParamId::filterCutoff, -0.32f);
        routeSlot(routes, ModSource::slide, ParamId::cursorY, 0.41f);
    }
    return routeSlot(routes, ModSource::macro5, ParamId::filterCutoff, factory ? -0.62f : 0.48f);
}

Take sweep(ts::PluginProcessor& proc, bool factory) {
    checkInitRoutes(proc, factory);
    auto take = play(proc, {.sweep = true});
    CAPTURE(take.cutoff);
    REQUIRE(take.cutoff[0] == Catch::Approx(6200.0f));
    REQUIRE(take.rises() == !factory);
    REQUIRE(take.falls() == factory);
    return take;
}
} // namespace

TEST_CASE("HBAG96 keeps the saved Init sweep until the player chooses factory Init", "[plugin][recall]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto component = savedInit();
    auto proc = prepared();
    proc->setStateInformation(component.getData(), static_cast<int>(component.getSize()));
    checkInitRoutes(*proc, false);
    const int program = proc->programs.programOf("Init");
    REQUIRE(program == 0);
    const int index = proc->programs.presetIndex(program);
    REQUIRE(index >= 0);

    bool factory = false;
    const char* name = "Saved Init";
    SECTION("Restore the VST3 session") { CHECK(proc->currentParams()[ParamId::cursorX] == Catch::Approx(0.72f)); }
    SECTION("The host repeats program zero") {
        name = "Host repeat";
        const auto saved = proc->currentParams();
        repeatProgramZero(*proc);
        REQUIRE(proc->currentParams().values == saved.values);
    }
    SECTION("The player loads Init in the library") {
        name = "Library Init";
        ts::PluginModel{*proc}.loadPreset(index);
        CHECK(proc->currentParams()[ParamId::cursorX] == Catch::Approx(0.42f));
        factory = true;
    }
    SECTION("Replacing only the matrix reverses the sweep with all 124 parameter values intact") {
        auto xml = juce::AudioProcessor::getXmlFromBinary(component.getData(), static_cast<int>(component.getSize()));
        REQUIRE(xml != nullptr);
        const auto entries = xml->getChildWithTagNameIterator("PARAM");
        REQUIRE(std::distance(entries.begin(), entries.end()) == 124);
        const auto& init = proc->presets.all()[static_cast<std::size_t>(index)];
        xml->setAttribute("modMatrix", juce::String(ts::serialiseRoutes(init.routes)));
        juce::MemoryBlock changed;
        juce::AudioProcessor::copyXmlToBinary(*xml, changed);
        auto reversed = prepared();
        reversed->setStateInformation(changed.getData(), static_cast<int>(changed.getSize()));
        REQUIRE(reversed->currentParams().values == proc->currentParams().values);
        const auto original = sweep(*proc, false);
        const auto wrong = sweep(*reversed, true);
        REQUIRE_FALSE(wrong.rises());
        const double delta = difference(original, wrong);
        std::cout << "Matrix replacement stereo RMS difference " << delta << '\n';
        CHECK(delta > 1.0e-6);
        return;
    }

    juce::MemoryBlock session;
    proc->getStateInformation(session);
    const auto played = sweep(*proc, factory);
    auto reopened = prepared();
    reopened->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    const auto replay = sweep(*reopened, factory);
    auto muted = prepared();
    muted->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    auto routes = muted->modulation.routes();
    routes[checkInitRoutes(*muted, factory)] = {};
    muted->modulation.setRoutes(routes);
    checkAudibleChange(name, played, replay, play(*muted, {.sweep = true}));
}

TEST_CASE("Glacial Choir plays wheel and pressure separately and together through MIDI", "[plugin][recall]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto load = [] {
        auto proc = prepared();
        const int program = proc->programs.programOf("Glacial Choir");
        REQUIRE(program > 0);
        proc->setCurrentProgram(program);
        REQUIRE(proc->presets.currentName() == "Glacial Choir");
        return proc;
    };
    const auto first = load();
    const auto routes = first->modulation.routes();
    const auto wheel = routeSlot(routes, ModSource::wheel, ParamId::cursorX, 0.35f);
    const auto pressure = routeSlot(routes, ModSource::pressure, ParamId::filterCutoff, 0.32f);
    for (const auto gesture : {Gesture{.wheel = 80}, Gesture{.pressure = 64}, Gesture{.wheel = 80, .pressure = 64}}) {
        CAPTURE(gesture.wheel, gesture.pressure);
        const auto played = play(*load(), gesture);
        const auto repeat = play(*load(), gesture);
        CHECK(played.last.modSends[wheel] == Catch::Approx(0.35f * static_cast<float>(gesture.wheel) / 127.0f));
        CHECK(played.last.modSends[pressure] == Catch::Approx(0.32f * static_cast<float>(gesture.pressure) / 127.0f));
        // The very same MIDI reaches every other path, including any direct response to pressure.
        for (const auto slot : {wheel, pressure}) {
            if ((slot == wheel && !gesture.wheel) || (slot == pressure && !gesture.pressure))
                continue;
            CAPTURE(slot);
            auto proc = load();
            auto muted = routes;
            muted[slot] = {};
            proc->modulation.setRoutes(muted);
            const auto control = play(*proc, gesture);
            const auto target = slot == wheel ? ParamId::cursorX : ParamId::filterCutoff;
            CHECK(played.last.modulated[target] > control.last.modulated[target]);
            std::cout << "Glacial Choir CC1 " << gesture.wheel << ", pressure " << gesture.pressure << ", ";
            checkAudibleChange(slot == wheel ? "wheel" : "pressure", played, repeat, control);
        }
    }
}

TEST_CASE("HBA-G96 microtuning follows A4 pitch, Scala .scl/.kbm, live MTS-ESP, MTS SysEx, and session recall",
          "[plugin][tuning]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    hba::host::test::probeMicrotuning<ts::PluginProcessor>([](ts::PluginProcessor& proc) {
        auto set = [&](const char* key, float real) {
            auto* p = dynamic_cast<juce::RangedAudioParameter*>(proc.state.getParameter(key));
            REQUIRE(p != nullptr);
            p->setValueNotifyingHost(p->convertTo0to1(real));
        };
        proc.modulation.setRoutes({});
        // Load a pure C4 sine user sample so WSOLA Silk grains have zero vibrato/beating sidebands.
        std::vector<float> sine(48000u);
        for (std::size_t i = 0u; i < sine.size(); ++i) {
            const double ph = 2.0 * 3.14159265358979323846 * 261.6255653 * static_cast<double>(i) / 48000.0;
            sine[i] = static_cast<float>(0.6 * std::sin(ph));
        }
        REQUIRE(proc.samples.loadRawPcm("SineC4", 48000.0, sine, sine, true));
        set("source", static_cast<float>(ts::SourceKind::userSample));
        set("grainMode", static_cast<float>(ts::GrainMode::silk));
        set("pitchLock", 1.0f);
        set("grainSizeMs", 65.0f);
        set("density", 2.0f);
        set("smoothness", 0.50f);
        set("grainPitch", 0.0f);
        set("shimmer", 0.0f);
        set("stereoSpread", 0.0f);
        set("orbitDepth", 0.0f);
        set("jitter", 0.0f);
        set("reverseProb", 0.0f);
        set("filterCutoff", 18000.0f);
        set("filterRes", 0.0f);
        set("filterEnvAmt", 0.0f);
        set("warmth", 0.0f);
        set("subLevel", 0.0f);
        set("haloMix", 0.0f);
        set("ampAttack", 2.0f);
        set("ampSustain", 1.0f);
        set("ampRelease", 15.0f);
        set("glideMs", 0.0f);
        set("octave", 0.0f);
        set("outputGain", 0.0f);
    });
}

// Each take builds a sample terrain. Keep independent gestures in separate test processes.
using MemberProbe = hba::host::test::MemberIsolation<ts::PluginProcessor>;

TEST_CASE("MPE bend belongs to the sending member", "[plugin][mpe]") {
    MemberProbe::gesture(MemberProbe::Gesture::bend);
}

TEST_CASE("MPE pressure belongs to the sending member", "[plugin][mpe]") {
    MemberProbe::gesture(MemberProbe::Gesture::press);
}

TEST_CASE("MPE slide belongs to the sending member", "[plugin][mpe]") {
    MemberProbe::gesture(MemberProbe::Gesture::slide);
}

TEST_CASE("MPE release and panic belong to the sending member", "[plugin][mpe]") { MemberProbe::releaseAndPanic(); }

TEST_CASE("MPE aftertouch survives a neighbouring controller reset", "[plugin][mpe]") { MemberProbe::aftertouch(); }

TEST_CASE("MPE sustain follows the member and master pedals", "[plugin][mpe]") { MemberProbe::pedal(); }

TEST_CASE("A sustain pedal held into a re-prepare is up after it", "[plugin][pedal]") {
    GuiSession s;
    auto& proc = *s.proc;
    const auto play = [&proc](std::initializer_list<juce::MidiMessage> messages) {
        juce::AudioBuffer<float> audio(2, 256);
        juce::MidiBuffer midi;
        for (const auto& message : messages)
            midi.addEvent(message, 0);
        proc.processBlock(audio, midi);
        return proc.telemetry.read().activeVoices;
    };
    play({juce::MidiMessage::controllerEvent(1, 64, 127)});
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(play({juce::MidiMessage::noteOn(1, 60, 0.9f)}) > 0);
    int voices = play({juce::MidiMessage::noteOff(1, 60)});
    for (int block = 0; block < 4000 && voices > 0; ++block)
        voices = play({});
    CHECK(voices == 0);
}

TEST_CASE("HBA-G96 refuses unrelated JSON before import and before replacing a playable preset", "[plugin][preset]") {
    GuiSession session;
    const auto& reads = session.proc->programs.bank().reads;
    const juce::TemporaryFile scratch(".json");
    const auto picked = scratch.getFile();
    const auto folder = picked.getParentDirectory().getChildFile(juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    const auto dir = hba::host::utf8Path(folder.getFullPathName().toStdString());
    const auto target = folder.getChildFile("Glass.json");
    const juce::String legacy = R"({"name":"Glass","params":{"filterCutoff":2400}})";
    REQUIRE(target.replaceWithText(legacy));
    REQUIRE(reads(legacy.toStdString()));
    int moves = 0;
    const hba::host::TrashFile trash = [&](const auto&, auto&) {
        ++moves;
        return false;
    };
    for (const auto* text :
         {R"({"title":"Shopping","items":["eggs","milk"]})", R"({"name":"Glass","format":2,"poles":[0.5,0.25]})"}) {
        CAPTURE(text);
        REQUIRE(picked.replaceWithText(text));
        const auto path = hba::host::utf8Path(picked.getFullPathName().toStdString());
        CHECK(hba::host::readPresetImport(path, 0, reads).result.status == hba::host::PresetFileStatus::notPreset);
        CHECK_FALSE(hba::host::importUserPreset(dir, text, "Fresh", false, trash, reads).ok());
        CHECK_FALSE(folder.getChildFile("Fresh.json").exists());
        CHECK_FALSE(hba::host::importUserPreset(dir, text, "Glass", true, trash, reads).ok());
        CHECK(moves == 0);
        CHECK(target.loadFileAsString() == legacy);
    }
    CHECK(folder.deleteRecursively());
}

TEST_CASE("HBA-G96's meter rests while the host bypasses it", "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto owned = std::make_unique<ts::PluginProcessor>();
    auto& proc = *owned;
    proc.prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> audio(proc.getTotalNumOutputChannels(), 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(110)), 0);
    for (int block = 0; block < 8; ++block)
        proc.processBlock(audio, midi);
    const auto heard = proc.telemetry.read();
    REQUIRE(heard.peakL > 0.01f);
    REQUIRE(heard.peakR > 0.01f);
    proc.processBlockBypassed(audio, midi);
    const auto passed = proc.telemetry.read();
    CHECK(passed.peakL == 0.0f);
    CHECK(passed.peakR == 0.0f);
    CHECK(passed.limiterGrDb == 0.0f);
}

TEST_CASE("A dragged-out WAV plays the sound's own tail and ends at zero", "[plugin][bounce]") {
    const auto frames = [](const std::vector<float>& audio) { return static_cast<int>(audio.size() / 2u); };
    const auto peakOver = [](const std::vector<float>& audio, int firstFrame, int lastFrame) {
        float peak = 0.0f;
        for (int f = firstFrame; f < lastFrame; ++f)
            peak = std::max({peak, std::abs(audio[static_cast<std::size_t>(f) * 2u]),
                             std::abs(audio[static_cast<std::size_t>(f) * 2u + 1u])});
        return peak;
    };
    const auto never = [] { return false; };
    constexpr int kHoldFrames = 96000; // a bar at 120 bpm

    ts::BounceRequest req;
    req.oversampling = 1;

    SECTION("a macro can stretch a 100 ms release") {
        CHECK(ts::renderBounce(req, [] { return true; }).empty());
        req.params[ts::ParamId::haloMix] = 0.0f;
        req.params[ts::ParamId::ampRelease] = 100.0f;
        req.params[ts::ParamId::macro1] = 1.0f;
        const int plain = frames(ts::renderBounce(req, never));
        req.routes[0] = {ts::ModSource::macro1, *ts::Matrix::destFor(ts::ParamId::ampRelease), 1.0f};
        const auto audio = ts::renderBounce(req, never);
        CHECK(plain == kHoldFrames + 26880); // 4.8 releases and 80 ms
        CHECK(frames(audio) > plain + 48000);
        CHECK(peakOver(audio, plain, plain + 2400) > 1.0e-3f);
        CHECK(audio.back() == 0.0f);
    }

    SECTION("a long Halo is kept for eight seconds and faded, not chopped") {
        req.params[ts::ParamId::haloMix] = 1.0f;
        req.params[ts::ParamId::haloDecay] = 6000.0f;
        const auto audio = ts::renderBounce(req, never);
        const int n = frames(audio);
        REQUIRE(n == kHoldFrames + 8 * 48000);
        const float before = peakOver(audio, n - 48000, n - 24000);
        REQUIRE(before > 1.0e-5f);
        CHECK(peakOver(audio, n - 256, n) < 0.01f * before);
        CHECK(audio[audio.size() - 2u] == 0.0f);
        CHECK(audio[audio.size() - 1u] == 0.0f);
    }

    SECTION("the factory's longest sounds die away before their files end") {
        for (const std::string stem :
             {"04-frozen-cathedral", "95-weather-station", "98-mirror-lake", "99-last-light-on-earth"}) {
            std::string error;
            const auto file = juce::File(TS_PRESET_DIR).getChildFile(juce::String(stem) + ".json");
            const auto preset = ts::parsePreset(file.loadFileAsString().toStdString(), &error);
            INFO(stem << " " << error);
            REQUIRE(preset.has_value());
            req.params = preset->params;
            req.routes = preset->routes;
            req.curves = preset->curves;
            const auto audio = ts::renderBounce(req, never);
            const int n = frames(audio);
            CHECK(peakOver(audio, n - 480, n) < 0.01f * peakOver(audio, 0, n));
            CHECK(audio.back() == 0.0f);
        }
    }
}

TEST_CASE("A dragged-out WAV plays at the song's tempo, slow or fast", "[plugin][bounce]") {
    ts::BounceRequest req;
    req.oversampling = 1;
    req.params[ts::ParamId::haloMix] = 0.0f;
    req.params[ts::ParamId::mod1On] = 1.0f;
    req.params[ts::ParamId::mod1Depth] = 1.0f;
    req.routes[0] = {ts::ModSource::mod1, *ts::Matrix::destFor(ts::ParamId::filterCutoff), 1.0f};
    for (const double bpm : {20.0, 50.0, 120.0, 400.0}) {
        INFO(bpm << " bpm");
        req.bpm = bpm;
        const auto file = ts::renderBounce(req, [] { return false; });

        ts::Engine song;
        song.prepare(req.sampleRate, 256);
        song.setRoutes(req.routes);
        song.setOversamplingOverride(1);
        song.noteOn(48, 0.86f);
        song.noteOn(55, 0.78f);
        song.noteOn(58, 0.76f);
        song.noteOn(62, 0.78f);
        std::array<float, 256> l{}, r{};
        float apart = 0.0f;
        for (int pos = 0; pos + 256 <= 72000; pos += 256) {
            song.process(req.params, {bpm, pos * bpm / 60.0 / req.sampleRate, true}, {}, l.data(), r.data(), 256);
            for (std::size_t i = 0; i < 256u; ++i)
                apart = std::max(apart, std::abs(l[i] - file[(static_cast<std::size_t>(pos) + i) * 2u]));
        }
        CHECK(apart < 1.0e-6f);
    }
}

TEST_CASE("A finished WAV is dropped once the host changes the sound, and made again if its file is gone",
          "[plugin][bounce]") {
    GuiSession s;
    ts::PluginModel model(*s.proc);
    hba::host::setParameter(*s.proc, "haloMix", 0.0f);
    const auto finish = [&model] {
        for (int tries = 0; tries < 400 && model.bounceState() == ts::ui::BounceState::rendering; ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        return model.bounceState() == ts::ui::BounceState::ready;
    };
    model.prepareWavBounce(true);
    REQUIRE(finish());
    const auto first = s.proc->bouncer.file();
    hba::host::setParameter(*s.proc, "filterCutoff", 900.0f);
    CHECK(model.bounceState() == ts::ui::BounceState::idle);

    model.prepareWavBounce(false);
    REQUIRE(finish());
    const auto second = s.proc->bouncer.file();
    CHECK(second != first);
    model.prepareWavBounce(false);
    CHECK(s.proc->bouncer.file() == second);

    REQUIRE(second.deleteFile());
    model.prepareWavBounce(false);
    REQUIRE(finish());
    CHECK(s.proc->bouncer.file().existsAsFile());
    s.proc->bouncer.file().deleteFile();
    first.deleteFile();
}

TEST_CASE("The dragged-out WAV plays the mod wheel where the player has it", "[plugin][bounce]") {
    GuiSession s;
    ts::PluginModel model(*s.proc);
    const auto faults = hba::host::probeWheelExport(
        *s.proc, model, static_cast<int>(ts::ModSource::wheel),
        {static_cast<int>(ts::ParamId::filterCutoff), static_cast<int>(ts::ParamId::ampAttack)});
    CHECK(faults == std::vector<std::string>{});
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<ts::PluginProcessor>();
    ts::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setTouchPlay(on, 0.5f, 0.5f, 60); }) == "");
}
