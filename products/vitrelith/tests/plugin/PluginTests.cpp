// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/held_touch_probe.h>
#include <hba/host/test/mpe_probe.h>
#include <hba/host/model_edits.h>
#include <hba/host/message_thread.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/test/tuning_probe.h>
#include <hba/host/wheel_export_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {
struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<vt::PluginProcessor> proc = std::make_unique<vt::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};

struct SongTempo final : juce::AudioPlayHead {
    double bpm = 120.0;
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setBpm(bpm);
        info.setPpqPosition(ppq);
        info.setIsPlaying(true);
        return info;
    }
};
} // namespace

TEST_CASE("Vitrelith exposes musical controls, honest latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable == vt::kAutomatableCount + hba::core::kDepthSlots);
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

    vt::BounceRequest req;
    req.bpm = 120.0;
    req.oversampling = 1;

    SECTION("a macro can stretch a 100 ms release") {
        CHECK(vt::renderBounce(req, [] { return true; }).empty());
        req.params[vt::ParamId::roomMix] = 0.0f;
        req.params[vt::ParamId::tankMix] = 0.0f;
        req.params[vt::ParamId::ampRelease] = 100.0f;
        req.params[vt::ParamId::macro1] = 1.0f;
        const int plain = frames(vt::renderBounce(req, never));
        req.routes[0] = {vt::ModSource::macro1, *vt::Matrix::destFor(vt::ParamId::ampRelease), 1.0f};
        const auto audio = vt::renderBounce(req, never);
        CHECK(plain == kHoldFrames + 6398); // the envelope idles 1.333 releases on
        CHECK(frames(audio) > plain + 24000);
        CHECK(peakOver(audio, plain, plain + 2400) > 1.0e-3f);
        CHECK(audio.back() == 0.0f);
    }

    SECTION("a long release is kept for eight seconds and faded, not chopped") {
        req.params[vt::ParamId::ampRelease] = 10000.0f;
        req.params[vt::ParamId::wgDecay] = 16000.0f;
        req.params[vt::ParamId::bodyDecay] = 12000.0f;
        const auto audio = vt::renderBounce(req, never);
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
             {"09-concrete-chord-pulse", "24-glass-bell-keys", "84-frozen-rosin", "87-paper-cathedral"}) {
            std::string error;
            const auto file = juce::File(VT_PRESET_DIR).getChildFile(juce::String(stem) + ".json");
            const auto preset = vt::parsePreset(file.loadFileAsString().toStdString(), &error);
            INFO(stem << " " << error);
            REQUIRE(preset.has_value());
            req.params = preset->params;
            req.routes = preset->routes;
            req.curves = preset->curves;
            req.freeCurves = preset->freeCurves;
            const auto audio = vt::renderBounce(req, never);
            const int n = frames(audio);
            CHECK(peakOver(audio, n - 960, n) < 0.0001f * peakOver(audio, 0, n));
            CHECK(audio.back() == 0.0f);
        }
    }
}

