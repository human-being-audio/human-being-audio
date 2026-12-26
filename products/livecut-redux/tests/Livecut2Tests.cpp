// SPDX-License-Identifier: GPL-3.0-or-later

#include "ProcessorTestSupport.h"
#include "OutputMixer.h"
#include "PluginProcessor.h"
#include "engine/Primitives.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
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

TEST_CASE("Sub Anchor leaves an uncut pattern flat at every Mix", "[v2][sub-anchor]") {
    const auto rate = GENERATE(44100.0, 48000.0, 192000.0);
    const auto anchorHz = GENERATE(0.0f, 50.0f, 100.0f, 110.0f, 200.0f);
    const auto wet = GENERATE(0.0f, 0.25f, 0.5f, 0.75f, 1.0f);
    for (const double hz : {25.0, 40.0, 50.0, 60.0, 80.0, 100.0, 110.0, 140.0, 200.0, 400.0, 1000.0, 5000.0, 15000.0}) {
        CAPTURE(rate, anchorHz, wet, hz);
        livecut::OutputMixer mixer;
        mixer.prepare(rate, wet, 0.0f, anchorHz, false);
        const double step = 2.0 * std::numbers::pi * hz / rate;
        const int settle = static_cast<int>(0.2 * rate);
        const int measured = static_cast<int>(std::lround(std::round(0.2 * hz) * rate / hz));
        double re = 0.0, im = 0.0;
        bool centred = true;
        for (int i = 0; i < settle + measured; ++i) {
            const auto x = static_cast<float>(0.5 * std::sin(step * i));
            float left = x, right = x;
            mixer.process(x, x, left, right);
            centred = centred && left == right;
            if (i >= settle) {
                re += static_cast<double>(left) * std::sin(step * i);
                im += static_cast<double>(left) * std::cos(step * i);
            }
        }
        const double db = 20.0 * std::log10(4.0 * std::hypot(re, im) / measured);
        CHECK(centred);
        CHECK(std::abs(db) < 0.05);
    }
}

TEST_CASE("Mix 0 is the input itself with Sub Anchor on, and leaving it eases the phase over", "[v2][sub-anchor]") {
    constexpr double kRate = 48000.0;
    const double step = 2.0 * std::numbers::pi * 110.0 / kRate;
    livecut::OutputMixer mixer;
    mixer.prepare(kRate, 0.0f, 0.0f, 110.0f, false);
    float before = 0.0f, furthest = 0.0f, fromInput = 0.0f;
    for (int i = 0; i < 36000; ++i) {
        if (i == 12000)
            mixer.setTargets(0.5f, 0.0f, 110.0f, false);
        if (i == 24000)
            mixer.setTargets(0.0f, 0.0f, 110.0f, false);
        const auto x = static_cast<float>(std::sin(step * i));
        float left = x, right = x;
        mixer.process(x, x, left, right);
        if (i < 12000 || i >= 24000 + 960 + 480) // Mix's 20 ms, then Sub Anchor's 10
            fromInput = std::max(fromInput, std::abs(left - x));
        furthest = std::max(furthest, std::abs(left - before));
        before = left;
    }
    CHECK(fromInput == 0.0f);
    CHECK(furthest < 2.0 * step); // the tone's own steepest step is `step`
}

