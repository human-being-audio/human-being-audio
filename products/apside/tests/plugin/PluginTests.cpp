// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/model_edits.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/test/mpe_probe.h>
#include <hba/host/test/tuning_probe.h>
#include <hba/host/wheel_export_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <memory>
#include <thread>

namespace {
struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<aps::PluginProcessor> proc = std::make_unique<aps::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};
} // namespace

TEST_CASE("Apside exposes musical controls, honest latency, and synth+sidechain buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable == aps::kAutomatableCount + hba::core::kDepthSlots);
    REQUIRE(p.getLatencySamples() == aps::Engine::latencyForOversampling(2));
    REQUIRE(p.acceptsMidi());
    REQUIRE_FALSE(p.producesMidi());
    REQUIRE(p.getTailLengthSeconds() > 0.05);

    auto* recoilHz = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("jawariHz"));
    REQUIRE(recoilHz != nullptr);
    const float norm800 = recoilHz->getValueForText("800 Hz");
    REQUIRE(std::abs(recoilHz->convertFrom0to1(norm800) - 800.0f) < 5.0f);

    auto* cutoff = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("toneCutoff"));
    REQUIRE(cutoff != nullptr);
    const float norm1k = cutoff->getValueForText("1000 Hz");
    REQUIRE(std::abs(cutoff->convertFrom0to1(norm1k) - 1000.0f) < 5.0f);

    juce::AudioProcessor::BusesLayout stereo;
    stereo.inputBuses.add(juce::AudioChannelSet::disabled());
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(p.isBusesLayoutSupported(stereo));

    juce::AudioProcessor::BusesLayout withSidechain;
    withSidechain.inputBuses.add(juce::AudioChannelSet::stereo());
    withSidechain.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(p.isBusesLayoutSupported(withSidechain));

    auto* vst3Ext = p.getVST3ClientExtensions();
    REQUIRE(vst3Ext != nullptr);
    REQUIRE_FALSE(vst3Ext->getPluginHasMainInput());
}

TEST_CASE("Apside state recalls parameters, routes, curves, MPE, and renderQuality", "[plugin]") {
    GuiSession s;
    auto& p1 = *s.proc;
    aps::PluginModel m1(p1);

    m1.begin(aps::ParamId::pinch);
    m1.set(aps::ParamId::pinch, 0.72f);
    m1.end(aps::ParamId::pinch);

    m1.begin(aps::ParamId::jawariPress);
    m1.set(aps::ParamId::jawariPress, 0.64f);
    m1.end(aps::ParamId::jawariPress);

    p1.mpe.set(true);
    p1.renderQuality.set(2);

    const auto edits = hba::host::editModel(m1);
    REQUIRE(hba::host::missingEdits(m1, edits).empty());

    juce::MemoryBlock stateBytes;
    p1.getStateInformation(stateBytes);
    REQUIRE(stateBytes.getSize() > 100u);

    auto p2 = std::make_unique<aps::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));
    CHECK(hba::host::missingEdits(aps::PluginModel(*p2), edits).empty());

    REQUIRE(std::abs(p2->currentParams()[aps::ParamId::pinch] - 0.72f) < 0.01f);
    REQUIRE(std::abs(p2->currentParams()[aps::ParamId::jawariPress] - 0.64f) < 0.01f);
    REQUIRE(p2->mpe.on());
    REQUIRE(p2->renderQuality.step() == 2);
}

TEST_CASE("Apside MIDI Learn refuses CC1, CC64, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("Apside RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto make = [] { return std::make_unique<aps::PluginProcessor>(); };

    hba::host::BounceSetup setup;
    setup.liveStep = 0; // 1x live
    setup.frames = 16384;
    setup.note = 88; // E6 (1318.5 Hz) — reveals 4x oversampling of the 4D limit-cycle oscillator cleanly
    setup.patch = [](juce::AudioProcessor& proc) {
        hba::host::setParameter(proc, "pinch", 0.78f);
        hba::host::setParameter(proc, "bifurcate", 0.65f);
        hba::host::setParameter(proc, "torus", 0.35f);
        hba::host::setParameter(proc, "jawariMix", 0.0f);
        hba::host::setParameter(proc, "toneCutoff", 16000.0f);
        hba::host::setParameter(proc, "chorusMix", 0.0f);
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
    REQUIRE(found.bounceLatency == aps::Engine::latencyForOversampling(4));
    REQUIRE(found.differenceDb > -90.0);

    const auto session = hba::host::checkRenderQualitySession(make, /*step=*/2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Apside Bouncer renders stereo drag-out WAV stem cleanly", "[plugin]") {
    GuiSession s;
    aps::BounceRequest req;
    req.params = s.proc->currentParams();
    req.routes = s.proc->modulation.routes();
    req.curves = s.proc->curves.all();
    req.sampleRate = 48000.0;
    req.bpm = 128.0;
    req.oversampling = 1;
    REQUIRE(s.proc->bouncer.start(req, "Init"));

    for (int tries = 0; tries < 200 && s.proc->bouncer.state() == aps::ui::BounceState::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(s.proc->bouncer.state() == aps::ui::BounceState::ready);
    const auto file = s.proc->bouncer.file();
    REQUIRE(file.existsAsFile());
    REQUIRE(file.getSize() > 4096);
    file.deleteFile();
}

TEST_CASE("Apside WAV bounce renders the mod wheel position accurately", "[plugin][bounce]") {
    GuiSession s;
    aps::PluginModel model(*s.proc);
    const auto faults = hba::host::probeWheelExport(
        *s.proc, model, static_cast<int>(aps::ModSource::wheel),
        {static_cast<int>(aps::ParamId::toneCutoff), static_cast<int>(aps::ParamId::ampAttack)});
    CHECK(faults == std::vector<std::string>{});
}

TEST_CASE("Apside MPE member channel expression isolates per-finger bend, slide, pressure, sustain, and panic",
          "[plugin][mpe]") {
    hba::host::test::probeMemberIsolation<aps::PluginProcessor>();
}

TEST_CASE("Apside plays exact frequencies under A4 reference pitch, Scala .scl/.kbm, live MTS-ESP, and MTS SysEx",
          "[plugin][tuning]") {
    hba::host::test::probeMicrotuning<aps::PluginProcessor>([](aps::PluginProcessor& proc) {
        using hba::host::test::tuning_detail::setHostParam;
        setHostParam(proc.state, "oscSpecies", 0.0f);
        setHostParam(proc.state, "pinch", 0.25f);
        setHostParam(proc.state, "bifurcate", 0.0f);
        setHostParam(proc.state, "torus", 0.0f);
        setHostParam(proc.state, "catchAmt", 0.0f);
        setHostParam(proc.state, "oscLevel", 1.0f);
        setHostParam(proc.state, "subLevel", 0.0f);
        setHostParam(proc.state, "unisonVoices", 0.0f);
        setHostParam(proc.state, "unisonDetune", 0.0f);
        setHostParam(proc.state, "jawariMix", 0.0f);
        setHostParam(proc.state, "toneModel", 5.0f); // Bypass
        setHostParam(proc.state, "chorusMix", 0.0f);
        setHostParam(proc.state, "echoMix", 0.0f);
        setHostParam(proc.state, "glideMs", 0.0f);
        setHostParam(proc.state, "ampAttack", 2.0f);
        setHostParam(proc.state, "ampSustain", 1.0f);
        setHostParam(proc.state, "ampRelease", 15.0f);
        proc.modulation.setRoutes(aps::ModRoutes{});
    });
}
