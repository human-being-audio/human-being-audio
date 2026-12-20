// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"
#include "ProcessorTestSupport.h"
#include "engine/AllocationCounter.h"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace
{
constexpr double rate = 8000.0;
constexpr int studioLatency = 4000, barFrames = 16000;
using Stereo = std::array<std::vector<float>, 2>;

struct FractureHead final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override { return position; }
    void at (int frame, double bpm = 120.0, double beats = -1.0)
    {
        if (beats < 0.0)
            beats = frame / 4000.0;
        position.setIsPlaying (true);
        position.setBpm (bpm);
        position.setTimeSignature (TimeSignature { 4, 4 });
        position.setPpqPosition (beats);
        position.setPpqPositionOfLastBarStart (std::floor (beats / 4.0) * 4.0);
        position.setBarCount (static_cast<std::int64_t> (std::floor (beats / 4.0)));
    }
    PositionInfo position;
};

void set (LivecutAudioProcessor& processor, const char* id, float value)
{
    auto* parameter = processor.getParameterState().getParameter (id);
    REQUIRE (parameter != nullptr);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

void configure (LivecutAudioProcessor& processor, bool studio, float family)
{
    set(processor, "mode", studio ? 1.0f : 0.0f);
    set(processor, "procedure", family == 1.0f ? 6.0f : 7.0f);
    set(processor, "declick", 0.0f);
    set(processor, "warpSlices", 1.0f);
    set(processor, "phraseMin", 1.0f);
    set(processor, "phraseMax", 1.0f);
    set(processor, "panMin", 0.0f);
    set(processor, "panMax", 0.0f);
    set(processor, "tapeLayout", static_cast<float>(lc::TapeLayout::cycle));
    set(processor, "tapeStart", 1.0f);
    set(processor, "tapeEnd", .2f);
    set(processor, "shiftOn", 1.0f);
    set(processor, "shiftMode", 1.0f);
    set(processor, "shiftHz", 173.0f);
    set(processor, "shiftEnv", 70.0f);
    set(processor, "shiftRepeat", -90.0f);
}

float input (int frame, int channel)
{
    const auto phase = static_cast<double> (frame);
    const auto pulse = frame % 1000 < 48 ? .7 : .2;
    return static_cast<float> (pulse * std::sin (phase * (channel == 0 ? .71 : .53))
                               + .1 * std::cos (phase * .037));
}

void fill (juce::AudioBuffer<float>& buffer, int first)
{
    for (int channel = 0; channel < 2; ++channel)
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
            buffer.setSample (channel, sample, input (first + sample, channel));
}

void append (Stereo& result, const juce::AudioBuffer<float>& buffer)
{
    for (std::size_t channel = 0; channel < result.size(); ++channel)
        result[channel].insert (result[channel].end(), buffer.getReadPointer (static_cast<int> (channel)),
                                buffer.getReadPointer (static_cast<int> (channel)) + buffer.getNumSamples());
}
} // namespace

TEST_CASE("Switching Cut Breaks to Flip keeps bar attacks and resequences the spaces between them",
          "[performance][processor][flip]") {
    FractureHead head;

    const bool anchored = GENERATE(false, true);
    LivecutAudioProcessor flip, reference;
    constexpr int block = 128;
    for (auto* p : {&flip, &reference}) {
        p->presets.load(p->presets.indexOf("Cut Breaks"));
        set(*p, "procedure", static_cast<float>(lc::Procedure::flip));
        if (!anchored)
            set(*p, "subAnchor", 0);
        if (p == &reference)
            set(*p, "flipChance", 0);
        p->prepareToPlay(rate, block);
        p->setPlayHead(&head);
    }
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> wet(2, block), source(2, block);
    double attackError = 0, attack = 0, change = 0, energy = 0, output = 0;
    for (int at = 0; at < 4 * barFrames; at += block) {
        head.at(at);
        fill(source, at);
        wet.makeCopyOf(source);
        reference.processBlock(source, midi);
        flip.processBlock(wet, midi);
        for (int i = 0; i < block; ++i) {
            for (int ch = 0; ch < 2; ++ch) {
                const double a = source.getSample(ch, i), b = wet.getSample(ch, i);
                if ((at + i) % (barFrames / 4) < 400) {
                    attackError += (a - b) * (a - b);
                    attack += a * a;
                }
                change += (a - b) * (a - b);
                energy += a * a;
                output += b * b;
            }
        }
    }
    CHECK(flip.getDisplayState().fractureVoices.load() == 0);
    // The 95 Hz crossover retains filter state from the previous edit.
    REQUIRE(attack > 0);
    if (anchored)
        CHECK(attackError / attack < .001);
    else
        CHECK(attackError == 0);
    CHECK(change > .02 * energy);
    CHECK(output > .7 * energy);
    CHECK(output < 1.3 * energy);
}

