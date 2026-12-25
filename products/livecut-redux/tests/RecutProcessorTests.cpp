// SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginProcessor.h"
#include "ProcessorTestSupport.h"
#include "HostSync.h"
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <catch2/generators/catch_generators.hpp>
#include "engine/AllocationCounter.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <thread>

namespace
{
struct RecutHead final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override { return available ? juce::Optional<PositionInfo> { info } : juce::Optional<PositionInfo> {}; }
    PositionInfo info;
    bool available = true;
    double bpm = 120.0;
    void at (double beats, bool running = true)
    {
        info.setIsPlaying (running);
        info.setBpm(bpm);
        info.setTimeSignature (TimeSignature { 4, 4 });
        info.setPpqPosition (beats);
        info.setPpqPositionOfLastBarStart (std::floor (beats / 4.0) * 4.0);
        info.setBarCount (static_cast<std::int64_t> (std::floor (beats / 4.0)));
    }
};
void setRecut (LivecutAudioProcessor& processor, const char* id, float value)
{
    auto* parameter = processor.getParameterState().getParameter (id);
    REQUIRE (parameter != nullptr);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

TEST_CASE ("Studio capture completes before delayed bar entry across original context splits", "[processor][recut][capture]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useClassicSurface (processor);
    setRecut (processor, "mode", 1.0f);
    setRecut(processor, "mix", 0.0f);
    setRecut(processor, "phraseMin", 1.0f);
    setRecut(processor, "phraseMax", 1.0f);
    processor.prepareToPlay (8000.0, 16000);
    RecutHead head;
    processor.setPlayHead (&head);
    juce::MidiBuffer midi;
    std::vector<float> heard;
    for (const auto& [first, frames] : {std::pair{0, 16000}, std::pair{16000, 11000}}) {
        head.at (first / 4000.0);
        if (first != 0)
            setRecut (processor, "hold", 1.0f);
        juce::AudioBuffer<float> buffer (2, frames);
        for (int i = 0; i < frames; ++i)
        {
            const auto input = static_cast<float> (first + i) / 27000.0f;
            buffer.setSample (0, i, input);
            buffer.setSample (1, i, -input);
        }
        processor.processBlock (buffer, midi);
        heard.insert (heard.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + frames);
    }
    // Complete at physical20000, before the new bar's first sample selects Hold.
    // Original context0 ends exactly on the phrase line at physical20000,
    // offset4000 inside the second host buffer, before its next bar starts.
    CHECK (processor.getDisplayState().hold.load() == livecut::engine::WetHold::State::held);
    auto phrase = processor.getCaptureService().rolling().acquireLatest();
    REQUIRE (phrase);
    REQUIRE (phrase.channel (0).size() == 16000);
    CHECK (std::memcmp (phrase.channel (0).data(), heard.data() + 4000, 16000 * sizeof (float)) == 0);
    phrase = {};
    head.at (6.75, false);
    juce::AudioBuffer<float> stopped (2, 5000);
    stopped.clear();
    processor.processBlock (stopped, midi);
    CHECK_FALSE (processor.getCutter().isCutting());
    CHECK (processor.getCaptureService().rolling().hasLatest());
}

TEST_CASE ("Short loops retain a single Studio fill and do not cross raw transport epochs", "[processor][recut][epochs]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    setRecut (processor, "mode", 1.0f);
    setRecut(processor, "mix", 0.0f);
    processor.prepareToPlay (8000.0, 1000);
    RecutHead head;
    processor.setPlayHead (&head);
    juce::MidiBuffer midi;
    bool exact = true;
    for (int first = 0; first < 12000; first += 1000)
    {
        head.at (0.0); // a 125ms loop, much shorter than the500ms lead
        juce::AudioBuffer<float> buffer (2, 1000);
        for (int i = 0; i < 1000; ++i)
        {
            buffer.setSample (0, i, static_cast<float> (first + i + 1) / 12000.0f);
            buffer.setSample (1, i, 0.0f);
        }
        processor.processBlock (buffer, midi);
        for (int i = 0; i < 1000; ++i)
            exact &= juce::exactlyEqual(buffer.getSample(0, i),
                                        first + i < 4000 ? 0.0f : static_cast<float>(first + i - 4000 + 1) / 12000.0f);
        CHECK (processor.getDisplayState().status.load() != livecut::DisplayState::Status::streamError);
    }
    CHECK (exact);
}

TEST_CASE ("Unsupported preparation gates explicitly and valid reprepare recovers", "[processor][recut][prepare]")
{
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    processor.prepareToPlay (1000.0, 32);
    CHECK (processor.getDisplayState().status.load() == livecut::DisplayState::Status::preparationError);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer (2, 32);
    buffer.clear();
    for (int channel = 0; channel < 2; ++channel)
        juce::FloatVectorOperations::fill (buffer.getWritePointer (channel), .5f, 32);
    processor.processBlock (buffer, midi);
    CHECK (buffer.getMagnitude (0, 32) == 0.0f);
    juce::FloatVectorOperations::fill (buffer.getWritePointer (0), .5f, 32);
    processor.processBlockBypassed (buffer, midi);
    CHECK (buffer.getMagnitude (0, 32) == 0.0f);
    processor.prepareToPlay (8000.0, 32);
    for (int channel = 0; channel < 2; ++channel)
        juce::FloatVectorOperations::fill (buffer.getWritePointer (channel), .5f, 32);
    processor.processBlock (buffer, midi);
    CHECK (buffer.getSample (0, 0) == .5f);
}
}

TEST_CASE("Recut parameters have neutral defaults and Mode is not automatable", "[processor][recut][parameters]") {
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    for (const auto* id : {"mode", "attackAlign", "attackThreshold", "reverse"})
        REQUIRE (processor.getParameterState().getParameter (id) != nullptr);
    CHECK_FALSE(processor.getParameterState().getParameter("mode")->isAutomatable());
    CHECK (processor.getParameterState().getRawParameterValue ("mode")->load() == 0.0f);
    CHECK (processor.getParameterState().getRawParameterValue ("attackAlign")->load() == 0.0f);
    CHECK(processor.getParameterState().getRawParameterValue("reverse")->load() == 0.0f);
}

