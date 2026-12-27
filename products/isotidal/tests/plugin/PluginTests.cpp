// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "so/ui/rays.h"
#include <hba/host/held_touch_probe.h>
#include <hba/host/test/mpe_probe.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/wheel_export_probe.h>
#include <catch2/catch_test_macros.hpp>
#include <set>

TEST_CASE("The host exposes 100 sounds with eight independent macro assignments") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<so::PluginProcessor>();
    REQUIRE(proc->getNumPrograms() == 100);
    REQUIRE(proc->presets.currentName() == "Tidal Glass");
    proc->prepareToPlay(48000., 64);
    juce::AudioBuffer<float> buffer(2, 64);
    juce::MidiBuffer midi;
    std::set<so::MacroNames> designs;
    for (int i = 0; i < 100; ++i) {
        proc->setCurrentProgram(i);
        CAPTURE(i, proc->presets.currentName());
        CHECK(proc->currentParams()[so::ParamId::scanDepth] == 1.f);
        proc->reset();
        midi.addEvent(juce::MidiMessage::noteOn(1, 48, .85f), 0);
        const auto names = proc->modulation.macroNames();
        CHECK(designs.insert(names).second);
        const auto routes = proc->modulation.routes();
        for (int m = 0; m < 8; ++m) {
            CHECK_FALSE(names[static_cast<std::size_t>(m)].empty());
            auto* param = proc->getParameters()[m];
            CAPTURE(m);
            REQUIRE(param->getValue() == 0.f);
            so::ModSends previous{};
            for (const float level : {.5f, 1.f, 0.f}) {
                param->setValueNotifyingHost(level);
                proc->processBlock(buffer, midi);
                const auto& report = proc->engine().telemetry();
                CAPTURE(level);
                CHECK(report.source[static_cast<std::size_t>(so::macroSource(m))] == level);
                bool moved = false;
                for (std::size_t slot = 0; slot < routes.size(); ++slot)
                    if (routes[slot].source == so::macroSource(m) && report.modSends[slot] != previous[slot])
                        moved = true;
                CHECK(moved);
                previous = report.modSends;
            }
        }
    }
}

TEST_CASE("Imported spectral frames survive Undo, Redo, A/B, presets and host sessions without external media") {
    using namespace so;
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    PluginModel model(*proc);
    std::vector<float> samples(24000);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = static_cast<float>(.5 * std::sin(double(i) * .03) + .23 * std::sin(double(i) * .09));
    const auto map = analyseAudio("Swell", samples, 48000.);
    REQUIRE(map.image);
    model.setImage(map.image);
    REQUIRE(model.image() == map.image);
    CHECK(model.get(ParamId::importMix) == 1.f);
    model.undo();
    CHECK_FALSE(model.image());
    CHECK(model.get(ParamId::importMix) == 0.f);
    model.redo();
    CHECK(model.image() == map.image);
    model.copyAB();
    model.setImage({});
    model.toggleAB();
    REQUIRE(model.image() == map.image);
    Preset preset;
    preset.image = model.image();
    const auto roundTrip = parsePreset(serializePreset(preset));
    REQUIRE(roundTrip);
    REQUIRE(roundTrip->image);
    CHECK(serializeImage(*roundTrip->image) == serializeImage(*map.image));
    juce::MemoryBlock state;
    proc->getStateInformation(state);
    constexpr char invalid[] = "invalid plug-in state";
    proc->setStateInformation(invalid, sizeof(invalid));
    juce::MemoryBlock after;
    proc->getStateInformation(after);
    REQUIRE(after == state);
    model.loadPreset(1);
    CHECK_FALSE(model.image());
    proc->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(model.image());
    CHECK(serializeImage(*model.image()) == serializeImage(*map.image));
}

