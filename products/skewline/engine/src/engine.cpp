// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sk/engine.h"
#include "sk/wet_tone.h"
#include "sk/transform_settings.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/tilt.h>
#include <hba/dsp/transport_run.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>

namespace sk {

namespace {

constexpr double kSmoothSec = 0.005;
constexpr double kActiveFloor = 1.0e-4;
constexpr double kActiveHoldSec = 0.35;
constexpr int kCrossfadeSamples = 256;

bool settingsDiffer(const TransformSettings& a, const TransformSettings& b) noexcept HBA_NONBLOCKING {
    const auto diff = [](float x, float y, float eps = 1.0e-4f) noexcept HBA_NONBLOCKING {
        return std::fabs(x - y) > eps;
    };
    if (a.padMode != b.padMode || a.reorderMode != b.reorderMode || a.seed != b.seed || a.snapDiv != b.snapDiv)
        return true;
    if (diff(a.taper, b.taper) || diff(a.focus, b.focus) || diff(a.cohesion, b.cohesion) ||
        diff(a.reorder, b.reorder) || diff(a.phaseScale, b.phaseScale) || diff(a.phaseMix, b.phaseMix) ||
        diff(a.center, b.center) || diff(a.shear, b.shear) || diff(a.unfold, b.unfold) || diff(a.bounce, b.bounce) ||
        diff(a.bounceRate, b.bounceRate) || diff(a.bouncePhaseDeg, b.bouncePhaseDeg, 0.05f) || diff(a.snap, b.snap) ||
        diff(a.stereoSpread, b.stereoSpread) || diff(a.subPivotHz, b.subPivotHz, 0.1f) ||
        diff(a.crestSafe, b.crestSafe))
        return true;
    for (std::size_t i = 0; i < kWarpPoints; ++i)
        if (diff(a.warp[i], b.warp[i]))
            return true;
    return false;
}

struct StereoBuffer {
    std::vector<float> left, right;
    void prepare(std::size_t n) {
        left.resize(n);
        right.resize(n);
    }
};

double windowSamples(int choice, double bpm, double sr, int padMode, int maxFft,
                     double barQuarters) noexcept HBA_NONBLOCKING {
    const double limit = std::max(512, padMode == static_cast<int>(PadMode::linear2x) ? maxFft / 2 : maxFft);
    if (choice >= 5)
        return std::clamp(sr * (choice == 5 ? 0.5 : (choice == 6 ? 1. : 2.)), 512., limit);
    const double meter = std::isfinite(barQuarters) && barQuarters > 0. ? std::clamp(barQuarters, 0.01, 256.) : 4.;
    double samples = meter * (1 << std::clamp(choice, 0, 4)) * 0.25 * sr * 60. / bpm;
    while (samples > limit)
        samples *= 0.5;
    // Even in short meters, the transform must have a deadline before the next window closes.
    const double minimum = std::min(0.080 * sr + 1., limit / 2.);
    while (samples < minimum)
        samples *= 2.;
    return std::max(512., samples);
}

} // namespace

void executeTransformJob(GroupDelayTransformer& transformer, TransformJob& job) noexcept HBA_NONBLOCKING {
    if (job.captureSamples <= 0)
        return;
    transformer.process(job.inL.data(), job.inR.data(), job.outL.data(), job.outR.data(), job.captureSamples,
                        job.settings, job.report);
}

struct Engine::Impl {
    double sampleRate = 48000.0;
    int maxFft = 131072;
    bool asyncWorker = false;
    double gainCoef = 0.01;

    // Only the audio thread rotates these indices. The worker sees copies in its own mailbox.
    std::array<StereoBuffer, 3> input;
    std::array<StereoBuffer, 2> output;
    int writing = 0, staged = 1, held = 2;
    int audible = 0;
    int capWritePos = 0;
    int capLen = 0, windowChoice = -1, padding = -1;
    double meter = 0.;
    double exactLen = 0.;
    double rounding = 0.;
    int playLen = 0, playPos = 0;
    int xfadeRem = 0, previousPos = 0, previousLen = 0;
    int remaining = 0;
    int wetFade = 0; // what a seek leaves of the wet, in samples
    bool hasTransform = false, wasFrozen = false;
    bool forceRecapture = false;
    std::atomic<bool> recapture{false};
    double lastTransportPpq = 0.;
    bool hadTransportPlaying = false;
    hba::dsp::TransportRun run;
    int budget = 0;
    std::array<hba::dsp::DelayLine<double>, 2> monitor;
    std::uint64_t generation = 0;
    std::uint64_t due = 0, nextRetune = 0;
    int pendingLen = 0;
    bool pendingNew = false, submitted = false, ready = false, slicing = false;
    TransformSettings pendingSettings{}, activeSettings{};
    FieldReport pendingReport{};

    // Shared by offline playback and the bounded fallback when the worker falls behind.
    GroupDelayTransformer syncTransformer;
    FieldReport activeReport{};

