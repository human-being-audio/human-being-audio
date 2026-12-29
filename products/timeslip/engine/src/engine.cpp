// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/engine.h"
#include "tl/splice.h"

#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/sample_reader.h>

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
    written = 0;
}

void Engine::RingBuffer::clear() noexcept HBA_NONBLOCKING {
    // Recall runs in a host callback. Invalidate the old tape without writing up to 128 MiB.
    written = 0;
}

void Engine::HeadReader::reset() noexcept HBA_NONBLOCKING {
    air.step = -1;
    air.brake = 0.0;
    stopDc.reset();
    stopBlend = 0.0;
    smoothDelay = 0.0;
    readDelay = 0.0;
    travel = 1.0;
    prevTarget = 0.0;
    prevVel = 1.0;
    scanSpeed = 0.0;
    altDelay = 0.0;
    altVel = 1.0;
    xfadePos = 1.0;
    xfadeStep = 0.005;
    primed = false;
    stopGrains();
    pitched.snap(0.0);
    grainMix = 0.0;
    freezeBlend = 0.0;
    frozenAnchor = 0.0;
}

Engine::Engine() { prepare(48000.0, 4); }

void Engine::prepare(double sampleRate, int qualityFactor) {
    sampleRate_ = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 48000.0;
    qualityFactor_ = (qualityFactor == 2 || qualityFactor == 4 || qualityFactor == 8) ? qualityFactor : 4;
    using Reader = hba::dsp::SampleReader;
    const auto& table = Reader::sharedTable();
    const std::size_t kernel = qualityFactor_ == 2 ? 1 : 0;
    kernelHalf_ = qualityFactor_ == 8 ? Reader::kSeamHalfTaps : Reader::kHalfTapsOf[kernel];
    kernel_ = qualityFactor_ == 8 ? table.seamValue.data() : table.value[kernel].data();
    slope_ = qualityFactor_ == 8 ? table.seamSlope.data() : table.slope[kernel].data();

    // 8 seconds of causal delay capacity per band/channel (power-of-2 ring buffer).
    const int minCap = static_cast<int>(std::ceil(sampleRate_ * 8.0)) + 256;
    freezeCoef_ = 1.0 - std::exp(-1.0 / (0.012 * sampleRate_));
    headSmoothing_ = 1.0 - std::exp(-1.0 / (0.002 * sampleRate_));
    for (std::size_t b = 0; b < tapes; ++b) {
        for (std::size_t ch = 0; ch < 2; ++ch) {
            rings_[b][ch].prepare(minCap);
            heads_[b][ch].stopDc.prepare(12.0, sampleRate_);
        }
    }
    maxDelaySamples_ = std::max(1024, (rings_[0][0].mask + 1) - 64);

    traces_.prepare(maxDelaySamples_, sampleRate_);
    hits_.prepare(rings_[full][0].mask + 1, sampleRate_);
    // Close notes can cancel for a grain. Spread the observations across the beat
    // and keep the longest look back last for the tape bound in periodMatch.
    constexpr std::array<double, 16> tapMs{0.12, 5.41,  70.71, 10.76,  33.35, 15.15, 55.34, 88.51,
                                           21.8, 41.25, 72.91, 109.54, 0.04,  93.98, 38.71, 113.12};
    static_assert(*std::max_element(tapMs.begin(), tapMs.end()) == tapMs.back(), "Put the largest grain tap last");
    for (std::size_t k = 0; k < matchTaps_.size(); ++k)
        matchTaps_[k] = static_cast<int>(std::ceil(0.001 * sampleRate_ * tapMs[k]));
    const double osRate = sampleRate_ * static_cast<double>(qualityFactor_);
    trailStep_ = static_cast<int>(std::round(sampleRate_ / 32.0));
    airHop_ = static_cast<int>(std::lround(sampleRate_ * 0.006));
    filter_.prepare(osRate);
    body_.prepare(sampleRate_);
    for (int ch = 0; ch < 2; ++ch) {
        os_[static_cast<std::size_t>(ch)].prepare(qualityFactor_, sampleRate_);
        dryAlign_[static_cast<std::size_t>(ch)].prepare(os_[0].latencySamples());
    }
    limiter_.prepare(sampleRate_);
    latencySamples_ = os_[0].latencySamples() + limiter_.latency();
    // A tail query can run concurrently with slot edits. The longest reachable delay is bounded by
    // the prepared tape, even at the slowest tempo or when the next pad overrides the global clock.
    tapeTailSeconds_.store(static_cast<double>(maxDelaySamples_ + latencySamples_) / sampleRate_,
                           std::memory_order_relaxed);
    reset();
}

