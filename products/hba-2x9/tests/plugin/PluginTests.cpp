// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "vl/renamed.h"
#include <hba/host/held_touch_probe.h>
#include <hba/host/test/mpe_probe.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/test/tuning_probe.h>
#include <memory>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/core/wav.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace {
float peakAndFinite(const juce::AudioBuffer<float>& buf, bool& allFinite) {
    float peak = 0.0f;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch) {
        const float* p = buf.getReadPointer(ch);
        for (int i = 0; i < buf.getNumSamples(); ++i) {
            if (!std::isfinite(p[i]))
                allFinite = false;
            peak = std::max(peak, std::abs(p[i]));
        }
    }
    return peak;
}

struct TempDir {
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("hba-2x9-import-" + juce::Uuid().toString());
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
};

// Hand-rolled PCM header so tests can claim sample rates, channel counts and RF64 data lengths that no
// well-behaved writer would produce. The payload itself is a short byte ramp.
struct RawWav {
    std::uint32_t sampleRate = 48000;
    std::uint16_t numChannels = 1;
    std::uint16_t bitsPerSample = 16;
    std::uint32_t payloadFrames = 2048;
    juce::int64 rf64DataBytes = -1; // >= 0 writes RF64 whose ds64 chunk claims this many data bytes
};

juce::File writeRawWav(const juce::File& file, const RawWav& w) {
    const auto blockAlign = static_cast<std::uint16_t>(w.numChannels * w.bitsPerSample / 8u);
    const std::uint32_t payloadBytes = w.payloadFrames * blockAlign;
    const bool rf64 = w.rf64DataBytes >= 0;
    const std::uint32_t riffBytes = 4u + (rf64 ? 8u + 28u : 0u) + (8u + 16u) + 8u + payloadBytes;

    juce::MemoryOutputStream out;
    out.write(rf64 ? "RF64" : "RIFF", 4);
    out.writeInt(rf64 ? -1 : static_cast<int>(riffBytes));
    out.write("WAVE", 4);
    if (rf64) {
        out.write("ds64", 4);
        out.writeInt(28);
        out.writeInt64(static_cast<juce::int64>(riffBytes));
        out.writeInt64(w.rf64DataBytes); // RF64 readers trust this over the data chunk's own length
        out.writeInt64(0);               // sample count
        out.writeInt(0);                 // table length
    }
    out.write("fmt ", 4);
    out.writeInt(16);
    out.writeShort(1); // WAVE_FORMAT_PCM
    out.writeShort(static_cast<short>(w.numChannels));
    out.writeInt(static_cast<int>(w.sampleRate));
    out.writeInt(static_cast<int>(w.sampleRate * blockAlign));
    out.writeShort(static_cast<short>(blockAlign));
    out.writeShort(static_cast<short>(w.bitsPerSample));
    out.write("data", 4);
    out.writeInt(static_cast<int>(payloadBytes));
    for (std::uint32_t i = 0; i < payloadBytes; ++i)
        out.writeByte(static_cast<char>(i * 7u));
    REQUIRE(file.replaceWithData(out.getData(), out.getDataSize()));
    return file;
}

// Well-formed 32-bit float WAV via the studio writer; `poison` sprinkles NaN/Inf through the payload.
juce::File writeFloatWav(const juce::File& file, int channels, int sampleRate, int frames, bool poison = false) {
    std::vector<float> interleaved(static_cast<std::size_t>(channels) * static_cast<std::size_t>(frames));
    for (std::size_t i = 0; i < interleaved.size(); ++i) {
        const auto frame = static_cast<float>(i / static_cast<std::size_t>(channels));
        interleaved[i] = 0.5f * std::sin(0.05f * frame);
        if (poison && i % 97u == 0u)
            interleaved[i] =
                (i % 3u == 0u) ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
    }
    REQUIRE(hba::core::writeWavFloat(file.getFullPathName().toStdString(), interleaved, channels, sampleRate));
    return file;
}

juce::String storedUserWavPrefix(const vl::PluginProcessor& proc) {
    return proc.state.state.getProperty("HBA2X9UserWav").toString().upToFirstOccurrenceOf(".", false, false);
}

// The host gestures a change opens and closes, by parameter index.
struct GestureCounter final : juce::AudioProcessorListener {
    std::map<int, int> begun, ended;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int index) override { ++begun[index]; }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int index) override { ++ended[index]; }
};

// How often the host is told its program changed.
struct ProgramCounter final : juce::AudioProcessorListener {
    int changed = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
        changed += details.programChanged ? 1 : 0;
    }
};
} // namespace

TEST_CASE("HBA-2X9 processor loads all 72 factory presets with finite bounded stereo audio", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    const auto& entries = proc.presets.all();
    REQUIRE(entries.size() >= 72);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;

    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        proc.presets.load(i);

        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.9f), 0);
        midi.addEvent(juce::MidiMessage::noteOn(1, 55, 0.85f), 0);
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.85f), 0);

        bool finite = true;
        float maxPeak = 0.0f;
        for (int blk = 0; blk < 28; ++blk) {
            audio.clear();
            proc.processBlock(audio, midi);
            midi.clear();
            maxPeak = std::max(maxPeak, peakAndFinite(audio, finite));
        }

        INFO("Preset " << i << ": " << entries[static_cast<std::size_t>(i)].name << " peak=" << maxPeak);
        CHECK(finite);
        CHECK(maxPeak > 0.02f);
        CHECK(maxPeak <= 1.15f);

        midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        audio.clear();
        proc.processBlock(audio, midi);
    }
}

TEST_CASE("HBA-2X9 state round-trip, Undo/Redo, and A/B history persist", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);

    const float origHz = model.get(vl::ParamId::cutoff1);
    model.begin(vl::ParamId::cutoff1);
    model.set(vl::ParamId::cutoff1, 5400.0f);
    model.end(vl::ParamId::cutoff1);
    REQUIRE(model.get(vl::ParamId::cutoff1) == Catch::Approx(5400.0f).margin(10.0f));
    REQUIRE(model.canUndo());

    model.undo();
    CHECK(model.get(vl::ParamId::cutoff1) == Catch::Approx(origHz).margin(10.0f));
    REQUIRE(model.canRedo());

    model.redo();
    CHECK(model.get(vl::ParamId::cutoff1) == Catch::Approx(5400.0f).margin(10.0f));

    // A/B compare
    model.toggleAB();
    CHECK(model.isSlotB());
    model.begin(vl::ParamId::drive);
    model.set(vl::ParamId::drive, 0.88f);
    model.end(vl::ParamId::drive);
    model.toggleAB();
    CHECK_FALSE(model.isSlotB());

    // Wheel nudges on one control coalesce into a single undo step; XY pair drag is a single undo step
    const float preNudge = model.get(vl::ParamId::res1);
    for (int k = 1; k <= 5; ++k) {
        model.beginNudge(vl::ParamId::res1);
        model.set(vl::ParamId::res1, 0.1f * static_cast<float>(k));
        model.end(vl::ParamId::res1);
    }
    model.undo();
    CHECK(model.get(vl::ParamId::res1) == Catch::Approx(preNudge).margin(0.02f));

    // Custom LFO curve & ModMatrix round-trip through processor state XML
    hba::dsp::Curve custom{};
    hba::dsp::addPoint(custom, {0.0f, 0.77f, 0.0f, hba::dsp::Segment::hold});
    hba::dsp::addPoint(custom, {0.5f, -0.66f, 0.0f, hba::dsp::Segment::line});
    model.setCustomLfoCurveSingleStep(0, custom);

    const vl::ModSlot testSlot{vl::ModSource::velocity, vl::ModDest::drive, 0.62f};
    model.beginMatrixEdit();
    model.setModSlot(2, testSlot);
    model.endMatrixEdit();

    // State round-trip
    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    vl::PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.currentParams()[vl::ParamId::cutoff1] == Catch::Approx(5400.0f).margin(10.0f));
    CHECK(restored.curves.get(0) == custom);
    CHECK(restored.modMatrix()[2].source == testSlot.source);
    CHECK(restored.modMatrix()[2].dest == testSlot.dest);
    CHECK(restored.modMatrix()[2].amount == Catch::Approx(testSlot.amount).margin(0.005f));
}

