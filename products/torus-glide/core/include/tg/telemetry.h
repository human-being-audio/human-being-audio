// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the engine publishes for the editor, once per block, through a TelemetryChannel: plain data in core so the
// interface reads it without linking the engine. Trivially copyable.
#pragma once

#include "tg/modulation.h"
#include "tg/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <type_traits>

namespace tg {

struct TelemetrySnapshot {
    // Where the engine is (tg/manifold.h Position): the root as played (the key with glide and bend), the loop's
    // phase 0..1 (Spiral's, with the pad's offset: the Risset gate's), Spiral's position in ratio steps (unwrapped),
    // the scenes' morph position 0..1 (Copedent: smoothed, a key switch's glide included; Mobius: round the torus)
    // and Mobius' whole turns.
    float rootMidi = 41.0f;
    float barPhase = 0.0f;
    float spiralPos = 0.0f;
    float morphPos = 0.0f;
    int mobiusCycle = 0;
    float bpm = 172.0f;
    float sampleRate = 48000.0f;
    // The Risset gate's gain now (1 when open) and whether the engine sounds.
    float gateLevel = 1.0f;
    bool sounding = false;
    // Seconds from the note that last opened the gate to the end of the block, counted in samples (-1 before any).
    float sinceNote = -1.0f;
    // The five voices' pitches as played: Copedent and Mobius after their pitch ramp and smoothing (Mobius' whole
    // turns included); Spiral the chord voices' root partials.
    std::array<float, kVoiceCount> voicePitches{};
    std::array<int, kVoiceCount> memberChannels{};
    std::array<float, kVoiceCount> memberPressure{};
    std::array<float, kVoiceCount> memberSlide{};
    // Where each MPE finger is heard: its loudest copy, wrapped into the world's field. voicePitches counts its turns.
    std::array<float, kVoiceCount> memberHeard{};
    bool memberPerformance = false;
    // Spiral's bank on its root voice: each partial's position 0..7 (Mobius: each copy's octave x 7/4) and its bell
    // weight 0..1.
    std::array<float, kOctaveCount> spiralPartialU{};
    std::array<float, kOctaveCount> spiralPartialGain{};
    // The bell centre Spiral's bank plays (Bell Center moved with the root's octave, 65..4800 Hz).
    float effectiveBellHz = 320.0f;
    // The pad: the cycle's speed (1 bar-locked) and its engagement 0..1.
    float spiralVel = 1.0f;
    float padAmount = 0.0f;
    int keySwitchScene = -1;
    int heldNoteCount = 0;
    std::array<int, kVoiceCount> heldNotes{};

    // The meter, over the block: sample peaks at the output (after the limiter, the last thing before the host),
    // the RMS, and the limiter's lowest gain (1 when not reducing) and that reduction in dB (>= 0).
    float peakL = 0.0f;
    float peakR = 0.0f;
    float rmsLevel = 0.0f;
    float limiterGain = 1.0f;
    float gainReductionDb = 0.0f;

    // Every parameter as played at the block's last control tick: the routes applied, then the pad's world; the
    // smoothed value where the engine smooths one (Filter, Drive, Space, Bell Center, Morph); wrapping destinations
    // wrapped into range; everything else as set.
    std::array<float, kParamCount> played{};
    // Every source's level and every route's send (its source through its map, times its amount) at that tick.
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    // Each Motion modulator: its phase 0..1, what it sends (its shape times its depth), its time as played
    // (routes to its speed, phase, swing... included) and the clock it read (quarter notes: the host's for Sync,
    // the note's for Retrig and Envelope; seconds for Free and Free R).
    std::array<float, kModCount> modPhase{};
    std::array<float, kModCount> modValue{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
    // The note time (quarter notes) at which the gate closed, -1 while it is open: an Envelope modulator's release
    // (LaneClock::releasePpq).
    double noteReleasePpq = -1.0;
};
static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>, "TelemetrySnapshot crosses a TelemetryChannel by copy");

} // namespace tg
