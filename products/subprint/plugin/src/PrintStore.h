// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The Strata's prints as a chain: each generation keeps the recipe it was made from and plays over the one below it,
// so any of them can be opened, changed and made again with everything above it.
#pragma once

#include "ln/engine.h"
#include "ln/preset.h"
#include "ln/ui/model.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace ln {

class PrintStore final : private juce::Thread {
  public:
    using Recipe = std::shared_ptr<const PrintRecipe>;

    // What the engine plays: the finished prints, or the open one on its own over the print it was made from.
    struct Playing {
        PrintHandle print;
        Recipe solo;
        PrintKind kind = PrintKind::first;
        bool operator==(const Playing&) const = default;
    };

    // `onPlay` runs under the store's lock, from whichever thread changed what plays.
    // Undo can go back to every sound; past `keptBytes` of them the oldest are made again when they are wanted.
    explicit PrintStore(std::function<void(const Playing&)> onPlay, std::size_t keptBytes = std::size_t{96} << 20);
    ~PrintStore() override;

    ui::PrintState state() const noexcept { return state_.load(std::memory_order_acquire); }
    std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }
    // Of the prints the player hears: while newer ones render, those they replace.
    PrintHandle playing() const;
    int generation() const;
    std::string label() const;
    bool hasPrint() const { return playing() != nullptr; }
    bool hasClearablePrint() const;
    std::vector<ui::PrintTile> tiles() const;
    // Every generation's recipe, the first print's first; none when any print has none.
    std::vector<PrintRecipe> recipes() const;

    void print(const PrintRecipe& recipe, bool stack);
    void setPrints(std::span<const PrintRecipe> recipes);
    // Returns why the file did not load, in words for the player; empty when it did.
    std::string loadAudioFile(const juce::File& file, double targetSampleRate);
    void browseAudioFileAsync(std::function<void(const juce::File&)> onChosen);
    bool canStack() const;
    bool canStepBack() const;
    bool stepBack();
    void clear();

    // Opens a generation that has a recipe (0 closes): what openRecipe() gives and edit() changes.
    bool open(int generation);
    int openGeneration() const;
    Recipe openRecipe() const;
    // The open print as `recipe` makes it, and every print over it made again.
    void edit(const PrintRecipe& recipe);
    void setSolo(bool on);
    bool isSolo() const;

    struct Print;
    using Chain = std::shared_ptr<const Print>; // the last print, over the ones it was made from
    struct Snapshot {
        Chain prints;
        juce::ValueTree legacy; // a print an earlier release could not find again, kept to be saved as it was
        int open = 0;
        // The session these came from was saved before they were made. It is saved again as it was, by their recipes
        // alone, until a print changes: a host compares the two to see whether the session did.
        bool savedUnmade = false;
        bool operator==(const Snapshot& other) const;
    };
    Snapshot snapshot() const;
    void restore(Snapshot print);

    void appendState(juce::ValueTree& session) const;
    // Takes the prints out of `session`; false when what it holds cannot be a session's.
    static bool decodeState(juce::ValueTree& session, Snapshot& print);
    // Subprint 1 saved how its print was made, not the print. `patch` is the session's own sound.
    void recoverLegacy(Snapshot& print, const Patch& patch, double sampleRate) const;

    bool waitForIdle(int timeoutMs = 5000);

  private:
    struct Sound;
    static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

    void run() override;
    static Chain heard(PrintHandle audio);
    static Chain readChain(const juce::ValueTree& saved, const PrintHandle& audio);
    static Chain lowestMissing(const Chain& prints);
    const Print* at(int generation) const;
    Chain over(Chain below, Recipe recipe) const;
    Chain rebuilt(const Chain& print, int generation, const Recipe& recipe) const;
    Chain known(const Chain& print) const;
    Chain nextJob();
    std::int64_t letGoAt(const Print* job) const;
    void change(Snapshot next, bool edited = false);
    void refresh();
    void trim();

    std::function<void(const Playing&)> onPlay_;
    const std::size_t keptBytes_;
    mutable juce::CriticalSection lock_;
    Snapshot current_;
    Chain making_;    // the chain being rendered; an edit's newer one waits until it is whole
    Chain rendering_; // the print the worker is on
    PrintHandle finished_;
    Playing played_;
    bool solo_ = false;
    std::int64_t editedAt_ = 0;
    std::vector<std::weak_ptr<Sound>> sounds_; // every sound still held, the oldest render first
    juce::WaitableEvent wakeEvent_;

    std::atomic<std::int64_t> cancelAt_{kNever};
    std::atomic<std::uint64_t> revision_{0};
    std::atomic<ui::PrintState> state_{ui::PrintState::idle};

    std::unique_ptr<juce::FileChooser> chooser_;
    std::shared_ptr<bool> alive_{std::make_shared<bool>(true)};
};

} // namespace ln
