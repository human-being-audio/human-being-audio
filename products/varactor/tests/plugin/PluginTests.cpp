// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/held_touch_probe.h>
#include <hba/host/test/mpe_probe.h>
#include <hba/host/message_thread.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/standalone_probe.h>
#include <hba/host/wheel_export_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <thread>
#include <utility>
#include <string>
#include <vector>

namespace {
struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<vr::PluginProcessor> proc = std::make_unique<vr::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};
} // namespace

TEST_CASE("Varactor exposes musical controls, honest latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable == vr::kAutomatableCount + hba::core::kDepthSlots);
    REQUIRE(p.getLatencySamples() == vr::Engine::latencyForOversampling(2));
    REQUIRE(p.acceptsMidi());
    REQUIRE_FALSE(p.producesMidi());
    REQUIRE(p.getTailLengthSeconds() > 0.05);

    auto* cutoff = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("acidCutoff"));
    REQUIRE(cutoff != nullptr);
    const float norm2k4 = cutoff->getValueForText("2.4k");
    REQUIRE(std::abs(cutoff->convertFrom0to1(norm2k4) - 2400.0f) < 15.0f);

    auto* lpgDec = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("lpgDecay"));
    REQUIRE(lpgDec != nullptr);
    const float norm1200 = lpgDec->getValueForText("1.2 s");
    REQUIRE(std::abs(lpgDec->convertFrom0to1(norm1200) - 1200.0f) < 15.0f);

    juce::AudioProcessor::BusesLayout stereo;
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(p.isBusesLayoutSupported(stereo));

    juce::AudioProcessor::BusesLayout mono;
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    REQUIRE(p.isBusesLayoutSupported(mono));
}

TEST_CASE("Varactor state recalls parameters, routes, curves, 32-step polymetric sequence, MPE, and renderQuality",
          "[plugin]") {
    GuiSession s;
    auto& p1 = *s.proc;
    vr::PluginModel m1(p1);

    m1.begin(vr::ParamId::acidCutoff);
    m1.set(vr::ParamId::acidCutoff, 920.0f);
    m1.end(vr::ParamId::acidCutoff);

    m1.begin(vr::ParamId::foldAmount);
    m1.set(vr::ParamId::foldAmount, 0.74f);
    m1.end(vr::ParamId::foldAmount);

    m1.begin(vr::ParamId::seqPitchLen);
    m1.set(vr::ParamId::seqPitchLen, 11.0f);
    m1.end(vr::ParamId::seqPitchLen);

    m1.begin(vr::ParamId::seqLockLen);
    m1.set(vr::ParamId::seqLockLen, 7.0f);
    m1.end(vr::ParamId::seqLockLen);

    auto seq = m1.sequence();
    seq.steps[5].active = true;
    seq.steps[5].semi = 15;
    seq.steps[5].accent = true;
    seq.steps[5].slide = true;
    seq.steps[5].ratchet = 3;
    seq.steps[5].foldLock = 0.82f;
    m1.beginSeqEdit();
    m1.setSequence(seq);
    m1.endSeqEdit();

    p1.mpe.set(true);
    p1.renderQuality.set(2);

    juce::MemoryBlock stateBytes;
    p1.getStateInformation(stateBytes);
    REQUIRE(stateBytes.getSize() > 100u);

    auto p2 = std::make_unique<vr::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));

    REQUIRE(std::abs(p2->currentParams()[vr::ParamId::acidCutoff] - 920.0f) < 5.0f);
    REQUIRE(std::abs(p2->currentParams()[vr::ParamId::foldAmount] - 0.74f) < 0.01f);
    REQUIRE(p2->currentParams()[vr::ParamId::seqPitchLen] == Catch::Approx(11.0f));
    REQUIRE(p2->currentParams()[vr::ParamId::seqLockLen] == Catch::Approx(7.0f));
    REQUIRE(p2->sequence.get() == seq);
    REQUIRE(p2->mpe.on());
    REQUIRE(p2->renderQuality.step() == 2);
}

