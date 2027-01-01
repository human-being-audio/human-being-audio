// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <hba/host/pending_wav.h>
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <memory>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/host/held_keys_probe.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/message_thread.h>

#include <embedded/cd_brand.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>

using Catch::Approx;

TEST_CASE("Phase Weld PluginProcessor exposes musical controls, Sidechain bus, and real-time audio", "[plugin]") {
    cd::PluginProcessor proc;
    int automatable = 0;
    for (auto* p : proc.getParameters())
        if (p->isAutomatable())
            ++automatable;
    REQUIRE(automatable == cd::kAutomatableCount + hba::core::kDepthSlots);

    // Stereo/Mono main + Stereo/Mono/Disabled sidechain bus layouts supported; mismatched rejected.
    juce::AudioProcessor::BusesLayout stereoWithSc;
    stereoWithSc.inputBuses.add(juce::AudioChannelSet::stereo());
    stereoWithSc.inputBuses.add(juce::AudioChannelSet::stereo());
    stereoWithSc.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(proc.isBusesLayoutSupported(stereoWithSc));

    juce::AudioProcessor::BusesLayout monoNoSc;
    monoNoSc.inputBuses.add(juce::AudioChannelSet::mono());
    monoNoSc.inputBuses.add(juce::AudioChannelSet::disabled());
    monoNoSc.outputBuses.add(juce::AudioChannelSet::mono());
    REQUIRE(proc.isBusesLayoutSupported(monoNoSc));

    REQUIRE(proc.setBusesLayout(stereoWithSc));
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(proc.getLatencySamples() > 1024);

    // Verify Sidechain input bus (channels 2 & 3) actively drives Phase Weld's Force-Field!
    juce::AudioBuffer<float> buf(4, 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < 14; ++b) {
        for (int i = 0; i < 512; ++i) {
            const float s = static_cast<float>(b * 512 + i);
            const float mainS = 0.35f * std::sin(2.0f * 3.14159265f * 1000.0f * s / 48000.0f);
            const float keyS = 0.45f * std::sin(2.0f * 3.14159265f * 1000.0f * s / 48000.0f);
            buf.setSample(0, i, mainS);
            buf.setSample(1, i, mainS);
            buf.setSample(2, i, keyS);
            buf.setSample(3, i, keyS);
        }
        proc.processBlock(buf, midi);
    }

    bool allFinite = true;
    float peak = 0.0f;
    for (int i = 0; i < 512; ++i) {
        const float v = buf.getSample(0, i);
        if (!std::isfinite(v))
            allFinite = false;
        peak = std::max(peak, std::abs(v));
    }
    REQUIRE(allFinite);
    REQUIRE(peak > 0.01f);
    REQUIRE(proc.hasLiveTelemetry());
    REQUIRE(proc.readTelemetry().keyActive);
}

TEST_CASE("Phase Weld state recall preserves params, routes, Undo/Redo, A/B, and macro names", "[plugin]") {
    juce::MemoryBlock saved;
    {
        cd::PluginProcessor a;
        a.prepareToPlay(48000.0, 256);
        cd::PluginModel model(a);

        model.begin(cd::ParamId::force);
        model.set(cd::ParamId::force, -0.78f);
        model.end(cd::ParamId::force);

        model.begin(cd::ParamId::parting);
        model.set(cd::ParamId::parting, 0.91f);
        model.end(cd::ParamId::parting);

        model.setMacroName(0, "ForceField");

        // Undo / Redo check
        REQUIRE(model.canUndo());
        model.undo();
        REQUIRE(model.macroName(0) != "ForceField");
        model.redo();
        REQUIRE(model.macroName(0) == "ForceField");

        // A/B slot isolation check
        model.toggleAB();
        model.begin(cd::ParamId::force);
        model.set(cd::ParamId::force, +0.64f);
        model.end(cd::ParamId::force);
        REQUIRE(model.get(cd::ParamId::force) == Approx(0.64f).margin(0.01f));
        model.toggleAB();
        REQUIRE(model.get(cd::ParamId::force) == Approx(-0.78f).margin(0.01f));

        a.getStateInformation(saved);
    }

    cd::PluginProcessor b;
    b.prepareToPlay(48000.0, 256);
    b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    b.servicePendingTasks();

    cd::PluginModel modelB(b);
    REQUIRE(modelB.get(cd::ParamId::force) == Approx(-0.78f).margin(0.01f));
    REQUIRE(modelB.get(cd::ParamId::parting) == Approx(0.91f).margin(0.01f));
    REQUIRE(modelB.macroName(0) == "ForceField");
}

