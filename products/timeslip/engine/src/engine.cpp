// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/engine.h"
#include "tl/splice.h"

#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace tl {

namespace {
int nextPow2(int n) noexcept {
    int p = 1024;
    while (p < n && p < (1 << 22))
        p <<= 1;
    return p;
}

double besselI0(double x) noexcept {
    double sum = 1.0;
    double term = 1.0;
    const double half = 0.5 * x;
    for (int k = 1; k < 28; ++k) {
        term *= (half * half) / static_cast<double>(k * k);
        sum += term;
    }
    return sum;
}

double scanPosition(double x) noexcept HBA_NONBLOCKING {
    if (x < 0.0)
        return x + kSlotCount;
    return x > kSlotCount ? x - kSlotCount : x;
}

inline float scrubSample(float x) noexcept HBA_NONBLOCKING { return std::isfinite(x) ? x : 0.0f; }
} // namespace

void Engine::RingBuffer::prepare(int minSamples) {
    const int cap = nextPow2(std::max(1024, minSamples));
    data.assign(static_cast<std::size_t>(cap), 0.0f);
    mask = cap - 1;
    writePos = 0;
}

void Engine::RingBuffer::clear() noexcept HBA_NONBLOCKING {
    for (std::size_t i = 0; i < data.size(); ++i)
        data[i] = 0.0f;
    writePos = 0;
}

void Engine::HeadReader::reset() noexcept HBA_NONBLOCKING {
    smoothDelay = 0.0;
    prevTarget = 0.0;
    prevVel = 1.0;
    scanSpeed = 0.0;
    altDelay = 0.0;
    altVel = 1.0;
    xfadePos = 1.0;
    xfadeStep = 0.005;
    primed = false;
    grainPhase = 0.0;
    for (std::size_t i = 0; i < grainDelay.size(); ++i) {
        grainDelay[i] = 0.0;
        grainInit[i] = false;
    }
    freezeBlend = 0.0;
    frozenAnchor = 0.0;
}

Engine::Engine() {
    buildSincTable();
    prepare(48000.0, 4);
}

void Engine::buildSincTable() {
    constexpr double beta = 5.0;
    const double invI0 = 1.0 / besselI0(beta);
    const double halfSpan = static_cast<double>(kSincHalf);
    for (int p = 0; p < kSincPhases; ++p) {
        const double frac = static_cast<double>(p) / static_cast<double>(kSincPhases);
        double sum = 0.0;
        std::array<double, kSincTaps> raw{};
        for (int t = 0; t < kSincTaps; ++t) {
            const double x = static_cast<double>(t - (kSincHalf - 1)) - frac;
            const double sinc = std::abs(x) < 1.0e-12 ? 1.0 : std::sin(hba::dsp::kPi * x) / (hba::dsp::kPi * x);
            const double norm = x / halfSpan;
            const double w =
                std::abs(norm) >= 1.0 ? 0.0 : besselI0(beta * std::sqrt(std::max(0.0, 1.0 - norm * norm))) * invI0;
            raw[static_cast<std::size_t>(t)] = sinc * w;
            sum += raw[static_cast<std::size_t>(t)];
        }
        const double inv = sum > 1.0e-12 ? 1.0 / sum : 1.0;
        for (int t = 0; t < kSincTaps; ++t)
            sincTable_[static_cast<std::size_t>(p)][static_cast<std::size_t>(t)] =
                static_cast<float>(raw[static_cast<std::size_t>(t)] * inv);
    }
}

void Engine::prepare(double sampleRate, int qualityFactor) {
    sampleRate_ = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 48000.0;
    qualityFactor_ = (qualityFactor == 2 || qualityFactor == 4 || qualityFactor == 8) ? qualityFactor : 4;
    useSinc_ = qualityFactor_ >= 4;

    // 8 seconds of causal delay capacity per band/channel (power-of-2 ring buffer).
    const int minCap = static_cast<int>(std::ceil(sampleRate_ * 8.0)) + 256;
    for (int b = 0; b < kBandCount; ++b)
        for (int ch = 0; ch < 2; ++ch)
            rings_[static_cast<std::size_t>(b)][static_cast<std::size_t>(ch)].prepare(minCap);
    maxDelaySamples_ = std::max(1024, (rings_[0][0].mask + 1) - 64);

    const double osRate = sampleRate_ * static_cast<double>(qualityFactor_);
    filterRate_ = hba::dsp::FilterRate::make(osRate);
    for (int ch = 0; ch < 2; ++ch) {
        os_[static_cast<std::size_t>(ch)].prepare(qualityFactor_);
        filter_[static_cast<std::size_t>(ch)].prepare(osRate);
        dryAlign_[static_cast<std::size_t>(ch)].prepare(os_[0].latencySamples());
    }
    osLatency_ = os_[0].latencySamples();
    limiter_.prepare(sampleRate_);
    latencySamples_ = osLatency_ + limiter_.latency();
    // A tail query can run concurrently with slot edits. The longest reachable delay is bounded by
    // the prepared tape, even at the slowest tempo or when the next pad overrides the global clock.
    tapeTailSeconds_.store(static_cast<double>(maxDelaySamples_ + latencySamples_) / sampleRate_,
                           std::memory_order_relaxed);
    reset();
}

void Engine::clearAudio() noexcept HBA_NONBLOCKING {
    for (int b = 0; b < kBandCount; ++b) {
        for (int ch = 0; ch < 2; ++ch) {
            gateSmoothState_[static_cast<std::size_t>(b)][static_cast<std::size_t>(ch)] = 1.0;
            rings_[static_cast<std::size_t>(b)][static_cast<std::size_t>(ch)].clear();
            heads_[static_cast<std::size_t>(b)][static_cast<std::size_t>(ch)].reset();
        }
    }
    for (int ch = 0; ch < 2; ++ch) {
        split_[static_cast<std::size_t>(ch)].reset();
        subSplit_[static_cast<std::size_t>(ch)].reset();
        dryApLo_[static_cast<std::size_t>(ch)].reset();
        dryApHi_[static_cast<std::size_t>(ch)].reset();
        os_[static_cast<std::size_t>(ch)].reset();
        adaa_[static_cast<std::size_t>(ch)].reset();
        filter_[static_cast<std::size_t>(ch)].reset();
        tilt_[static_cast<std::size_t>(ch)].reset();
        formantTilt_[static_cast<std::size_t>(ch)].reset();
        dryAlign_[static_cast<std::size_t>(ch)].clear();
    }
    limiter_.reset();
    onsetFast_ = 0.0;
    onsetSlow_ = 0.0;
    onsetHold_ = 0.0;
    envFollower_ = 0.0;
    envModPrimed_ = false;
    lastEnvSensDb_ = 6.0;
    lastEnvAttackMs_ = 12.0;
    lastEnvReleaseMs_ = 200.0;
    lastVelocity_ = 1.0;
    smoothVelocity_ = 1.0;
    lastWaveBin_ = -1;
    splicePrimed_ = false;
    slotPrimed_ = false;
    for (int m = 0; m < kModCount; ++m)
        telemetry_.source[static_cast<std::size_t>(modulatorSource(m))] = 0.0f;
    for (std::size_t i = 0; i < telemetry_.waveIn.size(); ++i) {
        telemetry_.waveIn[i] = 0.0f;
        telemetry_.waveOut[i] = 0.0f;
    }
}

void Engine::reset() noexcept HBA_NONBLOCKING {
    clearAudio();
    heldKeys_.clear();
    heldMidiPads_.clear();
    keyValue_ = 0.0;
    keyTarget_ = 0.0;
    bendSemitones_ = 0.0;
    modWheel_ = 0.0;
    timbre_ = 0.5;
    aftertouch_ = 0.0;
    wowPhase_ = 0.0;
    flutterPhase_ = 0.0;
    stagePadSlot_ = -1;
    stagePadDown_ = false;
    stagePadEdgeSlot_ = -1;
    stagePadEdge_ = false;
    midiPadSlot_ = -1;
    midiPadDown_ = false;
    midiPadEdgeSlot_ = -1;
    midiPadEdge_ = false;
    lastPlayMode_ = PlayMode::always;
    queuedSlot_ = -1;
    slotPrimed_ = false;
    quantPending_ = false;
    quantRemainingQ_ = 0.0;
    quantTotalQ_ = 0.0;
    oneShotActive_ = false;
    oneShotRemainingQ_ = 0.0;
    slotEngaged_ = true;
    queuedEngage_ = true;
    engageGain_ = 1.0;
    freePpq_ = 0.0;
    notePpq_ = 0.0;
    noteSec_ = 0.0;
    freeSec_ = 0.0;
    releasePpq_ = -1.0;
    noteSeed_ = 0;
    modPlayback_ = {};
    telemetry_ = {};
    telemetry_.sampleRate = static_cast<float>(sampleRate_);
    telemetry_.qualityFactor = qualityFactor_;
}

