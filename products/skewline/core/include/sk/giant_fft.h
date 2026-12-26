// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Zero-allocation (post-prepare), [[clang::nonblocking]] Giant-FFT group-delay
// manipulation and phase-scaling engine for Skewline.
//
// Research foundations:
// - Ted Apel, "Group Delay Manipulation for Creative Sound Transformation with
//   the Giant FFT", DAFx26 (MIT, September 2026).
// - Vesa Välimäki, Roope Salmi, Stefan Bilbao, Sebastian J. Schlecht & David
//   Zicarelli, "Zero-Phase Sound via Giant FFT", DAFx25 (Ancona, September 2025)
//   and Välimäki et al., "Phase-Scaling Effects Using Giant FFT", JAES 2026.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sk {

inline constexpr int kMaxGiantFftSize = 262144; // 2^18: 5.46 s @ 48 kHz
inline constexpr int kMinGiantFftSize = 1024;
inline constexpr int kMaxSegments = 1024;
inline constexpr int kMaxClusters = 256;
inline constexpr int kMaxReportedClusters = 48;
inline constexpr int kSpecCols = 64;
inline constexpr int kSpecRows = 24;
inline constexpr int kWarpPoints = 16;

enum class ReorderMode : std::uint8_t {
    chrono,
    reverse,
    pitchUp,
    pitchDown,
    loudFirst,
    quietFirst,
    interleave,
    shuffle,
    count
};

enum class PadMode : std::uint8_t { linear2x, circular1x };

struct ClusterReport {
    float origNorm = 0.0f;   // 0..1 position inside captured window
    float targetNorm = 0.0f; // 0..1 transformed arrival position
    float freqNorm = 0.0f;   // 0..1 log frequency (20 Hz..20 kHz)
    float ampNorm = 0.0f;    // 0..1 relative peak magnitude
    bool subLocked = false;
};

struct FieldReport {
    int captureSamples = 0;
    int fftSize = 0;
    int clusterCount = 0;
    int reportedCount = 0;
    float inputRms = 0.0f;
    float outputPeak = 0.0f;
    float crestTrimGain = 1.0f;
    std::array<ClusterReport, kMaxReportedClusters> clusters{};
    std::array<float, kSpecCols * kSpecRows> spectrogram{}; // 0..1 normalized log mag
};

struct TransformSettings {
    int padMode = 0;         // 0 = linear 2x, 1 = circular 1x
    float taper = 0.02f;     // 0..0.15 Tukey window edge fraction
    float focus = 0.35f;     // 0..1 peak threshold selectivity
    float cohesion = 0.55f;  // 0..1 group-delay similarity clustering radius
    int reorderMode = 0;     // ReorderMode
    float reorder = 0.0f;    // 0..1 interpolation toward permuted slots
    int seed = 1;            // deterministic shuffle seed (0..99)
    float phaseScale = 1.0f; // -1..2 (0 = zero-phase palindrome, 1 = identity)
    float phaseMix = 1.0f;   // 0..1 blend of phaseScale effect
    float center = 0.5f;     // 0..1 zero-phase / reverse center in capture
    float shear = 0.0f;      // -1..1 log-frequency group-delay slope
    float unfold = 0.0f;     // -1..1 amplitude-proportional displacement
    float bounce = 0.0f;     // 0..1 periodic GD modulation depth
    float bounceRate = 3.0f; // 1..16 cycles across log frequency
    float bouncePhaseDeg = 0.0f;
    float snap = 0.0f;                     // 0..1 rhythmic grid quantization
    int snapDiv = 2;                       // 4, 8, 16 or 32 steps across the capture
    std::array<float, kWarpPoints> warp{}; // -1..1 drawn log-freq GD curve
    float stereoSpread = 0.0f;             // -1..1 symmetric L/R GD offset above subPivot
    float subPivotHz = 120.0f;             // <= 20.5 Hz enables full-band transform
    float crestSafe = 0.75f;               // 0..1 soft-crest compensation for zero-phase spikes
    double sampleRate = 48000.0;
    // Optional direct uniform shift in samples (used by truth tests & linear-phase check).
    double uniformShiftSamples = 0.0;
    bool useFullFftCenter = false; // center palindrome at (N-1)/2 instead of captureLen*center
};

struct SpectralSegment {
    int startBin = 0;
    int endBin = 0; // exclusive
    float meanTau = 0.0f;
    float peakAmp = 0.0f;
    float centerBin = 0.0f;
    int cluster = 0;
};

struct SpectralCluster {
    float origTau = 0.0f;
    float targetTau = 0.0f;
    float deltaTau = 0.0f;
    float peakAmp = 0.0f;
    float centerBin = 0.0f;
    float energy = 0.0f;
};

// Preallocated iterative radix-2 complex FFT up to maxSize.
// All arrays are sized once in prepare(); transform() performs zero allocations.
class GiantFft {
  public:
    GiantFft() = default;
    void prepare(int maxSize);
    int maxSize() const noexcept HBA_NONBLOCKING { return maxSize_; }

