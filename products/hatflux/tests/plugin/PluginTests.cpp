// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/held_touch_probe.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/standalone_probe.h>
#include <hba/host/wheel_export_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>
#include <string>
#include <vector>

namespace {

struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<ss::PluginProcessor> proc = std::make_unique<ss::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};

} // namespace

TEST_CASE("Hatflux exposes musical controls, zero latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable == ss::kAutomatableCount + hba::core::kDepthSlots);
    REQUIRE(p.getLatencySamples() == 0);
    REQUIRE(p.acceptsMidi());
    REQUIRE_FALSE(p.producesMidi());
    REQUIRE(p.getTailLengthSeconds() > 0.1);

    auto* bpFreq = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("metalBpFreq"));
    REQUIRE(bpFreq != nullptr);
    const float norm8k = bpFreq->getValueForText("8.0k");
    REQUIRE(std::abs(bpFreq->convertFrom0to1(norm8k) - 8000.0f) < 60.0f);

    juce::AudioProcessor::BusesLayout stereo;
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(p.isBusesLayoutSupported(stereo));

    juce::AudioProcessor::BusesLayout mono;
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    REQUIRE(p.isBusesLayoutSupported(mono));
}

TEST_CASE("Hatflux state recalls parameters, routes, curves, 4-lane polymetric groove, and renderQuality", "[plugin]") {
    GuiSession s;
    auto& p1 = *s.proc;
    ss::PluginModel m1(p1);

    m1.begin(ss::ParamId::clutchOpen);
    m1.set(ss::ParamId::clutchOpen, 0.64f);
    m1.end(ss::ParamId::clutchOpen);

    m1.begin(ss::ParamId::plateShimmer);
    m1.set(ss::ParamId::plateShimmer, 0.78f);
    m1.end(ss::ParamId::plateShimmer);

    m1.begin(ss::ParamId::grooveShkLen);
    m1.set(ss::ParamId::grooveShkLen, 11.0f);
    m1.end(ss::ParamId::grooveShkLen);

    auto pat = ss::makeTechnoGroovePattern();
    pat.lanes[0][5].active = true;
    pat.lanes[0][5].open = 86;
    pat.lanes[0][5].ratchet = 3;
    pat.lanes[1][3].timing = 18;
    m1.beginGrooveEdit();
    m1.setGroove(pat);
    m1.endGrooveEdit();

    p1.renderQuality.set(2);

    juce::MemoryBlock stateBytes;
    p1.getStateInformation(stateBytes);
    REQUIRE(stateBytes.getSize() > 100u);

    auto p2 = std::make_unique<ss::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));

    REQUIRE(std::abs(p2->currentParams()[ss::ParamId::clutchOpen] - 0.64f) < 0.01f);
    REQUIRE(std::abs(p2->currentParams()[ss::ParamId::plateShimmer] - 0.78f) < 0.01f);
    REQUIRE(p2->currentParams()[ss::ParamId::grooveShkLen] == Catch::Approx(11.0f));
    REQUIRE(p2->groove.get() == pat);
    REQUIRE(p2->renderQuality.step() == 2);
}

TEST_CASE("Hatflux MIDI Learn refuses CC4 foot controller, CC1, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kFootPedalCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("Hatflux processes GM MIDI hits, CC4 foot clutch, Touch Play, and all factory presets cleanly", "[plugin]") {
    GuiSession s;
    auto& proc = *s.proc;
    ss::PluginModel model(proc);

    // Trigger GM Closed Hat, Open Hat, Shaker, Ride + CC4 pedal sweep
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 4, 110), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 46, static_cast<juce::uint8>(115)), 4);
    midi.addEvent(juce::MidiMessage::noteOn(1, 70, static_cast<juce::uint8>(100)), 32);
    proc.processBlock(buf, midi);
    float peak = 0.0f;
    for (int ch = 0; ch < 2; ++ch) {
        const float* d = buf.getReadPointer(ch);
        for (int i = 0; i < 256; ++i) {
            REQUIRE(std::isfinite(d[i]));
            peak = std::max(peak, std::abs(d[i]));
        }
    }
    REQUIRE(peak > 0.02f);

    // Every factory preset loads and produces finite bounded audio!
    const auto all = model.presets();
    REQUIRE_FALSE(all.empty());
    for (int i = 0; i < static_cast<int>(all.size()); ++i) {
        model.loadPreset(i);
        proc.reset();
        juce::MidiBuffer m;
        m.addEvent(juce::MidiMessage::noteOn(1, 42, static_cast<juce::uint8>(112)), 0);
        m.addEvent(juce::MidiMessage::noteOn(1, 46, static_cast<juce::uint8>(112)), 64);
        float pPeak = 0.0f;
        for (int b = 0; b < 8; ++b) {
            buf.clear();
            proc.processBlock(buf, m);
            m.clear();
            for (int ch = 0; ch < 2; ++ch) {
                const float* d = buf.getReadPointer(ch);
                for (int k = 0; k < 256; ++k) {
                    REQUIRE(std::isfinite(d[k]));
                    REQUIRE(std::abs(d[k]) <= 1.35f);
                    pPeak = std::max(pPeak, std::abs(d[k]));
                }
            }
        }
        REQUIRE(pPeak > 0.005f);
    }
}

