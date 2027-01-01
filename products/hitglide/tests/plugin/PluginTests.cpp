// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "rc/preset.h"

#include <hba/core/wav.h>
#include <hba/host/editor_scale.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/message_thread.h>
#include <hba/host/render_quality_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace {
std::unique_ptr<rc::PluginProcessor> makeProcessor() {
    auto proc = std::make_unique<rc::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    return proc;
}

// Plays silence, or a decaying hit at `hitHz`, and gives the loudest sample heard.
float play(rc::PluginProcessor& proc, double seconds, double hitHz = 0.0, juce::MidiBuffer midi = {},
           bool bypassed = false) {
    juce::AudioBuffer<float> audio(2, 256);
    float peak = 0.0f;
    int at = 0;
    for (int b = 0; b < static_cast<int>(std::ceil(seconds * 48000.0 / 256.0)); ++b) {
        for (int i = 0; i < 256; ++i, ++at) {
            const double t = at / 48000.0;
            const auto x = static_cast<float>(0.7 * std::sin(6.2831853 * hitHz * t) * std::exp(-t * 18.0));
            audio.setSample(0, i, x);
            audio.setSample(1, i, x);
        }
        if (bypassed)
            proc.processBlockBypassed(audio, midi);
        else
            proc.processBlock(audio, midi);
        midi.clear();
        peak = std::max(peak, audio.getMagnitude(0, 256));
    }
    return peak;
}

juce::MidiBuffer noteEvent(bool on) {
    juce::MidiBuffer midi;
    midi.addEvent(on ? juce::MidiMessage::noteOn(1, 41, 1.0f) : juce::MidiMessage::noteOff(1, 41), 0);
    return midi;
}

struct ProgramCounter final : juce::AudioProcessorListener {
    int changed = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
        changed += details.programChanged ? 1 : 0;
    }
};
} // namespace

TEST_CASE("Hitglide's factory presets are the host's programs, picked as the library picks them",
          "[plugin][programs]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto cutoff = rc::ParamId::filterCutoff;
    auto proc = makeProcessor();
    const auto& all = proc->presets.all();
    const int count = static_cast<int>(hba::product::programs.size());
    REQUIRE(count == 100);
    REQUIRE(proc->getNumPrograms() == count);
    REQUIRE(static_cast<int>(all.size()) >= count);
    for (int i = 0; i < count; ++i) {
        INFO("program " << i);
        CHECK(proc->getProgramName(i).toStdString() == all[static_cast<std::size_t>(i)].name);
    }
    CHECK(proc->getProgramName(-1).isEmpty());
    CHECK(proc->getProgramName(count).isEmpty());

    const auto factory = [&all](int index) {
        return all[static_cast<std::size_t>(index)].params[rc::ParamId::filterCutoff];
    };
    proc->setCurrentProgram(5);
    CHECK(proc->getCurrentProgram() == 5);
    CHECK(proc->presets.currentName() == all[5].name);
    CHECK(proc->currentParams()[cutoff] == Catch::Approx(factory(5)).epsilon(1e-3f));

    ProgramCounter counter;
    proc->addListener(&counter);
    proc->presets.load(9);
    CHECK(proc->getCurrentProgram() == 9);
    CHECK(counter.changed == 1);
    proc->presets.setCurrentName("Mine");
    CHECK(proc->getCurrentProgram() == 9);
    CHECK(counter.changed == 1);
    proc->removeListener(&counter);

    // Restored session keeps edits even when host sets the same program index.
    proc->setCurrentProgram(12);
    {
        rc::PluginModel model(*proc);
        model.begin(cutoff);
        model.set(cutoff, 1234.0f);
        model.end(cutoff);
    }
    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    auto restored = makeProcessor();
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored->getCurrentProgram() == 12);
    restored->setCurrentProgram(12);
    CHECK(restored->currentParams()[cutoff] == Catch::Approx(1234.0f).epsilon(1e-2f));

    // With editor open, host program pick is one undo step and Undo restores previous program.
    auto edited = makeProcessor();
    rc::PluginModel model(*edited);
    const hba::host::ProgramRoute route(edited->programs, [&model](int index) { model.loadPreset(index); });
    edited->setCurrentProgram(3);
    edited->setCurrentProgram(20);
    CHECK(edited->currentParams()[cutoff] == Catch::Approx(factory(20)).epsilon(1e-3f));
    model.undo();
    CHECK(edited->getCurrentProgram() == 3);
    CHECK(edited->currentParams()[cutoff] == Catch::Approx(factory(3)).epsilon(1e-3f));
}

TEST_CASE("Factory presets load cleanly and cover every JSON file in presets/", "[plugin]") {
    auto proc = makeProcessor();
    const auto& all = proc->presets.all();
    REQUIRE(all.size() >= hba::product::programs.size());
    CHECK(all.front().name == "Init");
    CHECK(proc->macroNames() == all.front().macroNames);
    for (int i = 0; i < static_cast<int>(all.size()); ++i) {
        proc->presets.load(i);
        const auto& preset = all[static_cast<std::size_t>(i)];
        CHECK(proc->presets.currentName() == preset.name);
        CHECK(proc->macroNames() == preset.macroNames);
        CHECK(rc::serialiseRoutes(proc->routes()) == rc::serialiseRoutes(preset.routes));
    }
}

