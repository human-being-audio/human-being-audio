// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Logotype.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <memory>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/host/held_keys_probe.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/message_thread.h>
#include <hba/host/render_quality_probe.h>
#include <embedded/bn_brand.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

using Catch::Approx;

namespace {

// One block of 512 silent samples with these messages in it, as a host hands them over, and what the engine reports.
bn::EngineTelemetry playNotes(bn::PluginProcessor& proc,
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

static_assert(!std::is_same_v<decltype(&bn::PluginModel::modRoute), bn::ModRoute (bn::PluginModel::*)(int) const>,
              "PluginModel reads its routes through hba::host::StudioPluginModel, which copies them once a change: "
              "every control reads all 32 each frame");

} // namespace

TEST_CASE("Backplane PluginProcessor exposes musical controls, buses, and audio processing", "[plugin]") {
    bn::PluginProcessor proc;
    int automatable = 0;
    for (auto* p : proc.getParameters())
        if (p->isAutomatable())
            ++automatable;
    REQUIRE(automatable == bn::kAutomatableCount + hba::core::kDepthSlots);

    // Stereo and Mono main bus layouts supported; mismatched rejected.
    juce::AudioProcessor::BusesLayout stereo;
    stereo.inputBuses.add(juce::AudioChannelSet::stereo());
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(proc.isBusesLayoutSupported(stereo));

    juce::AudioProcessor::BusesLayout mono;
    mono.inputBuses.add(juce::AudioChannelSet::mono());
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    REQUIRE(proc.isBusesLayoutSupported(mono));

    proc.prepareToPlay(48000.0, 256);
    REQUIRE(proc.getLatencySamples() > 1024);

    juce::AudioBuffer<float> buf(2, 512);
    for (int i = 0; i < 512; ++i) {
        const float s = 0.35f * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(i) / 48000.0f);
        buf.setSample(0, i, s);
        buf.setSample(1, i, s);
    }
    juce::MidiBuffer midi;
    for (int b = 0; b < 12; ++b)
        proc.processBlock(buf, midi);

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
}

TEST_CASE("Backplane state recall preserves params, custom LUT-ADAA2 curve, routes, and macro names", "[plugin]") {
    juce::MemoryBlock saved;
    const auto customLut = bn::lutPresetCurve(bn::LutShapePreset::sineFold);

    {
        bn::PluginProcessor a;
        a.prepareToPlay(48000.0, 256);
        bn::PluginModel model(a);
        model.begin(bn::ParamId::splitMode);
        model.set(bn::ParamId::splitMode, static_cast<float>(bn::SplitMode::threeBand));
        model.end(bn::ParamId::splitMode);

        model.begin(bn::ParamId::curveDrive);
        model.set(bn::ParamId::curveDrive, 0.82f);
        model.end(bn::ParamId::curveDrive);

        model.beginLutEdit();
        model.setLutCurve(customLut);
        model.setMacroName(0, "FoldDrive");

        // Verify Undo / Redo restores and reapplies the custom LUT curve!
        REQUIRE(model.canUndo());
        model.undo(); // undoes macro name
        model.undo(); // undoes custom LUT edit
        REQUIRE_FALSE(model.lutCurve() == customLut);
        model.redo();
        REQUIRE(model.lutCurve() == customLut);
        model.redo();
        REQUIRE(model.macroName(0) == "FoldDrive");

        // Verify A/B keeps independent LUT curves!
        const auto slotBLut = bn::lutPresetCurve(bn::LutShapePreset::diode);
        model.toggleAB();
        model.beginLutEdit();
        model.setLutCurve(slotBLut);
        REQUIRE(model.lutCurve() == slotBLut);
        model.toggleAB();
        REQUIRE(model.lutCurve() == customLut);
        model.toggleAB();
        REQUIRE(model.lutCurve() == slotBLut);
        model.toggleAB();
        REQUIRE(model.lutCurve() == customLut);

        a.getStateInformation(saved);
    }

    bn::PluginProcessor b;
    b.prepareToPlay(48000.0, 256);
    b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    b.servicePendingTasks();

    bn::PluginModel modelB(b);
    REQUIRE(modelB.get(bn::ParamId::splitMode) == Approx(static_cast<float>(bn::SplitMode::threeBand)).margin(0.01f));
    REQUIRE(modelB.get(bn::ParamId::curveDrive) == Approx(0.82f).margin(0.01f));
    REQUIRE(modelB.lutCurve() == customLut);
    REQUIRE(modelB.macroName(0) == "FoldDrive");
}

