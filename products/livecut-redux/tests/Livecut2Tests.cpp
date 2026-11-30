// SPDX-License-Identifier: GPL-3.0-or-later

#include "ProcessorTestSupport.h"
#include "OutputMixer.h"
#include "Parameters.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "engine/PadPrograms.h"
#include "controls.h"
#include "lc/ui/fake_model.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string_view>
#include <numbers>
#include <tuple>

namespace {

class TestPlayHead final : public juce::AudioPlayHead {
  public:
    void set(double bpm, double ppq, bool playing = true) {
        bpm_ = bpm;
        ppq_ = ppq;
        playing_ = playing;
    }
    void setMeter(int numerator, int denominator) { meter_ = {numerator, denominator}; }

    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsPlaying(playing_);
        info.setBpm(bpm_);
        info.setTimeSignature(meter_);
        info.setPpqPosition(ppq_);
        const double quartersPerBar = 4.0 * meter_.numerator / meter_.denominator;
        info.setPpqPositionOfLastBarStart(std::floor(ppq_ / quartersPerBar) * quartersPerBar);
        return info;
    }

  private:
    double bpm_ = 140.0;
    double ppq_ = 0.0;
    bool playing_ = true;
    TimeSignature meter_{4, 4};
};

void setParam(LivecutAudioProcessor& proc, const char* id, float realValue) {
    auto* p = proc.getParameterState().getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(realValue));
}

constexpr int kBeat = 24000; // frames at 120 BPM and 48 kHz
constexpr int kBar = 4 * kBeat;

// Plays `frames` of a tone in 256-frame blocks on a running 120 BPM transport,
// sending `midi` with the first block.
void play(LivecutAudioProcessor& proc, TestPlayHead& head, double& ppq, int frames, juce::MidiBuffer midi = {}) {
    juce::AudioBuffer<float> buf(2, 256);
    for (int done = 0; done < frames; done += 256) {
        for (int s = 0; s < 256; ++s) {
            const float v = 0.4f * std::sin(0.08f * static_cast<float>(done + s));
            buf.setSample(0, s, v);
            buf.setSample(1, s, -v);
        }
        head.set(120.0, ppq, true);
        proc.processBlock(buf, midi);
        midi.clear();
        ppq += 256.0 / kBeat;
    }
}

// A cut's envelope opens both band edges by the same octaves, so the band's
// geometric centre is where Suction's X (centre) and Y (squeeze) put it.
double suctionCentreHz(float x, float y) {
    const auto mapping = livecut::engine::mapPad(livecut::engine::PadProgram::suction, x, y, {});
    return std::sqrt(static_cast<double>(mapping.impact.filter.bandLowHz) * mapping.impact.filter.bandHighHz);
}

double playedCentreHz(const LivecutAudioProcessor& proc) {
    const auto& band = proc.getCutter().impact().diagnostics();
    REQUIRE(band.filterActive);
    return std::sqrt(band.bandLowHz * band.bandHighHz);
}

float parameter(LivecutAudioProcessor& proc, const char* id) {
    return proc.getParameterState().getRawParameterValue(id)->load();
}

} // namespace

TEST_CASE("OutputMixer Sub-Anchor preserves mono sub-bass while letting upper spectrum stay wet", "[v2][sub-anchor]") {
    livecut::OutputMixer mixer;
    mixer.prepare(48000.0, 1.0f, 0.0f, 120.0f, false);

    double subLeftEnergy = 0.0;
    double subDiffEnergy = 0.0;
    constexpr int total = 4800;
    for (int i = 0; i < total; ++i) {
        const float dryL = std::sin(2.0f * std::numbers::pi_v<float> * 50.0f * static_cast<float>(i) / 48000.0f);
        const float dryR = 0.0f; // hard-panned 50 Hz sub should anchor mono!
        float outL = 0.0f;       // muted wet path
        float outR = 0.0f;
        mixer.process(dryL, dryR, outL, outR);
        if (i >= 1200) {
            subLeftEnergy += static_cast<double>(outL) * outL;
            const double diff = static_cast<double>(outL - outR);
            subDiffEnergy += diff * diff;
        }
    }

    CHECK(subLeftEnergy > 200.0);
    CHECK(subDiffEnergy < 1.0e-6);
}

