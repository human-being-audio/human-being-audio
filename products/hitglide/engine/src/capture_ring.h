// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Lock-free rolling stereo capture ring with band-selective dual-RMS onset detector,
// 4-slot transient hit history (zero audio-thread allocation), 8-band spectral imprint
// extraction, Freeze snapshot, and cubic Catmull-Rom Hermite sub-sample reader.
#pragma once

#include "rc/params.h"
#include "rc/sample.h"
#include "rc/telemetry.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace rc {

class CaptureRing {
  public:
    static constexpr double kRingSeconds = 2.0;
    static constexpr double kHitSeconds = 0.26;
    static constexpr int kHistorySlots = 4;
    static constexpr double kActivityRms = 0.002; // -54 dBFS: below it the track is silent

    void prepare(double sampleRate) {
        sampleRate_ = std::max(sampleRate, 8000.0);
        const int wantRing = std::max(4096, static_cast<int>(std::llround(kRingSeconds * sampleRate_)));
        int pow2 = 1;
        while (pow2 < wantRing)
            pow2 <<= 1;
        ringSize_ = pow2;
        ringMask_ = pow2 - 1;
        hitLen_ = std::max(256, static_cast<int>(std::llround(kHitSeconds * sampleRate_)));
        levelFrames_ = std::min(hitLen_, std::max(64, static_cast<int>(0.060 * sampleRate_)));

        ringL_.assign(static_cast<std::size_t>(ringSize_), 0.0f);
        ringR_.assign(static_cast<std::size_t>(ringSize_), 0.0f);
        for (auto& s : slots_) {
            s.left.assign(static_cast<std::size_t>(hitLen_), 0.0f);
            s.right.assign(static_cast<std::size_t>(hitLen_), 0.0f);
            s.wave.fill(0.0f);
            s.imprint = {0.92f, 0.56f, 0.38f, 0.28f, 0.21f, 0.16f, 0.12f, 0.09f};
            s.rms = 0.20;
            s.peak = 0.0f;
            s.valid = false;
        }
        frozen_ = false;

        // Band-selective onset detector filters (sidechain only; captured audio remains full-band).
        lowCoefs_ = hba::dsp::BiquadCoefs::lowpass(std::min(180.0, 0.40 * sampleRate_), 0.7071, sampleRate_);
        midCoefs_ = hba::dsp::BiquadCoefs::bandpass(std::min(950.0, 0.38 * sampleRate_), 0.75, sampleRate_);
        highCoefs_ = hba::dsp::BiquadCoefs::highpass(std::min(3200.0, 0.42 * sampleRate_), 0.7071, sampleRate_);
        imprintCoefs_ = ImprintCoefs::make(sampleRate_);

        fastAlpha_ = 1.0 - std::exp(-1.0 / (0.0018 * sampleRate_));
        slowAlpha_ = 1.0 - std::exp(-1.0 / (0.040 * sampleRate_));
        activityAlpha_ = 1.0 - std::exp(-1.0 / (0.35 * sampleRate_));
        glideAlpha_ = 1.0 - std::exp(-1.0 / (0.0025 * sampleRate_));
        refractorySamples_ = std::max(64, static_cast<int>(0.065 * sampleRate_));
        preRollSamples_ = std::max(16, static_cast<int>(0.002 * sampleRate_));
        reset();
    }

