// SPDX-License-Identifier: AGPL-3.0-or-later
// Offline / background-thread builders for Continuum:
//  1) Giant-FFT Time-Sculpture (DAFx 2025 Zero-Phase Palindrome / Phase Cloud &
//     DAFx 2026 Paper 02 Group-Delay Spectral Peak Reordering & Sinusoidal GD Echoes)
//  2) Minimum-Phase 6x6 Concatenative Convolution Corpus Builder (DAFx 2026 Paper 01)
//     for 8 curated built-in worlds + User WAV auto-segmentation & 2D feature sorting.
#pragma once

#include "cn/params.h"

#include <array>
#include <complex>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace cn {

inline constexpr int kMaxFftSize = 2048;
inline constexpr int kMaxFftBins = kMaxFftSize / 2 + 1;
inline constexpr int kCorpusPartitions = 12; // 12 x (fftSize/2) -> up to 256 ms at 48 kHz (2048 pt)
inline constexpr int kCorpusWavePreview = 96;

inline constexpr int kSculptHeatCols = 64;
inline constexpr int kSculptHeatRows = 40;
inline constexpr int kMaxGiantFftSize = 524288; // ~10.9 s at 48 kHz (4 bars at 88+ BPM)

// Pre-partitioned minimum-phase stereo convolution kernel for one cell of the 6x6 corpus map.
struct CorpusGrain {
    int fftSize = 2048;
    int bins = 1025;
    int activePartitions = kCorpusPartitions;
    float brightness = 0.5f; // Measured normalized spectral centroid [0..1]
    float roughness = 0.5f;  // Measured normalized spectral flatness/roughness [0..1]
    float energy = 1.0f;
    // Partitioned frequency-domain kernels: [partition * bins + bin]
    std::vector<float> realL;
    std::vector<float> imagL;
    std::vector<float> realR;
    std::vector<float> imagR;
    std::array<float, kCorpusWavePreview> wavePreview{};
    std::array<float, 64> magPreview{}; // 64 log-spaced magnitude preview (0..1)
};

// Complete 6x6 (36-cell) minimum-phase perceptual corpus bank.
struct CorpusBank {
    int fftSize = 2048;
    double sampleRate = 48000.0;
    bool isUserCorpus = false;
    std::string label{"Metals"};
    std::array<CorpusGrain, kCorpusCellCount> cells{};

    bool valid() const noexcept { return fftSize >= 512 && cells[0].bins > 0 && !cells[0].realL.empty(); }
};

using CorpusHandle = std::shared_ptr<const CorpusBank>;

// Captured Target B stereo magnitude + IPD spectrum (for TargetSource::captureB).
struct CaptureBSpectrum {
    int fftSize = 2048;
    int bins = 1025;
    std::array<float, kMaxFftBins> mag{};
    std::array<float, kMaxFftBins> ipd{}; // Stereo inter-channel phase difference
    std::string label{"Captured B"};
    bool valid = false;
};

using CaptureBHandle = std::shared_ptr<const CaptureBSpectrum>;

// Cached forward Giant-FFT analysis of a captured 1-4 bar stereo phrase so parameter tweaks re-sculpt rapidly.
struct SculptSource {
    std::vector<float> origL;
    std::vector<float> origR;
    int phraseSamples = 0;
    int fftSize = 0;
    double sampleRate = 48000.0;
    double bpm = 172.0;
    int bars = 2;
    std::string label{"Captured Loop"};
    std::vector<std::complex<float>> specL;
    std::vector<std::complex<float>> specR;
    std::array<std::uint8_t, kSculptHeatCols * kSculptHeatRows> origHeatmap{};

    bool valid() const noexcept {
        return phraseSamples >= 512 && fftSize >= phraseSamples &&
               specL.size() == static_cast<std::size_t>(fftSize / 2 + 1) &&
               specR.size() == static_cast<std::size_t>(fftSize / 2 + 1);
    }
};

// Rendered bar-locked Giant-FFT sculpted stereo loop + visual heatmaps & peak shift markers.
struct SculptBuffer {
    struct PeakShift {
        float timeNorm = 0.0f;  // 0..1 position in phrase
        float freqNorm = 0.5f;  // 0..1 log-Hz vertical position
        float shiftNorm = 0.0f; // -0.5..+0.5 horizontal time shift
        float strength = 0.0f;  // 0..1 visual intensity
    };

    std::vector<float> left;
    std::vector<float> right;
    int length = 0;
    int fftSize = 0;
    double sampleRate = 48000.0;
    double bpm = 172.0;
    int bars = 2;
    double phraseBeats = 8.0; // Exact musical duration in beats of `length` samples at capture `bpm`/`sampleRate`
    SculptMode mode = SculptMode::groupDelay;
    std::string label{"Sculpt"};
    std::array<std::uint8_t, kSculptHeatCols * kSculptHeatRows> origHeatmap{};
    std::array<std::uint8_t, kSculptHeatCols * kSculptHeatRows> sculptHeatmap{};
    std::array<PeakShift, 16> shifts{};
    int shiftCount = 0;

    bool valid() const noexcept {
        return length >= 512 && static_cast<int>(left.size()) >= length && static_cast<int>(right.size()) >= length;
    }
};

using SculptHandle = std::shared_ptr<const SculptBuffer>;

// General-purpose power-of-2 radix-2 complex FFT (offline / worker-thread only).
void complexFft(std::vector<std::complex<double>>& data, bool inverse, const std::function<bool()>& cancelled = {});

// Computes the forward Giant-FFT source representation from captured stereo audio (worker-thread).
SculptSource analyzeSculptSource(const float* left, const float* right, int numSamples, double sampleRate, double bpm,
                                 int bars, std::string label = "Captured Loop",
                                 const std::function<bool()>& cancelled = {});

// Executes Giant-FFT Time Sculpture (Group Delay / Palindrome / Spectral Echo / Phase Cloud) from cached SculptSource.
SculptBuffer renderSculptFromSource(const SculptSource& source, SculptMode mode, double delayWarp, double echoRate,
                                    double sculptSpread, double sculptAmpWeight,
                                    const std::function<bool()>& cancelled = {});

// Convenience one-shot: analyze + sculpt in a single call (for offline renders & DSP tests). Returns an empty buffer
// once `cancelled` answers true.
SculptBuffer sculptStereoPhrase(const float* left, const float* right, int numSamples, double sampleRate, double bpm,
                                int bars, SculptMode mode, double delayWarp, double echoRate, double sculptSpread,
                                double sculptAmpWeight, std::string label = "Sculpt",
                                const std::function<bool()>& cancelled = {});

// Builds one of the 8 curated 6x6 minimum-phase stereo Corpus Worlds (deterministic, worker/prepare thread).
CorpusBank buildBuiltinCorpus(CorpusWorld world, int fftSize, double sampleRate);

// Builds a custom 6x6 minimum-phase perceptual Corpus Bank from user-dropped stereo PCM audio.
CorpusBank buildUserCorpusFromPcm(const float* left, const float* right, int numSamples, double srcSampleRate,
                                  int fftSize, double targetSampleRate, std::string label = "User Corpus",
                                  const std::function<bool()>& cancelled = {});

// Extracts an average stereo magnitude + IPD spectrum from user PCM for Capture B Optimal Transport target.
CaptureBSpectrum buildCaptureBFromPcm(const float* left, const float* right, int numSamples, int fftSize,
                                      std::string label = "User Target B", const std::function<bool()>& cancelled = {});

} // namespace cn