TEST_CASE("Phase Weld bypass aligns dry delay and un-bypass resets engine cleanly", "[plugin]") {
    cd::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    const int lat = proc.getLatencySamples();
    REQUIRE(lat > 0);

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    buf.clear();
    buf.setSample(0, 0, 1.0f);
    buf.setSample(1, 0, 1.0f);

    int impulseAt = -1;
    for (int blk = 0; blk < 20; ++blk) {
        if (blk > 0)
            buf.clear();
        proc.processBlockBypassed(buf, midi);
        for (int i = 0; i < 256; ++i) {
            if (std::abs(buf.getSample(0, i) - 1.0f) < 1.0e-5f)
                impulseAt = blk * 256 + i;
        }
    }
    REQUIRE(impulseAt == lat);
    REQUIRE(proc.hasLiveTelemetry());
    REQUIRE_FALSE(proc.readTelemetry().sounding);
    REQUIRE(proc.readTelemetry().outPeakL == 0.0f);

    buf.clear();
    proc.processBlock(buf, midi);
    for (int i = 0; i < 256; ++i)
        REQUIRE(std::isfinite(buf.getSample(0, i)));
}

TEST_CASE("Phase Weld host parameter text parsing, quality latency switching, and 100-preset bank contract",
          "[plugin]") {
    cd::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    auto* hiParam = proc.state.getParameter("focusHighHz");
    REQUIRE(hiParam != nullptr);
    const float norm = hiParam->getValueForText("4.8k");
    REQUIRE(hiParam->convertFrom0to1(norm) == Approx(4800.0f).margin(10.0f));

    const int lat2x = proc.getLatencySamples();
    auto* qParam = proc.state.getParameter("quality");
    REQUIRE(qParam != nullptr);
    qParam->setValueNotifyingHost(qParam->convertTo0to1(static_cast<float>(cd::QualityMode::fast1x)));
    // Frozen on audio thread until servicePendingTasks()!
    REQUIRE(proc.getLatencySamples() == lat2x);
    proc.servicePendingTasks();
    const int lat1x = proc.getLatencySamples();
    REQUIRE(lat1x < lat2x);

    const auto& entries = proc.presets.all();
    REQUIRE(entries.size() >= 100u);
    CHECK(entries[0].name == "Stereo Parting Halo");
    CHECK(entries[35].name == "Peer 1 Mix Sentinel");
    CHECK(entries[36].name == "Dead Centre 808");
    CHECK(entries[99].name == "Last Train Dub");
    for (int i = 0; i < 100; ++i) {
        const auto* p = &entries[static_cast<std::size_t>(i)];
        for (int m = 0; m < cd::kMacroCount; ++m)
            REQUIRE(p->params[cd::macroParam(m)] == Approx(0.0f).margin(1.0e-6f));
        int active = 0;
        for (const auto& r : p->routes)
            if (r.active())
                ++active;
        REQUIRE(active <= cd::kModSlotCount - 4);
    }

    // Browsing presets must preserve the track's live Key / Peer Bus routing so users never lose their link!
    cd::PluginModel model(proc);
    model.set(cd::ParamId::triggerSource, static_cast<float>(cd::TriggerSource::peer1));
    model.set(cd::ParamId::peerSendBus, static_cast<float>(cd::PeerSendBus::peer2));
    model.set(cd::ParamId::peerRole, static_cast<float>(cd::PeerRole::pad));
    proc.presets.load(7);
    REQUIRE(model.get(cd::ParamId::triggerSource) ==
            Approx(static_cast<float>(cd::TriggerSource::peer1)).margin(0.01f));
    REQUIRE(model.get(cd::ParamId::peerSendBus) == Approx(static_cast<float>(cd::PeerSendBus::peer2)).margin(0.01f));
    REQUIRE(model.get(cd::ParamId::peerRole) == Approx(static_cast<float>(cd::PeerRole::pad)).margin(0.01f));
}

