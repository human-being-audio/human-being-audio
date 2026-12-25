// SPDX-License-Identifier: GPL-3.0-or-later
// Shared microtuning host for studio instruments: ODDSound MTS-ESP client (0BSD), MIDI Tuning
// Standard SysEx, and session-persisted Scala .scl / .kbm files travelling inline on the
// processor's ValueTree (so a DAW session reopens identically on any machine).
//
// Precedence (per ODDSound MTS-ESP integration guide step 7):
//   1. Local Scala .scl / .kbm loaded in this instance (overrides MTS-ESP)
//   2. Connected MTS-ESP master (updates held notes live on every audio block)
//   3. Incoming MIDI Tuning Standard (MTS) SysEx
//   4. 12-TET
// The A4 concert reference pitch (415..466 Hz, default 440 Hz) scales cleanly on top (ratio 1.0
// exact at 440 Hz). Audio-thread synchronization is lock-free and allocation-free (RTSan-clean).
#pragma once

#include <hba/core/scala.h>
#include <hba/dsp/tuning.h>
#include <hba/host/realtime_updater.h>
#include <hba/host/state_mailbox.h>
#include <hba/host/studio_dialog.h>
#include <hba/kit/model.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <libMTSClient.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace hba::host {

inline const juce::Identifier kTuningSclProperty{"tuningScl"};
inline const juce::Identifier kTuningKbmProperty{"tuningKbm"};
inline const juce::Identifier kTuningNameProperty{"tuningName"};

// Indirection over libMTSClient so tests can simulate a live MTS-ESP master retuning held notes
// mid-playback even on machines where libMTS.dylib / LIBMTS.dll / libMTS.so is not installed.
struct MtsProvider {
    void* user = nullptr;
    bool (*hasMaster)(void* user, MTSClient* client) noexcept = nullptr;
    bool (*hasSysEx)(void* user, MTSClient* client) noexcept = nullptr;
    double (*noteToFreq)(void* user, MTSClient* client, char note, signed char ch) noexcept = nullptr;
    bool (*shouldFilter)(void* user, MTSClient* client, char note, signed char ch) noexcept = nullptr;
    const char* (*scaleName)(void* user, MTSClient* client) noexcept = nullptr;
    void (*parseMidi)(void* user, MTSClient* client, const unsigned char* data, int len) noexcept = nullptr;

    static MtsProvider live() noexcept {
        return {
            nullptr,
            [](void*, MTSClient* c) noexcept { return c != nullptr && MTS_HasMaster(c); },
            [](void*, MTSClient* c) noexcept { return c != nullptr && MTS_HasReceivedMTSSysEx(c); },
            [](void*, MTSClient* c, char n, signed char ch) noexcept { return MTS_NoteToFrequency(c, n, ch); },
            [](void*, MTSClient* c, char n, signed char ch) noexcept { return MTS_ShouldFilterNote(c, n, ch); },
            [](void*, MTSClient* c) noexcept { return c != nullptr ? MTS_GetScaleName(c) : ""; },
            [](void*, MTSClient* c, const unsigned char* d, int l) noexcept {
                if (c != nullptr)
                    MTS_ParseMIDIDataU(c, d, l);
            },
        };
    }
};

class TuningHost final : private juce::ValueTree::Listener, private RealtimeAsyncUpdater {
  public:
    explicit TuningHost(juce::ValueTree& tree) : tree_(tree), client_(MTS_RegisterClient()) {
        tree_.addListener(this);
        syncFromTree();
    }

    ~TuningHost() override {
        stopUpdates();
        tree_.removeListener(this);
        if (client_ != nullptr) {
            MTS_DeregisterClient(client_);
            client_ = nullptr;
        }
    }

    TuningHost(const TuningHost&) = delete;
    TuningHost& operator=(const TuningHost&) = delete;

