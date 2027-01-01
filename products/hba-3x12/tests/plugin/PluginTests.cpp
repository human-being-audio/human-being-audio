// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <hba/host/pending_wav.h>
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/held_touch_probe.h>
#include <hba/host/test/mpe_probe.h>
#include <hba/host/model_edits.h>
#include <hba/host/message_thread.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/host_transport.h>
#include <hba/host/wheel_export_probe.h>
#include <hba/kit/shell.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <thread>
#include <string>
#include <vector>

namespace {
struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<hx::PluginProcessor> proc = std::make_unique<hx::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};
} // namespace

TEST_CASE("HBA-3X12 exposes musical controls, honest latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable == hx::kAutomatableCount + hba::core::kDepthSlots);
    REQUIRE(p.getLatencySamples() == hx::Engine::latencyForOversampling(2));
    REQUIRE(p.acceptsMidi());
    REQUIRE_FALSE(p.producesMidi());
    REQUIRE(p.getTailLengthSeconds() > 0.05);

    // Host-typed parameter text parsing round-trips cleanly via getValueForText().
    auto* cutoff = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("filt1Cutoff"));
    REQUIRE(cutoff != nullptr);
    const float norm1k = cutoff->getValueForText("1000 Hz");
    REQUIRE(std::abs(cutoff->convertFrom0to1(norm1k) - 1000.0f) < 5.0f);

    auto* echoMs = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("echoTime"));
    REQUIRE(echoMs != nullptr);
    const float norm240 = echoMs->getValueForText("240 ms");
    REQUIRE(std::abs(echoMs->convertFrom0to1(norm240) - 240.0f) < 2.0f);

    juce::AudioProcessor::BusesLayout stereo;
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(p.isBusesLayoutSupported(stereo));

    juce::AudioProcessor::BusesLayout mono;
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    REQUIRE(p.isBusesLayoutSupported(mono));
}

TEST_CASE("HBA-3X12 state recalls parameters, routes, curves, MPE, and renderQuality", "[plugin]") {
    GuiSession s;
    auto& p1 = *s.proc;
    hx::PluginModel m1(p1);

    m1.begin(hx::ParamId::filt1Cutoff);
    m1.set(hx::ParamId::filt1Cutoff, 1180.0f);
    m1.end(hx::ParamId::filt1Cutoff);

    m1.begin(hx::ParamId::shear);
    m1.set(hx::ParamId::shear, 0.54f);
    m1.end(hx::ParamId::shear);

    p1.mpe.set(true);
    p1.renderQuality.set(2);

    const auto edits = hba::host::editModel(m1);
    REQUIRE(hba::host::missingEdits(m1, edits).empty());

    juce::MemoryBlock stateBytes;
    p1.getStateInformation(stateBytes);
    REQUIRE(stateBytes.getSize() > 100u);

    auto p2 = std::make_unique<hx::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));
    CHECK(hba::host::missingEdits(hx::PluginModel(*p2), edits).empty());

    REQUIRE(std::abs(p2->currentParams()[hx::ParamId::filt1Cutoff] - 1180.0f) < 2.5f);
    REQUIRE(std::abs(p2->currentParams()[hx::ParamId::shear] - 0.54f) < 0.01f);
    REQUIRE(p2->mpe.on());
    REQUIRE(p2->renderQuality.step() == 2);
}