TEST_CASE("Backplane bypass aligns dry delay and un-bypass resets engine cleanly", "[plugin]") {
    bn::PluginProcessor proc;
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

    // Un-bypassing must recover cleanly with finite samples.
    buf.clear();
    proc.processBlock(buf, midi);
    for (int i = 0; i < 256; ++i)
        REQUIRE(std::isfinite(buf.getSample(0, i)));
}

TEST_CASE("Backplane parses host parameter text and switches quality latency", "[plugin]") {
    bn::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    // 1. Host getValueForText("2.4k") parses cleanly on splitHighHz.
    auto* hiParam = proc.state.getParameter("splitHighHz");
    REQUIRE(hiParam != nullptr);
    const float norm = hiParam->getValueForText("2.4k");
    REQUIRE(hiParam->convertFrom0to1(norm) == Approx(2400.0f).margin(5.0f));

    // 2. Switching quality keeps latency frozen on audio thread until servicePendingTasks(), then updates cleanly.
    const int lat2x = proc.getLatencySamples();
    auto* qParam = proc.state.getParameter("quality");
    REQUIRE(qParam != nullptr);
    qParam->setValueNotifyingHost(qParam->convertTo0to1(static_cast<float>(bn::QualityMode::fast1x)));
    // Before servicePendingTasks(), host latency and engine latency stay synchronized (no mid-block desync!).
    REQUIRE(proc.getLatencySamples() == lat2x);
    proc.servicePendingTasks();
    const int lat1x = proc.getLatencySamples();
    REQUIRE(lat1x < lat2x);

    // Bypass dryDelay must match the new 1x latency exactly.
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    buf.clear();
    buf.setSample(0, 0, 1.0f);
    buf.setSample(1, 0, 1.0f);
    int impulseAt = -1;
    for (int blk = 0; blk < 12; ++blk) {
        if (blk > 0)
            buf.clear();
        proc.processBlockBypassed(buf, midi);
        for (int i = 0; i < 256; ++i)
            if (std::abs(buf.getSample(0, i) - 1.0f) < 1.0e-5f)
                impulseAt = blk * 256 + i;
    }
    REQUIRE(impulseAt == lat1x);
}

TEST_CASE("Backplane loads every factory program with its performance controls and space to add routes",
          "[plugin][presets]") {
    bn::PluginProcessor proc;
    const auto& entries = proc.presets.all();
    const int programs = proc.getNumPrograms();
    INFO("Keep all 100 Backplane programs available to the host");
    REQUIRE(programs >= 100);
    REQUIRE(std::ssize(entries) >= programs);
    for (int i = 0; i < programs; ++i) {
        const auto& preset = entries[static_cast<std::size_t>(i)];
        CAPTURE(preset.name);
        proc.presets.load(i);
        CHECK(proc.presets.currentName() == preset.name);
        CHECK(proc.matrix.macroNames() == preset.macroNames);
        CHECK(proc.matrix.routes() == preset.routes);
        CHECK(proc.matrix.lutCurve() == preset.lutCurve);
        const auto params = proc.currentParams();
        const auto active =
            std::count_if(preset.routes.begin(), preset.routes.end(), [](const auto& r) { return r.active(); });
        CHECK(active <= bn::kModSlotCount - 4);
        for (int m = 0; m < bn::kMacroCount; ++m) {
            CAPTURE(m);
            CHECK(params[bn::macroParam(m)] == Approx(0.0f).margin(1.0e-6f));
            CHECK(std::any_of(preset.routes.begin(), preset.routes.end(), [m](const auto& r) {
                return r.active() && r.source == bn::macroSource(m) && r.amount != 0.0f;
            }));
        }
    }
}

