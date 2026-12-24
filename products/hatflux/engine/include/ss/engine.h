// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hatflux real-time synthesis engine: 6-osc analog metallic matrix, bronze cymbal plate,
// PhISEM granular shaker, stick/air/crunch/overhead room, and 4-lane polymetric micro-groove top-loop engine.
#pragma once

#include "ss/dsp_law.h"
#include "ss/groove.h"
#include "ss/modulation.h"
#include "ss/params.h"
#include "ss/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <cstdint>
#include <memory>

namespace ss {

struct Transport {
    double bpm = 128.0;
    double ppq = 0.0;
    bool playing = false;
    // Where the host goes back from, `loopEnd`, and to, in quarters. Equal, the song stops there; both zero, neither.
    double loopStart = 0.0;
    double loopEnd = 0.0;

    // The song position `quarters` later, round the loop where that reaches its end.
    double ppqAfter(double quarters) const noexcept HBA_NONBLOCKING {
        constexpr double kRounding = 1.0e-9; // under a thousandth of a sample
        const double at = ppq + quarters;
        return loopStart < loopEnd && ppq < loopEnd && at >= loopEnd - kRounding ? at - (loopEnd - loopStart) : at;
    }
};

struct Expression {
    float pitchBend = 0.0f;  // -1..1
    float modWheel = 0.0f;   // 0..1
    float footPedal = -1.0f; // <0 means unused (follow parameter); 0..1 overrides/adds to physical Clutch Open!
    float aftertouch = 0.0f; // 0..1
};

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlockSize);
    void reset() noexcept HBA_NONBLOCKING;

    void syncParams(const Params& params) noexcept HBA_NONBLOCKING;
    // Where the mod wheel already is when a hit strikes ahead of the first block, whose Expression has it from then on.
    void setModWheel(float position) noexcept HBA_NONBLOCKING;
    void setModRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    void setGroove(const GroovePattern& groove) noexcept HBA_NONBLOCKING;

    // Channel 1 plays the kit or starts the loop. Members 2..16 play live over the loop.
    void noteOn(int midiNote, float velocity, int channel = 1) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote, int channel = 1, float lift = 0.f) noexcept HBA_NONBLOCKING;
    void allNotesOff(int member = 0) noexcept HBA_NONBLOCKING;
    void setSustain(bool down, int member = 0) noexcept HBA_NONBLOCKING;
    void resetControllers(int member = 0) noexcept HBA_NONBLOCKING;
    void setNotePressure(int channel, int midiNote, float pressure) noexcept HBA_NONBLOCKING;
    void setChannelFoot(int channel, float open) noexcept HBA_NONBLOCKING;

    void setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING;
    void setChannelPressure(int channel, float pressure) noexcept HBA_NONBLOCKING;
    void setChannelSlide(int channel, float slide) noexcept HBA_NONBLOCKING;

    // Direct stage/pad manual audition hit (lane 0=HAT, 1=SHK, 2=CYM, 3=MET; openOverride < 0 uses param).
    void triggerHit(int lane, float velocity = 0.92f, float openOverride = -1.0f) noexcept HBA_NONBLOCKING;
    // Pedal chick choke strike directly from Clutch Chamber card.
    void triggerPedalChick(float velocity = 0.88f) noexcept HBA_NONBLOCKING;
    // Touch Play surface audition while dragging on the 3D Cymbal Disc.
    void setTouchPlayState(bool active, float strikePos, float clutchOpen) noexcept HBA_NONBLOCKING;

    void setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING;

    void process(const Params& params, const Transport& transport, const Expression& expr, float* outL, float* outR,
                 int numSamples) noexcept HBA_NONBLOCKING;

    const Telemetry& telemetry() const noexcept HBA_NONBLOCKING;
    double tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING;
    double tailSeconds(const Params& params) const noexcept HBA_NONBLOCKING { return tailSeconds(params, {}); }

    static constexpr int latencyForOversampling(int factor) noexcept HBA_NONBLOCKING { return factor > 1 ? 2 : 0; }

    // Deterministic probe entry points for <= 0.05 dB empirical TruthTests!
    static void measureMetalBpBlock(double cutoffHz, double q, double sampleRate, const double* in, double* out,
                                    int numSamples) noexcept;
    static void measureMasterToneBlock(double hpCutoffHz, double hpRes01, double tilt, double sampleRate,
                                       const double* in, double* out, int numSamples) noexcept;
    static void measureConsoleDriveBlock(double drive01, const double* in, double* out, int numSamples) noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ss