    // Wait-free SPSC slots for worker mode (0 = producer may write, 1 = consumer may read).
    std::atomic<int> jobReady{0};
    std::atomic<int> resultReady{0};
    TransformJob jobSlot;
    TransformJob resultSlot;
    // Live per-sample DSP stages.
    WetTone tone;
    hba::dsp::Limiter limiter;
    hba::dsp::Smoother inputGainSm{}, outputGainSm{}, ceilingSm{}, scrubSm{}, subPivotSm{}, tiltSm{}, mixSm{};
    hba::dsp::Smoother envSensGain{};
    double cachedInGainDb = 1.0e9, cachedInGainLin = 1.0;
    double cachedOutGainDb = 1.0e9, cachedOutGainLin = 1.0;
    double cachedCeilDb = 1.0e9, cachedCeilLin = 1.0;
    double cachedEnvSensDb = 1.0e9, cachedEnvSensLin = 1.0;
    float capWritePeak = 0.0f;
    double cachedSubPivotHz = -1.0;
    decltype(hba::dsp::butterworth(100.0, 48000.0)) cachedSubCoefs{};
    double cachedTiltDb = 1.0e9;
    hba::dsp::TiltCoefs cachedTiltCoefs{};
    double envState = 0.0;
    double envAtkCoef = 0.01;
    double envRelCoef = 0.001;
    double notePpq = 0.;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    hba::core::ModPlayback<Motion> modPlayback{};
    Params played = Params::defaults();
    ModSourceValues sources{};
    std::array<float, kModSlotCount> routeSend{};

    hba::dsp::HeldKeys notes;
    int activeNote = -1;
    double glideSt = 0.0;
    float pitchBendSt = 0.0f;
    double modWheel = 0.0;
    double slide = 0.0;
    double pressure = 0.0;
    double freePpq = 0.0;
    std::uint64_t freeSamples = 0;
    std::uint64_t noteSamples = 0;
    double releaseNotePpq = -1.0;
    int controlCountdown = 0;
    int activeHoldSamples = 0;
    int activeHoldMax = 16000;
    TelemetrySnapshot telemetry{};

    void prepare(double sr, int /*maxBlock*/, int maxFftSize) {
        sampleRate = std::max(8000.0, sr);
        maxFft =
            GroupDelayTransformer::chooseFftSize(maxFftSize, static_cast<int>(PadMode::circular1x), kMaxGiantFftSize);
        gainCoef = hba::dsp::onePoleCoef(kSmoothSec, 1.0 / sampleRate);
        activeHoldMax = static_cast<int>(kActiveHoldSec * sampleRate);

        const auto n = static_cast<std::size_t>(maxFft);
        budget = std::clamp(static_cast<int>(std::lround(0.080 * sampleRate)), 1, maxFft / 4);
        for (auto& line : monitor)
            line.prepare(budget);
        for (auto& buffer : input)
            buffer.prepare(n);
        for (auto& buffer : output)
            buffer.prepare(n);
        // prepare is the only time the worker is joined. A transport reset cannot revoke slot ownership.
        jobReady.store(0, std::memory_order_relaxed);
        resultReady.store(0, std::memory_order_relaxed);
        jobSlot.inL.assign(n, 0.0f);
        jobSlot.inR.assign(n, 0.0f);
        resultSlot.outL.assign(n, 0.0f);
        resultSlot.outR.assign(n, 0.0f);

        syncTransformer.prepare(maxFft);
        limiter.prepare(sampleRate);
        reset();
    }

    void invalidate() noexcept HBA_NONBLOCKING {
        ++generation;
        pendingLen = 0;
        slicing = ready = submitted = false;
    }

    void clearAudio() noexcept HBA_NONBLOCKING {
        invalidate();
        hadTransportPlaying = wasFrozen = false;
        run = {};
        for (auto& line : monitor)
            line.clear();
        tone.reset();
        limiter.reset();
        capWritePos = capLen = 0;
        exactLen = rounding = 0.;
        playLen = playPos = xfadeRem = remaining = wetFade = 0;
        hasTransform = forceRecapture = false;
        activeReport = {};
        envState = 0.0;
        capWritePeak = 0.0f;
        activeHoldSamples = 0;
        controlCountdown = 0;
        sources = {};
        routeSend = {};
    }