TEST_CASE("A dragged-out WAV plays at the song's tempo, slow or fast", "[plugin][bounce]") {
    vt::BounceRequest req;
    req.oversampling = 1;
    req.params[vt::ParamId::roomMix] = 0.0f;
    req.params[vt::ParamId::tankMix] = 0.0f;
    req.params[vt::ParamId::mod1On] = 1.0f;
    req.params[vt::ParamId::mod1Depth] = 1.0f;
    req.routes[0] = {vt::ModSource::mod1, *vt::Matrix::destFor(vt::ParamId::filtCutoff), 1.0f};
    for (const double bpm : {20.0, 50.0, 120.0, 250.0, 400.0}) {
        INFO(bpm << " bpm");
        req.bpm = bpm;
        const auto file = vt::renderBounce(req, [] { return false; });

        vt::Engine song;
        song.prepare(req.sampleRate, 256);
        song.setRoutes(req.routes);
        song.setOversamplingOverride(1);
        song.noteOn(48, 0.86f);
        song.noteOn(51, 0.78f);
        song.noteOn(55, 0.78f);
        song.noteOn(58, 0.76f);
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

TEST_CASE("Motion lanes and Free EG step when the song's beat says, live and in the dragged-out WAV",
          "[plugin][bounce][tempo]") {
    // A sine that a lane silences half way through each quarter note.
    vt::BounceRequest req;
    req.oversampling = 1;
    for (const auto id : {vt::ParamId::excLevel, vt::ParamId::vpmToRes, vt::ParamId::vpmIndex, vt::ParamId::vpmFeedback,
                          vt::ParamId::vpmShape, vt::ParamId::subLevel, vt::ParamId::wgLevel, vt::ParamId::bodyLevel,
                          vt::ParamId::formantMix, vt::ParamId::filtDrive, vt::ParamId::roomMix, vt::ParamId::tankMix})
        req.params[id] = 0.0f;
    req.params[vt::ParamId::filtModel] = static_cast<float>(vt::FilterModel::bypass);
    req.params[vt::ParamId::voiceMode] = static_cast<float>(vt::VoiceMode::mono);
    req.params[vt::ParamId::vpmDirect] = 0.85f;
    req.params[vt::ParamId::ampAttack] = vt::specOf(vt::ParamId::ampAttack).min;
    req.params[vt::ParamId::mod1Rate] = 7.0f;  // 1/4
    req.params[vt::ParamId::mod1Shape] = 6.0f; // Custom
    req.params[vt::ParamId::mod1Depth] = 1.0f;
    req.params[vt::ParamId::freeEgLength] = 0.0f; // 1/2 bar
    req.params[vt::ParamId::freeEgRate] = 2.0f;
    hba::dsp::Curve step{};
    step.count = 2;
    step.points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::hold};
    step.points[1] = {0.5f, -1.0f, 0.0f, hba::dsp::Segment::hold};
    req.curves[0] = step;
    req.freeCurves[0] = step;

    vt::ModSource source = vt::ModSource::mod1;
    SECTION("a Motion lane in step with the song") { req.params[vt::ParamId::mod1Mode] = 0.0f; }
    SECTION("a Motion lane that starts with the note") { req.params[vt::ParamId::mod1Mode] = 1.0f; }
    SECTION("Free EG") {
        req.params[vt::ParamId::freeEgMode] = static_cast<float>(vt::FreeEgMode::loop);
        source = vt::ModSource::free1;
    }
    req.routes[0] = {source, *vt::Matrix::destFor(vt::ParamId::vpmDirect), 1.0f};

    // When the sine falls silent, in seconds: the first 8 ms without a sample above a tenth of its opening level.
    const auto silentAt = [](const std::vector<float>& left) {
        constexpr std::size_t kWindow = 384;
        const auto peak = [&left](std::size_t from, std::size_t n) {
            float p = 0.0f;
            for (std::size_t i = from; i < from + n; ++i)
                p = std::max(p, std::abs(left[i]));
            return p;
        };
        const float opening = peak(480, 960);
        REQUIRE(opening > 0.01f);
        for (std::size_t at = 480; at + kWindow <= left.size(); at += 24)
            if (peak(at, kWindow) < 0.1f * opening)
                return static_cast<double>(at) / 48000.0;
        return -1.0;
    };

    for (const double bpm : {20.0, 45.0, 120.0, 280.0, 400.0}) {
        const double expected = 0.5 * 60.0 / bpm;
        INFO(bpm << " bpm: the lane steps at " << expected << " s");

        req.bpm = bpm;
        std::vector<float> file;
        const auto audio = vt::renderBounce(req, [] { return false; });
        for (std::size_t i = 0; i < audio.size(); i += 2u)
            file.push_back(audio[i]);
        CHECK(silentAt(file) == Catch::Approx(expected).margin(0.012));

        GuiSession s;
        for (std::size_t i = 0; i < vt::kParamCount; ++i)
            hba::host::setParameter(*s.proc, juce::String(std::string(vt::kParams[i].key)), req.params.values[i]);
        s.proc->modulation.setRoutes(req.routes);
        s.proc->curves.set(0, step);
        s.proc->freeCurves.set(0, step);
        SongTempo song;
        song.bpm = bpm;
        s.proc->setPlayHead(&song);
        std::vector<float> live;
        juce::AudioBuffer<float> block(2, 256);
        while (live.size() < 96000u) {
            juce::MidiBuffer midi;
            if (live.empty())
                midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.9f), 0);
            block.clear();
            s.proc->processBlock(block, midi);
            live.insert(live.end(), block.getReadPointer(0), block.getReadPointer(0) + 256);
            song.ppq += 256.0 * bpm / 60.0 / 48000.0;
        }
        s.proc->setPlayHead(nullptr);
        CHECK(silentAt(live) == Catch::Approx(expected).margin(0.012));
    }
}

