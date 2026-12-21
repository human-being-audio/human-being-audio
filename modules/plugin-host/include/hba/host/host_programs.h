// SPDX-License-Identifier: GPL-3.0-or-later
// The factory presets as the host's program list (a VST3 host's "Program", an Audio Unit's factory presets), the
// same in every product. The list is presets/programs.txt, in its order (first written in the library's order): a
// program keeps its number from release to release, and new presets are added at the end (a repo rule holds it), so
// a preset added later may sit elsewhere in the library. The player's own presets are not programs.
//
// - Picking a program loads that factory preset exactly as picking it in the library does: while the editor is open
//   it is one undo step on the slot (A or B) being edited; with the editor closed it is not on the undo list. A
//   preset the product refuses leaves the program where it was, and the host is told.
// - The current program is the factory preset last loaded, by any route (the host, the library, the top bar's
//   arrows). Loading one of the player's presets, or editing, leaves it where it was, so the host's list never jumps.
//   It is kept in the session, so a reloaded session reports what it reported when it was saved.
// - Loading a session never tells the host of a program change: a VST3 host reads the program straight after loading
//   (JUCE's setComponentState) and keeps it, and a change reported after that is an edit to the program parameter,
//   which Live takes as the player's own and so overrides every automated parameter. A session saved before programs
//   were kept is on the program its preset's name says by the time the host reads it.
// - Picking the program that is already current does nothing: a host that sets it again after reloading a session
//   (an Audio Unit host may) never loads the factory preset over the player's edits. To go back to the preset as
//   shipped, pick it in the library.
// - A program is picked on the message thread; a host that picks one from another thread has it loaded there next.
//   Nothing here runs on the audio thread, and nothing touches a file: the factory bank is in memory.
#pragma once

#include <hba/host/editor_scale.h>
#include <hba/host/preset_bank.h>
#include <hba/host/preset_files.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <studio/Product.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hba::host {

inline const juce::Identifier kHostProgramProperty{"hostProgram"};

class HostPrograms : private PresetSelection::Listener, private juce::AsyncUpdater {
  public:
    // What the program list and the library's file actions need of a product's presets. Message thread only.
    struct Bank {
        std::function<std::vector<std::string>()> names; // every preset, factory first, as the library lists them
        std::function<void(int index)> load;             // as the library loads it, without an undo step
        std::function<std::string()> currentName;        // the preset the session shows
        std::function<void(const std::string& name)> setCurrentName;
        std::function<void(const std::string& name, const std::string& category)> userPresetWritten;
        std::function<void()> rescan; // reads the player's folder again
        juce::File userFolder;        // ~/Music/Human Being Audio/<Product>/Presets
        // Whether the product can play a preset file's text, as its scan of the player's folder decides; any thread
        // (an import asks it on the library's worker before writing anything).
        PresetReader reads;
        PresetSelection* selection = nullptr;
    };

    // `bank` is the product's presets object: declare this after it, as it reads the bank's list once built.
    template <typename ProcessorT, typename PresetsT>
    HostPrograms(ProcessorT& processor, PresetsT& bank,
                 std::span<const std::string_view> programs = hba::product::programs)
        : HostPrograms(processor, sessionTree(processor), bankOf(bank), programs) {}

    // `loaded` follows a program picked with the editor closed, as the editor's own load does: a finished render of the
    // preset before (a drag-out WAV) is let go, so it is never dragged out under the new one.
    template <typename ProcessorT, typename PresetsT>
    HostPrograms(ProcessorT& processor, PresetsT& bank, std::function<void()> loaded)
        : HostPrograms(processor, sessionTree(processor), followedBy(bankOf(bank), std::move(loaded)),
                       hba::product::programs) {}

    HostPrograms(juce::AudioProcessor& processor, juce::ValueTree& session, Bank bank,
                 std::span<const std::string_view> programs)
        : processor_(processor), session_(session), bank_(std::move(bank)),
          programs_(programs.begin(), programs.end()) {
        lastName_ = bank_.currentName();
        const int program = programOf(lastName_);
        current_.store(std::max(0, program));
        settled_.store(program >= 0);
        if (factoryCount() > 0)
            remember(current_.load());
        session_.addListener(this);
        if (bank_.selection != nullptr)
            bank_.selection->listener = this;
    }

    ~HostPrograms() override {
        *alive_ = false;
        cancelPendingUpdate();
        if (bank_.selection != nullptr)
            bank_.selection->listener = nullptr;
        session_.removeListener(this);
    }

    HostPrograms(const HostPrograms&) = delete;
    HostPrograms& operator=(const HostPrograms&) = delete;