    // The recorded audio is not in order with what comes next. The incoming audio is, so the monitor plays on.
    void dropCapture() noexcept HBA_NONBLOCKING {
        invalidate();
        if (hasTransform)
            wetFade = kCrossfadeSamples;
        if (remaining > 0)
            remaining = std::max(remaining, wetFade);
        hasTransform = forceRecapture = false;
        activeReport = {};
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        notes.clear();
        activeNote = -1;
        glideSt = 0.0;
        pitchBendSt = 0.0f;
        modWheel = 0.0;
        slide = 0.0;
        pressure = 0.0;
        freePpq = 0.0;
        freeSamples = 0;
        modPlayback = {};
        notePpq = 0.;
        recapture.store(false, std::memory_order_relaxed);
        noteSamples = 0;
        releaseNotePpq = -1.0;
        controlCountdown = 0;
        const Params current = Params::defaults();
        played = current;
        inputGainSm.snap(current[ParamId::inputGain]);
        outputGainSm.snap(current[ParamId::outputGain]);
        ceilingSm.snap(current[ParamId::ceiling]);
        scrubSm.snap(current[ParamId::scrub]);
        subPivotSm.snap(current[ParamId::subPivot]);
        tiltSm.snap(current[ParamId::tilt]);
        mixSm.snap(current[ParamId::mix]);
        cachedInGainDb = current[ParamId::inputGain];
        cachedInGainLin = hba::dsp::dbToGain(cachedInGainDb);
        cachedOutGainDb = current[ParamId::outputGain];
        cachedOutGainLin = hba::dsp::dbToGain(cachedOutGainDb);
        cachedCeilDb = current[ParamId::ceiling];
        cachedCeilLin = hba::dsp::dbToGain(cachedCeilDb);
        cachedSubPivotHz = current[ParamId::subPivot];
        cachedSubCoefs = hba::dsp::butterworth(cachedSubPivotHz, sampleRate);
        cachedTiltDb = current[ParamId::tilt];
        cachedTiltCoefs = hba::dsp::TiltCoefs::make(cachedTiltDb, sampleRate);
        cachedEnvSensDb = current[ParamId::envSens];
        cachedEnvSensLin = hba::dsp::dbToGain(cachedEnvSensDb);
        envSensGain.snap(cachedEnvSensLin);
        telemetry = {};
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.maxFftSize = maxFft;
    }

    void service() noexcept HBA_NONBLOCKING {
        if (xfadeRem > 0)
            return;
        if (resultReady.load(std::memory_order_acquire) == 1) {
            if (pendingLen > 0 && resultSlot.generation == generation && resultSlot.captureSamples == pendingLen) {
                auto& dest = output[static_cast<std::size_t>(1 - audible)];
                const auto bytes = static_cast<std::size_t>(pendingLen) * sizeof(float);
                std::memcpy(dest.left.data(), resultSlot.outL.data(), bytes);
                std::memcpy(dest.right.data(), resultSlot.outR.data(), bytes);
                pendingReport = resultSlot.report;
                ready = true;
            }
            resultReady.store(0, std::memory_order_release);
        }
        if (pendingLen <= 0 || submitted || ready)
            return;
        const auto& src = input[static_cast<std::size_t>(pendingNew ? staged : held)];
        if (!asyncWorker) {
            auto& dest = output[static_cast<std::size_t>(1 - audible)];
            syncTransformer.process(src.left.data(), src.right.data(), dest.left.data(), dest.right.data(), pendingLen,
                                    pendingSettings, pendingReport);
            submitted = ready = true;
        } else if (jobReady.load(std::memory_order_acquire) == 0) {
            const auto bytes = static_cast<std::size_t>(pendingLen) * sizeof(float);
            std::memcpy(jobSlot.inL.data(), src.left.data(), bytes);
            std::memcpy(jobSlot.inR.data(), src.right.data(), bytes);
            jobSlot.captureSamples = pendingLen;
            jobSlot.generation = generation;
            jobSlot.settings = pendingSettings;
            jobReady.store(1, std::memory_order_release);
            submitted = true;
        }
    }

    void schedule(int length, bool fresh, const TransformSettings& settings) noexcept HBA_NONBLOCKING {
        invalidate();
        pendingSettings = settings;
        pendingNew = fresh;
        pendingLen = length;
        due = freeSamples + static_cast<std::uint64_t>(budget);
        nextRetune = due + static_cast<std::uint64_t>(budget);
        service();
    }

    // Some hosts deliver blocks back to back while still reporting real time. Give the
    // worker a head start, then advance the same transform in bounded ranges by sample
    // time. A finished worker replaces the whole inactive buffer, never just a suffix.
    void advanceBackup() noexcept HBA_NONBLOCKING {
        const auto span = static_cast<std::uint64_t>(budget - budget / 4);
        const auto left = due > freeSamples ? due - freeSamples : 0;
        if (left >= span || xfadeRem > 0)
            return;
        if (!slicing) {
            const auto& src = input[static_cast<std::size_t>(pendingNew ? staged : held)];
            auto& dest = output[static_cast<std::size_t>(1 - audible)];
            syncTransformer.begin(src.left.data(), src.right.data(), dest.left.data(), dest.right.data(), pendingLen,
                                  pendingSettings, pendingReport,
                                  pendingSettings.padMode == static_cast<int>(PadMode::circular1x));
            slicing = true;
        }
        const auto count = static_cast<std::uint64_t>(syncTransformer.slices());
        syncTransformer.advanceTo(static_cast<int>((span - left) * count / span));
        ready = left == 0;
    }