TEST_CASE("Sub Anchor switches on and off alike at every Mix", "[v2][sub-anchor]") {
    livecut::OutputMixer cuts, blend;
    cuts.prepare(48000.0, 1.0f, 0.0f, 0.0f, false);
    blend.prepare(48000.0, 0.25f, 0.0f, 0.0f, false);
    float apart = 0.0f;
    for (int i = 0; i < 36000; ++i) {
        if (i % 12000 == 0) {
            const float anchorHz = i == 12000 ? 110.0f : 0.0f;
            cuts.setTargets(1.0f, 0.0f, anchorHz, false);
            blend.setTargets(0.25f, 0.0f, anchorHz, false);
        }
        const auto x = static_cast<float>(std::sin(2.0 * std::numbers::pi * 110.0 * i / 48000.0));
        float a = x, b = x, unused = x;
        cuts.process(x, x, a, unused);
        unused = x;
        blend.process(x, x, b, unused);
        apart = std::max(apart, std::abs(a - b));
    }
    CHECK(apart < 1.0e-5f);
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

TEST_CASE("The limiter plays the curve the Output page draws", "[v2][limiter]") {
    livecut::OutputMixer mixer;
    mixer.prepare(48000.0, 1.0f, 0.0f, 0.0f, true);
    for (const float x : {0.5f, 0.9f, 1.5f, 4.0f, -2.0f}) {
        float left = x, right = x;
        mixer.process(0.0f, 0.0f, left, right);
        const auto drawn =
            hba::dsp::softClip(static_cast<double>(x), livecut::engine::kLimiterKnee, livecut::engine::kLimiterCeiling);
        CHECK(left == Catch::Approx(drawn).margin(1.0e-6));
        CHECK(right == left);
    }
}

TEST_CASE("The output smoothers play JUCE's linear SmoothedValue bit for bit", "[v2][smoothing]") {
    const auto sampleRate = GENERATE(44100.0, 48000.0, 96000.0, 192000.0);
    const auto seconds = GENERATE(0.0, 0.002, 0.01, 0.02);
    livecut::engine::LinearSmoother ours{1.0f};
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> juces{1.0f};
    ours.reset(sampleRate, seconds);
    juces.reset(sampleRate, seconds);

    juce::Random random{static_cast<juce::int64>(sampleRate + seconds * 1.0e6)};
    float target = 1.0f;
    for (int event = 0; event < 400; ++event) {
        switch (random.nextInt(6)) {
        case 0:
            target = random.nextFloat();
            break;
        case 1:
            target = juce::Decibels::decibelsToGain(random.nextFloat() * 48.0f - 24.0f);
            break;
        case 2: // within JUCE's tolerance: ignored by both
            target = std::nextafter(target, 2.0f);
            break;
        case 3: // the same target again
            break;
        case 4:
            target = static_cast<float>(random.nextInt(2));
            break;
        default:
            ours.reset(sampleRate, seconds);
            juces.reset(sampleRate, seconds);
            break;
        }
        if (random.nextInt(8) == 0) {
            ours.setCurrentAndTargetValue(target);
            juces.setCurrentAndTargetValue(target);
        } else {
            ours.setTargetValue(target);
            juces.setTargetValue(target);
        }
        for (int i = random.nextInt(1500); i >= 0; --i)
            REQUIRE(std::bit_cast<std::uint32_t>(ours.getNextValue()) ==
                    std::bit_cast<std::uint32_t>(juces.getNextValue()));
    }
}

TEST_CASE("All 32 factory presets load cleanly and produce finite stereo audio", "[v2][presets]") {
    auto procStorage = std::make_unique<LivecutAudioProcessor>();
    auto& proc = *procStorage;
    proc.prepareToPlay(48000.0, 256);

    const auto& bank = proc.getPresets().all();
    REQUIRE(bank.size() >= 32);
    // The host's programs are the factory presets alone; the player's own follow them in the bank.
    REQUIRE(proc.getNumPrograms() == static_cast<int>(hba::product::programs.size()));

    TestPlayHead head;
    proc.setPlayHead(&head);
    juce::MidiBuffer midi;

    // Programs are in presets/programs.txt's order (which CMake writes into hba::product::programs), not the bank's.
    for (int i = 0; i < proc.getNumPrograms(); ++i) {
        const std::string name(hba::product::programs[static_cast<std::size_t>(i)]);
        CHECK(proc.getProgramName(i).toStdString() == name);
        proc.setCurrentProgram(i);
        CHECK(proc.getCurrentProgram() == i);
        CHECK(proc.getPresets().indexOf(name) >= 0);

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

TEST_CASE("Mono-to-Stereo bus layout processes cleanly into both stereo output channels", "[v2][buses]") {
    auto procStorage = std::make_unique<LivecutAudioProcessor>();
    auto& proc = *procStorage;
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
    auto procStorage = std::make_unique<LivecutAudioProcessor>();
    auto& proc = *procStorage;
    const int preset = GENERATE(0, 1, 2);
    if (preset == 2)
        proc.presets.load(proc.presets.indexOf("Phrase Player"));
    if (preset == 0) {
        useClassicSurface(proc);
        setParam(proc, "phraseMin", 1.0f);
        setParam(proc, "phraseMax", 1.0f);
    }
    const int phraseFrames = (preset == 2 ? 4 : 1) * 16000;
    proc.prepareToPlay(8000.0, 400);

    TestPlayHead head;
    proc.setPlayHead(&head);
    juce::MidiBuffer midi;
    double ppq = 0.0;
    for (int block = 0; block < phraseFrames / 400 + 5; ++block) {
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
    CHECK(reader->lengthInSamples == phraseFrames);
    wavFile.deleteFile();
}

TEST_CASE("setStateInformation snaps drifted discrete and boolean normalised host values", "[v2][state]") {
    auto procStorage = std::make_unique<LivecutAudioProcessor>();
    auto& proc = *procStorage;
    auto* attackAlign = proc.getParameterState().getParameter("attackAlign");
    auto* limiter = proc.getParameterState().getParameter("limiter");
    auto* padQuantize = proc.getParameterState().getParameter("quantize");
    REQUIRE(attackAlign != nullptr);
    REQUIRE(limiter != nullptr);
    REQUIRE(padQuantize != nullptr);

    // Save state with attackAlign=false (0), padQuantize=Beat (0), limiter=true (1)
    attackAlign->setValueNotifyingHost(0.0f);
    padQuantize->setValueNotifyingHost(0.0f);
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

TEST_CASE("A host program change applies a preset's processing mode", "[v2][presets]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto procStorage = std::make_unique<LivecutAudioProcessor>();
    auto& proc = *procStorage;
    proc.prepareToPlay(48000.0, 256);
    TestPlayHead head;
    proc.setPlayHead(&head);
    head.set(120.0, 0.0, false); // Apply needs a stopped transport
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    buf.clear();
    proc.processBlock(buf, midi);
    REQUIRE(proc.activeMode() == livecut::ProcessingMode::live);

    const auto& programs = hba::product::programs;
    const auto program = std::find(programs.begin(), programs.end(), "Syncopated Reverse");
    REQUIRE(program != programs.end());
    proc.setCurrentProgram(static_cast<int>(program - programs.begin()));
    CHECK(proc.activeMode() == livecut::ProcessingMode::studio);
    CHECK(proc.reportedLatencySamples() == 24000);
}

TEST_CASE("The telemetry's bar follows the host's meter", "[v2][telemetry]") {
    auto procStorage = std::make_unique<LivecutAudioProcessor>();
    auto& proc = *procStorage;
    proc.prepareToPlay(48000.0, 256);
    TestPlayHead head;
    proc.setPlayHead(&head);
    for (const auto& [numerator, denominator, quarters] :
         {std::tuple{7, 8, 3.5}, std::tuple{6, 8, 3.0}, std::tuple{3, 4, 3.0}, std::tuple{4, 4, 4.0}}) {
        head.setMeter(numerator, denominator);
        double ppq = 0.0;
        play(proc, head, ppq, 512);
        CHECK(proc.telemetry.read().beatsPerBar == Catch::Approx(quarters));
    }
}