TEST_CASE("Host parameters start with Macro 1..8", "[plugin]") {
    auto proc = makeProcessor();
    int automatable = 0;
    const auto& params = proc->getParameters();
    REQUIRE(params.size() == rc::kParamCount + hba::core::kDepthSlots);
    for (int i = 0; i < params.size(); ++i) {
        if (params[i]->isAutomatable())
            ++automatable;
        if (i < 8)
            CHECK(params[i]->getName(64).startsWith("Macro "));
    }
    CHECK(automatable == rc::kAutomatableCount + hba::core::kDepthSlots);

    auto* cutoff = proc->state.getParameter("filterCutoff");
    REQUIRE(cutoff != nullptr);
    const float norm2k = cutoff->getValueForText("2.0 kHz");
    CHECK(cutoff->convertFrom0to1(norm2k) == Catch::Approx(2000.0f).epsilon(1e-2f));

    auto* pitch = proc->state.getParameter("targetNote");
    REQUIRE(pitch != nullptr);
    const float normA2 = pitch->getValueForText("A2");
    CHECK(pitch->convertFrom0to1(normA2) == Catch::Approx(45.0f).margin(0.05f));
}

TEST_CASE("Processor state round-trips parameters, modulation via routes, macro names, and editorScale", "[plugin]") {
    auto a = makeProcessor();
    rc::PluginModel modelA(*a);
    modelA.set(rc::ParamId::curve, 0.72f);
    modelA.set(rc::ParamId::filterCutoff, 2400.0f);
    modelA.set(rc::ParamId::targetNote, 48.0f);
    modelA.setMacroName(0, "Snarl");
    auto r = rc::makeRoute(rc::ModSource::fusion, rc::ParamId::satDrive, 0.45f, {}, rc::ModSource::wheel);
    modelA.setModRoute(15, r);
    hba::host::setSessionEditorScale(a->state.state, 1.25f);

    juce::MemoryBlock blob;
    a->getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    auto b = makeProcessor();
    b->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    rc::PluginModel modelB(*b);
    CHECK(modelB.get(rc::ParamId::curve) == Catch::Approx(0.72f).margin(1e-3f));
    CHECK(modelB.get(rc::ParamId::filterCutoff) == Catch::Approx(2400.0f).epsilon(1e-2f));
    CHECK(modelB.get(rc::ParamId::targetNote) == Catch::Approx(48.0f).margin(0.05f));
    CHECK(modelB.macroName(0) == "Snarl");
    CHECK(modelB.modRoute(15).source == rc::ModSource::fusion);
    CHECK(modelB.modRoute(15).via == rc::ModSource::wheel);
    CHECK(hba::host::sessionEditorScale(b->state.state) == Catch::Approx(1.25f));
}

TEST_CASE("Mix Lock preserves Send/Return mix across preset loads, Undo, and A/B", "[plugin]") {
    auto proc = makeProcessor();
    rc::PluginModel model(*proc);
    model.set(rc::ParamId::mix, 0.25f);
    // Record an Undo snapshot holding mix = 0.25 and seed Slot B with mix = 0.25.
    model.toggleAB(); // Slot B initialized to mix = 0.25
    model.toggleAB(); // Back to Slot A
    model.begin(rc::ParamId::curve);
    model.set(rc::ParamId::curve, 0.9f);
    model.end(rc::ParamId::curve);

    // Now move mix to 0.55 and lock it: preset load, Undo (snapshot has 0.25), and A/B (Slot B has 0.25) must keep
    // 0.55.
    model.set(rc::ParamId::mix, 0.55f);
    model.set(rc::ParamId::mixLock, 1.0f);

    proc->presets.load(1);
    CHECK(model.get(rc::ParamId::mix) == Catch::Approx(0.55f));
    CHECK(model.get(rc::ParamId::mixLock) == Catch::Approx(1.0f));

    model.undo();
    CHECK(model.get(rc::ParamId::mix) == Catch::Approx(0.55f));

    model.toggleAB();
    CHECK(model.get(rc::ParamId::mix) == Catch::Approx(0.55f));
}

TEST_CASE("A bypassed Hitglide meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<rc::PluginProcessor>();
    const auto take = hba::host::meterBypassed<rc::ui::Visuals>(*proc);
    CHECK(take.faults() == "");
    const auto& played = take.playedFrame.engine;
    const auto& rest = take.bypassedFrame.engine;
    CHECK(rest.sampleRate == 48000.0f);
    CHECK_FALSE(rest.phraseActive);
    CHECK(rest.fusion == 0.0f);
    CHECK(rest.envLevel == 0.0f);
    CHECK(rest.hitSlotCount == played.hitSlotCount);
    CHECK(rest.activeSourceKind == played.activeSourceKind);
}