    void tickPlayback(bool frozen) noexcept HBA_NONBLOCKING {
        if ((freeSamples & 63u) == 0 || (pendingLen && freeSamples == due))
            service();
        if (pendingLen && !ready && asyncWorker)
            advanceBackup();
        if (pendingLen && ready && freeSamples >= due) {
            previousLen = playLen;
            previousPos = playPos;
            xfadeRem = hasTransform && (frozen || remaining > 1) ? kCrossfadeSamples : 0;
            if (pendingNew) {
                std::swap(held, staged);
                remaining = pendingLen;
                playLen = pendingLen;
                playPos = 0;
            }
            audible = 1 - audible;
            activeReport = pendingReport;
            activeSettings = pendingSettings;
            hasTransform = true;
            wetFade = 0;
            pendingLen = 0;
        }
        if (hasTransform && !pendingLen && !xfadeRem && freeSamples >= nextRetune &&
            (frozen || (remaining > budget && capLen - capWritePos > budget))) {
            nextRetune = freeSamples + static_cast<std::uint64_t>(budget);
            const auto settings = buildSettings(played, sampleRate);
            if (settingsDiffer(settings, activeSettings))
                schedule(playLen, false, settings);
        }
    }

    static std::array<double, 2> readHead(const StereoBuffer& buffer, int position, int length,
                                          double scrub) noexcept HBA_NONBLOCKING {
        double read = position + scrub * 0.5 * length;
        if (read < 0.)
            read += length;
        // Just below zero, the sum rounds up to the whole length.
        if (read >= length)
            read -= length;
        const auto i0 = static_cast<std::size_t>(read);
        const auto i1 = i0 + 1 == static_cast<std::size_t>(length) ? 0 : i0 + 1;
        const double frac = read - static_cast<double>(i0);
        const auto sample = [&](const std::vector<float>& data) noexcept HBA_NONBLOCKING {
            return data[i0] + frac * (data[i1] - data[i0]);
        };
        return {sample(buffer.left), sample(buffer.right)};
    }

    void beginCapture(double length, double ppq, double barStart, double qps, bool aligned) noexcept HBA_NONBLOCKING {
        exactLen = length;
        capLen = static_cast<int>(std::lround(length));
        rounding = length - capLen;
        capWritePeak = 0.f;
        capWritePos = 0;
        if (!aligned)
            return;
        const double phase = (ppq - barStart) / (length * qps);
        const double offset = (phase - std::floor(phase)) * length;
        capWritePos = static_cast<int>(std::lround(offset)) % capLen;
        if (capWritePos > 0) {
            // Starting mid-bar must never replay samples from the previous transport position.
            auto& dest = input[static_cast<std::size_t>(writing)];
            const auto bytes = static_cast<std::size_t>(capWritePos) * sizeof(float);
            std::memset(dest.left.data(), 0, bytes);
            std::memset(dest.right.data(), 0, bytes);
        }
    }

    // The window is recorded in order across a jump that keeps its place in the bar, or in a window shorter than one,
    // as a loop of whole bars does. Gives the samples such a jump puts the host past that place.
    std::optional<double> keptPlace(double length, double ppq, double barStart, double bar,
                                    double qps) const noexcept HBA_NONBLOCKING {
        if (!(bar > 0.))
            return std::nullopt;
        const double cycle = std::min(length, bar / qps);
        const double phase = (ppq - barStart) / (cycle * qps);
        const double hostLeft = (1. - phase + std::floor(phase)) * cycle;
        const double left = (capLen + rounding - capWritePos) * length / exactLen;
        const double turns = (left - hostLeft) / cycle;
        const double past = (turns - std::round(turns)) * cycle;
        return std::fabs(past) * qps <= hba::dsp::TransportRun::kBackBeats ? std::optional{past} : std::nullopt;
    }

    void record(double l, double r) noexcept HBA_NONBLOCKING {
        auto& dest = input[static_cast<std::size_t>(writing)];
        dest.left[static_cast<std::size_t>(capWritePos)] = static_cast<float>(l);
        dest.right[static_cast<std::size_t>(capWritePos)] = static_cast<float>(r);
        capWritePeak = std::max(capWritePeak, static_cast<float>(std::max(std::fabs(l), std::fabs(r))));
        if (++capWritePos < capLen)
            return;
        if (capWritePeak > kActiveFloor) {
            std::swap(writing, staged);
            schedule(capLen, true, buildSettings(played, sampleRate));
            forceRecapture = false;
        }
        capWritePeak = 0.f;
        capWritePos = 0;
        capLen = static_cast<int>(std::lround(exactLen + rounding));
        rounding += exactLen - capLen;
    }

