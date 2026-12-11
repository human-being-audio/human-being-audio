// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <hba/dsp/nonblocking.h>

#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numbers>
#include <vector>

namespace livecut::spectral
{
struct Configuration
{
    int referenceSizeAt48k = 4096, size = 4096, hop = 1024, order = 12;
    double targetSeconds = 4096.0 / 48000.0;
    static Configuration prepare (double rate, int referenceSizeAt48k);
};
enum class SpectralState
{
    waiting,
    priming,
    ready
};
struct Frame
{
    float left = 0, right = 0;
};
// A phase brought to within half a turn of zero: the angle std::remainder(phase, 2 * pi) gives, to within
// |phase| * 2^-52 rad, the rounding the phase already carries. At an odd multiple of pi it may be the other of
// +-pi, past it by as much. std::remainder is exact for any quotient, and Apple's costs 70 times this; the kernel
// wraps three times a bin, every hop.
inline double wrapPhase(double phase) noexcept HBA_NONBLOCKING {
    constexpr auto turn = 2 * std::numbers::pi;
    return phase - turn * std::rint(phase * (1 / turn));
}
struct FftPlan
{
    virtual ~FftPlan () = default;
    // Neither allocates, at any size: the audio thread runs them.
    virtual void forward(float* twoN) noexcept HBA_NONBLOCKING = 0;
    virtual void inverse(float* twoN) noexcept HBA_NONBLOCKING = 0;
};
std::unique_ptr<FftPlan> makeJuceFft (int order);
// The plan that does JUCE's real-only work in its own scratch, as makeJuceFft does wherever JUCE would allocate.
std::unique_ptr<FftPlan> makeJuceFftWithOwnScratch(int order);

class Wola
{
  public:
    struct Controls
    {
        bool freeze = false;
        double smearMs = 0;
    };
    struct Diagnostics
    {
        std::int64_t lastAnalysisEnd = 0, freezeCaptureEnd = -1;
        std::uint64_t epoch = 1;
        bool frozen = false, waitingForHistory = false;
        double dominantMagnitude = 0, dominantAdvance = 0, dominantPhase = 0;
        int dominantBin = 0;
        SpectralState outputState = SpectralState::waiting;
        std::uint64_t outputEpoch = 0;
        std::uint64_t analysisWindows = 0, closureWindows = 0, epochResets = 0;
    };
    explicit Wola (double rate, int referenceSizeAt48k = 4096);
    // The real-time half, run on the audio thread. A window's analysis and synthesis is queued work that slice()
    // does a bounded piece at a time, so a caller can spread it over the hop (SpectralStage). Every other call
    // finishes the queued work first, so how it is sliced never changes a sample.
    // False: a Smear time outside 0..2000 ms, which leaves the controls as they were.
    bool setControls(Controls) noexcept HBA_NONBLOCKING;
    void reset ();
    // False: an epoch that isn't newer. startEpoch queues the closing windows of an admitted epoch and the new
    // epoch's reset; beginEpoch also does them.
    bool startEpoch(std::uint64_t) noexcept HBA_NONBLOCKING;
    bool beginEpoch(std::uint64_t) noexcept HBA_NONBLOCKING;
    // One frame in, the frame due out. advance queues the window a hop boundary completes; process also does it.
    Frame advance(Frame) noexcept HBA_NONBLOCKING;
    Frame process(Frame) noexcept HBA_NONBLOCKING;
    bool idle() const noexcept { return nextJob == jobCount; }
    void slice() noexcept HBA_NONBLOCKING; // one bounded piece of the queued work; nothing when idle
    void finish() noexcept HBA_NONBLOCKING;
    int slicesPerWindow() const noexcept; // the slices of one window's whole analysis and synthesis
    const Diagnostics &diagnostics () const
    {
        return state;
    }
    int declaredLatency () const
    {
        return config.size;
    }
    const Configuration &configuration () const
    {
        return config;
    }
    std::size_t explicitStorageBytes () const;
    std::int64_t sourceFrames () const
    {
        return nextSource;
    }

  private:
    struct Bin
    {
        std::uint64_t epoch = 0;
        double previousPhase = 0, previousMagnitude = 0;
        double phase = 0, advance = 0, magnitude = 0, smoothedMagnitude = 0;
        double frozenMagnitude = 0, frozenAdvance = 0;
        bool primed = false;
    };
    struct Channel
    {
        std::vector<float> input;
        std::vector<double> output;
        std::vector<float> spectrum;
        std::vector<Bin> bins;
    };
    // Queued work: a window analysing [end - N, end) and adding its output below upper, or, with a nonzero epoch,
    // that epoch's reset after the previous one's closing windows.
    struct Job {
        std::int64_t end = 0, upper = 0;
        std::uint64_t epoch = 0;
    };
    // Where the window in progress is between slices, and the values its later slices need.
    enum class Phase : std::uint8_t {
        open,       // whether the window counts, and whether it captures Freeze
        transform,  // one channel's windowed input, forward
        analyse,    // one channel's bins, a range at a time
        admit,      // admission and the Freeze capture
        synthesise, // one channel's bins, a range at a time
        inverse,    // one channel, inverse
        overlap     // one channel's overlap-add
    };
    struct Progress {
        Phase phase = Phase::open;
        int channel = 0, bin = 0;
        bool complete = false, capture = false;
        double dominant = 0;
    };
    static constexpr int binsPerSlice = 256;
    void queue(Job) noexcept HBA_NONBLOCKING;
    bool windowSlice(const Job&) noexcept HBA_NONBLOCKING; // true once the window is done
    void openEpoch(std::uint64_t) noexcept HBA_NONBLOCKING;
    void clearAnalysis ();
    Configuration config;
    std::unique_ptr<FftPlan> fft;
    std::array<Channel, 2> channels;
    std::vector<double> window;
    struct OutputTag
    {
        std::int64_t frame = -1;
        std::uint64_t epoch = 0;
        SpectralState state = SpectralState::waiting;
    };
    std::vector<OutputTag> outputTags;
    bool admitted = false;
    std::int64_t firstSynthesisSource = -1;
    Controls controls;
    Diagnostics state;
    double sampleRate, smearCoefficient = 0;
    std::int64_t nextSource = 0, epochStart = 0;
    int completeFrames = 0;
    std::array<Job, 8> jobs{}; // at most four closing windows and a reset, or one window
    int nextJob = 0, jobCount = 0;
    Progress progress;
};

} // namespace livecut::spectral
