// SPDX-License-Identifier: GPL-3.0-or-later
#include <lc/params.h>
#include "AuditionPlayer.h"
#include "CaptureService.h"
#include "OutputMixer.h"
#include "PhraseCapture.h"
#include "RollingBarCapture.h"
#include "engine/AllocationCounter.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <atomic>
#include <cmath>
#include <future>
#include <new>
#include <thread>

using livecut::PhraseCapture;
using Catch::Matchers::WithinAbs;

namespace
{
void phrase (PhraseCapture& capture, float value, int samples = 8)
{
    for (int i = 0; i < samples; ++i)
        capture.push (value, -value);
    capture.startPhrase (true);
}
} // namespace

TEST_CASE ("Capture exposes only complete bounded phrases", "[capture]")
{
    PhraseCapture capture;
    capture.prepare (48000.0, 8);
    capture.startPhrase (false);
    phrase (capture, 0.25f);
    CHECK_FALSE (capture.acquireLatest());
    phrase (capture, 0.5f);
    auto lease = capture.acquireLatest();
    REQUIRE (lease);
    REQUIRE (lease.channel (0).size() == 8);
    CHECK (lease.sampleRate() == 48000.0);
    for (std::size_t i = 0; i < 8; ++i)
    {
        CHECK (lease.channel (0)[i] == 0.5f);
        CHECK(juce::exactlyEqual(lease.channel(1)[i], -0.5f));
    }
    lease = {};
    phrase (capture, 0.75f, 9);
    CHECK (capture.status() == PhraseCapture::Status::oversize);
    auto previous = capture.acquireLatest();
    REQUIRE (previous);
    CHECK (previous.channel (0)[0] == 0.5f);
}

TEST_CASE ("Stop and seek discard partial audio and retain the last complete phrase", "[capture]")
{
    PhraseCapture capture;
    capture.prepare (48000.0, 16);
    capture.startPhrase (true);
    capture.push (0.25f, 0.25f);
    capture.interrupt();
    CHECK_FALSE (capture.acquireLatest());
    capture.startPhrase (true);
    phrase (capture, 0.5f);
    capture.push (1.0f, 1.0f);
    capture.interrupt();
    auto stopped = capture.acquireLatest();
    REQUIRE (stopped);
    CHECK (stopped.channel (0).size() == 8);
    CHECK (stopped.channel (0)[0] == 0.5f);
}

TEST_CASE ("A leased phrase never changes when publication is busy", "[capture][ownership]")
{
    PhraseCapture capture;
    capture.prepare (48000.0, 16);
    capture.startPhrase (true);
    phrase (capture, 0.25f);
    auto lease = capture.acquireLatest();
    REQUIRE (lease);
    for (int i = 0; i < 20; ++i)
        phrase (capture, 0.5f);
    CHECK (capture.status() == PhraseCapture::Status::busy);
    for (const auto value : lease.channel (0))
        CHECK (value == 0.25f);
    lease = {};
    phrase (capture, 0.75f);
    auto next = capture.acquireLatest();
    REQUIRE (next);
    CHECK (next.channel (0)[0] == 0.75f);
}