TEST_CASE("HBA-3X12 MIDI Learn refuses CC1, CC64, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("HBA-3X12 RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto make = [] { return std::make_unique<hx::PluginProcessor>(); };

    hba::host::BounceSetup setup;
    setup.liveStep = 0; // 1x live
    setup.frames = 16384;
    setup.note = 93; // A6 (1760 Hz) — reveals 4x harmonics and ADAA1 shaper oversampling cleanly
    setup.patch = [](juce::AudioProcessor& proc) {
        hba::host::setParameter(proc, "oscAShape", 0.33f);
        hba::host::setParameter(proc, "shear", 0.65f);
        hba::host::setParameter(proc, "driveMode", static_cast<float>(hx::DriveMode::waveWrap));
        hba::host::setParameter(proc, "driveAmt", 0.72f);
        hba::host::setParameter(proc, "filt1Cutoff", 9600.0f);
        hba::host::setParameter(proc, "filt1Res", 0.35f);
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
    REQUIRE(found.bounceLatency == hx::Engine::latencyForOversampling(4));
    REQUIRE(found.differenceDb > -90.0);

    const auto session = hba::host::checkRenderQualitySession(make, /*step=*/2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("HBA-3X12 Bouncer renders stereo drag-out WAV stem cleanly", "[plugin]") {
    GuiSession s;
    hx::BounceRequest req;
    req.params = s.proc->currentParams();
    req.routes = s.proc->modulation.routes();
    req.curves = s.proc->curves.all();
    req.sampleRate = 48000.0;
    req.bpm = 172.0;
    req.barQuarters = 3.5;
    req.params[hx::ParamId::ampRelease] = 4400.f;
    req.oversampling = 1;
    REQUIRE(s.proc->bouncer.start(req, "Init"));

    for (int tries = 0; tries < 200 && s.proc->bouncer.state() == hx::ui::BounceState::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(s.proc->bouncer.state() == hx::ui::BounceState::ready);
    const auto file = s.proc->bouncer.file();
    REQUIRE(file.existsAsFile());
    // One 7/8 bar and a long release must survive the offline job.
    REQUIRE(file.getSize() > std::llround((3.5 * 60.0 / 172.0 + 3.5) * 48000.0 * 8));
    auto data = file.createInputStream();
    REQUIRE(data);
    REQUIRE(data->setPosition(file.getSize() - 8));
    CHECK(data->readFloat() == 0.f);
    CHECK(data->readFloat() == 0.f);
    file.deleteFile();
}

TEST_CASE("HBA-3X12 PluginEditor constructs and destroys cleanly", "[plugin]") {
    GuiSession s;
    std::unique_ptr<juce::AudioProcessorEditor> ed(s.proc->createEditor());
    REQUIRE(ed != nullptr);
    REQUIRE(ed->getWidth() > 400);
    REQUIRE(ed->getHeight() > 300);
}

TEST_CASE("With its deck put away, the editor's stage gives every control a finger's room at every iPad's width",
          "[plugin][touch]") {
    // What an iPad shows above a playing surface. Upright, then on its side: the mini, the 11-inch, the 13-inch.
    const int width = GENERATE(744, 820, 834, 1024, 1032, 1133, 1180, 1210, 1376);
    CAPTURE(width);
    GuiSession s;
    hx::PluginModel model(*s.proc);
    hx::ui::Editor editor(model);
    hba::kit::Shell& shell = editor.shell();
    shell.setTouch(true);
    editor.showDeck(false);
    const float scale = static_cast<float>(width) / static_cast<float>(hx::ui::kDefaultWidth);
    shell.openOffscreen(width, editor.heightWithoutDeck() * width / hx::ui::kDefaultWidth);
    shell.advance(20);
    // Under 1000 points across, the studio's top bar and macro bar are themselves lower than a finger.
    const float bars = width < 1000 ? 38.0f : 44.0f;
    const float stageTop = 56.0f * scale, stageFoot = (56.0f + 411.0f) * scale;
    std::string tooSmall;
    for (const auto& target : shell.host().touch().smallTargets(44.0f)) {
        const float middle = target.control->positionInWindow().y + 0.5f * target.control->height();
        if (target.largest < (middle > stageTop && middle < stageFoot ? 44.0f : bars))
            tooSmall += target.control->name() + " (" + std::to_string(static_cast<int>(target.largest)) + ")  ";
    }
    CHECK(tooSmall == "");
}

TEST_CASE("HBA-3X12 handles prime/odd block sizes, mono bus downmix, bypass, and off-thread state load", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    p.prepareToPlay(48000.0, 512);

    // 1. Prime/odd stereo block sizes with mid-block MIDI events
    double stereoEnergy = 0.0;
    for (int sz : {1, 7, 31, 32, 33, 64, 513, 1024}) {
        juce::AudioBuffer<float> buf(2, sz);
        buf.clear();
        juce::MidiBuffer midi;
        if (sz == 1)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.85f), 0);
        else if (sz == 31)
            midi.addEvent(juce::MidiMessage::noteOn(1, 67, 0.80f), 13);
        p.processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch) {
            for (int i = 0; i < sz; ++i) {
                const float v = buf.getSample(ch, i);
                REQUIRE(std::isfinite(v));
                stereoEnergy += static_cast<double>(v) * v;
            }
        }
    }
    REQUIRE(stereoEnergy > 0.05);

    // 2. processBlockBypassed clears/passes safely without crashing
    {
        juce::AudioBuffer<float> bypassBuf(2, 64);
        bypassBuf.clear();
        juce::MidiBuffer midi;
        p.processBlockBypassed(bypassBuf, midi);
        for (int i = 0; i < 64; ++i)
            REQUIRE(std::isfinite(bypassBuf.getSample(0, i)));
    }

    // 3. Mono output bus (including block larger than monoScratchR_ = 2048 to exercise chunking)
    {
        juce::AudioBuffer<float> monoBuf(1, 3072);
        monoBuf.clear();
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.90f), 0);
        p.processBlock(monoBuf, midi);
        double monoEnergy = 0.0;
        for (int i = 0; i < 3072; ++i) {
            const float v = monoBuf.getSample(0, i);
            REQUIRE(std::isfinite(v));
            monoEnergy += static_cast<double>(v) * v;
        }
        REQUIRE(monoEnergy > 0.05);
        const auto meter = p.telemetry.read();
        CHECK(meter.peakL == monoBuf.getMagnitude(0, 0, 3072));
        CHECK(meter.peakR == meter.peakL);
        CHECK(meter.stereoCorr == 1.f);
    }

    // 4. Off-thread state load with changed quality (1x -> 4x) and renderQuality must defer latency sync safely
    auto src = std::make_unique<hx::PluginProcessor>();
    src->prepareToPlay(48000.0, 512);
    hba::host::setParameter(*src, "quality", 2.0f); // 4x oversampling
    src->renderQuality.set(2);
    juce::MemoryBlock bytes;
    src->getStateInformation(bytes);
    REQUIRE(bytes.getSize() > 64u);

    hba::host::setParameter(p, "quality", 0.0f); // 1x oversampling (latency = 0)
    p.renderQuality.set(hba::core::kRenderAsLive);
    REQUIRE(p.getLatencySamples() == 0);

    std::thread worker([&] { p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize())); });
    worker.join();
    // Latency stays deferred off the worker thread and changes on the message thread.
    REQUIRE(p.getLatencySamples() == 0);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return p.getLatencySamples() != 0; }));
    REQUIRE(p.renderQuality.step() == 2);
    REQUIRE(p.getLatencySamples() == hx::Engine::latencyForOversampling(4));
}