void Engine::setStagePad(int slot, bool down) noexcept HBA_NONBLOCKING {
    if (down) {
        const int s = std::clamp(slot, 0, kSlotCount - 1);
        stagePadSlot_ = s;
        stagePadDown_ = true;
        stagePadEdgeSlot_ = s;
        stagePadEdge_ = true;
    } else {
        if (slot < 0 || slot == stagePadSlot_)
            stagePadDown_ = false;
    }
}

void Engine::noteOn(int note, int channel) noexcept HBA_NONBLOCKING {
    if (note < 0 || note > 127)
        return;
    heldKeys_.press(note, channel);
    keyTarget_ = std::clamp((static_cast<double>(note) - kKeyRootMidi) / kKeySpanSemitones, -1.0, 1.0);
    notePpq_ = 0.0;
    noteSec_ = 0.0;
    releasePpq_ = -1.0;
    ++noteSeed_;

    if (note >= kMidiBaseNote && note < kMidiBaseNote + kSlotCount) {
        heldMidiPads_.press(note, channel);
        const int s = note - kMidiBaseNote;
        midiPadSlot_ = s;
        midiPadDown_ = true;
        midiPadEdgeSlot_ = s;
        midiPadEdge_ = true;
    }
}

void Engine::noteOff(int note, int channel) noexcept HBA_NONBLOCKING {
    if (note < 0 || note > 127)
        return;
    if (heldKeys_.release(note, channel)) {
        if (heldKeys_.empty())
            releasePpq_ = notePpq_;
        else
            keyTarget_ =
                std::clamp((static_cast<double>(heldKeys_.top()) - kKeyRootMidi) / kKeySpanSemitones, -1.0, 1.0);
    }
    if (heldMidiPads_.release(note, channel)) {
        if (heldMidiPads_.empty()) {
            midiPadDown_ = false;
        } else {
            midiPadSlot_ = heldMidiPads_.top() - kMidiBaseNote;
            midiPadDown_ = true;
        }
    }
}

void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING {
    bendSemitones_ = std::isfinite(semitones) ? static_cast<double>(semitones) : 0.0;
}

void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    modWheel_ = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}

void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    timbre_ = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.5;
}

void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    aftertouch_ = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}

void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    if (!heldKeys_.empty())
        releasePpq_ = notePpq_;
    heldKeys_.clear();
    heldMidiPads_.clear();
    midiPadDown_ = false;
    midiPadEdge_ = false;
}

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING {
    const auto ends = Matrix::ends(params, routes);
    double filterTail = 0.0;
    if (params.on(ParamId::filterOn)) {
        const auto model = filterModelAt(params.choice(ParamId::filterModel));
        const double res = std::max(static_cast<double>(params[ParamId::filterRes]),
                                    static_cast<double>(ends.second[ParamId::filterRes]));
        const bool selfOsc = (model == hba::dsp::FilterModel::ladder6 || model == hba::dsp::FilterModel::ladder12 ||
                              model == hba::dsp::FilterModel::ladder18 || model == hba::dsp::FilterModel::ladder24 ||
                              model == hba::dsp::FilterModel::ms20 || model == hba::dsp::FilterModel::combPos ||
                              model == hba::dsp::FilterModel::combNeg || model == hba::dsp::FilterModel::freqShift) &&
                             res >= 0.85;
        if (selfOsc)
            return std::numeric_limits<double>::infinity();
        filterTail = (model == hba::dsp::FilterModel::combPos || model == hba::dsp::FilterModel::combNeg)
                         ? 0.25 + 1.5 * res * res
                         : 0.05 + 0.45 * res * res;
    }
    return tapeTailSeconds_.load(std::memory_order_relaxed) + filterTail + 0.05;
}

float Engine::readCubic(const RingBuffer& ring, double delaySamples) const noexcept HBA_NONBLOCKING {
    const double d = std::clamp(delaySamples, 1.0, static_cast<double>(maxDelaySamples_ - 4));
    const int i0 = static_cast<int>(d);
    const float f = static_cast<float>(d - static_cast<double>(i0));
    const float xm1 = ring.atOffset(i0 - 1);
    const float x0 = ring.atOffset(i0);
    const float x1 = ring.atOffset(i0 + 1);
    const float x2 = ring.atOffset(i0 + 2);
    const float c0 = x0;
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + c0;
}

float Engine::readSinc(const RingBuffer& ring, double delaySamples) const noexcept HBA_NONBLOCKING {
    const double d =
        std::clamp(delaySamples, static_cast<double>(kSincHalf), static_cast<double>(maxDelaySamples_ - kSincHalf - 2));
    const int i0 = static_cast<int>(d);
    const double frac = d - static_cast<double>(i0);
    const double phaseF = frac * static_cast<double>(kSincPhases);
    const int p0 = std::clamp(static_cast<int>(phaseF), 0, kSincPhases - 1);
    const int p1 = (p0 + 1) & (kSincPhases - 1);
    const float alpha = static_cast<float>(phaseF - static_cast<double>(p0));
    const int i1 = p0 == kSincPhases - 1 ? i0 + 1 : i0;

    float sum0 = 0.0f;
    float sum1 = 0.0f;
    const auto& t0 = sincTable_[static_cast<std::size_t>(p0)];
    const auto& t1 = sincTable_[static_cast<std::size_t>(p1)];
    for (int k = 0; k < kSincTaps; ++k) {
        const int off = k - (kSincHalf - 1);
        sum0 += t0[static_cast<std::size_t>(k)] * ring.atOffset(i0 + off);
        sum1 += t1[static_cast<std::size_t>(k)] * ring.atOffset(i1 + off);
    }
    return sum0 + alpha * (sum1 - sum0);
}

float Engine::readSample(const RingBuffer& ring, double delaySamples) const noexcept HBA_NONBLOCKING {
    if (delaySamples <= 1.0e-6)
        return ring.atOffset(0);
    if (delaySamples < 1.0) {
        const float f = static_cast<float>(delaySamples);
        return ring.atOffset(0) * (1.0f - f) + ring.atOffset(1) * f;
    }
    if (!useSinc_ || delaySamples < static_cast<double>(kSincHalf))
        return readCubic(ring, delaySamples);
    return readSinc(ring, delaySamples);
}

