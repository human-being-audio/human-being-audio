// SPDX-License-Identifier: GPL-3.0-or-later
#include "CaptureService.h"
#include "OutputMixer.h"
#include "PhraseCapture.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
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
bool awaitWorker (livecut::CaptureService& service)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (5);
    while (service.isBusy() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for (std::chrono::milliseconds (1));
    return ! service.isBusy();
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

TEST_CASE ("Captured snapshots are independent and export exact stereo float WAV", "[capture][wav]")
{
    livecut::CaptureService service;
    auto& capture = service.rolling();
    capture.prepare (96000.0, 64);
    CHECK_FALSE (service.requestCapture());
    CHECK (service.statusText().contains ("No completed"));
    capture.startPhrase (true);
    for (int i = 0; i < 64; ++i)
        capture.push (static_cast<float> (i) / 8.0f, -static_cast<float> (i) / 16.0f);
    capture.startPhrase (true);
    REQUIRE (service.requestCapture());
    REQUIRE (awaitWorker (service));
    const auto snapshot = service.captured();
    REQUIRE (snapshot != nullptr);
    capture.interrupt();
    capture.prepare (48000.0, 8);
    CHECK (snapshot->sampleRate == 96000.0);
    CHECK (snapshot->size() == 64);
    juce::TemporaryFile file (".wav");
    REQUIRE (service.requestSave (file.getFile()));
    REQUIRE (awaitWorker (service));
    CHECK (service.statusText().startsWith ("WAV saved"));
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (file.getFile().createInputStream().release(), true));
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
        CHECK(juce::exactlyEqual(restored.getSample(0, i), snapshot->channels[0][static_cast<std::size_t>(i)]));
        CHECK(juce::exactlyEqual(restored.getSample(1, i), snapshot->channels[1][static_cast<std::size_t>(i)]));
    }
    REQUIRE (service.requestSave (file.getFile().getChildFile ("not-a-directory.wav")));
    REQUIRE (awaitWorker (service));
    CHECK (service.statusText().contains ("Cannot create"));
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

TEST_CASE ("Capture status follows new readiness and exposes capacity after saving", "[capture][status]")
{
    livecut::CaptureService service;
    auto& capture = service.rolling();
    capture.prepare (48000.0, 8);
    CHECK_FALSE (service.requestCapture());
    capture.startPhrase (true);
    phrase (capture, 0.5f);
    CHECK (service.statusText().contains ("ready to capture"));
    REQUIRE (service.requestCapture());
    REQUIRE (awaitWorker (service));
    juce::TemporaryFile file (".wav");
    REQUIRE (service.requestSave (file.getFile()));
    REQUIRE (awaitWorker (service));
    phrase (capture, 0.75f, 9);
    CHECK (service.statusText().contains ("exceeds"));
    CHECK (service.statusText().contains ("last full phrase available"));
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

TEST_CASE ("Capture service preserves and describes spectral warmup", "[capture][resonance]")
{
    livecut::CaptureService service;
    service.rolling().prepare (48000.0, 16);
    service.rolling().startPhrase (true);
    service.rolling().push (.5f, -.5f, true);
    service.rolling().completePhrase();
    REQUIRE (service.requestCapture());
    REQUIRE (awaitWorker (service));
    const auto snapshot = service.captured();
    REQUIRE (snapshot != nullptr);
    CHECK (snapshot->spectralWarmup);
    CHECK (snapshot->channels[0][0] == .5f);
    CHECK (service.statusText().contains ("Captured while spectral path was warming"));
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

TEST_CASE("Dragging after Capture exports the captured phrase, not a newer one", "[capture][drag-export]") {
    livecut::CaptureService service;
    auto& capture = service.rolling();
    capture.prepare(48000.0, 16);
    capture.startPhrase(true);
    phrase(capture, 0.25f);
    REQUIRE(service.requestCapture());
    REQUIRE(awaitWorker(service));
    phrase(capture, 0.5f);
    REQUIRE(capture.acquireLatest().channel(0)[0] == 0.5f);

    juce::TemporaryFile folder;
    juce::File output;
    REQUIRE(service.prepareDragWav("Break", folder.getFile(), output).wasOk());
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(output.createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    REQUIRE(reader->lengthInSamples == 8);
    juce::AudioBuffer<float> exported(2, 8);
    REQUIRE(reader->read(&exported, 0, 8, 0, true, true));
    for (int i = 0; i < 8; ++i) {
        CHECK(juce::exactlyEqual(exported.getSample(0, i), 0.25f));
        CHECK(juce::exactlyEqual(exported.getSample(1, i), -0.25f));
    }
}