TEST_CASE("Varactor MIDI Learn refuses CC1, CC64, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("Varactor RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto make = [] { return std::make_unique<vr::PluginProcessor>(); };

    hba::host::BounceSetup setup;
    setup.liveStep = 0; // 1x live
    setup.frames = 16384;
    setup.note = 88; // E6 — reveals 4x nonlinear ADAA2 wavefolder, FM & diode-acid oversampling
    setup.patch = [](juce::AudioProcessor& proc) {
        hba::host::setParameter(proc, "fmIndex", 0.72f);
        hba::host::setParameter(proc, "foldAmount", 0.78f);
        hba::host::setParameter(proc, "acidDrive", 0.75f);
        hba::host::setParameter(proc, "acidCutoff", 11000.0f);
        hba::host::setParameter(proc, "chorusMix", 0.0f);
        hba::host::setParameter(proc, "delayMix", 0.0f);
        hba::host::setParameter(proc, "spaceMix", 0.0f);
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
    REQUIRE(found.bounceLatency == vr::Engine::latencyForOversampling(4));
    REQUIRE(found.differenceDb > -90.0);

    const auto session = hba::host::checkRenderQualitySession(make, /*step=*/2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Varactor Bouncer renders stereo drag-out WAV stem cleanly", "[plugin]") {
    GuiSession s;
    vr::BounceRequest req;
    req.params = s.proc->currentParams();
    req.routes = s.proc->modulation.routes();
    req.curves = s.proc->curves.all();
    req.sequence = s.proc->sequence.get();
    req.sampleRate = 48000.0;
    req.bpm = 132.0;
    req.oversampling = 1;
    REQUIRE(s.proc->bouncer.start(req, "Init"));

    for (int tries = 0; tries < 200 && s.proc->bouncer.state() == vr::ui::BounceState::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(s.proc->bouncer.state() == vr::ui::BounceState::ready);
    const auto file = s.proc->bouncer.file();
    REQUIRE(file.existsAsFile());
    REQUIRE(file.getSize() > 4096);
    file.deleteFile();
}

TEST_CASE("A dragged-out WAV keeps the project's tempo, plays the sound's own tail and ends at zero", "[plugin]") {
    const auto never = [] { return false; };
    const auto frames = [](const std::vector<float>& audio) { return static_cast<int>(audio.size() / 2u); };
    const auto peakOver = [](const std::vector<float>& audio, int firstFrame, int lastFrame) {
        float peak = 0.0f;
        for (auto i = static_cast<std::size_t>(firstFrame) * 2u; i < static_cast<std::size_t>(lastFrame) * 2u; ++i)
            peak = std::max(peak, std::abs(audio[i]));
        return peak;
    };
    const auto endsAtZero = [](const std::vector<float>& audio) {
        return audio[audio.size() - 2u] == 0.0f && audio.back() == 0.0f;
    };
    vr::BounceRequest req;
    req.oversampling = 1;
    for (auto id : {vr::ParamId::delayMix, vr::ParamId::spaceMix, vr::ParamId::chorusMix})
        req.params[id] = 0.0f;
    req.params[vr::ParamId::lpgMode] = static_cast<float>(vr::LpgMode::lp);
    req.params[vr::ParamId::ampRelease] = 300.0f;

    SECTION("eight beats of the sequence at the project's tempo, however slow or fast") {
        req.params[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
        for (double bpm : {25.0, 50.0, 132.0, 210.0, 300.0}) {
            CAPTURE(bpm);
            req.bpm = bpm;
            const auto audio = vr::renderBounce(req, never);
            // The release's 300 ms take 400 to reach -60 dB; the engine adds 50.
            CHECK(frames(audio) == std::llround(480.0 / bpm * req.sampleRate) + 21600);
            CHECK(endsAtZero(audio));
        }
    }

    SECTION("a synced delay is played out, not cut") {
        req.bpm = 120.0;
        req.params[vr::ParamId::delayMix] = 0.8f;
        req.params[vr::ParamId::delayTime] = 6.0f; // half notes: a second each
        req.params[vr::ParamId::delayFb] = 0.6f;
        const auto audio = vr::renderBounce(req, never);
        const int n = frames(audio), second = static_cast<int>(req.sampleRate), released = 2 * second;
        const float held = peakOver(audio, 0, released);
        REQUIRE(held > 0.01f);
        CHECK(peakOver(audio, released + 3 * second, released + 4 * second) > 0.01f * held);
        CHECK(peakOver(audio, n - 256, n) < 1.0e-3f * held);
        CHECK(endsAtZero(audio));
    }

    SECTION("a tail longer than the file may be is faded at its limit") {
        req.params[vr::ParamId::delayMix] = 0.8f;
        req.params[vr::ParamId::delayTime] = 6.0f;
        req.params[vr::ParamId::delayFb] = 0.92f;
        req.bpm = 120.0;
        const auto audio = vr::renderBounce(req, never);
        CHECK(frames(audio) == static_cast<int>((2.0 + vr::kBounceMaxTailSeconds) * req.sampleRate));
        CHECK(endsAtZero(audio));
    }

    SECTION("a cancelled bounce is empty") {
        CHECK(vr::renderBounce(req, [] { return true; }).empty());
    }
}

TEST_CASE("Varactor PluginEditor constructs and destroys cleanly", "[plugin]") {
    GuiSession s;
    std::unique_ptr<juce::AudioProcessorEditor> ed(s.proc->createEditor());
    REQUIRE(ed != nullptr);
    REQUIRE(ed->getWidth() > 400);
    REQUIRE(ed->getHeight() > 300);
}

TEST_CASE("Varactor handles prime/odd block sizes, mono bus, bypass, and off-thread state load", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    p.prepareToPlay(48000.0, 512);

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
    REQUIRE(stereoEnergy > 0.01);

    {
        juce::AudioBuffer<float> bypassBuf(2, 64);
        bypassBuf.clear();
        juce::MidiBuffer midi;
        p.processBlockBypassed(bypassBuf, midi);
        for (int i = 0; i < 64; ++i)
            REQUIRE(std::isfinite(bypassBuf.getSample(0, i)));
    }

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
        REQUIRE(monoEnergy > 0.01);
    }

    auto src = std::make_unique<vr::PluginProcessor>();
    src->prepareToPlay(48000.0, 512);
    hba::host::setParameter(*src, "quality", 2.0f);
    src->renderQuality.set(2);
    juce::MemoryBlock bytes;
    src->getStateInformation(bytes);
    REQUIRE(bytes.getSize() > 64u);

    hba::host::setParameter(p, "quality", 0.0f);
    p.renderQuality.set(hba::core::kRenderAsLive);
    REQUIRE(p.getLatencySamples() == 0);

    std::thread worker([&] { p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize())); });
    worker.join();
    REQUIRE(p.getLatencySamples() == 0);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return p.getLatencySamples() != 0; }));
    REQUIRE(p.renderQuality.step() == 2);
    REQUIRE(p.getLatencySamples() == vr::Engine::latencyForOversampling(4));
}