void Engine::clearAudio() noexcept HBA_NONBLOCKING {
    for (int b = 0; b < tapes; ++b) {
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
        tilt_[static_cast<std::size_t>(ch)].reset();
        dryAlign_[static_cast<std::size_t>(ch)].clear();
    }
    filter_.reset();
    body_.reset();
    limiter_.reset();
    hits_.clear();
    traces_.clear();
    telemetry_.traces.clear();
    for (std::size_t i = 0; i < kTraceCount; ++i)
        telemetry_.source[kTraceFirst + i] = 0;
    hitRemaining_ = 0.0;
    telemetry_.hitRising = false;
    telemetry_.source[static_cast<std::size_t>(ModSource::tapeHit)] = 0.0f;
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
    rampsPrimed_ = false;
    brake_ = 0.0;
    trailSamples_ = 0;
    telemetry_.trail.next = telemetry_.trail.count = 0;
    telemetry_.airGain = 0.0f;
    telemetry_.source[static_cast<std::size_t>(ModSource::brake)] = 0.0f;
    slotPrimed_ = false;
    for (int m = 0; m < kModCount; ++m)
        telemetry_.source[static_cast<std::size_t>(modulatorSource(m))] = 0.0f;
    for (std::size_t i = 0; i < telemetry_.waveIn.size(); ++i) {
        telemetry_.waveIn[i] = 0.0f;
        telemetry_.waveOut[i] = 0.0f;
        telemetry_.tapeHit[i] = 0.0f;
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

// Both tapes advance together. A linked head usually asks for the same weights twice.
// Keep the right result for this band and frame only. After Slip or Flutter releases,
// inertia and grains can still disagree about the position or the speed.
struct Engine::StereoReads {
    struct Tap {
        double delay, rate;
        float right;
    };
    std::array<Tap, 8 + 1 + 1 + 2> taps; // Grains, attack, shimmer and two tape heads.
    std::size_t used = 0, next = 0;
};

float Engine::readSample(std::size_t band, std::size_t ch, StereoReads* paired, double delay,
                         double speed) const noexcept HBA_NONBLOCKING {
    const auto& ring = rings_[band][ch];
    using Reader = hba::dsp::SampleReader;
    const double rate = std::max(std::abs(speed), 1.0);
    const int frame = static_cast<int>(delay);
    if (rate == 1.0 && delay == static_cast<double>(frame))
        return ring.atOffset(frame);

    if (paired && ch == 1 && paired->next < paired->used) {
        const auto& tap = paired->taps[paired->next++];
        if (tap.delay == delay && tap.rate == rate)
            return tap.right;
    }

    // At double speed two input samples pass per output sample, so the kernel spans twice the tape.
    // At the live edge take only recorded samples, then restore unit DC gain.
    const double radius = std::min(rate, Reader::kMaxRate) * kernelHalf_;
    const int first = std::max(0, static_cast<int>(std::ceil(delay - radius)));
    if (first >= ring.written)
        return 0.0f;
    const int last = std::min(ring.mask, static_cast<int>(delay + radius));
    const double scale = Reader::kTableResolution / rate;
    const bool stereo = paired && ch == 0 && paired->used < paired->taps.size();
    double signal = 0.0, right = 0.0, sum = 0.0;
    const auto weight = [&](double distance) noexcept HBA_NONBLOCKING {
        const double x = std::abs(distance) * scale;
        const auto k = static_cast<std::size_t>(x);
        return kernel_[k] + (x - static_cast<double>(k)) * slope_[k];
    };
    const auto add = [&](int i, double w) noexcept HBA_NONBLOCKING {
        if (i < ring.written) {
            const auto index = ring.indexAt(i);
            signal += w * ring.data[index];
            if (stereo)
                right += w * rings_[band][1].data[index];
        }
        sum += w;
    };
    if (rate <= Reader::kMaxRate) {
        for (int i = first; i <= last; ++i)
            add(i, weight(i - delay));
    } else {
        // A fast Splice can move further than sixteen samples per frame. Keep the
        // moving cutoff, taper the truncated support and bound the audio-thread work.
        const double ratio = Reader::kMaxRate / rate;
        const double taper = (1.0 - ratio * ratio) / (radius * radius);
        for (int i = first; i <= last; ++i) {
            const double distance = i - delay;
            const double edge = 1.0 - taper * distance * distance;
            add(i, weight(distance) * (edge * edge * edge * edge));
        }
    }
    if (stereo)
        paired->taps[paired->used++] = {delay, rate, static_cast<float>(right / sum)};
    return static_cast<float>(signal / sum);
}

double Engine::airSample(std::size_t band, std::size_t ch, bool linked, ReadMode mode, double pitchRatio,
                         double smoothing, double amount, const hba::dsp::Bw4Coefs& coefs) noexcept HBA_NONBLOCKING {
    const auto& head = heads_[band][ch];
    const auto& ring = rings_[band][ch];
    auto& voice = heads_[band][ch].air;
    const bool pitched = mode == ReadMode::syncPitch || mode == ReadMode::formant;
    const double grainMix = head.grainMix;
    const double target = (1.0 - grainMix) * brakeWeight(head.travel) + grainMix * brakeWeight(pitchRatio);
    voice.brake += smoothing * (target - voice.brake);
    const double gain = amount * voice.brake;
    if (gain < 1.0e-7) {
        voice.step = -1;
        return 0.0;
    }

    // Two short reads run at native pitch. Project the next grain's centre onto the moving tape
    // so it restores the recorded hit that slowed down, even when that hit is far behind the input.
    const int limit = maxDelaySamples_ - 8;
    const auto anchor = [&](double offset) noexcept HBA_NONBLOCKING {
        return static_cast<int>(std::clamp(std::round(head.readDelay + offset), 0.0, static_cast<double>(limit)));
    };
    const int stride = !pitched && head.travel < -0.02 ? 2 : 0;
    if (voice.step < 0) {
        voice.hp1.reset();
        voice.hp2.reset();
        voice.next = {anchor(0.0), stride};
        voice.step = 0;
    }
    if (voice.step == 0) {
        voice.current = voice.next;
        const double delta = 1 - stride - std::clamp(head.travel, -1.0, 1.0);
        const int start = anchor(delta * airHop_);
        if (linked && ch == 1 && heads_[band][0].air.step == 1 && head.readDelay == heads_[band][0].readDelay) {
            voice.next = heads_[band][0].air.start;
        } else {
            const int delay = static_cast<int>(alignGrain(ring, linked && ch == 0 ? &rings_[band][1] : nullptr, start,
                                                          voice.current.delay, 0.0, airHop_, nullptr));
            voice.next = {delay, stride};
        }
        voice.start = voice.next;
    }
    const double phase = static_cast<double>(voice.step) / airHop_;
    const double fade = phase * phase * (3.0 - 2.0 * phase);
    const auto read = [&](AirVoice::Grain& g) noexcept HBA_NONBLOCKING {
        const float sample = ring.atOffset(g.delay);
        g.delay = std::min(limit, g.delay + g.stride);
        return static_cast<double>(sample);
    };
    const double sample = (1.0 - fade) * read(voice.current) + fade * read(voice.next);
    if (++voice.step == airHop_)
        voice.step = 0;
    return gain * voice.hp2.highpass(coefs.second, voice.hp1.highpass(coefs.first, sample));
}

float Engine::processHead(std::size_t band, std::size_t ch, StereoReads* paired, double targetDelay, double targetVel,
                          double scanSpeed, ReadMode mode, double pitchRatio, double inertiaCoef, double declickSamples,
                          double grainSamples, double grainShimmer, double flutterSamples,
                          double jumpThreshold) noexcept HBA_NONBLOCKING {
    const bool linked = paired != nullptr;
    const auto& ring = rings_[band][ch];
    auto& head = heads_[band][ch];
    const double maxD = static_cast<double>(maxDelaySamples_ - 8);
    const double clampedTarget = std::clamp(targetDelay, 0.0, maxD);

    const bool starting = !head.primed;
    if (starting) {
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
            head.altDelay = head.readDelay;
            head.altVel = head.travel;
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

    // The velocity display follows the gesture. The antialias filter needs actual travel after
    // inertia, automation and flutter, excluding jumps between two independent heads.
    const double readSpeed = starting || jump > jumpThreshold ? targetVel : 1.0 + (head.readDelay - delayWithFlutter);
    head.readDelay = delayWithFlutter;
    head.travel = readSpeed;

    // At rest a tape head holds a constant sample. Ease in a 12 Hz DC blocker only near
    // a standstill so that the gate and drive never turn that offset into another hit.
    const auto tape = [&](float sample) noexcept HBA_NONBLOCKING {
        const double dcFree = head.stopDc.process(sample);
        const double stationary = std::clamp((0.1 - std::abs(readSpeed)) / 0.08, 0.0, 1.0);
        head.stopBlend += headSmoothing_ * (stationary - head.stopBlend);
        return static_cast<float>(sample + head.stopBlend * (dcFree - sample));
    };
    const auto sample = [&](double delay, double speed) noexcept HBA_NONBLOCKING {
        return readSample(band, ch, paired, delay, speed);
    };
    const auto readTape = [&]() noexcept HBA_NONBLOCKING -> float {
        const float mainSample = sample(delayWithFlutter, readSpeed);
        if (head.xfadePos >= 1.0)
            return tape(mainSample);
        // Outgoing head coasts smoothly at its pre-jump playback velocity (dDelay/dn = 1 - vel).
        const double previous = head.altDelay;
        head.altDelay = std::clamp(head.altDelay + (1.0 - head.altVel), 0.0, maxD);
        const float altSample = sample(head.altDelay, 1.0 + (previous - head.altDelay));
        const double angle = head.xfadePos * (0.5 * hba::dsp::kPi);
        const float gMain = static_cast<float>(std::sin(angle));
        const float gAlt = static_cast<float>(std::cos(angle));
        head.xfadePos = std::min(1.0, head.xfadePos + head.xfadeStep);
        return tape(mainSample * gMain + altSample * gAlt);
    };

    const bool pitched = mode == ReadMode::syncPitch || mode == ReadMode::formant;
    if (starting)
        head.pitched.snap(pitched ? 1.0 : 0.0);
    else if (pitched != (head.pitched.target > 0.0))
        head.pitched.to(pitched ? 1.0 : 0.0, static_cast<int>(std::lround(0.003 * sampleRate_)));
    const double pitchMix = head.pitched.next();
    const double freezeTarget =
        mode == ReadMode::freezeGrain ? std::clamp(1.0 - std::abs(targetVel) / 0.28, 0.0, 1.0) : 0.0;
    if (freezeTarget > 0.0 || head.freezeBlend > 0.0) {
        head.freezeBlend += freezeCoef_ * (freezeTarget - head.freezeBlend);
        if (freezeTarget == 0.0 && head.freezeBlend < 0.002)
            head.freezeBlend = 0.0;
    }
    if (freezeTarget > 0.5 && head.freezeBlend >= 0.002)
        head.frozenAnchor = std::clamp(head.frozenAnchor + 1.0, 4.0, maxD - 256.0);
    else
        head.frozenAnchor = delayWithFlutter;
    head.grainMix = pitchMix + (1.0 - pitchMix) * head.freezeBlend;
    if (head.grainMix < 0.002) {
        head.stopGrains();
        return readTape();
    }
    const auto readGrains = [&](double anchorDelay, double ratio, double shimmer) noexcept HBA_NONBLOCKING -> float {
        const double gLen = std::clamp(grainSamples, 64.0, 0.45 * maxD);
        const double step = 1.0 / gLen;
        const double prevPhase = head.grainPhase;
        head.grainPhase += step;
        if (head.grainPhase >= 1.0)
            head.grainPhase -= 1.0;

        // Put the loudest part of each grain on the requested moment. Reserve only
        // the additional headroom needed to finish a rising grain without reading ahead.
        const double travel = pitchMix == 0.0 ? 0.0 : std::clamp(readSpeed, -4.0, 4.0);
        // A sweep passing through the centre should not reset the matching phase.
        const bool straight = ratio == 1.0 && std::abs(travel - 1.0) < 1.0e-9;
        head.unisonPhase = straight ? std::min(1.0, head.unisonPhase + step) : 0.0;
        const auto atCentre = [&](double speed, double phase, double room) noexcept HBA_NONBLOCKING {
            const double lead = (0.5 - phase) * gLen;
            return std::clamp(anchorDelay + (speed - travel) * lead, room, maxD);
        };
        // One complementary Hann pair is enough at normal speed. A pitch-down grain reads
        // less tape per hop. Crossfade in interleaved pairs to cover the skipped intervals.
        constexpr std::array<double, 8> phases{0.0, 0.5, 0.25, 0.75, 0.125, 0.625, 0.375, 0.875};
        const double coverage = std::clamp(std::abs(travel) / ratio, 1.0, 4.0);
        if (head.activeGrains == 0)
            head.coverage = coverage;
        else
            head.coverage += headSmoothing_ * (coverage - head.coverage);
        const double four = std::clamp(head.coverage - 1.0, 0.0, 1.0);
        const double eight = std::clamp(0.5 * (head.coverage - 2.0), 0.0, 1.0);
        const std::array<double, 4> gains{1.0 - 0.5 * four - 0.25 * eight, 0.5 * four - 0.25 * eight, 0.25 * eight,
                                          0.25 * eight};
        const std::size_t count = eight > 1.0e-6 ? 8 : four > 1.0e-6 ? 4 : 2;
        const double delayDelta = 1.0 - ratio;
        const auto& left = heads_[band][0];
        double out = 0.0;
        for (std::size_t g = 0; g < count; ++g) {
            double ph = head.grainPhase + phases[g];
            if (ph >= 1.0)
                ph -= 1.0;
            double previous = prevPhase + phases[g];
            if (previous >= 1.0)
                previous -= 1.0;
            if (g >= head.activeGrains || ph < previous) {
                const double headRoom = std::max(0.0, ratio - 1.0) * (1.0 - ph) * gLen;
                double baseDelay = atCentre(ratio, ph, headRoom);
                const std::size_t peer = g < 2 ? 1 - g : (head.grainPhase >= 0.25 && head.grainPhase < 0.75 ? 0 : 1);
                // At unison on a straight path each new grain can land on the exact tape position.
                // Matching the outgoing grain instead can keep its old phase offset indefinitely.
                if (head.unisonPhase >= 0.125) {
                    baseDelay = anchorDelay;
                } else if (linked && ch == 1 && g < left.activeGrains && left.grainPhase == head.grainPhase &&
                           left.readDelay == head.readDelay) {
                    baseDelay = left.grainDelay[g];
                } else if (peer < g || peer < head.activeGrains) {
                    const double peerDelay = head.grainDelay[peer] + (peer > g ? delayDelta : 0.0);
                    // Moving a grain onto or off a recorded attack can double or erase a hit.
                    const auto crossesHit = [&](double delay) noexcept HBA_NONBLOCKING {
                        return pitched && hits_.contains(delay - ratio * (1.0 - ph) * gLen - sampleRate_ * 0.006,
                                                         delay + sampleRate_ * 0.012);
                    };
                    if (!crossesHit(baseDelay)) {
                        const double locked =
                            alignGrain(ring, linked && ch == 0 ? &rings_[band][1] : nullptr, baseDelay,
                                       std::clamp(peerDelay, 0.0, maxD), headRoom, gLen, &head.lock);
                        if (!crossesHit(locked))
                            baseDelay = locked;
                    }
                }
                head.grainDelay[g] = baseDelay;
            } else {
                head.grainDelay[g] = std::clamp(head.grainDelay[g] + delayDelta, 0.0, maxD);
            }
            const double win = 0.5 - 0.5 * std::cos(2.0 * hba::dsp::kPi * ph);
            out += gains[g / 2] * win * sample(head.grainDelay[g], ratio);
        }
        head.activeGrains = count;

        // A new attack can arrive between launches while both grains are reading an
        // older cycle of a chord. Read its leading edge once at the requested pitch.
        // Latch the rate until the fade ends so automation cannot move this read.
        auto& attack = head.attack;
        if (pitched && hits_.arriving() && anchorDelay < 0.012 * sampleRate_ && attack.mix == 0.0) {
            attack.time = std::max(anchorDelay, 0.008 * sampleRate_ * std::max(0.0, 1.0 - 1.0 / ratio));
            attack.pitch = ratio;
            attack.mix = std::min(1.0, 2.0 - anchorDelay / (0.006 * sampleRate_));
            attack.age = 0;
            attack.restarted = false;
        }
        if (attack.mix > 0.0) {
            const double age = static_cast<double>(attack.age++);
            const double t = (age - attack.time) * attack.pitch / sampleRate_;
            const double up = std::clamp(std::min(age / sampleRate_, t + 0.0015) / 0.0007, 0.0, 1.0);
            const double down = std::clamp((0.0075 - t) / 0.003, 0.0, 1.0);
            const double x = std::min(up, down);
            if (down <= 0.0)
                attack.mix = 0.0;
            if (x > 0.0) {
                const double delay = age + (attack.time - age) * attack.pitch;
                const double hit = sample(std::max(0.0, delay), attack.pitch);
                out += attack.mix * x * x * (3.0 - 2.0 * x) * (hit - out);
                // Only while fully covered can a grain launched before the hit be
                // retired without a step. Otherwise it may replay the hit a period later.
                if (x == 1.0 && attack.mix == 1.0 && !attack.restarted) {
                    head.activeGrains = 0;
                    attack.restarted = true;
                }
            }
        }

        if (shimmer > 0.0) {
            const double shimRatio = std::clamp(ratio * 2.0, 0.25, 4.0);
            double ph = head.grainPhase + 0.25;
            if (ph >= 1.0)
                ph -= 1.0;
            double prevPh = prevPhase + 0.25;
            if (prevPh >= 1.0)
                prevPh -= 1.0;
            if (!head.shimmerActive || ph < prevPh) {
                const double headRoom = std::max(0.0, shimRatio - 1.0) * (1.0 - ph) * gLen;
                head.shimmerDelay = atCentre(shimRatio, ph, headRoom);
                head.shimmerActive = true;
            } else {
                head.shimmerDelay = std::clamp(head.shimmerDelay + (1.0 - shimRatio), 0.0, maxD);
            }
            const double win = 0.5 - 0.5 * std::cos(2.0 * hba::dsp::kPi * ph);
            out = out * (1.0 - 0.25 * shimmer) + shimmer * win * sample(head.shimmerDelay, shimRatio);
        } else {
            head.shimmerActive = false;
        }
        return static_cast<float>(out);
    };

    const double cloud = std::max(0.0, (grainShimmer - 0.15) / 0.85);
    const double octave = std::max(0.0, 2.0 * grainShimmer - 1.0);
    const double shimmer = 0.32 * (pitchMix * octave + (1.0 - pitchMix) * head.freezeBlend * cloud) / head.grainMix;
    const float grains = readGrains(head.frozenAnchor, pitchRatio, shimmer);
    if (pitchMix == 1.0) {
        head.xfadePos = 1.0;
        head.stopBlend = 0.0;
        head.stopDc.reset();
        return grains;
    }
    const float signal = readTape();
    return signal + static_cast<float>(head.grainMix) * (grains - signal);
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
    const auto moves = [](ModSource src) noexcept HBA_NONBLOCKING {
        return (src >= ModSource::mod1 && src <= ModSource::mod4) || src == ModSource::env ||
               src == ModSource::platter || src == ModSource::key || src == ModSource::brake ||
               src == ModSource::tapeHit || isTrace(src);
    };
    bool usesWindow = false, movingRoute = false;
    const bool filterOn = params.on(ParamId::filterOn);
    for (const auto& route : routes_) {
        if (!route.active() || static_cast<std::size_t>(route.dest) >= kModDests.size())
            continue;
        // An unused filter route such as Init's Platter-to-cutoff needs no sub-block clock.
        const auto dest = modDestInfo(route.dest).param;
        if (!filterOn && (dest == ParamId::filterCutoff || dest == ParamId::filterRes || dest == ParamId::filterShape ||
                          dest == ParamId::filterVelTrack))
            continue;
        usesWindow |= route.source == ModSource::window || route.via == ModSource::window;
        movingRoute |= moves(route.source) || moves(route.via);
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
        int count = movingRoute ? std::min(32, numSamples - offset) : numSamples - offset;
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
    sources[static_cast<std::size_t>(ModSource::brake)] = brake_;
    // A hit can move its own head and tail. Use the previous tick to break that loop.
    sources[static_cast<std::size_t>(ModSource::tapeHit)] = hitRemaining_ * hitRemaining_;
    for (std::size_t i = 0; i < kTraceCount; ++i)
        sources[kTraceFirst + i] = traces_.values()[i];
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

    // Read played parameters for this block.
    const int origin = played.choice(ParamId::spliceSlot);
    constexpr auto scanIndex = static_cast<std::size_t>(ParamId::padScan) - kSpliceFirst;
    const int rampSamples = static_cast<int>(std::lround(0.003 * sampleRate_));
    for (std::size_t i = 0; i < spliceRamps_.size(); ++i) {
        auto& ramp = spliceRamps_[i];
        const double target = played.values[kSpliceFirst + i];
        if (!rampsPrimed_)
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
    const auto glide = [&](hba::dsp::Ramp& ramp, double value, int steps) noexcept HBA_NONBLOCKING {
        if (!rampsPrimed_)
            ramp.snap(value);
        else if (value != ramp.target)
            ramp.to(value, steps);
    };
    const bool multiband = played.on(ParamId::multiband);
    if (rampsPrimed_ && (multiband ? splitMix_.value == 0.0 : splitMix_.value == 1.0)) {
        const int begin = multiband ? 0 : full;
        const int end = multiband ? full : tapes;
        for (int b = begin; b < end; ++b) {
            const auto bi = static_cast<std::size_t>(b);
            for (std::size_t ch = 0; ch < 2; ++ch) {
                heads_[bi][ch].reset();
                gateSmoothState_[bi][ch] = 1.0;
                if (!multiband)
                    subSplit_[ch].reset();
            }
        }
    }
    glide(splitMix_, multiband ? 1.0 : 0.0, rampSamples);
    glide(monoMix_, played.on(ParamId::subMono) ? 1.0 : 0.0, rampSamples);
    glide(airReturn_, played[ParamId::airReturn], rampSamples);
    glide(airEdge_, hba::dsp::SvfCoefs::prewarp(played[ParamId::airEdge], sampleRate_), rampSamples);
    auto airCoefs = hba::dsp::Bw4Coefs::fromPrewarped(airEdge_.value);
    // A short gain ramp keeps a narrow Window route playable between host events.
    const int gainSamples = static_cast<int>(std::lround(0.001 * sampleRate_));
    glide(inputGain_, hba::dsp::dbToGain(played[ParamId::inputGain]), gainSamples);
    glide(outputGain_, hba::dsp::dbToGain(played[ParamId::outputGain]), gainSamples);
    glide(mix_, std::clamp(static_cast<double>(played[ParamId::mix]), 0.0, 1.0), gainSamples);
    glide(drive_, std::clamp(static_cast<double>(played[ParamId::drive]), 0.0, 1.0), rampSamples);
    glide(shimmer_, played[ParamId::grainDensity], rampSamples);
    glide(tiltDb_, played[ParamId::tilt], rampSamples);
    rampsPrimed_ = true;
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
    const int traceHead = played.choice(ParamId::traceHead);
    const auto& controlPad = slots_[static_cast<std::size_t>(std::max(0, traceHead - 2))];
    const double traceLength = controlPad.cycleOverride >= 0
                                   ? effectiveCycleQuarters(controlPad.cycleOverride, cycleFeelIdx, cycleSpeed)
                                   : cycleQuarters;
    const double hitLead = 0.001 * sampleRate_ * played[ParamId::hitLead];
    const double hitStep = 1000.0 / (sampleRate_ * static_cast<double>(played[ParamId::hitTail]));
    const double transientKeep = std::clamp(static_cast<double>(played[ParamId::transientKeep]), 0.0, 1.0);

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
    const double stereoSlip = std::clamp(static_cast<double>(played[ParamId::stereoSlip]), -1.0, 1.0);
    const double stereoPhaseOffDeg = stereoSlip * 90.0; // up to +/- 1/4 cycle L/R phase slip
    const double grainSamples = static_cast<double>(played[ParamId::grainSize]) * 0.001 * sampleRate_;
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
    const double settledMakeup = driveMakeupGain(drive_.target);
    const auto settledTilt = hba::dsp::TiltCoefs::make(tiltDb_.target, sampleRate_);
    const double correction = played[ParamId::bodyShift] - (readMode == ReadMode::formant ? totalPitchSt : 0.0);
    const double bodyRatio = std::exp2(correction / 12.0);

    const bool limitOn = played.on(ParamId::limit);
    const double ceilingLin = hba::dsp::dbToGain(static_cast<double>(played[ParamId::ceiling]));

    const double jumpThreshold = std::max(12.0, 0.002 * sampleRate_);
    double engageTarget = slotEngaged_ ? 1.0 : 0.0;
    const double engageCoef = 1.0 - std::exp(-1.0 / std::max(1.0, 0.004 * sampleRate_));
    const double smoothVelCoef = headSmoothing_;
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

    std::array<float, 8> osBufL{};
    std::array<float, 8> osBufR{};

    for (int i = 0; i < numSamples; ++i) {
        const double rawL = static_cast<double>(scrubSample(left[i]));
        const double rawR = static_cast<double>(scrubSample(right[i]));
        const double grainDensity = shimmer_.next();
        const double inGainLin = inputGain_.next();
        const double inL = rawL * inGainLin;
        const double inR = rawR * inGainLin;
        blockInPeakL = std::max(blockInPeakL, static_cast<float>(std::abs(inL)));
        blockInPeakR = std::max(blockInPeakR, static_cast<float>(std::abs(inR)));

        const double splitMix = splitMix_.next();
        const double monoMix = monoMix_.next();
        std::array<double, kBandCount> inBandL{}, inBandR{};
        split_[0].process(cLo, cHi, inL, inBandL[0], inBandL[1], inBandL[2]);
        split_[1].process(cLo, cHi, inR, inBandR[0], inBandR[1], inBandR[2]);
        for (std::size_t band = 0; band < kBandCount; ++band) {
            rings_[band][0].push(static_cast<float>(inBandL[band]));
            rings_[band][1].push(static_cast<float>(inBandR[band]));
        }
        rings_[full][0].push(static_cast<float>(inL));
        rings_[full][1].push(static_cast<float>(inR));

        // Sub Mono alone sums one LR4 pair. Match both possible split phases before
        // the latency FIFO, so a moving crossover reaches dry and wet on the same sample.
        const auto aligned = [&](std::size_t channel, double x) noexcept HBA_NONBLOCKING {
            const double lo = dryApLo_[channel].process(cLo, x);
            const double hi = dryApHi_[channel].process(cHi, lo);
            const double single = x + monoMix * (lo - x);
            return single + splitMix * (hi - single);
        };
        const double alignedL = aligned(0, rawL);
        const double alignedR = aligned(1, rawR);
        const double dryAlignedL = dryAlign_[0].process(alignedL);
        const double dryAlignedR = dryAlign_[1].process(alignedR);

        const bool traceTick = traces_.push(rawL, rawR);
        hits_.push(inL, inR);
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
        double flutterL = 0.0, flutterR = 0.0;
        if (tapeFlutter != 0.0) {
            flutterL = maxFlutterSamples * (0.65 * std::sin(wowPhase_) + 0.35 * std::sin(flutterPhase_));
            flutterR = maxFlutterSamples * (0.65 * std::sin(wowPhase_ + 1.1) + 0.35 * std::sin(flutterPhase_ + 1.9));
        }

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
        const double airAmount = airReturn_.next();
        if (airEdge_.remaining)
            airCoefs = hba::dsp::Bw4Coefs::fromPrewarped(airEdge_.next());
        const bool linked = !hasStereoSlip && tapeFlutter == 0.0;
        const auto read = [&](const Splice::Head& position, int band, int ch, StereoReads& reads,
                              double window) noexcept HBA_NONBLOCKING {
            const bool split = band != full;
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
                                cycleQuarters, masterTimeDepth, split ? bandTime[bi] : 1.0,
                                split ? bandScale[bi] : BandScale::unity, scrubOffset, split ? band : 1);
                const double maxD = static_cast<double>(maxDelaySamples_ - 8);
                scanSpeed = std::min(delay * samplesPerQuarter, maxD) - std::min(target, maxD);
            }
            const double main = processHead(bi, ci, linked ? &reads : nullptr, target, clockSpeed(position.velocity),
                                            scanSpeed, readMode, pitchRatio, inertiaCoef, declickSamples, window,
                                            grainDensity, ch == 0 ? flutterL : flutterR, jumpThreshold);
            if (split && band != 2)
                return main;
            return main + airSample(bi, ci, linked, readMode, pitchRatio, smoothVelCoef, airAmount, airCoefs);
        };

        double wetL = 0.0;
        double wetR = 0.0;
        const double dryRefL = alignedL * inGainLin;
        const double dryRefR = alignedR * inGainLin;
        double curDelayBeatsL = 0.0;
        double curDelayBeatsR = 0.0;
        double curVel = 0.0;
        double curGate = 0.0;
        brake_ = 0.0;
        hitRemaining_ = std::max(0.0, hitRemaining_ - hitStep);
        telemetry_.hitRising = false;

        // Both sets of heads run only during the short changeover. The tape keeps rolling on all four.
        const int begin = splitMix > 0.0 ? 0 : full;
        const int end = splitMix < 1.0 ? tapes : full;
        for (int b = begin; b < end; ++b) {
            const auto bi = static_cast<std::size_t>(b);
            const bool split = b != full;
            const int lane = split ? b : 1;
            const double weight = split ? splitMix : 1.0 - splitMix;
            const double depth = split ? bandTime[bi] : 1.0;
            const auto scale = split ? bandScale[bi] : BandScale::unity;
            const double gate = split ? bandGate[bi] : masterGateDepth;
            const auto leftHead =
                splice.head(slot, donor, phaseL, cycleQuarters, masterTimeDepth, depth, scale, scrubOffset, lane);
            const auto rightHead = hasStereoSlip ? splice.head(slot, donor, phaseR, cycleQuarters, masterTimeDepth,
                                                               depth, scale, scrubOffset, lane)
                                                 : leftHead;
            const bool entering = !heads_[bi][0].primed;
            // Near the input, a full window would put the centre of a high grain
            // tens of ms late. Share a clock so releasing stereo motion can relink the grains.
            const double gap = std::min(leftHead.delay, rightHead.delay) * samplesPerQuarter;
            const double reserve = 2.0 * (gap + 0.003 * sampleRate_ + grainSamples / 14.0);
            const double excursion = std::abs(pitchRatio - 1.0);
            const double drift = std::max(excursion, std::min(0.75, 2.5 * excursion));
            const bool pitched = readMode == ReadMode::syncPitch || readMode == ReadMode::formant;
            const double window = pitched && drift * grainSamples > reserve ? reserve / drift : grainSamples;
            StereoReads reads;
            double bL = read(leftHead, b, 0, reads, window);
            double bR = read(rightHead, b, 1, reads, window);
            const double gL = splice.gain(slot, donor, phaseL, gate, lane);
            const double gR = hasStereoSlip ? splice.gain(slot, donor, phaseR, gate, lane) : gL;
            auto& gain = gateSmoothState_[bi];
            // An incoming band must not fade in with its gate wide open.
            const double gateRate = entering ? 1.0 : gateSmoothCoef;
            gain[0] += gateRate * (gL - gain[0]);
            gain[1] += gateRate * (gR - gain[1]);
            bL *= gain[0];
            bR *= gain[1];

            if (lane == 1) {
                curDelayBeatsL += weight * leftHead.delay;
                curDelayBeatsR += weight * rightHead.delay;
                const auto& head = heads_[bi][0];
                curVel += weight * head.prevVel;
                if (weight >= 0.5) {
                    if (hits_.crossed(head.readDelay, head.travel))
                        hitRemaining_ = 1.0;
                    else if (hitLead > 0.0) {
                        const double rise = hits_.approach(head.readDelay, head.travel, hitLead);
                        if (rise > hitRemaining_) {
                            hitRemaining_ = rise;
                            telemetry_.hitRising = true;
                        }
                    }
                }
                curGate += weight * gain[0];
            }
            if (b == full || b == 2)
                brake_ += weight * std::max(heads_[bi][0].air.brake, heads_[bi][1].air.brake);
            if (!split) {
                double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
                subSplit_[0].process(cLo, bL, loL, hiL);
                subSplit_[1].process(cLo, bR, loR, hiR);
                const double sub = 0.5 * (loL + loR);
                bL += monoMix * (sub + hiL - bL);
                bR += monoMix * (sub + hiR - bR);
            } else if (b == 0) {
                const double sub = 0.5 * (bL + bR);
                bL += monoMix * (sub - bL);
                bR += monoMix * (sub - bR);
            }
            auto& peak = bandPeaks[static_cast<std::size_t>(lane)];
            peak = std::max(peak, static_cast<float>(weight * std::max(std::abs(bL), std::abs(bR))));
            wetL += weight * bL;
            wetR += weight * bR;
        }

        if (traceTick) {
            const auto band = splitMix >= 0.5 ? 1u : static_cast<std::size_t>(full);
            double distance = traceHead == 0 ? heads_[band][0].readDelay : 0.0;
            if (traceHead >= 2) {
                const double pos = resolveCyclePhase(samplePpq, traceLength, cycleSwing, cyclePhaseDeg);
                distance = samplesPerQuarter *
                           evalBandDelayBeats(controlPad.timeCurve, pos, traceLength, 1., 1., BandScale::unity, 0.);
            }
            distance = std::clamp(distance + samplesPerQuarter * played[ParamId::traceDelay], 0.0,
                                  static_cast<double>(maxDelaySamples_ - 8));
            traces_.read(distance, played[ParamId::traceGlide]);
            if (transport.playing || audioActive) {
                auto& roll = telemetry_.traces;
                roll.delayBeats = static_cast<float>(distance * quartersPerSample);
                roll.voiced = traces_.voiced();
                roll.readPhase = static_cast<float>(resolveCyclePhase(samplePpq - distance * quartersPerSample,
                                                                      cycleQuarters, cycleSwing, cyclePhaseDeg));
                const double clockPhase = resolveCyclePhase(samplePpq, 4.0, 0.5, 0.0);
                roll.push(traces_.values(),
                          std::clamp(static_cast<int>(clockPhase * TraceRoll::size), 0, TraceRoll::size - 1));
            }
        }

        body_.process(wetL, wetR, bodyRatio);

        if (transientKeep > 1.0e-4 && onsetHold_ > 1.0e-4) {
            const double punch = std::clamp(transientKeep * onsetHold_, 0.0, 1.0);
            wetL = wetL * (1.0 - punch) + dryRefL * punch;
            wetR = wetR * (1.0 - punch) + dryRefR * punch;
        }

        // Slot engage fade (for Hold / Latch / One-Shot dry-to-wet performance transitions).
        wetL = dryRefL + engageGain_ * (wetL - dryRefL);
        wetR = dryRefR + engageGain_ * (wetR - dryRefR);

        // Velocity-coupled filter cutoff (sample-rate invariant 2 ms smoothing).
        smoothVelocity_ += smoothVelCoef * (curVel - smoothVelocity_);
        const double effCutoff =
            velocityFilterCutoff(baseCutoffHz, smoothVelocity_, filterVelTrack, sampleRate_ * qualityFactor_);
        const bool filtering = filter_.beginSample(
            {filterOn ? filterModel : hba::dsp::FilterModel::thru, effCutoff, filterRes, filterShape, true},
            rampSamples);
        const double oldDrive = drive_.value;
        const double drive = drive_.next();
        if (drive <= 1.0e-6 && oldDrive > 1.0e-6) {
            adaa_[0].reset();
            adaa_[1].reset();
        }
        const double driveGain = driveInputGain(drive);
        const double driveWet = driveWetMix(drive);
        const double driveMakeup = drive_.remaining > 0 ? driveMakeupGain(drive) : settledMakeup;

        // Oversampled ADAA2 Drive + 23-Model Studio Filter stage.
        os_[0].up(static_cast<float>(wetL), osBufL.data());
        os_[1].up(static_cast<float>(wetR), osBufR.data());
        const bool toneActive = filtering || drive > 1.0e-6;
        const int toneSamples = toneActive ? qualityFactor_ : 0;
        for (int k = 0; k < toneSamples; ++k) {
            double sL = static_cast<double>(osBufL[static_cast<std::size_t>(k)]);
            double sR = static_cast<double>(osBufR[static_cast<std::size_t>(k)]);
            if (drive > 1.0e-6) {
                const double satL = adaa_[0].process(driveGain * sL) * driveMakeup;
                const double satR = adaa_[1].process(driveGain * sR) * driveMakeup;
                sL = (1.0 - driveWet) * sL + driveWet * satL;
                sR = (1.0 - driveWet) * sR + driveWet * satR;
            }
            if (filtering)
                filter_.process(sL, sR);
            osBufL[static_cast<std::size_t>(k)] = static_cast<float>(sL);
            osBufR[static_cast<std::size_t>(k)] = static_cast<float>(sR);
        }
        wetL = static_cast<double>(os_[0].down(osBufL.data(), toneActive));
        wetR = static_cast<double>(os_[1].down(osBufR.data(), toneActive));

        // Post-filter 1 kHz spectral tilt.
        const double tiltDb = tiltDb_.next();
        const auto tiltCoefs = tiltDb_.remaining > 0 ? hba::dsp::TiltCoefs::make(tiltDb, sampleRate_) : settledTilt;
        wetL = tilt_[0].process(tiltCoefs, wetL);
        wetR = tilt_[1].process(tiltCoefs, wetR);

        // Phase-aligned dry/wet blend + output trim + safety limiter.
        const double mix = mix_.next();
        const double outGainLin = outputGain_.next();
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
        const auto pulse = static_cast<float>(hitRemaining_ * hitRemaining_);
        if (bin != lastWaveBin_) {
            telemetry_.tapeHit[static_cast<std::size_t>(bin)] = pulse;
            telemetry_.waveIn[static_cast<std::size_t>(bin)] = inAmp;
            telemetry_.waveOut[static_cast<std::size_t>(bin)] = outAmp;
            lastWaveBin_ = bin;
        } else {
            const auto bi = static_cast<std::size_t>(bin);
            telemetry_.tapeHit[bi] = std::max(telemetry_.tapeHit[bi], pulse);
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
    telemetry_.airHz = static_cast<float>(std::atan(airEdge_.value) * sampleRate_ / hba::dsp::kPi);
    telemetry_.airGain = static_cast<float>(airReturn_.value * brake_);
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
    if (!telemetry_.active) {
        telemetry_.trail.next = telemetry_.trail.count = 0;
        trailSamples_ = 0;
    } else {
        trailSamples_ += numSamples;
        while (trailSamples_ >= trailStep_) {
            telemetry_.trail.push(played[ParamId::pitchShift], played[ParamId::bodyShift]);
            trailSamples_ -= trailStep_;
        }
    }
    telemetry_.played = played.values;
    for (std::size_t i = 0; i < spliceRamps_.size(); ++i)
        telemetry_.played[kSpliceFirst + i] = static_cast<float>(spliceRamps_[i].value);
    telemetry_.played[kSpliceFirst + scanIndex] = static_cast<float>(scanPosition(spliceRamps_[scanIndex].value));
    for (std::size_t s = 0; s < kModSourceCount; ++s)
        telemetry_.source[s] = static_cast<float>(sources[s]);
    telemetry_.source[static_cast<std::size_t>(ModSource::tapeHit)] = static_cast<float>(hitRemaining_ * hitRemaining_);
    for (std::size_t i = 0; i < kTraceCount; ++i)
        telemetry_.source[kTraceFirst + i] = traces_.values()[i];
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