TEST_CASE("HBA-3X12 HostPrograms, Undo/Redo, A/B, and state-load reset/defaults work end to end",
          "[plugin][programs]") {
    GuiSession s;
    auto& p = *s.proc;
    REQUIRE(p.getNumPrograms() == static_cast<int>(hba::product::programs.size()));
    REQUIRE(p.getNumPrograms() >= 6);
    CHECK(p.getProgramName(0).toStdString() == "Night Ferry");
    CHECK(p.getProgramName(-1).isEmpty());
    CHECK(p.getProgramName(p.getNumPrograms()).isEmpty());

    REQUIRE(p.presets.all().size() > 5);
    const hx::Preset p5 = p.presets.all()[5];
    CHECK(p.getProgramName(5).toStdString() == p5.name);
    p.setCurrentProgram(5);
    CHECK(p.getCurrentProgram() == 5);
    CHECK(p.presets.currentName() == p5.name);
    CHECK(p.currentParams()[hx::ParamId::filt1Cutoff] ==
          Catch::Approx(p5.params[hx::ParamId::filt1Cutoff]).epsilon(1e-2f));

    // Undo/Redo and A/B history
    hx::PluginModel m(p);
    const float before = m.get(hx::ParamId::filt1Cutoff);
    m.begin(hx::ParamId::filt1Cutoff);
    m.set(hx::ParamId::filt1Cutoff, 620.0f);
    m.end(hx::ParamId::filt1Cutoff);
    REQUIRE(m.canUndo());
    CHECK(m.get(hx::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));
    m.undo();
    CHECK(m.get(hx::ParamId::filt1Cutoff) == Catch::Approx(before).margin(2.0f));
    REQUIRE(m.canRedo());
    m.redo();
    CHECK(m.get(hx::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));

    m.toggleAB();
    CHECK(m.isSlotB());
    m.begin(hx::ParamId::filt1Cutoff);
    m.set(hx::ParamId::filt1Cutoff, 3100.0f);
    m.end(hx::ParamId::filt1Cutoff);
    m.toggleAB();
    CHECK_FALSE(m.isSlotB());
    CHECK(m.get(hx::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));

    // Every modulation destination appears in destGroupOrder() and no group is empty
    const auto groups = m.destGroupOrder();
    const auto dests = m.destinations();
    for (int d : dests) {
        const auto g = std::string(m.destGroup(d));
        CHECK(std::find(groups.begin(), groups.end(), g) != groups.end());
    }
    for (const auto& g : groups) {
        bool hasAny = false;
        for (int d : dests)
            if (m.destGroup(d) == g)
                hasAny = true;
        INFO("group=" << g);
        CHECK(hasAny);
    }

    // setStateInformation resets Undo/Redo & A/B and fills missing parameters with defaults
    juce::ValueTree partial("HBA3X12");
    juce::ValueTree onlyOne("PARAM");
    onlyOne.setProperty("id", "shear", nullptr);
    onlyOne.setProperty("value", 0.77f, nullptr);
    partial.appendChild(onlyOne, nullptr);
    juce::MemoryBlock bytes;
    if (const auto xml = partial.createXml())
        juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
    p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));

    CHECK_FALSE(m.canUndo());
    CHECK_FALSE(m.canRedo());
    CHECK_FALSE(m.isSlotB());
    CHECK(p.currentParams()[hx::ParamId::shear] == Catch::Approx(0.77f).margin(0.01f));
    CHECK(p.currentParams()[hx::ParamId::filt1Cutoff] ==
          Catch::Approx(hx::spec(hx::ParamId::filt1Cutoff).def).margin(2.0f));
}