TEST_CASE("Varactor HostPrograms, Undo/Redo, A/B, dest groups, and partial state load work end to end",
          "[plugin][programs]") {
    GuiSession s;
    auto& p = *s.proc;
    REQUIRE(p.getNumPrograms() == static_cast<int>(hba::product::programs.size()));
    REQUIRE(p.getNumPrograms() == 100);
    CHECK(p.getProgramName(-1).isEmpty());
    CHECK(p.getProgramName(p.getNumPrograms()).isEmpty());

    vr::PluginModel m(p);
    const float before = m.get(vr::ParamId::acidCutoff);
    m.begin(vr::ParamId::acidCutoff);
    m.set(vr::ParamId::acidCutoff, 680.0f);
    m.end(vr::ParamId::acidCutoff);
    REQUIRE(m.canUndo());
    CHECK(m.get(vr::ParamId::acidCutoff) == Catch::Approx(680.0f).margin(4.0f));
    m.undo();
    CHECK(m.get(vr::ParamId::acidCutoff) == Catch::Approx(before).margin(4.0f));
    REQUIRE(m.canRedo());
    m.redo();
    CHECK(m.get(vr::ParamId::acidCutoff) == Catch::Approx(680.0f).margin(4.0f));

    m.toggleAB();
    CHECK(m.isSlotB());
    m.begin(vr::ParamId::acidCutoff);
    m.set(vr::ParamId::acidCutoff, 3100.0f);
    m.end(vr::ParamId::acidCutoff);
    m.toggleAB();
    CHECK_FALSE(m.isSlotB());
    CHECK(m.get(vr::ParamId::acidCutoff) == Catch::Approx(680.0f).margin(4.0f));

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

    // Partial state load fills missing parameters with defaults and clears undo/redo
    juce::ValueTree partial("Varactor");
    juce::ValueTree onlyOne("PARAM");
    onlyOne.setProperty("id", "fmIndex", nullptr);
    onlyOne.setProperty("value", 0.77f, nullptr);
    partial.appendChild(onlyOne, nullptr);
    juce::MemoryBlock bytes;
    if (const auto xml = partial.createXml())
        juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
    p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));

    CHECK_FALSE(m.canUndo());
    CHECK_FALSE(m.canRedo());
    CHECK_FALSE(m.isSlotB());
    CHECK(p.currentParams()[vr::ParamId::fmIndex] == Catch::Approx(0.77f).margin(0.01f));
    CHECK(p.currentParams()[vr::ParamId::acidCutoff] ==
          Catch::Approx(vr::specOf(vr::ParamId::acidCutoff).def).margin(4.0f));
}