TEST_CASE ("Studio delays raw dry and unity bypass by exactly half a second", "[processor][recut][latency]")
{
    const auto block = GENERATE (1, 137, 512);
    const auto bypass = GENERATE (false, true);
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    setRecut (processor, "mode", 1.0f);
    setRecut(processor, "mix", bypass ? 1.0f : 0.0f);
    setRecut(processor, "output", bypass ? 12.0f : 0.0f);
    processor.prepareToPlay (8000.0, block);
    REQUIRE (processor.getLatencySamples() == 4000);
    juce::MidiBuffer midi;
    bool exact = true;
    std::size_t allocations = 0;
    for (int done = 0; done < 6000; done += block)
    {
        const auto frames = std::min (block, 6000 - done);
        juce::AudioBuffer<float> buffer (2, frames);
        buffer.clear();
        if (done <= 37 && done + frames > 37)
        {
            buffer.setSample (0, 37 - done, .75f);
            buffer.setSample (1, 37 - done, -.25f);
        }
        {
            const livecut::engine::testing::AllocationCounter counter;
            if (bypass)
                processor.processBlockBypassed (buffer, midi);
            else
                processor.processBlock (buffer, midi);
            allocations += counter.count();
        }
        for (int i = 0; i < frames; ++i)
            exact &= juce::exactlyEqual(buffer.getSample(0, i), done + i == 4037 ? .75f : 0.0f) &&
                     juce::exactlyEqual(buffer.getSample(1, i), done + i == 4037 ? -.25f : 0.0f);
    }
    CHECK (exact);
    CHECK (allocations == 0);
}

TEST_CASE ("Continuous host PPQ preserves the input epoch through a meter-only change", "[processor][recut][meter]")
{
    const auto explicitBars = GENERATE (false, true);
    livecut::StreamResources resources (8000.0, livecut::ProcessingMode::studio);
    std::uint64_t epochCounter = 1;
    RecutHead head;
    const auto context = [&] (double ppq, int meter)
    {
        head.at (ppq);
        head.info.setTimeSignature (juce::AudioPlayHead::TimeSignature { meter, 4 });
        if (explicitBars)
        {
            head.info.setBarCount (static_cast<std::int64_t> (std::floor (ppq / meter)));
            head.info.setPpqPositionOfLastBarStart (std::floor (ppq / meter) * meter);
        }
        else
        {
            head.info.setBarCount ({});
            head.info.setPpqPositionOfLastBarStart ({});
        }
        const auto sync = livecut::hostSync (head.info);
        REQUIRE (sync);
        livecut::RenderContext result;
        result.running = true;
        result.timing = sync->timing;
        result.position = sync->position;
        result.ppq = ppq;
        return result;
    };
    REQUIRE (resources.appendContext (context (8.0, 4), 4000, epochCounter));
    const auto originalEpoch = resources.inputEpoch;
    bool ingested = true;
    for (int i = 0; i < 4000; ++i)
    {
        ingested &= resources.cutter.ingestInputFrame (resources.inputFrame, { 0.0f, 0.0f });
        ingested &= resources.detector.process (resources.inputFrame, 0.0f, 0.0f);
        ++resources.inputFrame;
    }
    REQUIRE (ingested);
    REQUIRE (resources.appendContext (context (9.0, 3), 100, epochCounter));
    CHECK (resources.inputEpoch == originalEpoch);
}

TEST_CASE("A tempo that moves inside a block, or under Input Offset, keeps the input epoch, and a jump starts one",
          "[processor][recut][contexts]") {
    using P = lc::ParamId;
    constexpr double rate = 48000.0;
    constexpr double before = 120.0;
    const auto frames = GENERATE(64, 512, 2048);
    const auto offset = GENERATE(0, 24000, -24000);
    CAPTURE(frames, offset);
    // Whether the block after one that started on beat 9 at 120 bpm, from `beats` past that, opens a new epoch.
    const auto jumps = [&](double beats, double bpm, int nextOffset) {
        // A quarter of a megabyte, and every call of this has its own: on the stack they overflow Windows' 1 MB.
        const auto resources = std::make_unique<livecut::StreamResources>(rate, livecut::ProcessingMode::live);
        std::uint64_t epochs = 1;
        const auto play = [&](double ppq, double tempo, int samples) {
            livecut::RenderContext context;
            context.running = true;
            context.timing = {tempo, 4.0};
            context.ppq = ppq;
            context.position = {static_cast<std::int64_t>(std::floor(ppq / 4.0)), ppq - 4.0 * std::floor(ppq / 4.0)};
            context.inputs.params.set(P::syncSamples, static_cast<float>(samples));
            REQUIRE(resources->appendContext(context, frames, epochs));
            auto ingested = true;
            for (int i = 0; i < frames; ++i)
                ingested &= resources->detector.process(resources->inputFrame++, 0.0f, 0.0f);
            REQUIRE(ingested);
            return resources->inputEpoch;
        };
        const auto first = play(9.0, before, offset);
        return play(9.0 + beats, bpm, nextOffset) != first;
    };
    const auto length = frames / rate / 60.0; // the block's beats at 1 bpm
    CHECK_FALSE(jumps(length * before, before, offset));
    for (const auto bpm : {121.0, 100.0, 140.0, 180.0}) {
        CAPTURE(bpm);
        CHECK_FALSE(jumps(length * before, bpm, offset));               // on the block's last frame
        CHECK_FALSE(jumps(length * 0.5 * (before + bpm), bpm, offset)); // half way through it
        CHECK_FALSE(jumps(length * bpm, bpm, offset));                  // on its second
        CHECK(jumps(length * before - 1.0 / 32.0, bpm, offset));        // round a loop a 128th note long
        CHECK(jumps(length * before + 0.25, bpm, offset));              // a 16th further on
    }
    CHECK(jumps(length * before, before, offset > 0 ? offset - 100 : offset + 100)); // Input Offset itself moved
}