TEST_CASE("HBA-3X12 keeps the host bar origin through tempo and meter changes", "[plugin]") {
    struct Meter final : juce::AudioPlayHead {
        juce::Optional<PositionInfo> getPosition() const override { return position; }
        PositionInfo position;
    } head;
    head.position.setIsPlaying(true);
    head.position.setBpm(172.0);
    head.position.setPpqPosition(25.75);
    head.position.setPpqPositionOfLastBarStart(24.5);
    head.position.setTimeSignature(juce::AudioPlayHead::TimeSignature{7, 8});
    hx::Transport transport;
    REQUIRE(hba::host::readHostTransport(&head, transport, 48000.0, 512));
    CHECK(transport.barStart == 24.5);
    CHECK(transport.barQuarters == 3.5);
    CHECK(transport.ppq == 25.75);
    CHECK(transport.blockSeconds == 512 / 48000.0);
    CHECK(transport.playing);
    CHECK(transport.bpm == 172.0);
}

TEST_CASE("Host automation retires a completed drag-out render", "[plugin]") {
    GuiSession s;
    hx::PluginModel model(*s.proc);
    model.prepareWavBounce(true);
    for (int attempt = 0; attempt < 400 && model.bounceState() == hx::ui::BounceState::rendering; ++attempt)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(model.bounceState() == hx::ui::BounceState::ready);
    const auto file = s.proc->bouncer.file();
    hba::host::setParameter(*s.proc, "midRate", 13.f);
    CHECK(model.bounceState() == hx::ui::BounceState::idle);
    file.deleteFile();
}
TEST_CASE("MIDI release during bypass leaves no hanging notes", "[plugin]") {
    GuiSession s;
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buf(2, 256);
    midi.addEvent(juce::MidiMessage::noteOn(1, 41, .85f), 0);
    s.proc->processBlock(buf, midi);
    REQUIRE(s.proc->engine().telemetry().activeVoices > 0);
    midi.addEvent(juce::MidiMessage::noteOff(1, 41), 0);
    s.proc->processBlockBypassed(buf, midi);
    CHECK(buf.getMagnitude(0, 256) == 0.f);
    midi.clear();
    for (int i = 0; i < 500; ++i)
        s.proc->processBlock(buf, midi);
    CHECK(s.proc->engine().telemetry().activeVoices == 0);
}