TEST_CASE("OutputMixer Safety Limiter is unity below knee and caps hot peaks cleanly", "[v2][limiter]") {
    livecut::OutputMixer mixer;
    mixer.prepare(48000.0, 1.0f, 0.0f, 0.0f, true);

    // Below knee (0.5 < 0.88): strictly identity after smoother settles
    float outL = 0.5f, outR = -0.4f;
    for (int i = 0; i < 1200; ++i) {
        outL = 0.5f;
        outR = -0.4f;
        mixer.process(0.5f, -0.4f, outL, outR);
    }
    CHECK(outL == Catch::Approx(0.5f).margin(1.0e-5f));
    CHECK(outR == Catch::Approx(-0.4f).margin(1.0e-5f));
    CHECK(mixer.gainReductionDb() == Catch::Approx(0.0f).margin(1.0e-4f));

    // Hot signal (+12 dB = 4.0): bounded strictly <= 0.985 and reports positive GR dB
    float hotL = 4.0f, hotR = -2.0f;
    mixer.process(0.0f, 0.0f, hotL, hotR);
    CHECK(std::abs(hotL) <= 0.986f);
    CHECK(std::abs(hotR) <= 0.986f);
    CHECK(mixer.gainReductionDb() > 6.0f);

    // The meter holds the most-limited sample until the processor resets it for the next block.
    float quietL = 0.5f, quietR = -0.4f;
    mixer.process(0.5f, -0.4f, quietL, quietR);
    CHECK(mixer.gainReductionDb() > 6.0f);
    mixer.resetGainReductionMeter();
    CHECK(mixer.gainReductionDb() == Catch::Approx(0.0f).margin(1.0e-6f));
}

TEST_CASE("All 28 factory presets load cleanly and produce finite stereo audio", "[v2][presets]") {
    LivecutAudioProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    const auto& bank = proc.getPresets().all();
    REQUIRE(bank.size() >= 32);
    CHECK(proc.getNumPrograms() == static_cast<int>(bank.size()));

    TestPlayHead head;
    proc.setPlayHead(&head);
    juce::MidiBuffer midi;

    for (int i = 0; i < static_cast<int>(bank.size()); ++i) {
        proc.setCurrentProgram(i);
        CHECK(proc.getProgramName(i).toStdString() == bank[static_cast<std::size_t>(i)].name);

        juce::AudioBuffer<float> buf(2, 256);
        for (int s = 0; s < 256; ++s) {
            const float v = 0.4f * std::sin(0.08f * static_cast<float>(s));
            buf.setSample(0, s, v);
            buf.setSample(1, s, -v);
        }
        head.set(140.0, static_cast<double>(i) * 0.25, true);
        proc.processBlock(buf, midi);

        for (int ch = 0; ch < 2; ++ch)
            for (int s = 0; s < 256; ++s)
                REQUIRE(std::isfinite(buf.getSample(ch, s)));
    }
}

TEST_CASE("MIDI C1-G1 notes trigger Pad programs, CC1/CC74 drive XY, and CC123 releases", "[v2][midi]") {
    LivecutAudioProcessor proc;
    useLayoutDefaults(proc);
    proc.prepareToPlay(48000.0, 256);
    CHECK(proc.acceptsMidi());
    setParam(proc, livecut::ids::surface, 0.0f); // Pad

    TestPlayHead head;
    proc.setPlayHead(&head);

    // Note D#1 (MIDI 39 = index 3 = Suction) + CC1 (X) + CC74 (Y)
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 39, 0.9f), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 100), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 80), 0);

    juce::AudioBuffer<float> buf(2, 256);
    buf.clear();
    head.set(120.0, 0.0, true);
    proc.processBlock(buf, midi);

    CHECK(proc.getDisplayState().padEngaged.load());
    CHECK(proc.getDisplayState().padActiveProgram.load() == 3);
    CHECK((proc.getDisplayState().midiPadMask.load() & (1u << 3)) != 0);

    // CC1 sets X, Suction's band centre, and CC74 sets Y, its squeeze, over the Pad X/Y parameters.
    double ppq = 256.0 / kBeat;
    play(proc, head, ppq, 2 * kBeat);
    CHECK(playedCentreHz(proc) == Catch::Approx(suctionCentreHz(100.0f / 127.0f, 80.0f / 127.0f)).epsilon(0.01));
    CHECK(playedCentreHz(proc) !=
          Catch::Approx(suctionCentreHz(parameter(proc, livecut::ids::padX), 80.0f / 127.0f)).epsilon(0.05));
    CHECK(playedCentreHz(proc) !=
          Catch::Approx(suctionCentreHz(100.0f / 127.0f, parameter(proc, livecut::ids::padY))).epsilon(0.05));

    // CC123 All Notes Off releases held MIDI pad mask
    juce::MidiBuffer panic;
    panic.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 0);
    head.set(120.0, ppq, true);
    proc.processBlock(buf, panic);
    CHECK(proc.getDisplayState().midiPadMask.load() == 0);
}