    // Stop the async notification timer before sibling members (e.g. Bouncer) are destroyed.
    using RealtimeAsyncUpdater::stopUpdates;

    // Called on the message thread whenever local Scala or external MTS-ESP / MTS SysEx tuning changes.
    std::function<void()> onChange;

    // Message thread: drain pending audio-thread notifications and poll MTS-ESP for connect,
    // disconnect, or retune changes that occurred while audio processing was stopped.
    void pollExternalChange() {
        handleUpdateNowIfNeeded();
        const auto fp = externalFingerprint();
        if (fp != lastPolledExternal_) {
            lastPolledExternal_ = fp;
            if (onChange)
                onChange();
        }
    }

    // Test-only override for deterministic MTS-ESP master simulation; pass MtsProvider::live() to restore.
    void setMtsProvider(MtsProvider provider) noexcept {
        mtsProvider_ = provider;
        mtsRevision_.fetch_add(1, std::memory_order_release);
    }

    // Message thread: load a Scala .scl string. Returns empty string on success, or a user-facing error.
    std::string loadSclText(std::string_view sclText, std::string_view fileStem = {}) {
        const auto parsed = hba::core::parseScl(sclText);
        if (!parsed.ok())
            return parsed.error;
        const std::string name = hba::core::displayNameFromScl(fileStem, *parsed.value);
        {
            const juce::ScopedValueSetter<bool> guard(updatingTree_, true);
            tree_.setProperty(kTuningSclProperty,
                              juce::String::fromUTF8(sclText.data(), static_cast<int>(sclText.size())), nullptr);
            tree_.setProperty(kTuningNameProperty, juce::String::fromUTF8(name.c_str()), nullptr);
        }
        syncFromTree();
        return {};
    }

    // Message thread: load a Scala .kbm string (works with the current .scl or default 12-TET).
    std::string loadKbmText(std::string_view kbmText) {
        const auto parsed = hba::core::parseKbm(kbmText);
        if (!parsed.ok())
            return parsed.error;
        {
            const juce::ScopedValueSetter<bool> guard(updatingTree_, true);
            tree_.setProperty(kTuningKbmProperty,
                              juce::String::fromUTF8(kbmText.data(), static_cast<int>(kbmText.size())), nullptr);
        }
        syncFromTree();
        return {};
    }

    std::string loadSclFile(const juce::File& file) {
        if (!file.existsAsFile())
            return "Scala .scl file could not be found.";
        if (file.getSize() > static_cast<juce::int64>(hba::core::kMaxScalaBytes))
            return "Scala .scl file exceeds the 256 KB size limit.";
        const auto text = file.loadFileAsString().toStdString();
        const auto stem = file.getFileNameWithoutExtension().toStdString();
        return loadSclText(text, stem);
    }

    std::string loadKbmFile(const juce::File& file) {
        if (!file.existsAsFile())
            return "Scala .kbm file could not be found.";
        if (file.getSize() > static_cast<juce::int64>(hba::core::kMaxScalaBytes))
            return "Scala .kbm file exceeds the 256 KB size limit.";
        const auto text = file.loadFileAsString().toStdString();
        return loadKbmText(text);
    }

    // Message thread: clear local Scala .scl / .kbm so the instance returns to MTS-ESP (if connected) or 12-TET.
    void reset() {
        {
            const juce::ScopedValueSetter<bool> guard(updatingTree_, true);
            tree_.removeProperty(kTuningSclProperty, nullptr);
            tree_.removeProperty(kTuningKbmProperty, nullptr);
            tree_.removeProperty(kTuningNameProperty, nullptr);
        }
        syncFromTree();
    }

    [[nodiscard]] bool hasLocalScala() const noexcept { return hasLocal_.load(std::memory_order_acquire); }
    [[nodiscard]] bool hasLocalKbm() const noexcept { return hasLocalKbm_.load(std::memory_order_acquire); }