TEST_CASE ("Concurrent capture leases survive publication and preparation", "[capture][ownership]")
{
    PhraseCapture capture;
    capture.prepare (48000.0, 32);
    capture.startPhrase (true);
    phrase (capture, 1.0f, 32);
    std::atomic<bool> done { false };
    bool valid = true;
    std::promise<void> firstLeaseAcquired, nextPhrasePublished;
    auto firstLease = firstLeaseAcquired.get_future();
    auto nextPhrase = nextPhrasePublished.get_future();
    std::thread reader ([&]
    {
        auto lease = capture.acquireLatest();
        // Hold the initial lease across a known publication even if the writer
        // gets an uninterrupted time slice for the rest of the stress loop.
        firstLeaseAcquired.set_value();
        nextPhrase.wait();
        valid = lease && lease.channel (0).size() == 32 && lease.channel (0)[0] == 1.0f;
        do
        {
            if (lease)
            {
                const auto left = lease.channel (0);
                const auto right = lease.channel (1);
                if (left.size() != 32 || right.size() != 32)
                {
                    valid = false;
                    return;
                }
                const auto first = left[0];
                std::this_thread::yield();
                for (std::size_t i = 0; i < left.size(); ++i)
                    if (!juce::exactlyEqual(left[i], first) || !juce::exactlyEqual(right[i], -first))
                        valid = false;
            }
            lease = capture.acquireLatest();
        } while (! done.load());
    });
    firstLease.wait();
    phrase (capture, 2.0f, 32);
    nextPhrasePublished.set_value();
    for (int iteration = 0; iteration < 10000; ++iteration)
    {
        phrase (capture, static_cast<float> (iteration + 3), 32);
        if (iteration % 100 == 0)
            std::this_thread::yield();
    }
    done = true;
    reader.join();
    CHECK (valid);
    auto old = capture.acquireLatest();
    REQUIRE (old);
    const auto oldSample = old.channel (0)[0];
    capture.prepare (96000.0, 16);
    CHECK (old.sampleRate() == 48000.0);
    CHECK(juce::exactlyEqual(old.channel(0)[0], oldSample));
    CHECK_FALSE (capture.acquireLatest());
}

TEST_CASE("Captured phrase exports exact stereo float WAV at full sample rate", "[capture][wav]") {
    livecut::CaptureService service;
    auto& capture = service.rolling();
    capture.prepare (96000.0, 64);
    CHECK_FALSE(service.hasPhraseReady());
    capture.startPhrase (true);
    for (int i = 0; i < 64; ++i)
        capture.push (static_cast<float> (i) / 8.0f, -static_cast<float> (i) / 16.0f);
    capture.startPhrase (true);
    CHECK(service.hasPhraseReady());

    juce::TemporaryFile folder;
    juce::File exported;
    REQUIRE(service.prepareDragWav("Take", folder.getFile(), exported).wasOk());
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(
        format.createReaderFor(exported.createInputStream().release(), true));
    REQUIRE (reader != nullptr);
    CHECK (reader->usesFloatingPointData);
    CHECK (reader->bitsPerSample == 32);
    CHECK (reader->numChannels == 2);
    CHECK (reader->sampleRate == 96000.0);
    REQUIRE (reader->lengthInSamples == 64);
    juce::AudioBuffer<float> restored (2, 64);
    REQUIRE (reader->read (&restored, 0, 64, 0, true, true));
    for (int i = 0; i < 64; ++i)
    {
        CHECK(juce::exactlyEqual(restored.getSample(0, i), static_cast<float>(i) / 8.0f));
        CHECK(juce::exactlyEqual(restored.getSample(1, i), -static_cast<float>(i) / 16.0f));
    }

    livecut::CapturedPhrase raw;
    raw.sampleRate = 96000.0;
    raw.channels[0] = {0.25f};
    raw.channels[1] = {-0.25f};
    const auto bad = livecut::CaptureService::writeWav(raw, exported.getChildFile("not-a-directory.wav"));
    CHECK(bad.failed());
    CHECK(bad.getErrorMessage().contains("Cannot create"));
}

TEST_CASE ("Linear mixing has exact endpoints and smooths stereo automation", "[capture][mixer]")
{
    livecut::OutputMixer mixer;
    mixer.prepare (1000.0, 1.0f, 0.0f);
    float left = 0.1234567f, right = -0.7654321f;
    mixer.process (1.0f, -1.0f, left, right);
    CHECK(juce::exactlyEqual(left, 0.1234567f));
    CHECK(juce::exactlyEqual(right, -0.7654321f));
    mixer.setTargets (0.0f, 0.0f);
    for (int i = 0; i < 20; ++i)
    {
        left = right = 0.0f;
        mixer.process (1.0f, -1.0f, left, right);
        CHECK_THAT (left, WithinAbs ((i + 1) / 20.0, 1.0e-6));
        CHECK(juce::exactlyEqual(right, -left));
    }
    CHECK (left == 1.0f);
    CHECK(juce::exactlyEqual(right, -1.0f));
    mixer.prepare (1000.0, 0.5f, -6.0205999f);
    left = 0.0f;
    right = 1.0f;
    mixer.process (1.0f, 0.0f, left, right);
    CHECK_THAT (left, WithinAbs (0.25, 1.0e-6));
    CHECK_THAT (right, WithinAbs (0.25, 1.0e-6));
}

