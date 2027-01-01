// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <hba/host/pending_wav.h>
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/held_touch_probe.h>
#include <hba/host/test/mpe_probe.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/host_transport.h>
#include <hba/host/message_thread.h>
#include <hba/host/wheel_export_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <thread>
#include <string>
#include <vector>

namespace {
struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<tf::PluginProcessor> proc = std::make_unique<tf::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};
} // namespace

TEST_CASE("Live lists the instrument without a version suffix under its original ID", "[plugin]") {
    GuiSession s;
    CHECK(s.proc->getName() == "Tract Form");
    CHECK(juce::String(JucePlugin_Name) == "Tract Form");
    CHECK(JucePlugin_PluginCode == 0x5472666d);
    CHECK(s.proc->getNumPrograms() == 100);
}

TEST_CASE("Tract Form keeps prototype automation when a host remaps the VST3 class", "[plugin]") {
    GuiSession session;
    auto& processor = *session.proc;
    REQUIRE(processor.getName() == "Tract Form");
    const auto* extension = processor.getVST3ClientExtensions();
    REQUIRE(extension != nullptr);
    const auto prototype = juce::VST3Interface::jucePluginId(0x48626D75, 0x54726634);
    const auto ids = extension->getCompatibleParameterIds(prototype);
    REQUIRE(ids.size() == tf::kParams.size());
    for (const auto& spec : tf::kParams) {
        const auto* parameter = processor.state.getParameter(hba::host::toJuce(spec.key));
        REQUIRE(parameter != nullptr);
        const auto& key = parameter->getParameterID();
        CHECK(ids.at(juce::VST3ClientExtensions::convertJuceParameterId(key)) == key);
    }
    CHECK(extension->getCompatibleParameterIds({}).empty());
}

TEST_CASE("TractForm exposes musical controls, honest latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable == tf::kAutomatableCount + hba::core::kDepthSlots);
    REQUIRE(p.getLatencySamples() == tf::Engine::latencyForOversampling(2));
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

TEST_CASE("TractForm state recalls parameters, routes, curves, MPE, and renderQuality", "[plugin]") {
    GuiSession s;
    auto& p1 = *s.proc;
    tf::PluginModel m1(p1);

    m1.begin(tf::ParamId::filt1Cutoff);
    m1.set(tf::ParamId::filt1Cutoff, 1180.0f);
    m1.end(tf::ParamId::filt1Cutoff);

    m1.begin(tf::ParamId::jaw);
    m1.set(tf::ParamId::jaw, 0.54f);
    m1.end(tf::ParamId::jaw);

    p1.mpe.set(true);
    p1.renderQuality.set(2);

    juce::MemoryBlock stateBytes;
    p1.getStateInformation(stateBytes);
    REQUIRE(stateBytes.getSize() > 100u);

    auto p2 = std::make_unique<tf::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));

    REQUIRE(std::abs(p2->currentParams()[tf::ParamId::filt1Cutoff] - 1180.0f) < 2.5f);
    REQUIRE(std::abs(p2->currentParams()[tf::ParamId::jaw] - 0.54f) < 0.01f);
    REQUIRE(p2->mpe.on());
    REQUIRE(p2->renderQuality.step() == 2);
}

TEST_CASE("Invalid host state leaves the selected pattern and its edits intact", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    p.setCurrentProgram(p.getNumPrograms() - 1);
    tf::PluginModel model(p);
    model.begin(tf::stepPitch(0));
    model.set(tf::stepPitch(0), -11.f);
    model.end(tf::stepPitch(0));
    juce::MemoryBlock before, after;
    p.getStateInformation(before);
    constexpr char garbage[] = "invalid state";
    p.setStateInformation(garbage, sizeof(garbage));
    p.setStateInformation(before.getData(), static_cast<int>(before.getSize() / 2));
    p.getStateInformation(after);
    CHECK(after == before);
    CHECK(model.get(tf::stepPitch(0)) == -11.f);
    model.undo();
    CHECK(model.get(tf::stepPitch(0)) != -11.f);
}