    // AudioProcessor's program calls, any thread.
    int count() const noexcept { return std::max(1, factoryCount()); }
    int current() {
        // On the message thread a session reloaded just before is read first: the host keeps what this returns.
        if (auto* const messages = juce::MessageManager::getInstanceWithoutCreating();
            messages != nullptr && messages->isThisTheMessageThread())
            handleUpdateNowIfNeeded();
        return current_.load();
    }
    juce::String name(int program) const {
        if (program < 0 || program >= factoryCount())
            return {};
        const auto text = programs_[static_cast<std::size_t>(program)];
        return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
    }
    void select(int program) {
        if (program < 0 || program >= factoryCount())
            return;
        // A reselect also supersedes an older request still waiting in the message queue.
        const auto ticket = ++selection_;
        auto* const messages = juce::MessageManager::getInstanceWithoutCreating();
        if (messages == nullptr || messages->isThisTheMessageThread()) {
            dispatch(program, ticket);
            return;
        }
        if (program == current_.load() && settled_.load() && !isUpdatePending())
            return;
        juce::MessageManager::callAsync([this, alive = std::weak_ptr<bool>(alive_), program, ticket] {
            if (const auto live = alive.lock(); live && *live)
                dispatch(program, ticket);
        });
    }

    // The factory presets are the first factoryCount() in the bank's list.
    int factoryCount() const noexcept { return static_cast<int>(programs_.size()); }
    // Where program `program` is in the bank's list; -1 when the bank has no factory preset by its name.
    int presetIndex(int program) const {
        if (program < 0 || program >= factoryCount())
            return -1;
        const auto names = bank_.names();
        const auto end = names.begin() + std::min<std::ptrdiff_t>(factoryCount(), std::ssize(names));
        const auto it = std::find(names.begin(), end, programs_[static_cast<std::size_t>(program)]);
        return it == end ? -1 : static_cast<int>(it - names.begin());
    }

    Bank& bank() noexcept { return bank_; }

    // Set by the editor while it is open (ProgramRoute), so a program the host picks is one undo step.
    std::function<void(int index)> loadThroughEditor;

    // Bank::reads: the product's static Presets::parseUser, which its scan of the player's folder reads them with.
    template <typename PresetsT> static PresetReader readerOf() {
        static_assert(
            requires(std::string_view json) { static_cast<bool>(PresetsT::parseUser(json)); },
            "Give the product's Presets a public static parseUser(std::string_view json) and read the "
            "player's folder with it (appendUserPresets): an import asks it before writing a file, so a "
            "preset the product can't play is never imported.");
        return [](std::string_view json) { return static_cast<bool>(PresetsT::parseUser(json)); };
    }

    // The usual glue: a presets object with entries() or all(), load(index), currentName(), setCurrentName(name), a
    // public scanPresets() or scan(), and static userDirectory() and parseUser(json). A product whose loading does
    // more starts from this.
    template <typename PresetsT> static Bank bankOf(PresetsT& presets) {
        static_assert(
            requires { PresetsT::userDirectory(); },
            "Make the product's Presets::userDirectory() public: the library's file actions act there.");
        static_assert(
            requires { presets.scanPresets(); } || requires { presets.scan(); } || requires { presets.rescan(); },
            "Make the product's Presets::scanPresets() (or scan()) public: the library reads the player's "
            "folder again after a rename, an import or a move to the trash.");
        Bank bank;
        bank.selection = &presets.selection;
        bank.names = [&presets] {
            std::vector<std::string> out;
            if constexpr (requires { presets.entries(); }) {
                for (const auto& entry : presets.entries())
                    out.emplace_back(entry.name);
            } else {
                for (const auto& preset : presets.all())
                    out.emplace_back(preset.name);
            }
            return out;
        };
        bank.load = [&presets](int index) { presets.load(index); };
        bank.currentName = [&presets] { return std::string(presets.currentName()); };
        bank.setCurrentName = [&presets](const std::string& name) { presets.setCurrentName(name); };
        bank.userPresetWritten = [&presets](const std::string& name, const std::string& category) {
            presets.userPresetWritten(name, category);
        };
        bank.rescan = [&presets] {
            if constexpr (requires { presets.scanPresets(); })
                presets.scanPresets();
            else if constexpr (requires { presets.scan(); })
                presets.scan();
            else
                presets.rescan();
        };
        bank.userFolder = PresetsT::userDirectory();
        bank.reads = readerOf<PresetsT>();
        return bank;
    }

    static Bank followedBy(Bank bank, std::function<void()> loaded) {
        if (loaded)
            bank.load = [load = std::move(bank.load), loaded = std::move(loaded)](int index) {
                load(index);
                loaded();
            };
        return bank;
    }

    // The program a factory preset is, by its name; -1 for any other name.
    int programOf(std::string_view presetName) const {
        const auto it = std::find(programs_.begin(), programs_.end(), presetName);
        return it == programs_.end() ? -1 : static_cast<int>(it - programs_.begin());
    }

