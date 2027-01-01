// SPDX-License-Identifier: GPL-3.0-or-later
// Shared background offline WAV render worker (generation-stamped) & temp MIDI drag writer.
#pragma once

#include <hba/core/wav.h>
#include <hba/host/directory.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <atomic>
#include <concepts>
#include <cstdint>
#include <functional>
#include <span>
#include <utility>
#include <vector>

namespace hba::host {

class PendingWav;

inline constexpr int kKeptExports = 8; // in a product's temporary export folder, whatever their age

inline juce::File uniqueExportFile(const juce::File& target) {
    return target.getSiblingFile(target.getFileNameWithoutExtension() + " " + juce::Uuid().toString() +
                                 target.getFileExtension());
}

// The name uniqueExportFile was given, without what it added.
inline juce::String exportName(const juce::File& file) {
    constexpr int kAdded = 33; // a space and a Uuid's 32 digits
    const auto stem = file.getFileNameWithoutExtension();
    const auto added = stem.getLastCharacters(kAdded);
    const bool unique =
        stem.length() > kAdded && added[0] == ' ' && added.substring(1).containsOnly("0123456789abcdef");
    return (unique ? stem.dropLastCharacters(kAdded) : stem) + file.getFileExtension();
}

inline juce::File exportRoot() {
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("HumanBeingAudio");
}

// <temp>/HumanBeingAudio/<product>, where a product's drag-out files are written, made if it is missing: an invalid
// File when it can't be.
inline juce::File exportFolder(const juce::String& product) {
    auto dir = exportRoot().getChildFile(product);
    return ensureDirectory(dir).wasOk() ? dir : juce::File{};
}

// Deletes the files beyond the newest maxKeep once they are over a day old. Only for the temporary export folder: a
// host has its own copy of each file there (keepForHost), or has read it whole (MIDI).
inline void pruneExports(const juce::File& dir, const juce::String& pattern, int maxKeep) {
    if (!dir.isAChildOf(exportRoot()))
        return;
    auto existing = dir.findChildFiles(juce::File::findFiles, false, pattern);
    if (existing.size() <= maxKeep)
        return;
    std::sort(existing.begin(), existing.end(), [](const juce::File& a, const juce::File& b) {
        return a.getLastModificationTime() > b.getLastModificationTime();
    });
    for (int i = std::max(0, maxKeep); i < existing.size(); ++i)
        if (existing[i].getLastModificationTime() < juce::Time::getCurrentTime() - juce::RelativeTime::days(1))
            existing[i].deleteFile();
}

// Whether `copy` still holds everything in `file`, a file or a folder. A host writes files of its own beside the audio
// in a folder, so more in the copy is no difference.
inline bool holdsSame(const juce::File& copy, const juce::File& file) {
    if (!file.isDirectory())
        return copy.hasIdenticalContentTo(file);
    if (!copy.isDirectory())
        return false;
    for (const auto& child : file.findChildFiles(juce::File::findFiles, true))
        if (!copy.getChildFile(child.getRelativePathFrom(file)).hasIdenticalContentTo(child))
            return false;
    return true;
}

// The file to give a host for `file`. A host may go on playing a dropped WAV from where it lies, and the system empties
// the temporary folder, so a WAV or a folder of them from there is copied into `kept` first, under the name the player
// knows. The same audio dragged again is the same copy. `file` itself when it needs none, or none can be made.
inline juce::File keepForHost(const juce::File& file, const juce::File& kept) {
    const bool folder = file.isDirectory();
    if (!file.isAChildOf(exportRoot()) || !(folder || file.hasFileExtension("wav")))
        return file;
    if (ensureDirectory(kept).failed())
        return file;
    const auto name = folder ? file.getFileName() : exportName(file);
    const auto ending = folder ? juce::String() : file.getFileExtension();
    auto target = kept.getChildFile(name);
    for (int n = 2; target.exists(); ++n) {
        if (holdsSame(target, file))
            return target;
        target = kept.getChildFile(name.dropLastCharacters(ending.length()) + " " + juce::String(n) + ending);
    }
    if (folder ? file.copyDirectoryTo(target) : file.copyFileTo(target))
        return target;
    target.deleteRecursively();
    return file;
}

// <name><suffix> in the product's export folder, the name made a legal file name and the product's own when that
// leaves nothing (the suffix, such as " C3 2 bars.wav", is the caller's and taken as it is): an invalid File when the
// folder can't be made.
inline juce::File exportFile(const juce::String& product, const juce::String& name, const juce::String& suffix) {
    const auto dir = exportFolder(product);
    if (dir == juce::File{})
        return {};
    const auto legal = juce::File::createLegalFileName(name).trim();
    return dir.getChildFile((legal.isEmpty() ? product : legal) + suffix);
}

// Writes a uniquely named temporary .mid file in the product's export folder and returns it (an invalid File on
// failure). Files beyond the newest maxKeep are deleted once they are over a day old.
inline juce::File writeTempMidiFile(const juce::String& productSubdir, const juce::String& filename,
                                    std::span<const std::uint8_t> bytes, int maxKeep = kKeptExports) {
    const auto dir = bytes.empty() ? juce::File{} : exportFolder(productSubdir);
    if (dir == juce::File{})
        return {};
    const auto file = uniqueExportFile(dir.getChildFile(filename));
    if (!file.replaceWithData(bytes.data(), bytes.size()))
        return {};

    pruneExports(dir, "*.mid", maxKeep);
    return file;
}

// Handed to a cancellable render callback. requested() turns true once the worker is being destroyed
// or the render it is running has been superseded (invalidate()); the callback should then return
// promptly (any partial audio is discarded). Poll it every block or so; it is a few atomic loads.
class RenderCancel {
  public:
    RenderCancel(const juce::Thread& worker, const std::atomic<std::uint64_t>& generation,
                 std::uint64_t renderGeneration) noexcept
        : worker_(&worker), generation_(&generation), renderGeneration_(renderGeneration) {}