TEST_CASE("Hatflux Undo/Redo & A/B compare round-trip parameters and 4-lane groove patterns cleanly", "[plugin]") {
    GuiSession s;
    auto& proc = *s.proc;
    ss::PluginModel model(proc);

    const float origClutch = model.get(ss::ParamId::clutchOpen);
    model.begin(ss::ParamId::clutchOpen);
    model.set(ss::ParamId::clutchOpen, 0.85f);
    model.end(ss::ParamId::clutchOpen);
    REQUIRE(model.canUndo());
    model.undo();
    REQUIRE(std::abs(model.get(ss::ParamId::clutchOpen) - origClutch) < 0.01f);
    REQUIRE(model.canRedo());
    model.redo();
    REQUIRE(std::abs(model.get(ss::ParamId::clutchOpen) - 0.85f) < 0.01f);

    // Slot A/B switch keeps independent states
    model.toggleAB();
    model.begin(ss::ParamId::clutchOpen);
    model.set(ss::ParamId::clutchOpen, 0.12f);
    model.end(ss::ParamId::clutchOpen);
    model.toggleAB();
    REQUIRE(std::abs(model.get(ss::ParamId::clutchOpen) - 0.85f) < 0.01f);
}

TEST_CASE("Hatflux RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto make = [] { return std::make_unique<ss::PluginProcessor>(); };

    hba::host::BounceSetup setup;
    setup.liveStep = 0; // 1x live
    setup.frames = 8192;
    setup.note = 46; // Open hat
    setup.patch = [](juce::AudioProcessor& proc) {
        hba::host::setParameter(proc, "drive", 0.72f);
        hba::host::setParameter(proc, "metalLevel", 0.85f);
        hba::host::setParameter(proc, "plateLevel", 0.75f);
        hba::host::setParameter(proc, "roomMix", 0.0f);
    };

    const auto found = hba::host::compareRenderQuality(make, setup, /*onRender=*/2, 440.0, 2048);
    REQUIRE(found.finite);
    REQUIRE(found.liveUntouched);
    REQUIRE(found.asLiveBouncesLive);
    REQUIRE(found.bounceIsThatStep);
    REQUIRE(found.switchesBack);
    REQUIRE(found.differenceDb > -90.0);

    const auto session = hba::host::checkRenderQualitySession(make, 2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Hatflux Sequence Hold preserves groove pattern, mode, and continuous playback across preset changes",
          "[plugin]") {
    GuiSession s;
    auto& proc = *s.proc;
    ss::PluginModel model(proc);

    // Load a Top-Loop preset, customize groove + set Latch mode, and enable Sequence Hold
    const auto all = model.presets();
    REQUIRE(all.size() >= 60u);
    model.loadPreset(48);
    model.begin(ss::ParamId::grooveMode);
    model.set(ss::ParamId::grooveMode, 2.0f); // Latch
    model.end(ss::ParamId::grooveMode);
    model.begin(ss::ParamId::grooveSwing);
    model.set(ss::ParamId::grooveSwing, 0.44f);
    model.end(ss::ParamId::grooveSwing);

    auto heldPat = ss::makeTechnoGroovePattern();
    heldPat.lanes[0][2].active = true;
    heldPat.lanes[0][2].ratchet = 3;
    model.beginGrooveEdit();
    model.setGroove(heldPat);
    model.endGrooveEdit();

    model.setGrooveLocked(true);
    REQUIRE(model.grooveLocked());

    // Switch to a single-shot preset (normally grooveMode=Off) and a cymbal preset — sequence must hold!
    model.loadPreset(1);
    REQUIRE(proc.currentParams().choice(ss::ParamId::grooveMode) == 2);
    REQUIRE(std::abs(proc.currentParams()[ss::ParamId::grooveSwing] - 0.44f) < 0.01f);
    REQUIRE(proc.groove.get() == heldPat);

    // Verify continuous latched groove playback keeps firing audio right after changing presets!
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    float peakAfterSwitch = 0.0f;
    for (int b = 0; b < 48; ++b) {
        buf.clear();
        midi.clear();
        proc.processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch) {
            const float* d = buf.getReadPointer(ch);
            for (int i = 0; i < 256; ++i) {
                REQUIRE(std::isfinite(d[i]));
                peakAfterSwitch = std::max(peakAfterSwitch, std::abs(d[i]));
            }
        }
    }
    REQUIRE(peakAfterSwitch > 0.02f);

    // Session state round-trip preserves grooveLocked
    juce::MemoryBlock stateBytes;
    proc.getStateInformation(stateBytes);
    auto p2 = std::make_unique<ss::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));
    REQUIRE(p2->isGrooveLocked());
}