TEST_CASE("Studio stream keeps transport per callback and settings only when they change",
          "[processor][recut][contexts][memory]") {
    livecut::StreamResources studio(48000.0, livecut::ProcessingMode::studio);
    CHECK(studio.timeline.capacity() == 24002);
    CHECK(studio.settingsTimeline.capacity() == 24000 / livecut::StreamResources::exactSettingsFrames + 2);
    CHECK(studio.timeline.allocatedBytes() + studio.settingsTimeline.allocatedBytes() +
              studio.patchTimeline.allocatedBytes() <
          3'500'000);

    // Every callback changes a setting. From exactSettingsFrames frames up, each
    // delayed context renders exactly the settings its own callback recorded;
    // smaller callbacks may take settings recorded less than that many frames
    // later, never an older callback's.
    const auto block = GENERATE(1, 7, 32, 137);
    livecut::StreamResources resources(8000.0, livecut::ProcessingMode::studio);
    const auto latency = resources.baseLatency;
    std::uint64_t epochCounter = 1;
    std::vector<std::uint32_t> recorded;
    std::vector<std::int64_t> callbackStart;
    bool exact = true, ordered = true, consistent = true;
    std::int64_t maximumEarly = 0;
    for (std::uint32_t callback = 0; resources.inputFrame < 4 * latency; ++callback) {
        livecut::RenderContext context;
        context.inputs.params.values[static_cast<std::size_t>(lc::ParamId::seed)] = static_cast<float>(callback);
        context.inputs.wheel = static_cast<float>(callback % 7) / 7.0f;
        REQUIRE(resources.recordPatch({}));
        REQUIRE(resources.appendContext(context, block, epochCounter));
        callbackStart.push_back(resources.inputFrame);
        recorded.insert(recorded.end(), static_cast<std::size_t>(block), callback);
        for (int i = 0; i < block; ++i) {
            const auto physical = resources.inputFrame++;
            const auto rendered = resources.timeline.renderFrame(physical);
            if (!rendered)
                continue;
            REQUIRE(*rendered == resources.nextRender);
            if (!resources.rendering) {
                REQUIRE(resources.beginRendering(*rendered));
                const auto source = recorded[static_cast<std::size_t>(*rendered)];
                const auto seed =
                    static_cast<std::uint32_t>(resources.rendering->context.inputs.params[lc::ParamId::seed]);
                exact &= seed == source;
                ordered &= seed >= source;
                // How far ahead of its own callback this frame's settings were recorded.
                maximumEarly = std::max(maximumEarly, callbackStart[seed] - *rendered);
                consistent &=
                    juce::exactlyEqual(resources.rendering->context.inputs.wheel, static_cast<float>(seed % 7) / 7.0f);
            }
            ++resources.nextRender;
            if (++resources.rendering->offset == resources.rendering->frameCount)
                resources.rendering.reset();
            REQUIRE(resources.retireBefore(resources.nextRender));
        }
    }
    CHECK(ordered);
    CHECK(consistent);
    if (block >= livecut::StreamResources::exactSettingsFrames) {
        CHECK(exact);
        CHECK(resources.settingsTimeline.coalesced() == 0);
    } else
        CHECK(maximumEarly < livecut::StreamResources::exactSettingsFrames);
}

TEST_CASE ("Studio uses original delayed settings and tempo throughout split output buffers", "[processor][recut][contexts]")
{
    const auto swing = GENERATE(0.5f, 0.75f);
    LivecutAudioProcessor live, studio;
    setRecut (studio, "mode", 1.0f);
    for (auto* processor : { &live, &studio })
    {
        setRecut (*processor, "procedure", 1.0f);
        setRecut(*processor, "mix", .5f);
        setRecut(*processor, "output", -6.0f);
        setRecut(*processor, "pitchMin", -700.0f);
        setRecut(*processor, "pitchMax", 900.0f);
        setRecut (*processor, "swing", swing);
        setRecut (*processor, "crusher", 1.0f);
        setRecut(*processor, "bitsMin", 8.0f);
        processor->prepareToPlay (8000.0, 137);
    }
    RecutHead liveHead, studioHead;
    live.setPlayHead (&liveHead);
    studio.setPlayHead (&studioHead);
    juce::MidiBuffer midi;
    std::array<std::vector<float>, 2> expected, actual;
    double ppq = 0.0;
    for (int done = 0; done < 40000; done += 137)
    {
        const auto count = std::min (137, 40000 - done);
        const auto bpm = done < 10000 ? 120.0 : 83.0;
        liveHead.at (ppq);
        studioHead.at (ppq);
        liveHead.info.setBpm (bpm);
        studioHead.info.setBpm (bpm);
        if (done == 137 * 40)
        {
            for (auto* processor : { &live, &studio })
            {
                setRecut(*processor, "mix", .8f);
                setRecut(*processor, "output", 3.0f);
                setRecut (*processor, "accent", 1.0f);
            }
        }
        juce::AudioBuffer<float> input (2, count);
        for (int i = 0; i < count; ++i)
        {
            input.setSample (0, i, std::sin (static_cast<float> (done + i) * .013f));
            input.setSample (1, i, std::cos (static_cast<float> (done + i) * .017f));
        }
        juce::AudioBuffer<float> delayed (input);
        live.processBlock (input, midi);
        studio.processBlock (delayed, midi);
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            expected[channel].insert (expected[channel].end(), input.getReadPointer (static_cast<int> (channel)), input.getReadPointer (static_cast<int> (channel)) + count);
            actual[channel].insert (actual[channel].end(), delayed.getReadPointer (static_cast<int> (channel)), delayed.getReadPointer (static_cast<int> (channel)) + count);
        }
        ppq += count * bpm / 60.0 / 8000.0;
    }
    for (std::size_t channel = 0; channel < 2; ++channel)
    {
        CHECK (std::all_of (actual[channel].begin(), actual[channel].begin() + 4000, [] (float sample) { return sample == 0.0f; }));
        CHECK (std::memcmp (actual[channel].data() + 4000, expected[channel].data(), 36000 * sizeof (float)) == 0);
    }
}

template <typename T>
concept ModeApplyCoordinator = requires (T& processor)
{
    processor.applyRequestedMode();
    processor.activeMode();
    processor.modeState();
};

TEST_CASE ("Mode Apply waits for an observed stop and keeps capture service ownership stable", "[processor][recut][apply]")
{
    [&]<typename T>()
    {
        if constexpr (! ModeApplyCoordinator<T>)
            FAIL ("Safe requested/active mode coordinator is not implemented");
        else
        {
            juce::ScopedJuceInitialiser_GUI gui;
            T processor;
            auto* captureService = &processor.getCaptureService();
            processor.prepareToPlay (8000.0, 32);
            RecutHead head;
            head.at (0.0);
            processor.setPlayHead (&head);
            juce::AudioBuffer<float> buffer (2, 32);
            buffer.clear();
            juce::MidiBuffer midi;
            processor.processBlock (buffer, midi);
            setRecut (processor, "mode", 1.0f);
            processor.applyRequestedMode();
            CHECK (processor.getLatencySamples() == 0);
            CHECK (processor.activeMode() == livecut::ProcessingMode::live);
            CHECK (processor.modeState() == T::ModeState::pendingPlaying);
            head.at (.008, false);
            processor.processBlock (buffer, midi);
            processor.applyRequestedMode();
            CHECK (processor.getLatencySamples() == 4000);
            CHECK (processor.activeMode() == livecut::ProcessingMode::studio);
            CHECK (processor.modeState() == T::ModeState::active);
            CHECK (&processor.getCaptureService() == captureService);
            buffer.clear();
            processor.processBlock (buffer, midi); // fresh stopped evidence in the new configuration
            setRecut (processor, "mode", 0.0f);
            processor.applyRequestedMode();
            CHECK (processor.getLatencySamples() == 0);
            CHECK (processor.activeMode() == livecut::ProcessingMode::live);
        }
    }.template operator()<LivecutAudioProcessor>();
}

