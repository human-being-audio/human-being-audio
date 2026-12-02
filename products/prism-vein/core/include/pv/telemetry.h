// SPDX-License-Identifier: AGPL-3.0-or-later
// What the engine publishes for the editor, once per block, through a TelemetryChannel: plain data in core so the
// interface reads it without linking the engine. Trivially copyable.
#pragma once

#include "pv/chords.h"
#include "pv/modulation.h"
#include "pv/params.h"
#include "pv/resonator.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>
#include <type_traits>

namespace pv {

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    int latencySamples = 0;
    int oversampling = 2;
    double bpm = 172.0;
    double ppq = 0.0;

    // The spectrum before and after (pv/resonator.h: 108 twelfth-octave columns, dBFS), measured on the input as it
    // enters (after Input gain) and on the output as it leaves (before the ceiling), a new frame every 512 samples.
    std::array<float, kSpectrumBins> inSpectrum{};
    std::array<float, kSpectrumBins> outSpectrum{};
    std::uint32_t spectrumFrame = 0; // counts frames, so a picture knows a new one arrived
    // The tame's cut in each Bark band (dB, >= 0): what it took out of that band's energy (the Comb: its cut at the
    // band's centre).
    std::array<float, kBarkBands> tameDb{};

    // The chord as played: its voices' frequencies (shift, tuning, detune and glide included), how many, its root note
    // and pitch classes; the slot playing and the next, and how far through it; whether a MIDI chord plays it, or
    // MIDI-only waits for one.
    std::array<float, kMaxVoices> voiceHz{};
    int voiceCount = 0;
    int rootNote = 53;
    Chord chord{};
    int slot = 0;
    int nextSlot = 0;
    float slotPhase = 0.0f;
    bool progressing = false;
    bool midiChord = false;
    bool midiWaiting = false;
    // Spin Rate integrated (cycles): where every partial's spin is.
    double spinCycles = 0.0;

    // The meters over the block: the input's and the output's sample peaks (the output after the ceiling, the last
    // thing before the host), the ceiling's lowest gain as a reduction in dB (>= 0), the colour's level matcher
    // (dB), the shield's transient share (0..1) and the detector's crest ratio, the sidechain's level and whether one
    // is connected and heard.
    float inPeakL = 0.0f, inPeakR = 0.0f;
    float peakL = 0.0f, peakR = 0.0f;
    float gainReductionDb = 0.0f;
    float matchDb = 0.0f;
    float transient = 0.0f;
    float crest = 0.0f;
    float shieldMask = 0.0f; // the share of the sound the shield passes dry at the block's end (mask x Shield)
    float sidechainLevel = 0.0f;
    bool sidechainConnected = false;
    bool sidechainHeard = false;
    bool frozen = false;
    // Something is heard (input above -70 dBFS, the demo, or the colour still ringing): the routes play.
    bool sounding = false;
    // Seconds since the last hit (a MIDI note or a transient), -1 before any.
    float sinceHit = -1.0f;

    // Every parameter as played at the block's last control tick: the routes applied; wrapping destinations wrapped.
    std::array<float, kParamCount> played{};
    // Every source's level and every route's send at that tick.
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    // Each Motion modulator: its phase 0..1, what it sends, its time as played and the clock it read.
    std::array<float, kModCount> modPhase{};
    std::array<float, kModCount> modValue{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
    // The note time (quarter notes) at which the last hit ended (-1 while a MIDI chord is held).
    double noteReleasePpq = -1.0;
};
static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>, "TelemetrySnapshot crosses a TelemetryChannel by copy");

} // namespace pv