TEST_CASE("MPE is a Hatflux session setting", "[plugin][mpe]") {
    GuiSession s;
    REQUIRE(s.proc->supportsMPE());
    CHECK_FALSE(s.proc->mpe.on());
    s.proc->mpe.set(true);
    s.proc->setCurrentProgram(2);
    REQUIRE(s.proc->mpe.on());
    juce::MemoryBlock bytes;
    s.proc->getStateInformation(bytes);
    s.proc->mpe.set(false);
    s.proc->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(s.proc->mpe.on());
}

TEST_CASE("Hatflux routes member gestures, lift, pedal and panic without retuning a neighbour", "[plugin][mpe]") {
    juce::ScopedJuceInitialiser_GUI gui;
    using Midi = juce::MidiMessage;
    const auto take = [](bool mpe, const Midi& gesture, float lift = 0.f, int pedal = 0, bool release = false) {
        auto p = std::make_unique<ss::PluginProcessor>();
        p->mpe.set(mpe);
        p->prepareToPlay(48000, 128);
        juce::AudioBuffer<float> block(2, 128);
        juce::MidiBuffer midi;
        std::vector<float> audio;
        for (int i = 0; i < 57; ++i) {
            midi.clear();
            block.clear();
            if (i == 0)
                midi.addEvent(Midi::noteOn(2, 46, 0.82f), 0);
            if (i == 3 && pedal)
                midi.addEvent(Midi::controllerEvent(pedal, 64, 127), 0);
            if (i == 6 && release)
                midi.addEvent(Midi::noteOff(2, 46, lift), 0);
            if (i == 12)
                midi.addEvent(gesture, 37);
            p->processBlock(block, midi);
            if (i >= 16)
                audio.insert(audio.end(), block.getReadPointer(0), block.getReadPointer(0) + 128);
        }
        return audio;
    };
    const auto idle = Midi::pitchWheel(3, 8192);
    const auto dry = take(true, idle);
    const auto bend = Midi::pitchWheel(3, 9240);
    CHECK((take(false, idle) == dry));
    CHECK((take(false, bend) != dry));
    CHECK((take(true, bend) == dry));
    CHECK((take(true, Midi::pitchWheel(2, 9240)) != dry));
    CHECK((take(true, Midi::channelPressureChange(2, 110)) != dry));
    CHECK((take(true, Midi::channelPressureChange(3, 110)) == dry));
    CHECK((take(true, Midi::aftertouchChange(2, 42, 110)) == dry));
    CHECK((take(true, Midi::aftertouchChange(2, 46, 110)) != dry));
    for (int cc : {4, 74, 120, 123}) {
        CAPTURE(cc);
        CHECK((take(true, Midi::controllerEvent(3, cc, 0)) == dry));
        CHECK((take(true, Midi::controllerEvent(2, cc, 0)) != dry));
    }
    const auto free = take(true, idle, 0.f, 0, true);
    CHECK((take(true, Midi::pitchWheel(2, 12400), 0.f, 0, true) == free));
    CHECK((take(false, idle, 1.f, 0, true) == free));
    const auto caught = take(true, idle, 1.f, 0, true);
    CHECK((caught != free));
    CHECK((take(true, idle, 1.f, 3, true) == caught));
    CHECK((take(true, idle, 1.f, 2, true) == free));
    CHECK((take(true, idle, 1.f, 1, true) == free));
    CHECK((take(true, Midi::controllerEvent(3, 121, 0), 1.f, 2, true) == free));
    CHECK((take(true, Midi::controllerEvent(2, 121, 0), 1.f, 2, true) != free));
}