TEST_CASE("HBA-3X12 plays what its editor plays, a finger a member channel, and hears it unheard through a bypass",
          "[plugin][mpe][bypass]") {
    GuiSession s;
    auto& p = *s.proc;
    p.mpe.set(true);
    hba::host::setParameter(p, "echoMix", 0.0f);
    hba::host::setParameter(p, "ampRelease", 10.0f);
    const auto energy = [&p](int blocks) {
        double sum = 0.0;
        for (int block = 0; block < blocks; ++block) {
            juce::AudioBuffer<float> buffer(2, 256);
            buffer.clear();
            juce::MidiBuffer midi;
            p.processBlock(buffer, midi);
            for (int i = 0; i < 256; ++i)
                sum += static_cast<double>(buffer.getSample(0, i)) * buffer.getSample(0, i);
        }
        return sum;
    };
    REQUIRE(energy(8) < 1.0e-9);

    // The surface's order for a finger on member channel 2: bend, slide, note.
    REQUIRE(p.played.push(0xe1, 0x00, 0x40));
    REQUIRE(p.played.push(0xb1, 74, 64));
    REQUIRE(p.played.push(0x91, 60, 100));
    CHECK(energy(16) > 0.05);
    REQUIRE(p.played.push(0x81, 60, 0));
    (void)energy(60);
    CHECK(energy(8) < 1.0e-9);

    // A finger that came down and lifted while the host bypassed the plug-in is never heard.
    juce::AudioBuffer<float> bypassed(2, 256);
    juce::MidiBuffer none;
    double heard = 0.0;
    const auto bypass = [&](int blocks) {
        for (int block = 0; block < blocks; ++block) {
            p.processBlockBypassed(bypassed, none);
            heard += static_cast<double>(bypassed.getMagnitude(0, 256));
        }
    };
    REQUIRE(p.played.push(0x91, 60, 100));
    bypass(4);
    REQUIRE(p.played.push(0x81, 60, 0));
    bypass(60);
    CHECK(energy(8) < 1.0e-9);

    // One still down when the bypass ends is heard from there, as a host's key is.
    REQUIRE(p.played.push(0x91, 60, 100));
    bypass(4);
    CHECK(energy(8) > 0.01);

    // It lifts in a block with no samples: the note ends all the same.
    REQUIRE(p.played.push(0x81, 60, 0));
    juce::AudioBuffer<float> empty(2, 0);
    p.processBlock(empty, none);
    (void)energy(60);
    CHECK(energy(8) < 1.0e-9);
    CHECK(heard == 0.0);
}

TEST_CASE("A note whose release the editor's queue lost does not hang", "[plugin][mpe]") {
    GuiSession s;
    auto& p = *s.proc;
    hba::host::setParameter(p, "echoMix", 0.0f);
    hba::host::setParameter(p, "ampRelease", 10.0f);
    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    REQUIRE(p.played.push(0x90, 60, 100));
    p.processBlock(buffer, midi);
    while (p.played.push(0xe0, 0x00, 0x40)) // the host has stopped the audio: nothing drains
        ;
    REQUIRE_FALSE(p.played.push(0x80, 60, 0));
    for (int block = 0; block < 60; ++block)
        p.processBlock(buffer, midi);
    CHECK(buffer.getMagnitude(0, 256) < 1.0e-5f);
}

TEST_CASE("MPE pressure, reset and all-notes-off belong to the sending member", "[plugin][mpe]") {
    GuiSession s;
    auto& p = *s.proc;
    p.mpe.set(true);
    juce::AudioBuffer<float> block(2, 128);
    juce::MidiBuffer midi;
    const auto pressure = [&] {
        p.processBlock(block, midi);
        return p.engine().telemetry().source[static_cast<std::size_t>(hx::ModSource::pressure)];
    };
    hba::host::setParameter(p, "voiceMode", static_cast<float>(hx::VoiceMode::legato));
    midi.addEvent(juce::MidiMessage::noteOn(2, 60, 0.7f), 0);
    midi.addEvent(juce::MidiMessage::noteOn(3, 60, 0.8f), 16);
    midi.addEvent(juce::MidiMessage::aftertouchChange(2, 60, 127), 32);
    CHECK(pressure() == 0.f);
    midi.addEvent(juce::MidiMessage::aftertouchChange(3, 60, 64), 0);
    CHECK(pressure() == Catch::Approx(64.f / 127.f));
    midi.addEvent(juce::MidiMessage::controllerEvent(3, 121, 0), 0);
    CHECK(pressure() == 0.f);
    midi.addEvent(juce::MidiMessage::allNotesOff(3), 0);
    CHECK(pressure() == 1.f);
}