TEST_CASE("HBA-2X9: a Quality change records no undo step and keeps redo", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);

    model.begin(vl::ParamId::cutoff1);
    model.set(vl::ParamId::cutoff1, 5400.0f);
    model.end(vl::ParamId::cutoff1);
    model.undo();
    REQUIRE(model.canRedo());
    REQUIRE_FALSE(model.canUndo());

    // A click and a wheel notch on Quality: the snapshot leaves Quality out, so neither is a step.
    const float quality = model.get(vl::ParamId::quality);
    model.begin(vl::ParamId::quality);
    model.set(vl::ParamId::quality, quality > 0.5f ? 0.0f : 1.0f);
    model.end(vl::ParamId::quality);
    model.beginNudge(vl::ParamId::quality);
    model.set(vl::ParamId::quality, quality);
    model.end(vl::ParamId::quality);
    CHECK_FALSE(model.canUndo());
    CHECK(model.canRedo());

    model.redo();
    CHECK(model.get(vl::ParamId::cutoff1) == Catch::Approx(5400.0f).margin(10.0f));
}

TEST_CASE("HBA-2X9 takes back a drawn LFO shape and its switch-on in one Undo", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);

    const float shapeBefore = model.get(vl::ParamId::lfo1Shape);
    const hba::dsp::Curve curveBefore = model.customLfoCurve(0);
    REQUIRE(shapeBefore != static_cast<float>(vl::LfoShape::custom));
    REQUIRE_FALSE(model.canUndo());

    // What the curve editor does when a quick shape is applied to a lane on a built-in shape.
    hba::dsp::Curve drawn{};
    hba::dsp::addPoint(drawn, {0.0f, 0.4f, 0.0f, hba::dsp::Segment::line});
    hba::dsp::addPoint(drawn, {0.6f, -0.8f, 0.0f, hba::dsp::Segment::smooth});
    model.setCustomLfoCurveSingleStep(0, drawn);
    model.beginJoined(vl::ParamId::lfo1Shape);
    model.set(vl::ParamId::lfo1Shape, static_cast<float>(vl::LfoShape::custom));
    model.end(vl::ParamId::lfo1Shape);
    REQUIRE(model.customLfoCurve(0) == drawn);
    REQUIRE(model.get(vl::ParamId::lfo1Shape) == static_cast<float>(vl::LfoShape::custom));

    model.undo();
    CHECK(model.get(vl::ParamId::lfo1Shape) == shapeBefore);
    CHECK(model.customLfoCurve(0) == curveBefore);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("HBA-2X9 renders a mono host block beyond prepared size", "[plugin][oversized]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    auto layout = proc.getBusesLayout();
    layout.outputBuses.set(0, juce::AudioChannelSet::mono());
    REQUIRE(proc.setBusesLayout(layout));
    proc.prepareToPlay(48000.0, 64);

    juce::AudioBuffer<float> audio(1, 8192);
    audio.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 2048);
    midi.addEvent(juce::MidiMessage::noteOff(1, 60), 7000);
    proc.processBlock(audio, midi);
    CHECK(audio.getMagnitude(2048, 4096) > 0.005f);
}

TEST_CASE("HBA-2X9 imports a normal WAV and restores it from session state", "[plugin][import]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    TempDir tmp;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    REQUIRE(proc.importUserWavFile(writeFloatWav(tmp.dir.getChildFile("Short Pad.wav"), 2, 48000, 4800)));
    CHECK(proc.userWavName() == "Short Pad");
    CHECK(storedUserWavPrefix(proc) == "9600"); // 4,800 mono int16 samples, stored as-is

    // Longer than 16,384 samples: still down-sampled to exactly 16,384 for compact DAW state
    REQUIRE(proc.importUserWavFile(writeFloatWav(tmp.dir.getChildFile("Long.wav"), 1, 44100, 44100 * 3)));
    CHECK(proc.userWavName() == "Long");
    CHECK(storedUserWavPrefix(proc) == "32768");

    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    vl::PluginProcessor restored;
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.userWavName() == "Long");
}

TEST_CASE("HBA-2X9: a dropped WAV switches to its bank inside host gestures, as one undo step", "[plugin][import]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    TempDir tmp;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);
    model.begin(vl::ParamId::osc1Mode);
    model.set(vl::ParamId::osc1Mode, static_cast<float>(vl::OscMode::hyperSaw));
    model.end(vl::ParamId::osc1Mode);
    model.begin(vl::ParamId::osc1Wave);
    model.set(vl::ParamId::osc1Wave, 3.0f);
    model.end(vl::ParamId::osc1Wave);
    proc.history = {};

    GestureCounter gestures;
    proc.addListener(&gestures);
    REQUIRE(model.importUserWav(writeFloatWav(tmp.dir.getChildFile("Pad.wav"), 1, 48000, 4800)));
    proc.removeListener(&gestures);
    CHECK(model.get(vl::ParamId::osc1Wave) == Catch::Approx(16.0f));
    CHECK(model.get(vl::ParamId::osc1Mode) == Catch::Approx(static_cast<float>(vl::OscMode::wavetable)));
    for (const char* id : {"osc1Wave", "osc1Mode"}) {
        INFO(id);
        const int index = proc.state.getParameter(id)->getParameterIndex();
        CHECK(gestures.begun[index] == 1);
        CHECK(gestures.ended[index] == 1);
    }

    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(vl::ParamId::osc1Wave) == Catch::Approx(3.0f));
    CHECK(model.get(vl::ParamId::osc1Mode) == Catch::Approx(static_cast<float>(vl::OscMode::hyperSaw)));
    CHECK_FALSE(model.canUndo());

    // Another WAV on the User WAV bank already changes no parameter: no step that would undo nothing.
    model.redo();
    REQUIRE(model.importUserWav(writeFloatWav(tmp.dir.getChildFile("Pad 2.wav"), 1, 48000, 4800)));
    CHECK(proc.userWavName() == "Pad 2");
    model.undo();
    CHECK_FALSE(model.canUndo());
    CHECK(model.get(vl::ParamId::osc1Wave) == Catch::Approx(3.0f));
}

TEST_CASE("HBA-2X9's library prints each preset as it plays", "[plugin][presets][truth]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    vl::PluginModel model(proc);
    const auto& all = proc.presets.all();
    REQUIRE(all.size() >= 72);
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto& preset = all[i];
        INFO(preset.name);
        std::uint64_t key = 0;
        std::function<std::array<float, 24>()> job;
        REQUIRE(model.presetPrint(static_cast<int>(i), key, job));

        vl::Engine engine;
        engine.prepare(48000.0, 256, 1);
        engine.setModMatrix(preset.modMatrix);
        engine.setCustomLfoCurves(preset.curves);
        engine.setPlayMode(static_cast<vl::PlayMode>(preset.params.choice(vl::ParamId::playMode)));
        engine.noteOn(45, 0.88f);
        vl::Transport transport{};
        transport.bpm = 128.0;
        transport.playing = true;
        std::vector<float> left(14400), right(14400);
        for (std::size_t at = 0; at < left.size(); at += 256) {
            const int n = static_cast<int>(std::min<std::size_t>(256, left.size() - at));
            engine.process(preset.params, transport, left.data() + at, right.data() + at, n);
            transport.ppq += transport.bpm / 60.0 / 48000.0 * n;
        }
        const auto played = hba::kit::measurePrint(left, right, 48000.0), printed = job();
        float apart = 0.0f;
        for (std::size_t band = 0; band < played.size(); ++band)
            apart = std::max(apart, std::abs(played[band] - printed[band]));
        CHECK(apart < 0.01f);
    }

    // A preset saved again with another route or LFO shape is drawn again.
    vl::Preset preset = all[0];
    std::uint64_t before = 0, routed = 0, shaped = 0;
    std::function<std::array<float, 24>()> job;
    vl::ui::printPreset(preset, before, job);
    preset.modMatrix[31] = {vl::ModSource::velocity, vl::ModDest::drive, 0.5f};
    vl::ui::printPreset(preset, routed, job);
    CHECK(routed != before);
    preset.curves[1] = hba::dsp::Curve{};
    vl::ui::printPreset(preset, shaped, job);
    CHECK(shaped != routed);
}