TEST_CASE ("Saving preserves the exact selected filename", "[capture][wav]")
{
    livecut::CapturedPhrase phrase;
    phrase.sampleRate = 48000.0;
    phrase.channels[0] = { 0.25f };
    phrase.channels[1] = { -0.25f };
    juce::TemporaryFile chosen (".txt");
    const auto sibling = chosen.getFile().withFileExtension ("wav");
    REQUIRE (sibling.replaceWithText ("previous WAV must stay untouched"));
    REQUIRE (livecut::CaptureService::writeWav (phrase, chosen.getFile()).wasOk());
    CHECK (chosen.getFile().existsAsFile());
    CHECK (sibling.loadFileAsString() == "previous WAV must stay untouched");
    REQUIRE (sibling.deleteFile());
}

TEST_CASE ("Capture warmup annotation belongs to the immutable phrase", "[capture][resonance]")
{
    PhraseCapture capture;
    capture.prepare (48000.0, 16);
    capture.startPhrase (true);
    capture.push (.4f, -.4f, true);
    capture.push (.2f, -.2f);
    capture.completePhrase();
    auto warm = capture.acquireLatest();
    REQUIRE (warm);
    CHECK (warm.spectralWarmup());
    capture.startPhrase (true);
    capture.push (.7f, -.7f);
    capture.completePhrase();
    CHECK (warm.spectralWarmup());
    CHECK(juce::exactlyEqual(warm.channel(0)[0], .4f));
    CHECK (capture.status() == PhraseCapture::Status::busy);
    warm = {};
    capture.startPhrase (true);
    capture.push (.7f, -.7f);
    capture.completePhrase();
    auto clean = capture.acquireLatest();
    REQUIRE (clean);
    CHECK_FALSE (clean.spectralWarmup());
    capture.prepare (44100.0, 8);
    CHECK_FALSE (clean.spectralWarmup());
    CHECK(juce::exactlyEqual(clean.channel(0)[0], .7f));
}

TEST_CASE("Repeated drags retain every exported phrase and explain write failures", "[capture][drag-export]") {
    livecut::CaptureService service;
    auto& capture = service.rolling();
    capture.prepare(48000.0, 16);
    capture.startPhrase(true);
    phrase(capture, 0.25f);

    juce::TemporaryFile folder;
    juce::File first;
    REQUIRE(service.prepareDragWav("Break", folder.getFile(), first).wasOk());
    juce::MemoryBlock firstBytes;
    REQUIRE(first.loadFileAsData(firstBytes));
    REQUIRE(firstBytes.getSize() > 0);
    livecut::CaptureService secondService;
    secondService.rolling().prepare(48000.0, 16);
    secondService.rolling().startPhrase(true);
    phrase(secondService.rolling(), 0.5f);
    // A DAW may reference the original path when a project is reopened.
    for (int index = 0; index < 12; ++index) {
        juce::File next;
        REQUIRE(secondService.prepareDragWav("Break", folder.getFile(), next).wasOk());
        CHECK(next != first);
    }
    juce::MemoryBlock retainedBytes;
    REQUIRE(first.loadFileAsData(retainedBytes));
    CHECK(retainedBytes == firstBytes);
    CHECK(folder.getFile().getNumberOfChildFiles(juce::File::findFiles, "*.wav") == 13);

    juce::TemporaryFile obstruction;
    REQUIRE(obstruction.getFile().create().wasOk());
    juce::File output = first;
    const auto blocked = service.prepareDragWav("Break", obstruction.getFile(), output);
    REQUIRE(blocked.failed());
    CHECK(blocked.getErrorMessage().contains(obstruction.getFile().getFullPathName()));
    CHECK(output == juce::File{});
    REQUIRE(obstruction.getFile().deleteFile());
    REQUIRE(service.prepareDragWav("Break", obstruction.getFile(), output).wasOk());
    CHECK(output.existsAsFile());
}