    void updateControl(const Params& params, double transportPpq, double glideCoef) noexcept HBA_NONBLOCKING {
        const double glideTarget = activeNote >= 0 ? static_cast<double>(activeNote) - kKeyRootMidi : 0.0;
        glideSt += glideCoef * (glideTarget - glideSt);

        for (int k = 0; k < kMacroCount; ++k)
            sources[static_cast<std::size_t>(macroSource(k))] =
                std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
        sources[static_cast<std::size_t>(ModSource::env)] = std::clamp(envState, 0.0, 1.0);
        sources[static_cast<std::size_t>(ModSource::key)] =
            activeNote >= 0 ? std::clamp(glideSt / kKeySpanSemitones, -1.0, 1.0) : 0.0;
        sources[static_cast<std::size_t>(ModSource::bend)] = bendSourceValue(pitchBendSt);
        sources[static_cast<std::size_t>(ModSource::wheel)] = modWheel;
        sources[static_cast<std::size_t>(ModSource::slide)] = slide;
        sources[static_cast<std::size_t>(ModSource::pressure)] = pressure;

        const hba::dsp::LaneClock clock{
            .hostPpq = transportPpq,
            .notePpq = notePpq,
            .freeSec = static_cast<double>(freeSamples) / sampleRate,
            .noteSec = static_cast<double>(noteSamples) / sampleRate,
            .releasePpq = releaseNotePpq,
            .seed = static_cast<std::uint32_t>(params[ParamId::seed]),
        };
        double motionPlayed = params[ParamId::motion];
        const auto cfgs = runModulators(params, routes, curves, clock, sources, motionPlayed, modPlayback);
        const auto sums = Matrix::sums(routes, sources, routeSend);
        played = Matrix::apply(params, sums);
        played[ParamId::motion] = static_cast<float>(motionPlayed);

        for (int m = 0; m < kModCount; ++m) {
            const auto um = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(cfgs, m);
            telemetry.modValue[um] = static_cast<float>(sources[static_cast<std::size_t>(modulatorSource(m))]);
            telemetry.modTime[um] = time;
            telemetry.modClock[um] = time.mode == ModMode::freeRun      ? clock.freeSec
                                     : time.mode == ModMode::freeRetrig ? clock.noteSec
                                     : time.mode == ModMode::sync       ? clock.hostPpq
                                                                        : clock.notePpq;
            telemetry.modPhase[um] = static_cast<float>(hba::dsp::resolveLanePhase(cfgs, m, clock));
        }

        const double attackSec = static_cast<double>(played[ParamId::envAttack]) * 0.001 / kFollowerTimeConstants;
        const double releaseSec = static_cast<double>(played[ParamId::envRelease]) * 0.001 / kFollowerTimeConstants;
        envAtkCoef = hba::dsp::onePoleCoef(std::max(1.0e-4, attackSec), 1.0 / sampleRate);
        envRelCoef = hba::dsp::onePoleCoef(std::max(1.0e-3, releaseSec), 1.0 / sampleRate);
    }

    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flush;
        if (numSamples <= 0 || left == nullptr || right == nullptr)
            return;

        const double bpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, 20.0, 400.0) : 172.0;
        const bool anchored = transport.playing && std::isfinite(transport.ppq);
        const double transportPpq = anchored ? transport.ppq : freePpq;
        const double quartersPerSample = bpm / (60.0 * sampleRate);
        const int choice = params.choice(ParamId::captureLen);
        const double length =
            windowSamples(choice, bpm, sampleRate, params.choice(ParamId::padMode), maxFft, transport.barQuarters);
        const bool frozen = params.on(ParamId::freeze);
        const double ahead = anchored ? transportPpq - lastTransportPpq : 0.;
        const int mode = params.choice(ParamId::padMode);
        const double barStart = std::isfinite(transport.barStart) ? transport.barStart : 0.;
        const bool sameWindow =
            capLen > 0 && choice == windowChoice && mode == padding && meter == transport.barQuarters;
        const bool moved = anchored && run.moved(ahead, bpm, transport.blockSeconds);
        const auto kept = moved && hadTransportPlaying && sameWindow && choice < 5 && !frozen
                              ? keptPlace(length, transportPpq, barStart, meter, quartersPerSample)
                              : std::nullopt;
        const bool seek = anchored && (!hadTransportPlaying || (moved && !kept));
        if (seek && !(frozen && hasTransform))
            dropCapture();
        const bool recaptureNow = recapture.exchange(false, std::memory_order_acquire);
        if (recaptureNow || (frozen && !wasFrozen && hasTransform && pendingLen && pendingNew)) {
            forceRecapture = recaptureNow;
            invalidate();
        }
        // A tempo that moved inside the last block, or a loop between samples, left the host this many samples past the
        // prediction.
        const double past = kept.value_or(ahead / quartersPerSample);
        const double late = choice < 5 && !seek && std::fabs(past) > 1. ? past : 0.;
        if (!sameWindow || seek || recaptureNow || (wasFrozen && !frozen)) {
            // A frozen take is a phrase of its own from the press. A rolling one stays on the bar.
            beginCapture(length, transportPpq, barStart, quartersPerSample,
                         anchored && choice < 5 && !(recaptureNow && frozen));
            windowChoice = choice;
            padding = mode;
            meter = transport.barQuarters;
        } else if (length != exactLen || late != 0.) {
            // A tempo ramp changes the time still to record, never the prefix already captured.
            const int limit = mode == static_cast<int>(PadMode::linear2x) ? maxFft / 2 : maxFft;
            const double close = capWritePos + (capLen + rounding - capWritePos) * length / exactLen - late;
            const double end =
                std::clamp(close, static_cast<double>(std::max(512, capWritePos + 1)), static_cast<double>(limit));
            capLen = static_cast<int>(std::lround(end));
            // A window that should have closed already shortens the next, which still outlasts the transform.
            rounding = std::max(std::min(close, end), end + budget + 1. - length) - capLen;
            exactLen = length;
        }
        wasFrozen = frozen;
        hadTransportPlaying = anchored;
        if (anchored)
            lastTransportPpq = transportPpq + static_cast<double>(numSamples) * quartersPerSample;
        const auto envSource = static_cast<EnvSource>(params.choice(ParamId::envSource));
        const double glideSec = static_cast<double>(params[ParamId::glide]) * 0.001 / kFollowerTimeConstants;
        const double glideCoef =
            glideSec > 1.0e-5 ? hba::dsp::onePoleCoef(glideSec, static_cast<double>(kControlInterval) / sampleRate)
                              : 1.0;