TEST_CASE("Recent Bars names the procedure that starts on each bar line", "[fracture][processor][capture]") {
    FractureHead head;
    LivecutAudioProcessor processor;
    useLayoutDefaults(processor);
    configure(processor, false, 1.0f);
    constexpr int block = 128;
    static_assert(barFrames % block == 0);
    processor.prepareToPlay(rate, block);
    processor.setPlayHead(&head);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, block);
    constexpr std::array modes{lc::Procedure::cutProc11, lc::Procedure::flip, lc::Procedure::tape,
                               lc::Procedure::warpCut};
    int frame = 0;
    for (const auto mode : modes) {
        set(processor, "procedure", static_cast<float>(mode));
        for (int offset = 0; offset < barFrames; offset += block) {
            head.at(frame);
            fill(buffer, frame);
            processor.processBlock(buffer, midi);
            frame += block;
        }
    }

    const auto bars = processor.getCaptureService().bars().snapshotBars();
    REQUIRE(bars.size() == modes.size());
    for (std::size_t i = 0; i < modes.size(); ++i) {
        CAPTURE(i);
        CHECK(bars[i].hostBar == static_cast<std::int64_t>(i));
        CHECK(bars[i].procedure == static_cast<std::uint8_t>(modes[i]));
    }
}

TEST_CASE("Flip starts on the first Live hit and matches Studio after its look-ahead",
          "[fracture][processor][waiting]") {
    const auto render = [](bool studio) {
        LivecutAudioProcessor processor;
        useLayoutDefaults(processor);
        configure(processor, studio, 1.f);
        set(processor, "shiftOn", 0.f);
        set(processor, "flipChance", 1.f);
        processor.prepareToPlay(rate, 137);
        FractureHead head;
        processor.setPlayHead(&head);
        juce::MidiBuffer midi;
        Stereo samples;
        const int latency = studio ? studioLatency : 0;
        for (int frame = 0; frame < barFrames + latency;) {
            const int n = std::min(137, barFrames + latency - frame);
            juce::AudioBuffer<float> buffer(2, n);
            fill(buffer, frame);
            head.at(frame);
            processor.processBlock(buffer, midi);
            append(samples, buffer);
            frame += n;
        }
        for (auto& channel : samples)
            channel.erase(channel.begin(), channel.begin() + latency);
        return samples;
    };
    const auto live = render(false);
    CHECK(live == render(true));
    bool original = true, edited = false;
    for (int i = 0; i < barFrames; ++i) {
        const bool same = live[0][static_cast<std::size_t>(i)] == input(i, 0);
        if (i % (barFrames / 4) < 400)
            original &= same;
        else if (i >= barFrames / 4)
            edited |= !same;
    }
    CHECK(original);
    CHECK(edited);
}