TEST_CASE("Varactor Seq Undo/Redo/A/B, bypass silencing, TouchPlay, and PING work cleanly", "[plugin][regression]") {
    GuiSession s;
    auto& p = *s.proc;
    vr::PluginModel m(p);

    // 1. Sequence edits participate in Undo/Redo/A/B and bump sequenceRevision()
    const auto rev0 = m.sequenceRevision();
    const auto seqBefore = m.sequence();
    auto seqEdited = seqBefore;
    seqEdited.steps[2].active = !seqBefore.steps[2].active;
    seqEdited.steps[2].semi = 14;
    seqEdited.steps[2].cutoffLock = 0.75f;
    m.beginSeqEdit();
    m.setSequence(seqEdited);
    m.endSeqEdit();
    REQUIRE(m.sequenceRevision() > rev0);
    REQUIRE(m.sequence() == seqEdited);
    REQUIRE(m.canUndo());
    m.undo();
    REQUIRE(m.sequence() == seqBefore);
    REQUIRE(m.canRedo());
    m.redo();
    REQUIRE(m.sequence() == seqEdited);

    m.toggleAB();
    auto seqB = m.sequence();
    seqB.steps[0].semi = -12;
    m.beginSeqEdit();
    m.setSequence(seqB);
    m.endSeqEdit();
    m.toggleAB();
    REQUIRE(m.sequence() == seqEdited);

    // 2. TouchPlay & PING produce audible output, and processBlockBypassed silences & clears telemetry
    p.enqueueTouchPlay(true, 48, 2);
    p.enqueuePing(1.0f);
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    float touchPeak = 0.0f;
    for (int b = 0; b < 12; ++b) {
        buf.clear();
        p.processBlock(buf, midi);
        touchPeak = std::max(touchPeak, buf.getMagnitude(0, 256));
    }
    REQUIRE(touchPeak > 0.01f);
    REQUIRE(p.telemetry.read().active);

    buf.clear();
    p.processBlockBypassed(buf, midi);
    REQUIRE_FALSE(p.telemetry.read().active);
    REQUIRE(buf.getMagnitude(0, 256) == 0.0f);

    p.enqueueTouchPlay(false, 48, 2);
    buf.clear();
    p.processBlock(buf, midi);

    // 3. Same-sample CC64 sustain + NoteOff and re-pedaling (CC64 Up + NoteOff + CC64 Down)
    p.reset();
    hba::host::setParameter(p, "ampRelease", 20.0f);
    hba::host::setParameter(p, "lpgDecay", 25.0f);
    hba::host::setParameter(p, "delayMix", 0.0f);
    hba::host::setParameter(p, "spaceMix", 0.0f);
    {
        // NoteOn + same-sample CC64 Down + NoteOff -> note MUST stay sustained!
        juce::MidiBuffer m1;
        m1.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
        m1.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 16);
        m1.addEvent(juce::MidiMessage::noteOff(1, 60), 16);
        buf.clear();
        p.processBlock(buf, m1);
        for (int b = 0; b < 40; ++b) {
            buf.clear();
            juce::MidiBuffer empty;
            p.processBlock(buf, empty);
        }
        REQUIRE(p.telemetry.read().activeVoices >= 1);

        // Bar-boundary re-pedal: CC64 Up + CC64 Down at same sample -> previously sustained note MUST release!
        juce::MidiBuffer m2;
        m2.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
        m2.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
        buf.clear();
        p.processBlock(buf, m2);
        for (int b = 0; b < 120; ++b) {
            buf.clear();
            juce::MidiBuffer empty;
            p.processBlock(buf, empty);
        }
        REQUIRE(p.telemetry.read().activeVoices == 0);
    }

    // 4. Bouncer with latched Seq preset decays cleanly during tail (does not restart sequencer!)
    {
        vr::BounceRequest req;
        req.params = p.currentParams();
        req.params[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
        req.params[vr::ParamId::seqLatch] = 1.0f;
        req.params[vr::ParamId::ampRelease] = 40.0f;
        req.params[vr::ParamId::lpgDecay] = 40.0f;
        req.params[vr::ParamId::delayMix] = 0.0f;
        req.params[vr::ParamId::spaceMix] = 0.0f;
        req.routes = p.modulation.routes();
        req.curves = p.curves.all();
        req.sequence = p.sequence.get();
        req.sampleRate = 48000.0;
        req.bpm = 132.0;
        req.oversampling = 1;
        REQUIRE(p.bouncer.start(req, "LatchedSeqTest"));
        for (int tries = 0; tries < 200 && p.bouncer.state() == vr::ui::BounceState::rendering; ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        REQUIRE(p.bouncer.state() == vr::ui::BounceState::ready);
        const auto file = p.bouncer.file();
        REQUIRE(file.existsAsFile());
        // Read the last 2048 bytes of float/PCM WAV and verify tail decayed cleanly (no mid-note cut!)
        juce::FileInputStream fis(file);
        REQUIRE(fis.openedOk());
        const auto totalBytes = fis.getTotalLength();
        REQUIRE(totalBytes > 4096);
        fis.setPosition(totalBytes - 1024);
        std::array<float, 256> tail{};
        fis.read(tail.data(), static_cast<int>(tail.size() * sizeof(float)));
        float tailPeak = 0.0f;
        for (float v : tail)
            tailPeak = std::max(tailPeak, std::abs(v));
        REQUIRE(tailPeak < 0.02f);
        file.deleteFile();
    }
}

TEST_CASE("MPE sustain and panic belong to the sending member", "[plugin][mpe]") {
    hba::host::test::probeMemberIsolation<vr::PluginProcessor>();
}

TEST_CASE("The Varactor app plays no latched sequence until a key is held", "[plugin][standalone]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto make = [] {
        auto processor = std::make_unique<vr::PluginProcessor>();
        hba::host::setParameter(*processor, "seqMode", 1.0f); // Seq
        hba::host::setParameter(*processor, "seqLatch", 1.0f);
        return processor;
    };
    CHECK(hba::host::playUntouched(*hba::host::makeApp(make)).peak < 1.0e-4f);
    CHECK(hba::host::playUntouched(*make(), true).peak > 0.01f);
}