TEST_CASE("Live receives musical controls with typed units and stable slot order") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<so::PluginProcessor>();
    proc->prepareToPlay(48000, 128);
    CHECK(proc->getLatencySamples() == so::Engine::latencyForOversampling(1));
    REQUIRE(proc->getParameters().size() == static_cast<int>(so::kParamCount) + hba::core::kDepthSlots);
    for (int index = 0; index < static_cast<int>(so::kParamCount); ++index) {
        const auto& row = so::kParams[static_cast<std::size_t>(index)];
        auto* parameter = proc->state.getParameter(std::string(row.key));
        REQUIRE(parameter == proc->getParameters()[index]);
        CHECK(parameter->isAutomatable() == so::kParams[static_cast<std::size_t>(index)].automatable);
    }
    auto* cutoff = proc->state.getParameter("cutoff");
    CHECK(std::abs(cutoff->convertFrom0to1(cutoff->getValueForText("2.4 kHz")) - 2400.f) < 1.f);
    auto* attack = proc->state.getParameter("ampAttack");
    CHECK(std::abs(attack->convertFrom0to1(attack->getValueForText("350 ms")) - 350.f) < .1f);
    auto* prism = proc->state.getParameter("prism");
    CHECK(std::abs(prism->convertFrom0to1(prism->getValueForText("64%")) - .64f) < .001f);
}

TEST_CASE("Isotidal RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto make = [] { return std::make_unique<so::PluginProcessor>(); };

    hba::host::BounceSetup setup;
    setup.liveStep = 0; // 1x live
    setup.frames = 16384;
    setup.note = 81;
    setup.patch = [](juce::AudioProcessor& proc) {
        hba::host::setParameter(proc, "prism", .6f);
        hba::host::setParameter(proc, "cutoff", 18500.f);
        hba::host::setParameter(proc, "tilt", .45f);
        hba::host::setParameter(proc, "breath", .35f);
        hba::host::setParameter(proc, "chorusMix", 0.0f);
        hba::host::setParameter(proc, "phaserMix", 0.0f);
        hba::host::setParameter(proc, "echoMix", 0.0f);
        hba::host::setParameter(proc, "ampAttack", 2.0f);
    };

    const double f0 = 440.0 * std::pow(2.0, (static_cast<double>(setup.note) - 69.0) / 12.0);
    const auto found = hba::host::compareRenderQuality(make, setup, /*onRender=*/2, f0, 4096);
    REQUIRE(found.finite);
    REQUIRE(found.liveUntouched);
    REQUIRE(found.asLiveBouncesLive);
    REQUIRE(found.bounceIsThatStep);
    REQUIRE(found.switchesBack);
    REQUIRE(found.liveLatency == 0);
    REQUIRE(found.bounceLatency == so::Engine::latencyForOversampling(4));
    REQUIRE(found.differenceDb > -90.0);

    const auto session = hba::host::checkRenderQualitySession(make, /*step=*/2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Host playback keeps the 8 kHz boundary") {
    using namespace so;
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    proc->prepareToPlay(8000., 128);
    juce::AudioBuffer<float> buffer(2, 128);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 69, .8f), 0);
    proc->processBlock(buffer, midi);
    const auto& frame = proc->engine().telemetry();
    REQUIRE(frame.sampleRate == 8000.f);
    CHECK(std::abs(frame.fundamentalHz - 440.f) < .01f);
}

TEST_CASE("Library fingerprints distinguish patches without changing the playing voice") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<so::PluginProcessor>();
    so::PluginModel model(*proc);
    proc->prepareToPlay(48000., 128);
    juce::AudioBuffer<float> buffer(2, 128);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 57, .83f), 0);
    proc->processBlock(buffer, midi);
    const auto playing = proc->engine().telemetry().harmonics;
    std::set<std::array<float, 24>> prints;
    for (int i : {0, 10, 35, 66}) {
        std::uint64_t key{};
        std::function<std::array<float, 24>()> job;
        REQUIRE(model.presetPrint(i, key, job));
        auto bars = job();
        REQUIRE(prints.insert(bars).second);
        CHECK(*std::max_element(bars.begin(), bars.end()) > .5f);
        CHECK(proc->engine().telemetry().harmonics == playing);
    }
}

