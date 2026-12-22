// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBA-2X9's amp and filter envelopes: the studio's ADSR (hba/dsp/adsr.h) on HBA-2X9's time law. Each stage is the
// one-pole curve vl/envelope.h describes, so attack peaks at its time and decay and release are 60 dB along at
// theirs; tests/engine holds this class to them.
#pragma once

#include "vl/envelope.h"

#include <hba/dsp/adsr.h>
#include <hba/dsp/nonblocking.h>

#include <cmath>

namespace vl::detail {

// -100 dB down its release a voice is free.
inline constexpr double kVoiceFreeLevel = 1.0e-5;

class AdsrEnvelope : public hba::dsp::Adsr {
  public:
    AdsrEnvelope() noexcept
        : Adsr({.attackAim = kEnvAttackAim, .snapToSustain = false, .freeLevel = kVoiceFreeLevel}) {}

    // Only the running stage's rate is worked out, and only when its time or the step changes: a matrix route can
    // move every time on every sample.
    double process(double dt, double attackSec, double decaySec, double sustainLvl,
                   double releaseSec) noexcept HBA_NONBLOCKING {
        hba::dsp::AdsrRates rates{};
        switch (stage()) {
        case Stage::idle:
            break;
        case Stage::attack:
            rates.attack = stageCoef(EnvStage::attack, dt, attackSec, attackSec_, attackCoef_, attackValid_);
            break;
        case Stage::decay:
            rates.decay = stageCoef(EnvStage::decay, dt, decaySec, decaySec_, decayCoef_, decayValid_);
            break;
        case Stage::sustain:
            // Follows a moving sustain level smoothly.
            syncDt(dt);
            rates.follow = sustainCoef_;
            break;
        case Stage::release:
            rates.release = stageCoef(EnvStage::release, dt, releaseSec, releaseSec_, releaseCoef_, releaseValid_);
            break;
        }
        return tick(rates, sustainLvl);
    }

  private:
    void syncDt(double dt) noexcept HBA_NONBLOCKING {
        if (dt != cachedDt_) {
            cachedDt_ = dt;
            attackValid_ = false;
            decayValid_ = false;
            releaseValid_ = false;
            sustainCoef_ = 1.0 - std::exp(-dt / 0.015);
        }
    }

    double stageCoef(EnvStage stage, double dt, double sec, double& cachedSec, double& cachedCoef,
                     bool& valid) noexcept HBA_NONBLOCKING {
        syncDt(dt);
        if (!valid || sec != cachedSec) {
            cachedSec = sec;
            cachedCoef = 1.0 - std::exp(-dt / envTimeConstant(stage, sec));
            valid = true;
        }
        return cachedCoef;
    }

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