  private:
    void dispatch(int program, std::uint64_t ticket) {
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            handleUpdateNowIfNeeded();
        if (ticket != selection_.load() || (program == current_.load() && settled_.load()))
            return;
        const int before = current_.exchange(program);
        if (!apply(program)) {
            current_.store(before);
            tellHostTheProgram();
        }
    }

    // False when nothing loaded: the product may refuse a preset.
    bool apply(int program) {
        const int index = presetIndex(program);
        if (index < 0)
            return false;
        hostPicked_.store(true);
        if (loadThroughEditor)
            loadThroughEditor(index);
        else
            bank_.load(index);
        hostPicked_.store(false);
        auto now = bank_.currentName();
        const bool loaded = now == programs_[static_cast<std::size_t>(program)];
        setLastName(std::move(now));
        if (!loaded)
            return false;
        settled_.store(true);
        remember(program);
        return true;
    }

    // After the host's own call returns: it set the program it reads back, and is told that one did not change.
    void tellHostTheProgram() {
        if (juce::MessageManager::getInstanceWithoutCreating() == nullptr)
            return;
        juce::MessageManager::callAsync([this, alive = std::weak_ptr<bool>(alive_)] {
            if (const auto live = alive.lock(); live && *live)
                processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withProgramChanged(true));
        });
    }

    void remember(int program) {
        if (static_cast<int>(session_.getProperty(kHostProgramProperty, -1)) != program)
            session_.setProperty(kHostProgramProperty, program, nullptr);
    }

    // True when the preset's name differs from the last one seen; a host restoring a session may call from its own
    // thread, so the name is shared under a lock (never the audio thread's).
    bool setLastName(std::string name) {
        const std::scoped_lock lock(nameLock_);
        if (name == lastName_)
            return false;
        lastName_ = std::move(name);
        return true;
    }

    // A preset was loaded (the preset's name in the session changed): a factory one becomes the current program.
    // While a reloaded session is still being read (a product writing a renamed preset's new name back) the reload
    // decides the program, and tells the host nothing.
    void valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& property) override {
        if (property == kHostProgramProperty || tree.hasType("PARAM") || isUpdatePending())
            return;
        auto now = bank_.currentName();
        const int program = programOf(now);
        if (setLastName(std::move(now)))
            followFactory(program);
    }

    void presetSelected(PresetSelection::Origin origin) override {
        auto now = bank_.currentName();
        const int program = origin == PresetSelection::Origin::factory ? programOf(now) : -1;
        setLastName(std::move(now));
        followFactory(program);
    }

    void followFactory(int program) {
        if (program < 0 || hostPicked_.load())
            return;
        const bool changed = program != current_.exchange(program);
        settled_.store(true);
        remember(program);
        if (changed)
            processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withProgramChanged(true));
    }

    // A session was reloaded: the program it was saved on is current at once, so a host that sets that program again
    // loads nothing. The product reads the preset's name back after this (several keep it outside the tree), so it is
    // taken once that is done: when the host first asks for the program, or when the message thread next runs.
    void valueTreeRedirected(juce::ValueTree&) override {
        ++selection_;
        const int saved = session_.getProperty(kHostProgramProperty, -1);
        if (saved >= 0 && saved < factoryCount())
            current_.store(saved);
        settled_.store(true);
        triggerAsyncUpdate();
    }

    // After a reload. A session saved before programs were kept is on the program its preset's name says.
    void handleAsyncUpdate() override {
        auto now = bank_.currentName();
        const int program = programOf(now);
        setLastName(std::move(now));
        if (session_.hasProperty(kHostProgramProperty) || program < 0)
            return;
        current_.store(program);
        remember(program);
    }

    juce::AudioProcessor& processor_;
    juce::ValueTree& session_;
    Bank bank_;
    std::vector<std::string_view> programs_;
    std::atomic<std::uint64_t> selection_{0};
    std::atomic<int> current_{0};
    // False only while a new instance shows no factory preset: then an Audio Unit host's pick of program 0 loads it.
    // A VST3 host's never arrives: JUCE's wrapper drops a pick of the program already reported, which is 0.
    std::atomic<bool> settled_{false};
    std::mutex nameLock_;
    std::string lastName_;
    std::atomic<bool> hostPicked_{false};
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

// While it lives, a program the host picks loads through `load` (the editor model's loadPreset), so it is one undo
// step and lands on the slot being edited, as a pick in the library does.
class ProgramRoute {
  public:
    ProgramRoute(HostPrograms& programs, std::function<void(int index)> load) : programs_(programs) {
        programs_.loadThroughEditor = std::move(load);
    }
    ~ProgramRoute() { programs_.loadThroughEditor = {}; }
    ProgramRoute(const ProgramRoute&) = delete;
    ProgramRoute& operator=(const ProgramRoute&) = delete;

  private:
    HostPrograms& programs_;
};

} // namespace hba::host