float Engine::processHead(const RingBuffer& ring, HeadReader& head, double targetDelay, double targetVel,
                          double scanSpeed, ReadMode mode, double pitchRatio, double inertiaCoef, double declickSamples,
                          double grainSamples, double grainShimmer, double flutterSamples,
                          double jumpThreshold) const noexcept HBA_NONBLOCKING {
    const double maxD = static_cast<double>(maxDelaySamples_ - kSincHalf - 4);
    const double clampedTarget = std::clamp(targetDelay, 0.0, maxD);

    if (!head.primed) {
        head.smoothDelay = clampedTarget;
        head.prevTarget = clampedTarget;
        head.prevVel = targetVel;
        head.altDelay = clampedTarget;
        head.altVel = targetVel;
        head.xfadePos = 1.0;
        head.frozenAnchor = clampedTarget;
        head.primed = true;
    }

    // Automatic discontinuity detector: crossfade between coasting outgoing head and snapped incoming head.
    const double jump = std::abs(clampedTarget - head.prevTarget);
    if (jump > jumpThreshold) {
        // A single fast automation ramp can exceed the jump threshold on every sample.
        // Keep coasting on the original head until the destination settles.
        if (head.xfadePos > head.xfadeStep) {
            head.altDelay = head.smoothDelay;
            head.altVel = std::clamp(head.prevVel, -3.0, 3.0);
        }
        head.smoothDelay = clampedTarget;
        head.scanSpeed = 0.0;
        head.xfadePos = 0.0;
        head.xfadeStep = 1.0 / std::max(8.0, declickSamples);
    } else {
        head.smoothDelay += inertiaCoef * (clampedTarget - head.smoothDelay);
        head.scanSpeed += inertiaCoef * (scanSpeed - head.scanSpeed);
        targetVel = std::clamp(targetVel + head.scanSpeed, -4.0, 4.0);
    }
    head.prevVel = targetVel;
    head.prevTarget = clampedTarget;

    const double delayWithFlutter = std::clamp(head.smoothDelay + flutterSamples, 0.0, maxD);

    // Pure Tape varispeed sample (with dual-head equal-power jump crossfade).
    const auto readTape = [&]() noexcept HBA_NONBLOCKING -> float {
        const float mainSample = readSample(ring, delayWithFlutter);
        if (head.xfadePos >= 1.0)
            return mainSample;
        // Outgoing head coasts smoothly at its pre-jump playback velocity (dDelay/dn = 1 - vel).
        head.altDelay = std::clamp(head.altDelay + (1.0 - head.altVel), 0.0, maxD);
        const float altSample = readSample(ring, head.altDelay);
        const double angle = head.xfadePos * (0.5 * hba::dsp::kPi);
        const float gMain = static_cast<float>(std::sin(angle));
        const float gAlt = static_cast<float>(std::cos(angle));
        head.xfadePos = std::min(1.0, head.xfadePos + head.xfadeStep);
        return mainSample * gMain + altSample * gAlt;
    };

    if (mode == ReadMode::tape) {
        head.grainInit[0] = false;
        head.grainInit[1] = false;
        head.grainInit[2] = false;
        head.grainPhase = 0.0;
        return readTape();
    }

    // Dual-grain pitch-independent reader (Sync Pitch / Formant) + optional shimmer third grain.
    const auto readGrains = [&](double anchorDelay, double ratio,
                                bool includeShimmer) noexcept HBA_NONBLOCKING -> float {
        const double gLen = std::clamp(grainSamples, 64.0, std::min(16384.0, 0.45 * maxD));
        const double step = 1.0 / gLen;
        const double prevPhase = head.grainPhase;
        head.grainPhase += step;
        if (head.grainPhase >= 1.0)
            head.grainPhase -= 1.0;

        float out = 0.0f;
        const double delayDelta = 1.0 - ratio; // causal delay growth per sample for playback speed `ratio`
        for (int g = 0; g < 2; ++g) {
            const double offset = g == 0 ? 0.0 : 0.5;
            double ph = head.grainPhase + offset;
            if (ph >= 1.0)
                ph -= 1.0;
            double prevPh = prevPhase + offset;
            if (prevPh >= 1.0)
                prevPh -= 1.0;
            if (!head.grainInit[static_cast<std::size_t>(g)] || ph < prevPh) {
                // Re-anchor at window zero-crossing; ensure headroom when ratio > 1 so delay stays causal.
                const double headRoom = ratio > 1.0 ? (ratio - 1.0) * gLen + 8.0 : 4.0;
                double baseDelay = std::clamp(anchorDelay + headRoom, headRoom, maxD);
                // Bounded WSOLA phase-alignment against the currently active peer grain (eliminates comb phasing!).
                const int other = 1 - g;
                if (head.grainInit[static_cast<std::size_t>(other)]) {
                    const int refInt = std::clamp(static_cast<int>(head.grainDelay[static_cast<std::size_t>(other)]),
                                                  32, maxDelaySamples_ - 64);
                    const int maxSearch = std::min(192, static_cast<int>(gLen * 0.2));
                    const int minBase = std::max(static_cast<int>(headRoom), 24) + maxSearch;
                    const int maxBase = maxDelaySamples_ - 64 - maxSearch;
                    if (minBase < maxBase && baseDelay >= static_cast<double>(minBase)) {
                        const int baseInt = std::clamp(static_cast<int>(baseDelay), minBase, maxBase);
                        double bestScore = -1.0e30;
                        int bestOff = 0;
                        for (int off = -maxSearch; off <= maxSearch; off += 4) {
                            double dot = 0.0;
                            for (int k = 0; k < 24; ++k) {
                                const float a = ring.atOffset(refInt - k);
                                const float b = ring.atOffset(baseInt + off - k);
                                dot += static_cast<double>(a) * static_cast<double>(b);
                            }
                            if (dot > bestScore) {
                                bestScore = dot;
                                bestOff = off;
                            }
                        }
                        // Fine 1-sample refinement around the best coarse offset.
                        int fineBest = bestOff;
                        for (int off = std::max(-maxSearch, bestOff - 3); off <= std::min(maxSearch, bestOff + 3);
                             ++off) {
                            double dot = 0.0;
                            for (int k = 0; k < 24; ++k) {
                                const float a = ring.atOffset(refInt - k);
                                const float b = ring.atOffset(baseInt + off - k);
                                dot += static_cast<double>(a) * static_cast<double>(b);
                            }
                            if (dot > bestScore) {
                                bestScore = dot;
                                fineBest = off;
                            }
                        }
                        baseDelay = std::clamp(static_cast<double>(baseInt + fineBest), headRoom, maxD);
                    }
                }
                head.grainDelay[static_cast<std::size_t>(g)] = baseDelay;
                head.grainInit[static_cast<std::size_t>(g)] = true;
            } else {
                head.grainDelay[static_cast<std::size_t>(g)] =
                    std::clamp(head.grainDelay[static_cast<std::size_t>(g)] + delayDelta, 1.0, maxD);
            }
            const float win = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * hba::dsp::kPi * ph));
            out += win * readSample(ring, head.grainDelay[static_cast<std::size_t>(g)]);
        }

        if (includeShimmer && grainShimmer > 0.02) {
            const double shimRatio = std::clamp(ratio * 2.0, 0.25, 4.0);
            double ph = head.grainPhase + 0.25;
            if (ph >= 1.0)
                ph -= 1.0;
            double prevPh = prevPhase + 0.25;
            if (prevPh >= 1.0)
                prevPh -= 1.0;
            if (!head.grainInit[2] || ph < prevPh) {
                const double headRoom = shimRatio > 1.0 ? (shimRatio - 1.0) * gLen + 8.0 : 4.0;
                head.grainDelay[2] = std::clamp(anchorDelay + headRoom, headRoom, maxD);
                head.grainInit[2] = true;
            } else {
                head.grainDelay[2] = std::clamp(head.grainDelay[2] + (1.0 - shimRatio), 1.0, maxD);
            }
            const float win = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * hba::dsp::kPi * ph));
            const float shimAmt = static_cast<float>(0.32 * grainShimmer);
            out = out * (1.0f - 0.25f * shimAmt) + shimAmt * win * readSample(ring, head.grainDelay[2]);
        }
        return out;
    };

    if (mode == ReadMode::syncPitch || mode == ReadMode::formant) {
        // These modes never advance the outgoing tape head. Its fade must not resume on a later switch.
        head.xfadePos = 1.0;
        const double shimmer = std::max(0.0, (grainShimmer - 0.5) * 2.0);
        return readGrains(delayWithFlutter, pitchRatio, shimmer > 0.01);
    }

    // Freeze Grain: crisp Tape varispeed while moving, blooms into living Hann-grain cloud near 0x pause!
    const float tapeSig = readTape();
    const double speedAbs = std::abs(targetVel);
    const double freezeTarget = std::clamp((0.28 - speedAbs) / 0.28, 0.0, 1.0);
    const double blendCoef = 1.0 - std::exp(-1.0 / std::max(1.0, 0.012 * sampleRate_));
    head.freezeBlend += blendCoef * (freezeTarget - head.freezeBlend);
    if (head.freezeBlend < 0.002) {
        head.frozenAnchor = delayWithFlutter;
        head.grainInit[0] = false;
        head.grainInit[1] = false;
        head.grainInit[2] = false;
        head.grainPhase = 0.0;
        return tapeSig;
    }
    // Keep anchor parked on the frozen slice (growing by +1 sample/sample so it stays pinned to that exact moment!)
    if (freezeTarget > 0.5)
        head.frozenAnchor = std::clamp(head.frozenAnchor + 1.0, 4.0, maxD - 256.0);
    else
        head.frozenAnchor = delayWithFlutter;
    const float grainSig = readGrains(head.frozenAnchor, pitchRatio, grainShimmer > 0.15);
    const float mixF = static_cast<float>(head.freezeBlend);
    return tapeSig * (1.0f - mixF) + grainSig * mixF;
}