    [[nodiscard]] bool hasMtsMaster() const noexcept {
        return mtsProvider_.hasMaster != nullptr && mtsProvider_.hasMaster(mtsProvider_.user, client_);
    }

    [[nodiscard]] std::string mtsScaleName() const {
        if (mtsProvider_.scaleName == nullptr)
            return {};
        const char* raw = mtsProvider_.scaleName(mtsProvider_.user, client_);
        if (raw == nullptr || raw[0] == '\0')
            return {};
        std::string s(raw);
        if (s.size() > 28u)
            s = std::string(hba::core::scala_detail::utf8Prefix(s, 27u)) + "\xe2\x80\xa6";
        return s;
    }

    [[nodiscard]] std::string activeLabel() const {
        if (hasLocalScala()) {
            std::lock_guard<std::mutex> lock(metaMutex_);
            std::string label = localName_.empty() ? "Scala" : localName_;
            if (hasLocalKbm())
                label += " + kbm";
            return label;
        }
        if (hasMtsMaster()) {
            const auto name = mtsScaleName();
            if (!name.empty() && name != "12-TET")
                return "MTS-ESP \xc2\xb7 " + name;
            return "MTS-ESP";
        }
        if (mtsSysExActive_.load(std::memory_order_acquire))
            return "MTS SysEx";
        return "12-TET";
    }

    [[nodiscard]] std::string statusSummary() const {
        const bool master = hasMtsMaster();
        const auto masterName = master ? mtsScaleName() : std::string{};
        if (hasLocalScala()) {
            std::lock_guard<std::mutex> lock(metaMutex_);
            std::string s = "Scala: " + (localName_.empty() ? std::string("Loaded") : localName_);
            if (hasLocalKbm())
                s += " (+ .kbm)";
            if (master)
                s += " \xc2\xb7 overrides MTS-ESP";
            return s;
        }
        if (master)
            return "MTS-ESP: Connected" + (masterName.empty() ? std::string{} : " (" + masterName + ")");
        if (mtsSysExActive_.load(std::memory_order_acquire))
            return "MTS SysEx: Active";
        return "MTS-ESP: No master (12-TET)";
    }

    // Message / offline-render thread: snapshot of the currently active tuning table.
    [[nodiscard]] hba::dsp::TuningTable
    currentTable(double refPitchHz = hba::dsp::TuningTable::kDefaultRefPitchHz) const {
        if (hasLocalScala()) {
            auto t = localMailbox_.get();
            t.setRefPitch(refPitchHz);
            return t;
        }
        if (hasMtsMaster() || (mtsProvider_.hasSysEx != nullptr && mtsProvider_.hasSysEx(mtsProvider_.user, client_))) {
            auto t = hba::dsp::TuningTable::equal12(refPitchHz);
            t.custom = true;
            for (int n = 0; n < hba::dsp::TuningTable::kNotes; ++n) {
                const double hz = mtsProvider_.noteToFreq(mtsProvider_.user, client_, static_cast<char>(n), -1);
                const bool unmapped = mtsProvider_.shouldFilter(mtsProvider_.user, client_, static_cast<char>(n), -1);
                t.setNoteHz(n, hz, !unmapped);
            }
            return t;
        }
        return hba::dsp::TuningTable::equal12(refPitchHz);
    }