TEST_CASE("A Mode Apply rebuilds only the stream: the capture keeps its storage",
          "[processor][recut][apply][capture]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    setRecut(processor, "mix", 0.0f); // the capture keeps the output: the input, as it went in
    setRecut(processor, "phraseMin", 1.0f);
    setRecut(processor, "phraseMax", 1.0f);
    processor.prepareToPlay(8000.0, 64);
    RecutHead head;
    processor.setPlayHead(&head);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, 64);
    double ppq = 0.0;
    const auto play = [&](double seconds, float input, bool running = true) {
        for (int done = 0; done < static_cast<int>(seconds * 8000.0); done += 64) {
            head.at(ppq, running);
            for (int channel = 0; channel < 2; ++channel)
                juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), input, 64);
            processor.processBlock(buffer, midi);
            if (running)
                ppq += 64.0 / 4000.0;
        }
    };
    // Where the latest phrase is kept, and what it holds.
    struct Kept {
        const float* data;
        float front, back;
    };
    const auto latest = [&] {
        const auto lease = processor.getCaptureService().rolling().acquireLatest();
        REQUIRE(lease);
        const auto samples = lease.channel(0);
        REQUIRE(samples.size() == 16000);
        return Kept{samples.data(), samples.front(), samples.back()};
    };
    // A phrase is a bar, two seconds: each completes into the other of the capture's two slots.
    play(2.1, .25f);
    const auto first = latest();
    play(2.0, .25f);
    const auto second = latest();
    REQUIRE(first.data != second.data);

    play(.01, .25f, false);
    setRecut(processor, "mode", 1.0f);
    processor.applyRequestedMode();
    REQUIRE(processor.activeMode() == livecut::ProcessingMode::studio);
    ppq = 0.0;
    play(.5 + 2.1, .5f);
    const auto after = latest();
    // A phrase played after the Apply, in one of the slots there were before it.
    CHECK(after.front == .5f);
    CHECK(after.back == .5f);
    CHECK((after.data == first.data || after.data == second.data));
}

TEST_CASE("Live and Studio both prepare the onset detector, Hold and the capture", "[processor][recut][prepare]") {
    // Eight bars at 121 BPM: a 15.9 s phrase, just inside the 16 s Hold and the capture keep.
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    setRecut(processor, "mix", 0.0f); // the capture keeps the output: the input, as it went in
    setRecut(processor, "phraseMin", 8.0f);
    setRecut(processor, "phraseMax", 8.0f);
    setRecut(processor, "hold", 1.0f);
    processor.prepareToPlay(8000.0, 64);
    RecutHead head;
    head.bpm = 121.0;
    processor.setPlayHead(&head);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, 64);
    const auto phraseFrames = 32.0 * 60.0 / head.bpm * 8000.0;
    std::int64_t frame = 0;
    float level = .3f; // each mode's own input, to tell its phrase from the other's
    const auto input = [&](std::int64_t at) { return level * std::sin(.031f * static_cast<float>(at)); };
    const auto play = [&](double seconds, bool running = true) {
        bool held = false;
        for (int done = 0; done < static_cast<int>(seconds * 8000.0); done += 64) {
            head.at(static_cast<double>(frame) * head.bpm / 60.0 / 8000.0, running);
            for (int i = 0; i < 64; ++i)
                for (int channel = 0; channel < 2; ++channel)
                    buffer.setSample(channel, i, input(frame + i));
            processor.processBlock(buffer, midi);
            if (running)
                frame += 64;
            // The onset detector reads every input frame: unprepared, it fails the stream.
            const auto status = processor.getDisplayState().status.load();
            REQUIRE(status != livecut::DisplayState::Status::streamError);
            REQUIRE(status != livecut::DisplayState::Status::preparationError);
            held |= processor.getDisplayState().hold.load() == livecut::engine::WetHold::State::held;
        }
        return held;
    };
    const auto prepared = [&](double latencySeconds) {
        CHECK(processor.getCaptureService().rolling().capacitySeconds() == livecut::PhraseCapture::maxSeconds);
        CHECK(play(latencySeconds + 16.5));
        const auto phrase = processor.getCaptureService().rolling().acquireLatest();
        REQUIRE(phrase);
        const auto samples = phrase.channel(0);
        CHECK(std::abs(static_cast<double>(samples.size()) - phraseFrames) <= 1.0);
        bool whole = true;
        for (std::size_t i = 0; i < samples.size(); ++i)
            whole &= samples[i] == input(static_cast<std::int64_t>(i));
        CHECK(whole);
    };
    REQUIRE(processor.activeMode() == livecut::ProcessingMode::live);
    prepared(0.0);

    play(.01, false);
    setRecut(processor, "mode", 1.0f);
    processor.applyRequestedMode();
    REQUIRE(processor.activeMode() == livecut::ProcessingMode::studio);
    frame = 0;
    level = .2f;
    prepared(.5);
}

TEST_CASE ("Healthy Live bypass observes transport for Apply without advancing its engine", "[processor][recut][apply]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    processor.prepareToPlay (8000.0, 32);
    RecutHead head;
    head.at (0.0);
    processor.setPlayHead (&head);
    juce::AudioBuffer<float> buffer (2, 32);
    juce::FloatVectorOperations::fill (buffer.getWritePointer (0), .25f, 32);
    juce::FloatVectorOperations::fill (buffer.getWritePointer (1), -.5f, 32);
    juce::MidiBuffer midi;
    processor.processBlockBypassed (buffer, midi);
    CHECK (processor.getCutter().nextInputFrame() == 0);
    CHECK (buffer.getSample (0, 0) == .25f);
    CHECK(juce::exactlyEqual(buffer.getSample(1, 0), -.5f));
    setRecut (processor, "mode", 1.0f);
    processor.applyRequestedMode();
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::pendingPlaying);
    CHECK (processor.reportedLatencySamples() == 0);
    head.at (0.0, false);
    processor.processBlockBypassed (buffer, midi);
    processor.applyRequestedMode();
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::active);
    CHECK (processor.reportedLatencySamples() == 4000);
}