TEST_CASE("RollingBarCapture retains 16 recent bars across stop, wrap, and zero audio-thread allocations",
          "[capture][bars]") {
    livecut::RollingBarCapture bars;
    // Use 100 Hz so 100 samples = 1.0 s (> 1 beat at 140 BPM); 2400 samples holds 16 full bars comfortably.
    bars.prepare(100.0, 2400);

    std::size_t allocations = 0;
    {
        livecut::engine::testing::AllocationCounter counter;
        // Record 20 bars of 100 samples each (forces 16-bar slot wrap and ring wrap).
        for (int b = 0; b < 20; ++b) {
            bars.beginBar(b, 140.0, 4.0, static_cast<std::uint8_t>(b % 8), static_cast<std::uint16_t>(b + 1));
            const float val = 0.02f * static_cast<float>(b + 1);
            for (int s = 0; s < 100; ++s)
                bars.push(val, -val);
        }
        // Transport stop commits the final bar (or retains all previous completed bars).
        bars.transportStopped();
        allocations = counter.count();
    }
    CHECK(allocations == 0);
    CHECK(bars.hasAnyBar());

    const auto snap = bars.snapshotBars();
    REQUIRE(snap.size() == lc::kBarHistorySlots);
    // Chronological order: newest bar is bar 19 (serial 20).
    CHECK(snap.back().hostBar == 19);
    CHECK(snap.front().hostBar == 4);
    CHECK(snap.back().bpm == 140.0);
    CHECK(snap.back().seed == 20);
    CHECK(snap.back().peaks[0] > 0.35f);

    // Transport stop after a tiny < 1 beat fragment must NOT erase any of the 16 completed bars!
    bars.beginBar(20, 140.0, 4.0, 0, 99);
    bars.push(0.9f, 0.9f);
    bars.transportStopped();
    const auto afterStop = bars.snapshotBars();
    REQUIRE(afterStop.size() == lc::kBarHistorySlots);
    CHECK(afterStop.back().hostBar == 19);

    // Multi-bar range extraction copies exact contiguous samples across 2 bars.
    livecut::CapturedPhrase clip;
    lc::BarSummary meta;
    int barCount = 0;
    const auto toSerial = afterStop.back().serial;
    const auto fromSerial = toSerial - 1;
    REQUIRE(bars.copyRange(fromSerial, toSerial, clip, meta, barCount, false));
    CHECK(barCount == 2);
    CHECK(clip.size() == 200);
    CHECK_THAT(clip.channels[0][0], WithinAbs(0.02f * 19.0f, 1e-6));
    CHECK_THAT(clip.channels[0][100], WithinAbs(0.02f * 20.0f, 1e-6));
}