TEST_CASE("The sequence follows a host at the slowest and fastest tempos and past them", "[plugin][seq]") {
    struct Host final : juce::AudioPlayHead {
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setIsPlaying(false);
            info.setBpm(bpm);
            return info;
        }
        double bpm = 120.0;
    } host;
    for (const auto& [bpm, played] : {std::pair{10.0, 20.0}, std::pair{20.0, 20.0}, std::pair{132.0, 132.0},
                                      std::pair{400.0, 400.0}, std::pair{600.0, 400.0}}) {
        CAPTURE(bpm);
        GuiSession session;
        host.bpm = bpm;
        session.proc->setPlayHead(&host);
        hba::host::setParameter(*session.proc, "seqMode", 1.0f);
        hba::host::setParameter(*session.proc, "seqRate", 0.0f); // a quarter note
        hba::host::setParameter(*session.proc, "seqSwing", 0.0f);
        const int blocks = static_cast<int>(std::ceil(4.5 * 60.0 / played * 48000.0 / 256.0));
        for (int block = 0; block < blocks; ++block) {
            juce::AudioBuffer<float> audio(2, 256);
            juce::MidiBuffer midi;
            if (block == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(100)), 0);
            session.proc->processBlock(audio, midi);
        }
        CHECK(session.proc->telemetry.read().seqPitchStep == 4);
        session.proc->setPlayHead(nullptr);
    }
}