TEST_CASE("HBA-2X9 saves no preset under an empty name and keeps the current one", "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    const auto name = proc.presets.currentName();
    const auto count = proc.presets.all().size();
    CHECK(proc.presets.save("   ").status == hba::host::PresetSaveStatus::emptyName);
    CHECK(proc.presets.currentName() == name);
    CHECK(proc.presets.all().size() == count);
}

TEST_CASE("HBA-2X9 rejects WAV headers with absurd sample rates", "[plugin][import]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    TempDir tmp;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    // RF64 claiming 3e9 8-bit frames at 1 GHz: 8 s at that rate is a >INT_MAX frame count, which must be rejected
    // by the rate check instead of being truncated to size the int buffer and then walked in full by the downmix
    RawWav huge;
    huge.sampleRate = 1'000'000'000u;
    huge.bitsPerSample = 8;
    huge.rf64DataBytes = 3'000'000'000;
    CHECK_FALSE(proc.importUserWavFile(writeRawWav(tmp.dir.getChildFile("huge.wav"), huge)));

    for (const std::uint32_t rate : {0u, 1000u, 7999u, 384001u, 1'000'000'000u, 0xFFFFFFFFu}) {
        INFO("sampleRate=" << rate);
        RawWav w;
        w.sampleRate = rate;
        CHECK_FALSE(
            proc.importUserWavFile(writeRawWav(tmp.dir.getChildFile("rate-" + juce::String(rate) + ".wav"), w)));
    }
    CHECK(proc.userWavName().empty());
    CHECK_FALSE(proc.state.state.hasProperty("HBA2X9UserWav"));

    for (const std::uint32_t rate : {8000u, 384000u}) {
        INFO("sampleRate=" << rate);
        RawWav w;
        w.sampleRate = rate;
        CHECK(proc.importUserWavFile(writeRawWav(tmp.dir.getChildFile("ok-" + juce::String(rate) + ".wav"), w)));
    }

    // A sane rate with an RF64 length far beyond the payload is capped at 8 s instead of trusted
    RawWav longClaim;
    longClaim.rf64DataBytes = 3'000'000'000;
    REQUIRE(proc.importUserWavFile(writeRawWav(tmp.dir.getChildFile("Long Claim.wav"), longClaim)));
    CHECK(proc.userWavName() == "Long Claim");
    CHECK(storedUserWavPrefix(proc) == "32768");
}

TEST_CASE("HBA-2X9 rejects WAV files with more channels than the studio's loader reads", "[plugin][import]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    TempDir tmp;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    for (const std::uint16_t channels : {std::uint16_t{65}, std::uint16_t{1024}}) {
        INFO("channels=" << channels);
        RawWav w;
        w.numChannels = channels;
        CHECK_FALSE(
            proc.importUserWavFile(writeRawWav(tmp.dir.getChildFile("ch-" + juce::String(channels) + ".wav"), w)));
    }
    CHECK(proc.userWavName().empty());

    for (const std::uint16_t channels : {std::uint16_t{8}, std::uint16_t{64}}) {
        RawWav w;
        w.numChannels = channels;
        const auto name = "Wide " + juce::String(channels);
        CHECK(proc.importUserWavFile(writeRawWav(tmp.dir.getChildFile(name + ".wav"), w)));
        CHECK(proc.userWavName() == name.toStdString());
    }
}

TEST_CASE("HBA-2X9 scrubs NaN and Inf from imported float WAVs", "[plugin][import]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    TempDir tmp;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(proc.importUserWavFile(writeFloatWav(tmp.dir.getChildFile("Poison.wav"), 1, 48000, 4800, true)));

    // Under 16,384 samples the PCM is stored as-is: the 0.5-amplitude sine survives and no Inf has been
    // clamped into a full-scale spike
    juce::MemoryBlock pcm;
    REQUIRE(pcm.fromBase64Encoding(proc.state.state.getProperty("HBA2X9UserWav").toString()));
    REQUIRE(pcm.getSize() == 4800u * sizeof(std::int16_t));
    const auto* q = static_cast<const std::int16_t*>(pcm.getData());
    int storedPeak = 0;
    for (std::size_t i = 0; i < 4800u; ++i)
        storedPeak = std::max(storedPeak, std::abs(static_cast<int>(q[i])));
    CHECK(storedPeak > 8000);
    CHECK(storedPeak <= 16384);

    // Import selects the User WAV bank in wavetable mode, so this note plays straight from the imported table
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.9f), 0);
    bool finite = true;
    float peak = 0.0f;
    for (int blk = 0; blk < 32; ++blk) {
        audio.clear();
        proc.processBlock(audio, midi);
        midi.clear();
        peak = std::max(peak, peakAndFinite(audio, finite));
    }
    CHECK(finite);
    CHECK(peak > 0.005f);
}

TEST_CASE("HBA-2X9 ignores user WAV state with a forged length prefix", "[plugin][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // JUCE allocates whatever byte count precedes the '.', so none of these may reach the decoder
    for (const char* forged :
         {"-1.AAAA", "2000000000.AAAA", "99999999999.AAAA", "32770.AAAA", "30.AAAA", "x1.AAAA", "AAAA", ".AAAA"}) {
        INFO("forged=" << forged);
        vl::PluginProcessor source;
        source.state.state.setProperty("HBA2X9UserWav", juce::String(forged), nullptr);
        source.state.state.setProperty("HBA2X9UserWavName", "Forged", nullptr);
        juce::MemoryBlock blob;
        source.getStateInformation(blob);

        vl::PluginProcessor restored;
        restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        CHECK(restored.userWavName().empty());
    }
}

TEST_CASE("HBA-2X9 About page draws the current logo", "[plugin][brand]") {
    juce::ScopedJuceInitialiser_GUI gui;
    hba::host::StudioAboutPage page(vl::aboutConfig());
    page.setSize(1280, 800);
    const juce::Image shot = page.createComponentSnapshot(page.getLocalBounds(), true, 1.0f);
    // Set VL_ABOUT_PNG to a path to look at the page.
    if (const auto path = juce::SystemStats::getEnvironmentVariable("VL_ABOUT_PNG", {}); path.isNotEmpty()) {
        juce::FileOutputStream out{juce::File(path)};
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream(shot, out);
    }
    // The logo is ink on the editor's black: count the near-white pixels below the studio's masthead
    // (which keeps the studio's own coloured mark).
    int ink = 0, coloured = 0;
    for (int y = 64; y < shot.getHeight(); y += 2) {
        for (int x = 0; x < shot.getWidth(); x += 2) {
            const juce::Colour c = shot.getPixelAt(x, y);
            if (c.getBrightness() > 0.85f)
                ++ink;
            if (c.getSaturation() > 0.45f && c.getBrightness() > 0.4f)
                ++coloured; // the old logo's cyan, amber and coral
        }
    }
    CHECK(ink > 400);
    CHECK(coloured == 0);
}

TEST_CASE("HBA-2X9 keeps sixteen matrix slots and loads eight-slot sessions", "[plugin][state]") {
    juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);
    const vl::ModSlot last{vl::ModSource::macro2, vl::ModDest::reverbMix, -0.4f};
    model.beginMatrixEdit();
    model.setModSlot(vl::kModSlotCount - 1, last);
    model.set(vl::ParamId::macro2, 0.6f);
    model.endMatrixEdit();

    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    vl::PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    const auto back = restored.modMatrix()[static_cast<std::size_t>(vl::kModSlotCount - 1)];
    CHECK(back.source == last.source);
    CHECK(back.dest == last.dest);
    CHECK(back.amount == Catch::Approx(last.amount).margin(0.001f));
    CHECK(restored.currentParams()[vl::ParamId::macro2] == Catch::Approx(0.6f).margin(0.001f));

    // A session saved when the matrix had eight slots: the first eight come back, the rest are off.
    const auto xml = juce::AudioProcessor::getXmlFromBinary(blob.getData(), static_cast<int>(blob.getSize()));
    REQUIRE(xml != nullptr);
    auto tree = juce::ValueTree::fromXml(*xml);
    juce::String eight;
    for (int i = 0; i < 8; ++i)
        eight << (i > 0 ? ";" : "") << (i == 0 ? "8,0,0.5000" : "0,0,0.0000");
    REQUIRE(tree.hasProperty("HBA2X9Matrix"));
    tree.setProperty("HBA2X9Matrix", eight, nullptr);
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), old);
    // Loaded into the processor that already has slot 16 in use, so clearing the rest is what is tested.
    REQUIRE(restored.modMatrix()[static_cast<std::size_t>(vl::kModSlotCount - 1)].source == vl::ModSource::macro2);
    restored.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
    CHECK(restored.modMatrix()[0].source == vl::ModSource::lfo1);
    CHECK(restored.modMatrix()[0].amount == Catch::Approx(0.5f).margin(0.001f));
    for (int i = 1; i < vl::kModSlotCount; ++i)
        CHECK(restored.modMatrix()[static_cast<std::size_t>(i)].source == vl::ModSource::off);
}

