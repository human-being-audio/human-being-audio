// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <hba/host/pending_wav.h>
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <hba/host/render_quality_probe.h>
#include <hba/host/standalone_probe.h>
#include <memory>
#include "dt/kick.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <hba/core/wav.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <vector>

using Catch::Approx;

TEST_CASE("Kick Stencil plugin exposes canonical parameter count, sidechain bus, and factory presets", "[plugin]") {
    dt::PluginProcessor proc;

    CHECK(proc.getParameters().size() == static_cast<int>(dt::kParamCount) + hba::core::kDepthSlots);
    CHECK(proc.presets.all().size() == 100);

    auto* vst3Ext = proc.getVST3ClientExtensions();
    REQUIRE(vst3Ext != nullptr);
    CHECK_FALSE(vst3Ext->getPluginHasMainInput());

    juce::AudioProcessor::BusesLayout disabledSc;
    disabledSc.outputBuses.add(juce::AudioChannelSet::stereo());
    disabledSc.inputBuses.add(juce::AudioChannelSet::disabled());
    CHECK(proc.isBusesLayoutSupported(disabledSc));

    juce::AudioProcessor::BusesLayout stereoSc;
    stereoSc.outputBuses.add(juce::AudioChannelSet::stereo());
    stereoSc.inputBuses.add(juce::AudioChannelSet::stereo());
    CHECK(proc.isBusesLayoutSupported(stereoSc));
}

TEST_CASE("Kick Stencil's reported tail covers its longest hit", "[plugin]") {
    dt::PluginProcessor proc;
    // Zero-X moves a hit's end by at most this much (dt/kick.h zeroCrossLengthSec).
    constexpr double kZeroCrossSnapSec = 0.015;
    const double longestSec =
        dt::kick::hitLengthSec(static_cast<double>(dt::spec(dt::ParamId::lengthMs).max), 2.0, 1.03, 0.0);

    INFO("getTailLengthSeconds() is shorter than the longest hit (Length at its maximum x the slot's Length 2.0, plus "
         "Zero-X's snap): raise it so a host does not cut a hit's tail");
    CHECK(proc.getTailLengthSeconds() >= longestSec + kZeroCrossSnapSec);
}

TEST_CASE("Kick Stencil plugin loads all 100 presets and recalls full state including splines & pattern", "[plugin]") {
    dt::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    const int nPresets = static_cast<int>(proc.presets.all().size());
    REQUIRE(nPresets == 100);

    for (int i = 0; i < nPresets; ++i) {
        proc.presets.load(i);
        juce::AudioBuffer<float> buf(2, 256);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.95f), 0);
        proc.processBlock(buf, midi);

        float maxAbs = 0.0f;
        for (int ch = 0; ch < 2; ++ch) {
            for (int n = 0; n < 256; ++n) {
                const float s = buf.getSample(ch, n);
                REQUIRE(std::isfinite(s));
                maxAbs = std::max(maxAbs, std::abs(s));
            }
        }
        CHECK(maxAbs > 0.05f);
    }

    // Mutate state + splines + pattern, save, and verify exact recall in fresh instance
    proc.presets.load(3);
    auto pitch = proc.kick.pitchCurve();
    hba::dsp::insertEnvelopeNode(pitch, 0.14f, 0.48f, -0.55f, hba::dsp::EnvSegment::exp);
    proc.kick.setPitchCurve(pitch);

    auto pat = proc.kick.pattern();
    pat.slots[1].tuneOffsetSt = -2.5f;
    pat.steps[5] = {102, 2, 3};
    proc.kick.setPattern(pat);

    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    REQUIRE(blob.getSize() > 64);

    dt::PluginProcessor restored;
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));

    CHECK(restored.presets.currentName() == proc.presets.currentName());
    CHECK(restored.kick.pitchCurve() == pitch);
    CHECK(restored.kick.pattern() == pat);
    CHECK(restored.currentParams()[dt::ParamId::tuneHz] ==
          Approx(proc.currentParams()[dt::ParamId::tuneHz]).margin(0.05f));
}

