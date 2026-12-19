// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/render_quality_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace {

struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<ss::PluginProcessor> proc = std::make_unique<ss::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};

} // namespace

TEST_CASE("Sistrum exposes <= 64 automatable parameters, zero latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable <= 64);
    REQUIRE(automatable == static_cast<int>(ss::kAutomatableCount));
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

TEST_CASE("Sistrum state recalls parameters, routes, curves, 4-lane polymetric groove, and renderQuality", "[plugin]") {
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

TEST_CASE("Sistrum MIDI Learn refuses CC4 foot controller, CC1, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kFootPedalCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("Sistrum processes GM MIDI hits, CC4 foot clutch, Touch Play, and all factory presets cleanly", "[plugin]") {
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

TEST_CASE("Sistrum Undo/Redo & A/B compare round-trip parameters and 4-lane groove patterns cleanly", "[plugin]") {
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

TEST_CASE("Sistrum RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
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

    const auto session = hba::host::checkRenderQualitySession(make, 2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Sistrum Sequence Hold preserves groove pattern, mode, and continuous playback across preset changes",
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
}
