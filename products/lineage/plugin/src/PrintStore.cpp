// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PrintStore.h"

#include <hba/core/note_name.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace ln {

PrintStore::PrintStore(std::function<void(PrintHandle)> onPublish)
    : juce::Thread("Lineage Print Worker"), onPublish_(std::move(onPublish)) {
    startThread();
}

PrintStore::~PrintStore() {
    *alive_ = false;
    signalThreadShouldExit();
    wakeEvent_.signal();
    stopThread(5000);
}

std::string PrintStore::label() const {
    const juce::ScopedLock sl(lock_);
    if (current_.audio)
        return current_.audio->label;
    if (current_.legacy.isValid())
        return !current_.legacy["LineagePrintFile"].toString().isEmpty() ? "File unavailable" : "Stack unavailable";
    return "GEN 1 LIVE";
}

std::array<float, PrintBuffer::kWaveformPoints> PrintStore::peaks() const {
    const juce::ScopedLock sl(lock_);
    return current_.audio ? current_.audio->peaks : std::array<float, PrintBuffer::kWaveformPoints>{};
}

PrintBuffer PrintStore::copyBuffer() const {
    const auto print = snapshot().audio;
    return print ? *print : PrintBuffer{};
}

PrintStore::Snapshot PrintStore::snapshot() const {
    const juce::ScopedLock sl(lock_);
    return current_;
}

void PrintStore::setCurrent(Snapshot print) {
    current_ = std::move(print);
    onPublish_(current_.audio);
    generation_.store(current_.audio ? current_.audio->generation : 0, std::memory_order_release);
    canStepBack_.store(!history_.empty(), std::memory_order_release);
    hasClearable_.store(current_.audio != nullptr || current_.legacy.isValid(), std::memory_order_release);
    printState_.store(current_.audio ? ui::PrintState::ready : ui::PrintState::idle, std::memory_order_release);
    revision_.fetch_add(1, std::memory_order_release);
}

void PrintStore::commitBuffer(PrintBuffer buf, std::uint64_t ticket) {
    auto next = buf.valid() ? std::make_shared<const PrintBuffer>(std::move(buf)) : nullptr;
    const juce::ScopedLock sl(lock_);
    if (ticket != ticketCounter_.load(std::memory_order_acquire))
        return;
    if (!next) {
        printState_.store(current_.audio ? ui::PrintState::ready : ui::PrintState::idle, std::memory_order_release);
        return;
    }
    if (current_.audio || current_.legacy.isValid()) {
        if (history_.size() == 4)
            history_.erase(history_.begin());
        history_.push_back(current_);
    }
    setCurrent({std::move(next), {}});
}

void PrintStore::triggerPrint(const Params& params, const ModRoutes& routes, const ModCurves& curves, double sampleRate,
                              double bpm, int soundingRootNote, bool stackGeneration, int extraStacks) {
    {
        const juce::ScopedLock sl(lock_);
        pendingJob_.params = params;
        pendingJob_.routes = routes;
        pendingJob_.curves = curves;
        pendingJob_.sampleRate = std::isfinite(sampleRate) && sampleRate > 8000.0 ? sampleRate : 48000.0;
        pendingJob_.bpm = std::isfinite(bpm) ? std::clamp(bpm, 40.0, 300.0) : 172.0;
        pendingJob_.rootNote = std::clamp(soundingRootNote, 12, 84);
        pendingJob_.stackGeneration = stackGeneration;
        pendingJob_.extraStacks = std::clamp(extraStacks, 0, 2);
        pendingJob_.ticket = ++ticketCounter_;
        hasPendingJob_ = true;
        printState_.store(ui::PrintState::printing, std::memory_order_release);
    }
    wakeEvent_.signal();
}