    // Empties the ring and the detector. The captured hits go too, unless Freeze holds them.
    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : ringL_)
            x = 0.0f;
        for (auto& x : ringR_)
            x = 0.0f;
        lowState_ = {};
        midState_ = {};
        highState_ = {};
        lastBand_ = CaptureBand::full;
        writePos_ = 0;
        lastOnsetWritePos_ = -1;
        newestSlotStart_ = -1;
        captureActive_ = false;
        captureSlot_ = 0;
        captureWriteIdx_ = 0;
        fastPow_ = 0.0;
        slowPow_ = 0.0;
        activityPow_ = 0.0;
        detectorPeakEnv_ = 0.0;
        refractory_ = 0;
        audioTrigRefractory_ = 0;
        if (frozen_) {
            settle();
            return;
        }
        for (auto& s : slots_) {
            for (auto& x : s.left)
                x = 0.0f;
            for (auto& x : s.right)
                x = 0.0f;
            for (auto& x : s.wave)
                x = 0.0f;
            s.imprint = {0.92f, 0.56f, 0.38f, 0.28f, 0.21f, 0.16f, 0.12f, 0.09f};
            s.rms = 0.20;
            s.peak = 0.0f;
            s.valid = false;
        }
        newestSlot_ = 0;
        nextRoundRobin_ = 0;
        lockedSlot_ = -1;
        validSlotCount_ = 0;
        hasLiveSignal_ = false;
        hasLatchedHit_ = false;
        snapshotDirty_ = false;
        settle();
    }

    // No hit is held any more: a session that has none was loaded over one.
    void forgetHits() noexcept HBA_NONBLOCKING {
        for (auto& s : slots_) {
            for (auto& x : s.wave)
                x = 0.0f;
            s.valid = false;
        }
        captureActive_ = false;
        captureWriteIdx_ = 0;
        newestSlot_ = nextRoundRobin_ = 0;
        newestSlotStart_ = lockedSlot_ = -1;
        validSlotCount_ = 0;
        hasLiveSignal_ = hasLatchedHit_ = snapshotDirty_ = false;
    }

    // Takes the active hit's own level and imprint at once, for a moment when nothing sounds.
    void settle() noexcept HBA_NONBLOCKING {
        const auto& hit = slots_[static_cast<std::size_t>(activeSlot())];
        rms_ = hit.rms;
        imprint_ = hit.imprint;
    }

    void setLockedSlot(int slot) noexcept HBA_NONBLOCKING {
        const int before = activeSlot();
        if (slot < 0 || slot >= kHistorySlots)
            lockedSlot_ = -1;
        else if (slots_[static_cast<std::size_t>(slot)].valid)
            lockedSlot_ = slot;
        snapshotDirty_ = snapshotDirty_ || activeSlot() != before;
    }

    int lockedSlot() const noexcept HBA_NONBLOCKING { return lockedSlot_; }

    int activeSlot() const noexcept HBA_NONBLOCKING {
        if (lockedSlot_ >= 0 && lockedSlot_ < kHistorySlots && slots_[static_cast<std::size_t>(lockedSlot_)].valid)
            return lockedSlot_;
        return newestSlot_;
    }

    int validSlotCount() const noexcept HBA_NONBLOCKING { return validSlotCount_; }

    std::array<float, kHistorySlots> slotPeaks() const noexcept HBA_NONBLOCKING {
        std::array<float, kHistorySlots> out{};
        for (int i = 0; i < kHistorySlots; ++i)
            out[static_cast<std::size_t>(i)] =
                slots_[static_cast<std::size_t>(i)].valid ? slots_[static_cast<std::size_t>(i)].peak : 0.0f;
        return out;
    }

    bool consumeSnapshotDirty() noexcept HBA_NONBLOCKING {
        const bool d = snapshotDirty_;
        snapshotDirty_ = false;
        return d;
    }

    // Ingest one stereo sample from live input; returns true on a sharp onset crossing audioThreshLin.
    bool push(float l, float r, double audioThreshLin, bool freeze,
              CaptureBand band = CaptureBand::full) noexcept HBA_NONBLOCKING {
        if (ringSize_ <= 0)
            return false;

        const std::size_t w = ringIndex(writePos_);
        ringL_[w] = l;
        ringR_[w] = r;
        ++writePos_;

        if (freeze && !frozen_ && hasLiveSignal_) {
            if (!hasLatchedHit_)
                latchCurrent();
            if (captureActive_)
                finaliseSlotMetadata(captureSlot_);
            frozen_ = true;
            captureActive_ = false;
            snapshotDirty_ = true;
        } else if (!freeze && frozen_) {
            frozen_ = false;
        }

        // Continue filling the active streaming capture slot until the full 260 ms transient body is captured.
        if (captureActive_ && !frozen_) {
            auto& dst = slots_[static_cast<std::size_t>(captureSlot_)];
            if (captureWriteIdx_ < hitLen_) {
                dst.left[static_cast<std::size_t>(captureWriteIdx_)] = l;
                dst.right[static_cast<std::size_t>(captureWriteIdx_)] = r;
                ++captureWriteIdx_;
                if (captureWriteIdx_ <= levelFrames_)
                    capturePower_ += 0.5 * (static_cast<double>(l) * l + static_cast<double>(r) * r);
                measureSoFar();
                if (captureWriteIdx_ == hitLen_) {
                    captureActive_ = false;
                    finaliseSlotMetadata(captureSlot_);
                }
            } else {
                captureActive_ = false;
            }
        }

        // Full-band activity tracks whether live audio exists at all on the track.
        const double fullPow = 0.5 * (static_cast<double>(l) * l + static_cast<double>(r) * r);
        activityPow_ += activityAlpha_ * (fullPow - activityPow_);
        const double actRms = std::sqrt(std::max(activityPow_, 0.0));
        if (actRms > kActivityRms)
            hasLiveSignal_ = true;

        // Band-selective detector sidechain (full-band audio in ringL_/ringR_ is never filtered!).
        if (band != lastBand_) {
            lowState_ = {};
            midState_ = {};
            highState_ = {};
            fastPow_ = 0.0;
            slowPow_ = 0.0;
            lastBand_ = band;
        }
        const double mono = 0.5 * (static_cast<double>(l) + static_cast<double>(r));
        double detPow = fullPow;
        if (band == CaptureBand::low) {
            const double f = lowState_.process(lowCoefs_, mono);
            detPow = f * f;
        } else if (band == CaptureBand::mid) {
            const double f = midState_.process(midCoefs_, mono);
            detPow = f * f;
        } else if (band == CaptureBand::high) {
            const double f = highState_.process(highCoefs_, mono);
            detPow = f * f;
        }

        fastPow_ += fastAlpha_ * (detPow - fastPow_);
        slowPow_ += slowAlpha_ * (detPow - slowPow_);

        const double fastRms = std::sqrt(std::max(fastPow_, 0.0));
        const double slowRms = std::sqrt(std::max(slowPow_, 1.0e-12));
        detectorPeakEnv_ = std::max(fastRms, detectorPeakEnv_ * 0.9992);

        bool audioTrigger = false;
        if (refractory_ > 0) {
            --refractory_;
        } else if (fastRms > 0.008 && fastRms > slowRms * 2.15) {
            beginHit();
        }

        // Independent threshold-crossing trigger so the quiet capture pre-edge never blocks Audio trigger mode.
        if (audioTrigRefractory_ > 0) {
            --audioTrigRefractory_;
        } else if (fastRms >= audioThreshLin && fastRms > slowRms * 1.65) {
            audioTrigger = true;
            audioTrigRefractory_ = refractorySamples_;
        }

        glide();
        return audioTrigger;
    }

    // Snapshots the most recent crisp onset (or recent audio window if continuous pad/synth) into latched slot. Where
    // that window is silence, the hit latched before it stays. A hit still coming in goes on coming in, and is read as
    // it does.
    void latchCurrent() noexcept HBA_NONBLOCKING {
        if ((frozen_ || lockedSlot_ >= 0) && hasLatchedHit_)
            return;
        if (writePos_ < 64 || captureActive_)
            return;
        std::int64_t start = std::max<std::int64_t>(0, writePos_ - hitLen_);
        const std::int64_t age = lastOnsetWritePos_ >= 0 ? writePos_ - lastOnsetWritePos_ : ringSize_;
        if (age < ringSize_ - hitLen_)
            start = lastOnsetWritePos_;
        else if (hasLatchedHit_ && ringRms(start) < kActivityRms)
            return;
        latchFromRing(start);
    }

    // The hit whose level has just launched a phrase: one over a loud track can rise too little to be an onset, and is
    // captured from here.
    void latchLoud() noexcept HBA_NONBLOCKING {
        if (refractory_ == 0 && !frozen_ && lockedSlot_ < 0)
            beginHit();
    }

    // Restores a frozen live hit on the audio thread from a pre-resampled UserSample (zero allocation).
    void restoreFrozenSample(const UserSample& sample) noexcept HBA_NONBLOCKING {
        if (!sample.valid() || hitLen_ < 64)
            return;
        auto& dst = slots_[0];
        const int n = std::min(hitLen_, sample.frames());
        for (int i = 0; i < n; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            dst.left[idx] = sample.left[idx];
            dst.right[idx] = sample.right[idx];
        }
        for (int i = n; i < hitLen_; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            dst.left[idx] = 0.0f;
            dst.right[idx] = 0.0f;
        }
        captureActive_ = false;
        captureWriteIdx_ = 0;
        dst.valid = true;
        newestSlot_ = 0;
        lockedSlot_ = -1;
        newestSlotStart_ = -1;
        nextRoundRobin_ = 1;
        validSlotCount_ = std::max(validSlotCount_, 1);
        hasLiveSignal_ = true;
        hasLatchedHit_ = true;
        frozen_ = true;
        finaliseSlotMetadata(0);
    }

    bool hasLiveHit() const noexcept HBA_NONBLOCKING { return hasLatchedHit_ && hasLiveSignal_; }
    int hitLength() const noexcept HBA_NONBLOCKING { return hitLen_; }
    double latchedRms() const noexcept HBA_NONBLOCKING { return rms_; }
    const std::array<float, TelemetrySnapshot::kWaveBins>& wavePreview() const noexcept HBA_NONBLOCKING {
        return slots_[static_cast<std::size_t>(activeSlot())].wave;
    }
    const std::array<float, 8>& imprint() const noexcept HBA_NONBLOCKING { return imprint_; }
    float detectorEnvDb() const noexcept HBA_NONBLOCKING {
        return static_cast<float>(std::clamp(hba::dsp::gainToDb(std::max(detectorPeakEnv_, 1.0e-4)), -60.0, 6.0));
    }

    // Copies the active latched transient into a pre-allocated UserSample slot (zero allocation, HBA_NONBLOCKING).
    bool copyActiveTo(UserSample& dst) const noexcept HBA_NONBLOCKING {
        if (!hasLiveHit() || hitLen_ < 64)
            return false;
        const auto& src = slots_[static_cast<std::size_t>(activeSlot())];
        if (!src.valid)
            return false;
        if (static_cast<int>(dst.left.size()) < hitLen_ || static_cast<int>(dst.right.size()) < hitLen_)
            return false;
        dst.sampleRate = sampleRate_;
        for (int i = 0; i < hitLen_; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            dst.left[idx] = src.left[idx];
            dst.right[idx] = src.right[idx];
        }
        dst.refRms = src.rms;
        dst.wave = src.wave;
        dst.imprint = src.imprint;
        return true;
    }

    // The furthest into a slot's hit that has come in, for one still coming in.
    double newestPosition(int slot) const noexcept HBA_NONBLOCKING {
        constexpr int kReadAhead = 3; // what readHermite takes past a position
        return captureActive_ && slot == captureSlot_ ? static_cast<double>(std::max(0, captureWriteIdx_ - kReadAhead))
                                                      : std::numeric_limits<double>::infinity();
    }

    void readHermite(int slot, double pos, double& outL, double& outR) const noexcept HBA_NONBLOCKING {
        if (!hasLatchedHit_ || hitLen_ < 4 || pos < 0.0 || pos >= static_cast<double>(hitLen_ - 1)) {
            outL = 0.0;
            outR = 0.0;
            return;
        }
        const auto& src = slots_[static_cast<std::size_t>(slot)];
        const int i1 = static_cast<int>(pos);
        const double t = pos - static_cast<double>(i1);
        const int i0 = std::max(0, i1 - 1);
        const int i2 = std::min(hitLen_ - 1, i1 + 1);
        const int i3 = std::min(hitLen_ - 1, i1 + 2);

        const auto hermite = [t](double y0, double y1, double y2, double y3) noexcept HBA_NONBLOCKING {
            const double c0 = y1;
            const double c1 = 0.5 * (y2 - y0);
            const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
            const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + c0;
        };

        outL = hermite(src.left[static_cast<std::size_t>(i0)], src.left[static_cast<std::size_t>(i1)],
                       src.left[static_cast<std::size_t>(i2)], src.left[static_cast<std::size_t>(i3)]);
        outR = hermite(src.right[static_cast<std::size_t>(i0)], src.right[static_cast<std::size_t>(i1)],
                       src.right[static_cast<std::size_t>(i2)], src.right[static_cast<std::size_t>(i3)]);
    }

  private:
    struct HitSlot {
        std::vector<float> left;
        std::vector<float> right;
        std::array<float, TelemetrySnapshot::kWaveBins> wave{};
        std::array<float, 8> imprint{0.92f, 0.56f, 0.38f, 0.28f, 0.21f, 0.16f, 0.12f, 0.09f};
        double rms = 0.20;
        float peak = 0.0f;
        bool valid = false;
    };

    int allocateNextSlot() noexcept HBA_NONBLOCKING {
        int pick = nextRoundRobin_ % kHistorySlots;
        if (pick == lockedSlot_)
            pick = (pick + 1) % kHistorySlots;
        nextRoundRobin_ = (pick + 1) % kHistorySlots;
        return pick;
    }

    std::size_t ringIndex(std::int64_t frame) const noexcept HBA_NONBLOCKING {
        return static_cast<std::size_t>(frame & ringMask_);
    }

    // The level of the ring from `start` to now.
    double ringRms(std::int64_t start) const noexcept HBA_NONBLOCKING {
        double sum = 0.0;
        for (std::int64_t at = start; at < writePos_; ++at) {
            const double l = ringL_[ringIndex(at)];
            const double r = ringR_[ringIndex(at)];
            sum += 0.5 * (l * l + r * r);
        }
        return std::sqrt(sum / static_cast<double>(std::max<std::int64_t>(1, writePos_ - start)));
    }

    // A hit's level from the power of its first `frames` frames; one too quiet to measure gets the level of a rested
    // slot.
    static double levelOf(double power, int frames) noexcept HBA_NONBLOCKING {
        const double rms = std::sqrt(power / static_cast<double>(std::max(1, frames)));
        return rms >= 0.002 ? std::clamp(rms, 0.02, 0.70) : 0.20;
    }

    // Measures a hit still coming in from what has come of it, by the sums the whole hit is measured by: the imprint
    // each time the hit is twice as long, until it has all the frames an imprint is read from.
    void measureSoFar() noexcept HBA_NONBLOCKING {
        auto& hit = slots_[static_cast<std::size_t>(captureSlot_)];
        if (captureWriteIdx_ <= levelFrames_)
            hit.rms = levelOf(capturePower_, captureWriteIdx_);
        if (captureWriteIdx_ >= nextImprint_) {
            computeSpectralImprint(hit.left.data(), hit.right.data(), captureWriteIdx_, imprintCoefs_, sampleRate_,
                                   hit.imprint);
            const int whole = imprintFrames(sampleRate_);
            nextImprint_ = captureWriteIdx_ < whole ? std::min(2 * captureWriteIdx_, whole) : hitLen_ + 1;
        }
    }

    // One step of the level and the imprint a phrase reads toward the active hit's own, landing on them exactly: going
    // from one hit to the next in a few milliseconds makes no click.
    void glide() noexcept HBA_NONBLOCKING {
        const auto& hit = slots_[static_cast<std::size_t>(activeSlot())];
        const auto toward = [this](double from, double to, double near) noexcept HBA_NONBLOCKING {
            return std::abs(to - from) < near ? to : from + glideAlpha_ * (to - from);
        };
        rms_ = toward(rms_, hit.rms, 1.0e-6);
        for (std::size_t b = 0; b < imprint_.size(); ++b) // nearer than this, a step is too small to move a float
            imprint_[b] = static_cast<float>(toward(imprint_[b], hit.imprint[b], 2.0e-5));
    }

    void beginHit() noexcept HBA_NONBLOCKING {
        lastOnsetWritePos_ = std::max<std::int64_t>(0, writePos_ - preRollSamples_);
        refractory_ = refractorySamples_;
        if (!frozen_)
            beginStreamingCapture(lastOnsetWritePos_);
    }

    void beginStreamingCapture(std::int64_t startWritePos) noexcept HBA_NONBLOCKING {
        if (captureActive_ && captureWriteIdx_ >= 64) {
            captureActive_ = false;
            finaliseSlotMetadata(captureSlot_);
        }
        const int slotIdx = allocateNextSlot();
        auto& dst = slots_[static_cast<std::size_t>(slotIdx)];
        dst.peak = 0.0f;
        for (auto& x : dst.wave)
            x = 0.0f;
        const int pre = static_cast<int>(std::clamp<std::int64_t>(writePos_ - startWritePos, 0, hitLen_));
        capturePower_ = 0.0;
        for (int i = 0; i < pre; ++i) {
            const std::size_t idx = ringIndex(startWritePos + i);
            const double l = dst.left[static_cast<std::size_t>(i)] = ringL_[idx];
            const double r = dst.right[static_cast<std::size_t>(i)] = ringR_[idx];
            capturePower_ += 0.5 * (l * l + r * r);
        }
        for (int i = pre; i < hitLen_; ++i) {
            dst.left[static_cast<std::size_t>(i)] = 0.0f;
            dst.right[static_cast<std::size_t>(i)] = 0.0f;
        }
        captureSlot_ = slotIdx;
        captureWriteIdx_ = pre;
        captureActive_ = (pre < hitLen_);
        nextImprint_ = 0;
        measureSoFar();
        dst.valid = true;
        newestSlot_ = slotIdx;
        newestSlotStart_ = startWritePos;
        hasLatchedHit_ = true;
        recountValidSlots();
        if (!captureActive_)
            finaliseSlotMetadata(slotIdx);
    }

    void recountValidSlots() noexcept HBA_NONBLOCKING {
        int c = 0;
        for (const auto& s : slots_)
            if (s.valid)
                ++c;
        validSlotCount_ = c;
    }

    void finaliseSlotMetadata(int slotIdx) noexcept HBA_NONBLOCKING {
        auto& dst = slots_[static_cast<std::size_t>(slotIdx)];
        double sumSq = 0.0;
        float peakAbs = 0.0f;
        for (int i = 0; i < levelFrames_; ++i) {
            const double l = dst.left[static_cast<std::size_t>(i)];
            const double r = dst.right[static_cast<std::size_t>(i)];
            sumSq += 0.5 * (l * l + r * r);
            peakAbs = std::max(peakAbs, static_cast<float>(std::max(std::abs(l), std::abs(r))));
        }
        dst.rms = levelOf(sumSq, levelFrames_);
        dst.peak = std::clamp(peakAbs, 0.0f, 1.0f);

        float maxPeak = 1.0e-4f;
        for (int b = 0; b < TelemetrySnapshot::kWaveBins; ++b) {
            const int i0 = (b * hitLen_) / TelemetrySnapshot::kWaveBins;
            const int i1 = std::max(i0 + 1, ((b + 1) * hitLen_) / TelemetrySnapshot::kWaveBins);
            float peak = 0.0f;
            for (int i = i0; i < i1 && i < hitLen_; ++i) {
                const float m = 0.5f * (std::abs(dst.left[static_cast<std::size_t>(i)]) +
                                        std::abs(dst.right[static_cast<std::size_t>(i)]));
                peak = std::max(peak, m);
            }
            dst.wave[static_cast<std::size_t>(b)] = peak;
            maxPeak = std::max(maxPeak, peak);
        }
        const float inv = 1.0f / maxPeak;
        for (float& w : dst.wave)
            w = std::clamp(w * inv, 0.0f, 1.0f);

        computeSpectralImprint(dst.left.data(), dst.right.data(), hitLen_, imprintCoefs_, sampleRate_, dst.imprint);
        if (slotIdx == activeSlot())
            snapshotDirty_ = true;
    }

    void latchFromRing(std::int64_t startWritePos) noexcept HBA_NONBLOCKING {
        const int available = static_cast<int>(std::clamp<std::int64_t>(writePos_ - startWritePos, 0, hitLen_));
        if (available < 32)
            return;
        const bool again = startWritePos == newestSlotStart_;
        if (again && captureWriteIdx_ == hitLen_)
            return;
        const int slotIdx = again ? newestSlot_ : allocateNextSlot();
        auto& dst = slots_[static_cast<std::size_t>(slotIdx)];
        for (int i = 0; i < hitLen_; ++i) {
            if (i < available) {
                const std::size_t idx = ringIndex(startWritePos + i);
                dst.left[static_cast<std::size_t>(i)] = ringL_[idx];
                dst.right[static_cast<std::size_t>(i)] = ringR_[idx];
            } else {
                dst.left[static_cast<std::size_t>(i)] = 0.0f;
                dst.right[static_cast<std::size_t>(i)] = 0.0f;
            }
        }
        captureSlot_ = slotIdx;
        captureWriteIdx_ = available;
        captureActive_ = false;
        dst.valid = true;
        newestSlot_ = slotIdx;
        newestSlotStart_ = startWritePos;
        hasLatchedHit_ = true;
        recountValidSlots();
        finaliseSlotMetadata(slotIdx);
    }

    double sampleRate_ = 48000.0;
    int ringSize_ = 0;
    int ringMask_ = 0;
    int hitLen_ = 0;
    std::vector<float> ringL_;
    std::vector<float> ringR_;
    std::array<HitSlot, kHistorySlots> slots_{};

    hba::dsp::BiquadCoefs lowCoefs_{};
    hba::dsp::BiquadCoefs midCoefs_{};
    hba::dsp::BiquadCoefs highCoefs_{};
    hba::dsp::BiquadState lowState_{};
    hba::dsp::BiquadState midState_{};
    hba::dsp::BiquadState highState_{};
    CaptureBand lastBand_ = CaptureBand::full;
    ImprintCoefs imprintCoefs_{};

    // Frames heard since the last reset, and where in that count the last onset and the newest slot's hit begin.
    std::int64_t writePos_ = 0;
    std::int64_t lastOnsetWritePos_ = -1;
    std::int64_t newestSlotStart_ = -1;
    static_assert(std::numeric_limits<decltype(writePos_)>::max() / 192000 > 86400LL * 365,
                  "a host plays an instance for days without a reset: count its frames in 64 bits");
    bool captureActive_ = false;
    int captureSlot_ = 0;
    int captureWriteIdx_ = 0;
    int levelFrames_ = 0;       // the frames a hit's level is read from
    double capturePower_ = 0.0; // of those that have come of the hit still coming in
    int nextImprint_ = 0;       // how long it must be for its imprint to be read again
    double rms_ = 0.20;
    std::array<float, 8> imprint_{0.92f, 0.56f, 0.38f, 0.28f, 0.21f, 0.16f, 0.12f, 0.09f};
    int newestSlot_ = 0;
    int nextRoundRobin_ = 0;
    int lockedSlot_ = -1;
    int validSlotCount_ = 0;
    bool hasLiveSignal_ = false;
    bool hasLatchedHit_ = false;
    bool frozen_ = false;
    bool snapshotDirty_ = false;

    double fastAlpha_ = 0.01;
    double slowAlpha_ = 0.001;
    double activityAlpha_ = 0.0001;
    double glideAlpha_ = 0.01;
    int refractorySamples_ = 3000;
    int preRollSamples_ = 96;
    double fastPow_ = 0.0;
    double slowPow_ = 0.0;
    double activityPow_ = 0.0;
    double detectorPeakEnv_ = 0.0;
    int refractory_ = 0;
    int audioTrigRefractory_ = 0;
};

} // namespace rc
