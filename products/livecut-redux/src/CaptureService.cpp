// SPDX-License-Identifier: GPL-3.0-or-later
#include "CaptureService.h"

#include <hba/host/offline_export.h>
#include <lc/params.h>

#include <algorithm>
#include <cmath>

namespace livecut
{
CaptureService::~CaptureService() { worker.removeAllJobs (true, -1); }

void CaptureService::finish (Operation next, const juce::String& error)
{
    {
        const std::lock_guard lock (snapshotMutex);
        errorMessage = error;
    }
    operation.store (next, std::memory_order_release);
    working.store (false, std::memory_order_release);
}

bool CaptureService::requestCapture()
{
    if (working.exchange (true, std::memory_order_acq_rel))
        return false;
    auto lease = std::make_shared<PhraseCapture::Lease> (recorder.acquireLatest());
    if (! *lease)
    {
        finish (recorder.hasLatest() ? Operation::busy : Operation::empty);
        return false;
    }
    operation.store (Operation::capturing, std::memory_order_release);
    worker.addJob ([this, lease]
    {
        try
        {
            auto phrase = std::make_shared<CapturedPhrase>();
            phrase->sampleRate = lease->sampleRate();
            phrase->spectralWarmup = lease->spectralWarmup();
            for (std::size_t channel = 0; channel < 2; ++channel)
            {
                const auto samples = lease->channel (channel);
                phrase->channels[channel].assign (samples.begin(), samples.end());
            }
            {
                const std::lock_guard lock (snapshotMutex);
                snapshot = std::move (phrase);
            }
            *lease = {};
            finish (Operation::captured);
        }
        catch (const std::exception& error)
        {
            *lease = {};
            finish (Operation::error, "Capture failed: " + juce::String (error.what()));
        }
    });
    return true;
}

std::shared_ptr<const CapturedPhrase> CaptureService::captured() const
{
    const std::lock_guard lock (snapshotMutex);
    return snapshot;
}

bool CaptureService::requestSave (const juce::File& target)
{
    if (working.exchange (true, std::memory_order_acq_rel))
        return false;
    auto phrase = captured();
    if (phrase != nullptr) {
        operation.store(Operation::saving, std::memory_order_release);
        worker.addJob([this, phrase, target] {
            const auto result = writeWav(*phrase, target);
            finish(result.wasOk() ? Operation::saved : Operation::error, result.getErrorMessage());
        });
        return true;
    }
    auto lease = std::make_shared<PhraseCapture::Lease>(recorder.acquireLatest());
    if (!*lease) {
        finish(recorder.hasLatest() ? Operation::busy : Operation::empty);
        return false;
    }
    operation.store (Operation::saving, std::memory_order_release);
    worker.addJob([this, lease, target] {
        try {
            CapturedPhrase latest;
            latest.sampleRate = lease->sampleRate();
            latest.spectralWarmup = lease->spectralWarmup();
            for (std::size_t ch = 0; ch < 2; ++ch) {
                const auto samples = lease->channel(ch);
                latest.channels[ch].assign(samples.begin(), samples.end());
            }
            *lease = {};
            const auto result = writeWav(latest, target);
            finish(result.wasOk() ? Operation::saved : Operation::error, result.getErrorMessage());
        } catch (const std::exception& error) {
            *lease = {};
            finish(Operation::error, "Save failed: " + juce::String(error.what()));
        }
    });
    return true;
}

juce::Result CaptureService::prepareDragWav(const juce::String& label, const juce::File& dir, juce::File& output) {
    output = juce::File{};
    CapturedPhrase phrase;
    // Like Save, Drag exports the phrase Capture froze; only without one does it take the latest.
    if (const auto snap = captured(); snap != nullptr) {
        phrase = *snap;
    } else if (auto lease = recorder.acquireLatest()) {
        phrase.sampleRate = lease.sampleRate();
        phrase.spectralWarmup = lease.spectralWarmup();
        for (std::size_t ch = 0; ch < 2; ++ch) {
            const auto samples = lease.channel(ch);
            phrase.channels[ch].assign(samples.begin(), samples.end());
        }
    }
    if (phrase.size() == 0 || !(phrase.sampleRate > 0.0))
        return juce::Result::fail("Play a complete phrase before dragging a WAV.");

    if (const auto created = dir.createDirectory(); created.failed())
        return juce::Result::fail("Cannot create the capture folder " + dir.getFullPathName() + ". " +
                                  created.getErrorMessage());
    auto name = juce::File::createLegalFileName(label.trim());
    if (name.isEmpty())
        name = "Phrase";
    const auto target = hba::host::uniqueExportFile(dir.getChildFile("Livecut-" + name + ".wav"));
    if (const auto result = writeWav(phrase, target); result.failed())
        return juce::Result::fail(result.getErrorMessage() + " (" + target.getFullPathName() + ")");
    output = target;
    return juce::Result::ok();
}

juce::Result CaptureService::exportBarClip(const CapturedPhrase& audio, const lc::BarSummary& meta, int barCount,
                                           const juce::File& dir, juce::File& output) {
    output = juce::File{};
    if (audio.size() == 0 || !(audio.sampleRate > 0.0))
        return juce::Result::fail("Play at least one bar before dragging a WAV.");
    if (const auto created = dir.createDirectory(); created.failed())
        return juce::Result::fail("Cannot create the capture folder " + dir.getFullPathName() + ". " +
                                  created.getErrorMessage());
    const int bpmInt = std::max(1, static_cast<int>(std::lround(meta.bpm)));
    const int barsNum = std::max(1, barCount);
    const std::size_t procIdx =
        std::min<std::size_t>(meta.procedure, static_cast<std::size_t>(lc::kProcedureCount - 1));
    const juce::String modeName{std::string(lc::choices::procedure[procIdx])};
    const juce::String stem = "Livecut-" + juce::String(bpmInt) + "bpm-" + juce::String(barsNum) + "bar-" +
                              juce::File::createLegalFileName(modeName) + "-s" + juce::String(meta.seed);
    const auto target = hba::host::uniqueExportFile(dir.getChildFile(stem + ".wav"));
    const double totalBeats = meta.complete
                                  ? static_cast<double>(barsNum) * static_cast<double>(meta.beatsPerBar)
                                  : (static_cast<double>(audio.size()) / audio.sampleRate) * (meta.bpm / 60.0);
    if (const auto result = writeWav(audio, target, meta.bpm, totalBeats, static_cast<double>(meta.beatsPerBar));
        result.failed())
        return juce::Result::fail(result.getErrorMessage() + " (" + target.getFullPathName() + ")");
    output = target;
    return juce::Result::ok();
}

juce::Result CaptureService::prepareBarRangeDragWav(std::uint64_t fromSerial, std::uint64_t toSerial,
                                                    const juce::File& dir, juce::File& output) {
    CapturedPhrase audio;
    lc::BarSummary meta;
    int barCount = 0;
    if (!barRecorder.copyRange(fromSerial, toSerial, audio, meta, barCount, true))
        return juce::Result::fail("That bar has already rolled out of the capture buffer.");
    return exportBarClip(audio, meta, barCount, dir, output);
}

juce::Result CaptureService::preparePinnedDragWav(std::uint64_t pinId, const juce::File& dir, juce::File& output) {
    std::shared_ptr<const CapturedPhrase> audio;
    lc::BarSummary meta;
    {
        const std::lock_guard lock(snapshotMutex);
        for (const auto& clip : pinnedClips) {
            if (clip.pinId == pinId) {
                audio = clip.audio;
                meta = clip.meta;
                break;
            }
        }
    }
    if (audio == nullptr)
        return juce::Result::fail("That pinned bar is no longer saved.");
    return exportBarClip(*audio, meta, 1, dir, output);
}

juce::Result CaptureService::prepareRecentBarsDragWav(int barCount, const juce::File& dir, juce::File& output) {
    CapturedPhrase audio;
    lc::BarSummary meta;
    int actualBars = 0;
    if (!barRecorder.copyLatestBars(barCount, audio, meta, actualBars, true))
        return juce::Result::fail("Play at least one bar before dragging a WAV.");
    return exportBarClip(audio, meta, actualBars, dir, output);
}

bool CaptureService::togglePinBar(std::uint64_t serial) {
    if (serial == 0)
        return false;
    {
        const std::lock_guard lock(snapshotMutex);
        for (auto it = pinnedClips.begin(); it != pinnedClips.end(); ++it) {
            if (it->sourceSerial == serial) {
                pinnedClips.erase(it);
                pinRevision.fetch_add(1, std::memory_order_release);
                return true;
            }
        }
    }
    auto copied = std::make_shared<CapturedPhrase>();
    lc::BarSummary meta;
    int count = 0;
    if (!barRecorder.copyRange(serial, serial, *copied, meta, count, true))
        return false;
    {
        const std::lock_guard lock(snapshotMutex);
        if (static_cast<int>(pinnedClips.size()) >= lc::kMaxPinnedBars)
            pinnedClips.erase(pinnedClips.begin());
        const std::uint64_t id = nextPinId++;
        meta.pinId = id;
        meta.pinned = true;
        meta.recording = false;
        pinnedClips.push_back({id, serial, meta, std::move(copied)});
        pinRevision.fetch_add(1, std::memory_order_release);
    }
    return true;
}

bool CaptureService::unpinBar(std::uint64_t pinId) {
    if (pinId == 0)
        return false;
    const std::lock_guard lock(snapshotMutex);
    for (auto it = pinnedClips.begin(); it != pinnedClips.end(); ++it) {
        if (it->pinId == pinId) {
            pinnedClips.erase(it);
            pinRevision.fetch_add(1, std::memory_order_release);
            return true;
        }
    }
    return false;
}

std::uint64_t CaptureService::barHistoryRevision() const noexcept {
    return barRecorder.revision() + pinRevision.load(std::memory_order_acquire) * 1000003ull;
}

lc::BarHistoryView CaptureService::barHistoryView(std::uint64_t auditionId, bool auditionIsPin,
                                                  float auditionProgress) const {
    lc::BarHistoryView view;
    view.revision = barHistoryRevision();
    view.rolling = barRecorder.snapshotBars();
    view.auditionId = auditionId;
    view.auditionIsPin = auditionIsPin;
    view.auditionProgress = auditionProgress;
    {
        const std::lock_guard lock(snapshotMutex);
        view.pinned.reserve(pinnedClips.size());
        for (const auto& clip : pinnedClips) {
            view.pinned.push_back(clip.meta);
            for (auto& bar : view.rolling) {
                if (bar.serial == clip.sourceSerial) {
                    bar.pinned = true;
                    bar.pinId = clip.pinId;
                }
            }
        }
    }
    return view;
}

bool CaptureService::extractBarAudio(std::uint64_t id, bool isPin, CapturedPhrase& out) const {
    if (id == 0)
        return false;
    if (isPin) {
        const std::lock_guard lock(snapshotMutex);
        for (const auto& clip : pinnedClips) {
            if (clip.pinId == id && clip.audio != nullptr) {
                out = *clip.audio;
                return true;
            }
        }
        return false;
    }
    lc::BarSummary meta;
    int count = 0;
    return barRecorder.copyRange(id, id, out, meta, count, true);
}

bool CaptureService::hasAnyBar() const noexcept {
    if (barRecorder.hasAnyBar())
        return true;
    const std::lock_guard lock(snapshotMutex);
    return !pinnedClips.empty();
}

juce::Result CaptureService::writeWav(const CapturedPhrase& phrase, const juce::File& target, double bpm,
                                      double totalBeats, double beatsPerBar) {
    if (phrase.size() == 0 || phrase.channels[1].size() != phrase.size() || ! (phrase.sampleRate > 0.0))
        return juce::Result::fail ("No complete stereo phrase to save");
    juce::TemporaryFile temporary (target);
    auto fileStream = temporary.getFile().createOutputStream();
    if (fileStream == nullptr)
        return juce::Result::fail ("Cannot create WAV in the selected folder");
    auto* checkedStream = fileStream.get();
    std::unique_ptr<juce::OutputStream> stream = std::move (fileStream);
    juce::WavAudioFormat format;
    auto options = juce::AudioFormatWriterOptions()
                       .withSampleRate(phrase.sampleRate)
                       .withChannelLayout(juce::AudioChannelSet::stereo())
                       .withBitsPerSample(32)
                       .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    if (std::isfinite(bpm) && bpm > 0.0 && std::isfinite(totalBeats) && totalBeats > 0.0) {
        const double bpb = (std::isfinite(beatsPerBar) && beatsPerBar > 0.0) ? beatsPerBar : 4.0;
        const bool halfBeat = std::abs(bpb - std::round(bpb)) > 0.01;
        const int numerator = std::max(1, static_cast<int>(std::lround(halfBeat ? bpb * 2.0 : bpb)));
        const int denominator = halfBeat ? 8 : 4;
        std::unordered_map<juce::String, juce::String> meta;
        meta[juce::WavAudioFormat::acidOneShot] = "0";
        meta[juce::WavAudioFormat::acidStretch] = "1";
        meta[juce::WavAudioFormat::acidTempo] = juce::String(bpm, 2);
        meta[juce::WavAudioFormat::acidBeats] = juce::String(std::max(1, static_cast<int>(std::lround(totalBeats))));
        meta[juce::WavAudioFormat::acidNumerator] = juce::String(numerator);
        meta[juce::WavAudioFormat::acidDenominator] = juce::String(denominator);
        options = options.withMetadataValues(meta);
    }
    auto writer = format.createWriterFor (stream, options);
    if (writer == nullptr)
        return juce::Result::fail ("Cannot create a stereo 32-bit float WAV writer");
    // Bound the writer's interleaving scratch space, whatever the phrase's length (up to PhraseCapture::maxSeconds).
    constexpr std::size_t chunkFrames = 8192;
    for (std::size_t offset = 0; offset < phrase.size(); offset += chunkFrames)
    {
        const auto count = static_cast<int> (std::min (chunkFrames, phrase.size() - offset));
        const float* channels[] { phrase.channels[0].data() + offset, phrase.channels[1].data() + offset, nullptr };
        if (! writer->writeFromFloatArrays (channels, 2, count))
            return juce::Result::fail ("WAV write failed; check free disk space and folder permissions");
    }
    if (! writer->flush())
        return juce::Result::fail ("WAV header write failed");
    checkedStream->flush();
    if (checkedStream->getStatus().failed())
        return juce::Result::fail ("WAV flush failed: " + checkedStream->getStatus().getErrorMessage());
    writer.reset();
    if (! temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Cannot replace the selected WAV file");
    return juce::Result::ok();
}

juce::String CaptureService::statusText() const
{
    juce::String operationText;
    switch (operation.load (std::memory_order_acquire))
    {
        case Operation::capturing: return "Capturing completed phrase...";
        case Operation::captured: operationText = "Captured phrase ready to save; "; break;
        case Operation::saving: return "Writing stereo float WAV...";
        case Operation::saved: operationText = "WAV saved; "; break;
        case Operation::empty:
            if (! recorder.hasLatest())
                operationText = "No completed phrase available to capture; ";
            break;
        case Operation::busy: operationText = "Capture busy; try again; "; break;
        case Operation::error:
        {
            const std::lock_guard lock (snapshotMutex);
            operationText = errorMessage + "; ";
            break;
        }
        case Operation::idle: break;
    }
    if (const auto currentSnapshot = captured(); currentSnapshot != nullptr && currentSnapshot->spectralWarmup)
        operationText += "Captured while spectral path was warming; ";
    const auto previous = recorder.hasLatest() ? " (last full phrase available)" : "";
    switch (recorder.status())
    {
        case PhraseCapture::Status::empty: return operationText + "Play a complete phrase to enable Capture";
        case PhraseCapture::Status::recording: return operationText + "Recording a complete phrase..." + previous;
        case PhraseCapture::Status::ready: return operationText + "Last completed phrase ready to capture";
        case PhraseCapture::Status::interrupted: return operationText + "Waiting for a full phrase" + juce::String (previous);
        case PhraseCapture::Status::busy: return operationText + "Capture busy: new phrase skipped" + juce::String (previous);
        case PhraseCapture::Status::oversize: return operationText + "Phrase exceeds " + juce::String (recorder.capacitySeconds(), 1) + "s capacity" + previous;
    }
    return {};
}
} // namespace livecut