TEST_CASE("HBA-2X9 host parameters read typed values and factory presets carry named macros", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    // A host's own value entry goes through the parameter: it reads what the editor shows.
    auto* cutoff = proc.state.getParameter("cutoff1");
    REQUIRE(cutoff != nullptr);
    CHECK(cutoff->convertFrom0to1(cutoff->getValueForText("2.4k")) == Catch::Approx(2400.0f).margin(1.0f));
    auto* decay = proc.state.getParameter("ampDecay");
    CHECK(decay->convertFrom0to1(decay->getValueForText("350 ms")) == Catch::Approx(0.35f).margin(0.001f));

    // An LFO's rate: two figures below 1 Hz, always in Hz (its note value is its Length); each form reads back
    // through the host to the value that shows the same text.
    auto* rate = proc.state.getParameter("lfo1Rate");
    auto* mode = proc.state.getParameter("lfo1Mode");
    REQUIRE(rate != nullptr);
    REQUIRE(mode != nullptr);
    const auto hostText = [](juce::RangedAudioParameter* p, float real) {
        return p->getText(p->convertTo0to1(real), 64).toStdString();
    };
    const auto hostValue = [](juce::RangedAudioParameter* p, const std::string& text) {
        return p->convertFrom0to1(p->getValueForText(juce::String::fromUTF8(text.c_str())));
    };
    CHECK(hostText(rate, 0.05f) == "0.050 Hz");
    CHECK(hostText(rate, 0.85f) == "0.85 Hz");
    for (float hz : {0.05f, 0.0731f, 0.42f, 0.85f, 2.4f, 13.7f, 20.0f}) {
        const auto text = hostText(rate, hz);
        CAPTURE(hz, text);
        CHECK(hostText(rate, hostValue(rate, text)) == text);
    }
    // Sync mode changes nothing about the rate's text: still the free rate, in Hz.
    mode->setValueNotifyingHost(mode->convertTo0to1(static_cast<float>(vl::LfoMode::sync)));
    CHECK(hostText(rate, 2.4f) == "2.40 Hz");
    CHECK(hostText(proc.state.getParameter("lfo2Rate"), 2.4f) == "2.40 Hz");

    // An LFO's speed shows the step it plays, and each step's text reads back to that step.
    auto* speed = proc.state.getParameter("lfo1Speed");
    REQUIRE(speed != nullptr);
    for (std::size_t i = 0; i < hba::dsp::kLaneSpeeds.size(); ++i) {
        const auto label = std::string(hba::dsp::kLaneSpeedLabels[i]);
        CAPTURE(label);
        CHECK(hostText(speed, static_cast<float>(hba::dsp::kLaneSpeeds[i])) == label);
        CHECK(hostText(speed, hostValue(speed, label)) == label);
    }
    CHECK(hostValue(speed, "x2") == Catch::Approx(2.0f).epsilon(1.0e-4));
    // Phase in degrees, swing in percent.
    auto* phase = proc.state.getParameter("lfo2Phase");
    auto* swing = proc.state.getParameter("lfo1Swing");
    REQUIRE(phase != nullptr);
    REQUIRE(swing != nullptr);
    CHECK(hostText(phase, 270.0f) == "270\u00b0");
    CHECK(hostValue(phase, "90\u00b0") == Catch::Approx(90.0f).margin(0.01f));
    CHECK(hostText(swing, 0.5f) == "50%");
    CHECK(hostValue(swing, "66%") == Catch::Approx(0.66f).margin(1.0e-4f));

    // Every factory preset names its eight macros and gives each one a target.
    vl::PluginModel model(proc);
    const auto presets = model.presets();
    int factory = 0;
    for (std::size_t i = 0; i < presets.size(); ++i) {
        if (presets[i].category == "User")
            continue;
        ++factory;
        model.loadPreset(static_cast<int>(i));
        CAPTURE(presets[i].name);
        std::array<int, vl::kMacroCount> targets{};
        for (const auto& slot : proc.modMatrix()) {
            const int k = static_cast<int>(slot.source) - static_cast<int>(vl::ModSource::macro1);
            if (k >= 0 && k < vl::kMacroCount)
                ++targets[static_cast<std::size_t>(k)];
        }
        for (int k = 0; k < vl::kMacroCount; ++k) {
            CHECK_FALSE(model.macroName(k).empty());
            CHECK(targets[static_cast<std::size_t>(k)] > 0);
            CHECK(proc.currentParams()[static_cast<vl::ParamId>(static_cast<int>(vl::ParamId::macro1) + k)] == 0.0f);
        }
    }
    CHECK(factory == 72);
}

TEST_CASE("HBA-2X9's control-less destinations keep their own place in the editor's matrix", "[plugin][matrix]") {
    juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);
    hba::kit::Model& kit = model;
    // Pan and Phaser Hz have no control of their own; each must still be a destination of its own.
    model.setModSlot(0, vl::ModSlot{vl::ModSource::lfo1, vl::ModDest::pan, 0.55f});
    const hba::kit::Route pan = kit.route(0);
    CHECK(kit.destName(pan.dest) == std::string(vl::modDestName(vl::ModDest::pan)));
    // An edit through the kit (Invert, from the matrix or a menu) keeps it on Pan.
    kit.beginMatrixEdit();
    kit.setRoute(0, hba::kit::Route{pan.source, pan.dest, -pan.amount});
    kit.endMatrixEdit();
    CHECK(model.modSlot(0).dest == vl::ModDest::pan);
    CHECK(model.modSlot(0).amount == Catch::Approx(-0.55f));
    // Every destination is listed once.
    const auto dests = kit.destinations();
    CHECK(std::set<int>(dests.begin(), dests.end()).size() == dests.size());
    CHECK(std::count(dests.begin(), dests.end(), pan.dest) == 1);
    for (int d : dests)
        CHECK(kit.reach(d) > 0.0f);
}

TEST_CASE("HBA-2X9: a matrix gesture that changed nothing leaves no undo step", "[plugin][matrix]") {
    juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);
    model.begin(vl::ParamId::cutoff1);
    model.set(vl::ParamId::cutoff1, 3000.0f);
    model.end(vl::ParamId::cutoff1);
    model.beginMatrixEdit();
    model.endMatrixEdit();
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(vl::ParamId::cutoff1) != Catch::Approx(3000.0f));
}

TEST_CASE("HBA-2X9 keeps each route's response map in the session and in undo", "[plugin][state][matrix]") {
    juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);
    // No maps, no maps property: a session without them is saved as before.
    CHECK_FALSE(proc.state.state.hasProperty("HBA2X9MatrixMaps"));

    vl::ModSlot slot{vl::ModSource::macro1, vl::ModDest::cutoff1, 0.8f};
    slot.map = hba::dsp::maps::make(
        {{0.5f, 0.0f, 0.0f, hba::dsp::Segment::line}, {1.0f, 1.0f, 0.4f, hba::dsp::Segment::smooth}});
    model.beginMatrixEdit();
    model.setModSlot(3, slot);
    model.endMatrixEdit();
    CHECK(proc.modMatrix()[3].map == slot.map);

    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    vl::PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.modMatrix()[3] == slot);
    for (std::size_t i = 0; i < restored.modMatrix().size(); ++i) {
        if (i != 3)
            CHECK(restored.modMatrix()[i].map.empty());
    }

    // Undo takes the map back with the route, and redo returns it.
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(proc.modMatrix()[3].map.empty());
    model.redo();
    CHECK(proc.modMatrix()[3].map == slot.map);

    // Straightening the map again removes it from the session; a session saved before maps loads straight.
    slot.map = {};
    model.setModSlot(3, slot);
    CHECK_FALSE(proc.state.state.hasProperty("HBA2X9MatrixMaps"));
    const auto xml = juce::AudioProcessor::getXmlFromBinary(blob.getData(), static_cast<int>(blob.getSize()));
    REQUIRE(xml != nullptr);
    auto tree = juce::ValueTree::fromXml(*xml);
    REQUIRE(tree.hasProperty("HBA2X9MatrixMaps"));
    tree.removeProperty("HBA2X9MatrixMaps", nullptr);
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary(*tree.createXml(), old);
    restored.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
    CHECK(restored.modMatrix()[3].source == vl::ModSource::macro1);
    CHECK(restored.modMatrix()[3].map.empty());
}

