// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tl/body.h"
#include "tl/modulation.h"
#include "tl/modulators.h"
#include "tl/params.h"
#include "tl/tape_hits.h"
#include "tl/tape_traces.h"
#include "tl/telemetry.h"
#include "tl/timeslip_math.h"
#include "tl/tone_filter.h"
#include "tl/tone_oversampler.h"
#include "tl/wet_tone.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/tilt.h>
#include <hba/dsp/transport_run.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace tl {

struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
    double blockSeconds = 0.0;
};

class Engine {
  public:
    Engine();

    void prepare(double sampleRate, int qualityFactor = 4);
    void reset() noexcept HBA_NONBLOCKING;
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { modCurves_ = curves; }
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { routes_ = routes; }
    void setSlots(const SlotBank& slots) noexcept HBA_NONBLOCKING { slots_ = slots; }
    const SlotBank& slots() const noexcept HBA_NONBLOCKING { return slots_; }

    // Live performance pad gesture (from editor mouse/touch); channel-independent from MIDI.
    void setStagePad(int slot, bool down) noexcept HBA_NONBLOCKING;

    // MIDI handlers (nonblocking, called at sample-accurate offsets inside renderMidiBlock).
    void noteOn(int note, int channel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int note, int channel = 1) noexcept HBA_NONBLOCKING;
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING;
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    int latencySamples() const noexcept HBA_NONBLOCKING { return latencySamples_; }
    int qualityFactor() const noexcept HBA_NONBLOCKING { return qualityFactor_; }
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft = nullptr, const float* scRight = nullptr) noexcept HBA_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING { return telemetry_; }

    static constexpr std::array<ParamId, 3> kTailParams{{
        ParamId::filterOn,
        ParamId::filterModel,
        ParamId::filterRes,
    }};

  private:
    struct RingBuffer {
        std::vector<float> data;
        int mask = 0;
        int writePos = 0;
        int written = 0;

        void prepare(int minSamples);
        void clear() noexcept HBA_NONBLOCKING;
        void push(float x) noexcept HBA_NONBLOCKING {
            data[static_cast<std::size_t>(writePos)] = x;
            writePos = (writePos + 1) & mask;
            if (written <= mask)
                ++written;
        }
        std::size_t indexAt(int delay) const noexcept HBA_NONBLOCKING {
            return static_cast<std::size_t>((writePos - 1 - delay) & mask);
        }
        float atOffset(int delay) const noexcept HBA_NONBLOCKING {
            return delay < written ? data[indexAt(delay)] : 0.0f;
        }
    };

    struct AirVoice {
        struct Grain {
            int delay = 0;
            int stride = 0;
        };
        Grain current{}, next{}, start{};
        hba::dsp::SvfState hp1{}, hp2{};
        double brake = 0.0;
        int step = -1;
    };
    struct GrainLock {
        int period = 0;
        int slice = 0;
        std::uint64_t searchAfter = 0;
    };
    struct AttackHead {
        double time = 0.0, pitch = 1.0, mix = 0.0;
        int age = 0;
        bool restarted = false;
    };
    struct HeadReader {
        AirVoice air{};
        GrainLock lock{};
        AttackHead attack{};
        hba::dsp::DcBlocker stopDc{};
        double stopBlend = 0.0;
        double smoothDelay = 0.0;
        double readDelay = 0.0;
        double travel = 1.0;
        double prevTarget = 0.0;
        double prevVel = 1.0;
        double scanSpeed = 0.0;
        double altDelay = 0.0;
        double altVel = 1.0;
        double xfadePos = 1.0; // 1.0 = steady on main head, <1.0 = fading from alt -> main
        double xfadeStep = 0.005;
        bool primed = false;

        double grainPhase = 0.0;
        double unisonPhase = 0.0;
        double coverage = 1.0;
        std::size_t activeGrains = 0;
        std::array<double, 8> grainDelay{};
        double shimmerDelay = 0.0;
        bool shimmerActive = false;

        void stopGrains() noexcept HBA_NONBLOCKING {
            activeGrains = 0;
            attack = {};
            lock = {};
            shimmerActive = false;
            grainPhase = 0.0;
            unisonPhase = 0.0;
        }

        // Smooth freeze crossfade for Freeze Grain mode
        hba::dsp::Ramp pitched{};
        double grainMix = 0.0;
        double freezeBlend = 0.0;
        double frozenAnchor = 0.0;

        void reset() noexcept HBA_NONBLOCKING;
    };

    double airSample(std::size_t band, std::size_t ch, bool linked, ReadMode mode, double pitchRatio, double smoothing,
                     double amount, const hba::dsp::Bw4Coefs& coefs) noexcept HBA_NONBLOCKING;

    struct StereoReads;
    float readSample(std::size_t band, std::size_t ch, StereoReads* paired, double delay,
                     double speed) const noexcept HBA_NONBLOCKING;
    double localPeriod(const RingBuffer& ring, const RingBuffer* stereo, int anchor, int first, int last,
                       double& worst) const noexcept HBA_NONBLOCKING;
    bool movingPeriod(const RingBuffer& ring, const RingBuffer* stereo, int base,
                      int stride) const noexcept HBA_NONBLOCKING;
    int periodMatch(const RingBuffer& ring, const RingBuffer* stereo, double desired, double reference, double headroom,
                    int local, int stride, GrainLock& lock) const noexcept HBA_NONBLOCKING;
    double alignGrain(const RingBuffer& ring, const RingBuffer* stereo, double desired, double reference,
                      double headroom, double length, GrainLock* lock) const noexcept HBA_NONBLOCKING;
    float processHead(std::size_t band, std::size_t ch, StereoReads* paired, double targetDelay, double targetVel,
                      double scanSpeed, ReadMode mode, double pitchRatio, double inertiaCoef, double declickSamples,
                      double grainSamples, double grainShimmer, double flutterSamples,
                      double jumpThreshold) noexcept HBA_NONBLOCKING;
    void updateSlotMachine(const Params& params, double ppq) noexcept HBA_NONBLOCKING;
    void processSlice(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                      const float* scLeft, const float* scRight, bool first) noexcept HBA_NONBLOCKING;

    double sampleRate_ = 48000.0;
    int qualityFactor_ = 4;
    int latencySamples_ = 0;
    int maxDelaySamples_ = 48000;
    int kernelHalf_ = 0;
    const float* kernel_ = nullptr;
    const float* slope_ = nullptr;
    std::atomic<double> tapeTailSeconds_{0.0};
    static_assert(std::atomic<double>::is_always_lock_free);

    static constexpr auto kSpliceFirst = static_cast<std::size_t>(ParamId::spliceAmount);
    static constexpr auto kSpliceCount = static_cast<std::size_t>(ParamId::padScan) + 1 - kSpliceFirst;
    std::array<hba::dsp::Ramp, kSpliceCount> spliceRamps_{};
    bool rampsPrimed_ = false;
    hba::dsp::Ramp shimmer_{};
    hba::dsp::Ramp inputGain_{}, mix_{}, outputGain_{}, drive_{}, tiltDb_{};
    hba::dsp::Ramp airReturn_{}, airEdge_{};
    int airHop_ = 288;
    double brake_ = 0.0;
    double freezeCoef_ = 0.0;
    double headSmoothing_ = 0.0;
    hba::dsp::Ramp splitMix_{}, monoMix_{};

    // Full-band history stays separate from Mid across host automation.
    static constexpr int full = kBandCount;
    static constexpr int tapes = full + 1;
    std::array<std::array<RingBuffer, 2>, tapes> rings_{};
    std::array<std::array<HeadReader, 2>, tapes> heads_{};
    std::array<hba::dsp::ThreeBandSplit, 2> split_{};
    std::array<hba::dsp::Lr4Split, 2> subSplit_{};
    std::array<hba::dsp::Lr4Allpass, 2> dryApLo_{};
    std::array<hba::dsp::Lr4Allpass, 2> dryApHi_{};
    std::array<std::array<double, 2>, tapes> gateSmoothState_{};

    // Post-warp filter, drive, tilt, dry alignment, limiter
    std::array<ToneOversampler, 2> os_{};
    std::array<hba::dsp::Adaa2<hba::dsp::TanhShaper>, 2> adaa_{};
    ToneFilter filter_{};
    std::array<hba::dsp::TiltState, 2> tilt_{};
    Body body_{};
    std::array<hba::dsp::DelayLine<double>, 2> dryAlign_{};
    hba::dsp::Limiter limiter_{};

    // Onset detector for Transient Keep
    TapeHits hits_;
    TapeTraces traces_;
    double hitRemaining_ = 0.0;
    std::array<int, 16> matchTaps_{};
    double onsetFast_ = 0.0;
    double onsetSlow_ = 0.0;
    double onsetHold_ = 0.0;

    // Envelope follower (and prior-block modulated envelope parameters)
    double envFollower_ = 0.0;
    bool envModPrimed_ = false;
    double lastEnvSensDb_ = 6.0;
    double lastEnvAttackMs_ = 12.0;
    double lastEnvReleaseMs_ = 200.0;

    // Flutter LFO phases
    double wowPhase_ = 0.0;
    double flutterPhase_ = 0.0;

    // Playable 12-slot state machine
    SlotBank slots_ = defaultSlotBank();
    PlayMode lastPlayMode_ = PlayMode::always;
    int activeSlot_ = 0;
    int queuedSlot_ = -1;
    bool slotPrimed_ = false;
    double quantRemainingQ_ = 0.0;
    double quantTotalQ_ = 0.0;
    bool slotEngaged_ = true;
    bool queuedEngage_ = true;
    bool queuedShot_ = false;
    bool quantPending_ = false;
    bool oneShotActive_ = false;
    double oneShotRemainingQ_ = 0.0;
    double engageGain_ = 1.0;
    int lastParamSlot_ = 0;
    int stagePadSlot_ = -1;
    bool stagePadDown_ = false;
    int stagePadEdgeSlot_ = -1;
    bool stagePadEdge_ = false;
    int midiPadSlot_ = -1;
    bool midiPadDown_ = false;
    int midiPadEdgeSlot_ = -1;
    bool midiPadEdge_ = false;

    // Synthetic free-running PPQ fallback when host transport is stopped
    double freePpq_ = 0.0;
    double lastVelocity_ = 1.0;
    double smoothVelocity_ = 1.0;
    int lastWaveBin_ = -1;

    // MIDI & modulation state
    hba::dsp::HeldKeys heldKeys_{};
    hba::dsp::HeldKeys heldMidiPads_{};
    double keyValue_ = 0.0;
    double keyTarget_ = 0.0;
    double bendSemitones_ = 0.0;
    double modWheel_ = 0.0;
    double timbre_ = 0.5;
    double aftertouch_ = 0.0;
    double notePpq_ = 0.0;
    double noteSec_ = 0.0;
    double freeSec_ = 0.0;
    double releasePpq_ = -1.0;
    std::uint32_t noteSeed_ = 0;
    ModCurves modCurves_ = defaultModCurves();
    ModRoutes routes_ = defaultRoutes();
    hba::core::ModPlayback<Motion> modPlayback_{};

    int trailStep_ = 1500, trailSamples_ = 0;
    TelemetrySnapshot telemetry_{};
};

} // namespace tl