TEST_CASE("State restore, preset loads and re-preparation hand Pad X/Y back from MIDI", "[v2][midi]") {
    LivecutAudioProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    setParam(proc, livecut::ids::surface, 0.0f); // Pad
    setParam(proc, livecut::ids::padX, 0.25f);
    setParam(proc, livecut::ids::padY, 0.75f);
    juce::MemoryBlock session;
    proc.getStateInformation(session);

    TestPlayHead head;
    proc.setPlayHead(&head);
    double ppq = 0.0;
    const auto holdSuction = [] {
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 39, 0.9f), 0);
        return midi;
    };
    const auto moveWithMidi = [&] {
        auto midi = holdSuction();
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 127), 0);
        play(proc, head, ppq, 2 * kBar, midi);
        REQUIRE(playedCentreHz(proc) == Catch::Approx(suctionCentreHz(1.0f, 1.0f)).epsilon(0.01));
    };
    const auto parametersCentreHz = [&] {
        return suctionCentreHz(parameter(proc, livecut::ids::padX), parameter(proc, livecut::ids::padY));
    };

    // Each change is heard from the cuts' next planned block, so play two bars after it.
    moveWithMidi();
    proc.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    play(proc, head, ppq, 2 * kBar);
    CHECK(parameter(proc, livecut::ids::padX) == Catch::Approx(0.25f));
    CHECK(playedCentreHz(proc) == Catch::Approx(parametersCentreHz()).epsilon(0.01));

    moveWithMidi();
    const auto& bank = proc.getPresets().all();
    const auto cutBreaks = std::find_if(bank.begin(), bank.end(), [](const auto& e) { return e.name == "Cut Breaks"; });
    REQUIRE(cutBreaks != bank.end());
    proc.setCurrentProgram(static_cast<int>(cutBreaks - bank.begin()));
    play(proc, head, ppq, 2 * kBar);
    CHECK(parameter(proc, livecut::ids::padX) == Catch::Approx(0.62f));
    CHECK(playedCentreHz(proc) == Catch::Approx(parametersCentreHz()).epsilon(0.01));

    moveWithMidi();
    proc.prepareToPlay(48000.0, 256); // also releases the held note
    play(proc, head, ppq, 2 * kBar, holdSuction());
    CHECK(playedCentreHz(proc) == Catch::Approx(parametersCentreHz()).epsilon(0.01));
}

TEST_CASE("Processor-owned Undo/Redo, A/B compare, and Roll Seed work reliably", "[v2][history]") {
    LivecutAudioProcessor proc;
    setParam(proc, livecut::ids::seed, 4.0f);
    proc.pushUndoSnapshot();

    setParam(proc, livecut::ids::seed, 11.0f);
    CHECK(proc.canUndo());

    proc.undo();
    CHECK(proc.getParameterState().getRawParameterValue(livecut::ids::seed)->load() == Catch::Approx(4.0f));
    CHECK(proc.canRedo());

    proc.redo();
    CHECK(proc.getParameterState().getRawParameterValue(livecut::ids::seed)->load() == Catch::Approx(11.0f));

    // A/B slot compare
    CHECK_FALSE(proc.isSlotB());
    proc.toggleAB();
    CHECK(proc.isSlotB());
    setParam(proc, livecut::ids::seed, 15.0f);
    proc.toggleAB();
    CHECK_FALSE(proc.isSlotB());
    CHECK(proc.getParameterState().getRawParameterValue(livecut::ids::seed)->load() == Catch::Approx(11.0f));

    // Roll Seed changes seed to a fresh valid value
    const int before =
        static_cast<int>(std::lround(proc.getParameterState().getRawParameterValue(livecut::ids::seed)->load()));
    proc.rollSeed();
    const int after =
        static_cast<int>(std::lround(proc.getParameterState().getRawParameterValue(livecut::ids::seed)->load()));
    CHECK(after != before);
    CHECK(after >= 1);
    CHECK(after <= 16);
}

