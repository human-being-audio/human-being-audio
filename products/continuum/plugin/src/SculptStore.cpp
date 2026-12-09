// SPDX-License-Identifier: AGPL-3.0-or-later
#include "SculptStore.h"

#include <hba/core/wav.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

namespace cn {

namespace {
// Reads up to kMaxGiantFftSize frames of WAV/AIFF/FLAC: finite and clamped at the file's rate (raw), and resampled
// to the host rate for the Giant-FFT Sculpt (res).
bool readForSculpt(const juce::File& file, double targetSampleRate, std::vector<float>& rawL, std::vector<float>& rawR,
                   double& srcSr, std::vector<float>& resL, std::vector<float>& resR) {
    if (!file.existsAsFile())
        return false;
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (!reader || reader->lengthInSamples < 256)
        return false;

    const int readSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, kMaxGiantFftSize));
    juce::AudioBuffer<float> raw(static_cast<int>(std::max<unsigned int>(1u, reader->numChannels)), readSamples);
    if (!reader->read(&raw, 0, readSamples, 0, true, reader->numChannels > 1))
        return false;

    const float* rL = raw.getReadPointer(0);
    const float* rR = raw.getNumChannels() > 1 ? raw.getReadPointer(1) : rL;
    srcSr = reader->sampleRate > 8000.0 ? reader->sampleRate : 48000.0;
    const double dstSr = std::max(targetSampleRate, 8000.0);

    rawL.assign(static_cast<std::size_t>(readSamples), 0.0f);
    rawR.assign(static_cast<std::size_t>(readSamples), 0.0f);
    for (int i = 0; i < readSamples; ++i) {
        rawL[static_cast<std::size_t>(i)] = std::isfinite(rL[i]) ? std::clamp(rL[i], -100.0f, 100.0f) : 0.0f;
        rawR[static_cast<std::size_t>(i)] = std::isfinite(rR[i]) ? std::clamp(rR[i], -100.0f, 100.0f) : 0.0f;
    }

    const int outLen = std::clamp(static_cast<int>(std::lround(static_cast<double>(readSamples) * dstSr / srcSr)), 512,
                                  kMaxGiantFftSize);
    resL.assign(static_cast<std::size_t>(outLen), 0.0f);
    resR.assign(static_cast<std::size_t>(outLen), 0.0f);
    for (int i = 0; i < outLen; ++i) {
        const double pos = static_cast<double>(i) * srcSr / dstSr;
        const int i0 = std::clamp(static_cast<int>(std::floor(pos)), 0, readSamples - 1);
        const int i1 = std::min(i0 + 1, readSamples - 1);
        const float f = static_cast<float>(pos - static_cast<double>(i0));
        resL[static_cast<std::size_t>(i)] =
            rawL[static_cast<std::size_t>(i0)] * (1.0f - f) + rawL[static_cast<std::size_t>(i1)] * f;
        resR[static_cast<std::size_t>(i)] =
            rawR[static_cast<std::size_t>(i0)] * (1.0f - f) + rawR[static_cast<std::size_t>(i1)] * f;
    }
    return true;
}

// Writes a capture as a 32-bit float WAV through a temporary file, so a crash never leaves half a capture behind.
bool writeCapture(const juce::File& file, const std::vector<float>& left, const std::vector<float>& right,
                  double sampleRate) {
    if (!file.getParentDirectory().createDirectory())
        return false;
    const std::size_t n = std::min(left.size(), right.size());
    std::vector<float> interleaved(n * 2u);
    for (std::size_t i = 0; i < n; ++i) {
        interleaved[i * 2u] = left[i];
        interleaved[i * 2u + 1u] = right[i];
    }
    juce::TemporaryFile temp(file);
    return hba::core::writeWavFloat(temp.getFile().getFullPathName().toStdString(), interleaved, 2,
                                    static_cast<int>(std::lround(sampleRate))) &&
           temp.overwriteTargetFileWithTemporary();
}
} // namespace

SculptStore::SculptStore(OnPublishSculpt onSculpt, OnPublishCorpus onCorpus, OnPublishCaptureB onCapB)
    : juce::Thread("Continuum Giant-FFT Worker"), onSculpt_(std::move(onSculpt)), onCorpus_(std::move(onCorpus)),
      onCapB_(std::move(onCapB)) {
    startThread();
}

SculptStore::~SculptStore() {
    *alive_ = false;
    ticketCounter_.fetch_add(1, std::memory_order_acq_rel);
    corpusTicketCounter_.fetch_add(1, std::memory_order_acq_rel);
    signalThreadShouldExit();
    wakeEvent_.signal();
    stopThread(-1);
}