TEST_CASE("The About page's wordmark ratio is the logotype's own", "[plugin]") {
    const auto& svg = bn::ui::brand::backplane_logotype_on_dark_svg;
    const std::string text(static_cast<const char*>(static_cast<const void*>(svg.data)),
                           static_cast<std::size_t>(svg.size));
    const auto at = text.find("viewBox=\"0 0 ");
    REQUIRE(at != std::string::npos);
    const char* numbers = text.c_str() + at + std::string_view("viewBox=\"0 0 ").size();
    char* afterWidth = nullptr;
    const float width = std::strtof(numbers, &afterWidth);
    REQUIRE(afterWidth != numbers);
    char* afterHeight = nullptr;
    const float height = std::strtof(afterWidth, &afterHeight);
    REQUIRE(afterHeight != afterWidth);
    INFO("brand/logo/backplane-logotype-on-dark.svg is "
         << width << " x " << height << ": set kLogotypeWidth and kLogotypeHeight in plugin/src/Logotype.h to match");
    REQUIRE(width == Approx(bn::kLogotypeWidth).margin(0.005f));
    REQUIRE(height == Approx(bn::kLogotypeHeight).margin(0.005f));
}

// Macro 8 reaches feedback even with every control at zero. Give the CLAP host a session
// without that route so the host can test Bus Feedback and Audition independently.
TEST_CASE("Save a finite Backplane session for the CLAP host", "[.clap-tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<bn::PluginProcessor>();
    proc->prepareToPlay(48000., 64);
    proc->matrix.setRoutes(bn::ModRoutes{});
    REQUIRE(std::isfinite(proc->getTailLengthSeconds()));
    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    REQUIRE(juce::File::getCurrentWorkingDirectory()
                .getChildFile("Backplane.tail-state")
                .replaceWithData(blob.getData(), blob.getSize()));
}

TEST_CASE("Backplane tells the host the engine's tail at its current settings and routes", "[plugin][tail]") {
    bn::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.matrix.setRoutes(bn::ModRoutes{});
    const auto set = [&](const char* id, float value) {
        auto* param = proc.state.getParameter(id);
        REQUIRE(param != nullptr);
        param->setValueNotifyingHost(param->convertTo0to1(value));
    };
    set("busFeedback", 0.0f);
    set("laneAMod1", static_cast<float>(bn::ModuleKind::phaser12));
    const double finite = proc.getTailLengthSeconds();
    CHECK(std::isfinite(finite));
    // The phaser's feedback rings for most of a second; the old fixed 0.25 s cut it off.
    CHECK(finite > 0.75);
    set("busFeedback", 0.3f);
    CHECK(std::isinf(proc.getTailLengthSeconds()));
    set("busFeedback", 0.0f);
    CHECK(proc.getTailLengthSeconds() == Approx(finite));
    // The default Macro 8 route can open the bus feedback.
    proc.matrix.setRoutes(bn::defaultRoutes());
    CHECK(std::isinf(proc.getTailLengthSeconds()));
}

TEST_CASE("A bypassed Backplane meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<bn::PluginProcessor>();
    bn::PluginModel model(*proc);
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
    CHECK(rest.rms == 0.0f);
    for (const float level : rest.laneLevel)
        CHECK(level == 0.0f);
}