TEST_CASE("A latched sequence shows the song's step through Play, a new Rate, a count-in and a tempo ramp",
          "[plugin][seq]") {
    struct Host final : juce::AudioPlayHead {
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setIsPlaying(playing);
            info.setBpm(bpm);
            info.setPpqPosition(ppq);
            return info;
        }
        double bpm = 120.0, ppq = 0.0;
        bool playing = false;
    } host;
    GuiSession session;
    session.proc->setPlayHead(&host);
    hba::host::setParameter(*session.proc, "seqMode", 1.0f);
    hba::host::setParameter(*session.proc, "seqLatch", 1.0f);
    double stepQuarters = 0.25;
    int wrong = 0;
    // The ramp's tempo moves inside each block, and the host tells each block's true start.
    const auto play = [&](int blocks, double bpmPerBlock = 0.0) {
        for (int block = 0; block < blocks; ++block) {
            juce::AudioBuffer<float> audio(2, 64);
            juce::MidiBuffer midi;
            if (!host.playing && block == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(100)), 0);
            if (!host.playing && block == 40)
                midi.addEvent(juce::MidiMessage::noteOff(1, 48), 0);
            session.proc->processBlock(audio, midi);
            if (!host.playing)
                continue;
            const double shown = host.ppq + 32.0 / 48000.0 * host.bpm / 60.0; // where the block's last chunk starts
            const auto song = static_cast<int>(std::floor(shown / stepQuarters + 1.0e-6));
            wrong += session.proc->telemetry.read().seqLockStep == ((song % 16) + 16) % 16 ? 0 : 1;
            host.ppq += 64.0 / 48000.0 * (host.bpm + 0.5 * bpmPerBlock) / 60.0;
            host.bpm += bpmPerBlock;
        }
    };
    SECTION("A key latched while the host is stopped, then Play") {
        play(248);
        host.playing = true;
        play(750);
    }
    SECTION("Rate from 1/16 to 1/8 at 1.33 beats") {
        host.playing = true;
        play(499);
        hba::host::setParameter(*session.proc, "seqRate", 1.0f);
        stepQuarters = 0.5;
        play(750);
    }
    SECTION("A count-in from 1.1 beats before the bar") {
        host.playing = true;
        host.ppq = -1.1;
        play(1000);
    }
    SECTION("A ramp from 120 to 160 BPM in two seconds") {
        host.playing = true;
        play(1500, 40.0 / 1500.0);
    }
    CHECK(wrong == 0);
    session.proc->setPlayHead(nullptr);
}

TEST_CASE("Varactor comes back from a bypass in time with the host, its wheel where it was moved", "[plugin][bypass]") {
    struct Host final : juce::AudioPlayHead {
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setIsPlaying(true);
            info.setBpm(172.0);
            info.setPpqPosition(ppq);
            return info;
        }
        double ppq = 0.0;
    } host;
    GuiSession bypassed, played;
    for (auto* session : {&bypassed, &played}) {
        auto* mode = dynamic_cast<juce::RangedAudioParameter*>(session->proc->state.getParameter("seqMode"));
        REQUIRE(mode != nullptr);
        mode->setValueNotifyingHost(mode->convertTo0to1(1.0f));
        session->proc->setPlayHead(&host);
    }
    float apart = 0.0f, loudest = 0.0f;
    for (int block = 0; block < 300; ++block) {
        const bool bypass = block >= 100 && block < 200;
        juce::AudioBuffer<float> heard(2, 256), expected(2, 256);
        for (auto [session, audio] : {std::pair{&bypassed, &heard}, std::pair{&played, &expected}}) {
            juce::MidiBuffer midi;
            if (block == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(100)), 0);
            if (block == 150)
                midi.addEvent(juce::MidiMessage::pitchWheel(1, 14000), 0);
            if (session == &bypassed && bypass)
                session->proc->processBlockBypassed(*audio, midi);
            else
                session->proc->processBlock(*audio, midi);
        }
        host.ppq += 256.0 / 48000.0 * 172.0 / 60.0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 256; ++i) {
                if (bypass)
                    REQUIRE(heard.getSample(ch, i) == 0.0f);
                else
                    apart = std::max(apart, std::abs(heard.getSample(ch, i) - expected.getSample(ch, i)));
                if (block >= 200)
                    loudest = std::max(loudest, std::abs(expected.getSample(ch, i)));
            }
    }
    CHECK(loudest > 0.01f);
    CHECK(apart == 0.0f);
    for (auto* session : {&bypassed, &played})
        session->proc->setPlayHead(nullptr);
}

TEST_CASE("The dragged-out WAV plays the mod wheel where the player has it", "[plugin][bounce]") {
    GuiSession s;
    vr::PluginModel model(*s.proc);
    const auto faults = hba::host::probeWheelExport(
        *s.proc, model, static_cast<int>(vr::ModSource::wheel),
        {static_cast<int>(vr::ParamId::lpgCutoff), static_cast<int>(vr::ParamId::ampAttack)});
    CHECK(faults == std::vector<std::string>{});
}

