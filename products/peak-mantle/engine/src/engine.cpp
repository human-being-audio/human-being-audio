// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cr/engine.h"

#include "chirp_stage.h"
#include "clip_stage.h"
#include "fixed_delay.h"
#include "limit_stage.h"
#include "ott_stage.h"

#include <hba/dsp/bark_masking.h>
#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/note_stack.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace cr {

static_assert(std::is_trivially_copyable_v<ClipStage>,
              "the audio thread copies the clipper at a switch, so it may hold nothing on the heap");

struct Engine::Impl {
    double sampleRate = 48000.0;
    int maxBlockSize = 512;
    bool precision = true;
    int latencySamples = law::precisionLatencySamples(sampleRate);

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    ModSourceValues heldMidi{};
    std::array<int, 128> presses{}; // how many times each key is down: a pitch can be held on two channels
    hba::dsp::NoteStack keys;       // those down, in the order they were struck
    bool noteHeld = false;
    double freePpq = 0.0;
    double freeSeconds = 0.0;
    double noteAgeQuarters = 0.0;
    double noteAgeSeconds = 0.0;
    double releaseNotePpq = -1.0;
    std::uint32_t noteSeed = 0;
    hba::dsp::LaneClock tickClock{};
    hba::core::ModPlayback<Motion> modPlayback{};

    // What the last control tick worked out. Calls are slices between MIDI events, so the countdown to the next tick
    // and these outlive one.
    int controlCountdown = 0;
    ModSourceValues sources{};
    Matrix::Sends sends{};
    ModConfigs modCfg{};
    double motionScale = 1.0;
    double modInGainLin = 1.0;
    double modOutGainLin = 1.0;
    double modMix = 1.0;
    double autoCompTarget = 1.0;
    double envAttCoef = 1.0;
    double envRelCoef = 1.0;
    Params played = Params::defaults();

    // Smoothed modulation sources and audio-rate parameters.
    hba::dsp::Smoother inputGainSmooth{};
    hba::dsp::Smoother outputGainSmooth{};
    hba::dsp::Smoother mixSmooth{};
    hba::dsp::Smoother autoGainSmooth{};
    double ctrlSmoothCoef = 0.003;
    double keyGlideValue = 0.0;
    double keyGlideTarget = 0.0;
    bool keyGlidePrimed = false;

    // Input / sidechain envelope follower.
    double envFollower = 0.0;
    double envSensLin = 1.0;
    bool envSensPrimed = false;

    // Four core DSP stages.
    ChirpStage chirp{};
    OttStage ott{};
    ClipStage clip{};
    ClipStage clipFrom{}; // the clipper as it was before a switch, which plays until clipFade has left it
    PathFade clipFade{};
    LimitStage limit{};

    // Exact dry alignment line for Mix, Delta audition, and sample-aligned host bypass.
    detail::FixedDelay<law::kMaxPrecisionLatency> dryL{};
    detail::FixedDelay<law::kMaxPrecisionLatency> dryR{};

    // ITU-R BS.1770-4 input, pre-compensation wet, and final output loudness meters.
    // Feedforward Auto-Gain compares wetLoudness against inLoudness so it never oscillates,
    // never fights outputGain, and never pins during Delta audition.
    hba::dsp::LoudnessMeter inLoudness{};
    hba::dsp::LoudnessMeter wetLoudness{};
    hba::dsp::LoudnessMeter outLoudness{};

    // Waveform Horizon downsampled peak accumulator (~2 seconds across 128 columns).
    int horizonStride = 768;
    int horizonCounter = 0;
    int horizonSilentCols = kHorizonHistory;
    float horInPeak = 0.0f;
    float horChirpPeak = 0.0f;
    float horOutPeak = 0.0f;

    double chirpReductionDb = 0.0;
    int chirpMeasuredAt = -1; // the column of the peak it was measured from, counted from the oldest

    // Telemetry snapshot published once per block.
    TelemetrySnapshot telemetry{};

