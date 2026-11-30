// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence polyphonic synthesizer DSP engine (zero-allocation, [[clang::nonblocking]] audio path).
#pragma once

#include "vl/nonblocking.h"
#include "vl/params.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vl {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
};

struct TelemetrySnapshot {
    static constexpr std::size_t kScopePoints = 128;
    static constexpr std::size_t kOscWavePoints = 64;

    float peakDbLeft = -96.0f;
    float peakDbRight = -96.0f;
    float gainReductionDb = 0.0f;

    float effCutoff1 = 2400.0f;
    float effCutoff2 = 6500.0f;
    float effDrive = 0.30f;
    float effMorph = 0.25f;
    float effDetune = 0.38f;
    float effFilterBal = 0.0f;
    float lfo1Value = 0.0f;
    float lfo2Value = 0.0f;
    float lfo1Phase = 0.0f;
    float lfo2Phase = 0.0f;
    float envFiltValue = 0.0f;
    float envAmpValue = 0.0f;

    int activeVoices = 0;
    int activeNote = -1;
    bool sounding = false;

    std::array<float, kScopePoints> scope{};
    std::array<float, kOscWavePoints> oscWave{};
};

class Engine {
  public:
    static constexpr int kMaxVoices = 16;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 2);
    void reset() noexcept VL_NONBLOCKING;

    int latencySamples() const noexcept VL_NONBLOCKING;

    // Custom drawable LFO curves (lanes 0 & 1) & 8-slot Modulation Matrix (lock-free audio-thread updates)
    void setCustomLfoCurves(const LfoCurves& curves) noexcept VL_NONBLOCKING;
    void setModMatrix(const ModMatrix& matrix) noexcept VL_NONBLOCKING;

    // Resynthesizes mono PCM into Bank #16 ("User WAV"). Call off the audio thread: it builds into a spare slot
    // (three rotate), then publishes the slot index atomically, so the audio thread never blocks.
    void loadUserWavetable(const float* monoSamples, std::size_t count);
    void clearUserWavetable() noexcept;
    bool hasUserWavetable() const noexcept;

    // MIDI & expression controls (all audio-thread nonblocking)
    void setPlayMode(PlayMode mode) noexcept VL_NONBLOCKING;
    void noteOn(int midiNote, float velocity) noexcept VL_NONBLOCKING;
    void noteOff(int midiNote) noexcept VL_NONBLOCKING;
    void pitchBend(float semitones) noexcept VL_NONBLOCKING;
    void setPitchBendRange(float semitones) noexcept VL_NONBLOCKING;
    void setModWheel(float norm01) noexcept VL_NONBLOCKING;
    void setAftertouch(float norm01) noexcept VL_NONBLOCKING;
    void setTimbre(float norm01) noexcept VL_NONBLOCKING;
    void sustain(bool down) noexcept VL_NONBLOCKING;
    void allNotesOff() noexcept VL_NONBLOCKING;

    void process(const Params& params, const Transport& transport, float* left, float* right,
                 int numSamples) noexcept VL_NONBLOCKING;

    TelemetrySnapshot telemetry() const noexcept VL_NONBLOCKING;

    // Convenience helper for offline CLI rendering & unit tests
    static void renderChord(const Params& params, double sampleRate, const std::vector<int>& notes, double holdSeconds,
                            double tailSeconds, int oversamplingFactor, std::vector<float>& outL,
                            std::vector<float>& outR);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vl