TEST_CASE("A restored session that names no preset keeps the track's routing through every preset it loads",
          "[plugin][state]") {
    const std::array<std::pair<cd::ParamId, float>, 3> wired{{
        {cd::ParamId::triggerSource, static_cast<float>(cd::TriggerSource::peer3)},
        {cd::ParamId::peerSendBus, static_cast<float>(cd::PeerSendBus::peer4)},
        {cd::ParamId::peerRole, static_cast<float>(cd::PeerRole::kick)},
    }};
    const auto param = [](cd::PluginProcessor& p, cd::ParamId id) {
        return p.state.getParameter(std::string(cd::kParams[static_cast<std::size_t>(id)].key));
    };
    const auto value = [&param](cd::PluginProcessor& p, cd::ParamId id) {
        const auto* parameter = param(p, id);
        return parameter->convertFrom0to1(parameter->getValue());
    };

    // A session from a release that kept no preset name.
    juce::MemoryBlock saved;
    {
        cd::PluginProcessor writer;
        for (const auto& [id, v] : wired)
            param(writer, id)->setValueNotifyingHost(param(writer, id)->convertTo0to1(v));
        writer.state.state.removeProperty("PhaseWeldPresetName", nullptr);
        writer.getStateInformation(saved);
    }

    cd::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    proc.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    proc.servicePendingTasks();
    REQUIRE_FALSE(proc.state.state.hasProperty("PhaseWeldPresetName"));
    for (const auto& [id, v] : wired)
        REQUIRE(value(proc, id) == Approx(v).margin(0.01f));

    const auto& presets = proc.presets.all();
    REQUIRE(presets.size() > 7u);
    for (const std::size_t index : {std::size_t{0}, std::size_t{7}})
        for (const auto& [id, v] : wired)
            REQUIRE(presets[index].params[id] != Approx(v).margin(0.01f));

    proc.presets.step(1);
    REQUIRE(proc.presets.currentName() == presets[0].name);
    for (const auto& [id, v] : wired)
        REQUIRE(value(proc, id) == Approx(v).margin(0.01f));

    proc.presets.load(7);
    REQUIRE(proc.presets.currentName() == presets[7].name);
    for (const auto& [id, v] : wired)
        REQUIRE(value(proc, id) == Approx(v).margin(0.01f));
}

TEST_CASE("Phase Weld's About logotype keeps the aspect of the embedded SVG", "[plugin]") {
    const auto& svg = cd::ui::brand::phase_weld_logotype_on_dark_svg;
    const std::string text(reinterpret_cast<const char*>(svg.data), static_cast<std::size_t>(svg.size));
    const auto at = text.find("viewBox=\"");
    REQUIRE(at != std::string::npos);
    const char* cursor = text.c_str() + at + 9;
    float box[4] = {};
    for (float& value : box) {
        char* end = nullptr;
        value = std::strtof(cursor, &end);
        REQUIRE(end != cursor);
        cursor = end;
    }
    const float w = box[2];
    const float h = box[3];
    INFO("brand/logo/phase-weld-logotype-on-dark.svg is " << w << " x " << h);
    INFO("Set kLogotypeWidth and kLogotypeHeight in PluginEditor.h to match it");
    REQUIRE(w == Approx(cd::kLogotypeWidth));
    REQUIRE(h == Approx(cd::kLogotypeHeight));
}