namespace {
struct FileNote {
    double on = 0.0, off = 0.0; // beats
    int note = 0;
};

// The notes of a one-track file, in the order they start.
std::vector<FileNote> readNotes(const std::vector<std::uint8_t>& smf) {
    juce::MemoryInputStream in(smf.data(), smf.size(), false);
    juce::MidiFile file;
    REQUIRE(file.readFrom(in));
    REQUIRE(file.getNumTracks() == 1);
    juce::MidiMessageSequence track(*file.getTrack(0));
    track.updateMatchedPairs();
    std::vector<FileNote> notes;
    const double ppq = file.getTimeFormat();
    for (int i = 0; i < track.getNumEvents(); ++i) {
        const auto& event = *track.getEventPointer(i);
        if (!event.message.isNoteOn())
            continue;
        REQUIRE(event.noteOffObject != nullptr);
        notes.push_back({event.message.getTimeStamp() / ppq, event.noteOffObject->message.getTimeStamp() / ppq,
                         event.message.getNoteNumber()});
    }
    return notes;
}

vr::BounceRequest sequenceRequest() {
    vr::BounceRequest req;
    req.bpm = 120.0;
    req.params[vr::ParamId::seqMode] = static_cast<float>(vr::SeqMode::seq);
    req.params[vr::ParamId::seqSwing] = 0.0f;
    req.params[vr::ParamId::seqGate] = 0.5f;
    for (int i = 0; i < 16; ++i) {
        auto& step = req.sequence.steps[static_cast<std::size_t>(i)];
        step = {};
        step.active = true;
        step.semi = static_cast<std::int8_t>(i % 5);
    }
    return req;
}
} // namespace

TEST_CASE("A dragged-out sequence plays Swing and Step Gate where a macro or the wheel holds them",
          "[plugin][bounce]") {
    struct Held {
        vr::ModSource source;
        vr::ParamId id;
        float amount;
    };
    for (const auto& held : {Held{vr::ModSource::macro1, vr::ParamId::seqSwing, 0.8f},
                             Held{vr::ModSource::wheel, vr::ParamId::seqSwing, 0.5f},
                             Held{vr::ModSource::macro1, vr::ParamId::seqGate, 0.6f},
                             Held{vr::ModSource::wheel, vr::ParamId::seqGate, -0.6f}}) {
        auto req = sequenceRequest();
        req.sequence.steps[3].ratchet = 3;
        req.sequence.steps[6].slide = true;
        req.params[vr::ParamId::macro1] = 1.0f;
        req.wheel = 1.0f;
        req.routes[0] = vr::Matrix::route(held.source, held.id, held.amount);
        vr::ModSourceValues sources{};
        sources[static_cast<std::size_t>(held.source)] = 1.0;
        auto set = req;
        set.routes = {};
        set.params[held.id] = vr::Matrix::apply(req.params, vr::Matrix::sums(req.routes, sources))[held.id];
        CAPTURE(vr::spec(held.id).name, set.params[held.id], req.params[held.id]);
        REQUIRE(std::abs(set.params[held.id] - req.params[held.id]) > 0.1f);
        const auto got = readNotes(vr::sequenceMidi(req, [] { return false; })),
                   want = readNotes(vr::sequenceMidi(set, [] { return false; }));
        REQUIRE(got.size() == want.size());
        double apart = 0.0;
        for (std::size_t i = 0; i < got.size(); ++i)
            apart = std::max({apart, std::abs(got[i].on - want[i].on), std::abs(got[i].off - want[i].off)});
        CHECK(apart < 1.5 / 480.0);
    }
}

