// SPDX-License-Identifier: AGPL-3.0-or-later
// The editable song: every edit the editor offers, undo/redo and A/B, and a pattern cache.
// Message thread only. The plugin and the UI's fake model both wrap one of these.
#pragma once

#include "lg/generate.h"
#include "lg/palette.h"
#include "lg/song.h"

#include <StudioHistory.h>

#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace lg {

enum class Mutation : std::uint8_t { nudge, twist, rewrite };

class Document {
  public:
    Document();
    explicit Document(Song song);

    const Song& song() const noexcept { return song_; }
    std::uint64_t revision() const noexcept { return revision_; }

    // Patterns, cached until the next change. `fit` squeezes a bridge (0 = full length).
    const Pattern& pattern(ItemRef item, int fit = 0);
    Pattern previewTake(ItemRef item, Role role, int take) const; // the "other takes" thumbnails, take 1..4
    std::vector<PaletteEntry> palette(int section, int index) const;
    std::vector<PaletteEntry> palette(ItemRef item, int index) const;
    std::vector<Route> routes(int bridge) const;

    // Replace the whole song (presets, state restore). loadCount() tells a view that a new song arrived.
    void load(Song song, bool undoable = true);
    std::uint64_t loadCount() const noexcept { return loads_; }
    // A follower takes its leader's song: no history, and the view keeps its place (not counted as a load).
    void mirror(Song song);

    bool canUndo() const noexcept { return history_.canUndo(); }
    bool canRedo() const noexcept { return history_.canRedo(); }
    void undo();
    void redo();
    bool isSlotB() const noexcept { return history_.isSlotB(); }
    void toggleAB();
    void copyAB();

    // Chords & Harmony
    void replaceChord(int section, int index, const Chord& chord); // keeps the slot's length, voicing, inversion & lock
    void setVoicingStyle(int section, int index, VoicingStyle style);
    bool stepInversion(int section, int index, int delta); // false (and no undo step) when already at the limit
    void setLevel(int section, int index, int level);      // in-key chords take their extensions from the key
    void setVoiceLead(bool on);
    void toggleChordLock(int section, int index);
    void toggleHarmonyLock();
    void mutateChord(int section, int index);
    void mutateHarmony(int section, Mutation m);
    void resizeChordBoundary(int section, int leftIndex, float newLeftBeats, bool gestureStart);
    bool splitChord(int section, int index);
    bool mergeChordWithNext(int section, int index);
    void setChordTension(int section, int index, float targetTension, bool gestureStart);

    // Unified item chord editing (works for both Section chords and Bridge chords!)
    void replaceItemChord(ItemRef item, int index, const Chord& chord);
    void setItemVoicingStyle(ItemRef item, int index, VoicingStyle style);
    bool stepItemInversion(ItemRef item, int index, int delta);
    void setItemLevel(ItemRef item, int index, int level);
    void toggleItemChordLock(ItemRef item, int index);
    void mutateItemChord(ItemRef item, int index);

    // Parts & Global Idea Mutate
    void setStyle(Role role, int style);
    void stepStyle(Role role, int delta);
    void setDensity(Role role, float density, bool gestureStart); // one undo step per drag
    void setRegister(Role role, int reg);
    void setRate(Role role, float rate);
    void mutate(Role role, Mutation m, ItemRef focus = ItemRef::section(0));
    void globalMutate(ItemRef focus, Mutation m, bool alsoRollStyles = false);
    void mutateBar(ItemRef item, Role role, int bar);
    void pinBar(ItemRef item, Role role, int bar);
    void clearBarPins(ItemRef item, Role role, int bar);
    void clearBarSeeds(ItemRef item, Role role);
    void applyTake(Role role, int take);
    void toggleMute(Role role);
    void toggleSolo(Role role);
    void togglePartLock(Role role);
    void unlockAll();
    void setMidiChannel(Role role, int channel); // 0 = role default (1..4), or 1..16
    void resetMidiChannels();
    void togglePin(ItemRef item, const Note& note);
    void clearPins(ItemRef item, Role role);
    int pinCount(ItemRef item, Role role) const;
    void applyMelodyContour(ItemRef item, const std::vector<std::pair<float, int>>& strokes);
    void moveOrAddPin(ItemRef item, Role role, float oldStart, int oldPitch, float newStart, int newPitch, float newDur,
                      bool snapToScale, bool gestureStart);

    // Smart Musical Intelligence (Mood x Energy, Song DNA, Counterpoint, Kick Pocket, Riff Harmonizer)
    void setMoodEnergy(float brightness, float energy, bool gestureStart);
    void toggleDeriveFromA(int section);
    void toggleHocketArp();
    void toggleContraryMotion();
    void setKickMode(KickMode mode);
    void setKickMask(std::uint16_t mask);
    void importMelodyRiffAndHarmonize(int section, const std::vector<Pin>& riffNotes);

    // Groove & Expression lane: none -> Accent -> Rest -> Fill -> Roll 1/32 -> none
    void cycleStutter(ItemRef item, int step);
    void setGrooveCell(ItemRef item, int step, Stutter cell);
    void clearGroove(ItemRef item);
    void applyGroovePreset(ItemRef item, int presetIndex);
    void toggleGrooveRole(Role role);
    void setGrooveMask(std::uint8_t mask);
    void setSwing(float swing, bool gestureStart);
    void setHumanize(float humanize, bool gestureStart);

    // Bridges: route, length, choreography and chords
    void setRoute(int bridge, RouteId route);
    void setBridgeBars(int bridge, int bars);
    void cycleBridgeChoreo(int bridge, Role role, int quarter);
    void setBridgeChoreo(int bridge, Role role, int quarter, BridgeRoleMode mode);
    void resetBridgeChoreo(int bridge);
    void setBridgeDropBreath(int bridge, bool on);
    void mutateBridgeChords(int bridge);
    void resetBridgeChords(int bridge);

    // Sections
    void setSectionKey(int section, Key key); // transposes chords and pins; a mode change maps in-key chords
    void setSectionBars(int section, int bars);
    void loadProgression(int section, const Progression& progression);
    void setSectionName(int section, std::string name);
    bool addSection();
    bool removeSection(int section);

    void setBpm(double bpm);
    void setName(std::string name);

  private:
    template <typename Fn> void change(Fn&& fn, bool undoable = true);
    void changed();

    Song song_;
    std::uint64_t revision_ = 1;
    std::uint64_t loads_ = 0;
    hba::studio::History<Song, 96> history_;
    std::map<std::pair<ItemRef, int>, Pattern> cache_;
};

std::string_view mutationName(Mutation m) noexcept;

} // namespace lg