        float inPeakL = 0.0f, inPeakR = 0.0f, outPeakL = 0.0f, outPeakR = 0.0f, grDb = 0.0f;

        for (int i = 0; i < numSamples; ++i) {
            if (controlCountdown <= 0) {
                updateControl(params, transportPpq + static_cast<double>(i) * quartersPerSample, glideCoef);
                controlCountdown = kControlInterval;
                if (freeSamples == 0) {
                    inputGainSm.snap(played[ParamId::inputGain]);
                    outputGainSm.snap(played[ParamId::outputGain]);
                    ceilingSm.snap(played[ParamId::ceiling]);
                    scrubSm.snap(played[ParamId::scrub]);
                    subPivotSm.snap(played[ParamId::subPivot]);
                    tiltSm.snap(played[ParamId::tilt]);
                    mixSm.snap(played[ParamId::mix]);
                }
            }
            --controlCountdown;

            // Only smooth the 7 parameters read per sample, and recompute trig/pow coefficients on change.
            const double inGainDb = inputGainSm.step(played[ParamId::inputGain], gainCoef);
            const double outGainDb = outputGainSm.step(played[ParamId::outputGain], gainCoef);
            const double ceilDb = ceilingSm.step(played[ParamId::ceiling], gainCoef);
            const double scrubNow = scrubSm.step(played[ParamId::scrub], gainCoef);
            const double subPivotNow = subPivotSm.step(played[ParamId::subPivot], gainCoef);
            const double tiltNow = tiltSm.step(played[ParamId::tilt], gainCoef);
            const double mixNow = mixSm.step(played[ParamId::mix], gainCoef);

            if (std::fabs(inGainDb - cachedInGainDb) > 1.0e-4) {
                cachedInGainDb = inGainDb;
                cachedInGainLin = hba::dsp::dbToGain(inGainDb);
            }
            if (std::fabs(outGainDb - cachedOutGainDb) > 1.0e-4) {
                cachedOutGainDb = outGainDb;
                cachedOutGainLin = hba::dsp::dbToGain(outGainDb);
            }
            if (std::fabs(ceilDb - cachedCeilDb) > 1.0e-4) {
                cachedCeilDb = ceilDb;
                cachedCeilLin = hba::dsp::dbToGain(ceilDb);
            }
            if (std::fabs(subPivotNow - cachedSubPivotHz) > 1.0e-3) {
                cachedSubPivotHz = subPivotNow;
                cachedSubCoefs = hba::dsp::butterworth(subPivotNow, sampleRate);
            }
            if (std::fabs(tiltNow - cachedTiltDb) > 1.0e-4) {
                cachedTiltDb = tiltNow;
                cachedTiltCoefs = hba::dsp::TiltCoefs::make(tiltNow, sampleRate);
            }

            const double inGainLin = cachedInGainLin;
            const double outGainLin = cachedOutGainLin;
            const double ceilLin = cachedCeilLin;
            const double envSensDbNow = static_cast<double>(played[ParamId::envSens]);
            if (std::fabs(envSensDbNow - cachedEnvSensDb) > 1.0e-4) {
                cachedEnvSensDb = envSensDbNow;
                cachedEnvSensLin = hba::dsp::dbToGain(envSensDbNow);
            }
            const double sensLin = envSensGain.step(cachedEnvSensLin, gainCoef);

            const double dryL = std::isfinite(left[i]) ? static_cast<double>(left[i]) : 0.0;
            const double dryR = std::isfinite(right[i]) ? static_cast<double>(right[i]) : 0.0;
            const double capInL = dryL * inGainLin;
            const double capInR = dryR * inGainLin;

            inPeakL = std::max(inPeakL, static_cast<float>(std::fabs(capInL)));
            inPeakR = std::max(inPeakR, static_cast<float>(std::fabs(capInR)));

            // A failed external channel must not poison the recursive detector.
            const auto detectorInput = [&](const float* side, double main) noexcept HBA_NONBLOCKING {
                if (envSource != EnvSource::sidechain || !side)
                    return main;
                return std::isfinite(side[i]) ? static_cast<double>(side[i]) : 0.;
            };
            const double detL = detectorInput(scLeft, capInL);
            const double detR = detectorInput(scRight, capInR);
            // Env stops at 1, so a detector past it would only delay the release.
            const double det = std::min(1., std::max(std::fabs(detL), std::fabs(detR)) * sensLin);
            const double ec = det > envState ? envAtkCoef : envRelCoef;
            envState += ec * (det - envState);

            if (std::max(std::fabs(capInL), std::fabs(capInR)) > kActiveFloor || activeNote >= 0)
                activeHoldSamples = activeHoldMax;
            else if (activeHoldSamples > 0)
                --activeHoldSamples;

            tickPlayback(frozen);
            const double delayedL = monitor[0].process(capInL);
            const double delayedR = monitor[1].process(capInR);
            double wetL = 0., wetR = 0.;
            if ((hasTransform || wetFade) && (frozen || remaining > 0)) {
                const auto now = readHead(output[static_cast<std::size_t>(audible)], playPos, playLen, scrubNow);
                wetL = now[0];
                wetR = now[1];
                if (xfadeRem) {
                    const auto old =
                        readHead(output[static_cast<std::size_t>(1 - audible)], previousPos, previousLen, scrubNow);
                    const double w = static_cast<double>(xfadeRem--) / kCrossfadeSamples;
                    wetL += w * (old[0] - wetL);
                    wetR += w * (old[1] - wetR);
                    if (++previousPos == previousLen)
                        previousPos = 0;
                }
                if (++playPos == playLen)
                    playPos = 0;
                remaining = frozen ? playLen - playPos : remaining - 1;
            }

            if (!frozen && !remaining)
                xfadeRem = 0;
            const auto wet = tone.process(wetL, wetR, cachedSubCoefs, cachedTiltCoefs, params.on(ParamId::subMono));
            const double heard = hasTransform ? 1. : static_cast<double>(wetFade) / kCrossfadeSamples;
            const double mix = heard * std::clamp(mixNow, 0.0, 1.0);
            if (wetFade && --wetFade == 0)
                playLen = playPos = xfadeRem = remaining = 0;
            double outL = (delayedL + mix * (wet[0] - delayedL)) * outGainLin;
            double outR = (delayedR + mix * (wet[1] - delayedR)) * outGainLin;

            const bool limit = params.on(ParamId::limit);
            limiter.process(outL, outR, ceilLin, limit ? 1. : 0.);
            if (limit) {
                const double g = std::max(1.0e-6, limiter.gain());
                grDb = std::max(grDb, static_cast<float>(-20.0 * std::log10(g)));
            } else {
                hba::dsp::softClipLinked(outL, outR, 1.0, 2.0);
            }

            left[i] = static_cast<float>(std::isfinite(outL) ? outL : 0.0);
            right[i] = static_cast<float>(std::isfinite(outR) ? outR : 0.0);
            outPeakL = std::max(outPeakL, std::fabs(left[i]));
            outPeakR = std::max(outPeakR, std::fabs(right[i]));

            freePpq = transportPpq + static_cast<double>(i + 1) * quartersPerSample;
            ++freeSamples;
            ++noteSamples;
            notePpq += quartersPerSample;
            if (!frozen || forceRecapture || (!hasTransform && !pendingLen))
                record(capInL, capInR);
        }

        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.maxFftSize = maxFft;
        telemetry.active = activeHoldSamples > 0 || activeNote >= 0 || frozen || remaining > 0 || pendingLen > 0;
        telemetry.frozen = frozen;
        telemetry.transformReady = hasTransform;
        telemetry.captureSamples = frozen && hasTransform ? playLen : capLen;
        telemetry.fftSize = activeReport.fftSize;
        telemetry.clusterCount = activeReport.clusterCount;
        telemetry.playheadNorm = playLen > 0 ? static_cast<float>(playPos) / static_cast<float>(playLen) : 0.0f;
        telemetry.captureNorm = capLen > 0 ? static_cast<float>(capWritePos) / static_cast<float>(capLen) : 0.0f;
        telemetry.note = activeNote;
        telemetry.noteHeld = activeNote >= 0;
        telemetry.envLevel = static_cast<float>(std::clamp(envState, 0.0, 1.0));
        telemetry.inPeakL = inPeakL;
        telemetry.inPeakR = inPeakR;
        telemetry.outPeakL = outPeakL;
        telemetry.outPeakR = outPeakR;
        telemetry.gainReductionDb = grDb;
        telemetry.played = played.values;
        telemetry.played[static_cast<std::size_t>(ParamId::inputGain)] = static_cast<float>(cachedInGainDb);
        telemetry.played[static_cast<std::size_t>(ParamId::outputGain)] = static_cast<float>(cachedOutGainDb);
        telemetry.played[static_cast<std::size_t>(ParamId::ceiling)] = static_cast<float>(cachedCeilDb);
        telemetry.played[static_cast<std::size_t>(ParamId::scrub)] = static_cast<float>(scrubSm.value());
        telemetry.played[static_cast<std::size_t>(ParamId::subPivot)] = static_cast<float>(cachedSubPivotHz);
        telemetry.played[static_cast<std::size_t>(ParamId::tilt)] = static_cast<float>(cachedTiltDb);
        telemetry.played[static_cast<std::size_t>(ParamId::mix)] = static_cast<float>(mixSm.value());
        for (std::size_t s = 0; s < kModSourceCount; ++s)
            telemetry.source[s] = static_cast<float>(sources[s]);
        telemetry.route = routeSend;
        telemetry.field = activeReport;
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize, int maxFftSize) {
    impl_->prepare(sampleRate, maxBlockSize, maxFftSize);
}
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }
void Engine::setWorkerMode(bool asyncWorker) noexcept HBA_NONBLOCKING {
    if (impl_->asyncWorker == asyncWorker)
        return;
    impl_->asyncWorker = asyncWorker;
    if (impl_->pendingLen && !impl_->ready) {
        ++impl_->generation;
        impl_->submitted = false;
        impl_->service();
    }
}