TEST_CASE("CaptureService pins up to 4 bars, survives rolling overwrite, and exports tempo-tagged WAVs",
          "[capture][bars][wav]") {
    livecut::CaptureService service;
    service.bars().prepare(100.0, 4096);

    for (int b = 0; b < 5; ++b) {
        service.bars().beginBar(b, 172.0, 4.0, 3, static_cast<std::uint16_t>(10 + b));
        const float val = 0.1f * static_cast<float>(b + 1);
        for (int s = 0; s < 128; ++s)
            service.bars().push(val, -val);
    }
    service.bars().transportStopped();

    const auto view1 = service.barHistoryView();
    REQUIRE(view1.rolling.size() == 5);
    const auto pinSerial = view1.rolling[1].serial;
    REQUIRE(service.togglePinBar(pinSerial));
    const auto view2 = service.barHistoryView();
    REQUIRE(view2.pinned.size() == 1);
    const auto pinId = view2.pinned[0].pinId;
    CHECK(view2.rolling[1].pinned);

    // Overwrite the entire rolling ring buffer with 30 newer bars; pinned clip must survive!
    for (int b = 5; b < 35; ++b) {
        service.bars().beginBar(b, 172.0, 4.0, 1, 77);
        for (int s = 0; s < 128; ++s)
            service.bars().push(0.5f, -0.5f);
    }
    service.bars().transportStopped();

    juce::TemporaryFile folder;
    juce::File pinWav;
    REQUIRE(service.preparePinnedDragWav(pinId, folder.getFile(), pinWav).wasOk());
    CHECK(pinWav.getFileName().contains("172bpm"));
    CHECK(pinWav.getFileName().contains("1bar"));
    CHECK(pinWav.getFileName().contains("Bounce"));

    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(pinWav.createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    CHECK(reader->lengthInSamples == 128);
    CHECK(reader->metadataValues.getValue(juce::WavAudioFormat::acidTempo, "").contains("172"));

    // Recent 2-bar quick export.
    juce::File recentWav;
    REQUIRE(service.prepareRecentBarsDragWav(2, folder.getFile(), recentWav).wasOk());
    CHECK(recentWav.getFileName().contains("2bar"));
    std::unique_ptr<juce::AudioFormatReader> reader2(
        format.createReaderFor(recentWav.createInputStream().release(), true));
    REQUIRE(reader2 != nullptr);
    CHECK(reader2->lengthInSamples == 256);

    REQUIRE(service.unpinBar(pinId));
    CHECK(service.barHistoryView().pinned.empty());

    // Monotonic serials across prepare(): re-preparing rolling capture must never collide with old pinned serials.
    service.bars().beginBar(40, 172.0, 4.0, 2, 55);
    for (int s = 0; s < 128; ++s)
        service.bars().push(0.25f, -0.25f);
    service.bars().transportStopped();
    const auto beforeRe = service.barHistoryView().rolling.back().serial;
    REQUIRE(service.togglePinBar(beforeRe));
    service.bars().prepare(100.0, 4096);
    service.bars().beginBar(0, 172.0, 4.0, 0, 1);
    for (int s = 0; s < 128; ++s)
        service.bars().push(0.3f, -0.3f);
    service.bars().transportStopped();
    const auto afterRe = service.barHistoryView();
    REQUIRE(afterRe.rolling.size() == 1);
    CHECK(afterRe.rolling[0].serial > beforeRe);
    CHECK_FALSE(afterRe.rolling[0].pinned);
}

TEST_CASE("AuditionPlayer reserves only the previewed frames and reuses each slot", "[capture][audition]") {
    livecut::AuditionPlayer audition;
    std::size_t preparedBytes = 0;
    {
        livecut::engine::testing::AllocationCounter counter;
        audition.prepare(48000.0);
        audition.stop();
        preparedBytes = counter.bytes();
    }
    // Room for the mailbox, fade tails and allocator bookkeeping, even in debug builds.
    CHECK(preparedBytes < 64 * 1024);

    livecut::CapturedPhrase clip;
    clip.channels[0].assign(512, 0.25f);
    clip.channels[1].assign(512, -0.5f);
    for (const double rate : {48000.0, 24000.0, 96000.0}) {
        clip.sampleRate = rate;
        const int frames = static_cast<int>(512 * 48000.0 / rate);
        for (std::uint64_t id = 1; id <= 3; ++id) {
            bool queued = false;
            std::size_t bytes = 0;
            {
                livecut::engine::testing::AllocationCounter counter;
                queued = audition.play(clip, id, false);
                bytes = counter.bytes();
            }
            REQUIRE(queued);
            if (frames == 256)
                CHECK(bytes == 0);
            else
                CHECK(bytes <= 2 * sizeof(float) * static_cast<std::size_t>(frames) + 256);
            std::array<float, 128> l{}, r{};
            audition.render(l.data(), r.data(), 128, false);
            CHECK_THAT(l.back(), WithinAbs(0.25, 1e-6));
            CHECK_THAT(r.back(), WithinAbs(-0.5, 1e-6));
            audition.render(nullptr, nullptr, frames - 129, false);
            CHECK(audition.activeId() == id);
            audition.render(nullptr, nullptr, 1, false);
            CHECK_FALSE(audition.isPlaying());
        }
    }
}

TEST_CASE("A clicked bar plays for up to twelve seconds at any sample rate", "[capture][audition]") {
    const double rate = GENERATE(44100.0, 48000.0, 96000.0, 192000.0);
    CAPTURE(rate);
    livecut::AuditionPlayer audition;
    audition.prepare(rate);
    livecut::CapturedPhrase clip;
    clip.sampleRate = rate;
    clip.channels[0].assign(static_cast<std::size_t>(13.0 * rate), 0.25f);
    clip.channels[1] = clip.channels[0];
    REQUIRE(audition.play(clip, 1, false));
    const int whole = static_cast<int>(12.0 * rate);
    audition.render(nullptr, nullptr, whole - 1, false);
    CHECK(audition.isPlaying());
    audition.render(nullptr, nullptr, 1, false);
    CHECK_FALSE(audition.isPlaying());
}

TEST_CASE("AuditionPlayer keeps a pending command when a new slot cannot be filled", "[capture][audition]") {
    livecut::AuditionPlayer audition;
    audition.prepare(48000.0, 512);
    livecut::CapturedPhrase clip;
    clip.sampleRate = 24000.0;
    clip.channels[0].assign(400, 0.25f);
    clip.channels[1].assign(400, -0.5f);
    REQUIRE(audition.play(clip, 1, true));
    bool queued = true;
    {
        livecut::engine::testing::NextAllocation fail([](void*) { throw std::bad_alloc(); }, nullptr);
        queued = audition.play(clip, 2, false);
    }
    CHECK_FALSE(queued);
    clip.channels[1].clear();
    CHECK_FALSE(audition.play(clip, 3, false));
    audition.render(nullptr, nullptr, 511, false);
    CHECK(audition.activeId() == 1);
    CHECK(audition.activeIsPin());
    audition.render(nullptr, nullptr, 1, false);
    CHECK_FALSE(audition.isPlaying());
    clip.channels[1].assign(400, -0.5f);
    REQUIRE(audition.play(clip, 4, false));
    audition.render(nullptr, nullptr, 1, false);
    CHECK(audition.activeId() == 4);
}

TEST_CASE("AuditionPlayer plays lock-free with zero allocations and fades out when transport starts",
          "[capture][audition]") {
    livecut::AuditionPlayer audition;
    audition.prepare(48000.0, 4096);

    livecut::CapturedPhrase clip;
    clip.sampleRate = 48000.0;
    clip.channels[0].assign(600, 0.5f);
    clip.channels[1].assign(600, -0.5f);
    REQUIRE(audition.play(clip, 42, false));

    std::vector<float> left(256, 0.0f), right(256, 0.0f);
    std::size_t allocations = 0;
    {
        livecut::engine::testing::AllocationCounter counter;
        audition.render(left.data(), right.data(), 256, false);
        allocations = counter.count();
    }
    CHECK(allocations == 0);
    CHECK(audition.isPlaying());
    CHECK(audition.activeId() == 42);
    CHECK(audition.progress() > 0.3f);
    // Smooth cosine fade-in at sample 0, full level by sample 150.
    CHECK_THAT(left[0], WithinAbs(0.0, 1e-6));
    CHECK_THAT(left[150], WithinAbs(0.5, 1e-5));
    CHECK_THAT(right[150], WithinAbs(-0.5, 1e-5));

    // When host transport starts, audition fades out cleanly and stops.
    std::fill(left.begin(), left.end(), 0.0f);
    std::fill(right.begin(), right.end(), 0.0f);
    audition.render(left.data(), right.data(), 256, true);
    CHECK_FALSE(audition.isPlaying());
    CHECK(std::abs(left[255]) == 0.0f);
}

TEST_CASE(
    "AuditionPlayer triple buffer preserves play->stop order, crossfades bar switches, and resamples rate changes",
    "[capture][audition]") {
    livecut::AuditionPlayer audition;
    audition.prepare(48000.0, 4096);

    livecut::CapturedPhrase clipA;
    clipA.sampleRate = 48000.0;
    clipA.channels[0].assign(800, 0.6f);
    clipA.channels[1].assign(800, 0.6f);

    livecut::CapturedPhrase clipB;
    clipB.sampleRate = 48000.0;
    clipB.channels[0].assign(800, -0.6f);
    clipB.channels[1].assign(800, -0.6f);

    // Play then immediately stop before any audio callback: stop must win (never lost).
    REQUIRE(audition.play(clipA, 1, false));
    REQUIRE(audition.play(clipB, 2, false));
    audition.stop();
    std::vector<float> l(256, 0.0f), r(256, 0.0f);
    audition.render(l.data(), r.data(), 256, false);
    CHECK_FALSE(audition.isPlaying());
    CHECK(audition.activeId() == 0);
    for (float s : l)
        CHECK(s == 0.0f);

    // Start clipA, let it reach steady +0.6, then switch to clipB (-0.6): sample 0 must crossfade smoothly (no hard
    // jump).
    REQUIRE(audition.play(clipA, 10, false));
    audition.render(l.data(), r.data(), 256, false);
    CHECK_THAT(l[255], WithinAbs(0.6, 1e-5));
    const float lastBeforeSwitch = l[255];

    REQUIRE(audition.play(clipB, 11, true));
    std::fill(l.begin(), l.end(), 0.0f);
    std::fill(r.begin(), r.end(), 0.0f);
    audition.render(l.data(), r.data(), 256, false);
    CHECK(audition.isPlaying());
    CHECK(audition.activeId() == 11);
    CHECK(audition.activeIsPin());
    // Smooth cosine crossfade: adjacent sample delta at switch boundary is tiny (no jump from +0.6 to 0 or -0.6).
    CHECK(std::abs(l[0] - lastBeforeSwitch) < 0.05f);
    CHECK_THAT(l[200], WithinAbs(-0.6, 1e-5));

    // Pinned clip recorded at 24 kHz resamples to 2x frames on a 48 kHz player.
    livecut::CapturedPhrase halfRate;
    halfRate.sampleRate = 24000.0;
    halfRate.channels[0].assign(300, 0.4f);
    halfRate.channels[1].assign(300, -0.4f);
    REQUIRE(audition.play(halfRate, 12, true));
    std::fill(l.begin(), l.end(), 0.0f);
    std::fill(r.begin(), r.end(), 0.0f);
    audition.render(l.data(), r.data(), 256, false);
    CHECK(audition.isPlaying());
    CHECK_THAT(l[200], WithinAbs(0.4, 1e-4));
}

TEST_CASE("Quick Export skips a stopped fragment but retains it for manual drag", "[capture][livecut3]") {
    livecut::RollingBarCapture bars;
    bars.prepare(48000.0);
    for (int i = 0; i < 3; ++i) {
        bars.beginBar(i, 120, 4, 0, 1);
        for (int n = 0; n < (i == 2 ? 48000 : 96000); ++n)
            bars.push(.25f, .25f);
    }
    bars.transportStopped();
    auto view = bars.snapshotBars();
    REQUIRE(view.size() == 3);
    livecut::CapturedPhrase clip;
    lc::BarSummary meta;
    int count = 0;
    for (int span : {1, 2}) {
        REQUIRE(bars.copyLatestBars(span, clip, meta, count));
        CHECK(clip.size() == 96000u * static_cast<unsigned>(span));
        CHECK(meta.complete);
        CHECK(count == span);
    }
    CHECK_FALSE(bars.copyLatestBars(4, clip, meta, count));
    CHECK(bars.copyRange(view.back().serial, view.back().serial, clip, meta, count));
    CHECK(clip.size() == 48000);
}

TEST_CASE("Eight-bar quick print preserves sample zero, every downbeat and the final frame",
          "[livecut3][capture][wav]") {
    livecut::CaptureService service;
    service.bars().prepare(48000.);
    for (int b = 0; b < 8; ++b) {
        service.bars().beginBar(b % 2, 120., 4., lc::choices::padCapture, 402);
        for (int n = 0; n < 96000; ++n)
            service.bars().push(n % 6000 == 0 ? .5f : 0.f, n == 95999 ? -.25f : 0.f);
    }
    service.bars().transportStopped();
    juce::TemporaryFile folder;
    juce::File file;
    REQUIRE(service.prepareRecentBarsDragWav(8, folder.getFile(), file).wasOk());
    CHECK(file.getFileName().contains("Pads"));
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(file.createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    REQUIRE(reader->lengthInSamples == 8 * 96000);
    juce::AudioBuffer<float> audio(2, 8 * 96000);
    REQUIRE(reader->read(&audio, 0, 8 * 96000, 0, true, true));
    for (int n = 0; n < 8 * 96000; n += 6000)
        CHECK(audio.getSample(0, n) == .5f);
    CHECK(audio.getSample(1, 8 * 96000 - 1) == -.25f);
}

TEST_CASE("A single hit leaves the bar from its attack to the next onset, even when pinned", "[livecut3][capture]") {
    livecut::CaptureService service;
    service.bars().prepare(48000.);
    service.bars().beginBar(0, 120, 4, 0, 20);
    for (int n = 0; n < 96000; ++n) {
        const float x = n % 24000 < 400 ? static_cast<float>(n / 24000 + 1) * .1f : 0;
        service.bars().push(x, -x);
    }
    service.bars().transportStopped();
    const auto id = service.barHistoryView().rolling.back().serial;
    REQUIRE(service.togglePinBar(id));
    const auto pin = service.barHistoryView().pinned.front().pinId;
    for (bool pinned : {false, true}) {
        juce::TemporaryFile dir;
        juce::File file;
        REQUIRE(service.prepareHitDragWav(pinned ? pin : id, pinned, .51, dir.getFile(), file).wasOk());
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatReader> reader(
            format.createReaderFor(file.createInputStream().release(), true));
        REQUIRE(reader);
        CHECK(reader->lengthInSamples == 24000);
        juce::AudioBuffer<float> audio(2, 24000);
        REQUIRE(reader->read(&audio, 0, 24000, 0, true, true));
        CHECK_THAT(audio.getSample(0, 0), WithinAbs(.3, 1e-6));
        CHECK_THAT(audio.getSample(1, 0), WithinAbs(-.3, 1e-6));
        CHECK(audio.getSample(0, 23999) == 0);
    }
}

TEST_CASE("A bar longer than the capture can keep is never marked whole", "[capture][bars]") {
    livecut::RollingBarCapture bars;
    bars.prepare(100.0, 800); // half of it, 400 frames, is the most one bar may take
    const auto wholeAfter = [&](int frames, int host) {
        bars.beginBar(host, 60.0, 4.0, 0, 1);
        for (int i = 0; i < frames; ++i)
            bars.push(0.5f, 0.5f);
        bars.beginBar(host + 1, 60.0, 4.0, 0, 1);
        const auto kept = bars.snapshotBars();
        for (const auto& bar : kept)
            if (bar.hostBar == host && !bar.recording)
                return std::pair{bar.complete, bar.frameCount};
        FAIL("the bar was not kept");
        return std::pair{false, 0u};
    };
    CHECK(wholeAfter(400, 0).first);
    const auto [whole, frames] = wholeAfter(500, 10);
    CHECK(frames == 400);
    CHECK_FALSE(whole);
}