TEST_CASE("A dragged-out sequence follows Swing and Step Gate as they move", "[plugin][bounce]") {
    using Field = vr::ModField;
    const auto lane = [](vr::BounceRequest& req, vr::ParamId id, float amount) {
        req.params[vr::modParam(0, Field::on)] = 1.0f;
        req.params[vr::modParam(0, Field::rate)] = 5.0f;  // one bar
        req.params[vr::modParam(0, Field::shape)] = 4.0f; // square
        req.params[vr::modParam(0, Field::mode)] = 0.0f;  // on the song
        req.params[vr::modParam(0, Field::depth)] = 1.0f;
        req.routes[0] = vr::Matrix::route(vr::ModSource::mod1, id, amount);
    };
    for (const auto source : {vr::ModSource::mod1, vr::ModSource::vactrol, vr::ModSource::seqFold}) {
        auto req = sequenceRequest();
        lane(req, vr::ParamId::seqSwing, 0.8f);
        req.routes[0].source = source;
        for (std::size_t i = 0; i < 16; i += 4)
            req.sequence.steps[i].foldLock = 0.9f;
        CAPTURE(vr::modSourceInfo(source).name);
        const auto notes = readNotes(vr::sequenceMidi(req, [] { return false; }));
        REQUIRE(notes.size() == 16);

        // The same bar played: where the engine's own step moves on.
        vr::Engine engine;
        engine.prepare(48000.0, 32);
        engine.setRoutes(req.routes);
        engine.setModCurves(req.curves);
        engine.setSequence(req.sequence);
        engine.syncParams(req.params);
        engine.noteOn(48, 0.92f);
        std::array<float, 32> left{}, right{};
        std::vector<double> steps;
        int playing = -1;
        for (int at = 0; at < 4 * 24000; at += 32) {
            engine.process(req.params, {120.0, at / 24000.0, true}, {}, left.data(), right.data(), 32);
            if (const int step = engine.telemetry().seqPitchStep; step != playing) {
                playing = step;
                steps.push_back(at / 24000.0);
            }
        }
        REQUIRE(steps.size() == 16);
        double latest = 0.0;
        for (std::size_t i = 0; i < 16; ++i) {
            CAPTURE(i);
            CHECK(std::abs(notes[i].on - steps[i]) < 0.005);
            latest = std::max(latest, steps[i] - 0.25 * static_cast<double>(i));
        }
        CHECK(latest > 0.015);
    }
    auto req = sequenceRequest();
    lane(req, vr::ParamId::seqGate, 0.5f);
    const auto notes = readNotes(vr::sequenceMidi(req, [] { return false; }));
    REQUIRE(notes.size() == 16);
    for (std::size_t i = 1; i < 8; ++i) {
        CAPTURE(i);
        CHECK(notes[i].off - notes[i].on > notes[i + 8].off - notes[i + 8].on + 0.05);
    }
}

TEST_CASE("A sequence is written for its drag off the message thread, as it was at the press", "[plugin][bounce]") {
    using P = vr::ParamId;
    const juce::ScopedJuceInitialiser_GUI gui;
    vr::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    vr::PluginModel model(proc);
    model.set(P::seqMode, static_cast<float>(vr::SeqMode::seq));
    model.set(P::seqRate,
              static_cast<float>(std::ranges::find(vr::kSeqRateQuarters, 1.0) - vr::kSeqRateQuarters.begin()));
    model.set(P::seqPitchLen, 32.0f); // with 31 locks, the longest file: 64 beats
    model.set(P::seqLockLen, 31.0f);
    model.setModRoute(0, vr::Matrix::route(vr::ModSource::vactrol, P::seqGate, 0.5f));
    const auto pressed = [&] {
        vr::BounceRequest req;
        req.params = proc.currentParams();
        req.wheel = proc.midiLearn().exportWheel(req.params[P::macro1]);
        req.routes = proc.playedRoutes();
        req.curves = proc.curves.all();
        req.sequence = proc.sequence.get();
        req.bpm = proc.lastBpm();
        return vr::sequenceMidi(req, [] { return false; });
    };
    // The longest file takes over a second to write with nothing else running.
    const auto written = [&] { return hba::host::runMessageThreadUntil([&] { return model.midiReady(); }, 20.0); };
    CHECK_FALSE(model.midiReady());
    const auto first = pressed();
    model.prepareMidi();
    CHECK_FALSE(model.midiReady());
    model.set(P::seqGate, 0.9f); // the host moves on
    REQUIRE(written());
    CHECK(bool(model.sequenceFile()->bytes == first));

    const auto second = pressed();
    REQUIRE(bool(second != first));
    model.prepareMidi();
    CHECK_FALSE(model.midiReady());
    REQUIRE(written());
    CHECK(bool(model.sequenceFile()->bytes == second));
    model.prepareMidi();
    CHECK(model.midiReady()); // the same sound again

    auto req = sequenceRequest();
    req.routes[0] = vr::Matrix::route(vr::ModSource::vactrol, P::seqGate, 0.5f);
    int asked = 0;
    CHECK(vr::sequenceMidi(req, [&asked] { return ++asked == 3; }).empty());
    CHECK(asked == 3);
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<vr::PluginProcessor>();
    vr::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setTouchPlay(on, 60); }) == "");
}
