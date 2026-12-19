// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The two time-domain colour engines, as objects the engine runs and the truth tests measure: the Lattice (a bank of
// TPT band-pass modes at the chord's partials, pv/resonator.h buildModes) and the Comb (a waveguide comb per chord
// note, pv/resonator.h buildCombs). Both take a mono excitation and play stereo; both are zero latency.
#pragma once

#include "pv/resonator.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/nonblocking.h>

#include <array>
#include <memory>

namespace pv {

class ModalBank {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING;
    void reset() noexcept HBA_NONBLOCKING;
    // The modes for the next `rampSamples` samples: their tuning and damping now, their gains ramping from where
    // they are to the table's (times `tame`, each mode's own tame gain) over the period, so nothing clicks.
    void setModes(const ModeTable& table, const std::array<double, kMaxModes>& tame,
                  int rampSamples) noexcept HBA_NONBLOCKING;
    void setModes(const ModeTable& table, int rampSamples) noexcept HBA_NONBLOCKING;
    void process(double x, double& left, double& right) noexcept HBA_NONBLOCKING;
    // Each mode's output power (a ~20 ms average): what the tame weighs.
    double power(int mode) const noexcept HBA_NONBLOCKING { return power_[static_cast<std::size_t>(mode)]; }
    int count() const noexcept HBA_NONBLOCKING { return count_; }

  private:
    // Each mode plays k s/(s^2+ks+1): its input scaled by in_ = k/kOut, its band-pass state by kOut_. Unfrozen the
    // two are k and 1; Freeze lowers k (the damping) but not kOut, so the ring it holds keeps the level it had.
    std::array<double, kMaxModes> a1_{}, a2_{}, a3_{}, in_{}, kOut_{};
    std::array<double, kMaxModes> ic1_{}, ic2_{};
    std::array<double, kMaxModes> gainL_{}, gainR_{}, stepL_{}, stepR_{}, targetL_{}, targetR_{};
    std::array<double, kMaxModes> power_{};
    int count_ = 0;
    int ramp_ = 0;
    double powerCoef_ = 0.001;
};

class CombBank {
  public:
    static constexpr int kBufSize = 8192;
    static constexpr int kBufMask = kBufSize - 1;

    CombBank();
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING;
    void reset() noexcept HBA_NONBLOCKING;
    // The voices for the next `rampSamples` samples: delay, feedback and gains ramp to the table's, the filters and
    // the drive (pv/resonator.h combDriveGain) step.
    void set(const CombTable& table, double driveGain, int rampSamples) noexcept HBA_NONBLOCKING;
    void process(double x, double& left, double& right) noexcept HBA_NONBLOCKING;

  private:
    struct Voice {
        std::array<float, kBufSize> buf{};
        int write = 0;
        double lp = 0.0;
        hba::dsp::BiquadState hp{};
        double delay = 240.0, delayStep = 0.0;
        double feedback = 0.0, feedbackStep = 0.0;
        double lpCoef = 0.5;
        hba::dsp::BiquadCoefs highPass{};
        double gainL = 0.0, gainR = 0.0, stepL = 0.0, stepR = 0.0;
        bool primed = false;
        bool clean = true; // the loop holds only zeros (nothing written since it was cleared)
    };
    std::unique_ptr<std::array<Voice, kMaxVoices>> voices_;
    int count_ = 0;
    int ramp_ = 0;
    double drive_ = 1.0;
    double sampleRate_ = 48000.0;
};

} // namespace pv
