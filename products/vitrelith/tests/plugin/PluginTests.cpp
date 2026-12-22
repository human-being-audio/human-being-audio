// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/test/mpe_probe.h>
#include <hba/host/model_edits.h>
#include <hba/host/message_thread.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/test/tuning_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <set>
#include <thread>
#include <vector>

namespace {
struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<vt::PluginProcessor> proc = std::make_unique<vt::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};
} // namespace

TEST_CASE("Vitrelith exposes <= 64 automatable parameters, honest latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable <= 64);
    REQUIRE(automatable == static_cast<int>(vt::kAutomatableCount));
    REQUIRE(p.getLatencySamples() == vt::Engine::latencyForOversampling(2));
    REQUIRE(p.acceptsMidi());
    REQUIRE_FALSE(p.producesMidi());
    REQUIRE(p.getTailLengthSeconds() > 0.05);

    // Host-typed parameter text parsing round-trips cleanly via getValueForText().
    auto* cutoff = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("filtCutoff"));
    REQUIRE(cutoff != nullptr);
    const float norm2k4 = cutoff->getValueForText("2.4k");
    REQUIRE(std::abs(cutoff->convertFrom0to1(norm2k4) - 2400.0f) < 12.0f);

    auto* wgDec = dynamic_cast<juce::RangedAudioParameter*>(p.state.getParameter("wgDecay"));
    REQUIRE(wgDec != nullptr);
    const float norm1500 = wgDec->getValueForText("1.5 s");
    REQUIRE(std::abs(wgDec->convertFrom0to1(norm1500) - 1500.0f) < 15.0f);

    juce::AudioProcessor::BusesLayout stereo;
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(p.isBusesLayoutSupported(stereo));

    juce::AudioProcessor::BusesLayout mono;
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    REQUIRE(p.isBusesLayoutSupported(mono));
}

TEST_CASE("Vitrelith state recalls parameters, routes, curves, Free EG lanes, MPE, and renderQuality", "[plugin]") {
    GuiSession s;
    auto& p1 = *s.proc;
    vt::PluginModel m1(p1);

    m1.begin(vt::ParamId::filtCutoff);
    m1.set(vt::ParamId::filtCutoff, 1450.0f);
    m1.end(vt::ParamId::filtCutoff);

    m1.begin(vt::ParamId::wgDispersion);
    m1.set(vt::ParamId::wgDispersion, 0.68f);
    m1.end(vt::ParamId::wgDispersion);

    m1.begin(vt::ParamId::morph);
    m1.set(vt::ParamId::morph, 0.52f);
    m1.end(vt::ParamId::morph);

    hba::dsp::Curve customFree{};
    customFree.count = 3;
    customFree.points[0] = {0.0f, -0.8f, 0.0f, hba::dsp::Segment::line};
    customFree.points[1] = {0.5f, 0.9f, 0.0f, hba::dsp::Segment::smooth};
    customFree.points[2] = {0.99f, -0.2f, 0.0f, hba::dsp::Segment::line};
    m1.beginFreeEdit();
    m1.setFreeCurve(1, customFree);
    m1.endFreeEdit();

    REQUIRE(p1.supportsMPE());
    p1.mpe.set(true);
    p1.renderQuality.set(2);

    const auto edits = hba::host::editModel(m1);
    REQUIRE(hba::host::missingEdits(m1, edits).empty());

    juce::MemoryBlock stateBytes;
    p1.getStateInformation(stateBytes);
    REQUIRE(stateBytes.getSize() > 100u);

    auto p2 = std::make_unique<vt::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));
    CHECK(hba::host::missingEdits(vt::PluginModel(*p2), edits).empty());

    REQUIRE(std::abs(p2->currentParams()[vt::ParamId::filtCutoff] - 1450.0f) < 4.0f);
    REQUIRE(std::abs(p2->currentParams()[vt::ParamId::wgDispersion] - 0.68f) < 0.01f);
    REQUIRE(std::abs(p2->currentParams()[vt::ParamId::morph] - 0.52f) < 0.01f);
    REQUIRE(p2->freeCurves.get(1).count == 3);
    REQUIRE(p2->freeCurves.get(1).points[1].y == Catch::Approx(0.9f).margin(0.01f));
    REQUIRE(p2->mpe.on());
    REQUIRE(p2->renderQuality.step() == 2);
}