TEST_CASE ("Studio Tape and Frequency render their original delayed setting and tempo contexts", "[fracture][processor][contexts]")
{
    LivecutAudioProcessor live, studio;
    useClassicSurface (live);
    useClassicSurface (studio);
    for (auto* processor : { &live, &studio })
    {
        configure (*processor, processor == &studio, 2.0f);
        set(*processor, "mix", .65f);
        set(*processor, "output", -3.0f);
        set(*processor, "filterOn", 1.0f);
        set(*processor, "filterCutoff", 1100.0f);
        processor->prepareToPlay (rate, 137);
    }
    FractureHead liveHead, studioHead;
    live.setPlayHead (&liveHead);
    studio.setPlayHead (&studioHead);
    juce::MidiBuffer midi;
    Stereo expected, delayed;
    double beats = 0.0;
    for (int frame = 0; frame < 28000;)
    {
        const auto count = std::min (137, 28000 - frame);
        const auto bpm = frame < 10000 ? 120.0 : 83.0;
        liveHead.at (frame, bpm, beats);
        studioHead.at (frame, bpm, beats);
        if (frame == 137 * 19)
            for (auto* processor : { &live, &studio })
            {
                set(*processor, "tapeEnd", .8f);
                set(*processor, "tapeCurve", 0.0f);
                set(*processor, "shiftMode", 0.0f);
                set(*processor, "shiftHz", -137.0f);
                set(*processor, "shiftEnv", 123.0f);
            }
        juce::AudioBuffer<float> buffer (2, count);
        fill (buffer, frame);
        juce::AudioBuffer<float> other (buffer);
        live.processBlock (buffer, midi);
        studio.processBlock (other, midi);
        append (expected, buffer);
        append (delayed, other);
        beats += count * bpm / 60.0 / rate;
        frame += count;
    }
    for (std::size_t channel = 0; channel < expected.size(); ++channel)
    {
        CHECK (std::all_of (delayed[channel].begin(), delayed[channel].begin() + studioLatency,
                           [] (float sample) { return sample == 0.0f; }));
        CHECK (std::memcmp (delayed[channel].data() + studioLatency, expected[channel].data(),
                            24000 * sizeof (float)) == 0);
    }
    CHECK (live.getDisplayState().fractureFamily.load() == livecut::engine::FractureProcedure::tapeCut);
    CHECK (studio.getDisplayState().fractureFamily.load() == livecut::engine::FractureProcedure::tapeCut);
    CHECK (studio.getDisplayState().fractureState.load() != livecut::engine::FractureState::sourceLost);
    CHECK (studio.getDisplayState().fractureState.load() != livecut::engine::FractureState::contextUnavailable);
}

TEST_CASE ("Fracture Hold retains the post Frequency wet chain and Capture retains the heard output", "[fracture][processor][hold][capture]")
{
    const auto studio = GENERATE (false, true);
    const auto family = GENERATE (1.0f, 2.0f);
    const auto latency = studio ? studioLatency : 0;
    const auto phraseFrames = family == 1.0f ? 4 * barFrames : barFrames;
    const auto total = latency + phraseFrames + 8800;
    LivecutAudioProcessor processor, wetReference, unmodulated;
    useLayoutDefaults(processor);
    useLayoutDefaults(wetReference);
    useLayoutDefaults(unmodulated);
    for (auto* candidate : { &processor, &wetReference, &unmodulated })
        configure (*candidate, studio, family);
    set(processor, "mix", .35f);
    set(processor, "output", -6.0f);
    set(unmodulated, "shiftOn", 0.0f);
    for (auto* candidate : { &processor, &wetReference, &unmodulated })
        candidate->prepareToPlay (rate, 137);
    FractureHead head, wetHead, unmodulatedHead;
    processor.setPlayHead (&head);
    wetReference.setPlayHead (&wetHead);
    unmodulated.setPlayHead (&unmodulatedHead);
    juce::MidiBuffer midi;
    Stereo heard, wet;
    livecut::PhraseCapture::Lease captured;
    double frequencyDifference = 0.0;
    std::size_t allocations = 0;
    for (int frame = 0; frame < total;)
    {
        if (frame == phraseFrames) {
            set(processor, "hold", 1.0f);
            // Heard Hold must retain the already effected wet phrase even
            // when the live chain's Frequency control is subsequently disabled.
            set(processor, "shiftOn", 0.0f);
        }
        if (frame == latency + phraseFrames)
            captured = processor.getCaptureService().rolling().acquireLatest();
        const auto boundary = frame < phraseFrames             ? phraseFrames
                              : frame < latency + phraseFrames ? latency + phraseFrames
                                                               : total;
        const auto count = std::min (137, boundary - frame);
        head.at (frame);
        wetHead.at (frame);
        unmodulatedHead.at (frame);
        juce::AudioBuffer<float> buffer (2, count);
        fill (buffer, frame);
        juce::AudioBuffer<float> reference (buffer), neutral (buffer);
        {
            const livecut::engine::testing::AllocationCounter counter;
            processor.processBlock (buffer, midi);
            wetReference.processBlock (reference, midi);
            unmodulated.processBlock (neutral, midi);
            allocations += counter.count();
        }
        for (int channel = 0; channel < 2; ++channel)
            for (int sample = 0; sample < count; ++sample)
                if (frame + sample >= latency && frame + sample < latency + phraseFrames)
                    frequencyDifference += std::abs (reference.getSample (channel, sample) - neutral.getSample (channel, sample));
        append (heard, buffer);
        append (wet, reference);
        frame += count;
    }
    CHECK (processor.getDisplayState().hold.load() == livecut::engine::WetHold::State::held);
    CHECK (frequencyDifference > 1.0);
    const auto gain = juce::Decibels::decibelsToGain (-6.0f);
    for (std::size_t channel = 0; channel < heard.size(); ++channel)
    {
        constexpr int phase = 8424;
        const auto dry = input(phraseFrames + phase, static_cast<int>(channel));
        const auto held = wet[channel][static_cast<std::size_t> (latency + phase)];
        const auto expected = (dry + .35f * (held - dry)) * gain;
        CHECK_THAT(heard[channel][static_cast<std::size_t>(latency + phraseFrames + phase)],
                   Catch::Matchers::WithinAbs(expected, 1.0e-5));
        REQUIRE (captured);
        REQUIRE(captured.channel(channel).size() == static_cast<std::size_t>(phraseFrames));
        CHECK(std::memcmp(captured.channel(channel).data(), heard[channel].data() + latency,
                          static_cast<std::size_t>(phraseFrames) * sizeof(float)) == 0);
    }
    CHECK (allocations == 0);
}