namespace {
void setReal(vl::PluginProcessor& proc, const char* key, float value) {
    auto* param = proc.state.getParameter(key);
    REQUIRE(param != nullptr);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

struct TailRun {
    double reported = 0.0;
    double measured = 0.0;
    float held = 0.0f;
};

// Holds a note, lets it go, and renders until a second past the tail the processor reports: `measured` is how
// long after the note-off the output last stood above Engine::kTailFloorDb.
TailRun measureTail(vl::PluginProcessor& proc, int rate, int block) {
    juce::AudioBuffer<float> audio(2, block);
    juce::MidiBuffer midi;
    TailRun run;
    midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.95f), 0);
    for (int i = 0; i < 40; ++i) {
        audio.clear();
        proc.processBlock(audio, midi);
        midi.clear();
        run.held = std::max(run.held, audio.getMagnitude(0, block));
    }
    run.reported = proc.getTailLengthSeconds();
    REQUIRE(std::isfinite(run.reported));
    REQUIRE(run.reported < 120.0);
    const auto floor = static_cast<float>(std::pow(10.0, vl::Engine::kTailFloorDb / 20.0));
    const auto end = static_cast<long long>(std::ceil((run.reported + 1.0) * rate));
    long long last = -1;
    midi.addEvent(juce::MidiMessage::noteOff(1, 48), 0);
    for (long long start = 0; start < end; start += block) {
        audio.clear();
        proc.processBlock(audio, midi);
        midi.clear();
        for (int ch = 0; ch < audio.getNumChannels(); ++ch) {
            const float* p = audio.getReadPointer(ch);
            for (int i = 0; i < block; ++i) {
                if (std::abs(p[i]) > floor)
                    last = std::max(last, start + i);
            }
        }
    }
    run.measured = static_cast<double>(last + 1) / rate;
    return run;
}

void prepareForTail(vl::PluginProcessor& proc, int rate, int block) {
    setReal(proc, "quality", 0.0f);
    proc.setRateAndBufferSizeDetails(rate, block);
    proc.prepareToPlay(rate, block);
}
} // namespace

TEST_CASE("HBA-2X9 rings out inside the tail it reports", "[plugin][tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int rate = 22050, block = 256;

    SECTION("longest release, delay and reverb, loudest output") {
        vl::PluginProcessor proc;
        prepareForTail(proc, rate, block);
        setReal(proc, "ampRelease", 8.0f);
        setReal(proc, "delayMix", 1.0f);
        setReal(proc, "delayTime", 1.0f);
        setReal(proc, "reverbMix", 1.0f);
        setReal(proc, "reverbDecay", 8.0f);
        setReal(proc, "outputGain", 12.0f);
        const TailRun run = measureTail(proc, rate, block);
        INFO("longest settings: rang " << run.measured << " s after the note-off, reported " << run.reported
                                       << " s; Engine::tailSeconds must cover the release, delay and reverb");
        REQUIRE(run.held > 0.01f);
        CHECK(run.measured > 1.0);
        CHECK(run.measured <= run.reported);
    }

    SECTION("defaults") {
        vl::PluginProcessor proc;
        prepareForTail(proc, rate, block);
        const TailRun run = measureTail(proc, rate, block);
        INFO("defaults: rang " << run.measured << " s after the note-off, reported " << run.reported
                               << " s; Engine::tailSeconds must cover the release, delay and reverb");
        REQUIRE(run.held > 0.01f);
        CHECK(run.measured <= run.reported);
    }
}

TEST_CASE("HBA-2X9's reported tail covers the longest release a route can reach", "[plugin][tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    setReal(proc, "ampRelease", 0.1f);
    vl::ModMatrix matrix = vl::defaultModMatrix();
    for (auto& slot : matrix)
        slot = {};
    proc.setModMatrix(matrix);
    const double unrouted = proc.getTailLengthSeconds();
    const double release = static_cast<double>(proc.currentParams()[vl::ParamId::ampRelease]);

    // A macro only lengthens Release with a positive amount; at full depth by four octaves, sixteen times.
    matrix[0] = vl::ModSlot{vl::ModSource::macro1, vl::ModDest::ampRelease, -1.0f};
    proc.setModMatrix(matrix);
    CHECK(proc.getTailLengthSeconds() == Catch::Approx(unrouted));
    matrix[0].amount = 1.0f;
    proc.setModMatrix(matrix);
    // A voice is free 100 dB down a release whose time is 60 dB.
    INFO("Engine::tailSeconds must read the routes to Amp Release at their highest");
    CHECK(proc.getTailLengthSeconds() - unrouted == Catch::Approx(15.0 * release * 100.0 / 60.0).epsilon(1e-6));
}

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto keyOf = [](const auto& p) { return p.category + "/" + p.name; };
    vl::PluginProcessor shipping;
    const auto& shipped = shipping.presets.all();
    for (const auto& renamed : vl::kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.is; }));
        CHECK(std::ranges::none_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.was; }));
    }
    for (const auto& renamed : vl::kRenamedPresets) {
        INFO(renamed.was);
        juce::MemoryBlock saved;
        {
            vl::PluginProcessor saving;
            saving.presets.setCurrentName(std::string(renamed.was));
            saving.getStateInformation(saved);
        }
        vl::PluginProcessor restored;
        restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(restored.presets.currentName() == renamed.is);
        const auto found = std::ranges::find_if(shipped, [&](const auto& p) { return p.name == renamed.is; });
        REQUIRE(found != shipped.end());
        const std::string was = found->category + "/" + std::string(renamed.was);
        CHECK(std::ranges::any_of(vl::kRenamedFavourites,
                                  [&](const auto& r) { return r.was == was && r.is == keyOf(*found); }));

        // Saved before programs were kept, and edited, the session is on the program the preset's new name has: the
        // host setting that program again keeps the edit.
        const auto cutoff = vl::ParamId::cutoff1;
        juce::MemoryBlock edited;
        {
            vl::PluginProcessor saving;
            saving.prepareToPlay(48000.0, 256);
            {
                vl::PluginModel model(saving);
                model.begin(cutoff);
                model.set(cutoff, 4321.0f);
                model.end(cutoff);
            }
            saving.presets.setCurrentName(std::string(renamed.was));
            saving.getStateInformation(edited);
        }
        auto xml = juce::AudioProcessor::getXmlFromBinary(edited.getData(), static_cast<int>(edited.getSize()));
        REQUIRE(xml != nullptr);
        xml->removeAttribute("hostProgram");
        juce::MemoryBlock earlier;
        juce::AudioProcessor::copyXmlToBinary(*xml, earlier);
        vl::PluginProcessor older;
        older.prepareToPlay(48000.0, 256);
        older.setStateInformation(earlier.getData(), static_cast<int>(earlier.getSize()));
        int program = 0;
        while (program < older.getNumPrograms() && older.getProgramName(program).toStdString() != renamed.is)
            ++program;
        REQUIRE(program < older.getNumPrograms());
        older.setCurrentProgram(program);
        CHECK(older.getCurrentProgram() == program);
        CHECK(older.presets.currentName() == renamed.is);
        CHECK(older.currentParams()[cutoff] == Catch::Approx(4321.0f).margin(10.0f));
    }
}