    void prepare(double sr, int blockSize) {
        sampleRate = std::isfinite(sr) ? std::max(sr, 8000.0) : 48000.0;
        maxBlockSize = std::max(1, blockSize);
        ctrlSmoothCoef = hba::dsp::onePoleCoef(0.008, 1.0 / sampleRate);
        horizonStride = std::max(64, static_cast<int>(std::lround(kHorizonColumnSeconds * sampleRate)));

        chirp.prepare(sampleRate);
        ott.prepare(sampleRate);
        clip.prepare(sampleRate);
        clipFade.prepare(sampleRate);
        limit.prepare(sampleRate);
        inLoudness.prepare(sampleRate);
        wetLoudness.prepare(sampleRate);
        outLoudness.prepare(sampleRate);

        latencySamples = precision ? law::precisionLatencySamples(sampleRate) : 0;
        dryL.setDelay(latencySamples);
        dryR.setDelay(latencySamples);
        reset();
    }

    // What the chain holds of its input: the chirp, compressor, clipper, limiter, delays, meters and follower.
    void clearAudio() noexcept HBA_NONBLOCKING {
        chirp.reset();
        ott.reset();
        clip.reset();
        clipFade.reset();
        limit.reset();
        dryL.reset();
        dryR.reset();
        inLoudness.reset();
        wetLoudness.reset();
        outLoudness.reset();
        envFollower = 0.0;
        horizonCounter = 0;
        horizonSilentCols = kHorizonHistory;
        horInPeak = horChirpPeak = horOutPeak = 0.0f;
        for (std::size_t i = 0; i < static_cast<std::size_t>(kHorizonHistory); ++i) {
            telemetry.horizonInPeak[i] = telemetry.horizonChirpPeak[i] = telemetry.horizonOutPeak[i] = 0.0f;
            telemetry.horizonLufs[i] = kSilentLufs;
        }
        chirpReductionDb = 0.0;
        chirpMeasuredAt = -1;
    }

    static bool heard(float inPeak, float chirpPeak, float outPeak) noexcept HBA_NONBLOCKING {
        return std::max(inPeak, std::max(chirpPeak, outPeak)) > 1.0e-5f;
    }

    bool horizonEmpty() const noexcept HBA_NONBLOCKING {
        return horizonSilentCols >= kHorizonHistory && !heard(horInPeak, horChirpPeak, horOutPeak);
    }

    // How far the chirp lowers the highest peak on the horizon. A sound comes out later than it went in, so a peak at
    // either edge may be on the horizon without what became of it. Between those edges every sound is here whole, which
    // bounds the answer from below; the highest peak anywhere bounds it from above. The two meet when that peak is
    // between the edges, and the reading they give stands while the peak is on the horizon. With no such reading, as in
    // a long tail whose highest peak is always the one leaving, it is the least the bounds allow.
    void measureChirp() noexcept HBA_NONBLOCKING {
        float in = 0.0f;
        float wholeIn = 0.0f;
        float out = 0.0f;
        int wholeAt = -1;
        for (int i = 0; i < kHorizonHistory; ++i) {
            const auto at = static_cast<std::size_t>((telemetry.horizonHead + 1 + i) % kHorizonHistory);
            const float inPeak = telemetry.horizonInPeak[at];
            in = std::max(in, inPeak);
            if (i < kChirpColumns)
                continue;
            out = std::max(out, telemetry.horizonChirpPeak[at]);
            if (i < kHorizonHistory - kChirpColumns && inPeak >= wholeIn) {
                wholeIn = inPeak;
                wholeAt = i;
            }
        }
        constexpr float kQuietest = 1.0e-4f;
        chirpMeasuredAt = std::max(chirpMeasuredAt - 1, -1);
        if (chirpMeasuredAt < 0 || in <= kQuietest)
            chirpReductionDb = 0.0;
        if (in <= kQuietest || out <= kQuietest)
            return;
        chirpReductionDb = std::clamp(chirpReductionDb, hba::dsp::gainToDb(static_cast<double>(wholeIn / out)),
                                      hba::dsp::gainToDb(static_cast<double>(in / out)));
        if (wholeIn >= in)
            chirpMeasuredAt = wholeAt;
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        inputGainSmooth.reset();
        outputGainSmooth.reset();
        mixSmooth.reset();
        autoGainSmooth.snap(1.0);
        keyGlideValue = keyGlideTarget;
        keyGlidePrimed = false;
        envSensLin = 1.0;
        envSensPrimed = false;
        controlCountdown = 0;
        presses = {};
        keys.clear();
        freePpq = 0.0;
        freeSeconds = 0.0;
        modPlayback = {};
        noteAgeQuarters = 0.0;
        noteAgeSeconds = 0.0;
        releaseNotePpq = -1.0;
        noteSeed = 0;
        tickClock = {};
        telemetry = {};
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.latencySamples = latencySamples;
        for (auto& x : telemetry.barkBandDb)
            x = -120.0f;
        for (auto& x : telemetry.barkMaskDb)
            x = -120.0f;
        for (auto& x : telemetry.barkHeadroomDb)
            x = 24.0f;
        for (int i = 0; i < kParamCount; ++i)
            telemetry.played[static_cast<std::size_t>(i)] = kParams[static_cast<std::size_t>(i)].def;
    }

