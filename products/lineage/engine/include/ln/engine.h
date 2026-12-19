// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Lineage 2.0 real-time engine: 7-voice oversampled Reese/digital core, dual filters,
// 14-mode ADAA2/Spice/Rate+Follow shaper, 6-stage dispersion, 3-band density,
// mipmapped polyphonic multi-generation Strata resampler, 6 unified modulators,
// 32-slot matrix with MapCurve responses, and phase-locked mono sub anchor.
#pragma once

#include "ln/modulation.h"
#include "ln/modulators.h"
#include "ln/params.h"

#include <hba/dsp/nonblocking.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ln {

inline constexpr int kMaxPrintSeconds = 12;
inline constexpr int kMaxPrintSampleRate = 96000;

struct PrintBuffer {
    static constexpr int kWaveformPoints = 192;
    static constexpr int kMaxPrintSamples = kMaxPrintSeconds * kMaxPrintSampleRate;
    static constexpr int kMipLevels = 4; // 0 = 1x, 1 = 2x, 2 = 4x, 3 = 8x bandlimited

    std::vector<float> left;
    std::vector<float> right;
    // Precomputed octave mipmap levels (1..3 = 2x, 4x, 8x half-band lowpassed) for alias-free upward pitching.
    std::array<std::vector<float>, kMipLevels - 1> mipLeft{};
    std::array<std::vector<float>, kMipLevels - 1> mipRight{};
    int length = 0;
    double sampleRate = 48000.0;
    int rootMidiNote = 29; // Exact sounding fundamental MIDI note of the printed/loaded audio
    int generation = 2;    // 2 = Gen 2 print, 3 = Gen 3 re-sculpt stack, etc.
    std::string label{"GEN 2"};
    std::array<float, kWaveformPoints> peaks{};

    bool valid() const noexcept {
        return length > 64 && static_cast<int>(left.size()) >= length && static_cast<int>(right.size()) >= length;
    }

    void computePeaks();
    void buildMipmaps();
    void finalize() {
        computePeaks();
        buildMipmaps();
    }

    // Offline YIN autocorrelation fundamental detector (27.5..380 Hz, clamped MIDI 18..66) for external WAV import.
    static int detectPitchMidi(const float* leftIn, const float* rightIn, int len, double sr, int fallbackMidi = 29);

    // Offline 16-tap Lanczos-windowed sinc resampler (anti-aliased when downsampling).
    static void resampleLanczos(const float* inL, const float* inR, int inLen, double srcRate, double dstRate,
                                std::vector<float>& outL, std::vector<float>& outR, int maxOutSamples);
};

using PrintHandle = std::shared_ptr<const PrintBuffer>;

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
};

struct TelemetrySnapshot {
    static constexpr int kScopePoints = 128;
    static constexpr int kMaxVisualGrains = 8;

    struct GrainVisual {
        float posNorm = 0.0f;
        float env = 0.0f;
        float pan = 0.0f;
        float dir = 1.0f;
    };

    float rms = 0.0f;
    float subPeak = 0.0f;
    float gainReductionDb = 0.0f;

    int activeNote = 29;
    float currentHz = 43.6535f;
    int activeVoices = 0;
    bool sounding = false;
    bool padActive = false;

    double bpm = 172.0;
    double sampleRate = 48000.0;
    int oversampling = 4;

    bool hasPrint = false;
    int generation = 0;
    int printRootMidi = 29;
    float loopStartNorm = 0.0f;
    float loopEndNorm = 1.0f;
    float playheadNorm = 0.0f;
    int activeGrainCount = 0;
    std::array<GrainVisual, kMaxVisualGrains> grains{};

    ModulationState mod{};
    std::array<float, kScopePoints> scope{};
    std::array<float, 7> voicePhases{};
};

using RenderCancelFn = std::function<bool()>;

inline int soundingMidiFor(int playedMidi, const Params& params) noexcept {
    const int octIdx = std::clamp(params.choice(ParamId::octave), 0, static_cast<int>(kOctaveSemitones.size()) - 1);
    return std::clamp(playedMidi + kOctaveSemitones[static_cast<std::size_t>(octIdx)], 12, 84);
}

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 4);
    void reset() noexcept HBA_NONBLOCKING;

    void noteOn(int midiNote, float velocity) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote) noexcept HBA_NONBLOCKING;
    void noteOn(int midiNote, float velocity, int channel) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel, float releaseVelocity = 0.0f) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void sustain(bool down) noexcept HBA_NONBLOCKING;
    void setChannelBend(int channel, float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING;
    void setChannelSlide(int channel, float norm01) noexcept HBA_NONBLOCKING;
    void setChannelSustain(int channel, bool down) noexcept HBA_NONBLOCKING;
    void setNotePressure(int midiNote, float norm01, int member = 0) noexcept HBA_NONBLOCKING;
    void clearNotePressures(int member = 0) noexcept HBA_NONBLOCKING;
    void setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING;
    void releaseChannel(int channel) noexcept HBA_NONBLOCKING;
    void resetChannels() noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;

    void publishPrint(const PrintBuffer& buffer);
    void publishPrint(PrintHandle buffer);

    void process(const Params& params, const Transport& transport, float* left, float* right,
                 int numSamples) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    // Seconds from the last note-off until the output is silent, at these parameters and with Release as far as
    // the routes can move it: the tail the host is told.
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    int oversamplingFactor() const noexcept HBA_NONBLOCKING;
    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING;

    // Offline pitch-perfect multi-generation Strata baker (safe on background thread).
    // `soundingRootMidi` is the exact fundamental pitch to bake (octave-invariant!).
    // When `stackGeneration == true`, re-sculpts `prevPrint` through the full Filter 1 -> Drive ->
    // Filter 2 -> Disperse -> Density rack at `prevPrint->rootMidiNote` with zero pitch drift.
    static PrintBuffer renderPrint(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                   double sampleRate, double bpm, int soundingRootMidi,
                                   const PrintBuffer* prevPrint = nullptr, bool stackGeneration = false,
                                   const RenderCancelFn& cancelled = {});

    // Offline WAV renderer (for CLI, macro audit, preset fingerprints, and drag-out WAV export).
    static bool renderOffline(const Params& params, const ModRoutes& routes, const ModCurves& curves, double sampleRate,
                              double bpm, int midiNote, int bars, const PrintBuffer* printBuf,
                              std::vector<float>& outLeft, std::vector<float>& outRight, int oversamplingFactor = 8,
                              float velocity = 0.95f, const RenderCancelFn& cancelled = {});

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ln