    // Every smaller transform reuses the full table.
    void configure(int fftSize) noexcept HBA_NONBLOCKING;
    int size() const noexcept HBA_NONBLOCKING { return size_; }

    // In-place complex FFT (inverse == false) or IFFT with 1/N scaling (inverse == true).
    void transform(float* re, float* im, bool inverse) const noexcept HBA_NONBLOCKING;

  private:
    int maxSize_ = 0;
    int size_ = 0;
    friend class GroupDelayTransformer;
    int passes() const noexcept HBA_NONBLOCKING { return stages_ + 1; }
    void range(float* re, float* im, bool inverse, int pass, int first, int last) const noexcept HBA_NONBLOCKING;
    int stages_ = 0, shift_ = 0;
    std::vector<float> twiddleRe_;
    std::vector<float> twiddleIm_;
    std::vector<std::uint32_t> bitRev_;
};

// Pure Giant-FFT group-delay analyzer & transformer.
// Every working buffer is allocated in prepare() and reused across transforms.
class GroupDelayTransformer {
  public:
    GroupDelayTransformer() = default;
    void prepare(int maxFftSize = kMaxGiantFftSize);
    int maxFftSize() const noexcept HBA_NONBLOCKING { return fft_.maxSize(); }

    static int chooseFftSize(int captureSamples, int padMode, int maxFftSize) noexcept HBA_NONBLOCKING;

    void process(const float* inL, const float* inR, float* outL, float* outR, int captureSamples,
                 const TransformSettings& settings, FieldReport& report) noexcept HBA_NONBLOCKING {
        process(inL, inR, outL, outR, captureSamples, settings, report,
                settings.padMode == static_cast<int>(PadMode::circular1x));
    }

    // Test the boundary policy independently of FFT size.
    void process(const float* inL, const float* inR, float* outL, float* outR, int captureSamples,
                 const TransformSettings& settings, FieldReport& report, bool wrapTail) noexcept HBA_NONBLOCKING;

    // Direct bin-level group delay analysis helper exposed for mathematical truth tests.
    // Expects FFT size configured by prepare() and power-of-2 `fftSize`.
    void measureGroupDelay(const float* input, int inputLen, int fftSize, float* outTauSamples,
                           float* outMag) noexcept HBA_NONBLOCKING;

    // All input, output and report buffers remain owned by the caller until the last slice.
    void begin(const float* inL, const float* inR, float* outL, float* outR, int captureSamples,
               const TransformSettings& settings, FieldReport& report, bool wrapTail) noexcept HBA_NONBLOCKING;
    int slices() const noexcept HBA_NONBLOCKING { return work_.total; }
    void advanceTo(int end) noexcept HBA_NONBLOCKING;

  private:
    struct Work {
        const float *inL = nullptr, *inR = nullptr;
        float *outL = nullptr, *outR = nullptr;
        FieldReport* report = nullptr;
        TransformSettings settings{};
        bool wrap = false;
        int cap = 0, done = 0, total = 0;
        double inEnergy = 0., outEnergy = 0.;
        float prePeak = 0.f, gain = 1.f;
    } work_;
    struct Channel {
        bool identity = false;
        float maxMag = 1.0e-9f, logFloor = 0.f, minVal = 0.f, pk = 0.f;
        int lastValley = 1, lastPeak = -kMaxGiantFftSize, valley = 1;
        std::size_t count = 0, segment = 0;
        double sumSin = 0., sumCos = 0., sumW = 0., sumKW = 0.;
        double prevPhC = 0., prevCEff = 0., scaledRelPhase = 0., prevDtCont = 0.;
        double prevMask = 0., unlockedBins = 0., contDelayPhase = 0.;
    } channel_;
    void slice(int index) noexcept HBA_NONBLOCKING;
    void channelSlice(int index, bool right) noexcept HBA_NONBLOCKING;
    void cluster(float sign, FieldReport* report) noexcept HBA_NONBLOCKING;
    GiantFft fft_;
    std::vector<float> re_;
    std::vector<float> im_;
    std::vector<float> mag_;
    std::vector<float> smoothMag_;
    std::vector<float> phase_;
    std::vector<float> tau_;
    std::vector<std::uint16_t> segOfBin_;
    std::vector<SpectralSegment> segments_;
    std::vector<SpectralCluster> clusters_;
    std::vector<int> order_;
    std::vector<int> perm_;
    std::vector<float> slots_;
    std::vector<float> tailL_;
    std::vector<float> tailR_;
};

float subMask(float hz, float pivotHz) noexcept HBA_NONBLOCKING;
float delayFraction(const TransformSettings& settings, float hz, float stereoSign = 0.0f) noexcept HBA_NONBLOCKING;
float previewWarpCurve(const std::array<float, kWarpPoints>& warp, float u) noexcept HBA_NONBLOCKING;

} // namespace sk