TEST_CASE("Phase Weld rings out inside the tail it reports to the host", "[plugin][tail]") {
    cd::PluginProcessor proc;
    juce::AudioProcessor::BusesLayout withKey;
    withKey.inputBuses.add(juce::AudioChannelSet::stereo());
    withKey.inputBuses.add(juce::AudioChannelSet::stereo());
    withKey.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(proc.setBusesLayout(withKey));
    constexpr double kSr = 44100.0;
    constexpr int kBlock = 512;
    proc.setRateAndBufferSizeDetails(kSr, kBlock);
    proc.prepareToPlay(kSr, kBlock);
    const auto set = [&](const char* id, float value) {
        auto* param = proc.state.getParameter(id);
        REQUIRE(param != nullptr);
        param->setValueNotifyingHost(param->convertTo0to1(value));
    };
    set("filterHz", 25.0f);
    set("filterRes", 0.90f);
    set("outputGain", 12.0f);
    set("limit", 0.0f);
    const double reported = proc.getTailLengthSeconds();
    REQUIRE(std::isfinite(reported));

    // A second of full-scale 25 Hz on the main input and the key, stopping on its peak, then silence.
    const int burst = static_cast<int>(kSr);
    const int total = burst + static_cast<int>((reported + 1.0) * kSr);
    const float threshold = static_cast<float>(std::pow(10.0, -90.0 / 20.0));
    juce::AudioBuffer<float> buf(4, kBlock);
    juce::MidiBuffer midi;
    int lastLoud = burst - 1;
    for (int start = 0; start < total; start += kBlock) {
        for (int i = 0; i < kBlock; ++i) {
            const int n = start + i;
            const float x = n < burst ? static_cast<float>(std::cos(2.0 * 3.14159265358979323846 * 25.0 *
                                                                    static_cast<double>(burst - 1 - n) / kSr))
                                      : 0.0f;
            for (int ch = 0; ch < 4; ++ch)
                buf.setSample(ch, i, x);
        }
        proc.processBlock(buf, midi);
        for (int i = 0; i < kBlock; ++i)
            if (std::max(std::abs(buf.getSample(0, i)), std::abs(buf.getSample(1, i))) > threshold)
                lastLoud = std::max(lastLoud, start + i);
    }
    const double measured = static_cast<double>(lastLoud - burst + 1) / kSr;
    INFO("Phase Weld rings for " << measured << " s after its input stops; getTailLengthSeconds() reports " << reported
                                 << " s. Engine::tailSeconds must cover the post filter at its resonant floor");
    CHECK(measured <= reported);

    set("auditionScene", static_cast<float>(cd::AuditionScene::kickSub));
    CHECK(std::isinf(proc.getTailLengthSeconds()));
}

TEST_CASE("A bypassed Phase Weld meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<cd::PluginProcessor>();
    cd::PluginModel model(*proc);
    const auto take = hba::host::meterBypassed(*proc, [&](float) {
        model.refreshVisuals();
        const auto& v = model.visuals();
        hba::host::MeterFrame shown;
        shown.outLeftDb = v.peakDbLeft;
        shown.outRightDb = v.peakDbRight;
        shown.gainReductionDb = v.gainReductionDb;
        shown.sounding = v.sounding;
        return shown;
    });
    REQUIRE(take.played.sounding);
    CHECK(take.faults() == "");
    const auto& rest = model.visuals();
    CHECK(rest.sampleRate == 48000.0);
    CHECK(rest.latencySamples == proc->getLatencySamples());
    CHECK_FALSE(rest.keyActive);
    CHECK(rest.collisionPeak == 0.0f);
}

TEST_CASE("A bypassed Phase Weld's meter holds a block's peak until the editor reads it", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<cd::PluginProcessor>();
    cd::PluginModel model(*proc);
    const hba::host::BypassSetup setup;
    const auto shown = hba::host::meterBypassedBurst(
        *proc,
        [&](float) {
            model.refreshVisuals();
            hba::host::MeterFrame frame;
            frame.outLeftDb = model.visuals().peakDbLeft;
            frame.outRightDb = model.visuals().peakDbRight;
            return frame;
        },
        setup);
    const float passingDb = 20.0f * std::log10(setup.passingLevel);
    CHECK(shown.outLeftDb == Catch::Approx(passingDb).margin(0.05));
    CHECK(shown.outRightDb == Catch::Approx(passingDb).margin(0.05));
}