TEST_CASE("A held pitch wheel follows Bend and RPN range changes without another wheel event", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<so::PluginProcessor>();
    proc->prepareToPlay(48000., 128);
    juce::AudioBuffer<float> buffer(2, 128);
    juce::MidiBuffer midi;
    auto play = [&](int semitones) {
        proc->processBlock(buffer, midi);
        const auto& frame = proc->engine().telemetry();
        CAPTURE(semitones, frame.fundamentalHz);
        CHECK(std::abs(frame.fundamentalHz - 440.f * std::exp2(static_cast<float>(semitones) / 12.f)) < .01f);
        CHECK(frame.source[static_cast<std::size_t>(so::ModSource::bend)] == 1.f);
    };
    auto range = [&](int channel, int semitones) {
        midi.addEvent(juce::MidiMessage::controllerEvent(channel, 101, 0), 0);
        midi.addEvent(juce::MidiMessage::controllerEvent(channel, 100, 0), 0);
        midi.addEvent(juce::MidiMessage::controllerEvent(channel, 6, semitones), 0);
    };
    SECTION("Master") {
        midi.addEvent(juce::MidiMessage::noteOn(1, 69, .8f), 0);
        midi.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 0);
        play(2);
        hba::host::setParameter(*proc, "bendRange", 2.f);
        play(12);
        range(1, 7);
        play(7);
    }
    SECTION("Member") {
        proc->mpe.set(true);
        midi.addEvent(juce::MidiMessage::noteOn(2, 69, .8f), 0);
        midi.addEvent(juce::MidiMessage::pitchWheel(2, 16383), 0);
        play(48);
        range(3, 12);
        play(12);
    }
}

TEST_CASE("An active Hold follows host reconfiguration and ends with the editor", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<so::PluginProcessor>();
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, 128);
    auto voices = [&] {
        proc->processBlock(buffer, midi);
        return proc->engine().telemetry().activeVoices;
    };
    proc->prepareToPlay(48000., 128);
    {
        so::PluginModel model(*proc);
        model.setTouchPlay(true, 41, 1);
        REQUIRE(voices() == 4);
        proc->reset();
        CHECK(voices() == 4);
        proc->prepareToPlay(44100., 128);
        CHECK(voices() == 4);
    }
    proc->reset();
    CHECK(voices() == 0);
}

TEST_CASE("The field reads the visible partial under the pointer after bending and stretching", "[plugin]") {
    so::PartialFrame frame;
    frame.fundamentalHz = 100.f;
    frame.count = 10;
    frame.frequencyHz[7] = 100.f * std::pow(8.f, 1.11f);
    frame.frequencyHz[9] = 100.f * std::pow(10.f, 1.11f);
    frame.harmonics[7] = frame.harmonics[9] = 1.f;
    const so::ui::RayField field{frame, 900.f, 215.f, .8f, .7f};
    const auto eighth = field.ray(7);
    CHECK(field.nearest(333.f, 200.f, 8.f) == 7);
    CHECK(field.nearest(eighth.x(.5f), 100.f, 8.f) == 7);
    CHECK(field.nearest(300.f, 0.f, 8.f) == 7);
    frame.harmonics[7] = 0.f;
    CHECK(field.nearest(333.f, 200.f, 8.f) == -1);
}

TEST_CASE("MPE sustain and panic belong to the sending member", "[plugin][mpe]") {
    hba::host::test::probeMemberIsolation<so::PluginProcessor>();
}

TEST_CASE("The dragged-out WAV plays the mod wheel where the player has it", "[plugin][bounce]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<so::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    so::PluginModel model(*proc);
    const auto faults =
        hba::host::probeWheelExport(*proc, model, static_cast<int>(so::ModSource::wheel),
                                    {static_cast<int>(so::ParamId::cutoff), static_cast<int>(so::ParamId::ampAttack)});
    CHECK(faults == std::vector<std::string>{});
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<so::PluginProcessor>();
    so::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setTouchPlay(on, 60); }) == "");
}
