// SPDX-License-Identifier: AGPL-3.0-or-later
// Lock-free rolling stereo capture ring with dual-RMS transient onset latch, Freeze snapshot,
// and cubic Catmull-Rom Hermite sub-sample reader. Zero audio-thread allocation.
#pragma once

#include "rc/nonblocking.h"
#include "rc/telemetry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rc {

class CaptureRing {
  public:
    static constexpr double kRingSeconds = 2.0;
    static constexpr double kHitSeconds = 0.26;

    void prepare(double sampleRate) {
        sampleRate_ = std::max(sampleRate, 8000.0);
        const int wantRing = std::max(4096, static_cast<int>(std::llround(kRingSeconds * sampleRate_)));
        int pow2 = 1;
        while (pow2 < wantRing)
            pow2 <<= 1;
        ringSize_ = pow2;
        ringMask_ = pow2 - 1;
        hitLen_ = std::max(256, static_cast<int>(std::llround(kHitSeconds * sampleRate_)));

        ringL_.assign(static_cast<std::size_t>(ringSize_), 0.0f);
        ringR_.assign(static_cast<std::size_t>(ringSize_), 0.0f);
        latchedL_.assign(static_cast<std::size_t>(hitLen_), 0.0f);
        latchedR_.assign(static_cast<std::size_t>(hitLen_), 0.0f);

        fastAlpha_ = 1.0 - std::exp(-1.0 / (0.0018 * sampleRate_));
        slowAlpha_ = 1.0 - std::exp(-1.0 / (0.040 * sampleRate_));
        activityAlpha_ = 1.0 - std::exp(-1.0 / (0.35 * sampleRate_));
        refractorySamples_ = std::max(64, static_cast<int>(0.065 * sampleRate_));
        preRollSamples_ = std::max(16, static_cast<int>(0.002 * sampleRate_));
        reset();
    }

    void reset() noexcept RC_NONBLOCKING {
        std::fill(ringL_.begin(), ringL_.end(), 0.0f);
        std::fill(ringR_.begin(), ringR_.end(), 0.0f);
        std::fill(latchedL_.begin(), latchedL_.end(), 0.0f);
        std::fill(latchedR_.begin(), latchedR_.end(), 0.0f);
        wave_.fill(0.0f);
        writePos_ = 0;
        lastOnsetWritePos_ = -1;
        captureActive_ = false;
        captureWriteIdx_ = 0;
        hasLiveSignal_ = false;
        hasLatchedHit_ = false;
        frozen_ = false;
        fastPow_ = 0.0;
        slowPow_ = 0.0;
        activityPow_ = 0.0;
        refractory_ = 0;
        latchedRms_ = 0.20;
    }

    // Ingest one stereo sample from the live input; returns true on a sharp onset crossing audioThreshDb.
    bool push(float l, float r, double audioThreshLin, bool freeze) noexcept RC_NONBLOCKING {
        if (ringSize_ <= 0)
            return false;

        const int w = writePos_ & ringMask_;
        ringL_[static_cast<std::size_t>(w)] = l;
        ringR_[static_cast<std::size_t>(w)] = r;
        ++writePos_;

        if (freeze && !frozen_ && hasLiveSignal_) {
            if (!hasLatchedHit_)
                latchCurrent();
            frozen_ = true;
            captureActive_ = false;
        } else if (!freeze && frozen_) {
            frozen_ = false;
        }

        // Continue filling the latched hit buffer after an onset until the full transient body (260 ms) is captured.
        if (captureActive_ && !frozen_) {
            if (captureWriteIdx_ < hitLen_) {
                latchedL_[static_cast<std::size_t>(captureWriteIdx_)] = l;
                latchedR_[static_cast<std::size_t>(captureWriteIdx_)] = r;
                ++captureWriteIdx_;
                if (captureWriteIdx_ == hitLen_) {
                    captureActive_ = false;
                    finaliseLatchedMetadata();
                }
            } else {
                captureActive_ = false;
            }
        }

        const double pow = 0.5 * (static_cast<double>(l) * l + static_cast<double>(r) * r);
        fastPow_ += fastAlpha_ * (pow - fastPow_);
        slowPow_ += slowAlpha_ * (pow - slowPow_);
        activityPow_ += activityAlpha_ * (pow - activityPow_);

        const double fastRms = std::sqrt(std::max(fastPow_, 0.0));
        const double slowRms = std::sqrt(std::max(slowPow_, 1.0e-12));
        const double actRms = std::sqrt(std::max(activityPow_, 0.0));
        if (actRms > 0.002) // > -54 dBFS
            hasLiveSignal_ = true;

        bool audioTrigger = false;
        if (refractory_ > 0) {
            --refractory_;
        } else if (fastRms > 0.008 && fastRms > slowRms * 2.15) {
            lastOnsetWritePos_ = std::max(0, writePos_ - preRollSamples_);
            refractory_ = refractorySamples_;
            if (fastRms >= audioThreshLin)
                audioTrigger = true;
            if (!frozen_)
                beginStreamingCapture(lastOnsetWritePos_);
        }

        return audioTrigger;
    }