TEST_CASE("HBA-2X9's factory presets are the host's programs, picked as the library picks them", "[plugin][programs]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto cutoff = vl::ParamId::cutoff1;
    const auto factoryCutoff = [](const vl::PluginProcessor& p, int index) {
        REQUIRE(index < static_cast<int>(p.presets.all().size()));
        const auto& params = p.presets.all()[static_cast<std::size_t>(index)].params;
        return params[vl::ParamId::cutoff1];
    };

    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    const auto& entries = proc.presets.all();
    const int count = static_cast<int>(hba::product::programs.size());
    REQUIRE(count == 72);
    REQUIRE(proc.getNumPrograms() == count);
    REQUIRE(static_cast<int>(entries.size()) >= count);
    for (int i = 0; i < count; ++i) {
        INFO("program " << i);
        CHECK(proc.getProgramName(i).toStdString() == entries[static_cast<std::size_t>(i)].name);
    }
    CHECK(proc.getProgramName(count).isEmpty());

    // Set and get: the factory preset is loaded and the host reads back what it set.
    const int pick = proc.getCurrentProgram() == 5 ? 6 : 5;
    proc.setCurrentProgram(pick);
    CHECK(proc.getCurrentProgram() == pick);
    CHECK(proc.presets.currentName() == entries[static_cast<std::size_t>(pick)].name);
    CHECK(proc.currentParams()[cutoff] == Catch::Approx(factoryCutoff(proc, pick)).margin(1.0f));

    // A factory preset loaded in the library is the host's program too, and the host is told; one of the player's
    // presets leaves it where it was.
    ProgramCounter counter;
    proc.addListener(&counter);
    proc.presets.load(9);
    CHECK(proc.getCurrentProgram() == 9);
    CHECK(counter.changed == 1);
    proc.presets.setCurrentName("Mine");
    CHECK(proc.getCurrentProgram() == 9);
    CHECK(counter.changed == 1);
    proc.removeListener(&counter);

    // With the editor closed a pick is not on the undo list (the editor's model records the steps).
    {
        vl::PluginModel model(proc);
        REQUIRE_FALSE(model.canUndo());
        proc.setCurrentProgram(11);
        CHECK_FALSE(model.canUndo());
    }

    // A session saved on a program and edited after comes back on that program, with its edit kept when the host
    // sets the program again.
    proc.setCurrentProgram(12);
    {
        vl::PluginModel model(proc);
        model.begin(cutoff);
        model.set(cutoff, 4321.0f);
        model.end(cutoff);
    }
    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    {
        vl::PluginProcessor restored;
        restored.prepareToPlay(48000.0, 256);
        restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        CHECK(restored.getCurrentProgram() == 12);
        restored.setCurrentProgram(12);
        CHECK(restored.currentParams()[cutoff] == Catch::Approx(4321.0f).margin(10.0f));
        restored.setCurrentProgram(13);
        CHECK(restored.presets.currentName() == entries[13].name);
    }
    // So does one saved before programs were kept: its preset's name says which.
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary(blob.getData(), static_cast<int>(blob.getSize()));
        REQUIRE(xml != nullptr);
        REQUIRE(xml->hasAttribute("hostProgram"));
        xml->removeAttribute("hostProgram");
        juce::MemoryBlock earlier;
        juce::AudioProcessor::copyXmlToBinary(*xml, earlier);
        vl::PluginProcessor restored;
        restored.prepareToPlay(48000.0, 256);
        restored.setStateInformation(earlier.getData(), static_cast<int>(earlier.getSize()));
        restored.setCurrentProgram(12);
        CHECK(restored.getCurrentProgram() == 12);
        CHECK(restored.currentParams()[cutoff] == Catch::Approx(4321.0f).margin(10.0f));
    }

    // With the editor open a pick is one undo step on the slot being edited, and Undo takes the program back too.
    {
        vl::PluginProcessor edited;
        edited.prepareToPlay(48000.0, 256);
        vl::PluginModel model(edited);
        const hba::host::ProgramRoute route(edited.programs, [&model](int index) { model.loadPreset(index); });
        edited.setCurrentProgram(3);
        edited.setCurrentProgram(20);
        CHECK(edited.getCurrentProgram() == 20);
        CHECK(edited.currentParams()[cutoff] == Catch::Approx(factoryCutoff(edited, 20)).margin(1.0f));
        model.undo();
        CHECK(edited.getCurrentProgram() == 3);
        CHECK(edited.currentParams()[cutoff] == Catch::Approx(factoryCutoff(edited, 3)).margin(1.0f));
        model.redo();
        CHECK(edited.getCurrentProgram() == 20);

        // A and B each keep their own: the program follows the slot shown.
        model.toggleAB();
        edited.setCurrentProgram(30);
        CHECK(edited.getCurrentProgram() == 30);
        model.toggleAB();
        CHECK(edited.getCurrentProgram() == 20);
    }
}

TEST_CASE("HBA-2X9 bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // One plain saw, driven hard, with nothing after it that moves: what is off its harmonics is folding.
    hba::host::BounceSetup setup;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        setParameter(p, "osc1Mode", static_cast<float>(vl::OscMode::classicVa));
        setParameter(p, "oscBalance", -1.0f);
        for (const auto* id : {"subLevel", "noiseLevel", "lfo1Amt", "filtEnvAmt", "keyTrack", "res1", "res2",
                               "phaserMix", "chorusMix", "delayMix", "reverbMix"})
            setParameter(p, id, 0.0f);
        setParameter(p, "cutoff1", 20000.0f);
        setParameter(p, "cutoff2", 20000.0f);
        setParameter(p, "drive", 1.0f);
    };
    const double f0 = 440.0 * std::pow(2.0, (setup.note - 69) / 12.0);
    const auto found =
        hba::host::compareRenderQuality([] { return std::make_unique<vl::PluginProcessor>(); }, setup, 2, f0);
    INFO("folded partials: live 1x " << found.liveFoldDb << " dB, bounced 4x " << found.bounceFoldDb << " dB");
    CHECK(found.finite);
    CHECK(found.liveUntouched);
    CHECK(found.asLiveBouncesLive);
    CHECK(found.bounceIsThatStep);
    CHECK(found.switchesBack);
    CHECK(found.bounceFoldDb < found.liveFoldDb - 10.0);

    const auto session =
        hba::host::checkRenderQualitySession([] { return std::make_unique<vl::PluginProcessor>(); }, 2);
    CHECK(session.restored == 2);
    CHECK(session.oldSession == hba::core::kRenderAsLive);
}