TEST_CASE("A bypassed Backplane's meter holds a block's peak until the editor reads it", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<bn::PluginProcessor>();
    bn::PluginModel model(*proc);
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

TEST_CASE("Backplane on a mono track outputs stereo", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    bn::PluginProcessor proc;
    const auto take = hba::host::playMonoToStereo(proc);
    CHECK(take.auListsIt);
    REQUIRE(take.accepted);
    CHECK(take.outputChannels == 2);
    CHECK(take.finite);
    CHECK(take.rmsLeft > 1.0e-3);
    CHECK(take.rmsRight > 1.0e-3);
}

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one",
          "[plugin][presets]") {
    const auto proc = std::make_unique<bn::PluginProcessor>();
    const auto keyOf = [](const auto& p) { return p.category + "/" + p.name; };
    const auto& shipped = proc->presets.all();
    for (const auto& renamed : bn::kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.is; }));
        CHECK(std::ranges::none_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.was; }));
    }
    for (const auto& renamed : bn::kRenamedPresets) {
        INFO(renamed.was);
        juce::MemoryBlock saved;
        {
            const auto saving = std::make_unique<bn::PluginProcessor>();
            saving->presets.setCurrentName(std::string(renamed.was));
            saving->getStateInformation(saved);
        }
        const auto restored = std::make_unique<bn::PluginProcessor>();
        restored->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(restored->presets.currentName() == renamed.is);
        const int index = restored->presets.currentIndex();
        REQUIRE(index >= 0);
        const auto& preset = shipped[static_cast<std::size_t>(index)];
        CHECK(preset.name == renamed.is);
        const std::string was = preset.category + "/" + std::string(renamed.was);
        const std::string is = preset.category + "/" + std::string(renamed.is);
        CHECK(std::ranges::any_of(bn::kRenamedFavourites, [&](const auto& r) { return r.was == was && r.is == is; }));
    }
}

TEST_CASE("A WAV of an earlier sound, tempo or sample rate is not dragged out", "[plugin][export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    struct Playing final : juce::AudioPlayHead {
        double bpm = 140.0;
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setBpm(bpm);
            info.setIsPlaying(true);
            return info;
        }
    } host;
    bn::PluginProcessor proc;
    proc.setPlayHead(&host);
    proc.prepareToPlay(48000.0, 512);
    const auto play = [&] {
        juce::AudioBuffer<float> audio(proc.getTotalNumInputChannels(), 512);
        audio.clear();
        juce::MidiBuffer midi;
        proc.processBlock(audio, midi);
    };
    play();
    bn::PluginModel model(proc);
    const auto route = bn::ModMatrix::route(bn::ModSource::macro1, bn::ParamId::filterHz, 0.25f);
    model.setModRoute(0, route);
    model.depthControls()->assign(0, hba::core::depthTarget(0, route), "Macro 1 to Filter", 0.25f);
    const auto ready = [&] { return model.exportState() == bn::ui::ExportState::ready; };
    model.bounceExport();
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    const auto file = proc.exporter.readyFile();
    REQUIRE(file.existsAsFile());

    SECTION("nothing changes") {
        play();
        CHECK(ready());
    }
    SECTION("the host automates a parameter") {
        hba::host::setParameter(proc, juce::String(std::string(bn::spec(bn::ParamId::filterHz).key)), 900.0f);
        CHECK_FALSE(ready());
    }
    SECTION("the host moves a Route Depth") {
        hba::host::setParameter(proc, hba::host::depthId(0), -0.5f);
        CHECK_FALSE(ready());
    }
    SECTION("the tempo moves") {
        host.bpm = 141.0;
        play();
        CHECK_FALSE(ready());
    }
    SECTION("the sample rate changes") {
        proc.prepareToPlay(44100.0, 512);
        CHECK_FALSE(ready());
    }
    SECTION("the editor closes and opens again") {
        const bn::PluginModel reopened(proc);
        CHECK(reopened.exportState() == bn::ui::ExportState::ready);
    }
    file.deleteFile();
    proc.setPlayHead(nullptr);
}