TEST_CASE ("Apply reconciles synchronous host reprepare or release outside the callback guard", "[processor][recut][apply][lifecycle]")
{
    const auto release = GENERATE (false, true);
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    setRecut(processor, "mix", 0.0f);
    processor.prepareToPlay (8000.0, 32);
    RecutHead head;
    head.at (0.0, false);
    processor.setPlayHead (&head);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer (2, 32);
    buffer.clear();
    processor.processBlock (buffer, midi);
    struct Restart final : juce::AudioProcessorListener
    {
        explicit Restart (LivecutAudioProcessor& p, bool releases) : processor (p), release (releases) {}
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
        {
            if (! details.latencyChanged || triggered)
                return;
            triggered = true;
            std::thread probe ([&]
            {
                offGuard = processor.getCallbackLock().tryEnter();
                if (offGuard)
                    processor.getCallbackLock().exit();
            });
            probe.join();
            if (release)
                processor.releaseResources();
            else
                processor.prepareToPlay (16000.0, 137);
        }
        LivecutAudioProcessor& processor;
        bool release, triggered = false, offGuard = false;
    } restart (processor, release);
    processor.addListener (&restart);
    setRecut (processor, "mode", 1.0f);
    processor.applyRequestedMode();
    processor.removeListener (&restart);
    REQUIRE (restart.triggered);
    CHECK (restart.offGuard);
    CHECK_FALSE (processor.isSuspended());
    if (release)
    {
        CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::unprepared);
        CHECK (processor.reportedLatencySamples() == 4000);
        processor.processBlockBypassed (buffer, midi);
        CHECK (buffer.getMagnitude (0, 32) == 0.0f);
        processor.prepareToPlay (8000.0, 32);
        CHECK (processor.reportedLatencySamples() == 4000);
    }
    else
    {
        CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::active);
        CHECK (processor.activeMode() == livecut::ProcessingMode::studio);
        CHECK (processor.reportedLatencySamples() == 8000);
        juce::AudioBuffer<float> impulse (2, 9000);
        impulse.clear();
        impulse.setSample (0, 17, .5f);
        processor.processBlock (impulse, midi);
        CHECK (impulse.getSample (0, 8017) == .5f);
        CHECK (impulse.getSample (0, 4017) == 0.0f);
    }
}

TEST_CASE ("A restored requested Studio mode uses preparation or waits while existing audio runs", "[processor][recut][state][apply]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto sourceStorage = std::make_unique<LivecutAudioProcessor>();
    auto& source = *sourceStorage;
    setRecut (source, "mode", 1.0f);
    juce::MemoryBlock saved;
    source.getStateInformation (saved);
    auto freshStorage = std::make_unique<LivecutAudioProcessor>();
    auto& fresh = *freshStorage;
    fresh.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    fresh.prepareToPlay (8000.0, 32);
    CHECK (fresh.activeMode() == livecut::ProcessingMode::studio);
    CHECK (fresh.reportedLatencySamples() == 4000);
    auto runningStorage = std::make_unique<LivecutAudioProcessor>();
    auto& running = *runningStorage;
    running.prepareToPlay (8000.0, 32);
    RecutHead head;
    head.at (0.0);
    running.setPlayHead (&head);
    juce::AudioBuffer<float> buffer (2, 32);
    buffer.clear();
    juce::MidiBuffer midi;
    running.processBlock (buffer, midi);
    running.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    running.applyRequestedMode();
    CHECK (running.modeState() == LivecutAudioProcessor::ModeState::pendingPlaying);
    CHECK (running.activeMode() == livecut::ProcessingMode::live);
    CHECK (running.reportedLatencySamples() == 0);
}

TEST_CASE("A session without the Recut controls replaces every adjusted one with its neutral default",
          "[processor][recut][state]") {
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
    REQUIRE (xml);
    for (const auto* id : {"mode", "attackAlign", "attackThreshold", "reverse"}) {
        auto* child = xml->getChildByAttribute ("id", id);
        REQUIRE (child);
        xml->removeChildElement (child, true);
        setRecut (processor, id, juce::String (id) == "attackThreshold" ? 24.0f : 1.0f);
    }
    juce::AudioProcessor::copyXmlToBinary (*xml, saved);
    processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    const auto restored = livecut::engine::settingsFrom(processor.currentParams());
    CHECK (restored.requestedMode == livecut::ProcessingMode::live);
    CHECK_FALSE (restored.attackAlign);
    CHECK (restored.attackThresholdDb == 6.0f);
    CHECK (restored.reverseChance == 0.0f);
}

TEST_CASE ("Concurrent lifecycle preparation never restores an obsolete Apply candidate", "[processor][recut][apply][lifecycle]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    setRecut(processor, "mix", 0.0f);
    processor.prepareToPlay (8000.0, 32);
    RecutHead head;
    head.at (0.0, false);
    processor.setPlayHead (&head);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer (2, 32);
    buffer.clear();
    processor.processBlock (buffer, midi);
    setRecut (processor, "mode", 1.0f);
    std::thread lifecycle ([&]
    {
        for (int restart = 0; restart < 8; ++restart)
            processor.prepareToPlay (restart % 2 == 0 ? 8000.0 : 16000.0, 32);
    });
    for (int attempt = 0; attempt < 8; ++attempt)
        processor.applyRequestedMode();
    lifecycle.join();
    processor.applyRequestedMode();
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::active);
    CHECK (processor.activeMode() == livecut::ProcessingMode::studio);
    CHECK (processor.reportedLatencySamples() == 8000);
    juce::AudioBuffer<float> impulse (2, 9000);
    impulse.clear();
    impulse.setSample (0, 17, .5f);
    processor.processBlock (impulse, midi);
    CHECK (impulse.getSample (0, 8017) == .5f);
    CHECK (impulse.getSample (0, 4017) == 0.0f);
}