TEST_CASE("Vitrelith MIDI Learn refuses CC1, CC64, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("Vitrelith RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto make = [] { return std::make_unique<vt::PluginProcessor>(); };

    hba::host::BounceSetup setup;
    setup.liveStep = 0; // 1x live
    setup.frames = 16384;
    setup.note = 88; // E6 (1318.5 Hz) — clearly reveals 4x nonlinear waveguide, VPM & ADAA2 stage oversampling!
    setup.patch = [](juce::AudioProcessor& proc) {
        hba::host::setParameter(proc, "vpmIndex", 0.72f);
        hba::host::setParameter(proc, "vpmShape", 0.65f);
        hba::host::setParameter(proc, "vpmDirect", 0.65f);
        hba::host::setParameter(proc, "wgNonlin", 0.70f);
        hba::host::setParameter(proc, "filtDrive", 0.75f);
        hba::host::setParameter(proc, "filtCutoff", 11000.0f);
        hba::host::setParameter(proc, "roomMix", 0.0f);
        hba::host::setParameter(proc, "tankMix", 0.0f);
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
    REQUIRE(found.bounceLatency == vt::Engine::latencyForOversampling(4));
    REQUIRE(found.differenceDb > -90.0);

    const auto session = hba::host::checkRenderQualitySession(make, /*step=*/2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Vitrelith Bouncer renders stereo drag-out WAV stem cleanly", "[plugin]") {
    GuiSession s;
    vt::BounceRequest req;
    req.params = s.proc->currentParams();
    req.routes = s.proc->modulation.routes();
    req.curves = s.proc->curves.all();
    req.freeCurves = s.proc->freeCurves.all();
    req.sampleRate = 48000.0;
    req.bpm = 128.0;
    req.oversampling = 1;
    REQUIRE(s.proc->bouncer.start(req, "Init"));

    for (int tries = 0; tries < 200 && s.proc->bouncer.state() == vt::ui::BounceState::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(s.proc->bouncer.state() == vt::ui::BounceState::ready);
    const auto file = s.proc->bouncer.file();
    REQUIRE(file.existsAsFile());
    REQUIRE(file.getSize() > 4096);
    file.deleteFile();
}

TEST_CASE("Vitrelith PluginEditor constructs and destroys cleanly", "[plugin]") {
    GuiSession s;
    std::unique_ptr<juce::AudioProcessorEditor> ed(s.proc->createEditor());
    REQUIRE(ed != nullptr);
    REQUIRE(ed->getWidth() > 400);
    REQUIRE(ed->getHeight() > 300);
}

TEST_CASE("Vitrelith handles prime/odd block sizes, mono bus downmix, bypass, and off-thread state load", "[plugin]") {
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

    // Off-thread state load with changed quality must defer latency sync safely to message thread
    auto src = std::make_unique<vt::PluginProcessor>();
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
    REQUIRE(p.getLatencySamples() == vt::Engine::latencyForOversampling(4));
}

TEST_CASE("Every Vitrelith program opens with eight playable macros and a distinct first gesture",
          "[plugin][programs]") {
    GuiSession s;
    auto& p = *s.proc;
    REQUIRE(p.getNumPrograms() == 100);
    std::set<std::string> firstNames;
    std::set<std::set<vt::ModDest>> gestures;
    for (int i = 0; i < p.getNumPrograms(); ++i) {
        p.setCurrentProgram(i);
        const auto labels = p.modulation.macroNames();
        const auto routes = p.modulation.routes();
        const auto params = p.currentParams();
        CAPTURE(i, labels);
        CHECK(p.getProgramName(i).toStdString() == p.presets.currentName());
        CHECK(firstNames.insert(labels.front()).second);
        const std::set<std::string> names(labels.begin(), labels.end());
        CHECK(names.size() == vt::kMacroCount);
        CHECK_FALSE(names.contains(""));
        const auto used = std::count_if(routes.begin(), routes.end(), [](const auto& r) { return r.active(); });
        CHECK(used <= vt::kModSlotCount - 4);
        for (int k = 0; k < vt::kMacroCount; ++k) {
            CAPTURE(k);
            CHECK(params[vt::macroParam(k)] == 0.0f);
            std::set<vt::ModDest> targets;
            bool shaped = false;
            for (const auto& route : routes) {
                if (!route.active() || route.source != vt::macroSource(k) ||
                    route.dest == vt::Matrix::destFor(vt::ParamId::outputGain))
                    continue;
                targets.insert(route.dest);
                shaped |= !route.map.empty();
            }
            CHECK(shaped);
            CHECK(targets.size() >= 2);
            if (k == 0)
                CHECK(gestures.insert(targets).second);
        }
    }
}

TEST_CASE("Vitrelith HostPrograms, Undo/Redo, A/B, dest groups, and partial state load work end to end",
          "[plugin][programs]") {
    GuiSession s;
    auto& p = *s.proc;
    REQUIRE(p.getNumPrograms() == static_cast<int>(hba::product::programs.size()));
    REQUIRE(p.getNumPrograms() == 100);
    CHECK(p.getProgramName(-1).isEmpty());
    CHECK(p.getProgramName(p.getNumPrograms()).isEmpty());

    vt::PluginModel m(p);
    const float before = m.get(vt::ParamId::filtCutoff);
    m.begin(vt::ParamId::filtCutoff);
    m.set(vt::ParamId::filtCutoff, 680.0f);
    m.end(vt::ParamId::filtCutoff);
    REQUIRE(m.canUndo());
    CHECK(m.get(vt::ParamId::filtCutoff) == Catch::Approx(680.0f).margin(4.0f));
    m.undo();
    CHECK(m.get(vt::ParamId::filtCutoff) == Catch::Approx(before).margin(4.0f));
    REQUIRE(m.canRedo());
    m.redo();
    CHECK(m.get(vt::ParamId::filtCutoff) == Catch::Approx(680.0f).margin(4.0f));

    m.toggleAB();
    CHECK(m.isSlotB());
    m.begin(vt::ParamId::filtCutoff);
    m.set(vt::ParamId::filtCutoff, 3100.0f);
    m.end(vt::ParamId::filtCutoff);
    m.toggleAB();
    CHECK_FALSE(m.isSlotB());
    CHECK(m.get(vt::ParamId::filtCutoff) == Catch::Approx(680.0f).margin(4.0f));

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
    juce::ValueTree partial("Vitrelith");
    juce::ValueTree onlyOne("PARAM");
    onlyOne.setProperty("id", "vpmIndex", nullptr);
    onlyOne.setProperty("value", 0.77f, nullptr);
    partial.appendChild(onlyOne, nullptr);
    juce::MemoryBlock bytes;
    if (const auto xml = partial.createXml())
        juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
    p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));

    CHECK_FALSE(m.canUndo());
    CHECK_FALSE(m.canRedo());
    CHECK_FALSE(m.isSlotB());
    CHECK(p.currentParams()[vt::ParamId::vpmIndex] == Catch::Approx(0.77f).margin(0.01f));
    CHECK(p.currentParams()[vt::ParamId::filtCutoff] ==
          Catch::Approx(vt::specOf(vt::ParamId::filtCutoff).def).margin(4.0f));
}

TEST_CASE("Vitrelith plays exact frequencies under A4 reference pitch, Scala .scl/.kbm, live MTS-ESP, and MTS SysEx",
          "[plugin][tuning]") {
    hba::host::test::probeMicrotuning<vt::PluginProcessor>([](vt::PluginProcessor& proc) {
        using hba::host::test::tuning_detail::setHostParam;
        setHostParam(proc.state, "excModel", 2.0f); // Bow (sustained waveguide excitation)
        setHostParam(proc.state, "excForce", 0.75f);
        setHostParam(proc.state, "wgLevel", 1.0f);
        setHostParam(proc.state, "wgDecay", 0.92f);
        setHostParam(proc.state, "wgDamp", 0.15f);
        setHostParam(proc.state, "wgDispersion", 0.0f);
        setHostParam(proc.state, "wgNonlin", 0.0f);
        setHostParam(proc.state, "bodyLevel", 0.0f);
        setHostParam(proc.state, "formantMix", 0.0f);
        setHostParam(proc.state, "subLevel", 0.0f);
        setHostParam(proc.state, "unisonVoices", 0.0f);
        setHostParam(proc.state, "unisonDetune", 0.0f);
        setHostParam(proc.state, "glideMs", 0.0f);
        setHostParam(proc.state, "filtCutoff", 18000.0f);
        setHostParam(proc.state, "filtRes", 0.0f);
        setHostParam(proc.state, "roomMix", 0.0f);
        setHostParam(proc.state, "tankMix", 0.0f);
        setHostParam(proc.state, "ampAttack", 2.0f);
        setHostParam(proc.state, "ampSustain", 1.0f);
        setHostParam(proc.state, "ampRelease", 15.0f);
        proc.modulation.setRoutes(vt::ModRoutes{});
    });
}

TEST_CASE("Vitrelith hears lift speed on its own member, while ordinary MIDI retains its envelope", "[plugin][mpe]") {
    const auto tail = [](bool enabled, int velocity) {
        GuiSession s;
        s.proc->mpe.set(enabled);
        juce::AudioBuffer<float> audio(2, 256);
        double energy = 0;
        for (int block = 0; block < 50; ++block) {
            juce::MidiBuffer midi;
            if (block == 0)
                midi.addEvent(juce::MidiMessage::noteOn(2, 53, 0.9f), 0);
            if (block == 20)
                midi.addEvent(juce::MidiMessage::noteOff(2, 53, static_cast<juce::uint8>(velocity)), 0);
            audio.clear();
            s.proc->processBlock(audio, midi);
            if (block >= 25)
                energy += audio.getRMSLevel(0, 0, 256);
        }
        return energy;
    };
    CHECK(tail(false, 0) == tail(false, 127));
    CHECK(tail(true, 127) < 0.9 * tail(true, 0));
}

TEST_CASE("MPE sustain and panic belong to the sending member", "[plugin][mpe]") {
    hba::host::test::probeMemberIsolation<vt::PluginProcessor>();
}