    void syncLatencyMode(const Params& params) noexcept HBA_NONBLOCKING {
        const int target = Engine::latencySamplesFor(params, sampleRate);
        if (target != latencySamples) {
            precision = target != 0;
            latencySamples = target;
            dryL.setDelay(latencySamples);
            dryR.setDelay(latencySamples);
            ott.reset();
            clip.reset();
            clipFade.reset();
            limit.reset();
            controlCountdown = 0;
        }
    }

    void advanceDryDelay(float* left, float* right, int numSamples) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (left == nullptr || numSamples <= 0)
            return;
        for (int i = 0; i < numSamples; ++i) {
            const double inL = std::isfinite(left[i]) ? static_cast<double>(left[i]) : 0.0;
            const double inR = (right != nullptr && std::isfinite(right[i])) ? static_cast<double>(right[i]) : inL;
            const double outL = dryL.process(inL);
            const double outR = dryR.process(inR);
            left[i] = static_cast<float>(outL);
            if (right != nullptr)
                right[i] = static_cast<float>(outR);
        }
    }

    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (left == nullptr || numSamples <= 0)
            return;

        syncLatencyMode(params);

        const double bpm = std::clamp(std::isfinite(transport.bpm) ? transport.bpm : 172.0, 20.0, 400.0);
        const double transportPpq = std::isfinite(transport.ppq) ? transport.ppq : freePpq;
        const double invSr = 1.0 / sampleRate;
        const double beatsPerSample = bpm / (60.0 * sampleRate);

        const bool useSidechain = params.choice(ParamId::envSource) == static_cast<int>(EnvSource::sidechain) &&
                                  (scLeft != nullptr || scRight != nullptr);
        const double glideMs = std::clamp(static_cast<double>(params[ParamId::glide]), 0.0, 2000.0);
        const double keyGlideCoef =
            glideMs > 0.05 ? hba::dsp::onePoleCoef(glideMs * 0.001, static_cast<double>(kControlInterval) * invSr)
                           : 1.0;

        float blockInPeakL = 0.0f;
        float blockInPeakR = 0.0f;
        float blockOutPeakL = 0.0f;
        float blockOutPeakR = 0.0f;
        limit.beginBlock();

        const bool autoGainOn = params.on(ParamId::autoGain);
        const bool deltaOn = params.on(ParamId::delta);
        if (!envSensPrimed) {
            envSensLin = hba::dsp::dbToGain(std::clamp(static_cast<double>(params[ParamId::envSens]), -24.0, 24.0));
            envSensPrimed = true;
        }

        const auto updateControl = [&](int sampleOffset) noexcept HBA_NONBLOCKING {
            played = params;
            if (!keyGlidePrimed) {
                keyGlideValue = keyGlideTarget;
                keyGlidePrimed = true;
            } else {
                keyGlideValue += keyGlideCoef * (keyGlideTarget - keyGlideValue);
            }
            heldMidi[static_cast<std::size_t>(ModSource::key)] = keyGlideValue;
            sources = restingSources(params, heldMidi);
            sources[static_cast<std::size_t>(ModSource::env)] = std::clamp(envFollower * envSensLin, 0.0, 1.0);

            const double ppq =
                transport.playing ? (transportPpq + static_cast<double>(sampleOffset) * beatsPerSample) : freePpq;
            tickClock =
                hba::dsp::LaneClock{ppq, noteAgeQuarters, freeSeconds, noteAgeSeconds, releaseNotePpq, noteSeed};

            modCfg = runModulators(params, routes, curves, tickClock, sources, motionScale, modPlayback);
            const auto sums = modSums(routes, sources, sends);

            const auto evalParam = [&](ParamId id) noexcept HBA_NONBLOCKING -> double {
                const auto& s = spec(id);
                const auto dest = modDestFor(id);
                double v = static_cast<double>(params[id]);
                if (dest) {
                    const auto& info = modDestInfo(*dest);
                    const double m = sums[static_cast<std::size_t>(*dest)];
                    v = hba::core::displayValue(info, hba::core::applyModulation(info, v, m));
                }
                const float clamped = clampValue(s, static_cast<float>(v));
                played[id] = clamped;
                return static_cast<double>(clamped);
            };
            played[ParamId::motion] = static_cast<float>(motionScale);
            for (int m = 0; m < kModCount; ++m) {
                const auto sp = modParam(m, ModField::speed);
                played[sp] = static_cast<float>(hba::dsp::laneSpeedStep(evalParam(sp)));
                (void)evalParam(modParam(m, ModField::phase));
                (void)evalParam(modParam(m, ModField::depth));
                (void)evalParam(modParam(m, ModField::hz));
                (void)evalParam(modParam(m, ModField::sustain));
                (void)evalParam(modParam(m, ModField::swing));
            }

            envSensLin = hba::dsp::dbToGain(evalParam(ParamId::envSens));
            envAttCoef = hba::dsp::onePoleCoef(evalParam(ParamId::envAttack) * 0.001 / kFollowerTimeConstants, invSr);
            envRelCoef = hba::dsp::onePoleCoef(evalParam(ParamId::envRelease) * 0.001 / kFollowerTimeConstants, invSr);
            modInGainLin = hba::dsp::dbToGain(evalParam(ParamId::inputGain));
            modOutGainLin = hba::dsp::dbToGain(evalParam(ParamId::outputGain));
            modMix = evalParam(ParamId::mix);

            // Stage 1: Dispersive Chirp plan.
            const auto chirpPlan = law::makeChirpPlan(params.on(ParamId::chirpOn), evalParam(ParamId::dispersion),
                                                      evalParam(ParamId::chirpFocus), evalParam(ParamId::chirpSpread),
                                                      evalParam(ParamId::subAnchor), params.choice(ParamId::chirpOrder),
                                                      params.choice(ParamId::chirpPolarity), sampleRate);
            chirp.updatePlan(chirpPlan);

            // Stage 2: 3-Band OTT config.
            OttConfig ottCfg{};
            ottCfg.linearPhase = precision;
            ottCfg.depth = evalParam(ParamId::ottDepth);
            ottCfg.timeScale = evalParam(ParamId::ottTime);
            ottCfg.tiltDb = evalParam(ParamId::ottTilt);
            ottCfg.lowXoverHz = evalParam(ParamId::lowXover);
            ottCfg.highXoverHz = evalParam(ParamId::highXover);
            ottCfg.attackMs = evalParam(ParamId::ottAttack);
            ottCfg.releaseMs = evalParam(ParamId::ottRelease);
            ottCfg.downRatio = evalParam(ParamId::ottDownRatio);
            ottCfg.upRatio = evalParam(ParamId::ottUpRatio);
            ottCfg.bandGainDb = {evalParam(ParamId::lowGain), evalParam(ParamId::midGain),
                                 evalParam(ParamId::highGain)};
            ottCfg.downThreshDb = {evalParam(ParamId::lowDownThresh), evalParam(ParamId::midDownThresh),
                                   evalParam(ParamId::highDownThresh)};
            ottCfg.upThreshDb = {evalParam(ParamId::lowUpThresh), evalParam(ParamId::midUpThresh),
                                 evalParam(ParamId::highUpThresh)};
            ott.updateConfig(ottCfg);

            // Stage 3: 24-Band Bark Perceptual Clipper config.
            ClipConfig clipCfg{};
            clipCfg.enabled = params.on(ParamId::clipOn);
            clipCfg.precisionMode = precision;
            clipCfg.mode = static_cast<ClipMode>(params.choice(ParamId::clipMode));
            clipCfg.oversample = static_cast<OversampleChoice>(params.choice(ParamId::oversample));
            clipCfg.driveDb = evalParam(ParamId::clipDrive);
            clipCfg.threshDb = evalParam(ParamId::clipThresh);
            clipCfg.knee01 = evalParam(ParamId::clipKnee);
            clipCfg.masking01 = evalParam(ParamId::clipMasking);
            clipCfg.mix01 = evalParam(ParamId::clipMix);
            clipCfg.postTiltDb = evalParam(ParamId::clipPostTilt);
            if (clipFade.moving()) {
                // The next switch waits for this one.
                clipCfg.enabled = clip.config().enabled;
                clipCfg.mode = clip.config().mode;
                clipCfg.oversample = clip.config().oversample;
            } else if (clip.switches(clipCfg)) {
                clipFrom = clip;
                clipFade.restart(precision ? clip.precisionDelay() : 0);
            }
            clip.updateConfig(clipCfg);

            // Stage 4: Safety Peak Limiter config.
            LimitConfig limCfg{};
            limCfg.enabled = params.on(ParamId::limitOn);
            limCfg.precisionMode = precision;
            limCfg.ceilingDb = evalParam(ParamId::ceiling);
            limCfg.releaseMs = evalParam(ParamId::limRelease);
            limCfg.link01 = evalParam(ParamId::limLink);
            limCfg.autoRelease = params.on(ParamId::limAutoRel);
            limit.updateConfig(limCfg);

            autoCompTarget = 1.0;
            if (autoGainOn) {
                const double inM = inLoudness.momentaryLufs();
                const double wetM = wetLoudness.momentaryLufs();
                if (inM > -60.0 && wetM > -60.0)
                    autoCompTarget = hba::dsp::dbToGain(std::clamp(inM - wetM, -18.0, 18.0));
            }
        };

        for (int i = 0; i < numSamples; ++i) {
            if (controlCountdown <= 0) {
                updateControl(i);
                controlCountdown = kControlInterval;
            }
            --controlCountdown;

            const double rawL = std::isfinite(left[i]) ? static_cast<double>(left[i]) : 0.0;
            const double rawR = (right != nullptr && std::isfinite(right[i])) ? static_cast<double>(right[i]) : rawL;

            // Envelope follower on Input or external Sidechain.
            const double fL =
                useSidechain ? (scLeft != nullptr && std::isfinite(scLeft[i]) ? static_cast<double>(scLeft[i]) : 0.0)
                             : rawL;
            const double fR =
                useSidechain ? (scRight != nullptr && std::isfinite(scRight[i]) ? static_cast<double>(scRight[i]) : fL)
                             : rawR;
            const double fMag = std::max(std::abs(fL), std::abs(fR));
            const double fCoef = fMag > envFollower ? envAttCoef : envRelCoef;
            envFollower += fCoef * (fMag - envFollower);

            const double inGain = inputGainSmooth.step(modInGainLin, ctrlSmoothCoef);
            const double outGain = outputGainSmooth.step(modOutGainLin, ctrlSmoothCoef);
            const double mix = mixSmooth.step(modMix, ctrlSmoothCoef);

            double xL = rawL * inGain;
            double xR = rawR * inGain;

            // Sample-aligned dry reference (with input trim for fair parallel/delta comparison).
            double dL = dryL.process(xL);
            double dR = dryR.process(xR);

            // Reference loudness tracks raw input level (pre-inputGain) for feedforward Auto-Gain.
            inLoudness.processSample(rawL, rawR);

            const float preChirpPk = static_cast<float>(std::max(std::abs(xL), std::abs(xR)));
            blockInPeakL = std::max(blockInPeakL, static_cast<float>(std::abs(xL)));
            blockInPeakR = std::max(blockInPeakR, static_cast<float>(std::abs(xR)));

            // Stage 1: Dispersive Allpass Chirp.
            chirp.process(xL, xR);

            const float postChirpPk = static_cast<float>(std::max(std::abs(xL), std::abs(xR)));

            // Stage 2: Phase-Coherent 3-Band OTT.
            ott.process(xL, xR);
            const bool blended = deltaOn || modMix > 1.0e-6;
            ott.alignDry(dL, dR, blended);

            // Stage 3: 24-Band Bark Perceptual Masking Clipper.
            const double clipIn = clipFade.step(true);
            double fromL = xL;
            double fromR = xR;
            clip.process(xL, xR);
            if (clipIn < 1.0) {
                clipFrom.process(fromL, fromR);
                xL = fromL + clipIn * (xL - fromL);
                xR = fromR + clipIn * (xR - fromR);
            }
            clip.alignDry(dL, dR, blended);

            // Stage 4: 4x Inter-Sample Peak Safety Limiter.
            limit.process(xL, xR);

            // Feedforward Auto-Gain (LUFS-matched A/B compensation on pre-compensation wet signal):
            // strictly non-oscillating, respects Output trim, and stays stable when Delta is toggled.
            wetLoudness.processSample(xL, xR);
            const double autoComp = autoGainSmooth.step(autoCompTarget, ctrlSmoothCoef);

            // Wet/Dry blend (exact phase-aligned dry) + Delta audition mode.
            double yL = 0.0;
            double yR = 0.0;
            if (deltaOn) {
                yL = (xL * autoComp - dL) * outGain;
                yR = (xR * autoComp - dR) * outGain;
            } else {
                // Exact unity when mix == 1.0 or mix == 0.0; linear phase-aligned blend in between.
                const double wWet = mix;
                const double wDry = 1.0 - mix;
                yL = (wDry * dL + wWet * xL * autoComp) * outGain;
                yR = (wDry * dR + wWet * xR * autoComp) * outGain;
            }

            outLoudness.processSample(yL, yR);

            const float outPkL = static_cast<float>(std::abs(yL));
            const float outPkR = static_cast<float>(std::abs(yR));
            blockOutPeakL = std::max(blockOutPeakL, outPkL);
            blockOutPeakR = std::max(blockOutPeakR, outPkR);

            // Waveform Horizon accumulator (stops advancing horizonSeq once the buffer drains to silence).
            horInPeak = std::max(horInPeak, preChirpPk);
            horChirpPeak = std::max(horChirpPeak, postChirpPk);
            horOutPeak = std::max(horOutPeak, std::max(outPkL, outPkR));
            if (++horizonCounter >= horizonStride) {
                horizonCounter = 0;
                const float horLufs = static_cast<float>(std::clamp(outLoudness.momentaryLufs(), -60.0, 0.0));
                const bool columnActive = heard(horInPeak, horChirpPeak, horOutPeak) || horLufs > -59.5f;
                if (columnActive) {
                    horizonSilentCols = 0;
                }
                if (columnActive || horizonSilentCols < kHorizonHistory) {
                    const int head = (telemetry.horizonHead + 1) % kHorizonHistory;
                    const auto uh = static_cast<std::size_t>(head);
                    telemetry.horizonInPeak[uh] = horInPeak;
                    telemetry.horizonChirpPeak[uh] = horChirpPeak;
                    telemetry.horizonOutPeak[uh] = horOutPeak;
                    telemetry.horizonLufs[uh] = horLufs;
                    telemetry.horizonHead = head;
                    ++telemetry.horizonSeq;
                    if (!columnActive)
                        ++horizonSilentCols;
                    measureChirp();
                }
                horInPeak = horChirpPeak = horOutPeak = 0.0f;
            }

            left[i] = static_cast<float>(yL);
            if (right != nullptr)
                right[i] = static_cast<float>(yR);

            freeSeconds += invSr;
            if (!transport.playing)
                freePpq += beatsPerSample;
            else
                freePpq = transportPpq + static_cast<double>(i) * beatsPerSample;
            noteAgeSeconds += invSr;
            noteAgeQuarters += beatsPerSample;
        }

        // Publish block telemetry snapshot.
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.bpm = static_cast<float>(bpm);
        telemetry.latencySamples = latencySamples;
        telemetry.inPeakL = blockInPeakL;
        telemetry.inPeakR = blockInPeakR;
        telemetry.outPeakL = blockOutPeakL;
        telemetry.outPeakR = blockOutPeakR;
        telemetry.active = !horizonEmpty();
        telemetry.envLevel = static_cast<float>(std::clamp(envFollower * envSensLin, 0.0, 1.0));
        telemetry.chirpCrestReductionDb = static_cast<float>(chirpReductionDb);

        ott.refreshBandDb();
        for (std::size_t b = 0; b < 3; ++b) {
            telemetry.ottBandDb[b] = static_cast<float>(ott.bandDb()[b]);
            telemetry.ottGainDb[b] = static_cast<float>(ott.gainDb()[b]);
        }

        telemetry.clipShaveDb = static_cast<float>(clip.shaveDb());
        const auto& barkAna = clip.barkAnalyzer();
        telemetry.barkTonality = static_cast<float>(barkAna.tonality());
        for (std::size_t b = 0; b < hba::dsp::kBarkCount; ++b) {
            telemetry.barkBandDb[b] = static_cast<float>(barkAna.bandDb()[b]);
            telemetry.barkMaskDb[b] = static_cast<float>(barkAna.maskDb()[b]);
            telemetry.barkHeadroomDb[b] = clip.barkHeadroomDb()[b];
        }

        telemetry.gainReductionDb = static_cast<float>(limit.blockGainReductionDb());
        telemetry.autoGainDb = static_cast<float>(hba::dsp::gainToDb(autoGainSmooth.value()));
        telemetry.momentaryLufs = static_cast<float>(outLoudness.momentaryLufs());
        telemetry.shortTermLufs = static_cast<float>(outLoudness.shortTermLufs());
        telemetry.integratedLufs = static_cast<float>(outLoudness.integratedLufs());
        telemetry.psrDb = static_cast<float>(outLoudness.psrDb());

        telemetry.played = played.values;
        for (std::size_t s = 0; s < kModSourceCount; ++s)
            telemetry.source[s] = static_cast<float>(sources[s]);
        for (std::size_t r = 0; r < kModSlotCount; ++r)
            telemetry.route[r] = static_cast<float>(sends[r]);
        for (int m = 0; m < kModCount; ++m) {
            const auto um = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(modCfg, m);
            telemetry.modTime[um] = time;
            telemetry.modPhase[um] = static_cast<float>(hba::dsp::resolveLanePhase(modCfg, m, tickClock));
            telemetry.modValue[um] = static_cast<float>(sources[static_cast<std::size_t>(modulatorSource(m))]);
            telemetry.modClock[um] = time.mode == ModMode::freeRun      ? tickClock.freeSec
                                     : time.mode == ModMode::freeRetrig ? tickClock.noteSec
                                     : time.mode == ModMode::sync       ? tickClock.hostPpq
                                                                        : tickClock.notePpq;
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize) { impl_->prepare(sampleRate, maxBlockSize); }
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }

void Engine::noteOn(int midiNote) noexcept HBA_NONBLOCKING {
    const int note = std::clamp(midiNote, 0, 127);
    ++impl_->presses[static_cast<std::size_t>(note)];
    impl_->keys.push(note);
    impl_->noteHeld = true;
    impl_->noteAgeSeconds = 0.0;
    impl_->noteAgeQuarters = 0.0;
    impl_->releaseNotePpq = -1.0;
    ++impl_->noteSeed;
    impl_->keyGlideTarget = keySourceValue(static_cast<double>(note));
    if (!impl_->keyGlidePrimed) {
        impl_->keyGlideValue = impl_->keyGlideTarget;
        impl_->keyGlidePrimed = true;
    }
    impl_->heldMidi[static_cast<std::size_t>(ModSource::key)] = impl_->keyGlideValue;
}
void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING {
    const int note = std::clamp(midiNote, 0, 127);
    int& presses = impl_->presses[static_cast<std::size_t>(note)];
    if (presses > 0 && --presses == 0) {
        impl_->keys.remove(note);
        if (!impl_->keys.empty())
            impl_->keyGlideTarget = keySourceValue(static_cast<double>(impl_->keys.top()));
    }
    if (impl_->keys.empty() && impl_->noteHeld) {
        impl_->noteHeld = false;
        impl_->releaseNotePpq = impl_->noteAgeQuarters;
    }
}
void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING {
    impl_->heldMidi[static_cast<std::size_t>(ModSource::bend)] = bendSourceValue(static_cast<double>(semitones));
}
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->heldMidi[static_cast<std::size_t>(ModSource::wheel)] = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    impl_->heldMidi[static_cast<std::size_t>(ModSource::slide)] =
        std::clamp(static_cast<double>(norm01) * 2.0 - 1.0, -1.0, 1.0);
}
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->heldMidi[static_cast<std::size_t>(ModSource::pressure)] = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    if (impl_->noteHeld)
        impl_->releaseNotePpq = impl_->noteAgeQuarters;
    impl_->noteHeld = false;
    impl_->presses = {};
    impl_->keys.clear();
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples, scLeft, scRight);
}