TEST_CASE("Backplane drops a ready export when ON RENDER changes", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    bn::PluginProcessor processor;
    bn::PluginModel model(processor);
    model.bounceExport();
    for (int waited = 0; processor.exporter.state() == bn::ui::ExportState::rendering && waited < 3000; ++waited)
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

TEST_CASE("Every way a route changes shows at once in Backplane's editor and drops a ready export",
          "[plugin][matrix]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    bn::PluginProcessor processor;
    processor.prepareToPlay(48000.0, 512);
    bn::PluginModel model(processor);
    constexpr int kSlot = 31, kMacro = 2;
    const auto route = [](float amount) {
        return bn::ModMatrix::route(bn::ModSource::wheel, bn::ParamId::filterHz, amount);
    };
    const auto edited = [&](float amount) {
        model.beginMatrixEdit();
        model.setModRoute(kSlot, route(amount));
        model.endMatrixEdit();
    };
    // Reads the matrix as a frame does, then makes the change with a finished export on offer.
    const auto change = [&](const char* how, auto&& make, const bn::ModRoute& expected, bool keepsExport = false) {
        model.bounceExport();
        for (int waited = 0; processor.exporter.state() == bn::ui::ExportState::rendering && waited < 3000; ++waited)
            juce::Thread::sleep(1);
        const auto exported = processor.exporter.readyFile();
        INFO(how);
        REQUIRE(exported.existsAsFile());
        (void)model.modRoute(kSlot);
        (void)model.macroName(kMacro);
        make();
        CHECK(model.modRoute(kSlot) == expected);
        CHECK(model.modRoute(kSlot) == processor.matrix.routes()[kSlot]);
        CHECK(model.macroName(kMacro) == processor.matrix.macroNames()[kMacro]);
        CHECK((processor.exporter.readyFile() == exported) == keepsExport);
        exported.deleteFile();
    };

    const bn::ModRoute none{};
    REQUIRE(model.modRoute(kSlot) == none);
    change("an edit", [&] { edited(0.25f); }, route(0.25f));
    change("Undo", [&] { model.undo(); }, none);
    change("Redo", [&] { model.redo(); }, route(0.25f));
    juce::MemoryBlock session;
    processor.getStateInformation(session);
    model.toggleAB();
    change("an edit in slot B", [&] { edited(-0.5f); }, route(-0.5f));
    change("A/B to A", [&] { model.toggleAB(); }, route(0.25f));
    change("A/B to B", [&] { model.toggleAB(); }, route(-0.5f));
    change("a preset", [&] { model.loadPreset(3); }, processor.presets.all()[3].routes[kSlot]);
    CHECK(model.macroName(kMacro) == processor.presets.all()[3].macroNames[kMacro]);
    change(
        "a session", [&] { processor.setStateInformation(session.getData(), static_cast<int>(session.getSize())); },
        route(0.25f));

    // A name plays nothing, so the export stays.
    change("a macro's name", [&] { model.setMacroName(kMacro, "Grit"); }, route(0.25f), true);
    CHECK(model.macroName(kMacro) == "Grit");
    model.undo();
    CHECK(model.macroName(kMacro) == processor.matrix.macroNames()[kMacro]);
    CHECK(model.macroName(kMacro) != "Grit");
}

TEST_CASE("Backplane bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // A high sine through lane A's LUT shaper alone, nothing moving it: what is off the sine's harmonics is the
    // shaper folding.
    hba::host::BounceSetup setup;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        setParameter(p, "splitMode", 3.0f); // Parallel
        for (const auto* id : {"subShield", "limit", "busFeedback", "filterRes", "toneTilt", "motion", "laneAMod2",
                               "laneBMod1", "laneBMod2", "laneCMod1", "laneCMod2"})
            setParameter(p, id, 0.0f);
        setParameter(p, "filterHz", 18000.0f);
        setParameter(p, "laneASolo", 1.0f);
        setParameter(p, "laneAMod1", 1.0f); // LUT ADAA
        setParameter(p, "laneAAmt1", 1.0f);
        setParameter(p, "curveDrive", 1.0f);
    };
    const auto make = [] { return std::make_unique<bn::PluginProcessor>(); };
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

TEST_CASE("Backplane accepts optional mono/stereo sidechain and Side Env modulates main audio", "[plugin][sidechain]") {
    bn::PluginProcessor proc;

    juce::AudioProcessor::BusesLayout stereoSc;
    stereoSc.inputBuses.add(juce::AudioChannelSet::stereo());
    stereoSc.inputBuses.add(juce::AudioChannelSet::stereo());
    stereoSc.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(proc.isBusesLayoutSupported(stereoSc));

    juce::AudioProcessor::BusesLayout monoSc;
    monoSc.inputBuses.add(juce::AudioChannelSet::mono());
    monoSc.inputBuses.add(juce::AudioChannelSet::mono());
    monoSc.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(proc.isBusesLayoutSupported(monoSc));

    REQUIRE(proc.setBusesLayout(stereoSc));
    proc.prepareToPlay(48000.0, 256);

    // Parallel bypass lanes + Side Env -> Output Gain (-100%, i.e. -18 dB ducking when sidechain hits).
    hba::host::setParameter(proc, "splitMode", 3.0f);
    hba::host::setParameter(proc, "limit", 0.0f);
    hba::host::setParameter(proc, "outputGain", 0.0f);
    for (const auto* id : {"laneAMod1", "laneAMod2", "laneBMod1", "laneBMod2", "laneCMod1", "laneCMod2"})
        hba::host::setParameter(proc, id, 0.0f);
    bn::ModRoutes routes{};
    routes[0] = bn::ModMatrix::route(bn::ModSource::sideEnv, bn::ParamId::outputGain, -1.0f);
    proc.matrix.setRoutes(routes);

    const auto runBlock = [&](float scAmp) {
        juce::AudioBuffer<float> buf(4, 256);
        juce::MidiBuffer midi;
        double energy = 0.0;
        for (int b = 0; b < 32; ++b) {
            for (int i = 0; i < 256; ++i) {
                const float mainS =
                    0.4f * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(b * 256 + i) / 48000.0f);
                const float scS =
                    scAmp * std::sin(2.0f * 3.14159265f * 100.0f * static_cast<float>(b * 256 + i) / 48000.0f);
                buf.setSample(0, i, mainS);
                buf.setSample(1, i, mainS);
                buf.setSample(2, i, scS);
                buf.setSample(3, i, scS);
            }
            proc.processBlock(buf, midi);
            if (b >= 24) {
                for (int i = 0; i < 256; ++i)
                    energy += static_cast<double>(buf.getSample(0, i)) * static_cast<double>(buf.getSample(0, i));
            }
        }
        return std::sqrt(energy / (8.0 * 256.0));
    };

    const double silentScRms = runBlock(0.0f);
    const double hotScRms = runBlock(0.95f);
    CHECK(silentScRms > 0.15);
    CHECK(hotScRms < silentScRms * 0.5); // Side Env ducks main output by > 6 dB
}