TEST_CASE("A new MPE session starts centered after switching off a bent member", "[plugin][mpe]") {
    GuiSession s;
    auto& p = *s.proc;
    p.mpe.set(true);
    juce::AudioBuffer<float> block(2, 128);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::pitchWheel(3, 16383), 0);
    midi.addEvent(juce::MidiMessage::channelPressureChange(3, 127), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(3, 74, 127), 0);
    midi.addEvent(juce::MidiMessage::noteOn(3, 60, .8f), 0);
    p.processBlock(block, midi);
    const auto& src = p.engine().telemetry().source;
    REQUIRE(src[static_cast<std::size_t>(hx::ModSource::bend)] == 1.f);
    p.mpe.set(false);
    p.processBlock(block, midi);
    p.mpe.set(true);
    midi.addEvent(juce::MidiMessage::noteOn(3, 64, .8f), 0);
    p.processBlock(block, midi);
    CHECK(src[static_cast<std::size_t>(hx::ModSource::bend)] == 0.f);
    CHECK(src[static_cast<std::size_t>(hx::ModSource::pressure)] == 0.f);
    CHECK(src[static_cast<std::size_t>(hx::ModSource::slide)] == 0.f);
}

TEST_CASE("Tempo-only play heads advance the clocks between blocks and reacquire a supplied downbeat", "[plugin]") {
    struct Head final : juce::AudioPlayHead {
        juce::Optional<PositionInfo> getPosition() const override { return position; }
        PositionInfo position;
    } head;
    GuiSession s;
    auto& p = *s.proc;
    head.position.setIsPlaying(true);
    head.position.setBpm(150.);
    head.position.setTimeSignature(juce::AudioPlayHead::TimeSignature{7, 8});
    p.setPlayHead(&head);
    juce::AudioBuffer<float> block(2, 128);
    juce::MidiBuffer midi;
    const auto step = [&] {
        p.processBlock(block, midi);
        return p.engine().telemetry().barPhase;
    };
    const double advance = 128. * 150. / (60. * 48000. * 3.5);
    CHECK(step() == Catch::Approx(advance));
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.7f), 42);
    CHECK(step() == Catch::Approx(2. * advance));
    head.position.setPpqPosition(25.75);
    head.position.setPpqPositionOfLastBarStart(24.);
    CHECK(step() == Catch::Approx(0.5 + advance));
    head.position.setPpqPosition(std::numeric_limits<double>::quiet_NaN());
    CHECK(step() == Catch::Approx(0.5 + 2. * advance));
    head.position.setPpqPosition(27.5);
    head.position.setPpqPositionOfLastBarStart(27.5);
    CHECK(step() == Catch::Approx(advance));
    p.setPlayHead(nullptr);
}

TEST_CASE("Stereo meters cover the host buffer when MIDI splits off its last sample", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    hba::host::setParameter(p, "width", 1.f);
    hba::host::setParameter(p, "oscAShape", 1.f);
    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, .85f), 0);
    for (int i = 0; i < 25; ++i)
        p.processBlock(buffer, midi);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 50), 255);
    p.processBlock(buffer, midi);
    const auto meter = p.telemetry.read();
    double ll = 0., lr = 0., rr = 0.;
    for (int i = 0; i < buffer.getNumSamples(); ++i) {
        const double l = buffer.getSample(0, i), r = buffer.getSample(1, i);
        ll += l * l;
        lr += l * r;
        rr += r * r;
    }
    REQUIRE(ll * rr > 1.e-12);
    const auto correlation = lr / std::sqrt(ll * rr);
    REQUIRE(std::abs(correlation) < 0.999);
    CHECK(meter.stereoCorr == Catch::Approx(correlation).margin(1.e-6));
    CHECK(meter.peakL == buffer.getMagnitude(0, 0, buffer.getNumSamples()));
    CHECK(meter.peakR == buffer.getMagnitude(1, 0, buffer.getNumSamples()));

    p.processBlockBypassed(buffer, midi);
    const auto silent = p.telemetry.read();
    CHECK(silent.peakL == 0.f);
    CHECK(silent.peakR == 0.f);
    CHECK(silent.limiterGrDb == 0.f);
    CHECK(buffer.getMagnitude(0, buffer.getNumSamples()) == 0.f);
    REQUIRE(silent.activeVoices > 0);
}