TEST_CASE("TractForm MIDI Learn refuses CC1, CC64, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("TractForm RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto make = [] { return std::make_unique<tf::PluginProcessor>(); };

    hba::host::BounceSetup setup;
    setup.liveStep = 0; // 1x live
    setup.frames = 16384;
    setup.note = 93; // A6 (1760 Hz) — reveals 4x harmonics and ADAA1 shaper oversampling cleanly
    setup.patch = [](juce::AudioProcessor& proc) {
        hba::host::setParameter(proc, "tongue", 0.33f);
        hba::host::setParameter(proc, "jaw", 0.65f);
        hba::host::setParameter(proc, "driveMode", static_cast<float>(tf::DriveMode::waveWrap));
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
    REQUIRE(found.bounceLatency == tf::Engine::latencyForOversampling(4));
    REQUIRE(found.differenceDb > -90.0);

    const auto session = hba::host::checkRenderQualitySession(make, /*step=*/2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("TractForm Bouncer renders stereo drag-out WAV stem cleanly", "[plugin]") {
    GuiSession s;
    tf::BounceRequest req;
    req.params = s.proc->currentParams();
    req.routes = s.proc->modulation.routes();
    req.curves = s.proc->curves.all();
    req.sampleRate = 48000.0;
    req.bpm = 172.0;
    req.barQuarters = 3.5;
    req.params[tf::ParamId::ampRelease] = 4400.f;
    req.oversampling = 1;
    REQUIRE(s.proc->bouncer.start(req, "Init"));

    for (int tries = 0; tries < 200 && s.proc->bouncer.state() == tf::ui::BounceState::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(s.proc->bouncer.state() == tf::ui::BounceState::ready);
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

TEST_CASE("TractForm PluginEditor constructs and destroys cleanly", "[plugin]") {
    GuiSession s;
    std::unique_ptr<juce::AudioProcessorEditor> ed(s.proc->createEditor());
    REQUIRE(ed != nullptr);
    REQUIRE(ed->getWidth() > 400);
    REQUIRE(ed->getHeight() > 300);
}

TEST_CASE("TractForm handles prime/odd block sizes, mono bus downmix, bypass, and off-thread state load", "[plugin]") {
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
    auto src = std::make_unique<tf::PluginProcessor>();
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
    REQUIRE(p.getLatencySamples() == tf::Engine::latencyForOversampling(4));
}

TEST_CASE("TractForm HostPrograms, Undo/Redo, A/B, and state-load reset/defaults work end to end",
          "[plugin][programs]") {
    GuiSession s;
    auto& p = *s.proc;
    REQUIRE(p.getNumPrograms() == static_cast<int>(hba::product::programs.size()));
    REQUIRE(p.getNumPrograms() >= 6);
    CHECK(p.getProgramName(0).toStdString() == "Mouthprint");
    CHECK(p.getProgramName(-1).isEmpty());
    CHECK(p.getProgramName(p.getNumPrograms()).isEmpty());

    REQUIRE(p.presets.all().size() > 5);
    const tf::Preset p5 = p.presets.all()[5];
    CHECK(p.getProgramName(5).toStdString() == p5.name);
    p.setCurrentProgram(5);
    CHECK(p.getCurrentProgram() == 5);
    CHECK(p.presets.currentName() == p5.name);
    CHECK(p.currentParams()[tf::ParamId::filt1Cutoff] ==
          Catch::Approx(p5.params[tf::ParamId::filt1Cutoff]).epsilon(1e-2f));

    // Undo/Redo and A/B history
    tf::PluginModel m(p);
    const float before = m.get(tf::ParamId::filt1Cutoff);
    m.begin(tf::ParamId::filt1Cutoff);
    m.set(tf::ParamId::filt1Cutoff, 620.0f);
    m.end(tf::ParamId::filt1Cutoff);
    REQUIRE(m.canUndo());
    CHECK(m.get(tf::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));
    m.undo();
    CHECK(m.get(tf::ParamId::filt1Cutoff) == Catch::Approx(before).margin(2.0f));
    REQUIRE(m.canRedo());
    m.redo();
    CHECK(m.get(tf::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));

    m.toggleAB();
    CHECK(m.isSlotB());
    m.begin(tf::ParamId::filt1Cutoff);
    m.set(tf::ParamId::filt1Cutoff, 3100.0f);
    m.end(tf::ParamId::filt1Cutoff);
    m.toggleAB();
    CHECK_FALSE(m.isSlotB());
    CHECK(m.get(tf::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));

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
    juce::ValueTree partial("TractForm4");
    juce::ValueTree onlyOne("PARAM");
    onlyOne.setProperty("id", "jaw", nullptr);
    onlyOne.setProperty("value", 0.77f, nullptr);
    partial.appendChild(onlyOne, nullptr);
    juce::MemoryBlock bytes;
    if (const auto xml = partial.createXml())
        juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
    p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));

    CHECK_FALSE(m.canUndo());
    CHECK_FALSE(m.canRedo());
    CHECK_FALSE(m.isSlotB());
    CHECK(p.currentParams()[tf::ParamId::jaw] == Catch::Approx(0.77f).margin(0.01f));
    CHECK(p.currentParams()[tf::ParamId::filt1Cutoff] ==
          Catch::Approx(tf::spec(tf::ParamId::filt1Cutoff).def).margin(2.0f));
}

TEST_CASE("TractForm keeps the host bar origin through tempo and meter changes", "[plugin]") {
    struct Meter final : juce::AudioPlayHead {
        juce::Optional<PositionInfo> getPosition() const override { return position; }
        PositionInfo position;
    } head;
    head.position.setIsPlaying(true);
    head.position.setBpm(172.0);
    head.position.setPpqPosition(25.75);
    head.position.setPpqPositionOfLastBarStart(24.5);
    head.position.setTimeSignature(juce::AudioPlayHead::TimeSignature{7, 8});
    tf::Transport transport;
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
    tf::PluginModel model(*s.proc);
    model.prepareWavBounce(true);
    for (int attempt = 0; attempt < 400 && model.bounceState() == tf::ui::BounceState::rendering; ++attempt)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(model.bounceState() == tf::ui::BounceState::ready);
    const auto file = s.proc->bouncer.file();
    hba::host::setParameter(*s.proc, "jaw", .13f);
    CHECK(model.bounceState() == tf::ui::BounceState::idle);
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

TEST_CASE("MPE pressure, reset and all-notes-off belong to the sending member", "[plugin][mpe]") {
    GuiSession s;
    auto& p = *s.proc;
    p.mpe.set(true);
    juce::AudioBuffer<float> block(2, 128);
    juce::MidiBuffer midi;
    const auto pressure = [&] {
        p.processBlock(block, midi);
        return p.engine().telemetry().source[static_cast<std::size_t>(tf::ModSource::pressure)];
    };
    hba::host::setParameter(p, "voiceMode", static_cast<float>(tf::VoiceMode::legato));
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
    REQUIRE(src[static_cast<std::size_t>(tf::ModSource::bend)] == 1.f);
    p.mpe.set(false);
    p.processBlock(block, midi);
    p.mpe.set(true);
    midi.addEvent(juce::MidiMessage::noteOn(3, 64, .8f), 0);
    p.processBlock(block, midi);
    CHECK(src[static_cast<std::size_t>(tf::ModSource::bend)] == 0.f);
    CHECK(src[static_cast<std::size_t>(tf::ModSource::pressure)] == 0.f);
    CHECK(src[static_cast<std::size_t>(tf::ModSource::slide)] == 0.f);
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
    hba::host::setParameter(p, "tongue", 1.f);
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

TEST_CASE("Aux input survives MIDI splits, captures without playing and recalls as one edit", "[plugin]") {
    GuiSession session;
    auto& p = *session.proc;
    tf::PluginModel model(p);
    REQUIRE(p.getVST3ClientExtensions() != nullptr);
    REQUIRE_FALSE(p.getVST3ClientExtensions()->getPluginHasMainInput());
    REQUIRE_FALSE(model.commitCapture());
    auto layout = p.getBusesLayout();
    layout.inputBuses.set(0, juce::AudioChannelSet::stereo());
    layout.outputBuses.set(0, juce::AudioChannelSet::mono());
    REQUIRE(p.setBusesLayout(layout));
    p.prepareToPlay(48000., 256);
    hba::host::setParameter(p, "seqLength", 0.f);
    hba::host::setParameter(p, "follow", 1.f);
    const auto before = model.sequence();
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    for (int b = 0; b < 60; ++b) {
        for (int i = 0; i < 256; ++i) {
            buf.setSample(0, i, 0.f);
            buf.setSample(1, i,
                          static_cast<float>(
                              .45 * std::sin((256 * b + i) * hba::dsp::kTwoPi * (b < 30 ? 310. : 6400.) / 48000.)));
        }
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 0), 73);
        p.processBlock(buf, midi);
        REQUIRE(buf.getMagnitude(0, 0, 256) == 0.f);
    }
    model.refreshVisuals();
    REQUIRE(model.visuals().live.breath > .8f);
    const auto link = tf::Matrix::route(tf::ModSource::macro1, tf::ParamId::follow, .9f);
    model.beginMatrixEdit();
    model.setModRoute(47, link);
    model.endMatrixEdit();
    REQUIRE(model.commitCapture());
    CHECK_FALSE(model.modRoute(47).active());
    CHECK(model.get(tf::ParamId::follow) == 0.f);
    CHECK(model.get(tf::ParamId::sequence) == 1.f);
    const auto captured = model.sequence();
    CHECK(captured != before);
    model.undo();
    CHECK(model.sequence() == before);
    CHECK(model.modRoute(47) == link);
    CHECK(model.get(tf::ParamId::follow) == 1.f);
    model.redo();
    CHECK(model.sequence() == captured);
    CHECK_FALSE(model.modRoute(47).active());
    juce::MemoryBlock state;
    p.getStateInformation(state);
    GuiSession restored;
    restored.proc->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(restored.proc->fseq.all() == captured);
    CHECK(restored.proc->currentParams()[tf::ParamId::follow] == 0.f);
    juce::AudioBuffer<float> stereo(2, 256);
    stereo.clear();
    midi.addEvent(juce::MidiMessage::noteOn(1, 41, .9f), 35);
    restored.proc->processBlock(stereo, midi);
    CHECK(stereo.getMagnitude(0, 35) == 0.f);
    CHECK(stereo.getMagnitude(35, 220) > .001f);
}

TEST_CASE("The entire host bank selects the right voice even when the library groups by category",
          "[plugin][programs]") {
    GuiSession s;
    auto& p = *s.proc;
    tf::PluginModel m(p);
    REQUIRE(p.getNumPrograms() >= 100);
    for (int i = 0; i < p.getNumPrograms(); ++i) {
        p.setCurrentProgram(i);
        CAPTURE(i);
        CHECK(p.getCurrentProgram() == i);
        CHECK(p.presets.currentName() == p.getProgramName(i).toStdString());
    }
}

TEST_CASE("A step edit undoes as a phrase and survives a Live session", "[plugin][pattern]") {
    GuiSession s;
    auto& p = *s.proc;
    tf::PluginModel m(p);
    m.beginMatrixEdit();
    m.beginJoined(tf::stepPitch(0));
    m.beginJoined(tf::stepVelocity(2));
    m.set(tf::stepPitch(0), -7.f);
    m.set(tf::stepVelocity(2), 0.f);
    m.end(tf::stepPitch(0));
    m.end(tf::stepVelocity(2));
    m.endMatrixEdit();
    m.undo();
    CHECK(m.get(tf::stepPitch(0)) == 0.f);
    CHECK(m.get(tf::stepVelocity(2)) == 1.f);
    m.redo();
    juce::MemoryBlock state;
    p.getStateInformation(state);
    GuiSession restored;
    restored.proc->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    const auto recalled = restored.proc->currentParams();
    CHECK(recalled[tf::stepPitch(0)] == -7.f);
    CHECK(recalled[tf::stepVelocity(2)] == 0.f);
}

TEST_CASE("MPE sustain and panic belong to the sending member", "[plugin][mpe]") {
    hba::host::test::probeMemberIsolation<tf::PluginProcessor>();
}

TEST_CASE("Dragging a bounce whose file is gone renders it again", "[plugin][bounce]") {
    using tf::ui::BounceState;
    GuiSession s;
    tf::PluginModel model(*s.proc);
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
    tf::PluginModel model(*s.proc);
    const auto faults = hba::host::probeWheelExport(
        *s.proc, model, static_cast<int>(tf::ModSource::wheel),
        {static_cast<int>(tf::ParamId::filt1Cutoff), static_cast<int>(tf::ParamId::ampAttack)});
    CHECK(faults == std::vector<std::string>{});
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<tf::PluginProcessor>();
    tf::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setTouchPlay(on, 60); }) == "");
}
