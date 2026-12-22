// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Backplane DSP engine: phase-coherent 4-mode structural splitter (3-Way Fuzzy STN, Bilinear LR4 3-Band,
// M/S + Sub, Parallel), 3 modular lanes x 2 serial slots (11 hot-swappable zero-alloc modules
// including Drawable Poly-ADAA2 LUT, Loopback FM, Schumann PLL, Rattle SAV, 14-Pole Z-Plane,
// Post-P1/Staggered, Spice ADAA2 + Buchla 259, Transient Chirp, Bode Shift, Rate+Follow,
// 12-Pole Phaser), HIIR 1x/2x/4x matched oversampling, cross-lane guarded feedback, post-SVF/Tilt,
// LR4 Mono Sub Shield, and 4x True-Peak Limiter.
// Strictly zero-allocation and [[clang::nonblocking]] on every audio-thread path.
#pragma once

#include "bn/dsp_law.h"
#include "bn/lut_adaa.h"
#include "bn/modulation.h"
#include "bn/modulators.h"
#include "bn/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/random.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/svf.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace bn {

inline constexpr int kSpectrumBins = 64;

struct TransportState {
    double bpm = 128.0;
    double ppq = 0.0;
    bool playing = false;
    bool hasPpq = false;
};

struct MidiState {
    float wheel = 0.0f;
    float pressure = 0.0f;
    int lastNote = 60;
    bool gate = false;
    bool noteOn = false;
};

struct EngineTelemetry {
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float rms = 0.0f;
    float gainReductionDb = 0.0f; // Positive dB of attenuation (>= 0.0)
    bool sounding = false;
    double sampleRate = 48000.0;
    int osFactor = 2;
    int latencySamples = 2151;
    std::array<float, kLaneCount> laneLevel{};
    std::array<float, kSpectrumBins> specA{};
    std::array<float, kSpectrumBins> specB{};
    std::array<float, kSpectrumBins> specC{};
    float lutProbeIn = 0.0f;
    std::array<float, kModCount> modOutputs{};
    std::array<float, kModCount> modPhases{};
    std::array<hba::dsp::LaneTime, kModCount> modTimes{};
    std::array<double, kModCount> modClocks{};
    std::array<float, kModSourceCount> sourceValues{};
    std::array<float, kModDestCount> playedDests{};
};

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) noexcept;
    Engine& operator=(Engine&&) noexcept;

    void prepare(double sampleRate, int maxBlockSize = 512);
    void reset() noexcept HBA_NONBLOCKING;
    // Empties what the effect holds of its input and keeps the notes and controllers: a host's bypass ends
    // with nothing from before it.
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setParams(const Params& params) noexcept HBA_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setLutCurve(const MapCurve& curve) noexcept HBA_NONBLOCKING;

    void process(const float* inL, const float* inR, float* outL, float* outR, int numSamples,
                 const TransportState& transport, const MidiState& midi, const float* scL = nullptr,
                 const float* scR = nullptr) noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    // How long the output keeps sounding once a full-scale input falls silent, at these settings and as far as the
    // routes can move them, down to -90 dBFS. Infinite where the engine can sound on its own: an audition loop, or
    // bus feedback, which can ring the lanes into self-oscillation.
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept;
    double sampleRate() const noexcept HBA_NONBLOCKING;
    const EngineTelemetry& telemetry() const noexcept HBA_NONBLOCKING;
    const LutAdaa2Table& lutTable() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Offline WAV / test bench renderer using built-in audition material or user audio.
struct RenderResult {
    std::vector<float> left;
    std::vector<float> right;
    EngineTelemetry lastTelemetry{};
};

RenderResult renderAudition(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                            const MapCurve& lutCurve, AuditionLoop loop, double sampleRate, double bpm, int bars,
                            int qualityOverride = -1, const std::function<bool()>& shouldCancel = {});

} // namespace bn