bool Engine::fetchTransformJob(TransformJob& job) noexcept HBA_NONBLOCKING {
    if (impl_->resultReady.load(std::memory_order_acquire) != 0 || impl_->jobReady.load(std::memory_order_acquire) != 1)
        return false;
    const int len = impl_->jobSlot.captureSamples;
    if (len <= 0 || std::min(std::min(job.inL.size(), job.inR.size()), std::min(job.outL.size(), job.outR.size())) <
                        static_cast<std::size_t>(len))
        return false;
    const auto bytes = static_cast<std::size_t>(len) * sizeof(float);
    std::memcpy(job.inL.data(), impl_->jobSlot.inL.data(), bytes);
    std::memcpy(job.inR.data(), impl_->jobSlot.inR.data(), bytes);
    job.captureSamples = len;
    job.generation = impl_->jobSlot.generation;
    job.settings = impl_->jobSlot.settings;
    impl_->jobReady.store(0, std::memory_order_release);
    return true;
}

void Engine::publishTransformResult(const TransformJob& job) noexcept HBA_NONBLOCKING {
    if (job.captureSamples <= 0 || std::min(impl_->resultSlot.outL.size(), std::min(job.outL.size(), job.outR.size())) <
                                       static_cast<std::size_t>(job.captureSamples))
        return;
    if (impl_->resultReady.load(std::memory_order_acquire) != 0)
        return;
    const auto bytes = static_cast<std::size_t>(job.captureSamples) * sizeof(float);
    std::memcpy(impl_->resultSlot.outL.data(), job.outL.data(), bytes);
    std::memcpy(impl_->resultSlot.outR.data(), job.outR.data(), bytes);
    impl_->resultSlot.captureSamples = job.captureSamples;
    impl_->resultSlot.generation = job.generation;
    impl_->resultSlot.report = job.report;
    impl_->resultReady.store(1, std::memory_order_release);
}