    // Snapshots the most recent crisp onset (or recent audio window if continuous pad/synth) into latched buffer.
    void latchCurrent() noexcept RC_NONBLOCKING {
        if (frozen_ && hasLatchedHit_)
            return;
        if (writePos_ < 64)
            return;
        int start = writePos_ - std::min(writePos_, hitLen_);
        if (lastOnsetWritePos_ >= 0) {
            const int age = writePos_ - lastOnsetWritePos_;
            // Prefer the last sharp onset if we already captured at least 35 ms of it and it's within 1.4 s.
            if (age >= static_cast<int>(0.035 * sampleRate_) && age < ringSize_ - hitLen_)
                start = lastOnsetWritePos_;
        }
        latchFromRing(start);
    }

    bool hasLiveHit() const noexcept RC_NONBLOCKING { return hasLatchedHit_ && hasLiveSignal_; }
    int hitLength() const noexcept RC_NONBLOCKING { return hitLen_; }
    double latchedRms() const noexcept RC_NONBLOCKING { return latchedRms_; }
    const std::array<float, TelemetrySnapshot::kWaveBins>& wavePreview() const noexcept RC_NONBLOCKING { return wave_; }

    void readHermite(double pos, double& outL, double& outR) const noexcept RC_NONBLOCKING {
        if (!hasLatchedHit_ || hitLen_ < 4 || pos < 0.0 || pos >= static_cast<double>(hitLen_ - 1)) {
            outL = 0.0;
            outR = 0.0;
            return;
        }
        const int i1 = static_cast<int>(pos);
        const double t = pos - static_cast<double>(i1);
        const int i0 = std::max(0, i1 - 1);
        const int i2 = std::min(hitLen_ - 1, i1 + 1);
        const int i3 = std::min(hitLen_ - 1, i1 + 2);

        const auto hermite = [t](double y0, double y1, double y2, double y3) noexcept RC_NONBLOCKING {
            const double c0 = y1;
            const double c1 = 0.5 * (y2 - y0);
            const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
            const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + c0;
        };

        outL = hermite(latchedL_[static_cast<std::size_t>(i0)], latchedL_[static_cast<std::size_t>(i1)],
                       latchedL_[static_cast<std::size_t>(i2)], latchedL_[static_cast<std::size_t>(i3)]);
        outR = hermite(latchedR_[static_cast<std::size_t>(i0)], latchedR_[static_cast<std::size_t>(i1)],
                       latchedR_[static_cast<std::size_t>(i2)], latchedR_[static_cast<std::size_t>(i3)]);
    }