void PrintStore::renderSync(const Params& params, const ModRoutes& routes, const ModCurves& curves, double sampleRate,
                            double bpm, int soundingRootNote, bool stackGeneration, int extraStacks) {
    const auto ticket = ++ticketCounter_;
    auto prev = stackGeneration ? snapshot().audio : nullptr;
    const double sr = std::isfinite(sampleRate) && sampleRate > 8000.0 ? sampleRate : 48000.0;
    const double safeBpm = std::isfinite(bpm) ? std::clamp(bpm, 40.0, 300.0) : 172.0;
    const int root = std::clamp(soundingRootNote, 12, 84);
    PrintBuffer buf = Engine::renderPrint(params, routes, curves, sr, safeBpm, root, prev.get(), stackGeneration);
    for (int s = 0; s < std::clamp(extraStacks, 0, 2) && buf.valid(); ++s)
        buf = Engine::renderPrint(params, routes, curves, sr, safeBpm, root, &buf, true);
    commitBuffer(std::move(buf), ticket);
}

static PrintBuffer readAudioFile(const juce::File& file, double targetSampleRate) {
    if (!file.existsAsFile())
        return {};

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 64 || !std::isfinite(reader->sampleRate) ||
        reader->sampleRate < 8000.0 || reader->sampleRate > 384000.0 || reader->numChannels < 1 ||
        reader->numChannels > 32)
        return {};

    const double srcRate = reader->sampleRate;
    const double dstRate = std::isfinite(targetSampleRate) && targetSampleRate > 8000.0
                               ? std::clamp(targetSampleRate, 22050.0, 96000.0)
                               : 48000.0;
    const double ratio = srcRate / dstRate;

    const int maxSrcSamples = static_cast<int>(std::min<juce::int64>(
        reader->lengthInSamples, static_cast<juce::int64>(std::ceil(PrintBuffer::kMaxPrintSamples * ratio))));
    if (maxSrcSamples <= 64)
        return {};
    const int srcCh = std::clamp(static_cast<int>(reader->numChannels), 1, 2);

    juce::AudioBuffer<float> tmp(srcCh, maxSrcSamples);
    if (!reader->read(&tmp, 0, maxSrcSamples, 0, true, srcCh > 1))
        return {};

    const float* inL = tmp.getReadPointer(0);
    const float* inR = srcCh > 1 ? tmp.getReadPointer(1) : inL;

    // 16-tap anti-aliased Lanczos windowed-sinc resampling!
    PrintBuffer buf;
    PrintBuffer::resampleLanczos(inL, inR, maxSrcSamples, srcRate, dstRate, buf.left, buf.right,
                                 PrintBuffer::kMaxPrintSamples);
    const int dstLen = static_cast<int>(buf.left.size());
    if (dstLen <= 64)
        return {};

    float peak = 0.0f;
    for (int i = 0; i < dstLen; ++i) {
        const auto ii = static_cast<std::size_t>(i);
        if (!std::isfinite(buf.left[ii]) || !std::isfinite(buf.right[ii]))
            return {};
        peak = std::max(peak, std::max(std::abs(buf.left[ii]), std::abs(buf.right[ii])));
    }
    if (peak > 1e-5f) {
        const float norm = 0.84f / peak;
        for (int i = 0; i < dstLen; ++i) {
            buf.left[static_cast<std::size_t>(i)] *= norm;
            buf.right[static_cast<std::size_t>(i)] *= norm;
        }
    }

    // 2 ms edge taper for click-free loops
    const int fade = std::min(static_cast<int>(std::lround(0.002 * dstRate)), dstLen / 16);
    for (int i = 0; i < fade; ++i) {
        const float w = static_cast<float>(i) / static_cast<float>(std::max(1, fade));
        buf.left[static_cast<std::size_t>(i)] *= w;
        buf.right[static_cast<std::size_t>(i)] *= w;
        const auto tail = static_cast<std::size_t>(dstLen - 1 - i);
        buf.left[tail] *= w;
        buf.right[tail] *= w;
    }

    buf.length = dstLen;
    buf.sampleRate = dstRate;
    // Automatic YIN fundamental pitch detection so imported stems play in tune chromatically!
    buf.rootMidiNote = PrintBuffer::detectPitchMidi(buf.left.data(), buf.right.data(), dstLen, dstRate, 29);
    buf.generation = 2;

    auto stem = file.getFileNameWithoutExtension();
    if (stem.length() > 14)
        stem = stem.substring(0, 13) + juce::String::fromUTF8("\xe2\x80\xa6");
    buf.label = "EXT \xc2\xb7 " + stem.toStdString() + " \xc2\xb7 " + hba::core::midiNoteName(buf.rootMidiNote, false);
    buf.finalize();
    return buf;
}