void Engine::triggerRecapture() noexcept HBA_NONBLOCKING { impl_->recapture.store(true, std::memory_order_release); }

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }

void Engine::noteOn(int midiNote, int channel) noexcept HBA_NONBLOCKING {
    impl_->notes.press(midiNote, channel);
    impl_->activeNote = midiNote;
    impl_->noteSamples = 0;
    impl_->notePpq = 0.;
    impl_->releaseNotePpq = -1.0;
}

void Engine::noteOff(int midiNote, int channel) noexcept HBA_NONBLOCKING {
    if (!impl_->notes.release(midiNote, channel))
        return;
    if (impl_->notes.empty()) {
        impl_->activeNote = -1;
        impl_->releaseNotePpq = impl_->notePpq;
    } else {
        impl_->activeNote = impl_->notes.top();
    }
}

void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING { impl_->pitchBendSt = semitones; }
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING { impl_->modWheel = std::clamp(norm01, 0.0f, 1.0f); }
void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    impl_->slide = std::clamp(norm01, 0.0f, 1.0f) * 2.0 - 1.0;
}
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING { impl_->pressure = std::clamp(norm01, 0.0f, 1.0f); }
void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    if (!impl_->notes.empty())
        impl_->releaseNotePpq = impl_->notePpq;
    impl_->notes.clear();
    impl_->activeNote = -1;
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples, scLeft, scRight);
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING { return impl_->budget + impl_->limiter.latency(); }
int Engine::maxFftSize() const noexcept HBA_NONBLOCKING { return impl_->maxFft; }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sampleRate; }
const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

double Engine::tailSeconds(bool freeze) const noexcept {
    if (freeze)
        return std::numeric_limits<double>::infinity();
    // The final hit may be first in its capture and last on playback. Include crossover decay.
    return (2. * impl_->maxFft + latencySamples()) / impl_->sampleRate + 0.5;
}

int Engine::captureSamplesFor(int choice, double bpm, double sampleRate, int padMode, int maxFftSize,
                              double barQuarters) noexcept HBA_NONBLOCKING {
    const double tempo = std::isfinite(bpm) ? std::clamp(bpm, 20., 400.) : 172.;
    return static_cast<int>(
        std::lround(windowSamples(choice, tempo, std::max(8000., sampleRate), padMode, maxFftSize, barQuarters)));
}

} // namespace sk