TEST_CASE("Kick Stencil plugin processes live sidechain without corrupting kick output", "[plugin]") {
    dt::PluginProcessor proc;
    juce::AudioProcessor::BusesLayout stereoSc;
    stereoSc.outputBuses.add(juce::AudioChannelSet::stereo());
    stereoSc.inputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(proc.setBusesLayout(stereoSc));
    proc.prepareToPlay(48000.0, 512);

    const double fs = 48000.0;
    const double bassHz = 55.0;
    double ph = 0.0;

    for (int block = 0; block < 24; ++block) {
        juce::AudioBuffer<float> buf(2, 512);
        for (int n = 0; n < 512; ++n) {
            const float s = 0.55f * static_cast<float>(std::sin(2.0 * std::numbers::pi * ph));
            ph += bassHz / fs;
            buf.setSample(0, n, s);
            buf.setSample(1, n, s);
        }
        juce::MidiBuffer midi;
        if (block == 2)
            midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.95f), 0);
        proc.processBlock(buf, midi);
    }

    const auto tel = proc.telemetry.read();
    CHECK(tel.scActive);
    CHECK(tel.scRootHz == Approx(55.0f).margin(4.0f));
}

TEST_CASE("Kick Stencil session recalls the imported click after its source is removed", "[plugin][recall]") {
    juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor source;
    juce::MemoryBlock empty;
    source.getStateInformation(empty);

    juce::TemporaryFile wav(".wav");
    std::array<float, 256> samples{};
    samples[42] = -0.7f;
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 1, 44100));
    REQUIRE(source.clickStore.loadAudioFile(wav.getFile(), source.currentParams(), source.currentPatch()).empty());
    const auto expected = source.clickStore.copySample();
    juce::MemoryBlock saved;
    source.getStateInformation(saved);
    REQUIRE(wav.getFile().deleteFile());

    dt::PluginProcessor restored;
    restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    const auto actual = restored.clickStore.copySample();
    CHECK(actual.mono == expected.mono);
    CHECK(actual.sampleRate == expected.sampleRate);
    CHECK(actual.name == expected.name);
    CHECK(actual.polarity == expected.polarity);
    CHECK(actual.offsetSamples == expected.offsetSamples);

    source.setStateInformation(empty.getData(), static_cast<int>(empty.getSize()));
    CHECK_FALSE(source.clickStore.hasSample());
}

TEST_CASE("kick-stencil loads a dropped click folded to mono, normalised, its NaN silent", "[plugin][click]") {
    juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor proc;

    // Stereo: the left side a hit at 0.5, the right silent but for one NaN.
    juce::TemporaryFile wav(".wav");
    std::vector<float> interleaved(2u * 2000u, 0.0f);
    interleaved[2u * 100u] = 0.5f;
    interleaved[2u * 300u + 1u] = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), interleaved, 2, 48000));
    REQUIRE(proc.clickStore.loadAudioFile(wav.getFile(), proc.currentParams(), proc.currentPatch()).empty());
    const auto click = proc.clickStore.copySample();
    CHECK(click.sampleRate == 48000.0);
    REQUIRE(click.mono.size() > 300u);
    CHECK(click.mono[100] == Catch::Approx(0.95f)); // the mean of 0.5 and silence, normalised to 0.95
    CHECK(click.mono[300] == 0.0f);

    juce::TemporaryFile slow(".wav");
    REQUIRE(hba::core::writeWavFloat(slow.getFile().getFullPathName().toStdString(), std::vector<float>(256, 0.5f), 1,
                                     4000));
    CHECK_FALSE(proc.clickStore.loadAudioFile(slow.getFile(), proc.currentParams(), proc.currentPatch()).empty());
}

TEST_CASE("kick-stencil renders a mono host block beyond the prepared size", "[plugin][oversized]") {
    juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor proc;
    auto layout = proc.getBusesLayout();
    layout.outputBuses.set(0, juce::AudioChannelSet::mono());
    REQUIRE(proc.setBusesLayout(layout));
    proc.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(1, 8192);
    audio.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.95f), 4096);
    midi.addEvent(juce::MidiMessage::noteOff(1, 36), 7800);
    proc.processBlock(audio, midi);
    CHECK(audio.getMagnitude(4096, 4096) > 0.001f);
}

