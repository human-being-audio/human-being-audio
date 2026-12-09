// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "engine/ExactEquality.h"
#include "engine/Primitives.h"
#include "hba/dsp/nonblocking.h"
#include "hba/dsp/svf.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace livecut::engine
{

struct CutIdentity
{
    std::uint32_t seed = 0;
    std::int64_t phraseBar = 0;
    double blockStartUnits = 0.0;
    double cutStartUnits = 0.0;
    std::size_t cutIndex = 0;
    std::size_t cutCount = 1;
};

struct ImpactParameters
{
    struct Filter
    {
        // band and sweep are engine-only, smoothed and level-held. band: a
        // high-pass at bandLowHz into a low-pass at bandHighHz. sweep: a
        // Butterworth high-pass at 30 Hz into a low-pass at cutoffHz.
        enum class Type { lowPass, bandPass, highPass, band, sweep };
        bool enabled = false;
        Type type = Type::lowPass;
        float chance = 1.0f;
        float cutoffHz = 12000.0f; // base [30, 18000]; modulated cutoff [30, 0.45 * sample rate]
        float q = 0.707f; // [0.5, 8]
        float envelopeOctaves = 0.0f; // [-6, 6]
        float repeatOctaves = 0.0f; // [-4, 4]
        float bandLowHz = 30.0f; // [30, 18000], band only
        float bandHighHz = 18000.0f; // [30, 18000], band only
        // A sweep's tail, struck by the cut after each roll: its RMS at the
        // strike as a fraction of the roll's, and its decay time to -60 dB.
        float tailLevel = 0.0f; // [0, 1], sweep only
        float tailDecayMs = 600.0f; // [50, 2000], sweep only
        float mix = 1.0f;
        LIVECUT_EXACT_EQUALITY(Filter)
    } filter;

    struct Drive
    {
        enum class Mode { drive, wavefold, wrap, rectifier, bounce, asymTube };
        bool enabled = false;
        Mode mode = Mode::drive;
        float chance = 1.0f;
        float driveDb = 6.0f; // total drive clamps [0, 30]; enabled 0 dB is still nonlinear
        float envelopeDb = 0.0f; // [-24, 24]
        float repeatDb = 0.0f; // [-24, 24]
        float mix = 1.0f;
        LIVECUT_EXACT_EQUALITY(Drive)
    } drive;

    struct Transient
    {
        bool enabled = false;
        float chance = 1.0f;
        float attackDb = 0.0f; // [-18, 18]
        float sustainDb = 0.0f; // [-18, 18]
        float timeMs = 40.0f; // [10, 200]
        float mix = 1.0f;
        LIVECUT_EXACT_EQUALITY(Transient)
    } transient;

    float attackMs = 1.0f; // [0, 25]
    float decayMs = 80.0f; // [5, 1000], decay time to -60 dB
    LIVECUT_EXACT_EQUALITY(ImpactParameters)
};

namespace detail
{
// The pink-noise power a band keeps, with its edges widthOctaves apart and
// resonance q, from the analogue high-pass/low-pass pair the band's SVFs
// approximate. In octaves: a flat band that wide keeps the same power. It is
// scale-invariant, so it depends only on the width and q. The first
// ImpactEffects::prepare() tabulates it; this interpolates that table.
inline constexpr double bandOpenOctaves = 9.23, bandOpenQ = 0.707; // 30 Hz-18 kHz, flat
inline constexpr double bandPowerStep = 1.0 / 16.0, bandPowerMargin = 6.0; // octaves
// For tests: the band's makeup reads the table directly.
double bandPinkPower (double widthOctaves, double q);
// For tests: the same integral, computed directly at any step.
double integrateBandPinkPower (double widthOctaves, double q, double stepOctaves);
// A sweep's high-pass is fixed: 30 Hz, Butterworth.
inline constexpr double sweepLowHz = 30.0, sweepLowQ = 0.707;
// The same for a sweep, whose low-pass edge is widthOctaves above its
// high-pass, with resonance q. The high-pass keeps sweepLowQ.
double sweepPinkPower (double widthOctaves, double q);
double integrateSweepPinkPower (double widthOctaves, double q, double stepOctaves);
struct PinkPowerTable;
// The tail's note for a cutoff: the nearest equal-tempered semitone, with A4
// at 440 Hz, moved by whole octaves into C4 to B5.
double tailNoteHz(double cutoffHz) noexcept HBA_NONBLOCKING;
} // namespace detail

// A Suction band or a Sweep as it plays at rest (its envelope and repeat at 0, its glides settled), at `sampleRate`:
// its high-pass and low-pass edges and resonances as processBand clamps them, and the level hold it multiplies them
// by. The editor draws |HP(f) * LP(f)| * hold from it; processBand runs the same arithmetic.
struct RestingBand {
    double lowHz = 30.0, highHz = 18000.0, lowQ = 0.707, highQ = 0.707, hold = 1.0;
};
RestingBand restingBand(const ImpactParameters::Filter& filter, double sampleRate) noexcept;

// The slice filter's gain at `hz` as it plays at rest at `sampleRate` (its envelope and repeat at 0): its TPT
// state-variable filters read at the bilinear ratio (the digital response, up to Nyquist), the band's level hold, and
// the mix, |1 + mix (H - 1)|. What the Impact page draws.
double restingFilterGain(const ImpactParameters::Filter& filter, double hz, double sampleRate) noexcept;

// The drive's static transfer at input `x` (the input already times the drive's gain): the curve its first-order
// ADAA approximates, before its 5 Hz DC blocker and its mix. The editor draws it; processDrive plays the same
// shapers at the same scales.
double driveTransfer(ImpactParameters::Drive::Mode mode, double x) noexcept HBA_NONBLOCKING;

// JUCE-free, allocation-free stereo processing. Production rates are 8–384 kHz;
// the engine also accepts 1 kHz for the existing deterministic timing fixtures.
// Order: TPT state-variable filter, first-order ADAA drive, linked transient dynamics.
// ADAA has a half-sample group delay and high-frequency droop while active; there
// is no lookahead or integer delay buffer, and alias reduction is not alias removal.
class ImpactEffects
{
public:
    struct Diagnostics
    {
        std::uint64_t cutsStarted = 0;
        double envelope = 0.0;
        double repeatProgress = 0.0;
        bool filterActive = false;
        bool driveActive = false;
        bool transientActive = false;
        // The band's effective edges and linear level-hold gain on its latest
        // sample; 0 Hz and a gain of 1 after a reset, a silent wet mix or a
        // switch into band, until the band next runs.
        double bandLowHz = 0.0, bandHighHz = 0.0;
        double levelHoldGain = 1.0;
        // A sweep's tail: its note, its amplitude before the duck, and the
        // duck's gain; 0 Hz, 0 and 1 while it is silent or reset.
        double tailHz = 0.0, tailAmplitude = 0.0, tailDuck = 1.0;
    };

    void prepare (double sampleRate);
    void reset() noexcept HBA_NONBLOCKING;
    void setParameters(const ImpactParameters&) noexcept HBA_NONBLOCKING;
    void startCut(const CutIdentity&) noexcept HBA_NONBLOCKING;
    void process(float& left, float& right) noexcept HBA_NONBLOCKING;

    const Diagnostics& diagnostics() const noexcept HBA_NONBLOCKING { return state; }

  private:
    using FilterState = hba::dsp::SvfState;
    struct DriveState
    {
        double previous = 0.0, previousPrimitive = 0.0;
        hba::dsp::DcBlocker dcBlocker;
        bool primed = false;
    };

    // A sweep's tail: one mono sine, struck by the cut after each roll at a
    // level measured from the roll, tuned to the cutoff's note, and ducked at
    // every cut. Plain values only, so ImpactEffects stays trivially copyable.
    struct Tail
    {
        // Over the current block: the low-pass's output before the makeup,
        // and the filter's input, the roll as cut.
        double rollEnergy = 0.0, rollInputEnergy = 0.0;
        std::uint64_t rollSamples = 0;
        bool rollEnding = false; // the current cut is a roll's last
        double amplitude = 0.0, peak = 0.0, attackStep = 0.0, decay = 1.0;
        std::uint32_t attackRemaining = 0;
        double hz = 0.0, phase = 0.0, increment = 0.0;
        double duck = 1.0, duckStep = 0.0;
        std::uint32_t duckRemaining = 0;
    };

    double nextEnvelope() noexcept HBA_NONBLOCKING;
    void adoptFilter() noexcept HBA_NONBLOCKING;
    void startTail(const CutIdentity&) noexcept HBA_NONBLOCKING;
    double nextTail() noexcept HBA_NONBLOCKING;
    void resetBand() noexcept HBA_NONBLOCKING;
    void processFilter(double& left, double& right, double envelope, double repeatProgress) noexcept HBA_NONBLOCKING;
    void processBand(double& left, double& right, double envelope, double repeatProgress,
                     double mix) noexcept HBA_NONBLOCKING;
    void processDrive(double& left, double& right, double envelope) noexcept HBA_NONBLOCKING;
    void processTransient(double& left, double& right) noexcept HBA_NONBLOCKING;
    void resetDrive() noexcept HBA_NONBLOCKING;

    // The filter runs parameters.filter. A band switched off, or a type change
    // into or out of a band, while it sounds holds it: it adopts the requested
    // one only once its wet has ramped out.
    ImpactParameters parameters;
    ImpactParameters::Filter requestedFilter;
    // While held, the next cut detaches the filter from the shared envelope:
    // it decays on at its held rate from where it was, and keeps its repeat.
    bool filterHeld = false, filterDetached = false;
    double filterEnvelope = 0.0, filterRepeatProgress = 0.0, heldDecayMultiplier = 0.0;
    Diagnostics state;
    double sampleRate = 48000.0;
    std::uint32_t rampSamples = 96;
    double decayMultiplier = 0.0;
    double adEnvelope = 0.0;
    std::uint64_t attackSamples = 0, attackPosition = 0;
    std::array<TargetRamp, 3> wet;
    std::array<FilterState, 2> filterState;
    // The band's high-pass runs on filterState and its low-pass on bandState.
    // Its edges (log2 Hz) and q glide toward targets latched by setParameters.
    std::array<FilterState, 2> bandState;
    double bandLowTarget = 0.0, bandHighTarget = 0.0;
    double bandLow = 0.0, bandHigh = 0.0, bandQ = 0.0;
    bool bandPrimed = false;
    double smoothingPole = 0.0;
    Tail tail;
    double tailRecoveryPole = 0.0;
    const detail::PinkPowerTable* bandPowerTable = nullptr;
    const detail::PinkPowerTable* sweepPowerTableData = nullptr;
    std::array<DriveState, 2> driveState;
    hba::dsp::DcBlocker driveDcBlocker; // prepared, at rest: what resetDrive() restores
    double fastEnvelope = 0.0, slowEnvelope = 0.0;
    double transientAttack = 0.0, transientRelease = 0.0;
    double transientSlowAttack = 0.0, transientSlowRelease = 0.0;
    hba::dsp::SvfCoefs sweepLowCoefs{};
    double cachedFilterCutoff = -1.0, cachedFilterQ = -1.0;
    hba::dsp::SvfCoefs cachedFilterCoefs{};
    double cachedBandLowHz = -1.0, cachedBandLowQ = -1.0;
    hba::dsp::SvfCoefs cachedBandLowCoefs{};
    double cachedBandHighHz = -1.0, cachedBandHighQ = -1.0;
    hba::dsp::SvfCoefs cachedBandHighCoefs{};
    double cachedMakeupLow = -1.0, cachedMakeupHigh = -1.0, cachedMakeupQ = -1.0, cachedMakeupHold = 1.0;
    bool cachedMakeupSweep = false;
    double cachedDriveDb = -1.0, cachedDriveGain = 1.0;
};

} // namespace livecut::engine