namespace {

// Poly 16 with no glide, Osc 1 alone as a sine (Classic VA's Tri->Sine at its sine end) and nothing after it that
// moves, and pressure routed to each voice's level alone: each held note is one partial, and its level says what
// pressed it.
void mpeProbePatch(vl::PluginProcessor& proc) {
    for (auto* parameter : proc.getParameters())
        parameter->setValueNotifyingHost(parameter->getDefaultValue());
    setReal(proc, "playMode", static_cast<float>(vl::PlayMode::poly16));
    setReal(proc, "glide", 0.0f);
    setReal(proc, "osc1Mode", static_cast<float>(vl::OscMode::classicVa));
    setReal(proc, "osc1Wave", 2.0f);
    setReal(proc, "wtMorph", 1.0f);
    setReal(proc, "oscBalance", -1.0f);
    for (const auto* key : {"subLevel", "noiseLevel", "lfo1Amt", "lfo2Amt", "filtEnvAmt", "keyTrack", "res1", "res2",
                            "phaserMix", "chorusMix", "delayMix", "reverbMix"})
        setReal(proc, key, 0.0f);
    setReal(proc, "filt1Type", static_cast<float>(vl::Filt1Type::lp12));
    setReal(proc, "cutoff1", 18000.0f);
    setReal(proc, "cutoff2", 18000.0f);
    setReal(proc, "filt2Type", static_cast<float>(vl::Filt2Type::bypass));
    setReal(proc, "satType", static_cast<float>(vl::SatType::off));
    setReal(proc, "monoSubHz", 20.0f);
    setReal(proc, "ampAttack", 0.002f);
    setReal(proc, "ampSustain", 1.0f);
    vl::ModMatrix matrix{};
    matrix[0] = vl::ModSlot{vl::ModSource::aftertouch, vl::ModDest::level, -0.5f}; // full pressure: -12 dB
    proc.setModMatrix(matrix);
}

// `frames` samples through the processor with `events` at the start; the left channel.
std::vector<float> play(vl::PluginProcessor& proc, std::initializer_list<juce::MidiMessage> events, int frames) {
    std::vector<float> out;
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    for (const auto& event : events)
        midi.addEvent(event, 0);
    for (int at = 0; at < frames; at += 256) {
        audio.clear();
        proc.processBlock(audio, midi);
        midi.clear();
        out.insert(out.end(), audio.getReadPointer(0), audio.getReadPointer(0) + 256);
    }
    return out;
}

std::vector<float> lastOf(const std::vector<float>& x, std::size_t n) {
    return {x.end() - static_cast<std::ptrdiff_t>(n), x.end()};
}

double hzOfNote(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

// The Hann-windowed level of `x` at `hz`, in dB.
double levelDbAt(const std::vector<float>& x, double hz) {
    std::complex<double> sum = 0.0, turn = 1.0;
    const std::complex<double> step = std::polar(1.0, -2.0 * juce::MathConstants<double>::pi * hz / 48000.0);
    const double n = static_cast<double>(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double window = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * static_cast<double>(i) / n);
        sum += static_cast<double>(x[i]) * window * turn;
        turn *= step;
    }
    return 20.0 * std::log10(std::max(2.0 * std::abs(sum) / n, 1.0e-12));
}

// The frequency of the strongest partial between lo and hi: a 1 Hz scan, then a golden-section search.
double peakHzIn(const std::vector<float>& x, double lo, double hi) {
    double best = lo, bestDb = -1.0e9;
    for (double f = lo; f <= hi; f += 1.0) {
        if (const double db = levelDbAt(x, f); db > bestDb) {
            bestDb = db;
            best = f;
        }
    }
    double a = best - 1.0, b = best + 1.0;
    const double g = 0.5 * (std::sqrt(5.0) - 1.0);
    for (int it = 0; it < 30; ++it) {
        const double c = b - g * (b - a), d = a + g * (b - a);
        if (levelDbAt(x, c) > levelDbAt(x, d))
            b = d;
        else
            a = c;
    }
    return 0.5 * (a + b);
}

} // namespace

TEST_CASE("HBA-2X9 plays an MPE controller: each member channel's note bends and is pressed on its own",
          "[plugin][mpe]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    using M = juce::MidiMessage;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    mpeProbePatch(proc);
    proc.mpe.set(true);
    constexpr int kLow = 48, kHigh = 64;
    play(proc, {M::noteOn(2, kLow, 0.9f), M::noteOn(3, kHigh, 0.9f)}, 12032);
    const auto before = play(proc, {}, 8192);

    // Channel 2's wheel a twenty-fourth of the way up (2 st of MPE's 48), channel 3 pressed all the way.
    play(proc, {M::pitchWheel(2, 8192 + 341), M::channelPressureChange(3, 127)}, 12032);
    const auto after = play(proc, {}, 8192);
    const double bent = kLow + 48.0 * 341.0 / 8191.0;
    CHECK(peakHzIn(before, 100.0, 200.0) == Catch::Approx(hzOfNote(kLow)).epsilon(2.0e-3));
    CHECK(peakHzIn(after, 100.0, 200.0) == Catch::Approx(hzOfNote(bent)).epsilon(2.0e-3));
    CHECK(peakHzIn(after, 280.0, 380.0) == Catch::Approx(hzOfNote(kHigh)).epsilon(2.0e-3));
    CHECK(levelDbAt(after, hzOfNote(bent)) - levelDbAt(before, hzOfNote(kLow)) == Catch::Approx(0.0).margin(0.3));
    CHECK(levelDbAt(after, hzOfNote(kHigh)) - levelDbAt(before, hzOfNote(kHigh)) == Catch::Approx(-12.0).margin(0.3));

    // RPN 0 on a member channel sets every member channel's range: at 12 st the same wheel bends a quarter as far.
    play(proc,
         {M::controllerEvent(2, 101, 0), M::controllerEvent(2, 100, 0), M::controllerEvent(2, 6, 12),
          M::pitchWheel(2, 8192 + 341)},
         12032);
    CHECK(peakHzIn(play(proc, {}, 8192), 100.0, 200.0) ==
          Catch::Approx(hzOfNote(kLow + 12.0 * 341.0 / 8191.0)).epsilon(2.0e-3));

    // A note-off on another channel leaves the note playing; on its own channel it lets it go.
    play(proc, {M::noteOff(2, kHigh)}, 4864);
    CHECK(levelDbAt(play(proc, {}, 8192), hzOfNote(kHigh)) ==
          Catch::Approx(levelDbAt(after, hzOfNote(kHigh))).margin(0.3));
    play(proc, {M::noteOff(3, kHigh)}, 48128);
    CHECK(levelDbAt(play(proc, {}, 8192), hzOfNote(kHigh)) < levelDbAt(after, hzOfNote(kHigh)) - 40.0);
}

TEST_CASE("HBA-2X9 without MPE plays every channel as one, as it always did", "[plugin][mpe]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    using M = juce::MidiMessage;
    // Two notes, then the wheel, pressure (channel and polyphonic), slide and the mod wheel, on the channels given.
    const auto render = [](bool probe, bool mpe, int a, int b) {
        vl::PluginProcessor proc;
        proc.prepareToPlay(48000.0, 256);
        if (probe)
            mpeProbePatch(proc);
        proc.mpe.set(mpe);
        auto out = play(proc, {M::noteOn(a, 48, 0.9f), M::noteOn(b, 64, 0.9f)}, 12032);
        const auto moved =
            play(proc,
                 {M::pitchWheel(a, 8192 + 4095), M::channelPressureChange(b, 127), M::aftertouchChange(b, 64, 100),
                  M::controllerEvent(a, 74, 100), M::controllerEvent(a, 1, 90)},
                 24064);
        out.insert(out.end(), moved.begin(), moved.end());
        return out;
    };
    // Off, as a new instance and every session saved before MPE is: channels 2 and 3 play exactly as channel 1 does.
    const auto split = render(true, false, 2, 3);
    CHECK(split == render(true, false, 1, 1));
    // The wheel bends both notes by its own range (BEND's 2 st, half way up: 1 st) and the last pressure, the
    // polyphonic 100, presses both.
    const auto before = std::vector<float>(split.begin() + 3840, split.begin() + 12032);
    const auto after = lastOf(split, 8192);
    const double st = 2.0 * 4095.0 / 8191.0;
    const double pressedDb = -12.0 * 100.0 / 127.0;
    CHECK(peakHzIn(after, 100.0, 200.0) == Catch::Approx(hzOfNote(48.0 + st)).epsilon(2.0e-3));
    CHECK(peakHzIn(after, 280.0, 380.0) == Catch::Approx(hzOfNote(64.0 + st)).epsilon(2.0e-3));
    CHECK(levelDbAt(after, hzOfNote(48.0 + st)) - levelDbAt(before, hzOfNote(48.0)) ==
          Catch::Approx(pressedDb).margin(0.3));
    CHECK(levelDbAt(after, hzOfNote(64.0 + st)) - levelDbAt(before, hzOfNote(64.0)) ==
          Catch::Approx(pressedDb).margin(0.3));
    // On, a controller that plays on channel 1 alone sounds exactly as it does with MPE off, on the first preset too.
    CHECK(render(true, true, 1, 1) == render(true, false, 1, 1));
    CHECK(render(false, true, 1, 1) == render(false, false, 1, 1));
}

TEST_CASE("HBA-2X9 keeps MPE in the session; presets, A/B and Undo leave it, and older sessions play without it",
          "[plugin][mpe][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);
    CHECK_FALSE(proc.mpe.on());
    juce::MemoryBlock older; // a session as every one saved before MPE: no MPE in it
    proc.getStateInformation(older);

    proc.mpe.set(true);
    model.begin(vl::ParamId::cutoff1);
    model.set(vl::ParamId::cutoff1, 900.0f);
    model.end(vl::ParamId::cutoff1);
    model.undo();
    model.loadPreset(0);
    model.toggleAB();
    model.toggleAB();
    CHECK(proc.mpe.on());

    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    vl::PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.mpe.on());
    restored.setStateInformation(older.getData(), static_cast<int>(older.getSize()));
    CHECK_FALSE(restored.mpe.on());
}