TEST_CASE("Mono-to-Stereo bus layout processes cleanly into both stereo output channels", "[v2][buses]") {
    LivecutAudioProcessor proc;
    juce::AudioProcessor::BusesLayout monoToStereo;
    monoToStereo.inputBuses.add(juce::AudioChannelSet::mono());
    monoToStereo.outputBuses.add(juce::AudioChannelSet::stereo());
    CHECK(proc.isBusesLayoutSupported(monoToStereo));
    REQUIRE(proc.setBusesLayout(monoToStereo));

    proc.prepareToPlay(48000.0, 128);
    juce::AudioBuffer<float> buf(2, 128);
    buf.clear();
    for (int i = 0; i < 128; ++i)
        buf.setSample(0, i, 0.5f * std::sin(0.1f * static_cast<float>(i)));

    juce::MidiBuffer midi;
    proc.processBlock(buf, midi);

    double rEnergy = 0.0;
    for (int i = 0; i < 128; ++i)
        rEnergy += static_cast<double>(buf.getSample(1, i)) * buf.getSample(1, i);
    CHECK(rEnergy > 1.0);
}

TEST_CASE("One-drag WAV capture exports a valid stereo 32-bit float WAV file", "[v2][capture]") {
    LivecutAudioProcessor proc;
    setParam(proc, livecut::ids::surface, 1.0f); // Classic
    setParam(proc, livecut::ids::minPhraseBars, 1.0f);
    setParam(proc, livecut::ids::maxPhraseBars, 1.0f);
    proc.prepareToPlay(8000.0, 400);

    TestPlayHead head;
    proc.setPlayHead(&head);
    juce::MidiBuffer midi;
    double ppq = 0.0;
    for (int block = 0; block < 45; ++block) {
        juce::AudioBuffer<float> buf(2, 400);
        for (int s = 0; s < 400; ++s) {
            const float x = 0.35f * std::sin(0.07f * static_cast<float>(block * 400 + s));
            buf.setSample(0, s, x);
            buf.setSample(1, s, -x);
        }
        head.set(120.0, ppq, true);
        proc.processBlock(buf, midi);
        ppq += 400.0 * 120.0 / 60.0 / 8000.0;
    }

    juce::TemporaryFile folder;
    juce::File wavFile;
    REQUIRE(proc.getCaptureService().prepareDragWav("TestPhrase", folder.getFile(), wavFile).wasOk());
    REQUIRE(wavFile.existsAsFile());
    CHECK(wavFile.getSize() > 1024);

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(wavFile));
    REQUIRE(reader != nullptr);
    CHECK(reader->numChannels == 2);
    CHECK(reader->bitsPerSample == 32);
    CHECK(reader->lengthInSamples > 4000);
    wavFile.deleteFile();
}

TEST_CASE("PluginModel and FakeModel expose all studio controls and telemetry", "[v2][ui]") {
    LivecutAudioProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    livecut::PluginModel model(proc);

    CHECK(model.presets().size() >= 32);
    CHECK_FALSE(model.presetName().empty());
    CHECK_FALSE(model.formatValue(livecut::ids::subAnchor).empty());
    CHECK(model.choices(livecut::ids::procedure).size() == 4);

    model.beginGesture(livecut::ids::padX);
    model.setNormalised(livecut::ids::padX, 0.77f);
    model.endGesture(livecut::ids::padX);
    CHECK(model.getNormalised(livecut::ids::padX) == Catch::Approx(0.77f).margin(0.01f));

    lc::ui::FakeModel fake;
    fake.refreshVisuals();
    CHECK(fake.visuals().cutting);
    CHECK(fake.visuals().waveform[0] > 0.0f);
}