TEST_CASE ("Every new configuration requires fresh audio transport evidence before another Apply", "[processor][recut][apply][observation]")
{
    const auto priorRunning = GENERATE (false, true);
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    processor.prepareToPlay (8000.0, 32);
    RecutHead head;
    head.at (0.0, priorRunning);
    processor.setPlayHead (&head);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer (2, 32);
    buffer.clear();
    processor.processBlock (buffer, midi);
    processor.releaseResources();
    processor.prepareToPlay (16000.0, 32);
    setRecut (processor, "mode", 1.0f);
    processor.applyRequestedMode();
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::pendingObservation);
    CHECK (processor.reportedLatencySamples() == 0);
    head.at (0.0, false);
    processor.processBlockBypassed (buffer, midi);
    processor.applyRequestedMode();
    REQUIRE (processor.activeMode() == livecut::ProcessingMode::studio);
    CHECK (processor.reportedLatencySamples() == 8000);
    setRecut (processor, "mode", 0.0f);
    processor.applyRequestedMode();
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::pendingObservation);
    CHECK (processor.reportedLatencySamples() == 8000);
    head.at (0.0, true);
    processor.processBlock (buffer, midi);
    processor.applyRequestedMode();
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::pendingPlaying);
    head.at (.004, false);
    processor.processBlock (buffer, midi);
    processor.applyRequestedMode();
    CHECK (processor.activeMode() == livecut::ProcessingMode::live);
    CHECK (processor.reportedLatencySamples() == 0);
}

TEST_CASE ("Bounded latency reconciliation retries publish even when the numeric latency already matches", "[processor][recut][apply][retry]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    processor.prepareToPlay (8000.0, 32);
    RecutHead head;
    head.at (0.0, false);
    processor.setPlayHead (&head);
    juce::AudioBuffer<float> buffer (2, 32);
    buffer.clear();
    juce::MidiBuffer midi;
    processor.processBlock (buffer, midi);
    struct Churn final : juce::AudioProcessorListener
    {
        explicit Churn (LivecutAudioProcessor& p) : processor (p) {}
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
        {
            if (details.latencyChanged && restarts < 2)
            {
                ++restarts;
                processor.prepareToPlay (16000.0, 32);
            }
        }
        LivecutAudioProcessor& processor;
        int restarts = 0;
    } churn (processor);
    processor.addListener (&churn);
    setRecut (processor, "mode", 1.0f);
    processor.applyRequestedMode();
    processor.removeListener (&churn);
    REQUIRE (churn.restarts == 2);
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::pendingHostChange);
    CHECK (processor.isSuspended());
    processor.applyRequestedMode();
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::active);
    CHECK_FALSE (processor.isSuspended());
    CHECK (processor.activeMode() == livecut::ProcessingMode::studio);
    CHECK (processor.reportedLatencySamples() == 8000);
}

TEST_CASE ("Missing host transport never provides stopped evidence for Apply", "[processor][recut][missing-transport]")
{
    const auto bypass = GENERATE (false, true);
    const auto keepHead = GENERATE (false, true);
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    processor.prepareToPlay (8000.0, 32);
    RecutHead head;
    head.at (0.0);
    processor.setPlayHead (&head);
    juce::AudioBuffer<float> buffer (2, 32);
    buffer.clear();
    juce::MidiBuffer midi;
    const auto render = [&]
    {
        if (bypass)
            processor.processBlockBypassed (buffer, midi);
        else
            processor.processBlock (buffer, midi);
    };
    render();
    setRecut (processor, "mode", 1.0f);
    if (keepHead)
        head.available = false;
    else
        processor.setPlayHead (nullptr);
    render();
    processor.applyRequestedMode();
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::pendingObservation);
    CHECK (processor.reportedLatencySamples() == 0);
    head.available = true;
    head.at (.016, false);
    processor.setPlayHead (&head);
    render();
    processor.applyRequestedMode();
    CHECK (processor.activeMode() == livecut::ProcessingMode::studio);
    CHECK (processor.reportedLatencySamples() == 4000);
}

TEST_CASE ("Bounded notifications reconcile empty and failed configurations on retry", "[processor][recut][empty-retry]")
{
    const auto failPreparation = GENERATE (false, true);
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    processor.prepareToPlay (8000.0, 32);
    RecutHead head;
    head.at (0.0, false);
    processor.setPlayHead (&head);
    juce::AudioBuffer<float> buffer (2, 32);
    buffer.clear();
    juce::MidiBuffer midi;
    processor.processBlock (buffer, midi);
    struct PrepareRelease final : juce::AudioProcessorListener
    {
        PrepareRelease (LivecutAudioProcessor& p, bool fail) : processor (p), failPreparation (fail) {}
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
        {
            if (! details.latencyChanged)
                return;
            if (++notifications == 1)
                processor.prepareToPlay (16000.0, 32);
            else if (notifications == 2)
            {
                if (failPreparation)
                    processor.prepareToPlay (1000.0, 32);
                else
                    processor.releaseResources();
            }
        }
        LivecutAudioProcessor& processor;
        int notifications = 0;
        bool failPreparation;
    } sequence (processor, failPreparation);
    processor.addListener (&sequence);
    setRecut (processor, "mode", 1.0f);
    processor.applyRequestedMode();
    processor.removeListener (&sequence);
    REQUIRE (sequence.notifications == 2);
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::pendingHostChange);
    CHECK (processor.isSuspended());
    processor.applyRequestedMode();
    CHECK (processor.modeState() == (failPreparation ? LivecutAudioProcessor::ModeState::error
                                                    : LivecutAudioProcessor::ModeState::unprepared));
    CHECK_FALSE (processor.isSuspended());
    CHECK (processor.getLatencySamples() == (failPreparation ? 0 : 8000));
    CHECK (processor.reportedLatencySamples() == (failPreparation ? 0 : 8000));
    juce::FloatVectorOperations::fill (buffer.getWritePointer (0), .5f, 32);
    processor.processBlockBypassed (buffer, midi);
    CHECK (buffer.getMagnitude (0, 32) == 0.0f);
    juce::FloatVectorOperations::fill (buffer.getWritePointer (0), .5f, 32);
    processor.processBlock (buffer, midi);
    CHECK (buffer.getMagnitude (0, 32) == 0.0f);
}


