// SPDX-License-Identifier: AGPL-3.0-or-later
// The editable song: every edit the editor offers, undo/redo and A/B, and a pattern cache.
// Message thread only. The plugin and the UI's fake model both wrap one of these.
#pragma once

#include "lg/generate.h"
#include "lg/palette.h"
#include "lg/song.h"

#include <hba/core/history.h>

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
    // Bumped by every change. patternRevision() only by changes to the written notes: a change to how they play (a
    // Play value, a route, a Motion curve, a macro name) keeps the patterns, so the engine needs only the new Play.
    std::uint64_t revision() const noexcept { return revision_; }
    std::uint64_t patternRevision() const noexcept { return patternRevision_; }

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
    void setMidiChannel(Role role, int channel); // 0 = role default (1..4), or 1..16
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
    void setKickMask(std::uint16_t mask, bool recordUndo = true);
    void importMelodyRiffAndHarmonize(int section, const std::vector<Pin>& riffNotes);

    // Groove & Expression lane: none -> Accent -> Rest -> Fill -> Roll 1/32 -> none
    void cycleStutter(ItemRef item, int step);
    void setGrooveCell(ItemRef item, int step, Stutter cell);
    void clearGroove(ItemRef item);
    void applyGroovePreset(ItemRef item, int presetIndex);
    void toggleGrooveRole(Role role);
    void setHumanize(float humanize, bool gestureStart);

    // Any song parameter of the table (lg::ParamId from chordsVelocity on): Play values change how notes play and keep
    // the patterns; the rest write the song again (density through setDensity, energy and mood through
    // setMoodEnergy, ...). One undo step per gesture, taken at the first change after `gestureStart`, so a click that
    // changes nothing leaves none. Host parameters (macros, performance settings) are not the song's: ignored.
    void setParam(ParamId id, float value, bool gestureStart);
    // The mod matrix. Between beginModEdit() and endModEdit() every change is one undo step, taken at the first change
    // (an edit that changes nothing leaves none); outside an edit each change is its own step.
    void beginModEdit();
    void setModRoute(int slot, const ModRoute& route);
    void endModEdit();
    void setMotionCurve(int motion, const hba::dsp::Curve& curve, bool gestureStart);
    void setMacroName(int k, std::string name);
    // An edit group: every change between beginGroup() and endGroup() is one undo step, taken at its first change (a
    // handle that moves two values, a curve stroke with the shape and length it switches to). A discrete edit, a load,
    // undo, redo or A/B ends the group.
    void beginGroup() noexcept;
    void endGroup() noexcept;
    // Ends a value's gesture: one that came back where it began (nudges up and down again) loses its step, so Undo
    // never does nothing. True when a step went; the value's next change then opens a new one.
    bool closeGesture();
    // How many undo steps this document has recorded (tests count steps with it).
    std::uint64_t stepsTaken() const noexcept { return steps_; }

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
    void playChanged() noexcept { ++revision_; }
    // Whether this change opens an undo step: the first change of the gesture `tag` started.
    bool takeGesture(int tag) noexcept;
    // ... or, inside an edit group, the group's first change.
    bool stepFor(int tag) noexcept;
    void pushHistory();
    // A song that replaced the session (a restore, a leader's song) starts a fresh history: no undo, no redo, and
    // A/B back to A with B empty, so neither slot can bring back the song it replaced.
    void resetHistory() { history_ = {}; }

    Song song_;
    std::uint64_t revision_ = 1;
    std::uint64_t patternRevision_ = 1;
    // The gesture started that has not changed yet: a parameter, kParamCount + a Motion curve, or after those a chord's
    // edge (kChordEdgeTag) or its tension (kTensionTag).
    int gesture_ = -1;
    bool modEditOpen_ = false;
    bool groupOpen_ = false;
    bool groupStepTaken_ = false;
    std::uint64_t steps_ = 0;
    bool modEditStepTaken_ = false;
    std::uint64_t loads_ = 0;
    hba::core::History<Song, 96> history_;
    std::map<std::pair<ItemRef, int>, Pattern> cache_;
};

// Energy's chord voicing: shell below 0.28, close below 0.48, drop-2 below 0.74, open above.
VoicingStyle energyVoicing(float energy) noexcept;

} // namespace lg