TEST_CASE("setStateInformation snaps drifted discrete and boolean normalised host values", "[v2][state]") {
    LivecutAudioProcessor proc;
    auto* attackAlign = proc.getParameterState().getParameter(livecut::ids::attackAlign);
    auto* limiter = proc.getParameterState().getParameter(livecut::ids::limiter);
    auto* padQuantize = proc.getParameterState().getParameter(livecut::ids::padQuantize);
    REQUIRE(attackAlign != nullptr);
    REQUIRE(limiter != nullptr);
    REQUIRE(padQuantize != nullptr);

    // Save state with attackAlign=false (0), padQuantize=Beat (0), limiter=true (1)
    limiter->setValueNotifyingHost(1.0f);
    juce::MemoryBlock saved;
    proc.getStateInformation(saved);

    // Simulate a host / pluginval fuzzing boolean & discrete parameters to unsnapped floats
    attackAlign->setValue(0.39f);
    limiter->setValue(0.62f);
    padQuantize->setValue(0.31f);

    proc.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));

    CHECK(attackAlign->getValue() == Catch::Approx(0.0f).margin(1.0e-5f));
    CHECK(limiter->getValue() == Catch::Approx(1.0f).margin(1.0e-5f));
    CHECK(padQuantize->getValue() == Catch::Approx(0.0f).margin(1.0e-5f));
}

TEST_CASE("Presets keep the processing configuration unless they name it", "[v2][presets]") {
    LivecutAudioProcessor proc;
    const auto& presets = proc.getPresets();
    const int cutBreaks = presets.indexOf("Cut Breaks");
    const int syncopated = presets.indexOf("Syncopated Reverse");    // names "mode": "Studio"
    const int spectralSmear = presets.indexOf("Spectral Smear Pad"); // names resonanceSpectralEnabled
    REQUIRE(cutBreaks >= 0);
    REQUIRE(syncopated >= 0);
    REQUIRE(spectralSmear >= 0);

    setParam(proc, livecut::ids::mode, 1.0f);
    setParam(proc, livecut::ids::resonanceSpectralEnabled, 1.0f);
    proc.setCurrentProgram(cutBreaks);
    CHECK(parameter(proc, livecut::ids::mode) > 0.5f);
    CHECK(parameter(proc, livecut::ids::resonanceSpectralEnabled) > 0.5f);
    CHECK(parameter(proc, livecut::ids::subAnchor) == Catch::Approx(95.0f));

    setParam(proc, livecut::ids::mode, 0.0f);
    setParam(proc, livecut::ids::resonanceSpectralEnabled, 0.0f);
    proc.setCurrentProgram(syncopated);
    CHECK(parameter(proc, livecut::ids::mode) > 0.5f);
    CHECK(parameter(proc, livecut::ids::resonanceSpectralEnabled) < 0.5f);
    proc.setCurrentProgram(spectralSmear);
    CHECK(parameter(proc, livecut::ids::mode) > 0.5f);
    CHECK(parameter(proc, livecut::ids::resonanceSpectralEnabled) > 0.5f);
}

TEST_CASE("A host program change applies a preset's processing mode", "[v2][presets]") {
    juce::ScopedJuceInitialiser_GUI gui;
    LivecutAudioProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    TestPlayHead head;
    proc.setPlayHead(&head);
    head.set(120.0, 0.0, false); // Apply needs a stopped transport
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    buf.clear();
    proc.processBlock(buf, midi);
    REQUIRE(proc.activeMode() == livecut::ProcessingMode::live);

    proc.setCurrentProgram(proc.getPresets().indexOf("Syncopated Reverse"));
    CHECK(proc.activeMode() == livecut::ProcessingMode::studio);
    CHECK(proc.reportedLatencySamples() == 24000);
}

TEST_CASE("Undo and A/B leave the pad's performance alone", "[v2][history]") {
    LivecutAudioProcessor proc;
    livecut::PluginModel model(proc);
    for (const char* id : {livecut::ids::padX, livecut::ids::padY, livecut::ids::padTouch, livecut::ids::padHold,
                           livecut::ids::padProgram}) {
        CHECK(livecut::isPerformanceParameter(id));
        model.beginGesture(id);
        model.setNormalised(id, 1.0f);
        model.endGesture(id);
    }
    CHECK_FALSE(proc.canUndo());

    model.beginGesture(livecut::ids::seed);
    model.setNormalised(livecut::ids::seed, 1.0f);
    model.endGesture(livecut::ids::seed);
    REQUIRE(proc.canUndo());
    setParam(proc, livecut::ids::padX, 0.2f);
    setParam(proc, livecut::ids::padTouch, 1.0f);
    proc.undo();
    CHECK(parameter(proc, livecut::ids::seed) == Catch::Approx(1.0f));
    CHECK(parameter(proc, livecut::ids::padX) == Catch::Approx(0.2f));
    CHECK(parameter(proc, livecut::ids::padTouch) > 0.5f);

    proc.toggleAB();
    setParam(proc, livecut::ids::padY, 0.1f);
    proc.toggleAB();
    CHECK(parameter(proc, livecut::ids::padY) == Catch::Approx(0.1f));
    CHECK(parameter(proc, livecut::ids::padTouch) > 0.5f);
}