void Engine::updateSlotMachine(const Params& params, double ppq) noexcept HBA_NONBLOCKING {
    const auto mode = static_cast<PlayMode>(params.choice(ParamId::playMode));
    const double launchQ = kQuantQuarters[static_cast<std::size_t>(params.choice(ParamId::launchQuant))];
    const double releaseQ = kQuantQuarters[static_cast<std::size_t>(params.choice(ParamId::releaseQuant))];
    const int paramSlot = params.choice(ParamId::slot);
    const bool midiEnabled = params.on(ParamId::midiNotes);

    const bool anyLiveDown = stagePadDown_ || (midiEnabled && midiPadDown_);
    const int livePadSlot = stagePadDown_ ? stagePadSlot_ : (midiEnabled && midiPadDown_ ? midiPadSlot_ : -1);
    const bool hasEdge = stagePadEdge_ || (midiEnabled && midiPadEdge_);
    const int edgeSlot = stagePadEdge_ ? stagePadEdgeSlot_ : (midiEnabled && midiPadEdge_ ? midiPadEdgeSlot_ : -1);

    const auto cancelQueued = [&]() noexcept HBA_NONBLOCKING {
        queuedSlot_ = -1;
        quantPending_ = false;
        quantRemainingQ_ = 0.0;
        quantTotalQ_ = 0.0;
    };
    const auto queueTransition = [&](int target, bool engage, double q, bool shot = false) noexcept HBA_NONBLOCKING {
        queuedSlot_ = target;
        queuedEngage_ = engage;
        queuedShot_ = shot;
        quantRemainingQ_ = std::clamp(nextQuantBoundary(ppq, q) - ppq, 0.0, q);
        quantTotalQ_ = std::max(quantRemainingQ_, 1.0e-4);
        quantPending_ = true;
    };

    if (!slotPrimed_) {
        activeSlot_ = paramSlot;
        lastParamSlot_ = paramSlot;
        lastPlayMode_ = mode;
        cancelQueued();
        oneShotActive_ = false;
        oneShotRemainingQ_ = 0.0;
        slotEngaged_ = (mode == PlayMode::always);
        engageGain_ = slotEngaged_ ? 1.0 : 0.0;
        slotPrimed_ = true;
    } else if (mode != lastPlayMode_) {
        lastPlayMode_ = mode;
        cancelQueued();
        oneShotActive_ = false;
        oneShotRemainingQ_ = 0.0;
        if (mode == PlayMode::always)
            slotEngaged_ = true;
        else if (mode == PlayMode::hold)
            slotEngaged_ = anyLiveDown;
        else if (mode == PlayMode::oneShot)
            slotEngaged_ = false;
    }

    // Host automation or chooser slot change queues a switch only when not driven by a live pad press/hold.
    if (paramSlot != lastParamSlot_) {
        lastParamSlot_ = paramSlot;
        if (!hasEdge && !anyLiveDown) {
            const bool keepEngage = (mode == PlayMode::always) ? true : slotEngaged_;
            queueTransition(paramSlot, keepEngage, launchQ);
        }
    }

    if (mode == PlayMode::always) {
        const int want = hasEdge ? edgeSlot : livePadSlot;
        if (want == activeSlot_ && quantPending_)
            cancelQueued();
        else if (want >= 0 && want != activeSlot_ && (!quantPending_ || queuedSlot_ != want))
            queueTransition(want, true, launchQ);
        slotEngaged_ = true;
        oneShotActive_ = false;
    } else if (mode == PlayMode::hold) {
        if (anyLiveDown) {
            const int want = livePadSlot >= 0 ? livePadSlot : paramSlot;
            if (slotEngaged_ && want == activeSlot_) {
                if (quantPending_)
                    cancelQueued();
            } else if (!quantPending_ || queuedSlot_ != want || !queuedEngage_) {
                queueTransition(want, true, launchQ);
            }
        } else {
            if (!slotEngaged_ && quantPending_ && queuedEngage_) {
                cancelQueued();
            } else if (slotEngaged_ && (!quantPending_ || queuedEngage_)) {
                queueTransition(activeSlot_, false, releaseQ);
            }
        }
    } else if (mode == PlayMode::latch) {
        if (hasEdge && edgeSlot >= 0) {
            const bool effectiveOn = quantPending_ ? queuedEngage_ : slotEngaged_;
            const int effectiveSlot = quantPending_ && queuedSlot_ >= 0 ? queuedSlot_ : activeSlot_;
            const bool wantOn = !(effectiveOn && effectiveSlot == edgeSlot);
            const double q = wantOn ? launchQ : releaseQ;
            queueTransition(edgeSlot, wantOn, q);
        }
    } else if (mode == PlayMode::oneShot && hasEdge && edgeSlot >= 0) {
        queueTransition(edgeSlot, true, launchQ, true);
    }
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    if (numSamples <= 0 || left == nullptr || right == nullptr)
        return;

    const double bpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, 20.0, 320.0) : 120.0;
    const double quartersPerSample = bpm / (60.0 * sampleRate_);
    const double ppq = transport.playing && std::isfinite(transport.ppq) ? transport.ppq : freePpq_;
    updateSlotMachine(params, ppq);
    const int untilLaunch = static_cast<int>(std::lround(quantRemainingQ_ / quartersPerSample));
    bool usesWindow = false;
    for (const auto& route : routes_)
        if (route.active() && (route.source == ModSource::window || route.via == ModSource::window)) {
            usesWindow = true;
            break;
        }

    for (int offset = 0; offset < numSamples;) {
        if (quantPending_ && offset == untilLaunch) {
            activeSlot_ = queuedSlot_;
            if (lastPlayMode_ != PlayMode::oneShot || queuedShot_)
                slotEngaged_ = queuedEngage_;
            if (queuedShot_) {
                oneShotActive_ = true;
                oneShotRemainingQ_ = 0.0;
            }
            queuedSlot_ = -1;
            quantPending_ = false;
            quantRemainingQ_ = 0.0;
            quantTotalQ_ = 0.0;
        }
        int count = numSamples - offset;
        if (quantPending_)
            count = std::min(count, untilLaunch - offset);
        if (usesWindow) {
            // At least two ticks fit even a narrow window compressed by Swing, down to one sample.
            const int overrideLen = slots_[static_cast<std::size_t>(activeSlot_)].cycleOverride;
            const int len = overrideLen >= 0 ? overrideLen : params.choice(ParamId::cycleLen);
            const double cycle =
                effectiveCycleQuarters(len, params.choice(ParamId::cycleFeel), params[ParamId::cycleSpeed]);
            const double half = cycle * params[ParamId::spliceWidth] * (1.0 - params[ParamId::cycleSwing]);
            count = std::min(count, std::clamp(static_cast<int>(half / quartersPerSample), 1, 32));
        }
        if (quantPending_)
            quantRemainingQ_ = std::max(0.0, quantRemainingQ_ - count * quartersPerSample);
        const Transport slice{bpm, ppq + offset * quartersPerSample, transport.playing};
        processSlice(params, slice, left + offset, right + offset, count, scLeft ? scLeft + offset : nullptr,
                     scRight ? scRight + offset : nullptr, offset == 0);
        stagePadEdge_ = false;
        midiPadEdge_ = false;
        offset += count;
    }
}