TEST_CASE("Effect bus layouts support Stereo, Mono, Mono->Stereo, and Sidechain", "[plugin]") {
    for (const auto& sc : {juce::AudioChannelSet::disabled(), juce::AudioChannelSet::stereo()}) {
        auto proc = makeProcessor();
        const auto take = hba::host::playMonoToStereo(*proc, sc);
        CHECK(take.auListsIt);
        CHECK(take.accepted);
        CHECK(take.outputChannels == 2);
        CHECK(take.finite);
        CHECK(take.rmsLeft > 1.0e-3);
        CHECK(take.rmsRight > 1.0e-3);
    }
}

TEST_CASE("Processor getTailLengthSeconds delegates to Engine::tailSeconds and covers -90 dBFS", "[plugin][tail]") {
    auto proc = makeProcessor();
    rc::PluginModel model(*proc);
    model.set(rc::ParamId::trigger, static_cast<float>(rc::TriggerMode::perform));
    model.set(rc::ParamId::source, static_cast<float>(rc::SourceMode::internal));
    model.set(rc::ParamId::spaceMix, 0.65f);
    model.set(rc::ParamId::spaceDecay, 600.0f);
    model.set(rc::ParamId::fire, 1.0f);
    CHECK(std::isinf(proc->getTailLengthSeconds()));

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    for (int b = 0; b < 32; ++b) {
        buf.clear();
        proc->processBlock(buf, midi);
    }
    model.set(rc::ParamId::fire, 0.0f);
    const double tail = proc->getTailLengthSeconds();
    REQUIRE(std::isfinite(tail));
    REQUIRE(tail > 0.5);

    const int tailBlocks = static_cast<int>(std::ceil((tail + 1.0) * 48000.0 / 256.0)) + 8;
    for (int b = 0; b < tailBlocks; ++b) {
        buf.clear();
        proc->processBlock(buf, midi);
    }
    buf.clear();
    proc->processBlock(buf, midi);
    const float pk = buf.getMagnitude(0, 256);
    CHECK(pk < 3.162e-5f);
}

TEST_CASE("Hitglide reports no latency, so its bypass passes the input as it comes", "[plugin]") {
    auto proc = makeProcessor();
    CHECK(proc->getLatencySamples() == 0);
}

TEST_CASE("SampleStore and frozen live captures round-trip through processor state", "[plugin][sample]") {
    auto a = makeProcessor();
    rc::PluginModel modelA(*a);

    // Create a synthetic stereo transient sample and load it directly into SampleStore.
    rc::UserSample s;
    s.sampleRate = 48000.0;
    s.name = "Amen Snare Chop";
    s.left.resize(4800);
    s.right.resize(4800);
    for (std::size_t i = 0; i < s.left.size(); ++i) {
        const double t = static_cast<double>(i) / 48000.0;
        s.left[i] = static_cast<float>(0.65 * std::sin(6.2831853 * 220.0 * t) * std::exp(-t * 18.0));
        s.right[i] = static_cast<float>(0.55 * std::cos(6.2831853 * 330.0 * t) * std::exp(-t * 18.0));
    }
    s.analyse();
    a->samples.replace(s);
    modelA.set(rc::ParamId::source, static_cast<float>(rc::SourceMode::sample));
    modelA.set(rc::ParamId::dynamics, 0.65f);
    modelA.set(rc::ParamId::chordMode, static_cast<float>(rc::ChordMode::min7));

    juce::MemoryBlock blob;
    a->getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    auto b = makeProcessor();
    b->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    rc::PluginModel modelB(*b);
    REQUIRE(b->samples.hasSample());
    CHECK(b->samples.name() == "Amen Snare Chop");
    const auto restored = b->samples.copySample();
    REQUIRE(restored.frames() == s.frames());
    CHECK(restored.left[100] == Catch::Approx(s.left[100]).margin(2.0e-4f));
    CHECK(restored.right[100] == Catch::Approx(s.right[100]).margin(2.0e-4f));
    CHECK(modelB.get(rc::ParamId::dynamics) == Catch::Approx(0.65f).margin(1.0e-3f));
    CHECK(static_cast<rc::ChordMode>(static_cast<int>(std::lround(modelB.get(rc::ParamId::chordMode)))) ==
          rc::ChordMode::min7);
}