TEST_CASE("Every HBA-3X12 ARP voice has a matching four-bar MIDI phrase that releases every key", "[plugin][arp]") {
    const juce::File presets(HX_PRESET_DIR);
    const auto midi = presets.getSiblingFile("midi");
    int pairs = 0;
    for (const auto& patch : presets.findChildFiles(juce::File::findFiles, false, "*.json")) {
        const auto json = juce::JSON::parse(patch);
        if (json["category"].toString() != "ARP")
            continue;
        const auto file = midi.getChildFile(patch.getFileNameWithoutExtension() + ".mid");
        INFO(file.getFullPathName().toStdString());
        juce::FileInputStream stream(file);
        REQUIRE(stream.openedOk());
        juce::MidiFile clip;
        REQUIRE(clip.readFrom(stream));
        REQUIRE(clip.getNumTracks() == 1);
        REQUIRE(clip.getTimeFormat() > 0);
        REQUIRE(clip.getLastTimestamp() == 16 * clip.getTimeFormat());
        std::array<bool, 128> held{};
        const auto* track = clip.getTrack(0);
        int attacks = 0;
        for (int i = 0; i < track->getNumEvents(); ++i) {
            const auto& msg = track->getEventPointer(i)->message;
            if (msg.isTrackNameEvent())
                REQUIRE(msg.getTextFromTextMetaEvent() == "HBA-3X12 - " + json["name"].toString());
            if (!msg.isNoteOnOrOff())
                continue;
            auto& down = held[static_cast<size_t>(msg.getNoteNumber())];
            REQUIRE(down != msg.isNoteOn());
            down = msg.isNoteOn();
            if (down)
                ++attacks;
        }
        REQUIRE(attacks >= 16);
        for (auto down : held)
            REQUIRE_FALSE(down);
        ++pairs;
    }
    REQUIRE(pairs >= 4);
    REQUIRE(midi.getNumberOfChildFiles(juce::File::findFiles, "*.mid") == pairs);
}

TEST_CASE("Arpeggiator recalls the new session and never leaks into a pre-arp session", "[plugin][arpeggiator]") {
    GuiSession s;
    auto& p = *s.proc;
    auto old = p.state.copyState();
    for (const auto& row : hx::kParams) {
        if (row.section != hx::Section::arp && row.section != hx::Section::vowel)
            continue;
        const auto param = old.getChildWithProperty("id", juce::String(row.key.data()));
        REQUIRE(param.isValid());
        old.removeChild(param, nullptr);
    }
    juce::MemoryBlock before, after;
    juce::AudioProcessor::copyXmlToBinary(*old.createXml(), before);
    hba::host::setParameter(p, "arpMode", 3.f);
    hba::host::setParameter(p, "arpGate", .37f);
    hba::host::setParameter(p, "arpLatch", 1.f);
    hba::host::setParameter(p, "arpLength", 6.f);
    hba::host::setParameter(p, "arpStep5", 0.f);
    hba::host::setParameter(p, "vowelMix", .85f);
    p.getStateInformation(after);
    p.setStateInformation(before.getData(), static_cast<int>(before.getSize()));
    for (const auto& row : hx::kParams)
        if (row.section == hx::Section::arp || row.section == hx::Section::vowel)
            CHECK(p.currentParams()[row.id] == Catch::Approx(row.def));
    p.setStateInformation(after.getData(), static_cast<int>(after.getSize()));
    CHECK(p.currentParams().choice(hx::ParamId::arpMode) == 3);
    CHECK(p.currentParams()[hx::ParamId::arpGate] == Catch::Approx(.37f));
    CHECK(p.currentParams().on(hx::ParamId::arpLatch));
    CHECK(p.currentParams().choice(hx::ParamId::arpLength) == 6);
    CHECK(p.currentParams().choice(hx::ParamId::arpStep5) == 0);
    CHECK(p.currentParams()[hx::ParamId::vowelMix] == Catch::Approx(.85f));
}