TEST_CASE("A Backplane note that starts and ends in one block releases its envelope", "[plugin][midi]") {
    // An Envelope modulator a quarter note long, held at its middle.
    const auto phaseAfter = [](std::initializer_list<std::pair<int, juce::MidiMessage>> first,
                               std::initializer_list<std::pair<int, juce::MidiMessage>> second) {
        bn::PluginProcessor proc;
        hba::host::setParameter(proc, "mod1On", 1.0f);
        hba::host::setParameter(proc, "mod1Mode", static_cast<float>(bn::ModMode::oneShot));
        hba::host::setParameter(proc, "mod1Rate", 7.0f);
        hba::host::setParameter(proc, "mod1Sustain", 0.5f);
        proc.prepareToPlay(48000.0, 512);
        playNotes(proc, first);
        playNotes(proc, second);
        for (int block = 0; block < 200; ++block)
            playNotes(proc);
        return proc.readTelemetry().modPhases[0];
    };
    CHECK(phaseAfter({{10, on(60)}}, {}) == Approx(0.5).margin(1.0e-4));
    CHECK(phaseAfter({{10, on(60)}}, {{200, off(60)}}) > 0.99f);
    CHECK(phaseAfter({{10, on(60)}, {200, off(60)}}, {}) > 0.99f);
    // Held into the block, let go, pressed and let go again inside it.
    CHECK(phaseAfter({{0, on(60)}}, {{10, off(60)}, {20, on(62)}, {200, off(62)}}) > 0.99f);
}