TEST_CASE("Kick Stencil retains its aliased stereo sidechain throughout a large callback", "[plugin][oversized]") {
    juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor proc;
    auto layout = proc.getBusesLayout();
    layout.inputBuses.set(0, juce::AudioChannelSet::stereo());
    REQUIRE(proc.setBusesLayout(layout));
    proc.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 8192);
    for (int i = 0; i < audio.getNumSamples(); ++i) {
        const auto bass = static_cast<float>(0.55 * std::sin(i * 55.0 * 2.0 * std::numbers::pi / 48000.0));
        audio.setSample(0, i, bass);
        audio.setSample(1, i, bass);
    }
    juce::MidiBuffer midi;
    proc.processBlock(audio, midi);
    CHECK(proc.telemetry.read().scActive);
    CHECK(proc.telemetry.read().scRootHz == Approx(55.0f).margin(4.0f));
}

TEST_CASE("Kick Stencil Mutate is a single undo step", "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor processor;
    dt::PluginModel model(processor);
    REQUIRE_FALSE(model.canUndo());

    constexpr std::array kNudged{dt::ParamId::punchAmt,   dt::ParamId::clickAmt,   dt::ParamId::drive,
                                 dt::ParamId::harm2,      dt::ParamId::harm3,      dt::ParamId::fmRatio,
                                 dt::ParamId::beaterTone, dt::ParamId::disperseAmt};
    std::array<float, kNudged.size()> before{};
    for (std::size_t i = 0; i < kNudged.size(); ++i)
        before[i] = model.get(kNudged[i]);

    REQUIRE(model.mutate(1u));
    REQUIRE(model.canUndo());
    model.undo();
    CHECK_FALSE(model.canUndo());
    for (std::size_t i = 0; i < kNudged.size(); ++i)
        CHECK(model.get(kNudged[i]) == Approx(before[i]).epsilon(1.0e-4).margin(1.0e-4));
}

TEST_CASE("A fresh Kick Stencil instance's engine reads the factory preset the host and editor show",
          "[plugin][presets]") {
    juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor proc;
    REQUIRE(proc.presets.currentIndex() == 0);
    const auto params = proc.currentParams();
    int changedFromDefault = 0;
    for (const auto& spec : dt::kParamSpecs) {
        CAPTURE(spec.key);
        auto* parameter = proc.state.getParameter(std::string(spec.key));
        REQUIRE(parameter != nullptr);
        const float shown = parameter->convertFrom0to1(parameter->getValue());
        CHECK(params[spec.id] == Catch::Approx(shown).margin(1e-3f));
        if (std::abs(shown - spec.def) > 1e-3f)
            ++changedFromDefault;
    }
    CHECK(changedFromDefault > 0);
}

TEST_CASE("Kick Stencil restores a session whose click child is malformed, minus the click", "[plugin][recall]") {
    juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor source;
    auto* tune = source.state.getParameter("tuneHz");
    REQUIRE(tune != nullptr);
    tune->setValueNotifyingHost(tune->convertTo0to1(61.5f));
    // An unknown version, and a well-formed click claiming a sample rate no file can have.
    juce::MemoryBlock pcm;
    juce::MemoryOutputStream(pcm, false).writeFloat(0.5f);
    for (const double rate : {48000.0, 1.0e12}) {
        CAPTURE(rate);
        auto session = source.state.copyState();
        juce::ValueTree click("ClickSample");
        click.setProperty("version", rate == 48000.0 ? 99 : 1, nullptr);
        click.setProperty("pcm", pcm, nullptr);
        click.setProperty("rate", rate, nullptr);
        click.setProperty("offset", 0, nullptr);
        click.setProperty("polarity", 1.0f, nullptr);
        session.appendChild(click, nullptr);
        juce::MemoryBlock saved;
        const auto xml = session.createXml();
        REQUIRE(xml != nullptr);
        juce::AudioProcessor::copyXmlToBinary(*xml, saved);

        dt::PluginProcessor restored;
        restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(restored.currentParams()[dt::ParamId::tuneHz] == Approx(61.5f).margin(0.05f));
        CHECK_FALSE(restored.clickStore.hasSample());
        CHECK_FALSE(restored.state.state.getChildWithName("ClickSample").isValid());
    }
}