    // Audio thread ONLY (lock-free, zero-allocation, RTSan-clean).
    // Returns the active TuningTable for this block after applying local Scala / MTS-ESP / MTS SysEx / A4 ref pitch.
    [[nodiscard]] const hba::dsp::TuningTable& syncForBlock(double refPitchHz, bool /*mpeOn*/,
                                                            const juce::MidiBuffer& midi) noexcept {
        bool changed = false;
        if (localMailbox_.pull(audioLocalTable_))
            audioLocalDirty_ = true;
        const bool local = hasLocal_.load(std::memory_order_acquire);
        if (local) {
            if (audioLocalDirty_ || audioSource_ != AudioSource::localScala) {
                audioTable_ = audioLocalTable_;
                audioLocalDirty_ = false;
                audioSource_ = AudioSource::localScala;
                changed = true;
            }
            const double prevRef = audioTable_.refPitchHz;
            audioTable_.setRefPitch(refPitchHz);
            if (audioTable_.refPitchHz != prevRef)
                changed = true;
            if (changed)
                triggerAsyncUpdate();
            return audioTable_;
        }

        // Feed incoming MIDI Tuning Standard SysEx to libMTSClient when not overridden by local Scala.
        // Read raw metadata directly (never meta.getMessage(), which allocates for SysEx > 3 bytes).
        if (mtsProvider_.parseMidi != nullptr && !midi.isEmpty()) {
            for (const auto meta : midi) {
                const auto* raw = meta.data;
                const int len = meta.numBytes;
                // Fast filter: Universal Non-Real-Time (0x7E) or Real-Time (0x7F) MIDI Tuning Standard (sub-ID 0x08).
                if (raw != nullptr && len >= 5 && raw[0] == 0xF0 && (raw[1] == 0x7E || raw[1] == 0x7F) &&
                    raw[3] == 0x08) {
                    mtsProvider_.parseMidi(mtsProvider_.user, client_, raw, len);
                }
            }
        }

        const bool master = mtsProvider_.hasMaster != nullptr && mtsProvider_.hasMaster(mtsProvider_.user, client_);
        const bool sysex =
            !master && mtsProvider_.hasSysEx != nullptr && mtsProvider_.hasSysEx(mtsProvider_.user, client_);
        mtsSysExActive_.store(sysex, std::memory_order_release);

        if (master || sysex) {
            const auto rev = mtsRevision_.load(std::memory_order_acquire);
            const bool sourceChanged = (audioSource_ != AudioSource::mtsEsp) || (rev != audioMtsRevision_);
            if (sourceChanged) {
                audioTable_.resetEqual12(refPitchHz);
                audioTable_.custom = true;
                audioSource_ = AudioSource::mtsEsp;
                audioMtsRevision_ = rev;
                changed = true;
            }
            for (int n = 0; n < hba::dsp::TuningTable::kNotes; ++n) {
                const auto i = static_cast<std::size_t>(n);
                const double hz = hba::dsp::TuningTable::keptHz(
                    n, mtsProvider_.noteToFreq(mtsProvider_.user, client_, static_cast<char>(n), -1));
                const bool isMapped = !mtsProvider_.shouldFilter(mtsProvider_.user, client_, static_cast<char>(n), -1);
                // Recompute log2 keyPitch only when a note's frequency actually changes.
                if (sourceChanged || hz != audioTable_.keyHz[i] || isMapped != audioTable_.mapped[i]) {
                    audioTable_.setNoteHz(n, hz, isMapped);
                    changed = true;
                }
            }
            const double prevRef = audioTable_.refPitchHz;
            audioTable_.setRefPitch(refPitchHz);
            if (audioTable_.refPitchHz != prevRef)
                changed = true;
            if (changed)
                triggerAsyncUpdate();
            return audioTable_;
        }

        if (audioSource_ != AudioSource::equal12) {
            audioTable_.resetEqual12(refPitchHz);
            audioSource_ = AudioSource::equal12;
            changed = true;
        } else {
            const double prevRef = audioTable_.refPitchHz;
            audioTable_.setRefPitch(refPitchHz);
            if (audioTable_.refPitchHz != prevRef)
                changed = true;
        }
        if (changed)
            triggerAsyncUpdate();
        return audioTable_;
    }

  private:
    enum class AudioSource : std::uint8_t { equal12, localScala, mtsEsp };

    void handleAsyncUpdate() override {
        lastPolledExternal_ = externalFingerprint();
        if (onChange)
            onChange();
    }