TEST_CASE("Backplane's notes land on their own samples whatever the host's buffer", "[plugin][midi]") {
    // A 220 Hz sine through one module on Lane A alone, with 10 ms notes that start and end inside a buffer.
    constexpr int kFrames = 48 * 1024;
    const auto play = [](bn::ModuleKind module, const bn::ModRoutes& routes, int buffer, bool notes) {
        bn::PluginProcessor proc;
        const auto set = [&](const char* id, float value) { hba::host::setParameter(proc, id, value); };
        set("splitMode", static_cast<float>(bn::SplitMode::parallel));
        set("laneASolo", 1.0f);
        set("laneAMod1", static_cast<float>(module));
        set("laneAMod2", 0.0f);
        set("laneAAmt1", 0.8f);
        set("subShield", 0.0f);
        set("limit", 0.0f);
        proc.matrix.setRoutes(routes);
        proc.prepareToPlay(48000.0, buffer);
        std::vector<float> out;
        for (int start = 0; start < kFrames; start += buffer) {
            juce::AudioBuffer<float> audio(2, buffer);
            for (int i = 0; i < buffer; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    audio.setSample(ch, i, 0.3f * std::sin(0.0287979f * static_cast<float>(start + i)));
            juce::MidiBuffer midi;
            const auto add = [&](int at, const juce::MidiMessage& message) {
                if (notes && at >= start && at < start + buffer)
                    midi.addEvent(message, at - start);
            };
            for (const int at : {8192, 16901, 24007, 33333}) {
                add(at, on(at % 2 == 0 ? 72 : 67));
                add(at + 480, off(at % 2 == 0 ? 72 : 67));
            }
            proc.processBlock(audio, midi);
            out.insert(out.end(), audio.getReadPointer(0), audio.getReadPointer(0) + buffer);
        }
        return out;
    };
    // How far apart two takes are, in dB below the first.
    const auto apart = [](const std::vector<float>& a, const std::vector<float>& b) {
        double difference = 1.0e-20, level = 1.0e-20;
        for (std::size_t i = 0; i < a.size(); ++i) {
            difference += std::pow(static_cast<double>(a[i]) - static_cast<double>(b[i]), 2.0);
            level += std::pow(static_cast<double>(a[i]), 2.0);
        }
        return 10.0 * std::log10(difference / level);
    };
    const auto check = [&](bn::ModuleKind module, const bn::ModRoutes& routes) {
        const auto small = play(module, routes, 64, true);
        const double heard = apart(small, play(module, routes, 64, false));
        CAPTURE(static_cast<int>(module), heard);
        CHECK(heard > -40.0);
        for (const int buffer : {512, 2048}) {
            const double off = apart(small, play(module, routes, buffer, true));
            CAPTURE(buffer, off);
            CHECK(off < -100.0);
        }
    };
    for (const auto module : {bn::ModuleKind::loopbackFm, bn::ModuleKind::schumannPll, bn::ModuleKind::rattleSav,
                              bn::ModuleKind::rateFollow})
        check(module, {});
    bn::ModRoutes routes{};
    routes[0] = bn::ModMatrix::route(bn::ModSource::note, bn::ParamId::laneAAmt1, -1.0f);
    check(bn::ModuleKind::lutAdaa, routes);
}

TEST_CASE("Letting go of the newer of two held notes returns Backplane's Key to the older", "[plugin][midi]") {
    bn::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    const auto key = [&](std::initializer_list<std::pair<int, juce::MidiMessage>> messages) {
        return playNotes(proc, messages).sourceValues[static_cast<std::size_t>(bn::ModSource::note)];
    };
    // Key reads 0 at note 60 and moves 1 over 36 notes.
    const auto at = [](int note) { return Approx((note - 60) / 36.0).margin(1.0e-6); };
    CHECK(key({{0, on(60)}}) == at(60));
    CHECK(key({{0, on(84)}}) == at(84));
    CHECK(key({{0, off(84)}}) == at(60));

    // The older let go first leaves the newer playing, and the last let go leaves Key where it was.
    CHECK(key({{0, on(72)}}) == at(72));
    CHECK(key({{0, off(60)}}) == at(72));
    CHECK(key({{0, off(72)}}) == at(72));

    // Three notes, back down the order they were pressed in, inside one block too.
    CHECK(key({{0, on(48)}, {10, on(90)}, {20, on(55)}}) == at(55));
    CHECK(key({{0, off(55)}}) == at(90));
    CHECK(key({{0, off(90)}, {10, on(66)}, {20, off(66)}}) == at(48));

    // All notes off forgets what was held: a note let go afterwards returns to nothing.
    CHECK(key({{0, juce::MidiMessage::allNotesOff(1)}}) == at(48));
    CHECK(key({{0, on(70)}}) == at(70));
    CHECK(key({{0, off(70)}}) == at(70));

    // A note held on two channels is held until both let go.
    CHECK(key({{0, on(60, 1)}, {10, on(72, 1)}, {20, on(60, 2)}, {30, off(60, 2)}}) == at(60));
    CHECK(key({{0, off(60, 1)}}) == at(72));
    CHECK(key({{0, off(72, 1)}}) == at(72));

    // The bypass follows the notes too.
    CHECK(key({{0, on(60)}, {10, on(84)}}) == at(84));
    juce::AudioBuffer<float> bypassed(2, 512);
    bypassed.clear();
    juce::MidiBuffer release;
    release.addEvent(off(84), 0);
    proc.processBlockBypassed(bypassed, release);
    CHECK(key({}) == at(60));

    // A reset forgets it as well, and Key rests at its middle.
    proc.reset();
    CHECK(key({}) == at(60));
    CHECK(key({{0, on(84)}}) == at(84));
    CHECK(key({{0, off(84)}}) == at(84));
}

TEST_CASE("Backplane's note gate keeps its count of keys across channels, sustain and all notes off",
          "[plugin][midi]") {
    bn::PluginProcessor proc;
    hba::host::setParameter(proc, "mod1On", 1.0f);
    hba::host::setParameter(proc, "mod1Mode", static_cast<float>(bn::ModMode::oneShot));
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
    // One key held on two channels is held until both let go.
    CHECK(phaseLater({{0, on(60, 1)}, {0, on(60, 2)}}) == held);
    CHECK(phaseLater({{0, off(60, 1)}}) == held);
    CHECK(phaseLater({{0, off(60, 2)}}) > 0.99f);
    // The sustain pedal holds nothing.
    CHECK(phaseLater({{0, on(60)}, {0, juce::MidiMessage::controllerEvent(1, 64, 127)}}) == held);
    CHECK(phaseLater({{0, off(60)}}) > 0.99f);
    // Reset all controllers lets go of pressure and of no key.
    CHECK(phaseLater({{0, on(60)}, {0, juce::MidiMessage::channelPressureChange(1, 100)}}) == held);
    const auto pressure = [&] {
        return proc.readTelemetry().sourceValues[static_cast<std::size_t>(bn::ModSource::pressure)];
    };
    CHECK(pressure() > 0.5f);
    CHECK(phaseLater({{0, juce::MidiMessage::allControllersOff(1)}}) == held);
    CHECK(pressure() == 0.0f);
    CHECK(phaseLater({{0, off(60)}}) > 0.99f);
    // All notes off lets go of every key.
    CHECK(phaseLater({{0, on(60)}, {0, on(64)}}) == held);
    CHECK(phaseLater({{0, juce::MidiMessage::allNotesOff(1)}}) > 0.99f);
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<bn::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] { return proc->readTelemetry().modPhases[0]; }) == "");
}