TEST_CASE("Kick Stencil wheel nudges coalesce into one undo step and a session load clears history",
          "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor processor;
    dt::PluginModel model(processor);
    const float start = model.get(dt::ParamId::punchAmt);
    for (int i = 0; i < 5; ++i) {
        model.beginNudge(dt::ParamId::punchAmt);
        model.set(dt::ParamId::punchAmt, model.get(dt::ParamId::punchAmt) + 0.01f);
        model.end(dt::ParamId::punchAmt);
    }
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(dt::ParamId::punchAmt) == Approx(start).margin(1.0e-4));
    CHECK_FALSE(model.canUndo());

    model.begin(dt::ParamId::drive);
    model.set(dt::ParamId::drive, 0.9f);
    model.end(dt::ParamId::drive);
    REQUIRE(model.canUndo());
    juce::MemoryBlock saved;
    processor.getStateInformation(saved);
    processor.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK_FALSE(model.canUndo());
    CHECK(processor.resampler.cancellable());
}

namespace {
// A host that reports a tempo.
struct TempoHead final : juce::AudioPlayHead {
    double bpm = 172.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setBpm(bpm);
        info.setPpqPosition(0.0);
        info.setIsPlaying(false);
        return info;
    }
};

// Frames of the editor until the export of `kind` is in `want` (or about thirty seconds pass, as a render may wait
// its turn behind the tests running beside it), `each` before every one.
template <typename Each>
bool exportReaches(dt::PluginModel& model, dt::ui::ExportKind kind, dt::ui::ExportState want, Each&& each) {
    for (int frame = 0; frame < 6000; ++frame) {
        each(frame);
        model.refreshVisuals();
        if (model.exportState(kind) == want)
            return true;
        juce::Thread::sleep(5);
    }
    return false;
}
bool exportReaches(dt::PluginModel& model, dt::ui::ExportKind kind, dt::ui::ExportState want) {
    return exportReaches(model, kind, want, [](int) {});
}
} // namespace

TEST_CASE("Automation never cancels the WAV export; a change that holds, a new click or a new tempo makes it stale",
          "[plugin][export]") {
    using dt::ui::ExportKind;
    using dt::ui::ExportState;
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder =
        juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dt-bounces-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    {
        dt::PluginProcessor processor;
        processor.prepareToPlay(48000.0, 512);
        processor.resampler.setDirectory(folder);
        dt::PluginModel model(processor);
        auto* drive = processor.state.getParameter("drive");

        // Drive automated every frame while the hit renders: the render still finishes.
        model.startExport(ExportKind::hit);
        CHECK(exportReaches(model, ExportKind::hit, ExportState::ready, [drive](int frame) {
            drive->setValueNotifyingHost(0.3f + 0.002f * static_cast<float>(frame % 50));
        }));
        // Once it holds still, what was rendered is not what is set: stale.
        drive->setValueNotifyingHost(0.9f);
        model.refreshVisuals();
        CHECK(model.exportState(ExportKind::hit) == ExportState::ready); // not at once: it may still be moving
        juce::Thread::sleep(static_cast<int>(dt::PluginModel::kExportSettleMs) + 50);
        CHECK(exportReaches(model, ExportKind::hit, ExportState::idle));

        // A click dropped with the Sample mix already up changes the hit: stale at once.
        processor.state.getParameter("clickWavMix")->setValueNotifyingHost(0.8f);
        model.startExport(ExportKind::hit);
        REQUIRE(exportReaches(model, ExportKind::hit, ExportState::ready));
        const auto wav = folder.getChildFile("click.wav");
        std::array<float, 512> samples{};
        samples[40] = 0.8f;
        REQUIRE(hba::core::writeWavFloat(wav.getFullPathName().toStdString(), samples, 1, 48000));
        REQUIRE(model.loadClickFile(wav));
        CHECK(model.exportState(ExportKind::hit) == ExportState::idle);
        CHECK(model.get(dt::ParamId::clickWavMix) == Approx(0.8f)); // already up: left where it was

        // The loop at a new tempo is another loop.
        TempoHead head;
        processor.setPlayHead(&head);
        juce::AudioBuffer<float> buffer(
            std::max(processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels()), 512);
        juce::MidiBuffer midi;
        processor.processBlock(buffer, midi);
        model.startExport(ExportKind::loop);
        REQUIRE(exportReaches(model, ExportKind::loop, ExportState::ready));
        head.bpm = 140.0;
        processor.processBlock(buffer, midi);
        model.refreshVisuals();
        juce::Thread::sleep(static_cast<int>(dt::PluginModel::kExportSettleMs) + 50);
        CHECK(exportReaches(model, ExportKind::loop, ExportState::idle));

        // Steps recalled behind the editor's back (a session or a host preset) are another loop too.
        model.startExport(ExportKind::loop);
        REQUIRE(exportReaches(model, ExportKind::loop, ExportState::ready));
        auto pattern = processor.kick.pattern();
        pattern.steps[5].velocity = static_cast<std::uint8_t>(pattern.steps[5].velocity == 0 ? 100 : 0);
        processor.kick.setPattern(pattern);
        model.refreshVisuals();
        juce::Thread::sleep(static_cast<int>(dt::PluginModel::kExportSettleMs) + 50);
        CHECK(exportReaches(model, ExportKind::loop, ExportState::idle));

        // Host program change and setStateInformation invalidate a ready export immediately.
        model.startExport(ExportKind::hit);
        REQUIRE(exportReaches(model, ExportKind::hit, ExportState::ready));
        processor.setCurrentProgram(processor.getCurrentProgram() == 0 ? 1 : 0);
        CHECK(model.exportState(ExportKind::hit) == ExportState::idle);

        model.startExport(ExportKind::hit);
        REQUIRE(exportReaches(model, ExportKind::hit, ExportState::ready));
        juce::MemoryBlock stateBlob;
        processor.getStateInformation(stateBlob);
        processor.setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));
        CHECK(model.exportState(ExportKind::hit) == ExportState::idle);

        processor.setPlayHead(nullptr);
    }
    folder.deleteRecursively();
}