void Engine::processSlice(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                          const float* scLeft, const float* scRight, bool first) noexcept HBA_NONBLOCKING {
    const double quartersPerSample = transport.bpm / (60.0 * sampleRate_);
    const double samplesPerQuarter = (60.0 * sampleRate_) / transport.bpm;
    const double blockSec = static_cast<double>(numSamples) / sampleRate_;

    // 1. Key glide & envelope follower on block input/sidechain (uses prior-block modulated env params when primed).
    const double glideMs = static_cast<double>(params[ParamId::glide]);
    if (glideMs <= 0.1) {
        keyValue_ = keyTarget_;
    } else {
        const double coef = 1.0 - std::exp(-kFollowerTimeConstants * blockSec / (glideMs * 0.001));
        keyValue_ += coef * (keyTarget_ - keyValue_);
    }

    const bool useSc = params.choice(ParamId::envSource) == static_cast<int>(EnvSource::sidechain) && scLeft != nullptr;
    const double preInGainLin = hba::dsp::dbToGain(static_cast<double>(params[ParamId::inputGain]));
    const double envSensDb = envModPrimed_ ? lastEnvSensDb_ : static_cast<double>(params[ParamId::envSens]);
    const double envAttMs = envModPrimed_ ? lastEnvAttackMs_ : static_cast<double>(params[ParamId::envAttack]);
    const double envRelMs = envModPrimed_ ? lastEnvReleaseMs_ : static_cast<double>(params[ParamId::envRelease]);
    const double envSensGain = hba::dsp::dbToGain(envSensDb);
    const double attCoef = 1.0 - std::exp(-kFollowerTimeConstants / (std::max(1.0, envAttMs) * 0.001 * sampleRate_));
    const double relCoef = 1.0 - std::exp(-kFollowerTimeConstants / (std::max(10.0, envRelMs) * 0.001 * sampleRate_));

    float rawInPeak = 0.0f;
    for (int i = 0; i < numSamples; ++i) {
        const float rawL = scrubSample(left[i]);
        const float rawR = scrubSample(right[i]);
        const float scaledL = rawL * static_cast<float>(preInGainLin);
        const float scaledR = rawR * static_cast<float>(preInGainLin);
        rawInPeak = std::max(rawInPeak, std::max(std::abs(scaledL), std::abs(scaledR)));

        const double envInL = useSc ? static_cast<double>(scrubSample(scLeft[i])) : static_cast<double>(scaledL);
        const double envInR = useSc ? static_cast<double>(scrubSample(scRight != nullptr ? scRight[i] : scLeft[i]))
                                    : static_cast<double>(scaledR);
        const double det = std::max(std::abs(envInL), std::abs(envInR)) * envSensGain;
        const double c = det > envFollower_ ? attCoef : relCoef;
        envFollower_ += c * (det - envFollower_);
    }
    const double envClamped = std::clamp(envFollower_, 0.0, 1.0);

    const bool audioActive =
        rawInPeak > 1.0e-5f || envClamped > 1.0e-4 || stagePadDown_ || stagePadEdge_ || midiPadDown_ || midiPadEdge_;
    double blockPpq = transport.ppq;
    if (transport.playing) {
        freePpq_ = transport.ppq + quartersPerSample * static_cast<double>(numSamples);
    } else if (audioActive) {
        blockPpq = freePpq_;
        freePpq_ += quartersPerSample * static_cast<double>(numSamples);
    } else {
        blockPpq = freePpq_;
    }

    const auto& slot = slots_[static_cast<std::size_t>(activeSlot_)];
    const int cycleLenIdx = slot.cycleOverride >= 0 ? slot.cycleOverride : params.choice(ParamId::cycleLen);
    const int cycleFeelIdx = params.choice(ParamId::cycleFeel);

    // Window can drive its own width, phase and speed. Sample the unmodulated left clock
    // once per block so these routes never feed back, even when both Splice amounts are zero.
    const double baseLength = effectiveCycleQuarters(cycleLenIdx, cycleFeelIdx, params[ParamId::cycleSpeed]);
    const double phase =
        resolveCyclePhase(blockPpq, baseLength, params[ParamId::cycleSwing], params[ParamId::cyclePhase]);
    ModSourceValues sources{};
    sources[static_cast<std::size_t>(ModSource::window)] = spliceFrom(params).weight(phase);
    for (int k = 0; k < kMacroCount; ++k)
        sources[static_cast<std::size_t>(macroSource(k))] =
            std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
    sources[static_cast<std::size_t>(ModSource::env)] = envClamped;
    sources[static_cast<std::size_t>(ModSource::platter)] = platterModValue(smoothVelocity_);
    sources[static_cast<std::size_t>(ModSource::key)] = keyValue_;
    sources[static_cast<std::size_t>(ModSource::bend)] = bendSourceValue(bendSemitones_);
    sources[static_cast<std::size_t>(ModSource::wheel)] = modWheel_;
    sources[static_cast<std::size_t>(ModSource::slide)] = timbre_ * 2.0 - 1.0;
    sources[static_cast<std::size_t>(ModSource::pressure)] = aftertouch_;

    const hba::dsp::LaneClock clock{
        transport.playing ? transport.ppq : blockPpq, notePpq_, freeSec_, noteSec_, releasePpq_, noteSeed_};
    // Motion settings read the previous tick's lane sends so circular routes have a single-tick delay.
    for (int m = 0; m < kModCount; ++m) {
        const auto index = static_cast<std::size_t>(modulatorSource(m));
        sources[index] = telemetry_.source[index];
    }
    const auto beforeMotion = sources;
    double motionScale = static_cast<double>(params[ParamId::motion]);
    const ModConfigs mods = runModulators(params, routes_, modCurves_, clock, sources, motionScale, modPlayback_);
    if (transport.playing || audioActive || !heldKeys_.empty()) {
        freeSec_ += blockSec;
        if (!heldKeys_.empty() || releasePpq_ >= 0.0) {
            notePpq_ += quartersPerSample * static_cast<double>(numSamples);
            noteSec_ += blockSec;
        }
    }

    auto sums = Matrix::sums(routes_, sources, telemetry_.route);
    for (std::size_t i = 0; i < routes_.size(); ++i) {
        const auto& route = routes_[i];
        if (!route.active() || static_cast<std::size_t>(route.dest) >= sums.size() ||
            spec(modDestInfo(route.dest).param).section != Section::motion)
            continue;
        const double send = hba::core::routeSend(route, beforeMotion, kModSources);
        sums[static_cast<std::size_t>(route.dest)] += send - hba::core::routeSend(route, sources, kModSources);
        telemetry_.route[i] = static_cast<float>(send);
    }
    const Params played = Matrix::apply(params, sums);
    lastEnvSensDb_ = static_cast<double>(played[ParamId::envSens]);
    lastEnvAttackMs_ = static_cast<double>(played[ParamId::envAttack]);
    lastEnvReleaseMs_ = static_cast<double>(played[ParamId::envRelease]);
    envModPrimed_ = true;

    const double inGainLin = hba::dsp::dbToGain(static_cast<double>(played[ParamId::inputGain]));

    // Read played parameters for this block.
    const int origin = played.choice(ParamId::spliceSlot);
    constexpr auto scanIndex = static_cast<std::size_t>(ParamId::padScan) - kSpliceFirst;
    const int rampSamples = static_cast<int>(std::lround(0.003 * sampleRate_));
    for (std::size_t i = 0; i < spliceRamps_.size(); ++i) {
        auto& ramp = spliceRamps_[i];
        const double target = played.values[kSpliceFirst + i];
        if (!splicePrimed_)
            ramp.snap(target);
        else if (target != ramp.target) {
            // Move the ramp start onto the nearest turn. Its target stays in host units
            // so splitting a ramp into shorter blocks never restarts it.
            if (i == scanIndex) {
                if (target - ramp.value > kSlotCount * 0.5)
                    ramp.value += kSlotCount;
                else if (ramp.value - target > kSlotCount * 0.5)
                    ramp.value -= kSlotCount;
            }
            ramp.to(target, rampSamples);
        }
    }
    splicePrimed_ = true;
    const double cycleSpeed = static_cast<double>(played[ParamId::cycleSpeed]);
    const double cycleQuarters = effectiveCycleQuarters(cycleLenIdx, cycleFeelIdx, cycleSpeed);
    const bool shot = oneShotActive_ && slotEngaged_;
    if (shot && oneShotRemainingQ_ <= 0.0)
        oneShotRemainingQ_ = cycleQuarters;
    const double cycleSwing = static_cast<double>(played[ParamId::cycleSwing]);
    const double cyclePhaseDeg = static_cast<double>(played[ParamId::cyclePhase]);

    const double masterTimeDepth = static_cast<double>(played[ParamId::timeDepth]);
    const double scrubOffset = static_cast<double>(played[ParamId::scrubOffset]);
    const auto readMode = static_cast<ReadMode>(played.choice(ParamId::readMode));
    const double totalPitchSt = std::clamp(
        static_cast<double>(played[ParamId::pitchShift]) + static_cast<double>(slot.pitchOffsetSt), -24.0, 24.0);
    const double pitchRatio = std::exp2(totalPitchSt / 12.0);
    const double inertiaMs = static_cast<double>(played[ParamId::platterInertia]);
    const double inertiaCoef = inertiaMs <= 0.05 ? 1.0 : 1.0 - std::exp(-1.0 / (inertiaMs * 0.001 * sampleRate_));
    const double declickSamples = std::max(8.0, static_cast<double>(played[ParamId::declickMs]) * 0.001 * sampleRate_);
    const double transientKeep = std::clamp(static_cast<double>(played[ParamId::transientKeep]), 0.0, 1.0);

    const bool multiband = played.on(ParamId::multiband);
    const double lowSplitHz = std::clamp(static_cast<double>(played[ParamId::lowSplit]), 40.0, 600.0);
    const double highSplitHz =
        std::clamp(static_cast<double>(played[ParamId::highSplit]), std::max(lowSplitHz * 1.5, 800.0), 12000.0);
    const auto cLo = hba::dsp::butterworth(lowSplitHz, sampleRate_);
    const auto cHi = hba::dsp::butterworth(highSplitHz, sampleRate_);

    const std::array<double, kBandCount> bandTime{{
        static_cast<double>(played[ParamId::lowTime]),
        static_cast<double>(played[ParamId::midTime]),
        static_cast<double>(played[ParamId::highTime]),
    }};
    const std::array<BandScale, kBandCount> bandScale{{
        static_cast<BandScale>(played.choice(ParamId::lowScale)),
        static_cast<BandScale>(played.choice(ParamId::midScale)),
        static_cast<BandScale>(played.choice(ParamId::highScale)),
    }};
    const bool subMono = played.on(ParamId::subMono);
    const double stereoSlip = std::clamp(static_cast<double>(played[ParamId::stereoSlip]), -1.0, 1.0);
    const double stereoPhaseOffDeg = stereoSlip * 90.0; // up to +/- 1/4 cycle L/R phase slip
    const double grainSamples = static_cast<double>(played[ParamId::grainSize]) * 0.001 * sampleRate_;
    const double grainDensity = static_cast<double>(played[ParamId::grainDensity]);
    const double tapeFlutter = static_cast<double>(played[ParamId::tapeFlutter]);

    const double masterGateDepth = std::clamp(static_cast<double>(played[ParamId::gateDepth]), 0.0, 1.0);
    const double gateSmoothMs = std::max(0.5, static_cast<double>(played[ParamId::gateSmooth]));
    const double gateSmoothCoef = 1.0 - std::exp(-1.0 / (gateSmoothMs * 0.001 * sampleRate_));
    const std::array<double, kBandCount> bandGate{{
        masterGateDepth * static_cast<double>(played[ParamId::lowGate]),
        masterGateDepth * static_cast<double>(played[ParamId::midGate]),
        masterGateDepth * static_cast<double>(played[ParamId::highGate]),
    }};

    const bool filterOn = played.on(ParamId::filterOn);
    const auto filterModel = filterModelAt(played.choice(ParamId::filterModel));
    const double baseCutoffHz = static_cast<double>(played[ParamId::filterCutoff]);
    const double filterRes = static_cast<double>(played[ParamId::filterRes]);
    const double filterShape = static_cast<double>(played[ParamId::filterShape]);
    const double filterVelTrack = static_cast<double>(played[ParamId::filterVelTrack]);
    const double drive = std::clamp(static_cast<double>(played[ParamId::drive]), 0.0, 1.0);
    const double driveGain = driveInputGain(drive);
    const double driveWet = driveWetMix(drive);
    const double driveMakeup = driveMakeupGain(drive);
    const double tiltDb = static_cast<double>(played[ParamId::tilt]);
    const auto tiltCoefs = hba::dsp::TiltCoefs::make(tiltDb, sampleRate_);
    const double formantTiltDb = readMode == ReadMode::formant ? std::clamp(-0.28 * totalPitchSt, -9.0, 9.0) : 0.0;
    const auto formantCoefs = hba::dsp::TiltCoefs::make(formantTiltDb, sampleRate_);

    const double mix = std::clamp(static_cast<double>(played[ParamId::mix]), 0.0, 1.0);
    const double outGainLin = hba::dsp::dbToGain(static_cast<double>(played[ParamId::outputGain]));
    const bool limitOn = played.on(ParamId::limit);
    const double ceilingLin = hba::dsp::dbToGain(static_cast<double>(played[ParamId::ceiling]));

    const double jumpThreshold = std::max(12.0, 0.002 * sampleRate_);
    double engageTarget = slotEngaged_ ? 1.0 : 0.0;
    const double engageCoef = 1.0 - std::exp(-1.0 / std::max(1.0, 0.004 * sampleRate_));
    const double smoothVelCoef = 1.0 - std::exp(-1.0 / std::max(1.0, 0.002 * sampleRate_));
    const double onsetFastCoef = 1.0 - std::exp(-1.0 / std::max(1.0, 0.0015 * sampleRate_));
    const double onsetSlowCoef = 1.0 - std::exp(-1.0 / std::max(1.0, 0.035 * sampleRate_));
    const double onsetDecay = std::exp(-1.0 / std::max(1.0, 0.014 * sampleRate_));
    const double wowInc = 2.0 * hba::dsp::kPi * 0.65 / sampleRate_;
    const double flutInc = 2.0 * hba::dsp::kPi * 5.8 / sampleRate_;
    const double maxFlutterSamples = tapeFlutter * 0.0055 * sampleRate_;

    float blockInPeakL = first ? 0.0f : telemetry_.inPeakL;
    float blockInPeakR = first ? 0.0f : telemetry_.inPeakR;
    float blockOutPeakL = first ? 0.0f : telemetry_.outPeakL;
    float blockOutPeakR = first ? 0.0f : telemetry_.outPeakR;
    double blockMaxGrDb = first ? 0.0 : telemetry_.gainReductionDb;
    auto bandPeaks = first ? std::array<float, kBandCount>{} : telemetry_.bandLevel;
    double endPhase = 0.0;
    double endDelayNormL = 0.0;
    double endDelayNormR = 0.0;
    double endVel = 1.0;
    double endGate = 1.0;

    std::array<float, hba::dsp::kMaxOversampling> osBufL{};
    std::array<float, hba::dsp::kMaxOversampling> osBufR{};

    for (int i = 0; i < numSamples; ++i) {
        const double rawL = static_cast<double>(scrubSample(left[i]));
        const double rawR = static_cast<double>(scrubSample(right[i]));
        const double inL = rawL * inGainLin;
        const double inR = rawR * inGainLin;
        blockInPeakL = std::max(blockInPeakL, static_cast<float>(std::abs(inL)));
        blockInPeakR = std::max(blockInPeakR, static_cast<float>(std::abs(inR)));

        // Dry path aligned to oversampler latency (and LR4 allpass phase when Multiband is active).
        double dryAlignedL = dryAlign_[0].process(rawL);
        double dryAlignedR = dryAlign_[1].process(rawR);
        if (multiband) {
            dryAlignedL = dryApHi_[0].process(cHi, dryApLo_[0].process(cLo, dryAlignedL));
            dryAlignedR = dryApHi_[1].process(cHi, dryApLo_[1].process(cLo, dryAlignedR));
        }

        // Live onset detector for Transient Keep.
        const double instPeak = std::max(std::abs(inL), std::abs(inR));
        onsetFast_ += onsetFastCoef * (instPeak - onsetFast_);
        onsetSlow_ += onsetSlowCoef * (instPeak - onsetSlow_);
        if (onsetFast_ > 1.85 * onsetSlow_ + 0.018)
            onsetHold_ = 1.0;
        else
            onsetHold_ *= onsetDecay;

        // Cycle phase & flutter LFO.
        const double samplePpq = blockPpq + quartersPerSample * static_cast<double>(i);
        const double phaseL = resolveCyclePhase(samplePpq, cycleQuarters, cycleSwing, cyclePhaseDeg);
        const double swingRate =
            cycleSwing > 0.5
                ? 0.5 / (hba::dsp::frac(samplePpq / hba::dsp::kLaneSwingPairQuarters) < cycleSwing ? cycleSwing
                                                                                                   : 1.0 - cycleSwing)
                : 1.0;
        const auto clockSpeed = [swingRate](double v) noexcept HBA_NONBLOCKING {
            return swingRate == 1.0 ? v : std::clamp(1.0 - (1.0 - v) * swingRate, -4.0, 4.0);
        };
        const bool hasStereoSlip = std::abs(stereoSlip) > 1.0e-5;
        const double phaseR =
            hasStereoSlip ? resolveCyclePhase(samplePpq, cycleQuarters, cycleSwing, cyclePhaseDeg + stereoPhaseOffDeg)
                          : phaseL;

        wowPhase_ += wowInc;
        if (wowPhase_ > 2.0 * hba::dsp::kPi)
            wowPhase_ -= 2.0 * hba::dsp::kPi;
        flutterPhase_ += flutInc;
        if (flutterPhase_ > 2.0 * hba::dsp::kPi)
            flutterPhase_ -= 2.0 * hba::dsp::kPi;
        const double flutterL = maxFlutterSamples * (0.65 * std::sin(wowPhase_) + 0.35 * std::sin(flutterPhase_));
        const double flutterR =
            maxFlutterSamples * (0.65 * std::sin(wowPhase_ + 1.1) + 0.35 * std::sin(flutterPhase_ + 1.9));

        engageGain_ += engageCoef * (engageTarget - engageGain_);
        if (shot && slotEngaged_ && (oneShotRemainingQ_ -= quartersPerSample) <= 1.0e-10) {
            slotEngaged_ = false;
            oneShotActive_ = false;
            engageTarget = 0.0;
        }
        auto splice = spliceFrom([&](ParamId id) noexcept HBA_NONBLOCKING {
            return spliceRamps_[static_cast<std::size_t>(id) - kSpliceFirst].next();
        });
        const double previous = spliceRamps_[scanIndex].value;
        const auto scan = padScan(origin, scanPosition(spliceRamps_[scanIndex].next()));
        const auto& donor = slots_[static_cast<std::size_t>(scan.first)];
        splice.next = &slots_[static_cast<std::size_t>(scan.second)];
        splice.blend = scan.mix;
        const auto read = [&](const Splice::Head& position, int band, int ch) noexcept HBA_NONBLOCKING {
            const auto bi = static_cast<std::size_t>(band);
            const auto ci = static_cast<std::size_t>(ch);
            const double target = position.delay * samplesPerQuarter;
            double scanSpeed = 0.0;
            if (previous != spliceRamps_[scanIndex].value && splice.amount > 0.0) {
                // Isolate motion across pads from the curve's own speed by sampling both at the same phase.
                const auto from = padScan(origin, scanPosition(previous));
                auto prior = splice;
                prior.next = &slots_[static_cast<std::size_t>(from.second)];
                prior.blend = from.mix;
                const double delay =
                    prior.delay(slot, slots_[static_cast<std::size_t>(from.first)], ch == 0 ? phaseL : phaseR,
                                cycleQuarters, masterTimeDepth, multiband ? bandTime[bi] : 1.0,
                                multiband ? bandScale[bi] : BandScale::unity, scrubOffset, band);
                const double maxD = static_cast<double>(maxDelaySamples_ - kSincHalf - 4);
                scanSpeed = std::min(delay * samplesPerQuarter, maxD) - std::min(target, maxD);
            }
            return static_cast<double>(processHead(
                rings_[bi][ci], heads_[bi][ci], target, clockSpeed(position.velocity), scanSpeed, readMode, pitchRatio,
                inertiaCoef, declickSamples, grainSamples, grainDensity, ch == 0 ? flutterL : flutterR, jumpThreshold));
        };

        double wetL = 0.0;
        double wetR = 0.0;
        double dryRefL = inL;
        double dryRefR = inR;
        double curDelayBeatsL = 0.0;
        double curDelayBeatsR = 0.0;
        double curVel = 1.0;
        double curGate = 1.0;

        if (!multiband) {
            // Full-band path (zero crossover phase shift when multiband is off).
            rings_[1][0].push(static_cast<float>(inL));
            rings_[1][1].push(static_cast<float>(inR));

            const auto leftHead =
                splice.head(slot, donor, phaseL, cycleQuarters, masterTimeDepth, 1.0, BandScale::unity, scrubOffset);
            const auto rightHead = hasStereoSlip ? splice.head(slot, donor, phaseR, cycleQuarters, masterTimeDepth, 1.0,
                                                               BandScale::unity, scrubOffset)
                                                 : leftHead;
            curDelayBeatsL = leftHead.delay;
            curDelayBeatsR = rightHead.delay;
            const double readL = read(leftHead, 1, 0);
            const double readR = read(rightHead, 1, 1);
            curVel = heads_[1][0].prevVel;

            const double gTargetL = splice.gain(slot, donor, phaseL, masterGateDepth);
            const double gTargetR = hasStereoSlip ? splice.gain(slot, donor, phaseR, masterGateDepth) : gTargetL;
            gateSmoothState_[1][0] += gateSmoothCoef * (gTargetL - gateSmoothState_[1][0]);
            gateSmoothState_[1][1] += gateSmoothCoef * (gTargetR - gateSmoothState_[1][1]);
            curGate = gateSmoothState_[1][0];

            wetL = readL * gateSmoothState_[1][0];
            wetR = readR * gateSmoothState_[1][1];

            if (subMono) {
                double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
                subSplit_[0].process(cLo, wetL, loL, hiL);
                subSplit_[1].process(cLo, wetR, loR, hiR);
                const double monoLo = 0.5 * (loL + loR);
                wetL = monoLo + hiL;
                wetR = monoLo + hiR;
            }
            bandPeaks[1] = std::max(bandPeaks[1], static_cast<float>(std::max(std::abs(wetL), std::abs(wetR))));
        } else {
            // Phase-coherent 3-band Linkwitz-Riley split (Low / Mid / High).
            std::array<double, kBandCount> inBandL{}, inBandR{};
            split_[0].process(cLo, cHi, inL, inBandL[0], inBandL[1], inBandL[2]);
            split_[1].process(cLo, cHi, inR, inBandR[0], inBandR[1], inBandR[2]);
            dryRefL = inBandL[0] + inBandL[1] + inBandL[2];
            dryRefR = inBandR[0] + inBandR[1] + inBandR[2];

            for (int b = 0; b < kBandCount; ++b) {
                const auto bi = static_cast<std::size_t>(b);
                rings_[bi][0].push(static_cast<float>(inBandL[bi]));
                rings_[bi][1].push(static_cast<float>(inBandR[bi]));

                const auto leftHead = splice.head(slot, donor, phaseL, cycleQuarters, masterTimeDepth, bandTime[bi],
                                                  bandScale[bi], scrubOffset, b);
                const auto rightHead = hasStereoSlip ? splice.head(slot, donor, phaseR, cycleQuarters, masterTimeDepth,
                                                                   bandTime[bi], bandScale[bi], scrubOffset, b)
                                                     : leftHead;
                double bL = read(leftHead, b, 0);
                double bR = read(rightHead, b, 1);
                if (b == 1) {
                    curDelayBeatsL = leftHead.delay;
                    curDelayBeatsR = rightHead.delay;
                    curVel = heads_[bi][0].prevVel;
                }

                const double gTargetL = splice.gain(slot, donor, phaseL, bandGate[bi], b);
                const double gTargetR = hasStereoSlip ? splice.gain(slot, donor, phaseR, bandGate[bi], b) : gTargetL;
                gateSmoothState_[bi][0] += gateSmoothCoef * (gTargetL - gateSmoothState_[bi][0]);
                gateSmoothState_[bi][1] += gateSmoothCoef * (gTargetR - gateSmoothState_[bi][1]);
                if (b == 1)
                    curGate = gateSmoothState_[bi][0];

                bL *= gateSmoothState_[bi][0];
                bR *= gateSmoothState_[bi][1];

                if (b == 0 && subMono) {
                    const double mono = 0.5 * (bL + bR);
                    bL = mono;
                    bR = mono;
                }
                bandPeaks[bi] = std::max(bandPeaks[bi], static_cast<float>(std::max(std::abs(bL), std::abs(bR))));
                wetL += bL;
                wetR += bR;
            }
        }

        // Transient Keep: punch clean phase-matched incoming attacks right through the warp!
        if (transientKeep > 1.0e-4 && onsetHold_ > 1.0e-4) {
            const double punch = std::clamp(transientKeep * onsetHold_, 0.0, 1.0);
            wetL = wetL * (1.0 - punch) + dryRefL * punch;
            wetR = wetR * (1.0 - punch) + dryRefR * punch;
        }

        // Formant tilt compensation when Formant read mode is selected.
        if (std::abs(formantTiltDb) > 1.0e-4) {
            wetL = formantTilt_[0].process(formantCoefs, wetL);
            wetR = formantTilt_[1].process(formantCoefs, wetR);
        }

        // Slot engage fade (for Hold / Latch / One-Shot dry-to-wet performance transitions).
        wetL = dryRefL + engageGain_ * (wetL - dryRefL);
        wetR = dryRefR + engageGain_ * (wetR - dryRefR);

        // Velocity-coupled filter cutoff (sample-rate invariant 2 ms smoothing).
        smoothVelocity_ += smoothVelCoef * (curVel - smoothVelocity_);
        const double effCutoff =
            velocityFilterCutoff(baseCutoffHz, smoothVelocity_, filterVelTrack, sampleRate_ * qualityFactor_);
        if (filterOn)
            filterCoefs_.set({filterModel, effCutoff, filterRes, filterShape, true}, filterRate_);

        // Oversampled ADAA2 Drive + 23-Model Studio Filter stage.
        os_[0].up(static_cast<float>(wetL), osBufL.data());
        os_[1].up(static_cast<float>(wetR), osBufR.data());
        for (int k = 0; k < qualityFactor_; ++k) {
            double sL = static_cast<double>(osBufL[static_cast<std::size_t>(k)]);
            double sR = static_cast<double>(osBufR[static_cast<std::size_t>(k)]);
            if (drive > 1.0e-6) {
                const double satL = adaa_[0].process(driveGain * sL) * driveMakeup;
                const double satR = adaa_[1].process(driveGain * sR) * driveMakeup;
                sL = (1.0 - driveWet) * sL + driveWet * satL;
                sR = (1.0 - driveWet) * sR + driveWet * satR;
            }
            if (filterOn) {
                sL = filter_[0].process(filterCoefs_, sL, -1.0);
                sR = filter_[1].process(filterCoefs_, sR, 1.0);
            }
            osBufL[static_cast<std::size_t>(k)] = static_cast<float>(sL);
            osBufR[static_cast<std::size_t>(k)] = static_cast<float>(sR);
        }
        wetL = static_cast<double>(os_[0].down(osBufL.data()));
        wetR = static_cast<double>(os_[1].down(osBufR.data()));

        // Post-filter 1 kHz spectral tilt.
        if (std::abs(tiltDb) > 1.0e-5) {
            wetL = tilt_[0].process(tiltCoefs, wetL);
            wetR = tilt_[1].process(tiltCoefs, wetR);
        }

        // Phase-aligned dry/wet blend + output trim + safety limiter.
        double outL = (dryAlignedL + mix * (wetL - dryAlignedL)) * outGainLin;
        double outR = (dryAlignedR + mix * (wetR - dryAlignedR)) * outGainLin;

        if (limitOn) {
            limiter_.process(outL, outR, ceilingLin, 1.0);
            const double g = limiter_.gain();
            if (g < 0.9999)
                blockMaxGrDb = std::max(blockMaxGrDb, -20.0 * std::log10(std::max(g, 1.0e-6)));
        } else {
            // Keep latency identical when Limit is toggled off.
            limiter_.process(outL, outR, 100.0, 0.0);
            hba::dsp::softClipLinked(outL, outR, 1.4, 2.0);
        }

        const float finalL = scrubSample(static_cast<float>(outL));
        const float finalR = scrubSample(static_cast<float>(outR));
        left[i] = finalL;
        right[i] = finalR;
        blockOutPeakL = std::max(blockOutPeakL, std::abs(finalL));
        blockOutPeakR = std::max(blockOutPeakR, std::abs(finalR));

        // Populate scrolling live audio waveform ring for the stage canvas.
        const int bin = std::clamp(static_cast<int>(phaseL * static_cast<double>(kWaveBins)), 0, kWaveBins - 1);
        const float inAmp = static_cast<float>(std::min(1.0, std::max(std::abs(inL), std::abs(inR))));
        const float outAmp = std::min(1.0f, std::max(std::abs(finalL), std::abs(finalR)));
        if (bin != lastWaveBin_) {
            telemetry_.waveIn[static_cast<std::size_t>(bin)] = inAmp;
            telemetry_.waveOut[static_cast<std::size_t>(bin)] = outAmp;
            lastWaveBin_ = bin;
        } else {
            const auto bi = static_cast<std::size_t>(bin);
            if (inAmp > telemetry_.waveIn[bi])
                telemetry_.waveIn[bi] = inAmp;
            if (outAmp > telemetry_.waveOut[bi])
                telemetry_.waveOut[bi] = outAmp;
        }

        endPhase = phaseL;
        endDelayNormL = cycleQuarters > 1.0e-6 ? std::clamp(curDelayBeatsL / cycleQuarters, 0.0, 1.0) : 0.0;
        endDelayNormR = cycleQuarters > 1.0e-6 ? std::clamp(curDelayBeatsR / cycleQuarters, 0.0, 1.0) : 0.0;
        endVel = curVel;
        endGate = curGate;
    }

    lastVelocity_ = endVel;

    telemetry_.sampleRate = static_cast<float>(sampleRate_);
    telemetry_.qualityFactor = qualityFactor_;
    telemetry_.active = (!first && telemetry_.active) || transport.playing || blockInPeakL > 1.0e-5f ||
                        blockInPeakR > 1.0e-5f || blockOutPeakL > 1.0e-5f || blockOutPeakR > 1.0e-5f ||
                        envClamped > 1.0e-4 || !heldKeys_.empty() || stagePadDown_ || midiPadDown_;
    telemetry_.slotEngaged = slotEngaged_;
    telemetry_.activeSlot = activeSlot_;
    telemetry_.queuedSlot = quantPending_ ? queuedSlot_ : -1;
    telemetry_.cyclePhase = static_cast<float>(endPhase);
    telemetry_.readDelayNorm = static_cast<float>(endDelayNormL);
    telemetry_.readDelayNormR = static_cast<float>(endDelayNormR);
    telemetry_.platterVelocity = static_cast<float>(endVel);
    telemetry_.gateGain = static_cast<float>(endGate);
    telemetry_.transientActivity = static_cast<float>(onsetHold_);
    telemetry_.quantProgress = quantPending_ && quantTotalQ_ > 1.0e-5
                                   ? static_cast<float>(std::clamp(1.0 - quantRemainingQ_ / quantTotalQ_, 0.0, 1.0))
                                   : 0.0f;
    telemetry_.cycleQuarters = static_cast<float>(cycleQuarters);
    telemetry_.note = heldKeys_.top();
    telemetry_.noteHeld = !heldKeys_.empty();
    telemetry_.envLevel = static_cast<float>(envClamped);
    telemetry_.inPeakL = blockInPeakL;
    telemetry_.inPeakR = blockInPeakR;
    telemetry_.outPeakL = blockOutPeakL;
    telemetry_.outPeakR = blockOutPeakR;
    telemetry_.gainReductionDb = static_cast<float>(blockMaxGrDb);
    telemetry_.bandLevel = bandPeaks;
    telemetry_.played = played.values;
    for (std::size_t i = 0; i < spliceRamps_.size(); ++i)
        telemetry_.played[kSpliceFirst + i] = static_cast<float>(spliceRamps_[i].value);
    telemetry_.played[kSpliceFirst + scanIndex] = static_cast<float>(scanPosition(spliceRamps_[scanIndex].value));
    for (std::size_t s = 0; s < kModSourceCount; ++s)
        telemetry_.source[s] = static_cast<float>(sources[s]);
    for (int m = 0; m < kModCount; ++m) {
        const auto mi = static_cast<std::size_t>(m);
        const auto lt = hba::dsp::resolveLaneTime(mods, m);
        telemetry_.modTime[mi] = lt;
        telemetry_.modPhase[mi] = static_cast<float>(hba::dsp::laneTimePhase(lt, clock));
        telemetry_.modValue[mi] = static_cast<float>(sources[static_cast<std::size_t>(modulatorSource(m))]);
        telemetry_.modClock[mi] = hba::dsp::laneModeIsFree(lt.mode)
                                      ? (lt.mode == hba::dsp::LaneMode::freeRetrig ? clock.noteSec : clock.freeSec)
                                      : (lt.mode == hba::dsp::LaneMode::retrig ? clock.notePpq : clock.hostPpq);
    }
}

} // namespace tl