TEST_CASE("A dropped file loads trimmed to its first hit, capped at 2 s, and refuses what it cannot play",
          "[plugin][sample]") {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("hitglide-sample-" + juce::Uuid().toString());
    REQUIRE(dir.createDirectory());
    auto proc = makeProcessor();

    // A mono file at 44.1 kHz: 0.1 s of silence, then 3 s of a decaying tone with one NaN in it.
    constexpr int kRate = 44100;
    std::vector<float> mono(static_cast<std::size_t>(kRate * 31 / 10), 0.0f);
    for (std::size_t i = kRate / 10; i < mono.size(); ++i) {
        const double t = static_cast<double>(i - kRate / 10) / kRate;
        mono[i] = static_cast<float>(0.5 * std::sin(6.2831853 * 200.0 * t) * std::exp(-t * 2.0));
    }
    mono[static_cast<std::size_t>(kRate / 2)] = std::numeric_limits<float>::quiet_NaN();
    const auto file = dir.getChildFile("Dusty Hit.wav");
    REQUIRE(hba::core::writeWavFloat(file.getFullPathName().toStdString(), mono, 1, kRate));

    REQUIRE(proc->samples.loadAudioFile(file) == "");
    const auto loaded = proc->samples.copySample();
    CHECK(loaded.name == "Dusty Hit");
    CHECK(loaded.sampleRate == Catch::Approx(kRate));
    CHECK(loaded.frames() == static_cast<int>(std::ceil(kRate * rc::UserSample::kMaxSeconds)));
    CHECK(loaded.left == loaded.right);
    for (const float s : loaded.left)
        REQUIRE(std::isfinite(s));
    // The 1.2 ms pre-roll before the first audible sample is all that is left of the silence.
    const auto firstAudible =
        std::ranges::find_if(loaded.left, [](float s) { return std::abs(s) > 0.0f; }) - loaded.left.begin();
    CHECK(firstAudible <= static_cast<std::ptrdiff_t>(0.0012 * kRate) + 1);

    const auto silent = dir.getChildFile("Silent.wav");
    REQUIRE(hba::core::writeWavFloat(silent.getFullPathName().toStdString(), std::vector<float>(4096, 0.0f), 1, kRate));
    CHECK(proc->samples.loadAudioFile(silent) == "Silent.wav is silent.");
    const auto tooFast = dir.getChildFile("Too Fast.wav");
    REQUIRE(
        hba::core::writeWavFloat(tooFast.getFullPathName().toStdString(), std::vector<float>(4096, 0.5f), 1, 768000));
    CHECK(proc->samples.loadAudioFile(tooFast) ==
          "Too Fast.wav has a sample rate above 384 kHz; Hitglide plays files from 8 kHz to 384 kHz.");
    CHECK(proc->samples.name() == "Dusty Hit");
    dir.deleteRecursively();
}

TEST_CASE("Bouncer writes a valid beat-locked Standard MIDI File for drag-out", "[plugin][bounce]") {
    rc::BounceRequest req;
    req.presetName = "Test Phrase";
    auto& p = req.params;
    p[rc::ParamId::shape] = static_cast<float>(rc::Shape::accel);
    p[rc::ParamId::span] = 3.0f; // 2 Beats
    p[rc::ParamId::targetNote] = 45.0f;
    p[rc::ParamId::dynamics] = 0.75f;

    const juce::File mid = rc::Bouncer::writeMidiClip(req);
    REQUIRE(mid.existsAsFile());
    juce::MemoryBlock bytes;
    REQUIRE(mid.loadFileAsData(bytes));
    REQUIRE(bytes.getSize() > 32);
    const auto* raw = static_cast<const char*>(bytes.getData());
    CHECK(std::string(raw, 4) == "MThd");
    CHECK(std::string(raw, bytes.getSize()).find("MTrk") != std::string::npos);
    mid.deleteFile();
}

TEST_CASE("The dragged MIDI clip's hits are the ones the engine plays, Macro 1 up", "[plugin][bounce]") {
    using P = rc::ParamId;
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    struct Hit {
        double beat;
        int note, velocity;
    };
    // The phrase as the dragged WAV plays it.
    const auto played = [](rc::BounceRequest req, double spanBeats) {
        rc::Engine engine;
        engine.prepare(48000.0, rc::Engine::kControlInterval);
        engine.setRoutes(req.routes);
        engine.setModCurves(req.curves);
        req.params[P::trigger] = static_cast<float>(rc::TriggerMode::midi);
        req.params[P::latch] = 0.0f;
        req.params[P::fire] = 1.0f;
        std::vector<Hit> hits;
        const double beatsPerSample = req.bpm / 60.0 / 48000.0;
        std::array<float, rc::Engine::kControlInterval> l{}, r{};
        for (int at = 0; at * beatsPerSample < spanBeats; at += rc::Engine::kControlInterval) {
            const int before = engine.telemetry().phraseHit.count;
            engine.process(req.params, {req.bpm, at * beatsPerSample, true}, l.data(), r.data(),
                           rc::Engine::kControlInterval);
            const auto& hit = engine.telemetry().phraseHit;
            if (hit.count != before)
                hits.push_back({(at + hit.offset) * beatsPerSample, static_cast<int>(std::lround(hit.note)),
                                std::clamp(static_cast<int>(std::lround(104.0 * hit.gain)), 20, 127)});
        }
        return hits;
    };
    int moved = 0;
    for (int i = 0; i < static_cast<int>(hba::product::programs.size()); i += 9) {
        const auto& preset = proc->presets.all()[static_cast<std::size_t>(i)];
        CAPTURE(preset.name);
        rc::BounceRequest req;
        req.params = preset.params;
        req.routes = preset.routes;
        req.curves = preset.curves;
        const double spanBeats = rc::resolvedSpanBeats(req.params.choice(P::span));
        std::vector<Hit> atRest;
        for (const float macro : {preset.params[rc::macroParam(0)], 1.0f}) {
            CAPTURE(macro);
            req.params[rc::macroParam(0)] = macro;
            const auto expected = played(req, spanBeats);
            REQUIRE_FALSE(expected.empty());

            const auto file = rc::Bouncer::writeMidiClip(req);
            juce::FileInputStream stream(file);
            juce::MidiFile clip;
            REQUIRE(clip.readFrom(stream));
            file.deleteFile();
            std::vector<Hit> written;
            for (const auto* event : *clip.getTrack(0))
                if (event->message.isNoteOn())
                    written.push_back({event->message.getTimeStamp() / clip.getTimeFormat(),
                                       event->message.getNoteNumber(), event->message.getVelocity()});
            // Hits closer than a tick share one note.
            CHECK(written.size() <= expected.size());
            CHECK(written.size() + 2 >= expected.size());
            double late = 0.0;
            int notes = 0, velocity = 0;
            std::size_t next = 0;
            for (const auto& note : written) {
                while (next + 1 < expected.size() &&
                       std::abs(expected[next + 1].beat - note.beat) < std::abs(expected[next].beat - note.beat))
                    ++next;
                late = std::max(late, std::abs(expected[next].beat - note.beat));
                notes += note.note != expected[next].note;
                velocity = std::max(velocity, std::abs(note.velocity - expected[next].velocity));
            }
            CHECK(late < 1.5 / 480.0);
            CHECK(notes == 0);
            CHECK(velocity <= 1);
            if (atRest.empty())
                atRest = expected;
            else if (atRest.size() != expected.size())
                ++moved;
        }
    }
    CHECK(moved > 0);
}