TEST_CASE("An export asked for while the other one renders is made", "[plugin][export]") {
    using dt::ui::ExportKind;
    using dt::ui::ExportState;
    const auto [first, second] =
        GENERATE(std::pair{ExportKind::hit, ExportKind::loop}, std::pair{ExportKind::loop, ExportKind::hit});
    CAPTURE(first == ExportKind::hit);
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder =
        juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dt-bounces-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    {
        dt::PluginProcessor processor;
        processor.prepareToPlay(48000.0, 512);
        processor.resampler.setDirectory(folder);
        dt::PluginModel model(processor);

        {
            const hba::host::PendingWav pending(processor.resampler);
            model.startExport(first);
            REQUIRE(model.exportState(first) == ExportState::rendering);
            model.startExport(second);
            CHECK(model.exportState(first) == ExportState::idle);
            CHECK(model.exportState(second) == ExportState::rendering);
        }
        CHECK(exportReaches(model, second, ExportState::ready));
        CHECK(processor.resampler.file().getFileName().contains("bpm_loop") == (second == ExportKind::loop));

        // The last of several is the one made.
        {
            const hba::host::PendingWav pending(processor.resampler);
            model.startExport(first);
            model.startExport(second);
            model.startExport(first);
        }
        CHECK(exportReaches(model, first, ExportState::ready));
        CHECK(processor.resampler.file().getFileName().contains("bpm_loop") == (first == ExportKind::loop));
    }
    folder.deleteRecursively();
}

TEST_CASE("Dragging an export whose file is gone makes it again", "[plugin][export]") {
    using dt::ui::ExportKind;
    using dt::ui::ExportState;
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder =
        juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dt-bounces-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    {
        dt::PluginProcessor processor;
        processor.prepareToPlay(48000.0, 512);
        processor.resampler.setDirectory(folder);
        dt::PluginModel model(processor);
        model.startExport(ExportKind::loop);
        REQUIRE(exportReaches(model, ExportKind::loop, ExportState::ready));
        REQUIRE(processor.resampler.file().deleteFile());
        {
            const hba::host::PendingWav pending(processor.resampler);
            model.dragExport(ExportKind::loop);
            CHECK(model.exportState(ExportKind::loop) == ExportState::rendering);
        }
        REQUIRE(exportReaches(model, ExportKind::loop, ExportState::ready));
        CHECK(processor.resampler.file().existsAsFile());
    }
    folder.deleteRecursively();
}