std::string SculptStore::label() const {
    const juce::ScopedLock sl(lock_);
    if (currentSculpt_ && currentSculpt_->valid())
        return currentSculpt_->label;
    return "LIVE RING";
}

std::array<std::uint8_t, kSculptHeatCols * kSculptHeatRows> SculptStore::heatmap() const {
    const juce::ScopedLock sl(lock_);
    if (currentSculpt_ && currentSculpt_->valid())
        return currentSculpt_->sculptHeatmap;
    return {};
}

std::array<SculptBuffer::PeakShift, 16> SculptStore::shifts() const {
    const juce::ScopedLock sl(lock_);
    if (currentSculpt_ && currentSculpt_->valid())
        return currentSculpt_->shifts;
    return {};
}

SculptHandle SculptStore::currentSculpt() const {
    const juce::ScopedLock sl(lock_);
    return currentSculpt_;
}

CorpusHandle SculptStore::currentUserCorpus() const {
    const juce::ScopedLock sl(lock_);
    return currentCorpus_;
}

std::string SculptStore::userCorpusLabel() const {
    const juce::ScopedLock sl(lock_);
    return userCorpusLabel_;
}

void SculptStore::submitCapture(std::vector<float> left, std::vector<float> right, double sampleRate, double bpm,
                                int bars, SculptMode mode, double delayWarp, double echoRate, double sculptSpread,
                                double sculptAmpWeight, std::string label) {
    if (left.size() < 512)
        return;
    const auto ticket = ticketCounter_.fetch_add(1, std::memory_order_acq_rel) + 1;
    {
        const juce::ScopedLock sl(lock_);
        pendingJob_ = {};
        pendingJob_.hasNewPcm = true;
        pendingJob_.left = std::move(left);
        pendingJob_.right = std::move(right);
        pendingJob_.sampleRate = sampleRate;
        pendingJob_.bpm = bpm;
        pendingJob_.bars = bars;
        pendingJob_.label = std::move(label);
        pendingJob_.mode = mode;
        pendingJob_.delayWarp = delayWarp;
        pendingJob_.echoRate = echoRate;
        pendingJob_.sculptSpread = sculptSpread;
        pendingJob_.sculptAmpWeight = sculptAmpWeight;
        pendingJob_.ticket = ticket;
        hasPendingJob_ = true;
    }
    state_.store(ui::SculptState::sculpting, std::memory_order_release);
    wakeEvent_.signal();
}

bool SculptStore::saveCapture(const juce::File& file, const std::vector<float>& left, const std::vector<float>& right,
                              double sampleRate) {
    return file.existsAsFile() || writeCapture(file, left, right, sampleRate);
}

juce::File SculptStore::captureDirectory() { return hba::host::studioUserDirectory("Continuum", "Captures"); }

juce::File SculptStore::captureFileFor(const std::vector<float>& left, const std::vector<float>& right,
                                       double sampleRate, const std::string& label) {
    std::uint64_t hash = 14695981039346656037ull; // FNV-1a over the samples and the rate
    const auto mix = [&hash](std::uint64_t v) { hash = (hash ^ v) * 1099511628211ull; };
    for (const float s : left)
        mix(std::bit_cast<std::uint32_t>(s));
    for (const float s : right)
        mix(std::bit_cast<std::uint32_t>(s));
    mix(std::bit_cast<std::uint64_t>(sampleRate));
    const auto name = juce::String(label) + " " + juce::String::toHexString(static_cast<juce::int64>(hash));
    return captureDirectory().getChildFile(juce::File::createLegalFileName(name) + ".wav");
}

bool SculptStore::loadCapture(const juce::File& file, double targetSampleRate, double bpm, int bars, SculptMode mode,
                              double delayWarp, double echoRate, double sculptSpread, double sculptAmpWeight,
                              std::string label) {
    std::vector<float> rawL, rawR, resL, resR;
    double srcSr = 48000.0;
    if (!readForSculpt(file, targetSampleRate, rawL, rawR, srcSr, resL, resR))
        return false;
    submitCapture(std::move(resL), std::move(resR), std::max(targetSampleRate, 8000.0), bpm, bars, mode, delayWarp,
                  echoRate, sculptSpread, sculptAmpWeight, std::move(label));
    return true;
}