TEST_CASE ("Obsolete Apply prebuild cannot overwrite a newer published configuration", "[processor][recut][stale-prebuild]")
{
    const auto failObsoleteAllocation = GENERATE (false, true);
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    processor.prepareToPlay (8000.0, 32);
    RecutHead head;
    head.at (0.0, false);
    processor.setPlayHead (&head);
    juce::AudioBuffer<float> buffer (2, 32);
    buffer.clear();
    juce::MidiBuffer midi;
    processor.processBlock (buffer, midi);
    setRecut (processor, "mode", 1.0f);
    struct Interleave { LivecutAudioProcessor& processor; bool fail, triggered = false; } interleave { processor, failObsoleteAllocation };
    const livecut::engine::testing::NextAllocation pause ([] (void* state)
    {
        auto& operation = *static_cast<Interleave*> (state);
        operation.triggered = true;
        std::thread newer ([&] { operation.processor.prepareToPlay (16000.0, 32); });
        newer.join();
        if (operation.fail)
            throw std::bad_alloc();
    }, &interleave);
    processor.applyRequestedMode();
    REQUIRE (interleave.triggered);
    // No extra Apply: it would mask stale work corrupting newer publication.
    CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::active);
    CHECK (processor.activeMode() == livecut::ProcessingMode::studio);
    CHECK (processor.reportedLatencySamples() == 8000);
    CHECK_FALSE (processor.isSuspended());
}

TEST_CASE ("Studio transforms feed one delayed mixer and final-output capture with published counters", "[processor][recut][selection][capture]")
{
    const auto reverse = GENERATE (false, true);
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    useLayoutDefaults(processor);
    for (const auto* id : {"mode", "attackAlign", "phraseMin", "phraseMax", "warpSlices"})
        setRecut (processor, id, 1.0f);
    setRecut(processor, "reverse", reverse ? 1.0f : 0.0f);
    setRecut (processor, "procedure", 1.0f);
    setRecut(processor, "grid", 6.0f); // 32 units: complete first source fits the500ms lead
    setRecut(processor, "panMin", 0.0f);
    setRecut(processor, "panMax", 0.0f);
    setRecut(processor, "declick", 0.0f);
    setRecut(processor, "mix", .5f);
    setRecut(processor, "output", -6.0f);
    processor.prepareToPlay (8000.0, 137);
    RecutHead head;
    processor.setPlayHead (&head);
    const auto raw = [] (int frame, int channel)
    {
        if (frame == 96)
            return channel == 0 ? .9f : -.6f;
        return channel == 0 ? .01f + static_cast<float> (frame) * .000001f
                            : -.03f - static_cast<float> (frame) * .000002f;
    };
    juce::MidiBuffer midi;
    std::array<std::vector<float>, 2> heard;
    int firstSoundingFrames = 0;
    std::size_t allocations = 0;
    for (int first = 0; first < 21000; first += 137)
    {
        const auto frames = std::min (137, 21000 - first);
        head.at (first / 4000.0);
        juce::AudioBuffer<float> buffer (2, frames);
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < frames; ++i)
                buffer.setSample (channel, i, raw (first + i, channel));
        {
            const livecut::engine::testing::AllocationCounter counter;
            processor.processBlock (buffer, midi);
            allocations += counter.count();
        }
        if (firstSoundingFrames == 0 && processor.getDisplayState().attackApplied.load() > 0)
            firstSoundingFrames = processor.getCutter().player().currentSoundingFrames();
        for (int channel = 0; channel < 2; ++channel)
            heard[static_cast<std::size_t> (channel)].insert (heard[static_cast<std::size_t> (channel)].end(),
                buffer.getReadPointer (channel), buffer.getReadPointer (channel) + frames);
    }
    REQUIRE (firstSoundingFrames > 17);
    const auto gain = juce::Decibels::decibelsToGain (-6.0f);
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto source = raw (80 + (reverse ? firstSoundingFrames - 1 - 17 : 17), channel);
        const auto wet = source;
        const auto dry = raw (17, channel);
        CHECK(juce::exactlyEqual(heard[static_cast<std::size_t>(channel)][4017], (dry + .5f * (wet - dry)) * gain));
    }
    CHECK (processor.getDisplayState().attackApplied.load() >= 1);
    CHECK(processor.getDisplayState().reverseApplied.load() ==
          (reverse ? processor.getDisplayState().attackApplied.load() : 0));
    auto captured = processor.getCaptureService().rolling().acquireLatest();
    REQUIRE (captured);
    REQUIRE (captured.channel (0).size() == 16000);
    CHECK (std::memcmp (captured.channel (0).data(), heard[0].data() + 4000, 16000 * sizeof (float)) == 0);
    CHECK (std::memcmp (captured.channel (1).data(), heard[1].data() + 4000, 16000 * sizeof (float)) == 0);
    CHECK (allocations == 0);
}

TEST_CASE ("Studio's exact dry and bypass latency scales to supported production sample rates", "[processor][recut][production-rate]")
{
    const auto rate = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    const auto bypass = GENERATE (false, true);
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    setRecut (processor, "mode", 1.0f);
    setRecut(processor, "mix", bypass ? 1.0f : 0.0f);
    processor.prepareToPlay (rate, 137);
    const auto latency = static_cast<int> (std::lround (.5 * rate));
    REQUIRE (processor.reportedLatencySamples() == latency);
    juce::MidiBuffer midi;
    bool exact = true;
    for (int done = 0; done < latency + 150; done += 137)
    {
        const auto frames = std::min (137, latency + 150 - done);
        juce::AudioBuffer<float> buffer (2, frames);
        buffer.clear();
        if (done == 0)
        {
            buffer.setSample (0, 17, .75f);
            buffer.setSample (1, 17, -.25f);
        }
        if (bypass)
            processor.processBlockBypassed (buffer, midi);
        else
            processor.processBlock (buffer, midi);
        for (int i = 0; i < frames; ++i)
            exact &= juce::exactlyEqual(buffer.getSample(0, i), done + i == latency + 17 ? .75f : 0.0f) &&
                     juce::exactlyEqual(buffer.getSample(1, i), done + i == latency + 17 ? -.25f : 0.0f);
    }
    CHECK (exact);
}