TEST_CASE("Kick Stencil PluginModel::end on non-history parameters does not drop prior undo steps",
          "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor proc;
    dt::PluginModel model(proc);
    const float initialTune = model.get(dt::ParamId::tuneHz);
    const float nextTune = initialTune + 5.0f;

    // Make a real change, then move back to initialTune via a non-model write so current state equals undo.back().
    model.begin(dt::ParamId::tuneHz);
    model.set(dt::ParamId::tuneHz, nextTune);
    model.end(dt::ParamId::tuneHz);
    REQUIRE(model.canUndo());
    model.set(dt::ParamId::tuneHz, initialTune);

    // Gesturing a non-history setup parameter must not pop the prior undo entry.
    for (const dt::ParamId id : {dt::ParamId::quality, dt::ParamId::seqRun, dt::ParamId::refBassMode}) {
        model.begin(id);
        model.end(id);
        CHECK(model.canUndo());
    }
}

TEST_CASE("Kick Stencil bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // A sine core with no sweep, click, noise or punch, long and driven hard through Digital Wrap.
    hba::host::BounceSetup setup;
    setup.note = 48; // an octave over Tune, played chromatically
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        setParameter(p, "keyTrack", 1.0f);     // Chromatic
        setParameter(p, "coreTopology", 0.0f); // Sine
        setParameter(p, "tuneHz", 120.0f);
        setParameter(p, "lengthMs", 900.0f);
        for (const auto* id : {"pitchDepth", "punchAmt", "clickAmt", "noiseLevel"})
            setParameter(p, id, 0.0f);
        setParameter(p, "drive", 1.0f);
        setParameter(p, "shaperType", 9.0f); // Digital Wrap
    };
    // Tension lifts the head's pitch above Tune, so the harmonics are counted from the pitch the take holds.
    double f0 = 0.0;
    {
        auto processor = std::make_unique<dt::PluginProcessor>();
        const auto take = hba::host::bounce(*processor, setup);
        double strongest = 0.0;
        for (double hz = 200.0; hz < 300.0; hz += 0.05)
            if (const double m = std::abs(hba::dsp::probe::spectrumAt(take.left.data() + 2048, 16384, hz, 48000.0));
                m > strongest) {
                strongest = m;
                f0 = hz;
            }
    }
    REQUIRE(f0 > 200.0); // a silent take has no pitch to measure
    const auto make = [] { return std::make_unique<dt::PluginProcessor>(); };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, f0, 2048);
    INFO("at " << f0 << " Hz, folded partials: live 4x " << found.liveFoldDb << " dB, bounced 16x "
               << found.bounceFoldDb << " dB; the bounce is " << found.differenceDb << " dB from the live take");
    CHECK(found.finite);
    CHECK(found.liveUntouched);
    CHECK(found.asLiveBouncesLive);
    CHECK(found.bounceIsThatStep);
    CHECK(found.switchesBack);
    // The body never sounds above 260 Hz, and at 4x its shaper already folds under what the probe can see: the
    // bounce is held to being the 16x shaper's sound and to folding no more than the live take.
    CHECK(found.differenceDb > -140.0);
    CHECK(found.bounceFoldDb <= found.liveFoldDb + 0.1);

    const auto session = hba::host::checkRenderQualitySession(make, 2);
    CHECK(session.restored == 2);
    CHECK(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("The Kick Stencil app plays no reference sub while its sequencer is off", "[plugin][standalone]") {
    const auto make = [] {
        auto processor = std::make_unique<dt::PluginProcessor>();
        hba::host::setParameter(*processor, "refBassMode", 1.0f); // 172 DnB
        return processor;
    };
    CHECK(hba::host::playUntouched(*hba::host::makeApp(make)).peak < 1.0e-4f);
    CHECK(hba::host::playUntouched(*make(), true).peak > 0.02f);
}

TEST_CASE("Kick Stencil plays a host's loop on time when a buffer runs past its end", "[plugin][loop]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int kLoop = 24000, kBlock = 1024; // one beat at 120 BPM and 48 kHz
    struct Host final : juce::AudioPlayHead {
        int played = 0;
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setBpm(120.0);
            info.setPpqPosition((played % kLoop) / static_cast<double>(kLoop));
            info.setIsPlaying(true);
            info.setIsLooping(true);
            info.setLoopPoints(LoopPoints{0.0, 1.0});
            return info;
        }
    } host;
    const auto owned = std::make_unique<dt::PluginProcessor>();
    auto& proc = *owned;
    dt::ComposePattern pattern;
    pattern.slots = dt::defaultKitSlots();
    pattern.steps[0] = {127, 0, 1};
    proc.kick.setPattern(pattern);
    for (const auto& [id, value] : {std::pair{"lengthMs", 60.0f}, {"seqRun", 1.0f}, {"refBassMode", 0.0f}})
        hba::host::setParameter(proc, id, value);
    proc.prepareToPlay(48000.0, kBlock);
    proc.setPlayHead(&host);
    std::vector<float> heard;
    juce::AudioBuffer<float> audio(proc.getTotalNumOutputChannels(), kBlock);
    for (; host.played < 5 * kLoop; host.played += kBlock) {
        audio.clear();
        juce::MidiBuffer midi;
        proc.processBlock(audio, midi);
        heard.insert(heard.end(), audio.getReadPointer(0), audio.getReadPointer(0) + kBlock);
    }
    proc.setPlayHead(nullptr);
    const auto onset = [&](int turn) { // samples from the turn to the hit
        const auto from = heard.begin() + turn;
        return std::find_if(from, from + kLoop / 2, [](float x) { return std::abs(x) > 0.02f; }) - from;
    };
    const auto first = onset(0);
    REQUIRE(first < 480);
    for (int pass = 1; pass < 5; ++pass) {
        CAPTURE(pass);
        CHECK(std::abs(onset(pass * kLoop) - first) <= 2);
    }
}

