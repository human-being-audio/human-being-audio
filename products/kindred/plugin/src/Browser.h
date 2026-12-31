// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include <set>
#include "Processor.h"
#include "Maps.h"
#include <functional>
#include <optional>

namespace kd {
struct ScanState {
    Stage stage{};
    std::size_t done{}, count{};
    juce::String name;
    // The id of the map being made again; empty for a new one.
    juce::String map;
    bool operator==(const ScanState&) const = default;
};
using Id = std::size_t;
inline constexpr Id none = std::numeric_limits<Id>::max();
using Group = std::array<Id, kBankSize>;
struct PadReference;

// Message-thread view. Long jobs take immutable snapshots and publish only complete results.
class Browser final : private juce::Timer {
  public:
    Browser(Processor& processor, juce::File cache);
    ~Browser() override;
    void restore();
    void prepare();
    void open(const juce::File& location);
    Maps maps() const;
    // An empty name takes the first folder's (mapName).
    void createMap(juce::String name, std::vector<juce::File> roots);
    void openMap(const juce::String& id);
    void refreshMap(const juce::String& id);
    void removeMap(const juce::String& id);
    void rescan();
    void cancel();
    void pin(Id sound, bool play = true);
    void history(int delta);
    bool canStep(int delta) const;
    void roll(Id pad = none);
    void assignPin(Id pad);
    bool canAssignPin(Id pad) const;
    Id pinPad() const;
    // Each an edit of the kit's document: one undo step, unless it joins an edit already open.
    void lockPad(Id pad, bool locked);
    void clearPad(Id pad);
    // The two pads trade sounds, their own settings and their rows of the pattern.
    void swapPads(Id a, Id b);
    void copyPad(Id pad);
    bool canPaste() const;
    void pastePad(Id pad);
    void setBeat(const Beat& beat);
    // While on, edits of the kit's document belong to the edit the caller opened, which is their undo step.
    void joinKitEdits(bool on) { editing = on; }
    bool hasKit() const;
    bool kitBusy() const;
    PadAudio renderedPad(Id index) const;
    // Makes Additive's models and Spectral's spectra for the pads that the sampler asked for
    // (Sampler::takeAnalysisAsks), on a worker: once the kit being built has landed, and again for every pad still
    // asked whenever more ask.
    void analyse(AnalysisAsks asks);
    // A pad can hold a sound outside the current map. Only padSound is a map index.
    Id padSound(Id pad) const;
    const Sound* padSource(Id pad) const;
    bool canRoll(Id pad = none) const;
    // How many of a kit's sounds loading it would leave silent: in no open map, with no record of where they were.
    int missing(const Kit& kit) const;
    void focus(Match mode);
    void filter(const juce::String& query);
    void acceptSearch();
    void position(float zoom, float x, float y);
    // Hover can warm decoded frames. Only an explicit listen publishes audio.
    void anticipate(Id id);
    void listen(Id sound, bool independent = false);
    void stop();
    // Stops the sound auditioned on its own, and only that: the pads and the pattern play on.
    void stopListening();
    void clearNotice();
    bool canRebuild() const;
    void rebuild();
    void checkFolders(std::span<const MapInfo> catalog = {});
    bool offline(const juce::File& root) const;
    bool checking(const juce::File& root) const;
    bool padUnavailable(Id pad) const;
    bool canRetry() const;
    void retrySamples();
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
    std::uint64_t assignFile(Id pad, const juce::File& file);
    // Assignment resets the region. Wait for the editor to finish any host gesture first.
    std::function<bool()> editingParameters;
    // Only the editor that asked for the file should audition it. Empty while pending, none if cancelled.
    std::optional<Id> readyDrop(std::uint64_t ticket) const;
    // One of kGrooves (kd/patterns.h): both variations, tempo, swing and chain as one undo step.
    void groove(std::size_t index);
    struct ExportState {
        bool running{};
        std::size_t done{}, count{};
        juce::File folder;
        juce::String error;
    };
    // A new folder in `parent`, named for the kit: "NN Role - Sound.wav" for every pad with a sound and the beat's
    // chain as "<kit>.mid", as the kit plays now, and the kit file, as it is set. Never writes over a file.
    // False, with a notice, while there is no prepared kit or no audio device is running.
    bool exportKit(const juce::File& parent);
    ExportState exportState() const;
    // The prints a drag hands a host, each pad's sound and one pass of the beat's chain as the kit plays it (without
    // the Output level), rendered on a worker from the kit as it is when one is asked for: the pointer over its pad
    // or corner, a click, a drag. Nothing renders on a change alone, the host's automation included. A print is
    // ready while the kit still plays as it was made.
    enum class Print : std::uint8_t { none, working, ready, failed };
    static constexpr Id kBeatPrint = kPads;
    void askPrint(Id what);
    Print print(Id what) const;
    // The print when it is ready, else none.
    juce::File padFile(Id pad) const;
    juce::File beatFile() const;
    // The pattern as MIDI, written when it is dragged and again only when its notes, swing, tempo or name change. It is
    // ready at once, except while a Motion lane or a hit moves Swing: then it waits for the beat's print, which plays
    // the beat it is read from. None while no note plays.
    void askPattern();
    Print pattern() const;
    juce::File patternFile() const;
    // Changes with anything a print or an export reads (parameters, the wheel, matrix, Motion, the kit, its sounds and
    // name), and costs a read of each: what the editor keys its work on.
    std::uint64_t printRevision() const;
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
    // The shown sounds in the chosen order. Until the map's orders are worked out the list keeps the map's own order.
    const std::vector<Id>& results() const;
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
    void adopt();
    void change(const Kit& next, bool rebuild);
    void replacePads(const std::array<Id, kPads>& next, bool hand = false);
    void warn(juce::String text);
    void sampleNotice();
    void missingNotice();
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
    // One sound on one pad, one undo step; a Flex pad takes its family.
    void put(Id pad, std::shared_ptr<const PadReference> ref);
    bool locked(Id pad) const;
    void reproject();
    bool editing = false;
    // The open map's sounds by digest, for missing(), made again when another map opens.
    mutable std::pair<const Library*, std::set<Digest>> digests_;
    struct Files;
    friend struct Files;
    std::unique_ptr<Files> files;
    void refilter();
    struct Shelf;
    std::unique_ptr<Shelf> shelf;
};
} // namespace kd