TEST_CASE("Phase Weld on a mono track outputs stereo, with or without its sidechain", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    using Set = juce::AudioChannelSet;
    for (const auto& sidechain : {Set::disabled(), Set::mono(), Set::stereo()}) {
        INFO("sidechain " << sidechain.getDescription());
        auto proc = std::make_unique<cd::PluginProcessor>();
        const auto take = hba::host::playMonoToStereo(*proc, sidechain);
        CHECK(take.auListsIt);
        REQUIRE(take.accepted);
        CHECK(take.outputChannels == 2);
        CHECK(take.finite);
        CHECK(take.rmsLeft > 1.0e-3);
        CHECK(take.rmsRight > 1.0e-3);
    }
}

TEST_CASE("Phase Weld drops a ready export when ON RENDER changes", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    cd::PluginProcessor processor;
    cd::PluginModel model(processor);
    model.bounceExport();
    for (int waited = 0; processor.exporter.state() == cd::ui::ExportState::rendering && waited < 3000; ++waited)
        juce::Thread::sleep(10);
    const auto exported = processor.exporter.readyFile();
    REQUIRE(exported.existsAsFile());
    // Choosing what is already chosen keeps it.
    processor.renderQuality.set(hba::core::kRenderAsLive);
    CHECK(processor.exporter.readyFile() == exported);
    // The file on offer was rendered as live; at another step it is no longer what a drag should give.
    processor.renderQuality.set(2);
    CHECK(processor.exporter.readyFile() == juce::File{});
    exported.deleteFile();
}

TEST_CASE("Phase Weld bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // A high sine with the drive full and no key, nothing moving it: what is off the sine's harmonics is the drive
    // folding.
    hba::host::BounceSetup setup;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        for (const auto* id : {"limit", "subShield", "subLock", "subDuck", "motion", "filterRes", "transPunch",
                               "bodyGlue", "mod1On", "mod2On", "mod3On", "mod4On", "mod5On", "mod6On"})
            setParameter(p, id, 0.0f);
        setParameter(p, "filterHz", 20000.0f);
        setParameter(p, "drive", 1.0f);
    };
    const auto make = [] { return std::make_unique<cd::PluginProcessor>(); };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, setup.inputHz);
    INFO("folded partials: live 1x " << found.liveFoldDb << " dB, bounced 4x " << found.bounceFoldDb << " dB");
    CHECK(found.finite);
    CHECK(found.liveUntouched);
    CHECK(found.asLiveBouncesLive);
    CHECK(found.bounceIsThatStep);
    CHECK(found.switchesBack);
    CHECK(found.bounceFoldDb < found.liveFoldDb - 10.0);
    // 4x Ultra's longer FFT is reported to the host as the bounce's latency.
    CHECK(found.bounceLatency > found.liveLatency);

    const auto session = hba::host::checkRenderQualitySession(make, 2);
    CHECK(session.restored == 2);
    CHECK(session.oldSession == hba::core::kRenderAsLive);
}

namespace {

// One block of 512 silent samples with these messages in it, as a host hands them over, and what the engine reports.
cd::EngineTelemetry playNotes(cd::PluginProcessor& proc,
                              std::initializer_list<std::pair<int, juce::MidiMessage>> messages = {}) {
    juce::AudioBuffer<float> buffer(2, 512);
    buffer.clear();
    juce::MidiBuffer midi;
    for (const auto& [at, message] : messages)
        midi.addEvent(message, at);
    proc.processBlock(buffer, midi);
    return proc.readTelemetry();
}

juce::MidiMessage on(int note, int channel = 1) { return juce::MidiMessage::noteOn(channel, note, 0.8f); }
juce::MidiMessage off(int note, int channel = 1) { return juce::MidiMessage::noteOff(channel, note); }

struct Host final : juce::AudioPlayHead {
    double bpm = 120.0;
    double ppq = 8.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setBpm(bpm);
        info.setPpqPosition(ppq);
        info.setIsPlaying(true);
        return info;
    }
};

} // namespace