TEST_CASE("The dragged files play the mod wheel where the player has it", "[plugin][bounce]") {
    using P = rc::ParamId;
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    rc::PluginModel model(*proc);
    model.set(P::source, static_cast<float>(rc::SourceMode::internal));
    for (int slot = 0; slot < rc::kModSlotCount; ++slot)
        model.setModRoute(slot, {});
    model.setModRoute(0, {rc::ModSource::wheel, *rc::modDestFor(P::targetNote), 0.5f, {}});
    const auto midiClip = [&] {
        const auto file = rc::Bouncer::writeMidiClip(model.bounceRequest());
        juce::MemoryBlock bytes;
        file.loadFileAsData(bytes);
        file.deleteFile();
        REQUIRE(bytes.getSize() > 0);
        return bytes;
    };
    juce::Array<juce::File> files;
    const auto wavClip = [&] {
        proc->bouncer.invalidate();
        model.renderPhraseWav();
        REQUIRE(hba::host::runMessageThreadUntil([&] { return model.wavExportStatus().ready; }));
        const auto file = proc->bouncer.wavFile();
        files.add(file);
        const auto wav = hba::core::readWav(file.getFullPathName().toStdString());
        REQUIRE(wav);
        return wav->interleaved;
    };
    const auto wheel = [&](int value) {
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, value), 0);
        play(*proc, 0.01, 0.0, midi);
    };
    play(*proc, 0.01);
    const auto midiAtRest = midiClip();
    const auto wavAtRest = wavClip();
    wheel(127);
    CHECK_FALSE(model.wavExportStatus().ready);
    CHECK(bool(midiClip() != midiAtRest));
    const auto routed = wavClip();
    CHECK(bool(routed != wavAtRest));
    // The same phrase from an engine whose wheel is up.
    auto req = model.bounceRequest();
    req.wheel = 1.0f;
    CHECK(bool(routed == rc::renderBounce(req, [] { return false; })));
    wheel(0);
    CHECK(bool(midiClip() == midiAtRest));
    CHECK(bool(wavClip() == wavAtRest));

    // With no route from the wheel, it plays Macro 1.
    model.setModRoute(0, {rc::macroSource(0), *rc::modDestFor(P::targetNote), 0.5f, {}});
    model.set(rc::macroParam(0), 0.0f);
    wheel(127);
    const auto midiUp = midiClip();
    const auto wavUp = wavClip();
    CHECK(bool(midiUp != midiAtRest));
    CHECK(bool(wavUp != wavAtRest));
    wheel(0);
    model.set(rc::macroParam(0), 1.0f);
    CHECK(bool(midiClip() == midiUp));
    CHECK(bool(wavClip() == wavUp));
    for (const auto& file : files)
        file.deleteFile();
}

TEST_CASE("A session's frozen hit plays even where the player had locked an earlier one", "[plugin][sample]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto saved = makeProcessor();
    rc::PluginModel savedModel(*saved);
    play(*saved, 0.5, 3000.0);
    savedModel.set(rc::ParamId::freeze, 1.0f);
    play(*saved, 0.1);
    rc::UserSample frozen;
    REQUIRE(saved->copyActiveLiveSample(frozen));
    juce::MemoryBlock session;
    saved->getStateInformation(session);

    auto proc = makeProcessor();
    rc::PluginModel model(*proc);
    for (const double hz : {200.0, 400.0, 600.0, 800.0})
        play(*proc, 0.6, hz);
    model.selectHitSlot(2);
    play(*proc, 0.1);
    model.refreshVisuals();
    REQUIRE(model.visuals().engine.lockedHitSlot == 2);

    proc->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    play(*proc, 0.1);
    model.refreshVisuals();
    CHECK(model.visuals().engine.lockedHitSlot == -1);
    rc::UserSample restored;
    REQUIRE(proc->copyActiveLiveSample(restored));
    REQUIRE(restored.frames() == frozen.frames());
    float error = 0.0f;
    for (std::size_t i = 0; i < frozen.left.size(); ++i)
        error = std::max(error, std::abs(restored.left[i] - frozen.left[i]));
    CHECK(error < 1.0e-4f);
}

