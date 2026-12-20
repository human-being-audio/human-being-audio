// SPDX-License-Identifier: GPL-3.0-or-later
// The studio's analog-style ADSR. Every stage is one step of a one-pole (RC) curve toward its own target, so a
// retrigger rises from wherever the note is and a release falls from wherever it was. Each product keeps its own time
// law (the per-sample rates its controls give) and its own AdsrShape; the stages and their arithmetic are these.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hba::dsp {

// Each stage's share of the distance to its target per sample: 1 - e^(-1 / time constant in samples).
struct AdsrRates {
    double attack = 1.0;
    double decay = 1.0;
    double follow = 1.0; // how fast the sustain stage follows a moving sustain level
    double release = 1.0;
};

struct AdsrShape {
    // The attack aims past full and stops at full: the further past, the straighter the rise.
    double attackAim = 1.2;
    // Snapping lands the decay on the sustain level once it is within Adsr::kSettle of it; otherwise the sustain
    // stage closes the rest at the follow rate.
    bool snapToSustain = false;
    // Below this the release is silent and the envelope frees itself.
    double freeLevel = 1.0e-5;
};

// A fast lift shortens the tail without changing its starting level. A zero-velocity
// note-off (including note-on with zero velocity) keeps the programmed release.
inline double liftRate(float velocity) noexcept HBA_NONBLOCKING {
    const double v = std::isfinite(velocity) ? std::clamp(static_cast<double>(velocity), 0.0, 1.0) : 0.0;
    return 1.0 + 3.0 * v * v;
}

class Adsr {
  public:
    enum class Stage : std::uint8_t { idle, attack, decay, sustain, release };

    // Within this of the sustain level (-80 dB) the decay hands over to the sustain stage.
    static constexpr double kSettle = 1.0e-4;

    constexpr explicit Adsr(AdsrShape shape = {}) noexcept : shape_(shape) {}

    void reset() noexcept HBA_NONBLOCKING {
        stage_ = Stage::idle;
        lift_ = 1.0;
        level_ = 0.0;
    }

    // The attack starts from the current level, so a retrigger never clicks.
    void trigger() noexcept HBA_NONBLOCKING {
        lift_ = 1.0;
        stage_ = Stage::attack;
    }

    void setReleaseVelocity(float velocity) noexcept HBA_NONBLOCKING { lift_ = liftRate(velocity); }

    void release() noexcept HBA_NONBLOCKING {
        if (stage_ != Stage::idle)
            stage_ = Stage::release;
    }

    bool active() const noexcept HBA_NONBLOCKING { return stage_ != Stage::idle; }
    bool releasing() const noexcept HBA_NONBLOCKING { return stage_ == Stage::release; }
    Stage stage() const noexcept HBA_NONBLOCKING { return stage_; }
    double level() const noexcept HBA_NONBLOCKING { return level_; }

    // One sample on. `sustain` is the level a held note settles at, held to 0..1.
    double tick(const AdsrRates& rates, double sustain) noexcept HBA_NONBLOCKING {
        const double s = std::clamp(sustain, 0.0, 1.0);
        switch (stage_) {
        case Stage::idle:
            level_ = 0.0;
            return 0.0;
        case Stage::attack:
            level_ += rates.attack * (shape_.attackAim - level_);
            if (level_ >= 1.0) {
                level_ = 1.0;
                stage_ = Stage::decay;
            }
            return level_;
        case Stage::decay:
            level_ += rates.decay * (s - level_);
            if (std::abs(level_ - s) < kSettle) {
                if (shape_.snapToSustain)
                    level_ = s;
                stage_ = Stage::sustain;
            }
            return level_;
        case Stage::sustain:
            level_ += rates.follow * (s - level_);
            return level_;
        case Stage::release:
            level_ += std::min(1.0, rates.release * lift_) * (0.0 - level_);
            if (level_ < shape_.freeLevel) {
                level_ = 0.0;
                stage_ = Stage::idle;
            }
            return level_;
        }
        return 0.0;
    }

  private:
    AdsrShape shape_;
    Stage stage_ = Stage::idle;
    double level_ = 0.0;
    double lift_ = 1.0;
};

} // namespace hba::dsp