  private:
    void beginStreamingCapture(int startWritePos) noexcept RC_NONBLOCKING {
        const int pre = std::clamp(writePos_ - startWritePos, 0, hitLen_);
        for (int i = 0; i < pre; ++i) {
            const int idx = (startWritePos + i) & ringMask_;
            latchedL_[static_cast<std::size_t>(i)] = ringL_[static_cast<std::size_t>(idx)];
            latchedR_[static_cast<std::size_t>(i)] = ringR_[static_cast<std::size_t>(idx)];
        }
        for (int i = pre; i < hitLen_; ++i) {
            latchedL_[static_cast<std::size_t>(i)] = 0.0f;
            latchedR_[static_cast<std::size_t>(i)] = 0.0f;
        }
        captureWriteIdx_ = pre;
        captureActive_ = (pre < hitLen_);
        hasLatchedHit_ = true;
        if (!captureActive_)
            finaliseLatchedMetadata();
    }

    void finaliseLatchedMetadata() noexcept RC_NONBLOCKING {
        const int refN = std::min(hitLen_, std::max(64, static_cast<int>(0.060 * sampleRate_)));
        double sumSq = 0.0;
        for (int i = 0; i < refN; ++i) {
            const double l = latchedL_[static_cast<std::size_t>(i)];
            const double r = latchedR_[static_cast<std::size_t>(i)];
            sumSq += 0.5 * (l * l + r * r);
        }
        const double rms = std::sqrt(sumSq / static_cast<double>(std::max(1, refN)));
        if (rms >= 0.002)
            latchedRms_ = std::clamp(rms, 0.02, 0.70);

        float maxPeak = 1.0e-4f;
        for (int b = 0; b < TelemetrySnapshot::kWaveBins; ++b) {
            const int i0 = (b * hitLen_) / TelemetrySnapshot::kWaveBins;
            const int i1 = std::max(i0 + 1, ((b + 1) * hitLen_) / TelemetrySnapshot::kWaveBins);
            float peak = 0.0f;
            for (int i = i0; i < i1 && i < hitLen_; ++i) {
                const float m = 0.5f * (std::abs(latchedL_[static_cast<std::size_t>(i)]) +
                                        std::abs(latchedR_[static_cast<std::size_t>(i)]));
                peak = std::max(peak, m);
            }
            wave_[static_cast<std::size_t>(b)] = peak;
            maxPeak = std::max(maxPeak, peak);
        }
        const float inv = 1.0f / maxPeak;
        for (float& w : wave_)
            w = std::clamp(w * inv, 0.0f, 1.0f);
    }

    void latchFromRing(int startWritePos) noexcept RC_NONBLOCKING {
        const int available = std::clamp(writePos_ - startWritePos, 0, hitLen_);
        if (available < 32)
            return;
        for (int i = 0; i < hitLen_; ++i) {
            if (i < available) {
                const int idx = (startWritePos + i) & ringMask_;
                latchedL_[static_cast<std::size_t>(i)] = ringL_[static_cast<std::size_t>(idx)];
                latchedR_[static_cast<std::size_t>(i)] = ringR_[static_cast<std::size_t>(idx)];
            } else {
                latchedL_[static_cast<std::size_t>(i)] = 0.0f;
                latchedR_[static_cast<std::size_t>(i)] = 0.0f;
            }
        }
        captureActive_ = false;
        hasLatchedHit_ = true;
        finaliseLatchedMetadata();
    }

    double sampleRate_ = 48000.0;
    int ringSize_ = 0;
    int ringMask_ = 0;
    int hitLen_ = 0;
    std::vector<float> ringL_;
    std::vector<float> ringR_;
    std::vector<float> latchedL_;
    std::vector<float> latchedR_;
    std::array<float, TelemetrySnapshot::kWaveBins> wave_{};

    int writePos_ = 0;
    int lastOnsetWritePos_ = -1;
    bool captureActive_ = false;
    int captureWriteIdx_ = 0;
    bool hasLiveSignal_ = false;
    bool hasLatchedHit_ = false;
    bool frozen_ = false;

    double fastAlpha_ = 0.01;
    double slowAlpha_ = 0.001;
    double activityAlpha_ = 0.0001;
    int refractorySamples_ = 3000;
    int preRollSamples_ = 96;
    double fastPow_ = 0.0;
    double slowPow_ = 0.0;
    double activityPow_ = 0.0;
    int refractory_ = 0;
    double latchedRms_ = 0.20;
};

} // namespace rc