TEST_CASE("Letting go of the newer of two held notes returns Phase Weld's Note to the older", "[plugin][midi]") {
    cd::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    const auto key = [&](std::initializer_list<std::pair<int, juce::MidiMessage>> messages) {
        return playNotes(proc, messages).sourceValues[static_cast<std::size_t>(cd::ModSource::note)];
    };
    // Note reads 0 at note 60 and moves 1 over 36 notes.
    const auto at = [](int note) { return Approx((note - 60) / 36.0).margin(1.0e-6); };
    CHECK(key({{0, on(60)}}) == at(60));
    CHECK(key({{0, on(84)}}) == at(84));
    CHECK(key({{0, off(84)}}) == at(60));

    // The older let go first leaves the newer playing, and the last let go leaves Note where it was.
    CHECK(key({{0, on(72)}}) == at(72));
    CHECK(key({{0, off(60)}}) == at(72));
    CHECK(key({{0, off(72)}}) == at(72));

    // A note held on two channels is held until both let go.
    CHECK(key({{0, on(60, 1)}, {10, on(72, 1)}, {20, on(60, 2)}, {30, off(60, 2)}}) == at(60));
    CHECK(key({{0, off(60, 1)}}) == at(72));
    CHECK(key({{0, off(72, 1)}}) == at(72));

    // All notes off and a reset forget what was held.
    CHECK(key({{0, on(48)}, {10, juce::MidiMessage::allNotesOff(1)}, {20, on(70)}, {30, off(70)}}) == at(70));
    CHECK(key({{0, on(48)}}) == at(48));
    proc.reset();
    CHECK(key({{0, on(84)}, {10, off(84)}}) == at(84));

    // The bypass follows the notes too.
    CHECK(key({{0, on(60)}, {10, on(84)}}) == at(84));
    juce::AudioBuffer<float> bypassed(2, 512);
    bypassed.clear();
    juce::MidiBuffer release;
    release.addEvent(off(84), 0);
    proc.processBlockBypassed(bypassed, release);
    CHECK(key({}) == at(60));
}

TEST_CASE("Phase Weld's envelopes let go of a note when its last key does", "[plugin][midi]") {
    cd::PluginProcessor proc;
    hba::host::setParameter(proc, "mod1On", 1.0f);
    hba::host::setParameter(proc, "mod1Mode", static_cast<float>(cd::ModMode::oneShot));
    hba::host::setParameter(proc, "mod1Rate", 7.0f);
    hba::host::setParameter(proc, "mod1Sustain", 0.5f);
    proc.prepareToPlay(48000.0, 512);
    const auto phaseLater = [&](std::initializer_list<std::pair<int, juce::MidiMessage>> messages) {
        playNotes(proc, messages);
        for (int block = 0; block < 200; ++block)
            playNotes(proc);
        return proc.readTelemetry().modPhases[0];
    };
    const auto held = Approx(0.5).margin(1.0e-4);
    // On and off at one place in the block.
    CHECK(phaseLater({{10, on(60)}, {10, off(60)}}) > 0.99f);
    CHECK(phaseLater({{10, on(60)}, {200, off(60)}}) > 0.99f);
    // One key held on two channels is held until both let go.
    CHECK(phaseLater({{0, on(60, 1)}, {0, on(60, 2)}}) == held);
    CHECK(phaseLater({{0, off(60, 1)}}) == held);
    CHECK(phaseLater({{0, off(60, 2)}}) > 0.99f);
    // Reset all controllers lets go of the wheel and pressure and of no key; all notes off lets go of every key.
    CHECK(phaseLater({{0, on(60)}, {0, juce::MidiMessage::channelPressureChange(1, 100)}}) == held);
    const auto pressure = [&] {
        return proc.readTelemetry().sourceValues[static_cast<std::size_t>(cd::ModSource::pressure)];
    };
    CHECK(pressure() > 0.5f);
    CHECK(phaseLater({{0, juce::MidiMessage::allControllersOff(1)}}) == held);
    CHECK(pressure() == 0.0f);
    CHECK(phaseLater({{0, off(60)}}) > 0.99f);
    CHECK(phaseLater({{0, on(60)}, {0, on(64)}}) == held);
    CHECK(phaseLater({{0, juce::MidiMessage::allNotesOff(1)}}) > 0.99f);
}

