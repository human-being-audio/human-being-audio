// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pv/banks.h"

#include <hba/dsp/control.h>
#include <hba/dsp/limiter.h>

#include <algorithm>
#include <cmath>

namespace pv {

void ModalBank::prepare(double sampleRate) noexcept HBA_NONBLOCKING {
    powerCoef_ = hba::dsp::onePoleCoef(0.02, 1.0 / std::max(sampleRate, 8000.0));
    reset();
}

void ModalBank::reset() noexcept HBA_NONBLOCKING {
    for (auto& x : ic1_)
        x = 0.0;
    for (auto& x : ic2_)
        x = 0.0;
    for (auto& x : gainL_)
        x = 0.0;
    for (auto& x : gainR_)
        x = 0.0;
    for (auto& x : stepL_)
        x = 0.0;
    for (auto& x : stepR_)
        x = 0.0;
    for (auto& x : power_)
        x = 0.0;
    count_ = 0;
    ramp_ = 0;
}

void ModalBank::setModes(const ModeTable& table, int rampSamples) noexcept HBA_NONBLOCKING {
    std::array<double, kMaxModes> unity{};
    for (auto& x : unity)
        x = 1.0;
    setModes(table, unity, rampSamples);
}

void ModalBank::setModes(const ModeTable& table, const std::array<double, kMaxModes>& tame,
                         int rampSamples) noexcept HBA_NONBLOCKING {
    const int next = std::clamp(table.count, 0, kMaxModes);
    // Modes the new table no longer holds ring down to silence over the ramp.
    const int span = std::max(count_, next);
    const int ramp = std::max(1, rampSamples);
    const double inv = 1.0 / static_cast<double>(ramp);
    for (int i = 0; i < span; ++i) {
        const auto u = static_cast<std::size_t>(i);
        double targetL = 0.0, targetR = 0.0;
        if (i < next) {
            const Mode& m = table.mode[u];
            targetL = m.gainL * tame[u];
            targetR = m.gainR * tame[u];
            const double g = m.g, k = m.k;
            a1_[u] = 1.0 / (1.0 + g * (g + k));
            a2_[u] = g * a1_[u];
            a3_[u] = g * a2_[u];
            kOut_[u] = std::max(m.kOut, 1.0e-12);
            in_[u] = k / kOut_[u];
        }
        // A mode silent before and after holds no state (so it does not ring back in stale).
        if (targetL == 0.0 && targetR == 0.0 && gainL_[u] == 0.0 && gainR_[u] == 0.0) {
            ic1_[u] = ic2_[u] = 0.0;
            power_[u] = 0.0;
        }
        targetL_[u] = targetL;
        targetR_[u] = targetR;
        stepL_[u] = (targetL - gainL_[u]) * inv;
        stepR_[u] = (targetR - gainR_[u]) * inv;
    }
    count_ = span;
    ramp_ = ramp;
}

void ModalBank::process(double x, double& left, double& right) noexcept HBA_NONBLOCKING {
    double l = 0.0, r = 0.0;
    const bool ramping = ramp_ > 0;
    for (int i = 0; i < count_; ++i) {
        const auto u = static_cast<std::size_t>(i);
        const double v3 = in_[u] * x - ic2_[u];
        const double v1 = a1_[u] * ic1_[u] + a2_[u] * v3;
        const double v2 = ic2_[u] + a2_[u] * ic1_[u] + a3_[u] * v3;
        ic1_[u] = 2.0 * v1 - ic1_[u];
        ic2_[u] = 2.0 * v2 - ic2_[u];
        const double bp = kOut_[u] * v1;
        if (ramping) {
            gainL_[u] += stepL_[u];
            gainR_[u] += stepR_[u];
        }
        l += bp * gainL_[u];
        r += bp * gainR_[u];
        power_[u] += powerCoef_ * (bp * bp - power_[u]);
    }
    if (ramping && --ramp_ == 0) {
        // Land exactly on the targets (no drift from adding steps).
        for (int i = 0; i < count_; ++i) {
            const auto u = static_cast<std::size_t>(i);
            gainL_[u] = targetL_[u];
            gainR_[u] = targetR_[u];
            stepL_[u] = stepR_[u] = 0.0;
        }
        // Modes past the last one sounding are silent now: stop running them.
        while (count_ > 0 && gainL_[static_cast<std::size_t>(count_ - 1)] == 0.0 &&
               gainR_[static_cast<std::size_t>(count_ - 1)] == 0.0) {
            const auto u = static_cast<std::size_t>(count_ - 1);
            ic1_[u] = ic2_[u] = 0.0;
            power_[u] = 0.0;
            --count_;
        }
    }
    left = l;
    right = r;
}

CombBank::CombBank() : voices_(std::make_unique<std::array<Voice, kMaxVoices>>()) {}

void CombBank::prepare(double sampleRate) noexcept HBA_NONBLOCKING {
    sampleRate_ = std::max(sampleRate, 8000.0);
    reset();
}

void CombBank::reset() noexcept HBA_NONBLOCKING {
    for (auto& v : *voices_) {
        for (auto& x : v.buf)
            x = 0.0f;
        v.clean = true;
        v.write = 0;
        v.lp = 0.0;
        v.hp.reset();
        v.gainL = v.gainR = v.stepL = v.stepR = 0.0;
        v.delayStep = v.feedbackStep = 0.0;
        v.primed = false;
    }
    count_ = 0;
    ramp_ = 0;
}

void CombBank::set(const CombTable& table, double driveGain, int rampSamples) noexcept HBA_NONBLOCKING {
    const int next = std::clamp(table.count, 0, kMaxVoices);
    const int span = std::max(count_, next);
    const int ramp = std::max(1, rampSamples);
    const double inv = 1.0 / static_cast<double>(ramp);
    for (int i = 0; i < span; ++i) {
        auto& v = (*voices_)[static_cast<std::size_t>(i)];
        double targetL = 0.0, targetR = 0.0;
        if (i < next) {
            const auto& c = table.voice[static_cast<std::size_t>(i)];
            targetL = c.gainL;
            targetR = c.gainR;
            const bool fresh = !v.primed || (v.gainL == 0.0 && v.gainR == 0.0);
            if (fresh) { // a voice starting from silence takes its tuning at once, from an empty loop
                if (!v.clean)
                    for (auto& x : v.buf)
                        x = 0.0f;
                v.clean = true;
                v.lp = 0.0;
                v.hp.reset();
                v.delay = c.loop.delay;
                v.feedback = c.loop.feedback;
                v.delayStep = v.feedbackStep = 0.0;
                v.primed = true;
            } else {
                // The filters step to the new loop's at once, so a ramp down from a feedback above the new loop's
                // would carry the loop's gain past one: it starts no higher than where it is going.
                v.feedback = std::min(v.feedback, c.loop.feedback);
                v.delayStep = (c.loop.delay - v.delay) * inv;
                v.feedbackStep = (c.loop.feedback - v.feedback) * inv;
            }
            v.lpCoef = c.loop.lpCoef;
            v.highPass = c.loop.highPass;
        } else {
            v.delayStep = 0.0;
            v.feedbackStep = 0.0;
        }
        v.stepL = (targetL - v.gainL) * inv;
        v.stepR = (targetR - v.gainR) * inv;
    }
    count_ = span;
    ramp_ = ramp;
    drive_ = std::max(1.0, driveGain);
}

void CombBank::process(double x, double& left, double& right) noexcept HBA_NONBLOCKING {
    double l = 0.0, r = 0.0;
    const bool ramping = ramp_ > 0;
    const double g = drive_;
    const double invG = 1.0 / g;
    for (int i = 0; i < count_; ++i) {
        auto& v = (*voices_)[static_cast<std::size_t>(i)];
        if (ramping) {
            v.delay += v.delayStep;
            v.feedback += v.feedbackStep;
            v.gainL += v.stepL;
            v.gainR += v.stepR;
        }
        if (v.gainL == 0.0 && v.gainR == 0.0 && v.stepL == 0.0 && v.stepR == 0.0)
            continue;
        // Read the delay `delay` samples back, linearly interpolated: (1 - d) u[t - m] + d u[t - m - 1].
        const double readPos = static_cast<double>(v.write) - v.delay;
        const double floorPos = std::floor(readPos);
        const double frac = readPos - floorPos;
        const int i0 = static_cast<int>(floorPos) & kBufMask;
        const int i1 = (i0 + 1) & kBufMask;
        const double tap = static_cast<double>(v.buf[static_cast<std::size_t>(i0)]) * (1.0 - frac) +
                           static_cast<double>(v.buf[static_cast<std::size_t>(i1)]) * frac;
        v.lp += v.lpCoef * (tap - v.lp);
        const double y = v.hp.process(v.highPass, v.lp);
        const double u = x + v.feedback * y;
        const double w = hba::dsp::softClip(u * g, kCombClipKnee, kCombClipBound) * invG;
        v.buf[static_cast<std::size_t>(v.write)] = static_cast<float>(w);
        v.clean = false;
        v.write = (v.write + 1) & kBufMask;
        l += y * v.gainL;
        r += y * v.gainR;
    }
    if (ramping)
        --ramp_;
    left = l;
    right = r;
}

} // namespace pv