    bool requested() const noexcept {
        return worker_->threadShouldExit() || generation_->load(std::memory_order_acquire) != renderGeneration_;
    }
    explicit operator bool() const noexcept { return requested(); }

  private:
    const juce::Thread* worker_;
    const std::atomic<std::uint64_t>* generation_;
    std::uint64_t renderGeneration_;
};

// Renders a stereo-interleaved WAV on a background thread. The render callback is either
//   std::vector<float>(const RequestT&)                       -- runs to completion, or
//   std::vector<float>(const RequestT&, const RenderCancel&)  -- cancellable (preferred).
// Destroying the worker (e.g. closing the plugin mid-bounce) tells a cancellable render to stop and
// waits for it to return; a non-cancellable one runs to completion first. The thread is never killed:
// a killed render could still hold the allocator's or the file system's locks and wedge the host.
//
// StateT is an enum with idle, rendering, ready and failed. start() returns false while a render is
// running; the WAV goes to a uniquely named sibling of `target`, which file() returns once state() is
// ready. start(), invalidate(), state() and file() are for the message thread.
template <typename RequestT, typename StateT> class OfflineWavWorker final : private juce::Thread {
  public:
    using RenderFn = std::function<std::vector<float>(const RequestT&, const RenderCancel&)>;

    template <typename Fn>
        requires std::invocable<Fn&, const RequestT&, const RenderCancel&> || std::invocable<Fn&, const RequestT&>
    OfflineWavWorker(const juce::String& threadName, Fn&& renderFn)
        : juce::Thread(threadName), renderFn_(wrap(std::forward<Fn>(renderFn))),
          cancellable_(std::invocable<Fn&, const RequestT&, const RenderCancel&>) {}

    ~OfflineWavWorker() override { stopThread(); }

    bool cancellable() const noexcept { return cancellable_; }

    StateT state() const noexcept {
        // The render publishes its result before JUCE finishes thread cleanup.
        // Report completion only when start() can accept another request.
        if (isThreadRunning())
            return StateT::rendering;
        const auto result = state_.load(std::memory_order_acquire);
        return activeGen_.load(std::memory_order_acquire) == generation_.load(std::memory_order_acquire) ? result
                                                                                                         : StateT::idle;
    }

    bool start(const RequestT& request, const juce::File& target, int sampleRate) {
        const juce::ScopedLock guard(lock_);
        if (isThreadRunning())
            return false;
        const std::uint64_t gen = generation_.fetch_add(1, std::memory_order_acq_rel) + 1u;
        activeGen_.store(gen, std::memory_order_release);
        if (target == juce::File{}) {
            state_.store(StateT::failed, std::memory_order_release);
            return false;
        }
        request_ = request;
        target_ = uniqueExportFile(target);
        sampleRate_ = sampleRate;
        state_.store(StateT::rendering, std::memory_order_release);
        if (startThread())
            return true;
        state_.store(StateT::failed, std::memory_order_release);
        return false;
    }

    // Supersedes the running render: its result is discarded and a cancellable callback is told to stop.
    void invalidate() noexcept { generation_.fetch_add(1, std::memory_order_acq_rel); }

    juce::File file() const {
        const juce::ScopedLock scoped(lock_);
        return state() == StateT::ready ? target_ : juce::File{};
    }

  private:
    friend class PendingWav;
    template <typename Fn> static RenderFn wrap(Fn&& fn) {
        if constexpr (std::invocable<Fn&, const RequestT&, const RenderCancel&>)
            return RenderFn(std::forward<Fn>(fn));
        else
            return [render = std::forward<Fn>(fn)](const RequestT& request, const RenderCancel&) mutable {
                return render(request);
            };
    }

    void run() override {
        try {
            renderToFile();
        } catch (...) {
            // JUCE thread entry points must contain exceptions from the render callback and file I/O.
            state_.store(StateT::failed, std::memory_order_release);
        }
    }

    void renderToFile() {
        const std::uint64_t myGen = activeGen_.load(std::memory_order_acquire);
        RequestT req;
        juce::File target;
        int sampleRate = 48000;
        {
            const juce::ScopedLock scoped(lock_);
            req = std::move(request_);
            target = target_;
            sampleRate = sampleRate_;
        }
        const auto audio = renderFn_(req, RenderCancel(*this, generation_, myGen));
        if (threadShouldExit() || generation_.load(std::memory_order_acquire) != myGen) {
            state_.store(StateT::idle, std::memory_order_release);
            return;
        }
        juce::TemporaryFile temporary(target);
        const bool ok =
            !audio.empty() && ensureDirectory(target.getParentDirectory()).wasOk() &&
            hba::core::writeWavFloat(temporary.getFile().getFullPathName().toStdString(), audio, 2, sampleRate) &&
            temporary.overwriteTargetFileWithTemporary();
        if (ok)
            pruneExports(target.getParentDirectory(), "*.wav", kKeptExports);
        state_.store(ok ? StateT::ready : StateT::failed, std::memory_order_release);
    }

    RenderFn renderFn_;
    bool cancellable_ = false;
    mutable juce::CriticalSection lock_;
    RequestT request_{};
    juce::File target_{};
    int sampleRate_ = 48000;
    std::atomic<std::uint64_t> generation_{0};
    std::atomic<std::uint64_t> activeGen_{0};
    std::atomic<StateT> state_{StateT::idle};
};

} // namespace hba::host