TEST_CASE("A finished WAV is dropped once the host changes the sound or tempo, and made again if its file is gone",
          "[plugin][bounce]") {
    GuiSession s;
    vt::PluginModel model(*s.proc);
    hba::host::setParameter(*s.proc, "tankMix", 0.0f);
    const auto finish = [&model] {
        for (int tries = 0; tries < 400 && model.bounceState() == vt::ui::BounceState::rendering; ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        return model.bounceState() == vt::ui::BounceState::ready;
    };
    model.prepareWavBounce(true);
    REQUIRE(finish());
    const auto first = s.proc->bouncer.file();
    hba::host::setParameter(*s.proc, "filtCutoff", 900.0f);
    CHECK(model.bounceState() == vt::ui::BounceState::idle);

    model.prepareWavBounce(false);
    REQUIRE(finish());
    const auto second = s.proc->bouncer.file();
    CHECK(second != first);
    model.prepareWavBounce(false);
    CHECK(s.proc->bouncer.file() == second);

    SongTempo song;
    song.bpm = 90.0;
    s.proc->setPlayHead(&song);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    s.proc->processBlock(audio, midi);
    CHECK(model.bounceState() == vt::ui::BounceState::idle);
    model.prepareWavBounce(false);
    REQUIRE(finish());
    const auto third = s.proc->bouncer.file();
    CHECK(third != second);

    REQUIRE(third.deleteFile());
    model.startWavDrag();
    REQUIRE(finish());
    CHECK(s.proc->bouncer.file().existsAsFile());
    s.proc->setPlayHead(nullptr);
    for (const auto& file : {first, second, s.proc->bouncer.file()})
        file.deleteFile();
}

TEST_CASE("The dragged-out WAV plays the mod wheel where the player has it", "[plugin][bounce]") {
    GuiSession s;
    vt::PluginModel model(*s.proc);
    const auto faults = hba::host::probeWheelExport(
        *s.proc, model, static_cast<int>(vt::ModSource::wheel),
        {static_cast<int>(vt::ParamId::filtCutoff), static_cast<int>(vt::ParamId::ampAttack)});
    CHECK(faults == std::vector<std::string>{});
}

TEST_CASE("Vitrelith's meters rest while the host bypasses it, and its voices play on", "[plugin][bypass]") {
    GuiSession s;
    auto& p = *s.proc;
    hba::host::setParameter(p, "outputGain", vt::spec(vt::ParamId::outputGain).max);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    for (const int note : {36, 48, 55})
        midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
    for (int block = 0; block < 8; ++block)
        p.processBlock(audio, midi);
    const auto heard = p.telemetry.read();
    REQUIRE(heard.peakL > 0.01f);
    REQUIRE(heard.peakR > 0.01f);
    REQUIRE(heard.limiterGrDb < 0.0f);
    REQUIRE(heard.activeVoices == 3);
    p.processBlockBypassed(audio, midi);
    const auto passed = p.telemetry.read();
    CHECK(passed.peakL == 0.0f);
    CHECK(passed.peakR == 0.0f);
    CHECK(passed.limiterGrDb == 0.0f);
    CHECK(passed.activeVoices == 3);
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<vt::PluginProcessor>();
    vt::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setTouchPlay(on, 60); }) == "");
}