void Engine::advanceDryDelay(float* left, float* right, int numSamples) noexcept HBA_NONBLOCKING {
    impl_->advanceDryDelay(left, right, numSamples);
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING { return impl_->latencySamples; }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sampleRate; }

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    // Covers exact latency + worst-case Chirp allpass decay (up to 16 sections @ 75 Hz) +
    // crossover/OTT release + Limiter auto-release down to -90 dBFS.
    const double sr = std::max(impl_->sampleRate, 8000.0);
    const double latSec = static_cast<double>(latencySamplesFor(params, sr)) / sr;

    // Worst-case modulated dispersion & release.
    double maxDisp = static_cast<double>(params[ParamId::dispersion]);
    double maxLimRelMs = static_cast<double>(params[ParamId::limRelease]);
    double maxOttRelMs =
        static_cast<double>(params[ParamId::ottRelease]) * static_cast<double>(params[ParamId::ottTime]);
    for (const auto& r : routes) {
        if (r.source == ModSource::off || std::abs(r.amount) <= 1.0e-5f)
            continue;
        const ParamId dest = modDestInfo(r.dest).param;
        if (dest == ParamId::dispersion)
            maxDisp = 1.0;
        else if (dest == ParamId::limRelease)
            maxLimRelMs = static_cast<double>(spec(ParamId::limRelease).max);
        else if (dest == ParamId::ottRelease || dest == ParamId::ottTime)
            maxOttRelMs = static_cast<double>(spec(ParamId::ottRelease).max) * 2.0;
    }

    // 16 sections at Focus 80 Hz and Spread 0 ring down by 90 dB in 240 ms, and by 8 ms more for each 10 dB the
    // stages after them add, which the terms below leave room for.
    const double chirpRingSec = (params.on(ParamId::chirpOn) && maxDisp > 1.0e-4) ? 0.25 : 0.015;
    // LR4 crossover at 60 Hz settles to -90 dBFS in ~55 ms; Precision's splits, which play for as long again after the
    // latency as within it, in ~15 ms. Warm's 12 Hz DC blocker takes ~140 ms.
    const bool warm =
        params.on(ParamId::clipOn) && params.choice(ParamId::clipMode) == static_cast<int>(ClipMode::warm);
    const double settleSec = warm ? 0.14 : 0.065;
    // Limiter auto-release and OTT envelope decay (scaled conservatively).
    const double dynRingSec = std::max(maxLimRelMs, maxOttRelMs) * 0.001 * 0.5;
    return std::clamp(latSec + chirpRingSec + settleSec + dynRingSec + 0.05, 0.12, 2.5);
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

} // namespace cr