TEST_CASE("Arp chords survive split host MIDI blocks and their releases survive empty bypass flushes",
          "[plugin][arpeggiator]") {
    GuiSession s;
    auto& p = *s.proc;
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> output(2, 256), empty(2, 0);
    hba::host::setParameter(p, "arpMode", 2.f);
    midi.addEvent(juce::MidiMessage::noteOn(1, 48, .72f), 127);
    midi.addEvent(juce::MidiMessage::noteOn(1, 61, .60f), 127);
    p.processBlock(output, midi);
    REQUIRE(p.engine().telemetry().arp.note == 61);
    CHECK(p.engine().telemetry().arp.length == 2);
    midi.addEvent(juce::MidiMessage::noteOff(1, 48), 0);
    midi.addEvent(juce::MidiMessage::noteOff(1, 61), 0);
    p.processBlockBypassed(empty, midi);
    REQUIRE(midi.isEmpty());
    for (int i = 0; i < 32; ++i)
        p.processBlock(output, midi);
    CHECK(p.engine().telemetry().arp.length == 0);
    CHECK(p.engine().telemetry().arp.note == -1);
}

TEST_CASE("Painting the arp velocity lane edits many parameters in one undo and survives switching slots",
          "[plugin][arpeggiator]") {
    GuiSession s;
    hx::PluginModel m(*s.proc);
    const auto before = s.proc->currentParams();
    for (int i = 0; i < hx::kArpSteps; ++i) {
        m.begin(hx::arpStep(i));
        m.set(hx::arpStep(i), i % 2 == 0 ? 5.f : 0.f);
    }
    for (int i = 0; i < hx::kArpSteps; ++i)
        m.end(hx::arpStep(i));

    const auto painted = s.proc->currentParams();
    REQUIRE(painted != before);
    m.undo();
    for (int i = 0; i < hx::kArpSteps; ++i)
        CHECK(m.get(hx::arpStep(i)) == before[hx::arpStep(i)]);
    m.redo();
    m.toggleAB();
    m.toggleAB();
    for (int i = 0; i < hx::kArpSteps; ++i)
        CHECK(m.get(hx::arpStep(i)) == painted[hx::arpStep(i)]);
}

TEST_CASE("MPE sustain and panic belong to the sending member", "[plugin][mpe]") {
    hba::host::test::probeMemberIsolation<hx::PluginProcessor>();
}

TEST_CASE("Dragging a bounce whose file is gone renders it again", "[plugin][bounce]") {
    using hx::ui::BounceState;
    GuiSession s;
    hx::PluginModel model(*s.proc);
    const auto ready = [&] {
        return hba::host::runMessageThreadUntil([&] { return model.bounceState() == BounceState::ready; });
    };
    model.prepareWavBounce(true);
    REQUIRE(ready());
    REQUIRE(s.proc->bouncer.file().deleteFile());
    {
        const hba::host::PendingWav pending(s.proc->bouncer);
        model.startWavDrag();
        CHECK(model.bounceState() == BounceState::rendering);
    }
    REQUIRE(ready());
    CHECK(s.proc->bouncer.file().deleteFile());
}

TEST_CASE("The dragged-out WAV plays the mod wheel where the player has it", "[plugin][bounce]") {
    GuiSession s;
    hx::PluginModel model(*s.proc);
    const auto faults = hba::host::probeWheelExport(
        *s.proc, model, static_cast<int>(hx::ModSource::wheel),
        {static_cast<int>(hx::ParamId::filt1Cutoff), static_cast<int>(hx::ParamId::ampAttack)});
    CHECK(faults == std::vector<std::string>{});
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<hx::PluginProcessor>();
    hx::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setTouchPlay(on, 60); }) == "");
}