TEST_CASE("The Hatflux app plays no Top-Loop groove until a key is held", "[plugin][standalone]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto make = [] {
        auto processor = std::make_unique<ss::PluginProcessor>();
        hba::host::setParameter(*processor, "grooveMode", 1.0f); // Top-Loop
        return processor;
    };
    CHECK(hba::host::playUntouched(*hba::host::makeApp(make)).peak < 1.0e-4f);
    CHECK(hba::host::playUntouched(*make(), true).peak > 0.02f);
}

TEST_CASE("A hat set early plays before the end of the host's loop, not again at its start", "[plugin][groove]") {
    constexpr int kLoop = 48000; // two beats at 120 BPM, whose end falls inside a block
    struct Host final : juce::AudioPlayHead {
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setIsPlaying(true);
            info.setBpm(120.0);
            info.setPpqPosition((played % kLoop) / 24000.0);
            info.setIsLooping(true);
            info.setLoopPoints(LoopPoints{0.0, 2.0});
            return info;
        }
        int played = 0;
    } host;
    GuiSession s;
    s.proc->state.getParameter("grooveMode")->setValueNotifyingHost(1.0f / 2.0f); // Top-Loop
    for (const char* id : {"roomMix", "closedDecay"})
        s.proc->state.getParameter(id)->setValueNotifyingHost(0.0f);
    ss::GroovePattern pattern{};
    pattern.lanes[0][0] = {true, 120, 10, -30, 1, 100};
    s.proc->groove.set(pattern);
    s.proc->setPlayHead(&host);
    std::vector<float> heard;
    for (; host.played < 3 * kLoop; host.played += 256) {
        juce::AudioBuffer<float> audio(2, 256);
        juce::MidiBuffer midi;
        s.proc->processBlock(audio, midi);
        heard.insert(heard.end(), audio.getReadPointer(0), audio.getReadPointer(0) + 256);
    }
    s.proc->setPlayHead(nullptr);
    const auto peak = [&](int from, int to) {
        float loudest = 0.0f;
        for (int i = from; i < to; ++i)
            loudest = std::max(loudest, std::abs(heard[static_cast<std::size_t>(i)]));
        return loudest;
    };
    for (int pass : {1, 2}) {
        const int hit = pass * kLoop - 1440;
        const float struck = peak(hit, hit + 480);
        CAPTURE(pass, struck);
        CHECK(struck > 0.05f);
        CHECK(peak(hit - 960, hit - 1) < 0.05f * struck);
        CHECK(peak(pass * kLoop, pass * kLoop + 480) < 0.3f * struck);
    }
}

TEST_CASE("Hatflux follows a very fast or slow host to the ends of its tempo range", "[plugin][groove]") {
    struct Host final : juce::AudioPlayHead {
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setIsPlaying(true);
            info.setBpm(bpm);
            info.setPpqPosition(0.0);
            return info;
        }
        double bpm = 0.0;
    } host;
    GuiSession s;
    s.proc->setPlayHead(&host);
    for (const auto& [told, played] : {std::pair{400.0, 400.0}, {500.0, 400.0}, {20.0, 20.0}, {15.0, 20.0}}) {
        CAPTURE(told);
        host.bpm = told;
        juce::AudioBuffer<float> audio(2, 256);
        juce::MidiBuffer midi;
        s.proc->processBlock(audio, midi);
        CHECK(s.proc->lastBpm() == played);
    }
    s.proc->setPlayHead(nullptr);
}