void SculptStore::requestResculpt(SculptMode mode, double delayWarp, double echoRate, double sculptSpread,
                                  double sculptAmpWeight) {
    const juce::ScopedLock sl(lock_);
    // Preserve an unconsumed fresh-PCM capture job if one is already queued!
    const bool hasQueuedPcm = hasPendingJob_ && pendingJob_.hasNewPcm;
    if (!hasQueuedPcm && (!cachedSource_ || !cachedSource_->valid()))
        return;
    const auto ticket = ticketCounter_.fetch_add(1, std::memory_order_acq_rel) + 1;
    if (!hasQueuedPcm)
        pendingJob_.hasNewPcm = false;
    pendingJob_.mode = mode;
    pendingJob_.delayWarp = delayWarp;
    pendingJob_.echoRate = echoRate;
    pendingJob_.sculptSpread = sculptSpread;
    pendingJob_.sculptAmpWeight = sculptAmpWeight;
    pendingJob_.ticket = ticket;
    hasPendingJob_ = true;
    state_.store(ui::SculptState::sculpting, std::memory_order_release);
    wakeEvent_.signal();
}

bool SculptStore::loadAudioFile(const juce::File& file, double targetSampleRate, int fftSize, double bpm, int bars,
                                SculptMode mode, double delayWarp, double echoRate, double sculptSpread,
                                double sculptAmpWeight) {
    std::vector<float> rawCopyL, rawCopyR, resL, resR;
    double srcSr = 48000.0;
    if (!readForSculpt(file, targetSampleRate, rawCopyL, rawCopyR, srcSr, resL, resR))
        return false;
    const double dstSr = std::max(targetSampleRate, 8000.0);

    const std::string stem = file.getFileNameWithoutExtension().toStdString();

    const auto cTicket = corpusTicketCounter_.fetch_add(1, std::memory_order_acq_rel) + 1;
    {
        const juce::ScopedLock sl(lock_);
        cachedUserL_ = rawCopyL;
        cachedUserR_ = rawCopyR;
        cachedUserSr_ = srcSr;
        userCorpusLabel_ = stem;
        // Built on the worker thread, so it never stalls the DAW UI
        pendingCorpusJob_ = {std::move(rawCopyL), std::move(rawCopyR), srcSr, dstSr, fftSize, stem, cTicket};
        hasPendingCorpusJob_ = true;
    }
    hasUserCorpus_.store(true, std::memory_order_release);
    revision_.fetch_add(1, std::memory_order_release);

    // Submit to Giant-FFT Sculpt worker (wakes worker thread for both corpus & sculpt jobs!)
    submitCapture(std::move(resL), std::move(resR), dstSr, bpm, bars, mode, delayWarp, echoRate, sculptSpread,
                  sculptAmpWeight, stem);
    return true;
}

void SculptStore::rebuildUserAudioForFft(int fftSize, double targetSampleRate) {
    const juce::ScopedLock sl(lock_);
    if (!hasUserCorpus_.load(std::memory_order_acquire) || cachedUserL_.empty())
        return;
    const auto cTicket = corpusTicketCounter_.fetch_add(1, std::memory_order_acq_rel) + 1;
    pendingCorpusJob_ = {cachedUserL_, cachedUserR_,     cachedUserSr_, std::max(targetSampleRate, 8000.0),
                         fftSize,      userCorpusLabel_, cTicket};
    hasPendingCorpusJob_ = true;
    wakeEvent_.signal();
}

void SculptStore::browseAudioFileAsync(std::function<void(const juce::File&)> onChosen) {
    chooser_ = std::make_unique<juce::FileChooser>("Import WAV / AIFF / FLAC into Continuum", juce::File{},
                                                   "*.wav;*.aif;*.aiff;*.flac");
    auto alive = alive_;
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [alive, cb = std::move(onChosen)](const juce::FileChooser& fc) {
                              if (!*alive)
                                  return;
                              const auto f = fc.getResult();
                              if (f.existsAsFile() && cb)
                                  cb(f);
                          });
}

void SculptStore::clearSculpt() {
    const juce::ScopedLock sl(lock_);
    ticketCounter_.fetch_add(1, std::memory_order_acq_rel);
    cachedSource_.reset();
    currentSculpt_.reset();
    hasPendingJob_ = false;
    shiftCount_.store(0, std::memory_order_release);
    state_.store(ui::SculptState::idle, std::memory_order_release);
    revision_.fetch_add(1, std::memory_order_release);
    if (onSculpt_)
        onSculpt_(nullptr);
}

void SculptStore::clearUserCorpus() {
    const juce::ScopedLock sl(lock_);
    corpusTicketCounter_.fetch_add(1, std::memory_order_acq_rel);
    currentCorpus_.reset();
    cachedUserL_.clear();
    cachedUserR_.clear();
    userCorpusLabel_.clear();
    hasPendingCorpusJob_ = false;
    hasUserCorpus_.store(false, std::memory_order_release);
    revision_.fetch_add(1, std::memory_order_release);
    if (onCorpus_)
        onCorpus_(nullptr);
    if (onCapB_)
        onCapB_(nullptr);
}