bool PrintStore::loadAudioFile(const juce::File& file, double targetSampleRate) {
    auto buf = readAudioFile(file, targetSampleRate);
    if (!buf.valid())
        return false;
    commitBuffer(std::move(buf), ++ticketCounter_);
    return true;
}

void PrintStore::browseAudioFileAsync(std::function<void(const juce::File&)> onChosen) {
    chooser_ = std::make_unique<juce::FileChooser>("Load Audio into Lineage Strata",
                                                   juce::File::getSpecialLocation(juce::File::userMusicDirectory),
                                                   "*.wav;*.aif;*.aiff;*.flac");
    const auto alive = alive_;
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [alive, onChosen = std::move(onChosen)](const juce::FileChooser& fc) {
                              if (!*alive || !onChosen)
                                  return;
                              const auto file = fc.getResult();
                              if (file.existsAsFile())
                                  onChosen(file);
                          });
}

bool PrintStore::stepBack() {
    const juce::ScopedLock sl(lock_);
    if (history_.empty())
        return false;
    ++ticketCounter_;
    hasPendingJob_ = false;
    auto prev = std::move(history_.back());
    history_.pop_back();
    setCurrent(std::move(prev));
    return true;
}

void PrintStore::clear() { restore({}); }

void PrintStore::restore(Snapshot print) {
    const juce::ScopedLock sl(lock_);
    ++ticketCounter_;
    hasPendingJob_ = false;
    history_.clear();
    setCurrent(std::move(print));
}

void PrintStore::restoreSession(Snapshot print, const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                double sampleRate) {
    if (print.legacy.isValid()) {
        PrintBuffer recovered;
        const auto path = print.legacy["LineagePrintFile"].toString();
        if (!path.isEmpty()) {
            if (juce::File::isAbsolutePath(path))
                recovered = readAudioFile(juce::File(path), sampleRate);
        } else if (static_cast<int>(print.legacy["LineagePrintGen"]) == 2) {
            const int root = print.legacy.getProperty("LineagePrintRoot", 29);
            const double bpm = print.legacy.getProperty("LineagePrintBpm", 172.0);
            if (std::isfinite(bpm))
                recovered = Engine::renderPrint(params, routes, curves, sampleRate, std::clamp(bpm, 40.0, 300.0),
                                                std::clamp(root, 12, 84));
        }
        if (recovered.valid())
            print = {std::make_shared<const PrintBuffer>(std::move(recovered)), {}};
    }
    restore(std::move(print));
}

void PrintStore::appendState(juce::ValueTree& session) const {
    const auto saved = snapshot();
    if (saved.legacy.isValid()) {
        for (int i = 0; i < saved.legacy.getNumProperties(); ++i) {
            const auto key = saved.legacy.getPropertyName(i);
            session.setProperty(key, saved.legacy[key], nullptr);
        }
    }
    const auto& print = saved.audio;
    if (!print)
        return;
    juce::MemoryOutputStream pcm(static_cast<size_t>(print->length) * 2 * sizeof(float));
    for (size_t i = 0; i < static_cast<size_t>(print->length); ++i) {
        pcm.writeFloat(print->left[i]);
        pcm.writeFloat(print->right[i]);
    }
    juce::ValueTree asset("Print");
    asset.setProperty("version", 1, nullptr);
    asset.setProperty("pcm", pcm.getMemoryBlock(), nullptr);
    asset.setProperty("rate", print->sampleRate, nullptr);
    asset.setProperty("root", print->rootMidiNote, nullptr);
    asset.setProperty("generation", print->generation, nullptr);
    asset.setProperty("label", juce::String(print->label), nullptr);
    session.appendChild(asset, nullptr);
}