    void notifyChange() {
        if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
            mm == nullptr || mm->isThisTheMessageThread()) {
            lastPolledExternal_ = externalFingerprint();
            if (onChange)
                onChange();
        } else {
            triggerAsyncUpdate();
        }
    }

    [[nodiscard]] std::uint64_t externalFingerprint() const noexcept {
        if (hasLocalScala())
            return 0u;
        const bool master = hasMtsMaster();
        const bool sysex =
            !master && mtsProvider_.hasSysEx != nullptr && mtsProvider_.hasSysEx(mtsProvider_.user, client_);
        if (!master && !sysex)
            return 0u;
        std::uint64_t h = 14695981039346656037ull;
        const auto mix = [&](std::uint64_t v) noexcept {
            h ^= v;
            h *= 1099511628211ull;
        };
        mix(master ? 1u : 2u);
        for (int n = 0; n < hba::dsp::TuningTable::kNotes; ++n) {
            const double hz = mtsProvider_.noteToFreq(mtsProvider_.user, client_, static_cast<char>(n), -1);
            const bool unmapped = mtsProvider_.shouldFilter(mtsProvider_.user, client_, static_cast<char>(n), -1);
            std::uint64_t bits = 0u;
            std::memcpy(&bits, &hz, sizeof(bits));
            mix(bits);
            mix(unmapped ? 1u : 0u);
        }
        return h == 0u ? 1u : h;
    }

    void valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& property) override {
        if (!updatingTree_ && tree == tree_ &&
            (property == kTuningSclProperty || property == kTuningKbmProperty || property == kTuningNameProperty)) {
            syncFromTree();
        }
    }

    void valueTreeRedirected(juce::ValueTree&) override { syncFromTree(); }

    void syncFromTree() {
        const auto sclStr = tree_.getProperty(kTuningSclProperty, juce::String{}).toString().toStdString();
        const auto kbmStr = tree_.getProperty(kTuningKbmProperty, juce::String{}).toString().toStdString();
        const auto nameStr = tree_.getProperty(kTuningNameProperty, juce::String{}).toString().toStdString();

        std::optional<hba::core::ScalaScale> scale;
        if (!sclStr.empty()) {
            if (auto parsed = hba::core::parseScl(sclStr); parsed.ok())
                scale = std::move(*parsed.value);
        }

        std::optional<hba::core::ScalaKbm> kbm;
        if (!kbmStr.empty()) {
            if (auto parsed = hba::core::parseKbm(kbmStr); parsed.ok())
                kbm = std::move(*parsed.value);
        }

        if (!scale && !kbm) {
            {
                std::lock_guard<std::mutex> lock(metaMutex_);
                localName_.clear();
            }
            hasLocalKbm_.store(false, std::memory_order_release);
            hasLocal_.store(false, std::memory_order_release);
            localMailbox_.set(hba::dsp::TuningTable::equal12());
            notifyChange();
            return;
        }

        // A .kbm loaded without a .scl applies its mapping onto 12-TET.
        hba::core::ScalaScale effectiveScale;
        if (scale) {
            effectiveScale = std::move(*scale);
        } else {
            effectiveScale.description = "12-TET";
            effectiveScale.ratios.resize(13u);
            for (std::size_t i = 0; i <= 12u; ++i)
                effectiveScale.ratios[i] = std::exp2(static_cast<double>(i) / 12.0);
        }

        const auto effectiveKbm = kbm ? *kbm : hba::core::ScalaKbm::standard();
        const auto table = hba::core::buildTuningTable(effectiveScale, effectiveKbm);
        {
            std::lock_guard<std::mutex> lock(metaMutex_);
            localName_ = !nameStr.empty() ? nameStr : hba::core::displayNameFromScl({}, effectiveScale);
        }
        hasLocalKbm_.store(kbm.has_value(), std::memory_order_release);
        localMailbox_.set(table);
        hasLocal_.store(true, std::memory_order_release);
        notifyChange();
    }

    juce::ValueTree& tree_;
    MTSClient* client_ = nullptr;
    MtsProvider mtsProvider_ = MtsProvider::live();
    bool updatingTree_ = false;

    mutable std::mutex metaMutex_;
    std::string localName_;

    std::atomic<bool> hasLocal_{false};
    std::atomic<bool> hasLocalKbm_{false};
    std::atomic<bool> mtsSysExActive_{false};
    std::atomic<std::uint64_t> mtsRevision_{0};

    StateMailbox<hba::dsp::TuningTable> localMailbox_{hba::dsp::TuningTable::equal12()};

    // Audio-thread owned state.
    hba::dsp::TuningTable audioLocalTable_ = hba::dsp::TuningTable::equal12();
    hba::dsp::TuningTable audioTable_ = hba::dsp::TuningTable::equal12();
    AudioSource audioSource_ = AudioSource::equal12;
    bool audioLocalDirty_ = true;
    std::uint64_t audioMtsRevision_ = 0;

    // Message-thread owned external-tuning fingerprint.
    std::uint64_t lastPolledExternal_ = 0;
};