TEST_CASE("A burst of nudges on one control is one undo step, each drag its own", "[v2][history]") {
    LivecutAudioProcessor proc;
    livecut::PluginModel model(proc);
    const float start = model.getNormalised(livecut::ids::wet);
    for (int i = 0; i < 5; ++i) {
        model.beginNudge(livecut::ids::wet);
        model.setNormalised(livecut::ids::wet, start - 0.05f * static_cast<float>(i + 1));
        model.endGesture(livecut::ids::wet);
    }
    proc.undo();
    CHECK(model.getNormalised(livecut::ids::wet) == Catch::Approx(start));
    CHECK_FALSE(proc.canUndo());

    for (const float value : {0.2f, 0.4f}) {
        model.beginGesture(livecut::ids::wet);
        model.setNormalised(livecut::ids::wet, value);
        model.endGesture(livecut::ids::wet);
    }
    proc.undo();
    CHECK(model.getNormalised(livecut::ids::wet) == Catch::Approx(0.2f));
}

TEST_CASE("The phrase grid follows the host's meter", "[v2][ui]") {
    LivecutAudioProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    TestPlayHead head;
    proc.setPlayHead(&head);
    livecut::PluginModel model(proc);
    for (const auto& [numerator, denominator, quarters] :
         {std::tuple{7, 8, 3.5}, std::tuple{6, 8, 3.0}, std::tuple{3, 4, 3.0}, std::tuple{4, 4, 4.0}}) {
        head.setMeter(numerator, denominator);
        double ppq = 0.0;
        play(proc, head, ppq, 512);
        model.refreshVisuals();
        CHECK(model.visuals().beatsPerBar == Catch::Approx(quarters));
    }
}

TEST_CASE("Each end of a range slider is its own keyboard and screen-reader control", "[v2][ui]") {
    lc::ui::FakeModel model;
    lc::ui::Context context(model);
    lc::ui::RangeSlider bars(context, "minPhraseBars", "maxPhraseBars", "Phrase Bars");
    bars.setBounds(0.0f, 0.0f, 200.0f, 40.0f);

    std::vector<visage::Frame*> thumbs;
    for (auto* child : bars.children())
        if (dynamic_cast<hba::ui::ParameterControl*>(child) != nullptr)
            thumbs.push_back(child);
    REQUIRE(thumbs.size() == 2);
    auto& low = dynamic_cast<hba::ui::ParameterControl&>(*thumbs[0]);
    auto& high = dynamic_cast<hba::ui::ParameterControl&>(*thumbs[1]);
    CHECK(low.parameterKey() == std::string_view("minPhraseBars"));
    CHECK(high.parameterKey() == std::string_view("maxPhraseBars"));
    CHECK(thumbs[0]->name() == "Phrase Bars Min");
    CHECK(thumbs[1]->name() == "Phrase Bars Max");
    CHECK(thumbs[0]->acceptsKeystrokes());
    CHECK(thumbs[1]->acceptsKeystrokes());
    CHECK(thumbs[0]->ignoresMouseEvents());
    CHECK(low.valueText() == model.formatValue("minPhraseBars"));

    // An arrow moves a stepped end by at least one whole value, and never past the other end.
    const visage::KeyEvent up(visage::KeyCode::Up, 0, true);
    CHECK(thumbs[0]->keyPress(up));
    CHECK(model.getReal("minPhraseBars") == Catch::Approx(2.0f));
    low.setFromNormalised(1.0f);
    CHECK(model.getReal("minPhraseBars") == Catch::Approx(model.getReal("maxPhraseBars")));
    high.setFromNormalised(0.0f);
    CHECK(model.getReal("maxPhraseBars") == Catch::Approx(model.getReal("minPhraseBars")));
}