TEST_CASE ("Zero speed Tape reaches the processor output as silence rather than held input", "[fracture][processor][tape-zero]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    configure (processor, false, 2.0f);
    set(processor, "tapeStart", 0.0f);
    set(processor, "tapeEnd", 0.0f);
    processor.prepareToPlay (rate, 137);
    FractureHead head;
    processor.setPlayHead (&head);
    juce::MidiBuffer midi;
    bool silent = true;
    for (int frame = 0; frame < 4000;)
    {
        const auto count = std::min (137, 4000 - frame);
        juce::AudioBuffer<float> buffer (2, count);
        fill (buffer, frame);
        head.at (frame);
        processor.processBlock (buffer, midi);
        silent &= buffer.getMagnitude (0, count) == 0.0f;
        frame += count;
    }
    CHECK (silent);
    CHECK (processor.getDisplayState().fractureFamily.load() == livecut::engine::FractureProcedure::tapeCut);
    CHECK (processor.getDisplayState().fractureTapeSpeed.load() == 0.0);
}

TEST_CASE("The Phrase Player preset changes only the four answering beats and preserves every attack",
          "[plugin][performance]") {
    FractureHead head;
    auto player = std::make_unique<LivecutAudioProcessor>();
    auto clean = std::make_unique<LivecutAudioProcessor>();
    for (auto* p : {player.get(), clean.get()}) {
        const int preset = p->presets.indexOf("Phrase Player");
        REQUIRE(preset >= 0);
        p->presets.load(preset);
    }
    set(*clean, "macro1", 0);
    constexpr int frames = 128;
    for (auto* p : {player.get(), clean.get()}) {
        p->prepareToPlay(rate, frames);
        p->setPlayHead(&head);
    }
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> a(2, frames), b(2, frames);
    std::array<int, 16> changes{};
    int attacked = 0;
    for (int start = 0; start < barFrames * 4; start += frames) {
        head.at(start);
        fill(a, start);
        b.makeCopyOf(a);
        player->processBlock(a, midi);
        clean->processBlock(b, midi);
        for (int i = 0; i < frames; ++i) {
            const auto at = start + i;
            if (a.getSample(0, i) == b.getSample(0, i) && a.getSample(1, i) == b.getSample(1, i))
                continue;
            ++changes[static_cast<std::size_t>(at / 4000)];
            if (at % 4000 < 160)
                ++attacked;
        }
    }
    CHECK(attacked == 0);
    for (std::size_t i = 0; i < changes.size(); ++i) {
        CAPTURE(i, changes[i]);
        if (i == 3 || i == 7 || i == 9 || i == 15)
            CHECK(changes[i] > 100);
        else
            CHECK(changes[i] == 0);
    }
    const auto bars = player->getCaptureService().bars().snapshotBars();
    REQUIRE_FALSE(bars.empty());
    CHECK(lc::choices::captureName(bars.front().procedure) == "Phrase");
}