bool SculptStore::waitForIdle(int timeoutMs) {
    const auto start = juce::Time::getMillisecondCounterHiRes();
    while (state() == ui::SculptState::sculpting) {
        if (juce::Time::getMillisecondCounterHiRes() - start > timeoutMs)
            return false;
        juce::Thread::sleep(5);
    }
    return true;
}

void SculptStore::commitSculpt(SculptBuffer buf, std::uint64_t ticket) {
    auto handle = std::make_shared<const SculptBuffer>(std::move(buf));
    const int sc = handle->shiftCount;
    const juce::ScopedLock sl(lock_);
    if (ticket != ticketCounter_.load(std::memory_order_acquire) || !handle->valid())
        return;
    currentSculpt_ = handle;
    shiftCount_.store(sc, std::memory_order_release);
    state_.store(ui::SculptState::ready, std::memory_order_release);
    revision_.fetch_add(1, std::memory_order_release);
    if (onSculpt_)
        onSculpt_(std::move(handle));
}

void SculptStore::run() {
    while (!threadShouldExit()) {
        SculptJob job;
        CorpusJob cJob;
        bool doCorpus = false;
        std::shared_ptr<SculptSource> src;
        {
            const juce::ScopedLock sl(lock_);
            if (hasPendingCorpusJob_) {
                cJob = std::move(pendingCorpusJob_);
                hasPendingCorpusJob_ = false;
                doCorpus = true;
            }
            if (hasPendingJob_) {
                job = std::move(pendingJob_);
                hasPendingJob_ = false;
                src = cachedSource_;
            }
        }
        if (!doCorpus && job.ticket == 0) {
            wakeEvent_.wait(200);
            continue;
        }

        if (doCorpus && cJob.ticket == corpusTicketCounter_.load(std::memory_order_acquire) && !threadShouldExit()) {
            const int n = static_cast<int>(cJob.rawL.size());
            auto corpusCancelled = [this, t = cJob.ticket] {
                return threadShouldExit() || corpusTicketCounter_.load(std::memory_order_acquire) != t;
            };
            if (n >= 64) {
                auto corpus = std::make_shared<CorpusBank>(
                    buildUserCorpusFromPcm(cJob.rawL.data(), cJob.rawR.data(), n, cJob.srcSampleRate, cJob.fftSize,
                                           cJob.targetSampleRate, cJob.label, corpusCancelled));
                if (!corpusCancelled() && corpus->valid()) {
                    auto capB = std::make_shared<CaptureBSpectrum>(buildCaptureBFromPcm(
                        cJob.rawL.data(), cJob.rawR.data(), n, cJob.fftSize, cJob.label, corpusCancelled));
                    const juce::ScopedLock sl(lock_);
                    if (!corpusCancelled()) {
                        currentCorpus_ = corpus;
                        hasUserCorpus_.store(true, std::memory_order_release);
                        revision_.fetch_add(1, std::memory_order_release);
                        if (onCorpus_)
                            onCorpus_(corpus);
                        if (onCapB_)
                            onCapB_(capB);
                    }
                }
            }
        }

        if (job.ticket == 0)
            continue;

        auto cancelled = [this, t = job.ticket] {
            return threadShouldExit() || ticketCounter_.load(std::memory_order_acquire) != t;
        };
        if (job.hasNewPcm) {
            auto analyzed = std::make_shared<SculptSource>(
                analyzeSculptSource(job.left.data(), job.right.data(), static_cast<int>(job.left.size()),
                                    job.sampleRate, job.bpm, job.bars, job.label, cancelled));
            if (cancelled())
                continue;
            {
                const juce::ScopedLock sl(lock_);
                if (job.ticket == ticketCounter_.load(std::memory_order_acquire))
                    cachedSource_ = analyzed;
            }
            src = analyzed;
        }
        if (cancelled())
            continue;
        if (!src || !src->valid()) {
            const juce::ScopedLock sl(lock_);
            if (job.ticket == ticketCounter_.load(std::memory_order_acquire)) {
                state_.store(currentSculpt_ && currentSculpt_->valid() ? ui::SculptState::ready : ui::SculptState::idle,
                             std::memory_order_release);
            }
            continue;
        }

        auto sculpted = renderSculptFromSource(*src, job.mode, job.delayWarp, job.echoRate, job.sculptSpread,
                                               job.sculptAmpWeight, cancelled);
        if (cancelled())
            continue;
        if (sculpted.valid()) {
            commitSculpt(std::move(sculpted), job.ticket);
        } else {
            const juce::ScopedLock sl(lock_);
            if (job.ticket == ticketCounter_.load(std::memory_order_acquire)) {
                state_.store(currentSculpt_ && currentSculpt_->valid() ? ui::SculptState::ready : ui::SculptState::idle,
                             std::memory_order_release);
            }
        }
    }
}

} // namespace cn