bool PrintStore::decodeState(juce::ValueTree& session, Snapshot& print) {
    const auto asset = session.getChildWithName("Print");
    const bool hasLegacyFile =
        session.hasProperty("LineagePrintFile") && !session["LineagePrintFile"].toString().isEmpty();
    if (!asset.isValid() && (hasLegacyFile || static_cast<int>(session["LineagePrintGen"]) >= 2))
        print.legacy = juce::ValueTree("LegacyPrint");
    for (auto key : {"LineagePrintFile", "LineagePrintGen", "LineagePrintRoot", "LineagePrintBpm"}) {
        if (print.legacy.isValid() && session.hasProperty(key))
            print.legacy.setProperty(key, session[key], nullptr);
        session.removeProperty(key, nullptr);
    }
    if (!asset.isValid())
        return true;
    const auto* pcm = asset["pcm"].getBinaryData();
    constexpr size_t frameBytes = 2 * sizeof(float);
    if (static_cast<int>(asset["version"]) != 1 || pcm == nullptr || pcm->getSize() % frameBytes != 0 ||
        pcm->getSize() <= 64 * frameBytes || pcm->getSize() > PrintBuffer::kMaxPrintSamples * frameBytes ||
        !asset.hasProperty("root") || !asset.hasProperty("generation") || !asset.hasProperty("rate"))
        return false;
    auto next = std::make_shared<PrintBuffer>();
    next->rootMidiNote = asset["root"];
    next->generation = asset["generation"];
    next->sampleRate = asset["rate"];
    if (next->rootMidiNote < 0 || next->rootMidiNote > 127 || next->generation < 2 ||
        next->generation == std::numeric_limits<int>::max() || !std::isfinite(next->sampleRate) ||
        next->sampleRate < 8000.0 || next->sampleRate > 384000.0)
        return false;
    next->label = asset["label"].toString().toStdString();
    const auto frames = pcm->getSize() / frameBytes;
    next->length = static_cast<int>(frames);
    next->left.resize(frames);
    next->right.resize(frames);
    juce::MemoryInputStream input(*pcm, false);
    for (size_t i = 0; i < frames; ++i) {
        next->left[i] = input.readFloat();
        next->right[i] = input.readFloat();
        if (!std::isfinite(next->left[i]) || !std::isfinite(next->right[i]))
            return false;
    }
    next->finalize(); // Compute peaks AND bandlimited octave mipmaps on session recall!
    print.audio = std::move(next);
    session.removeChild(asset, nullptr);
    return true;
}

bool PrintStore::waitForIdle(int timeoutMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(1, timeoutMs));
    while (printState_.load(std::memory_order_acquire) == ui::PrintState::printing) {
        if (std::chrono::steady_clock::now() >= deadline)
            return false;
        juce::Thread::sleep(5);
    }
    return true;
}

void PrintStore::run() {
    while (!threadShouldExit()) {
        wakeEvent_.wait();
        if (threadShouldExit())
            break;

        Job job;
        PrintHandle prev;
        {
            const juce::ScopedLock sl(lock_);
            if (!hasPendingJob_)
                continue;
            job = pendingJob_;
            hasPendingJob_ = false;
            if (job.stackGeneration)
                prev = current_.audio;
        }

        if (ticketCounter_.load(std::memory_order_acquire) != job.ticket)
            continue;

        const auto cancelFn = [&] {
            return threadShouldExit() || ticketCounter_.load(std::memory_order_acquire) != job.ticket;
        };
        PrintBuffer buf = Engine::renderPrint(job.params, job.routes, job.curves, job.sampleRate, job.bpm, job.rootNote,
                                              prev.get(), job.stackGeneration, cancelFn);
        for (int s = 0; s < job.extraStacks && buf.valid() && !cancelFn(); ++s) {
            buf = Engine::renderPrint(job.params, job.routes, job.curves, job.sampleRate, job.bpm, job.rootNote, &buf,
                                      true, cancelFn);
        }

        if (cancelFn())
            continue;

        commitBuffer(std::move(buf), job.ticket);
    }
}

} // namespace ln