TEST_CASE ("Deferred host latency restarts converge without changing the released configuration", "[processor][recut][apply][async-restart]")
{
    const auto rate = GENERATE (8000.0, 48000.0);
    juce::ScopedJuceInitialiser_GUI gui;
    auto processorStorage = std::make_unique<LivecutAudioProcessor>();
    auto& processor = *processorStorage;
    setRecut(processor, "mix", 0.0f);
    processor.prepareToPlay (rate, 137);
    RecutHead head;
    head.at (0.0, false);
    processor.setPlayHead (&head);
    juce::AudioBuffer<float> stopped (2, 137);
    stopped.clear();
    juce::MidiBuffer midi;
    processor.processBlock (stopped, midi);
    struct DeferredHost final : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor* processor, const ChangeDetails& details) override
        {
            if (details.latencyChanged)
            {
                notifications.push_back (processor->getLatencySamples());
                ++pendingRestarts;
            }
        }
        std::vector<int> notifications;
        int pendingRestarts = 0;
    } host;
    processor.addListener (&host);
    for (const auto mode : { 1.0f, 0.0f })
    {
        const auto expected = mode > 0.0f ? static_cast<int> (std::lround (.5 * rate)) : 0;
        host.notifications.clear();
        setRecut (processor, "mode", mode);
        processor.applyRequestedMode();
        REQUIRE (processor.getLatencySamples() == expected);
        int restarts = 0;
        // Each queued host action runs AFTER the notifying call has returned,
        // just like a deferred VST3 kLatencyChanged deactivate/reactivate cycle.
        // A hard cap exposes a notification feedback loop without hanging tests.
        while (host.pendingRestarts > 0 && restarts < 4)
        {
            --host.pendingRestarts;
            ++restarts;
            processor.releaseResources();
            CHECK (processor.getLatencySamples() == expected);
            CHECK (processor.reportedLatencySamples() == expected);
            CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::unprepared);
            CHECK_FALSE (processor.isSuspended());
            juce::FloatVectorOperations::fill (stopped.getWritePointer (0), .5f, stopped.getNumSamples());
            processor.processBlock (stopped, midi);
            CHECK (stopped.getMagnitude (0, stopped.getNumSamples()) == 0.0f);
            juce::FloatVectorOperations::fill (stopped.getWritePointer (0), .5f, stopped.getNumSamples());
            processor.processBlockBypassed (stopped, midi);
            CHECK (stopped.getMagnitude (0, stopped.getNumSamples()) == 0.0f);
            processor.prepareToPlay (rate, 137);
        }
        CHECK (host.pendingRestarts == 0);
        CHECK (restarts == 1);
        CHECK (host.notifications == std::vector<int> { expected });
        CHECK (processor.modeState() == LivecutAudioProcessor::ModeState::active);
        CHECK (processor.reportedLatencySamples() == expected);
        juce::AudioBuffer<float> impulse (2, expected + 150);
        impulse.clear();
        impulse.setSample (0, 17, .75f);
        impulse.setSample (1, 17, -.25f);
        processor.processBlock (impulse, midi);
        bool exact = true;
        for (int frame = 0; frame < impulse.getNumSamples(); ++frame)
            exact &= juce::exactlyEqual(impulse.getSample(0, frame), frame == expected + 17 ? .75f : 0.0f) &&
                     juce::exactlyEqual(impulse.getSample(1, frame), frame == expected + 17 ? -.25f : 0.0f);
        CHECK (exact);
    }
    processor.removeListener (&host);
}

namespace {
// Livecut Redux in Live: the factory "Syncopated Reverse" (CutProc11, 1/8, Attack Align, Studio) on a
// break at 172 BPM in 512-frame buffers, with Reverse Chance automated. Studio arrives either from a
// saved set, before preparation, or from Apply on a stopped transport after the default Live mode.
struct HostSession {
    static constexpr double rate = 48000.0, bpm = 172.0;
    static constexpr int block = 512;
    std::unique_ptr<LivecutAudioProcessor> owned = std::make_unique<LivecutAudioProcessor>();
    LivecutAudioProcessor& processor = *owned;
    RecutHead head;
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer{2, block};
    std::int64_t played = 0;
    std::uint32_t noise = 1;

    explicit HostSession(bool restoredStudio) {
        head.bpm = bpm;
        head.at(0.0, false);
        processor.setPlayHead(&head);
        if (restoredStudio)
            loadPreset();
        processor.prepareToPlay(rate, block);
        buffer.clear();
        processor.processBlock(buffer, midi); // stopped evidence
        if (!restoredStudio) {
            loadPreset();
            processor.applyRequestedMode();
        }
    }

    void loadPreset() {
        int preset = -1;
        for (int i = 0; i < processor.getNumPrograms(); ++i)
            if (processor.getProgramName(i) == "Syncopated Reverse")
                preset = i;
        REQUIRE(preset >= 0);
        processor.setCurrentProgram(preset);
    }

    // A decaying noise hit on every eighth note, accented on the beat.
    float drum(std::int64_t frame) {
        const auto eighth = rate * 60.0 / bpm / 2.0;
        const auto hit = static_cast<std::int64_t>(std::floor(static_cast<double>(frame) / eighth));
        const auto age = static_cast<double>(frame) - static_cast<double>(hit) * eighth;
        noise = noise * 1664525u + 1013904223u;
        const auto white = static_cast<float>(noise >> 8) / static_cast<float>(1u << 24) * 2.0f - 1.0f;
        return (hit % 2 == 0 ? .8f : .4f) * static_cast<float>(std::exp(-age / (.03 * rate))) * white;
    }

    void play(double seconds) {
        const auto end = played + static_cast<std::int64_t>(seconds * rate);
        for (; played < end; played += block) {
            // Automation sweeps Reverse Chance between 30% and 60% over each 8 s.
            const auto sweep = static_cast<double>(played % static_cast<std::int64_t>(8.0 * rate)) / (8.0 * rate);
            setRecut(processor, "reverse", static_cast<float>(.3 + .3 * sweep));
            head.at(static_cast<double>(played) * bpm / 60.0 / rate);
            for (int i = 0; i < block; ++i) {
                const auto sample = drum(played + i);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
        }
    }
};
} // namespace

TEST_CASE("Syncopated Reverse aligns and reverses cuts in Studio in a playing host",
          "[processor][recut][selection][host]") {
    const auto restoredStudio = GENERATE(false, true);
    juce::ScopedJuceInitialiser_GUI gui;
    HostSession session(restoredStudio);
    auto& processor = session.processor;
    REQUIRE(processor.activeMode() == livecut::ProcessingMode::studio);
    REQUIRE(processor.modeState() == LivecutAudioProcessor::ModeState::active);
    session.play(18.0);
    const auto& engine = processor.getCutter().transformStats();
    const auto& display = processor.getDisplayState();
    INFO("engine eligible " << engine.eligible << " aligned " << engine.attackAligned << " reversed " << engine.reversed
                            << " ineligible " << engine.ineligible);
    CHECK(engine.attackAligned > 0);
    CHECK(engine.reversed > 0);
    CHECK(display.attackApplied.load() == engine.attackAligned);
    CHECK(display.reverseApplied.load() == engine.reversed);
    CHECK(display.transformEligible.load() == engine.eligible);
}