TEST_CASE("A session saved with Freeze on and nothing caught leaves no hit of the one before it", "[plugin][sample]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto empty = makeProcessor();
    rc::PluginModel(*empty).set(rc::ParamId::freeze, 1.0f);
    juce::MemoryBlock session;
    empty->getStateInformation(session);

    auto proc = makeProcessor();
    rc::PluginModel model(*proc);
    play(*proc, 0.5, 3000.0);
    model.set(rc::ParamId::freeze, 1.0f);
    play(*proc, 0.1);
    rc::UserSample hit;
    REQUIRE(proc->copyActiveLiveSample(hit));

    proc->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    CHECK_FALSE(proc->copyActiveLiveSample(hit));
    juce::MemoryBlock saved;
    proc->getStateInformation(saved);
    CHECK(saved.getSize() < session.getSize() + 1000); // the other session's audio is not in it
    play(*proc, 0.1, 3000.0);
    CHECK_FALSE(proc->copyActiveLiveSample(hit));
    model.refreshVisuals();
    CHECK_FALSE(model.visuals().engine.capturedLive);

    model.set(rc::ParamId::freeze, 0.0f); // and it catches again
    play(*proc, 0.5, 3000.0);
    CHECK(proc->copyActiveLiveSample(hit));
}

TEST_CASE("A captured hit above full scale is saved whole", "[plugin][sample]") {
    rc::UserSample hot;
    hot.sampleRate = 48000.0;
    hot.left.resize(4800);
    hot.right.resize(4800);
    for (std::size_t i = 0; i < hot.left.size(); ++i) {
        hot.left[i] = static_cast<float>(2.0 * std::sin(0.03 * static_cast<double>(i)));
        hot.right[i] = 0.5f * hot.left[i];
    }
    hot.analyse();
    const juce::Identifier tag("HitglideFrozenLive");
    const auto reload = [&](const juce::ValueTree& node, rc::UserSample& out) {
        juce::ValueTree session("Session");
        session.appendChild(node.createCopy(), nullptr);
        return rc::SampleStore::decodeSampleNode(session, tag, out);
    };
    juce::ValueTree session("Session");
    rc::SampleStore::appendSampleNode(session, tag, hot);
    const auto node = session.getChildWithName(tag);
    rc::UserSample loaded;
    REQUIRE(reload(node, loaded));
    float error = 0.0f, peak = 0.0f;
    for (std::size_t i = 0; i < hot.left.size(); ++i) {
        error = std::max({error, std::abs(loaded.left[i] - hot.left[i]), std::abs(loaded.right[i] - hot.right[i])});
        peak = std::max(peak, std::abs(loaded.left[i]));
    }
    CAPTURE(peak);
    CHECK(error < 1.0e-4f);

    // A build from before the scale reads the same hit at full scale.
    auto unscaled = node.createCopy();
    unscaled.removeProperty("scale", nullptr);
    REQUIRE(reload(unscaled, loaded));
    CHECK(loaded.left[52] == Catch::Approx(0.5f * hot.left[52]).margin(1.0e-4));

    for (const double scale :
         {0.0, -2.0, 1.0e9, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        CAPTURE(scale);
        auto broken = node.createCopy();
        broken.setProperty("scale", scale, nullptr);
        CHECK_FALSE(reload(broken, loaded));
    }

    // One within full scale keeps the session it has always had.
    for (auto& x : hot.left)
        x *= 0.5f;
    juce::ValueTree quiet("Session");
    rc::SampleStore::appendSampleNode(quiet, tag, hot);
    CHECK_FALSE(quiet.getChildWithName(tag).hasProperty("scale"));
}

TEST_CASE("The live hit Freeze holds outlives a host's reset and a new sample rate, and is saved", "[plugin][sample]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    rc::PluginModel model(*proc);
    play(*proc, 0.5, 180.0);
    model.set(rc::ParamId::freeze, 1.0f);
    play(*proc, 0.1);
    rc::UserSample held;
    REQUIRE(proc->copyActiveLiveSample(held));

    const auto saved = [&proc] {
        juce::MemoryBlock blob;
        proc->getStateInformation(blob);
        auto reopened = std::make_unique<rc::PluginProcessor>();
        reopened->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        reopened->prepareToPlay(48000.0, 256);
        play(*reopened, 0.1);
        rc::UserSample sample;
        return reopened->copyActiveLiveSample(sample) ? sample.refRms : 0.0;
    };
    const double level = held.refRms;
    CHECK(saved() == Catch::Approx(level).epsilon(0.02));

    SECTION("a reset") { proc->reset(); }
    SECTION("prepared again") { proc->prepareToPlay(48000.0, 512); }
    SECTION("prepared at another rate") { proc->prepareToPlay(44100.0, 256); }
    SECTION("both, as a host opens a bounce") {
        proc->prepareToPlay(48000.0, 512);
        proc->reset();
    }
    CHECK(saved() == Catch::Approx(level).epsilon(0.02));
    play(*proc, 0.1);
    rc::UserSample after;
    REQUIRE(proc->copyActiveLiveSample(after));
    CHECK(after.refRms == Catch::Approx(level).epsilon(0.02));
}

TEST_CASE("A bypass leaves no note let go in it and no phrase it cut off to sound later", "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    rc::PluginModel model(*proc);
    model.set(rc::ParamId::trigger, static_cast<float>(rc::TriggerMode::midi));
    model.set(rc::ParamId::source, static_cast<float>(rc::SourceMode::internal));
    model.set(rc::ParamId::span, 5.0f);
    play(*proc, 0.1);

    SECTION("a note struck and let go in it") {
        play(*proc, 0.2, 0.0, noteEvent(true), true);
        play(*proc, 0.2, 0.0, noteEvent(false), true);
        CHECK(play(*proc, 2.0) == 0.0f);
    }
    SECTION("a phrase playing when it began") {
        play(*proc, 0.3, 0.0, noteEvent(true));
        play(*proc, 0.1, 0.0, noteEvent(false));
        REQUIRE(play(*proc, 0.2) > 0.05f);
        play(*proc, 5.0, 0.0, {}, true);
        CHECK(play(*proc, 2.0) == 0.0f);
    }
    SECTION("a note held through its end still plays") {
        play(*proc, 0.2, 0.0, noteEvent(true), true);
        CHECK(play(*proc, 0.5) > 0.05f);
    }
}

TEST_CASE("A WAV rendered of an earlier live hit or tempo is not dragged out", "[plugin][bounce]") {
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
    auto proc = makeProcessor();
    proc->setPlayHead(&host);
    rc::PluginModel model(*proc);
    const auto render = [&] {
        model.renderPhraseWav();
        REQUIRE(hba::host::runMessageThreadUntil([&] { return model.wavExportStatus().ready; }));
        return proc->bouncer.wavFile();
    };
    play(*proc, 0.5, 180.0);
    juce::File file = render();

    SECTION("another hit is captured") {
        play(*proc, 0.5, 2400.0);
        CHECK_FALSE(model.wavExportStatus().ready);
    }
    SECTION("another hit of the history is chosen") {
        play(*proc, 0.5, 2400.0);
        file.deleteFile();
        file = render();
        model.selectHitSlot(0);
        play(*proc, 0.1);
        CHECK_FALSE(model.wavExportStatus().ready);
    }
    SECTION("the internal kit plays, whatever is captured") {
        model.set(rc::ParamId::source, static_cast<float>(rc::SourceMode::internal));
        file.deleteFile();
        file = render();
        play(*proc, 0.5, 2400.0);
        CHECK(model.wavExportStatus().ready);
    }
    SECTION("the host moves a Route Depth") {
        const auto route = rc::Matrix::route(rc::ModSource::macro1, rc::ParamId::glideMs, 0.25f);
        model.setModRoute(0, route);
        model.depthControls()->assign(0, hba::core::depthTarget(0, route), "Macro 1 to Glide", 0.25f);
        file.deleteFile();
        file = render();
        hba::host::setParameter(*proc, hba::host::depthId(0), -0.5f);
        CHECK_FALSE(model.wavExportStatus().ready);
    }
    SECTION("the tempo moves by less than a tenth") {
        host.bpm = 140.04;
        play(*proc, 0.1);
        CHECK_FALSE(model.wavExportStatus().ready);
    }
    file.deleteFile();
    proc->setPlayHead(nullptr);
}

TEST_CASE("A dragged-out WAV rings out and ends at zero", "[plugin][bounce]") {
    rc::BounceRequest req;
    req.params[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
    req.params[rc::ParamId::spaceMix] = 0.8f;
    const auto peak = [](const std::vector<float>& audio, std::size_t from) {
        float loudest = 0.0f;
        for (std::size_t i = from; i < audio.size(); ++i)
            loudest = std::max(loudest, std::abs(audio[i]));
        return loudest;
    };
    for (const float decay : {480.0f, 3600.0f}) {
        CAPTURE(decay);
        req.params[rc::ParamId::spaceDecay] = decay;
        const auto audio = rc::renderBounce(req, [] { return false; });
        REQUIRE(audio.size() > 96000u);
        // The last 70 ms have fallen 54 dB.
        CHECK(peak(audio, audio.size() - 2u * 3360u) < 2.0e-3f * peak(audio, 0));
        CHECK(audio[audio.size() - 2u] == 0.0f);
        CHECK(audio.back() == 0.0f);
    }
    CHECK(rc::renderBounce(req, [] { return true; }).empty());
}

TEST_CASE("A dragged-out WAV names the rate it actually played at and keeps both channels", "[plugin][bounce]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    rc::Bouncer bouncer;
    rc::BounceRequest req;
    req.params[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
    req.presetName = juce::Uuid().toString().toStdString();
    req.bpm = 237.5;
    for (const double rate : {16000., 44100., 384000.}) {
        CAPTURE(rate);
        req.sampleRate = rate;
        REQUIRE(bouncer.startWav(req, 1));
        REQUIRE(hba::host::runMessageThreadUntil([&] { return bouncer.state() == rc::Bouncer::State::ready; }));
        const auto file = bouncer.wavFile();
        const auto wav = hba::core::readWav(file.getFullPathName().toStdString());
        file.deleteFile();
        REQUIRE(wav);
        REQUIRE(wav->channels == 2);
        req.sampleRate = std::clamp(rate, 22050., 192000.);
        CHECK(wav->sampleRate == static_cast<int>(req.sampleRate));
        const auto expected = rc::renderBounce(req, [] { return false; });
        REQUIRE_FALSE(expected.empty());
        CHECK((wav->interleaved == expected));
    }
}

TEST_CASE("The dragged phrase plays both bars exactly as Auto Bar, including gated Stutter", "[plugin][bounce]") {
    using P = rc::ParamId;
    struct Case {
        rc::Shape shape;
        float target;
        bool settled;
        float wheel;
    };
    for (const auto& [shape, target, settled, wheel] :
         {Case{rc::Shape::accel, 41.f, false, 0.f}, Case{rc::Shape::stutter, 41.f, false, 0.f},
          Case{rc::Shape::accel, 60.f, false, 0.f}, Case{rc::Shape::accel, 60.f, true, 0.f},
          Case{rc::Shape::accel, 60.f, true, 1.f}}) {
        CAPTURE(static_cast<int>(shape), target, settled, wheel);
        rc::BounceRequest req;
        req.params[P::targetNote] = target;
        req.params[P::glideMs] = 120.f;
        req.routes = {};
        req.routes[0] = {rc::ModSource::wheel, *rc::modDestFor(P::grainPitch), 0.5f, {}};
        req.wheel = wheel;
        req.sampleRate = 48000.;
        req.bpm = 240.;
        req.params[P::source] = static_cast<float>(rc::SourceMode::internal);
        req.params[P::trigger] = static_cast<float>(rc::TriggerMode::autoBar);
        req.params[P::shape] = static_cast<float>(shape);
        req.params[P::span] = 5.f;
        req.params[P::cycle] = 1.f;
        req.params[P::mix] = 1.f;
        req.params[P::dryDuck] = 0.f;
        const auto audio = rc::renderBounce(req, [] { return false; });
        REQUIRE(audio.size() >= 2 * 96000);
        rc::Engine live;
        live.prepare(req.sampleRate, 256);
        live.setRoutes(req.routes);
        live.setModCurves(req.curves);
        live.setModWheel(wheel);
        if (settled) {
            auto waiting = req.params;
            waiting[P::trigger] = static_cast<float>(rc::TriggerMode::midi);
            std::array<float, 256> l{}, r{};
            for (int block = 0; block < 400; ++block)
                live.process(waiting, {req.bpm, 0., false}, l.data(), r.data(), 256);
        }
        double error = 0., peak = 0.;
        // Up to the final eighth, clear of the file's fade.
        for (int pos = 0; pos + 256 <= 90000; pos += 256) {
            std::array<float, 256> l{}, r{};
            live.process(req.params, {req.bpm, pos / 12000., true}, l.data(), r.data(), 256);
            for (std::size_t i = 0; i < l.size(); ++i) {
                const auto offset = 2 * (static_cast<std::size_t>(pos) + i);
                error = std::max(
                    {error, std::abs(double(l[i]) - audio[offset]), std::abs(double(r[i]) - audio[offset + 1])});
                if (pos >= 48000)
                    peak = std::max(peak, std::abs(double(l[i])));
            }
        }
        CHECK(peak > .001);
        CHECK(error < 1.e-5);
    }
}

TEST_CASE("One pitch stays down until both ordinary MIDI channels release it", "[plugin][two-channels]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    rc::ui::Visuals visuals;
    juce::AudioBuffer<float> audio(2, 256);
    const auto held = [&](const juce::MidiMessage& message) {
        juce::MidiBuffer midi;
        midi.addEvent(message, 0);
        audio.clear();
        proc->processBlock(audio, midi);
        proc->analysis.update(visuals, 0.01f);
        return visuals.engine.noteHeld;
    };
    for (int first : {1, 16}) {
        CHECK(held(juce::MidiMessage::noteOn(1, 60, 0.8f)));
        CHECK(held(juce::MidiMessage::noteOn(16, 60, 0.8f)));
        CHECK(held(juce::MidiMessage::noteOff(first, 60)));
        CHECK_FALSE(held(juce::MidiMessage::noteOff(17 - first, 60)));
    }
    CHECK(held(juce::MidiMessage::noteOn(2, 60, 0.8f)));
    CHECK(held(juce::MidiMessage::noteOn(2, 60, 0.8f)));
    CHECK_FALSE(held(juce::MidiMessage::noteOff(2, 60)));
}