TEST_CASE("Changing modes in a running break never opens grain tails on either strip", "[performance][processor]") {
    const auto phrase = GENERATE(true, false);
    auto run = [phrase](float grainMix, float pitch) {
        auto processor = std::make_unique<LivecutAudioProcessor>();
        processor->presets.load(processor->presets.indexOf(phrase ? "Phrase Player" : "Cut Breaks"));
        set(*processor, "grainMix", grainMix);
        set(*processor, "grainPitch", pitch);
        set(*processor, "grainPan", pitch > 0 ? 1.f : 0.f);
        set(*processor, "grainActivity", 1.f);
        set(*processor, "grainDensity", 4.f);
        set(*processor, "grainSpread", 250.f);
        processor->prepareToPlay(rate, 128);
        FractureHead head;
        processor->setPlayHead(&head);
        juce::MidiBuffer midi;
        Stereo output;
        for (int bar = 0; bar < 4; ++bar) {
            constexpr int classic[] = {0, 6, 7, 6}, player[] = {4, 10, 11, 10};
            set(*processor, phrase ? "gesture" : "procedure", static_cast<float>(phrase ? player[bar] : classic[bar]));
            for (int i = 0; i < barFrames; i += 128) {
                juce::AudioBuffer<float> audio(2, 128);
                head.at(bar * barFrames + i);
                fill(audio, bar * barFrames + i);
                processor->processBlock(audio, midi);
                append(output, audio);
            }
        }
        return output;
    };
    const auto dry = run(0, 0);
    CHECK(run(0, 1200) == dry);
    CHECK(run(1, 1200) != dry);
}

TEST_CASE("Live Slice bins match the stereo host buffer after both latency stages", "[processor][slice-output]") {
    const bool spectral = GENERATE(false, true);
    const bool studio = GENERATE(false, true);
    CAPTURE(studio, spectral);
    FractureHead head;
    LivecutAudioProcessor processor;
    useLayoutDefaults(processor);
    configure(processor, studio, 1.f);
    set(processor, "flipChance", 1.f);
    set(processor, "spectral", spectral ? 1.f : 0.f);
    set(processor, "spectralMix", 0.f);
    set(processor, "mix", .73f);
    set(processor, "gate", .65f);
    set(processor, "sliceAttack", 11.f);
    processor.setNonRealtime(true);
    processor.prepareToPlay(rate, 137);
    processor.setPlayHead(&head);
    const int latency = processor.getLatencySamples();
    REQUIRE(latency >= (studio ? studioLatency : 0) + (spectral ? 1 : 0));
    juce::MidiBuffer midi;
    constexpr int beat = barFrames / 4;
    std::array<float, lc::SliceWave::bins> peaks{};
    for (int first = 0; first < barFrames + latency; first += 137) {
        juce::AudioBuffer<float> buffer(2, 137);
        fill(buffer, first);
        head.at(first);
        processor.processBlock(buffer, midi);
        const auto wave = processor.telemetry.read().slice;
        const int heard = first + 136 - latency;
        CAPTURE(first, latency, heard);
        if (heard < 0) {
            CHECK(wave.cursor.frames == 0);
            continue;
        }
        for (int i = 0; i < 137; ++i) {
            const int pos = first + i - latency;
            if (pos < 0)
                continue;
            const auto age = static_cast<std::size_t>(pos % beat);
            if (age == 0)
                peaks.fill(0);
            auto& peak = peaks[age * peaks.size() / beat];
            peak = std::max({peak, std::abs(buffer.getSample(0, i)), std::abs(buffer.getSample(1, i))});
        }
        REQUIRE(wave.cursor.frames == beat);
        REQUIRE(wave.cursor.age == heard % beat);
        REQUIRE(wave.cursor.shaped == (heard % barFrames >= beat));
        REQUIRE(wave.cursor.gateFrames == (wave.cursor.shaped ? 2600 : beat));
        REQUIRE(std::equal(peaks.begin(), peaks.end(), wave.peaks.begin()));
    }
}