TEST_CASE("HBA-2X9 with MPE: a member channel's pedal, All Notes Off and polyphonic pressure reach its own notes alone",
          "[plugin][mpe]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    using M = juce::MidiMessage;
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    mpeProbePatch(proc);
    proc.mpe.set(true);
    constexpr int kLow = 48, kMid = 57, kHigh = 64; // on member channel 2, the master channel 1, member channel 3
    const auto level = [](const std::vector<float>& x, int note) { return levelDbAt(x, hzOfNote(note)); };
    play(proc, {M::noteOn(2, kLow, 0.9f), M::noteOn(1, kMid, 0.9f), M::noteOn(3, kHigh, 0.9f)}, 12032);
    const auto held = play(proc, {}, 8192);

    // Polyphonic pressure on channel 3 presses its note alone.
    play(proc, {M::aftertouchChange(3, kHigh, 127)}, 12032);
    const auto pressed = play(proc, {}, 8192);
    CHECK(level(pressed, kHigh) - level(held, kHigh) == Catch::Approx(-12.0).margin(0.3));
    CHECK(level(pressed, kMid) == Catch::Approx(level(held, kMid)).margin(0.3));
    CHECK(level(pressed, kLow) == Catch::Approx(level(held, kLow)).margin(0.3));

    // Channel 2's pedal holds channel 2's note alone: channel 1's lets go.
    play(proc, {M::controllerEvent(2, 64, 127), M::noteOff(2, kLow), M::noteOff(1, kMid)}, 48128);
    const auto pedalled = play(proc, {}, 8192);
    CHECK(level(pedalled, kLow) == Catch::Approx(level(held, kLow)).margin(0.3));
    CHECK(level(pedalled, kMid) < level(held, kMid) - 40.0);
    // Channel 1's pedal holds every note, and still holds channel 2's once channel 2's own is up.
    play(proc, {M::controllerEvent(1, 64, 127), M::noteOff(3, kHigh), M::controllerEvent(2, 64, 0)}, 12032);
    const auto masterPedal = play(proc, {}, 8192);
    CHECK(level(masterPedal, kHigh) == Catch::Approx(level(pressed, kHigh)).margin(0.3));
    CHECK(level(masterPedal, kLow) == Catch::Approx(level(held, kLow)).margin(0.3));
    play(proc, {M::controllerEvent(1, 64, 0)}, 48128);
    const auto letGo = play(proc, {}, 8192);
    CHECK(level(letGo, kLow) < level(held, kLow) - 40.0);
    CHECK(level(letGo, kHigh) < level(pressed, kHigh) - 40.0);

    // All Notes Off and All Sound Off on a member channel let its notes go alone; on channel 1, every note.
    play(proc, {M::noteOn(2, kLow, 0.9f), M::noteOn(1, kMid, 0.9f), M::noteOn(3, kHigh, 0.9f)}, 12032);
    const auto again = play(proc, {}, 8192);
    play(proc, {M::allNotesOff(3), M::allSoundOff(2)}, 48128);
    const auto cleared = play(proc, {}, 8192);
    CHECK(level(cleared, kMid) == Catch::Approx(level(again, kMid)).margin(0.3));
    CHECK(level(cleared, kLow) < level(again, kLow) - 40.0);
    CHECK(level(cleared, kHigh) < level(again, kHigh) - 40.0);
    play(proc, {M::noteOn(2, kLow, 0.9f), M::allNotesOff(1)}, 48128);
    const auto silent = play(proc, {}, 8192);
    CHECK(level(silent, kMid) < level(again, kMid) - 40.0);
    CHECK(level(silent, kLow) < level(again, kLow) - 40.0);

    // With MPE off they reach every note on every channel, exactly as on channel 1.
    const auto render = [](int a, int b) {
        vl::PluginProcessor off;
        off.prepareToPlay(48000.0, 256);
        mpeProbePatch(off);
        std::vector<float> out;
        const auto add = [&out](const std::vector<float>& x) { out.insert(out.end(), x.begin(), x.end()); };
        add(play(off, {M::noteOn(a, 48, 0.9f), M::noteOn(b, 64, 0.9f)}, 8192));
        add(play(off, {M::aftertouchChange(b, 64, 127)}, 8192));
        add(play(off, {M::controllerEvent(a, 64, 127), M::noteOff(a, 48), M::noteOff(b, 64)}, 8192));
        add(play(off, {M::controllerEvent(a, 64, 0)}, 8192));
        add(play(off, {M::noteOn(a, 48, 0.9f), M::noteOn(b, 64, 0.9f)}, 8192));
        add(play(off, {M::allNotesOff(b)}, 8192));
        return out;
    };
    CHECK(render(2, 3) == render(1, 1));
}

TEST_CASE("HBA-2X9 plays exact frequencies under A4 reference pitch, Scala .scl/.kbm, live MTS-ESP, and MTS SysEx",
          "[plugin][tuning]") {
    hba::host::test::probeMicrotuning<vl::PluginProcessor>([](vl::PluginProcessor& proc) { mpeProbePatch(proc); });
}

TEST_CASE("MPE sustain and panic belong to the sending member", "[plugin][mpe]") {
    hba::host::test::probeMemberIsolation<vl::PluginProcessor>();
}

TEST_CASE("HBA-2X9's meter rests while the host bypasses it", "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto owned = std::make_unique<vl::PluginProcessor>();
    auto& proc = *owned;
    proc.prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> audio(proc.getTotalNumOutputChannels(), 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(110)), 0);
    for (int block = 0; block < 8; ++block)
        proc.processBlock(audio, midi);
    const auto heard = proc.telemetry.read();
    REQUIRE(heard.peakDbLeft > -40.0f);
    REQUIRE(heard.peakDbRight > -40.0f);
    proc.processBlockBypassed(audio, midi);
    const auto passed = proc.telemetry.read();
    CHECK(passed.peakDbLeft == vl::TelemetrySnapshot{}.peakDbLeft);
    CHECK(passed.peakDbRight == vl::TelemetrySnapshot{}.peakDbRight);
    CHECK(passed.gainReductionDb == 0.0f);
}

TEST_CASE("HBA-2X9 comes back from a bypass where its notes have got to, with none of an old tail",
          "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    enum class Key { letGoBefore, letGoDuring, held };
    for (const Key key : {Key::letGoBefore, Key::letGoDuring, Key::held}) {
        CAPTURE(static_cast<int>(key));
        const auto bypassed = std::make_unique<vl::PluginProcessor>();
        const auto played = std::make_unique<vl::PluginProcessor>();
        for (auto* proc : {bypassed.get(), played.get()})
            proc->prepareToPlay(48000.0, 480);
        const int bypassFrom = 51, bypassTo = 251; // blocks of 10 ms: 2 s of bypass
        const int letGo = key == Key::letGoBefore ? 50 : (key == Key::letGoDuring ? 60 : -1);
        float before = 0.0f, after = 0.0f, apart = 0.0f;
        for (int block = 0; block < bypassTo + 10; ++block) {
            juce::AudioBuffer<float> heard(2, 480), expected(2, 480);
            for (auto [proc, audio] : {std::pair{bypassed.get(), &heard}, std::pair{played.get(), &expected}}) {
                juce::MidiBuffer midi;
                if (block == 0)
                    midi.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(110)), 0);
                if (block == letGo)
                    midi.addEvent(juce::MidiMessage::noteOff(1, 48), 0);
                if (proc == bypassed.get() && block >= bypassFrom && block < bypassTo)
                    proc->processBlockBypassed(*audio, midi);
                else
                    proc->processBlock(*audio, midi);
            }
            if (block < bypassFrom)
                before = std::max(before, heard.getMagnitude(0, 480));
            if (block < bypassTo)
                continue;
            after = std::max(after, heard.getMagnitude(0, 480));
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 480; ++i)
                    apart = std::max(apart, std::abs(heard.getSample(ch, i) - expected.getSample(ch, i)));
        }
        CAPTURE(before, after, apart);
        REQUIRE(before > 0.05f);
        CHECK(apart < 1.0e-5f);
        CHECK((key == Key::held ? after > 0.05f : after < 1.0e-3f * before));
    }
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<vl::PluginProcessor>();
    vl::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setTouchPlay(on, 60); }) == "");
}
