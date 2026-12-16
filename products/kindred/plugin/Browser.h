// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Processor.h"
#include "Maps.h"
#include <hba/host/preset_save.h>
#include <optional>

namespace kd {
struct ScanState {
    Stage stage{};
    std::size_t done{}, count{};
    juce::String name;
    bool operator==(const ScanState&) const = default;
};
using Id = std::size_t;
inline constexpr Id none = std::numeric_limits<Id>::max();
using Group = std::array<Id, kBankSize>;

// Message-thread view. Long jobs take immutable snapshots and publish only complete results.
class Browser final : private juce::Timer {
  public:
    Browser(Processor& processor, juce::File cache);
    ~Browser() override;
    void restore();
    void prepare();
    void open(const juce::File& location);
    Maps maps() const;
    void createMap(juce::String name, std::vector<juce::File> roots);
    void openMap(const juce::String& id);
    void refreshMap(const juce::String& id);
    void rescan();
    void cancel();
    void pin(Id sound, bool play = true);
    void history(int delta);
    bool canStep(int delta) const;
    void view(bool nearby);
    void showKit();
    void routeMidi(bool kit);
    void roll(Id pad = none);
    void assignPin(Id pad);
    bool canAssignPin(Id pad) const;
    Id pinPad() const;
    void lockPad(Id pad);
    void undoKit();
    bool canUndoKit() const;
    void redoKit();
    bool canRedoKit() const;
    // The end of a drag that edited the kit: one undo step, dropped if nothing changed.
    void finishKitGesture();
    bool hasKit() const;
    bool kitBusy() const;
    PadAudio renderedPad(Id index) const;
    // A pad can hold a sound outside the current map. Only padSound is a map index.
    Id padSound(Id pad) const;
    const Sound* padSource(Id pad) const;
    const Profile* padProfile(Id pad) const;
    bool canRoll(Id pad = none) const;
    // The kit's values and beat, one undo step unless it continues a drag.
    void edit(const Params& params, const Beat& beat, bool continuedDrag = false);
    void focus(Match mode);
    void filter(const juce::String& query);
    void acceptSearch();
    void position(float zoom, float x, float y);
    void options(bool reduced, bool contrast);
    void resize(int width, int height);
    // Hover can warm decoded frames. Only an explicit listen publishes audio.
    PreviewStats cacheStats() const;
    void anticipate(Id id);
    void listen(Id sound, bool independent = false);
    void playSlot(int slot);
    void stop();
    void clearNotice();
    bool canCheckShots() const;
    void checkShots();
    bool canRebuild() const;
    void rebuild();
    juce::String notice() const;
    Id playing() const;
    bool standalone() const { return host.wrapperType == juce::AudioProcessor::wrapperType_Standalone; }
    bool scanning() const;
    std::optional<ScanState> progress() const;
    const Session& session() const { return state; }
    const Library* library() const { return data.get(); }
    std::shared_ptr<const Library> snapshot() const { return data; }
    const Group& group() const { return slots; }
    const Sound* sound(Id i) const { return data && i < data->sounds.size() ? &data->sounds[i] : nullptr; }
    Id selected() const { return slots[0]; }
    bool visible(Id i) const { return mask.empty() || (i < mask.size() && mask[i] != 0); }
    std::span<const std::uint8_t> visibility() const { return mask; }
    Id count() const { return found; }
    std::uint64_t revision() const { return changed; }
    bool ranking() const;
    static juce::File starter();

    // Any map sound on any pad, one undo step. A Flex pad takes the sound's family.
    void assign(Id pad, Id sound);
    // A dropped file, read and measured on a worker, then placed as one undo step and recalled by reference.
    void assignFile(Id pad, const juce::File& file);
    // A Flex pad's family, and the map's most confident sound of it when there is one: one undo step.
    void setFamily(Id pad, std::uint8_t family);
    // One of kGrooves (kd/patterns.h): both variations, tempo, swing and chain as one undo step.
    void groove(std::size_t index);
    // The player's kits, ~/Music/Human Being Audio/Kindred/Kits, by name.
    static juce::File kitDirectory();
    std::vector<juce::String> kits() const;
    // Never replaces a kit of the same name unless `replace` is set.
    hba::host::PresetSaveResult saveKit(const juce::String& name, bool replace = false);
    // One undo step. A sound in neither the map nor the pads' references leaves its pad silent and is reported.
    bool openKit(const juce::String& name);
    // To the system's trash, never deleted outright.
    bool deleteKit(const juce::String& name);
    struct ExportState {
        bool running{};
        std::size_t done{}, count{};
        juce::File folder;
        juce::String error;
    };
    // A new folder in `parent`, named for the kit: "NN Role - Sound.wav" at 24 bits for every pad with a sound,
    // the beat's chain as "<kit>.mid" and the kit file. Never writes over a file.
    void exportKit(const juce::File& parent);
    void cancelExport();
    ExportState exportState() const;
    // Drag-out files, kept current by a worker after every change to the kit. Empty while one is out of date.
    juce::File padFile(Id pad) const;
    juce::File patternFile() const;
    // One pass of the beat's chain as the kit plays it, without the Audition level.
    juce::File beatFile() const;
    // Stars, the family filter and the results list. The map, the count, keyboard steps and the list show what the
    // search, the families and the starred filter all let through; Nearby's own search sees only the search.
    void star(Id sound, bool starred);
    bool starred(Id sound) const;
    Id starredCount() const;
    void families(std::uint32_t mask);
    std::uint32_t families() const { return state.families; }
    void starredOnly(bool only);
    bool starredOnly() const { return state.starredOnly; }
    void sort(Sort order);
    Sort sort() const { return state.sort; }
    const std::array<Id, kFamilies>& familyCounts() const;
    Id starredShown() const;
    // The shown sounds in the chosen order, and the starred ones among them. Until the map's orders are worked out
    // the list keeps the map's own order.
    const std::vector<Id>& results() const;
    const std::vector<Id>& starredResults() const;
    bool sorting() const;
    // How far a nearby slot sits from the pin in the current match, as the model measures it; below zero if unknown.
    float distance(Id slot) const;

  private:
    void timerCallback() override;
    void update();
    void select(Id sound, bool play, bool remember);
    void rank();
    void bank();
    void applyKit();
    void loadKit();
    void indexKit();
    void switchKit();
    void replacePads(const std::array<Id, kPads>& next, bool hand = false);
    void rememberKit();
    void stepKit(bool redo);
    void warn(juce::String text);
    void start(const juce::File&, Session target, ScanMode mode = ScanMode::open, MapInfo map = {});
    Processor& host;
    Session state;
    std::shared_ptr<const Library> data;
    std::vector<std::uint8_t> mask;
    std::vector<Id> trail;
    Id cursor{}, found{};
    Group slots{};
    std::uint64_t changed{};
    struct Work;
    std::unique_ptr<Work> work;

    void placePads(const std::array<Id, kPads>& next, bool hand);
    void reproject();
    void refreshFiles();
    struct Files;
    friend struct Files;
    std::unique_ptr<Files> files;
    void refilter();
    struct Shelf;
    std::unique_ptr<Shelf> shelf;
};
} // namespace kd