TEST_CASE("Phase Weld follows a host's beats through a block at any tempo it can send", "[plugin][tempo]") {
    for (const double bpm : {20.0, 120.0, 320.0, 400.0}) {
        INFO(bpm << " BPM");
        Host host;
        host.bpm = bpm;
        cd::PluginProcessor proc;
        hba::host::setParameter(proc, "mod1On", 1.0f);
        proc.setPlayHead(&host);
        proc.prepareToPlay(48000.0, 512);
        // The engine reports the beat its last control tick starts on, 32 samples before the block's end.
        CHECK(playNotes(proc).modClocks[0] == Approx(8.0 + 480.0 / 48000.0 * bpm / 60.0).margin(1.0e-9));
        proc.setPlayHead(nullptr);
    }
}

TEST_CASE("A WAV of an earlier sound, tempo or sample rate is not dragged out", "[plugin][export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Host host;
    cd::PluginProcessor proc;
    proc.setPlayHead(&host);
    proc.prepareToPlay(48000.0, 512);
    playNotes(proc);
    cd::PluginModel model(proc);
    model.bounceExport();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return model.exportState() == cd::ui::ExportState::ready; }));
    const auto file = proc.exporter.readyFile();
    REQUIRE(file.existsAsFile());
    const auto ready = [&] { return model.exportState() == cd::ui::ExportState::ready; };

    SECTION("nothing changes") {
        playNotes(proc);
        CHECK(ready());
    }
    SECTION("the host automates a parameter") {
        hba::host::setParameter(proc, "force", 0.7f);
        CHECK_FALSE(ready());
    }
    SECTION("a preset is loaded") {
        model.loadPreset(5);
        CHECK_FALSE(ready());
    }
    SECTION("an edit is undone") {
        model.begin(cd::ParamId::force);
        model.set(cd::ParamId::force, 0.7f);
        model.end(cd::ParamId::force);
        file.deleteFile();
        model.bounceExport();
        REQUIRE(hba::host::runMessageThreadUntil(ready));
        const auto edited = proc.exporter.readyFile();
        model.undo();
        CHECK_FALSE(ready());
        edited.deleteFile();
    }
    SECTION("the tempo moves") {
        host.bpm = 121.0;
        playNotes(proc);
        CHECK_FALSE(ready());
    }
    SECTION("the sample rate changes") {
        proc.prepareToPlay(44100.0, 512);
        CHECK_FALSE(ready());
    }
    SECTION("the editor closes and opens again") {
        const cd::PluginModel reopened(proc);
        CHECK(reopened.exportState() == cd::ui::ExportState::ready);
    }
    file.deleteFile();
    proc.setPlayHead(nullptr);
}

TEST_CASE("A second press while a WAV renders does not pass that WAV off as the newer sound", "[plugin][export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    cd::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    cd::PluginModel model(proc);
    {
        const hba::host::PendingWav pending(proc.exporter);
        model.bounceExport();
        hba::host::setParameter(proc, "force", 0.7f);
        REQUIRE(proc.exporter.state() == cd::ui::ExportState::rendering);
        model.bounceExport();
    }
    REQUIRE(hba::host::runMessageThreadUntil([&] { return proc.exporter.state() == cd::ui::ExportState::ready; }));
    CHECK(model.exportState() == cd::ui::ExportState::idle);
    proc.exporter.readyFile().deleteFile();

    model.bounceExport();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return model.exportState() == cd::ui::ExportState::ready; }));
    proc.exporter.readyFile().deleteFile();
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<cd::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] { return proc->readTelemetry().modPhases[0]; }) == "");
}