// Async file pickers & error alerts for Scala .scl / .kbm, owned by StudioPluginEditor and handed
// to the studio kit via Model::tuning (the same pattern as PresetLibrary).
class TuningFiles {
  public:
    TuningFiles(TuningHost& host, hba::kit::Model& model, juce::Component& over)
        : host_(host), model_(model), over_(over) {
        auto& t = model_.tuning;
        t.label = [&host] { return host.activeLabel(); };
        t.status = [&host] { return host.statusSummary(); };
        t.hasCustom = [&host] { return host.hasLocalScala(); };
        t.mtsOnline = [&host] { return host.hasMtsMaster(); };
        t.loadScl = [this] { pickScl(); };
        t.loadKbm = [this] { pickKbm(); };
        t.reset = [&host] { host.reset(); };
    }

    ~TuningFiles() {
        model_.tuning = {};
        *alive_ = false;
    }

    TuningFiles(const TuningFiles&) = delete;
    TuningFiles& operator=(const TuningFiles&) = delete;

  private:
    void pickScl() {
        const auto start = lastFolder_.isDirectory()
                               ? lastFolder_
                               : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        chooser_ = std::make_unique<juce::FileChooser>("Load Scala scale (.scl)", start, "*.scl");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, alive = std::weak_ptr<bool>(alive_)](const juce::FileChooser& chooser) {
                                  const auto live = alive.lock();
                                  const auto file = chooser.getResult();
                                  if (!live || !*live || file == juce::File{})
                                      return;
                                  lastFolder_ = file.getParentDirectory();
                                  if (const auto err = host_.loadSclFile(file); !err.empty())
                                      tell("Scala scale not loaded", err);
                              });
    }

    void pickKbm() {
        const auto start = lastFolder_.isDirectory()
                               ? lastFolder_
                               : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        chooser_ = std::make_unique<juce::FileChooser>("Load Scala keyboard mapping (.kbm)", start, "*.kbm");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, alive = std::weak_ptr<bool>(alive_)](const juce::FileChooser& chooser) {
                                  const auto live = alive.lock();
                                  const auto file = chooser.getResult();
                                  if (!live || !*live || file == juce::File{})
                                      return;
                                  lastFolder_ = file.getParentDirectory();
                                  if (const auto err = host_.loadKbmFile(file); !err.empty())
                                      tell("Scala keyboard mapping not loaded", err);
                              });
    }

    void tell(const char* title, const std::string& message) {
        dialogs_.tell(title, juce::String::fromUTF8(message.c_str()), &over_);
    }

    TuningHost& host_;
    hba::kit::Model& model_;
    juce::Component& over_;
    StudioDialogs dialogs_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::File lastFolder_;
};

} // namespace hba::host
