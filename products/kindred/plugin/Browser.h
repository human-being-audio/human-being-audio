// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Processor.h"
#include "Maps.h"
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
    void finishMixGesture();
    bool hasKit() const;
    bool kitBusy() const;
    PadAudio renderedPad(Id index) const;
    // A pad can hold a sound outside the current map. Only padSound is a map index.
    Id padSound(Id pad) const;
    const Sound* padSource(Id pad) const;
    const Profile* padProfile(Id pad) const;
    bool canRoll(Id pad = none) const;
    void mix(const Mix& mix, bool continuedDrag = false);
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
    void applyMix();
    void loadKit();
    void indexKit();
    void switchKit();
    void replacePads(const std::array<Id, kPads>& next);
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
    void refilter();
    struct Shelf;
    std::unique_ptr<Shelf> shelf;
};
} // namespace kd
