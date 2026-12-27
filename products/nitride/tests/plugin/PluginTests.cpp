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
#include <cmath>
#include <initializer_list>
#include <thread>
#include <string>
#include <vector>

namespace {
struct GuiSession {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<hl::PluginProcessor> proc = std::make_unique<hl::PluginProcessor>();
    GuiSession() { proc->prepareToPlay(48000.0, 256); }
};

struct SongTempo final : juce::AudioPlayHead {
    double bpm = 120.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setBpm(bpm);
        info.setPpqPosition(0.0);
        info.setIsPlaying(true);
        return info;
    }
};
} // namespace

TEST_CASE("Nitride exposes musical controls, honest latency, and stereo/mono synth buses", "[plugin]") {
    GuiSession s;
    auto& p = *s.proc;
    int automatable = 0;
    for (auto* param : p.getParameters())
        if (param->isAutomatable())
            ++automatable;
    REQUIRE(automatable == hl::kAutomatableCount + hba::core::kDepthSlots);
    REQUIRE(p.getLatencySamples() == hl::Engine::latencyForOversampling(2));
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

TEST_CASE("Nitride state recalls parameters, routes, curves, MPE, and renderQuality", "[plugin]") {
    GuiSession s;
    auto& p1 = *s.proc;
    hl::PluginModel m1(p1);

    m1.begin(hl::ParamId::filt1Cutoff);
    m1.set(hl::ParamId::filt1Cutoff, 1180.0f);
    m1.end(hl::ParamId::filt1Cutoff);

    m1.begin(hl::ParamId::oscBFmAmt);
    m1.set(hl::ParamId::oscBFmAmt, 0.54f);
    m1.end(hl::ParamId::oscBFmAmt);

    p1.mpe.set(true);
    p1.renderQuality.set(2);

    const auto edits = hba::host::editModel(m1);
    REQUIRE(hba::host::missingEdits(m1, edits).empty());

    juce::MemoryBlock stateBytes;
    p1.getStateInformation(stateBytes);
    REQUIRE(stateBytes.getSize() > 100u);

    auto p2 = std::make_unique<hl::PluginProcessor>();
    p2->prepareToPlay(48000.0, 256);
    p2->setStateInformation(stateBytes.getData(), static_cast<int>(stateBytes.getSize()));
    CHECK(hba::host::missingEdits(hl::PluginModel(*p2), edits).empty());

    REQUIRE(std::abs(p2->currentParams()[hl::ParamId::filt1Cutoff] - 1180.0f) < 2.5f);
    REQUIRE(std::abs(p2->currentParams()[hl::ParamId::oscBFmAmt] - 0.54f) < 0.01f);
    REQUIRE(p2->mpe.on());
    REQUIRE(p2->renderQuality.step() == 2);
}

TEST_CASE("Nitride MIDI Learn refuses CC1, CC64, CC74 and learns musical controls cleanly", "[plugin]") {
    GuiSession s;
    auto& learn = s.proc->midiLearn();
    REQUIRE_FALSE(learn.table().learnable(hba::core::kModWheelCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSustainCc.cc));
    REQUIRE_FALSE(learn.table().learnable(hba::core::kSlideCc.cc));
    REQUIRE(learn.table().learnable(21));
}

TEST_CASE("Nitride RenderQuality switches cleanly between live and offline bounce", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto make = [] { return std::make_unique<hl::PluginProcessor>(); };

    hba::host::BounceSetup setup;
    setup.liveStep = 0; // 1x live
    setup.frames = 16384;
    setup.note = 93; // A6 (1760 Hz) — reveals 4x Thru-Zero FM & ADAA1 shaper oversampling cleanly
    setup.patch = [](juce::AudioProcessor& proc) {
        hba::host::setParameter(proc, "oscATable", 6.0f);
        hba::host::setParameter(proc, "oscBFmAmt", 0.65f);
        hba::host::setParameter(proc, "driveMode", static_cast<float>(hl::DriveMode::waveWrap));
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
    REQUIRE(found.bounceLatency == hl::Engine::latencyForOversampling(4));
    REQUIRE(found.differenceDb > -90.0);

    const auto session = hba::host::checkRenderQualitySession(make, /*step=*/2);
    REQUIRE(session.restored == 2);
    REQUIRE(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Nitride Bouncer renders stereo drag-out WAV stem cleanly", "[plugin]") {
    GuiSession s;
    hl::BounceRequest req;
    req.params = s.proc->currentParams();
    req.routes = s.proc->modulation.routes();
    req.curves = s.proc->curves.all();
    req.sampleRate = 48000.0;
    req.bpm = 128.0;
    req.oversampling = 1;
    REQUIRE(s.proc->bouncer.start(req, "Init"));

    for (int tries = 0; tries < 200 && s.proc->bouncer.state() == hl::ui::BounceState::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(s.proc->bouncer.state() == hl::ui::BounceState::ready);
    const auto file = s.proc->bouncer.file();
    REQUIRE(file.existsAsFile());
    REQUIRE(file.getSize() > 4096);
    file.deleteFile();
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
    constexpr double kSr = 48000.0;
    constexpr int kHoldFrames = 96000; // a bar at 120 bpm

    hl::BounceRequest req;
    req.sampleRate = kSr;
    req.bpm = 120.0;
    req.oversampling = 1;
    req.params[hl::ParamId::chorusMix] = 0.0f;
    req.params[hl::ParamId::phaserMix] = 0.0f;

    SECTION("the bounce honours the tuning map and cancellation") {
        req.tuning.mapped.fill(false);
        const auto audio = hl::renderBounce(req, never);
        REQUIRE_FALSE(audio.empty());
        CHECK(peakOver(audio, 0, frames(audio)) == 0.0f);
        CHECK(hl::renderBounce(req, [] { return true; }).empty());
    }

    SECTION("a macro can stretch a 100 ms release to 800 ms") {
        req.params[hl::ParamId::echoMix] = 0.0f;
        req.params[hl::ParamId::ampRelease] = 100.0f;
        req.params[hl::ParamId::macro1] = 1.0f;
        req.routes[0] = {hl::ModSource::macro1, *hl::Matrix::destFor(hl::ParamId::ampRelease), 1.0f};
        const auto audio = hl::renderBounce(req, never);
        REQUIRE(frames(audio) == kHoldFrames + 40800);
        CHECK(peakOver(audio, kHoldFrames + 7200, kHoldFrames + 9600) > 0.001f);
        CHECK(audio.back() == 0.0f);
    }

    SECTION("a dry pad with a 2.8 s release is not cut at 2.5 s") {
        req.params[hl::ParamId::echoMix] = 0.0f;
        req.params[hl::ParamId::ampRelease] = 2800.0f;
        const auto audio = hl::renderBounce(req, never);
        const int n = frames(audio);
        // The engine's figure: the release and 50 ms.
        REQUIRE(n == kHoldFrames + 136800);
        const float held = peakOver(audio, kHoldFrames - 4800, kHoldFrames);
        REQUIRE(held > 0.01f);
        CHECK(peakOver(audio, n - 256, n) < 1.0e-3f * held);
        CHECK(audio[audio.size() - 2u] == 0.0f);
        CHECK(audio[audio.size() - 1u] == 0.0f);
    }

    SECTION("a long echo is kept for eight seconds and faded, not chopped") {
        req.params[hl::ParamId::ampRelease] = 2800.0f;
        req.params[hl::ParamId::echoMix] = 0.6f;
        req.params[hl::ParamId::echoSync] = 1.0f;
        req.params[hl::ParamId::echoDiv] = static_cast<float>(hl::choices::echoDiv.size() - 1u);
        req.params[hl::ParamId::echoFeedback] = 0.90f;
        const auto audio = hl::renderBounce(req, never);
        const int n = frames(audio);
        REQUIRE(n == kHoldFrames + 8 * 48000);
        // Still sounding a second before the end, which is why it is faded over the last half second.
        const float before = peakOver(audio, n - 48000, n - 24000);
        REQUIRE(before > 1.0e-3f);
        CHECK(peakOver(audio, n - 256, n) < 0.01f * before);
        CHECK(audio[audio.size() - 2u] == 0.0f);
        CHECK(audio[audio.size() - 1u] == 0.0f);
    }
}

TEST_CASE("A dragged-out WAV plays at the song's tempo, slow or fast", "[plugin][bounce]") {
    hl::BounceRequest req;
    req.oversampling = 1;
    req.params[hl::ParamId::echoMix] = 0.0f;
    req.params[hl::ParamId::mod1On] = 1.0f;
    req.params[hl::ParamId::mod1Depth] = 1.0f;
    req.routes[0] = hl::Matrix::route(hl::ModSource::mod1, hl::ParamId::filt1Cutoff, 1.0f);
    for (const double bpm : {20.0, 50.0, 120.0, 250.0, 400.0}) {
        INFO(bpm << " bpm");
        req.bpm = bpm;
        const auto file = hl::renderBounce(req, [] { return false; });

        hl::Engine song;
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

TEST_CASE("A finished WAV is dropped once the host changes the sound or tempo, and made again if its file is gone",
          "[plugin][bounce]") {
    GuiSession s;
    hl::PluginModel model(*s.proc);
    hba::host::setParameter(*s.proc, "echoMix", 0.0f);
    const auto finish = [&model] {
        for (int tries = 0; tries < 400 && model.bounceState() == hl::ui::BounceState::rendering; ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        return model.bounceState() == hl::ui::BounceState::ready;
    };
    model.prepareWavBounce(true);
    REQUIRE(finish());
    const auto first = s.proc->bouncer.file();
    hba::host::setParameter(*s.proc, "filt1Cutoff", 900.0f);
    CHECK(model.bounceState() == hl::ui::BounceState::idle);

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
    CHECK(model.bounceState() == hl::ui::BounceState::idle);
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

TEST_CASE("Nitride PluginEditor constructs and destroys cleanly", "[plugin]") {
    GuiSession s;
    std::unique_ptr<juce::AudioProcessorEditor> ed(s.proc->createEditor());
    REQUIRE(ed != nullptr);
    REQUIRE(ed->getWidth() > 400);
    REQUIRE(ed->getHeight() > 300);
}

TEST_CASE("Nitride handles prime/odd block sizes, mono bus downmix, bypass, and off-thread state load", "[plugin]") {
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
    }

    // 4. Off-thread state load with changed quality (1x -> 4x) and renderQuality must defer latency sync safely
    auto src = std::make_unique<hl::PluginProcessor>();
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
    REQUIRE(p.getLatencySamples() == hl::Engine::latencyForOversampling(4));
}

TEST_CASE("Nitride HostPrograms, Undo/Redo, A/B, and state-load reset/defaults work end to end", "[plugin][programs]") {
    GuiSession s;
    auto& p = *s.proc;
    REQUIRE(p.getNumPrograms() == static_cast<int>(hba::product::programs.size()));
    REQUIRE(p.getNumPrograms() == 107);
    std::array<bool, hl::kTablesPerBank> used{};
    for (int i = p.getNumPrograms() - 1; i >= 0; --i) {
        p.setCurrentProgram(i);
        const auto params = p.currentParams();
        REQUIRE(params.choice(hl::ParamId::oscABank) == (i >= 57 ? 1 : 0));
        if (i >= 57)
            used[static_cast<std::size_t>(params.choice(hl::ParamId::oscATable))] = true;
    }
    for (bool present : used)
        CHECK(present);
    CHECK(p.getProgramName(-1).isEmpty());
    CHECK(p.getProgramName(p.getNumPrograms()).isEmpty());

    REQUIRE(p.presets.all().size() > 5);
    const hl::Preset p5 = p.presets.all()[5];
    CHECK(p.getProgramName(5).toStdString() == p5.name);
    p.setCurrentProgram(5);
    CHECK(p.getCurrentProgram() == 5);
    CHECK(p.presets.currentName() == p5.name);
    CHECK(p.currentParams()[hl::ParamId::filt1Cutoff] ==
          Catch::Approx(p5.params[hl::ParamId::filt1Cutoff]).epsilon(1e-2f));

    // Undo/Redo and A/B history
    hl::PluginModel m(p);
    const float before = m.get(hl::ParamId::filt1Cutoff);
    m.begin(hl::ParamId::filt1Cutoff);
    m.set(hl::ParamId::filt1Cutoff, 620.0f);
    m.end(hl::ParamId::filt1Cutoff);
    REQUIRE(m.canUndo());
    CHECK(m.get(hl::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));
    m.undo();
    CHECK(m.get(hl::ParamId::filt1Cutoff) == Catch::Approx(before).margin(2.0f));
    REQUIRE(m.canRedo());
    m.redo();
    CHECK(m.get(hl::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));

    m.toggleAB();
    CHECK(m.isSlotB());
    m.begin(hl::ParamId::filt1Cutoff);
    m.set(hl::ParamId::filt1Cutoff, 3100.0f);
    m.end(hl::ParamId::filt1Cutoff);
    m.toggleAB();
    CHECK_FALSE(m.isSlotB());
    CHECK(m.get(hl::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));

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

    p.setCurrentProgram(57);
    juce::MemoryBlock contrast;
    p.getStateInformation(contrast);
    p.setCurrentProgram(0);
    p.setStateInformation(contrast.getData(), static_cast<int>(contrast.getSize()));
    REQUIRE(p.currentParams().choice(hl::ParamId::oscABank) == 1);

    // setStateInformation resets Undo/Redo & A/B and fills missing parameters with defaults
    juce::ValueTree partial("Nitride");
    juce::ValueTree onlyOne("PARAM");
    onlyOne.setProperty("id", "oscBFmAmt", nullptr);
    onlyOne.setProperty("value", 0.77f, nullptr);
    partial.appendChild(onlyOne, nullptr);
    juce::MemoryBlock bytes;
    if (const auto xml = partial.createXml())
        juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
    p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(p.currentParams().choice(hl::ParamId::oscABank) == 0);

    CHECK_FALSE(m.canUndo());
    CHECK_FALSE(m.canRedo());
    CHECK_FALSE(m.isSlotB());
    CHECK(p.currentParams()[hl::ParamId::oscBFmAmt] == Catch::Approx(0.77f).margin(0.01f));
    CHECK(p.currentParams()[hl::ParamId::filt1Cutoff] ==
          Catch::Approx(hl::spec(hl::ParamId::filt1Cutoff).def).margin(2.0f));
}

TEST_CASE("A session with Echo or Phaser Feedback past its end loads at the end", "[plugin][state]") {
    GuiSession s;
    juce::ValueTree saved("Nitride");
    for (const auto& [id, value] : {std::pair{"echoFeedback", 0.92f}, std::pair{"phaserFeedback", 0.85f}}) {
        juce::ValueTree param("PARAM");
        param.setProperty("id", id, nullptr);
        param.setProperty("value", value, nullptr);
        saved.appendChild(param, nullptr);
    }
    juce::MemoryBlock bytes;
    if (const auto xml = saved.createXml())
        juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
    s.proc->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(s.proc->currentParams()[hl::ParamId::echoFeedback] == Catch::Approx(0.90f));
    CHECK(s.proc->currentParams()[hl::ParamId::phaserFeedback] == Catch::Approx(0.82f));
}

TEST_CASE("A synced echo is drawn at every tempo the engine plays, the slowest and the fastest included", "[plugin]") {
    GuiSession s;
    hl::PluginModel m(*s.proc);
    SongTempo song;
    s.proc->setPlayHead(&song);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    for (const double bpm : {20.0, 174.0, 400.0}) {
        song.bpm = bpm;
        s.proc->processBlock(audio, midi);
        m.refreshVisuals();
        CHECK(m.tempo() == bpm);
    }
    s.proc->setPlayHead(nullptr);
}

TEST_CASE("Two controls moved at once, as two fingers move them, are one undo step", "[plugin][undo]") {
    GuiSession s;
    hl::PluginModel m(*s.proc);
    const float position = m.get(hl::ParamId::oscAPos), cutoff = m.get(hl::ParamId::filt1Cutoff);

    // The gestures overlap: the second opens while the first is open and closes after it.
    m.begin(hl::ParamId::oscAPos);
    m.set(hl::ParamId::oscAPos, 0.5f);
    m.begin(hl::ParamId::filt1Cutoff);
    m.set(hl::ParamId::filt1Cutoff, 900.0f);
    m.set(hl::ParamId::oscAPos, 0.8f);
    m.end(hl::ParamId::oscAPos);
    m.set(hl::ParamId::filt1Cutoff, 620.0f);
    m.end(hl::ParamId::filt1Cutoff);
    REQUIRE(m.get(hl::ParamId::oscAPos) == Catch::Approx(0.8f).margin(0.005f));
    REQUIRE(m.get(hl::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));

    // One Undo takes both back to where they were, never one of them to where it was part-way.
    REQUIRE(m.canUndo());
    m.undo();
    CHECK(m.get(hl::ParamId::oscAPos) == Catch::Approx(position).margin(0.005f));
    CHECK(m.get(hl::ParamId::filt1Cutoff) == Catch::Approx(cutoff).margin(2.0f));
    CHECK_FALSE(m.canUndo());
    m.redo();
    CHECK(m.get(hl::ParamId::oscAPos) == Catch::Approx(0.8f).margin(0.005f));
    CHECK(m.get(hl::ParamId::filt1Cutoff) == Catch::Approx(620.0f).margin(2.0f));
}

TEST_CASE("Nitride plays exact frequencies under A4 reference pitch, Scala .scl/.kbm, live MTS-ESP, and MTS SysEx",
          "[plugin][tuning]") {
    hba::host::test::probeMicrotuning<hl::PluginProcessor>([](hl::PluginProcessor& proc) {
        using hba::host::test::tuning_detail::setHostParam;
        setHostParam(proc.state, "oscATable", 0.0f);
        setHostParam(proc.state, "oscAPos", 0.0f);
        setHostParam(proc.state, "oscAWarp", 0.0f);
        setHostParam(proc.state, "oscALevel", 0.85f);
        setHostParam(proc.state, "oscBLevel", 0.0f);
        setHostParam(proc.state, "oscBFmAmt", 0.0f);
        setHostParam(proc.state, "oscBRingAmt", 0.0f);
        setHostParam(proc.state, "subLevel", 0.0f);
        setHostParam(proc.state, "strikeLevel", 0.0f);
        setHostParam(proc.state, "unisonVoices", 0.0f);
        setHostParam(proc.state, "unisonDetune", 0.0f);
        setHostParam(proc.state, "glideMs", 0.0f);
        setHostParam(proc.state, "filt1Cutoff", 18000.0f);
        setHostParam(proc.state, "filt1Res", 0.0f);
        setHostParam(proc.state, "filt2Cutoff", 18000.0f);
        setHostParam(proc.state, "filt2Res", 0.0f);
        setHostParam(proc.state, "chorusMix", 0.0f);
        setHostParam(proc.state, "phaserMix", 0.0f);
        setHostParam(proc.state, "echoMix", 0.0f);
        setHostParam(proc.state, "ampAttack", 2.0f);
        setHostParam(proc.state, "ampSustain", 1.0f);
        setHostParam(proc.state, "ampRelease", 15.0f);
        proc.modulation.setRoutes(hl::ModRoutes{});
    });
}

TEST_CASE("Nitride invalidates cached drag-out WAV when MTS-ESP connects, retunes, disconnects, or receives MTS SysEx",
          "[plugin][tuning]") {
    GuiSession s;
    auto& p = *s.proc;
    hl::PluginModel m(p);

    const auto renderReady = [&] {
        m.prepareWavBounce(true);
        for (int tries = 0; tries < 200 && p.bouncer.state() == hl::ui::BounceState::rendering; ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        REQUIRE(p.bouncer.state() == hl::ui::BounceState::ready);
        return p.bouncer.file();
    };

    hba::host::test::tuning_detail::MockMtsMaster master;
    master.online.store(false, std::memory_order_release);
    p.tuning.setMtsProvider(master.provider());
    m.refreshVisuals();

    // 1. MTS-ESP master connects while audio runs -> async notification invalidates cached WAV.
    auto wav1 = renderReady();
    master.online.store(true, std::memory_order_release);
    master.note69Hz.store(432.0, std::memory_order_release);
    {
        juce::AudioBuffer<float> buf(2, 256);
        buf.clear();
        juce::MidiBuffer midi;
        p.processBlock(buf, midi);
    }
    REQUIRE(hba::host::runMessageThreadUntil([&] { return p.bouncer.state() == hl::ui::BounceState::idle; }));
    wav1.deleteFile();

    // 2. MTS-ESP master retunes while audio is stopped -> pollExternalChange() invalidates cached WAV.
    auto wav2 = renderReady();
    master.note69Hz.store(512.0, std::memory_order_release);
    m.refreshVisuals();
    CHECK(p.bouncer.state() == hl::ui::BounceState::idle);
    wav2.deleteFile();

    // 3. MTS-ESP master disconnects while audio is stopped -> pollExternalChange() invalidates cached WAV.
    auto wav3 = renderReady();
    master.online.store(false, std::memory_order_release);
    m.refreshVisuals();
    CHECK(p.bouncer.state() == hl::ui::BounceState::idle);
    wav3.deleteFile();

    // 4. Incoming real libMTSClient MTS SysEx invalidates cached WAV via audio-thread notification.
    p.tuning.setMtsProvider(hba::host::MtsProvider::live());
    m.refreshVisuals();
    auto wav4 = renderReady();
    {
        const std::array<std::uint8_t, 10> body{0x7F, 0x7F, 0x08, 0x02, 0x00, 0x01, 0x45, 0x48, 0x00, 0x00};
        juce::AudioBuffer<float> buf(2, 256);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::createSysExMessage(body.data(), static_cast<int>(body.size())), 0);
        p.processBlock(buf, midi);
    }
    REQUIRE(hba::host::runMessageThreadUntil([&] { return p.bouncer.state() == hl::ui::BounceState::idle; }));
    wav4.deleteFile();
}

TEST_CASE("MPE sustain and panic belong to the sending member", "[plugin][mpe]") {
    hba::host::test::probeMemberIsolation<hl::PluginProcessor>();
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

TEST_CASE("Nitride plays what its editor plays, a finger a member channel, and hears it unheard through a bypass",
          "[plugin][mpe][bypass]") {
    GuiSession s;
    auto& p = *s.proc;
    p.mpe.set(true);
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

    // A finger that came down and lifted while the host bypassed the plug-in is never heard.
    p.setCurrentProgram(0);
    hba::host::setParameter(p, "echoMix", 0.0f);
    hba::host::setParameter(p, "ampRelease", 10.0f);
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
    REQUIRE(p.played.push(0x81, 60, 0));
    (void)energy(60);
    CHECK(energy(8) < 1.0e-9);
    CHECK(heard == 0.0);

    // The surface's order for a finger on member channel 2: bend, slide, note.
    REQUIRE(p.played.push(0xe1, 0x00, 0x40));
    REQUIRE(p.played.push(0xb1, 74, 64));
    REQUIRE(p.played.push(0x91, 60, 100));
    CHECK(energy(16) > 0.05);

    // The finger lifts while the host bypasses the plug-in: the note is not still down when the bypass ends.
    bypass(1);
    REQUIRE(p.played.push(0x81, 60, 0));
    bypass(60);
    CHECK(energy(16) < 1.0e-6);
}

TEST_CASE("Nitride's meter rests while the host bypasses it", "[plugin][bypass]") {
    GuiSession s;
    auto& proc = *s.proc;
    juce::AudioBuffer<float> audio(2, 256);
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

TEST_CASE("The dragged-out WAV plays the mod wheel where the player has it", "[plugin][bounce]") {
    GuiSession s;
    hl::PluginModel model(*s.proc);
    const auto faults = hba::host::probeWheelExport(
        *s.proc, model, static_cast<int>(hl::ModSource::wheel),
        {static_cast<int>(hl::ParamId::filt1Cutoff), static_cast<int>(hl::ParamId::ampAttack)});
    CHECK(faults == std::vector<std::string>{});
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<hl::PluginProcessor>();
    hl::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setTouchPlay(on, 60); }) == "");
}