TEST_CASE("Hatflux comes back from a bypass in time with the host, its wheel where it was moved", "[plugin][bypass]") {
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
        auto* mode = dynamic_cast<juce::RangedAudioParameter*>(session->proc->state.getParameter("grooveMode"));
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
                midi.addEvent(juce::MidiMessage::noteOn(1, 46, static_cast<juce::uint8>(100)), 0);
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

TEST_CASE("A dragged-out WAV keeps the project's tempo, plays the hit's own tail and ends at zero", "[plugin]") {
    const auto never = [] { return false; };
    ss::BounceRequest req;
    req.oversampling = 1;
    const auto endsAtZero = [](const std::vector<float>& audio) {
        return audio[audio.size() - 2u] == 0.0f && audio.back() == 0.0f;
    };

    SECTION("eight beats of the groove at the project's tempo, however slow or fast") {
        req.params[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::topLoop);
        for (double bpm : {20.0, 50.0, 132.0, 210.0, 400.0}) {
            CAPTURE(bpm);
            req.bpm = bpm;
            const auto audio = ss::renderBounce(req, never);
            REQUIRE(audio.size() / 2u == static_cast<std::size_t>(std::llround(480.0 / bpm * req.sampleRate)));
            CHECK(endsAtZero(audio));
        }
    }

    SECTION("a first step set early plays at the start and not once more before the end") {
        req.params[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::topLoop);
        req.params[ss::ParamId::roomMix] = 0.0f;
        req.groove = {};
        req.groove.lanes[0][0] = {true, 120, 10, -30, 1, 100};
        req.params[ss::ParamId::grooveHatLen] = 32.0f;
        const auto audio = ss::renderBounce(req, never);
        const auto loudest = [](auto from, auto to) {
            return std::abs(*std::max_element(from, to, [](float a, float b) { return std::abs(a) < std::abs(b); }));
        };
        CHECK(loudest(audio.begin(), audio.begin() + 960) > 0.05f);
        CHECK(loudest(audio.end() - 9600, audio.end()) < 1.0e-4f);
    }

    SECTION("one hit that rings past four seconds") {
        req.params[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::off);
        req.params[ss::ParamId::clutchOpen] = 1.0f;
        req.params[ss::ParamId::openDecay] = 1500.0f;
        req.params[ss::ParamId::plateDecay] = 2400.0f;
        const auto audio = ss::renderBounce(req, never);
        ss::Engine engine;
        engine.prepare(req.sampleRate, 256);
        REQUIRE(audio.size() / 2u ==
                static_cast<std::size_t>(std::llround(engine.tailSeconds(req.params, req.routes) * req.sampleRate)));
        const auto peakFrom = [&](double fromSeconds, double toSeconds) {
            float peak = 0.0f;
            const auto end = std::min(audio.size(), static_cast<std::size_t>(toSeconds * req.sampleRate) * 2u);
            for (auto i = static_cast<std::size_t>(fromSeconds * req.sampleRate) * 2u; i < end; ++i)
                peak = std::max(peak, std::abs(audio[i]));
            return peak;
        };
        const float struck = peakFrom(0.0, 0.5);
        CHECK(peakFrom(3.7, 3.8) > 1.0e-3f * struck); // where a four-second limit would have cut it
        CHECK(peakFrom(static_cast<double>(audio.size() / 2u) / req.sampleRate - 0.05, 1.0e3) < 1.0e-3f * struck);
        CHECK(endsAtZero(audio));
    }

    SECTION("a cancelled bounce is empty") {
        CHECK(ss::renderBounce(req, [] { return true; }).empty());
    }
}

TEST_CASE("The dragged-out WAV plays the mod wheel where the player has it", "[plugin][bounce]") {
    GuiSession s;
    ss::PluginModel model(*s.proc);
    const auto faults =
        hba::host::probeWheelExport(*s.proc, model, static_cast<int>(ss::ModSource::wheel),
                                    {static_cast<int>(ss::ParamId::hpCutoff), static_cast<int>(ss::ParamId::clutchOpen),
                                     static_cast<int>(ss::ParamId::stickHardness)});
    CHECK(faults == std::vector<std::string>{});
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<ss::PluginProcessor>();
    ss::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setTouchPlay(on); }) == "");
}
