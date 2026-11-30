// SPDX-License-Identifier: AGPL-3.0-or-later
// Non-blocking telemetry bridge from the audio callback to the 60 Hz Visage UI.
#pragma once

#include "cl/engine.h"
#include "cl/sent_notes.h"
#include "cl/ui/model.h"

#include <juce_core/juce_core.h>

#include <atomic>

namespace cl {

class Telemetry {
  public:
    // Audio thread: never blocks; skips the update if the UI is mid-copy. The notes the engine sent go through a
    // lock-free ring, so none is lost to a skipped update.
    void publish(const Engine& engine, double bpm, bool slicerMode) noexcept {
        for (const SentNote& note : engine.sentNotes())
            sent_.push(note);
        lastBpm_.store(bpm, std::memory_order_relaxed);
        const juce::SpinLock::ScopedTryLockType scoped(lock_);
        if (!scoped.isLocked())
            return;
        snapshot_.position = engine.position();
        // The MIDI Slicer phrase is kept apart from the snapshot and copied only when the engine recompiled it.
        if (slicerMode && engine.slicerPlanRevision() != planRevision_) {
            plan_ = engine.slicerPlan();
            planRevision_ = engine.slicerPlanRevision();
        }
        snapshot_.heldNotes = engine.activeHeldNotes();
        snapshot_.activeScene = engine.activeScene();
        snapshot_.pendingScene = engine.pendingScene();
        snapshot_.activePadProgram = engine.activePadProgram();
        snapshot_.pendingPadProgram = engine.pendingPadProgram();
        snapshot_.padEngaged = engine.padEngaged();
        snapshot_.midiPadMask = engine.midiPadMask();
        snapshot_.capturedClipCount = engine.capturedClipCount();
        snapshot_.bpm = bpm;
        snapshot_.ppq = engine.lanePpq();
        snapshot_.lanePhase = engine.lanePhases();
        snapshot_.laneValue = engine.laneValues();
        snapshot_.laneFlash = engine.laneHitFlashes();
        snapshot_.activeNotesLow = engine.activeNotesLowMask();
        snapshot_.activeNotesHigh = engine.activeNotesHighMask();
        snapshot_.lastBlockEvents = engine.lastBlockEventCount();
        snapshot_.activityMask |= engine.lastActivityMask();
        snapshot_.playing = engine.isPlaying();
    }

    // Message thread: copies latest snapshot for rendering and resets latched activity bits. The slicer plan is
    // copied only when `out` does not already hold this revision of it.
    void read(ui::Visuals& out) const {
        const juce::SpinLock::ScopedLockType scoped(lock_);
        copyTo(out);
        snapshot_.activityMask = 0;
    }

    // Message thread peek without clearing activity bits (used by MIDI exporter).
    void peek(ui::Visuals& out) const {
        const juce::SpinLock::ScopedLockType scoped(lock_);
        copyTo(out);
    }

    // Message thread: the notes sent since the last drain, oldest first, up to `max`.
    int drainSentNotes(SentNote* out, int max) noexcept { return sent_.drain(out, max); }
    // Message thread: forgets what was sent while nobody was watching (the editor was closed).
    void discardSentNotes() noexcept { sent_.discard(); }

    double lastBpm() const noexcept { return lastBpm_.load(std::memory_order_relaxed); }

  private:
    void copyTo(ui::Visuals& out) const {
        static_cast<ui::VisualsState&>(out) = snapshot_;
        if (planRevision_ != 0 && out.slicerPlanRevision != planRevision_) {
            out.slicerPlan = plan_;
            out.slicerPlanRevision = planRevision_;
        }
    }

    mutable juce::SpinLock lock_;
    mutable ui::VisualsState snapshot_{};
    SlicerPlan plan_{};
    std::uint32_t planRevision_ = 0;
    SentNoteRing sent_;
    std::atomic<double> lastBpm_{172.0};
};

} // namespace cl
