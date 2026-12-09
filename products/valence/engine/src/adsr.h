// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence's amp and filter envelopes: exponential, analog-style ADSR (click-free, nonblocking). Each stage
// is the one-pole curve vl/envelope.h describes, so attack peaks at its time and decay and release are 60 dB
// along at theirs; tests/engine holds this class to them.
#pragma once

#include "vl/envelope.h"
#include "vl/nonblocking.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vl::detail {

// -100 dB down its release a voice is free.
inline constexpr double kVoiceFreeLevel = 1.0e-5;

class AdsrEnvelope {
  public:
    enum class Stage : std::uint8_t { idle, attack, decay, sustain, release };

    void reset() noexcept VL_NONBLOCKING {
        stage_ = Stage::idle;
        level_ = 0.0;
    }

    void trigger() noexcept VL_NONBLOCKING { stage_ = Stage::attack; }

    void release() noexcept VL_NONBLOCKING {
        if (stage_ != Stage::idle)
            stage_ = Stage::release;
    }

    bool active() const noexcept VL_NONBLOCKING { return stage_ != Stage::idle; }
    bool releasing() const noexcept VL_NONBLOCKING { return stage_ == Stage::release; }
    Stage stage() const noexcept VL_NONBLOCKING { return stage_; }
    double level() const noexcept VL_NONBLOCKING { return level_; }

    double process(double dt, double attackSec, double decaySec, double sustainLvl,
                   double releaseSec) noexcept VL_NONBLOCKING {
        const double sus = std::clamp(sustainLvl, 0.0, 1.0);

        switch (stage_) {
        case Stage::idle:
            level_ = 0.0;
            return 0.0;

        case Stage::attack: {
            const double coef = stageCoef(EnvStage::attack, dt, attackSec, attackSec_, attackCoef_, attackValid_);
            level_ += coef * (kEnvAttackAim - level_);
            if (level_ >= 1.0) {
                level_ = 1.0;
                stage_ = Stage::decay;
            }
            return level_;
        }

        case Stage::decay: {
            const double coef = stageCoef(EnvStage::decay, dt, decaySec, decaySec_, decayCoef_, decayValid_);
            level_ += coef * (sus - level_);
            if (std::abs(level_ - sus) < 1.0e-4) // -80 dB from it: the sustain stage closes the rest smoothly
                stage_ = Stage::sustain;
            return level_;
        }

        case Stage::sustain: {
            // Follows a moving sustain level smoothly.
            syncDt(dt);
            level_ += sustainCoef_ * (sus - level_);
            return level_;
        }

        case Stage::release: {
            const double coef = stageCoef(EnvStage::release, dt, releaseSec, releaseSec_, releaseCoef_, releaseValid_);
            level_ += coef * (0.0 - level_);
            if (level_ < kVoiceFreeLevel) {
                level_ = 0.0;
                stage_ = Stage::idle;
            }
            return level_;
        }
        }
        return 0.0;
    }

  private:
    void syncDt(double dt) noexcept VL_NONBLOCKING {
        if (dt != cachedDt_) {
            cachedDt_ = dt;
            attackValid_ = false;
            decayValid_ = false;
            releaseValid_ = false;
            sustainCoef_ = 1.0 - std::exp(-dt / 0.015);
        }
    }

    double stageCoef(EnvStage stage, double dt, double sec, double& cachedSec, double& cachedCoef,
                     bool& valid) noexcept VL_NONBLOCKING {
        syncDt(dt);
        if (!valid || sec != cachedSec) {
            cachedSec = sec;
            cachedCoef = 1.0 - std::exp(-dt / envTimeConstant(stage, sec));
            valid = true;
        }
        return cachedCoef;
    }

    Stage stage_ = Stage::idle;
    double level_ = 0.0;
    double cachedDt_ = 0.0;
    double sustainCoef_ = 0.0;
    double attackSec_ = 0.0, attackCoef_ = 0.0;
    double decaySec_ = 0.0, decayCoef_ = 0.0;
    double releaseSec_ = 0.0, releaseCoef_ = 0.0;
    bool attackValid_ = false;
    bool decayValid_ = false;
    bool releaseValid_ = false;
};

} // namespace vl::detail