TEST_CASE("Kick Stencil's meter rests while the host bypasses it", "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto owned = std::make_unique<dt::PluginProcessor>();
    auto& proc = *owned;
    proc.prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> audio(proc.getTotalNumOutputChannels(), 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(110)), 0);
    for (int block = 0; block < 8; ++block)
        proc.processBlock(audio, midi);
    const auto heard = proc.telemetry.read();
    REQUIRE(heard.peakL > 0.01f);
    REQUIRE(heard.peakR > 0.01f);
    proc.processBlockBypassed(audio, midi);
    const auto passed = proc.telemetry.read();
    CHECK(passed.peakL == 0.0f);
    CHECK(passed.peakR == 0.0f);
    CHECK(passed.truePeakDb == dt::TelemetrySnapshot{}.truePeakDb);
    CHECK(passed.limiterGrDb == 0.0f);
}

TEST_CASE("Kick Stencil comes back from a bypass with none of the hit it was playing", "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto owned = std::make_unique<dt::PluginProcessor>();
    auto& proc = *owned;
    hba::host::setParameter(proc, "lengthMs", 900.0f);
    proc.prepareToPlay(48000.0, 480);
    juce::AudioBuffer<float> audio(proc.getTotalNumOutputChannels(), 480);
    juce::MidiBuffer midi;
    const auto play = [&](int blocks, bool bypassed) {
        float peak = 0.0f;
        for (int block = 0; block < blocks; ++block) {
            audio.clear();
            bypassed ? proc.processBlockBypassed(audio, midi) : proc.processBlock(audio, midi);
            midi.clear();
            peak = std::max(peak, audio.getMagnitude(0, 480));
        }
        return peak;
    };
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(110)), 0);
    REQUIRE(play(10, false) > 0.1f); // 100 ms of the hit
    play(200, true);                 // 2 s
    CHECK(play(10, false) < 1.0e-5f);
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(110)), 0);
    CHECK(play(10, false) > 0.1f);
}

TEST_CASE("A preset interrupts the second press of a pattern double-click", "[plugin][history][preset-drag]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor processor;
    dt::PluginModel model(processor);
    auto pattern = model.pattern();
    const auto start = pattern.steps[0].velocity;
    model.beginPatternEdit();
    pattern.steps[0].velocity = 111;
    model.setPattern(pattern);
    model.endPatternEdit();
    model.beginJoinedPatternEdit();
    model.loadPreset(5);
    pattern = model.pattern();
    const auto loaded = pattern.steps[0].velocity;
    pattern.steps[0].velocity = 0;
    model.setPattern(pattern);
    model.endPatternEdit();
    model.undo();
    CHECK(model.pattern().steps[0].velocity == loaded);
    model.undo();
    CHECK(model.pattern().steps[0].velocity == 111);
    model.undo();
    CHECK(model.pattern().steps[0].velocity == start);
}
