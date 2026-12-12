// SPDX-License-Identifier: AGPL-3.0-or-later
#include "engine_impl.h"

namespace tf {

using namespace detail;

void Engine::Impl::oversampledSample(int j, bool needMasterTap) noexcept TF_NONBLOCKING {
    os.next();
    if (tractModeXfade < 1.0) {
        tractModeXfade = std::min(1.0, tractModeXfade + foldMixStep);
        if (tractModeXfade >= 1.0)
            tractFrom = tractTo;
    }
    if (foldMix < 1.0) {
        foldMix = std::min(1.0, foldMix + foldMixStep);
        if (foldMix >= 1.0)
            foldFrom = foldTo;
    }
    if (sculptXfadeMix < 1.0) {
        sculptXfadeMix = std::min(1.0, sculptXfadeMix + foldMixStep);
        if (sculptXfadeMix >= 1.0)
            sculptModePrev = sculptModeCur;
    }
    const bool sculptEveryBand = SculptCoefs::readsEveryBand(sculptModeCur) ||
                                 (sculptXfadeMix < 1.0 && SculptCoefs::readsEveryBand(sculptModePrev));
    sculptCoefsA.advance(sculptEveryBand);
    sculptCoefsB.advance(sculptEveryBand);
    if (filterXfade < 1.0) {
        filterXfade = std::min(1.0, filterXfade + foldMixStep);
        if (filterXfade >= 1.0)
            filterFrom = filterTo;
    }
    if (filter2Xfade < 1.0) {
        filter2Xfade = std::min(1.0, filter2Xfade + foldMixStep);
        if (filter2Xfade >= 1.0)
            filter2From = filter2To;
    }
    if (stackA.mix < 1.0) {
        stackA.mix = std::min(1.0, stackA.mix + foldMixStep);
        if (stackA.mix >= 1.0)
            stackA.from = stackA.to;
    }
    if (stackB.mix < 1.0) {
        stackB.mix = std::min(1.0, stackB.mix + foldMixStep);
        if (stackB.mix >= 1.0)
            stackB.from = stackB.to;
    }

    phaseMaster += os.value[incMaster];
    phaseSubHalf += 0.5 * os.value[incMaster];
    phaseA += os.value[incA];
    phaseB += os.value[incB];
    phaseLockA += os.value[incLockA];
    phaseLockB += os.value[incLockB];
    phaseMaster -= std::floor(phaseMaster);
    phaseSubHalf -= std::floor(phaseSubHalf);
    phaseA -= std::floor(phaseA);
    phaseB -= std::floor(phaseB);
    phaseLockA -= std::floor(phaseLockA);
    phaseLockB -= std::floor(phaseLockB);

    // Master sine plus Sub Warmth: phase-locked 2nd and 3rd harmonics (no DC, no phase shift).
    // Fused sub uses Fit alone (direct oscillator lock); bypass sub adds LR4 lag for split lock.
    // Phase modulation and the feedback loop read the master sine. Without them its products are signed
    // zeros added to fb's +0, which give +0 whatever the sine, so it is not made.
    const double fbAmt = os.value[fbGain];
    const bool masterRead = os.value[pmA] != 0.0 || os.value[pmB] != 0.0 || fbAmt > 1.0e-5;
    const double master = masterRead ? std::sin(kTwoPi * phaseMaster) : 0.0;
    const double subBasePhase = subDownOct ? phaseSubHalf : phaseMaster;
    const double subWarmthVal = os.value[subWarmth_];

    double fb = 0.0;
    if (fbAmt > 1.0e-5) {
        const double fbTap2 = std::min(os.value[fbDelay] + os.value[fbPeriod], feedback.maxDelay());
        const double fbRaw = 0.5 * (feedback.read(os.value[fbDelay]) + feedback.read(fbTap2));
        fb = fbAmt * std::tanh(feedbackDc.process(fbRaw));
    }

    const double phiA = kTwoPi * frac(phaseA + os.value[offA]);
    const double phiB = kTwoPi * frac(phaseB + os.value[offB]);
    const double phiLockA = kTwoPi * frac(phaseLockA + os.value[offA]);
    const double phiLockB = kTwoPi * frac(phaseLockB + os.value[offB]);
    const double xfm = os.value[crossFmO];
    const double xfmRad = xfm > 1.0e-5 ? (4.2 * xfm * xfm) : 0.0;
    const double modA = os.value[pmA] * master + fb + xfmRad * prevVoiceB;
    const double modB = os.value[pmB] * master + fb + xfmRad * prevVoiceA;
    double rawA = renderVoice(stackA, os.value[shapeA], phiA, phiLockA, modA, os.value[incA], os.value[offA]);
    double rawB = renderVoice(stackB, os.value[shapeB], phiB, phiLockB, modB, os.value[incB], os.value[offB]);
    prevVoiceA += crossFmCoef * (rawA - prevVoiceA);
    prevVoiceB += crossFmCoef * (rawB - prevVoiceB);
    if (fbAmt > 1.0e-5) {
        const double lockA = std::sin(phiLockA + os.value[pmA] * master + fb);
        const double lockB = std::sin(phiLockB + os.value[pmB] * master + fb);
        feedback.write(static_cast<float>(feedbackLp.process(reachCoefs(os.value[loopG]), 0.5 * (lockA + lockB))));
        fbActive = true;
    } else if (fbActive) {
        feedback.clear();
        feedbackDc.reset();
        feedbackLp.reset();
        fbActive = false;
    }

    // Negative Cross-FM blends Ring Modulation (A * B) before the shaper.
    if (xfm < -1.0e-5) {
        const double rm = -xfm;
        const double ring = 1.45 * rawA * rawB;
        rawA = (1.0 - 0.65 * rm) * rawA + 0.85 * rm * ring;
        rawB = (1.0 - 0.65 * rm) * rawB + 0.85 * rm * ring;
    }

    // Centered oscillator balance (0 = mono Osc A, 0.5 = full stereo A/B, 1 = mono Osc B)
    // followed by optional pre-shaper Reese cross-mix and fused phase-locked sub foundation.
    const double gA = os.value[oscGainA];
    const double gB = os.value[oscGainB];
    double a = gA * rawA + (1.0 - gA) * rawB;
    double b = gB * rawB + (1.0 - gB) * rawA;
    const double rc = os.value[reeseCrossO];
    if (rc > 1.0e-5) {
        const double invNorm = 1.0 / std::sqrt(1.0 + rc * rc);
        const double ca = (a + rc * b) * invNorm;
        const double cb = (b + rc * a) * invNorm;
        a = ca;
        b = cb;
    }
    const double sfG = os.value[subFusedGain];
    if (sfG > 1.0e-5) {
        const double subFused = subWave(kTwoPi * frac(subBasePhase + os.value[subFitRot]), subWarmthVal);
        const double subScale = 1.0 / (1.0 + 0.55 * sfG);
        a = (a + sfG * subFused) * subScale;
        b = (b + sfG * subFused) * subScale;
    }

    // Formant-tracked unvoiced breath/fricative noise.
    const double unv = os.value[unvoicedO];
    if (unv > 1.0e-5) {
        const auto nextNoise = [](std::uint32_t& state) noexcept TF_NONBLOCKING -> double {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return static_cast<double>(static_cast<std::int32_t>(state)) * (1.0 / 2147483648.0);
        };
        const auto uCoefs = hba::dsp::SvfCoefs::fromGK(os.value[unvG], 1.0 / 1.8);
        a += 0.55 * unv * unvFilterA.bandpass(uCoefs, nextNoise(unvRngA) * unvRateScale);
        b += 0.55 * unv * unvFilterB.bandpass(uCoefs, nextNoise(unvRngB) * unvRateScale);
        unvActive = true;
    } else if (unvActive) {
        unvFilterA.reset();
        unvFilterB.reset();
        unvActive = false;
    }

    // Dual-filter coefficients and smoothly blended routing weights.
    const double stereoSgn = os.value[width];
    updateFilterControls(f1c, os.value[reachHzO], os.value[reachG], os.value[filterResO], os.value[filterDriveG],
                         filterFrom, filterTo, filterRate);
    const FilterControls& fc = f1c;
    const bool hasF2 = filter2To != Filter2Type::off || filter2From != Filter2Type::off;
    if (hasF2) {
        if (filter2To != Filter2Type::off)
            f2cTo.set({filter2TypeToSharedModel(filter2To), os.value[filter2HzO], os.value[filter2ResO], 0.5, true},
                      filterRate);
        if (filter2From != filter2To && filter2From != Filter2Type::off)
            f2cFrom.set({filter2TypeToSharedModel(filter2From), os.value[filter2HzO], os.value[filter2ResO], 0.5, true},
                        filterRate);
    }
    const double f2Mix = os.value[filterMixO];
    const double splitG = os.value[splitGainO];
    const double interFoldW = hasF2 ? os.value[interFoldO] : 0.0;
    const double parallelW = hasF2 ? os.value[parallelO] : 0.0;
    const double splitW = hasF2 ? os.value[splitO] : 0.0;
    const double serialW = std::max(0.0, 1.0 - interFoldW - parallelW - splitW);
    const double filterPost = os.value[filterPost_];

    // Pre-Fold filter stage (single filter call per channel across all smoothly blended routing modes).
    if (filterPost < 1.0 - 1.0e-5) {
        double pa = a, pb = b;
        double lpA = a, lpB = b;
        if (splitW > 1.0e-5) {
            const double va = (a - splitPreStateA) * splitG;
            lpA = va + splitPreStateA;
            splitPreStateA = lpA + va;
            const double vb = (b - splitPreStateB) * splitG;
            lpB = vb + splitPreStateB;
            splitPreStateB = lpB + vb;
        } else {
            splitPreStateA = splitPreStateB = 0.0;
        }
        const double f1InA = splitW > 1.0e-5 ? ((1.0 - splitW) * a + splitW * lpA) : a;
        const double f1InB = splitW > 1.0e-5 ? ((1.0 - splitW) * b + splitW * lpB) : b;
        const double f1a = filterPreA.process(filterFrom, filterTo, filterXfade, fc, f1InA, -stereoSgn);
        const double f1b = filterPreB.process(filterFrom, filterTo, filterXfade, fc, f1InB, stereoSgn);
        const double preF2W = serialW + parallelW + splitW;
        if (hasF2 && preF2W > 1.0e-5) {
            const double invPreF2 = 1.0 / preF2W;
            const double f2InA = (serialW * f1a + parallelW * a + splitW * (a - lpA)) * invPreF2;
            const double f2InB = (serialW * f1b + parallelW * b + splitW * (b - lpB)) * invPreF2;
            const double f2a =
                filter2PreA.process(filter2From, filter2To, filter2Xfade, f2cFrom, f2cTo, f2InA, -stereoSgn);
            const double f2b =
                filter2PreB.process(filter2From, filter2To, filter2Xfade, f2cFrom, f2cTo, f2InB, stereoSgn);
            const double spMixA = (1.0 - f2Mix) * f1a + f2Mix * f2a;
            const double spMixB = (1.0 - f2Mix) * f1b + f2Mix * f2b;
            pa = (serialW + parallelW) * spMixA + splitW * (f1a + f2a) + interFoldW * f1a;
            pb = (serialW + parallelW) * spMixB + splitW * (f1b + f2b) + interFoldW * f1b;
        } else {
            filter2PreA.reset();
            filter2PreB.reset();
            pa = f1a;
            pb = f1b;
        }
        a = (1.0 - filterPost) * pa + filterPost * a;
        b = (1.0 - filterPost) * pb + filterPost * b;
        preActive = true;
    } else if (preActive) {
        filterPreA.reset();
        filterPreB.reset();
        filter2PreA.reset();
        filter2PreB.reset();
        splitPreStateA = splitPreStateB = 0.0;
        preActive = false;
    }

    // Pre/Post-Fold Vocal Tract (Tube / Formant / Cavity) with click-free crossfade; fold at local 16x rate.
    const double tractAmount = os.value[tractAmt];
    const double postMix = os.value[tractPost_];
    const double g = os.value[driveGain], off = os.value[asymOffset], warp = os.value[warpAmt];
    const int local = localA.factor();
    float* buf = bufLocal.data();

    double vaIn = a, vbIn = b;
    if (postMix < 1.0 - 1.0e-5 && tractAmount > 1.0e-5) {
        const double preA = tractPreA.process(tractFrom, tractTo, tractModeXfade, tractAmount, a);
        const double preB = tractPreB.process(tractFrom, tractTo, tractModeXfade, tractAmount, b);
        vaIn = (1.0 - postMix) * preA + postMix * a;
        vbIn = (1.0 - postMix) * preB + postMix * b;
        tractPreActive = true;
    } else if (tractPreActive) {
        tractPreA.reset();
        tractPreB.reset();
        tractPreActive = false;
    }

    localA.up(static_cast<float>(vaIn), buf);
    for (int k = 0; k < local; ++k)
        buf[k] = static_cast<float>(foldA.process(buf[k], g, off, warp, foldFrom, foldTo, foldMix));
    double ya = localA.down(buf);
    localB.up(static_cast<float>(vbIn), buf);
    for (int k = 0; k < local; ++k)
        buf[k] = static_cast<float>(foldB.process(buf[k], g, off, warp, foldFrom, foldTo, foldMix));
    double yb = localB.down(buf);

    if (postMix > 1.0e-5 && tractAmount > 1.0e-5) {
        const double postA = tractPostA.process(tractFrom, tractTo, tractModeXfade, tractAmount, ya);
        const double postB = tractPostB.process(tractFrom, tractTo, tractModeXfade, tractAmount, yb);
        ya = (1.0 - postMix) * ya + postMix * postA;
        yb = (1.0 - postMix) * yb + postMix * postB;
        tractPostActive = true;
    } else if (tractPostActive) {
        tractPostA.reset();
        tractPostB.reset();
        tractPostActive = false;
    }

    float sub = 0.0f;
    if (needMasterTap || os.value[subBypassGain] > 1.0e-5) {
        const auto subSine = static_cast<float>(subWave(kTwoPi * frac(subBasePhase + os.value[subRot]), subWarmthVal));
        localSub.up(subSine, buf);
        for (int k = 0; k < local; ++k) {
            const float prev = subFoldDelay;
            subFoldDelay = buf[k];
            buf[k] = prev;
        }
        sub = localSub.down(buf);
        bypassSubActive = true;
    } else if (bypassSubActive) {
        localSub.reset();
        subFoldDelay = 0.0f;
        bypassSubActive = false;
    }

    // Post-Fold Dual Filter, Weight, and Stereo Sculpt (click-free across all routing & model switches).
    const WeightMix mix{os.value[weightG], os.value[weightDry], os.value[weightOne], os.value[weightTwo]};
    double filtA = ya, filtB = yb;
    if (interFoldW >= 1.0 - 1.0e-5) {
        filterPostA.reset();
        filterPostB.reset();
        splitPostStateA = splitPostStateB = 0.0;
        const double f2a = filter2PostA.process(filter2From, filter2To, filter2Xfade, f2cFrom, f2cTo, ya, -stereoSgn);
        const double f2b = filter2PostB.process(filter2From, filter2To, filter2Xfade, f2cFrom, f2cTo, yb, stereoSgn);
        filtA = stage2TubeA.process((1.0 - f2Mix) * ya + f2Mix * f2a, os.value[stage2DriveO]);
        filtB = stage2TubeB.process((1.0 - f2Mix) * yb + f2Mix * f2b, os.value[stage2DriveO]);
        stage2Active = true;
        if (topActive) {
            topA.reset();
            topB.reset();
            topActive = false;
        }
    } else {
        const double normalW = 1.0 - interFoldW;
        double normA = ya, normB = yb;
        double f1a = ya, f1b = yb;
        double lpA = ya, lpB = yb;
        const bool needPostF1 = filterPost > 1.0e-5;
        if (needPostF1) {
            if (splitW > 1.0e-5) {
                const double va = (ya - splitPostStateA) * splitG;
                lpA = va + splitPostStateA;
                splitPostStateA = lpA + va;
                const double vb = (yb - splitPostStateB) * splitG;
                lpB = vb + splitPostStateB;
                splitPostStateB = lpB + vb;
            } else {
                splitPostStateA = splitPostStateB = 0.0;
            }
            const double splitNorm = splitW / std::max(normalW, 1.0e-6);
            const double f1InA = splitW > 1.0e-5 ? ((1.0 - splitNorm) * ya + splitNorm * lpA) : ya;
            const double f1InB = splitW > 1.0e-5 ? ((1.0 - splitNorm) * yb + splitNorm * lpB) : yb;
            f1a = filterPostA.process(filterFrom, filterTo, filterXfade, fc, f1InA, -stereoSgn);
            f1b = filterPostB.process(filterFrom, filterTo, filterXfade, fc, f1InB, stereoSgn);
        } else {
            filterPostA.reset();
            filterPostB.reset();
            splitPostStateA = splitPostStateB = 0.0;
        }

        const bool needPostF2 = hasF2 && (needPostF1 || interFoldW > 1.0e-5);
        double f2a = ya, f2b = yb;
        if (needPostF2) {
            const double serEff = needPostF1 ? serialW : 0.0;
            const double parEff = (needPostF1 ? parallelW : 0.0) + interFoldW;
            const double splEff = needPostF1 ? splitW : 0.0;
            const double invSum = 1.0 / std::max(serEff + parEff + splEff, 1.0e-6);
            const double f2InA = (serEff * f1a + parEff * ya + splEff * (ya - lpA)) * invSum;
            const double f2InB = (serEff * f1b + parEff * yb + splEff * (yb - lpB)) * invSum;
            f2a = filter2PostA.process(filter2From, filter2To, filter2Xfade, f2cFrom, f2cTo, f2InA, -stereoSgn);
            f2b = filter2PostB.process(filter2From, filter2To, filter2Xfade, f2cFrom, f2cTo, f2InB, stereoSgn);
        } else {
            filter2PostA.reset();
            filter2PostB.reset();
        }

        if (needPostF1) {
            double pa = f1a, pb = f1b;
            if (hasF2) {
                const double invNormW = 1.0 / std::max(normalW, 1.0e-6);
                const double spMixA = (1.0 - f2Mix) * f1a + f2Mix * f2a;
                const double spMixB = (1.0 - f2Mix) * f1b + f2Mix * f2b;
                pa = ((serialW + parallelW) * spMixA + splitW * (f1a + f2a)) * invNormW;
                pb = ((serialW + parallelW) * spMixB + splitW * (f1b + f2b)) * invNormW;
            }
            if (filterPost < 1.0 - 1.0e-5) {
                const ReachCoefs top = reachCoefs(os.value[topG]);
                normA = filterPost * pa + (1.0 - filterPost) * topA.process(top, ya);
                normB = filterPost * pb + (1.0 - filterPost) * topB.process(top, yb);
                topActive = true;
            } else {
                normA = pa;
                normB = pb;
                if (topActive) {
                    topA.reset();
                    topB.reset();
                    topActive = false;
                }
            }
        } else {
            const ReachCoefs top = reachCoefs(os.value[topG]);
            normA = topA.process(top, ya);
            normB = topB.process(top, yb);
            topActive = true;
        }

        if (interFoldW > 1.0e-5) {
            const double ifA = stage2TubeA.process((1.0 - f2Mix) * ya + f2Mix * f2a, os.value[stage2DriveO]);
            const double ifB = stage2TubeB.process((1.0 - f2Mix) * yb + f2Mix * f2b, os.value[stage2DriveO]);
            stage2Active = true;
            filtA = normalW * normA + interFoldW * ifA;
            filtB = normalW * normB + interFoldW * ifB;
        } else {
            if (stage2Active) {
                stage2TubeA.reset();
                stage2TubeB.reset();
                stage2Active = false;
            }
            filtA = normA;
            filtB = normB;
        }
    }
    const double preScA = weightA.process(mix, filtA);
    const double preScB = weightB.process(mix, filtB);
    const auto curSlot = static_cast<std::size_t>(sculptSlot);
    const auto prevSlot = static_cast<std::size_t>(sculptSlot ^ 1);
    ya = sculptA[curSlot].process(sculptCoefsA, preScA, sculptModeCur);
    yb = sculptB[curSlot].process(sculptCoefsB, preScB, sculptModeCur);
    if (sculptXfadeMix < 1.0) {
        const double oldA = sculptA[prevSlot].process(sculptCoefsA, preScA, sculptModePrev);
        const double oldB = sculptB[prevSlot].process(sculptCoefsB, preScB, sculptModePrev);
        const double ang = sculptXfadeMix * (kPi * 0.5);
        const double gNew = std::sin(ang);
        const double gOld = std::cos(ang);
        ya = gNew * ya + gOld * oldA;
        yb = gNew * yb + gOld * oldB;
    }

    // Width: exact mono at 0; 18% cross-bleed remains at 100%, so each ear still hears the reese beating.
    const double w = os.value[width];
    const double bleed = 1.0 - 0.82 * w;
    const double invNorm = 1.0 / (1.0 + bleed);
    double l = (ya + bleed * yb) * invNorm;
    double r = (yb + bleed * ya) * invNorm;

    // Cytomic 2nd-order Butterworth High-Shelf Air band (up to +9 dB above ~2.2-5.2 kHz):
    // strictly monotonic, zero aliasing, zero low-frequency phase shift vs the locked sub.
    const double airA = os.value[airAmtO];
    if (airA > 1.0 + 1.0e-5) {
        constexpr double kAirK = 1.4142135623730951; // sqrt(2), Butterworth Q = 0.7071
        const auto cAir = hba::dsp::SvfCoefs::fromGK(os.value[airG], kAirK);
        const double a2 = airA * airA;
        double v1l = 0.0, v2l = 0.0;
        airL.tick(cAir, l, v1l, v2l);
        const double hl = l - kAirK * v1l - v2l;
        l = v2l + airA * kAirK * v1l + a2 * hl;

        double v1r = 0.0, v2r = 0.0;
        airR.tick(cAir, r, v1r, v2r);
        const double hr = r - kAirK * v1r - v2r;
        r = v2r + airA * kAirK * v1r + a2 * hr;
        airActive = true;
    } else if (airActive) {
        airL.reset();
        airR.reset();
        airActive = false;
    }

    const auto idx = static_cast<std::size_t>(j);
    bufSub[idx] = sub;
    bufL[idx] = static_cast<float>(l);
    bufR[idx] = static_cast<float>(r);
}

// One reese voice: its model at the centre phase plus the stack's side voices,
// every one phase-modulated by the same `mod` (radians) and offset by the same
// `offset` (cycles). The centre keeps the engine's own phase, so a stack of one
// is the single voice exactly.
double Engine::Impl::renderVoice(VoiceStack& v, double shape, double phi, double phiLock, double mod, double inc,
                                 double offset) noexcept TF_NONBLOCKING {
    const double modCycles = mod / kTwoPi;
    // A pure Sine voice needs no phase bookkeeping for PolyBLEP.
    const bool sineOnly = v.to == VoiceModel::sine && (v.mix >= 1.0 || v.from == VoiceModel::sine);
    if (sineOnly && stackEnd == 1) {
        v.live[0] = false;
        return os.value[stackGain0] * warpedSine(shape, phi, phiLock, mod, inc, beatLockOn);
    }
    const auto model = [&](std::size_t j, VoiceModel m, double ph, double phLock, double t, double dt, double step,
                           bool locked) noexcept TF_NONBLOCKING -> double {
        if (m == VoiceModel::sine)
            return warpedSine(shape, ph, phLock, mod, step, locked);
        if (m == VoiceModel::hyper && j == 0)
            return hyperCenterSample(v.hyperPhase, v.shape, t, dt, step, modCycles, offset);
        return modelSample(m, v.shape, t, dt);
    };
    const auto sample = [&](std::size_t j, double ph, double phLock, double step,
                            bool locked) noexcept TF_NONBLOCKING -> double {
        if (sineOnly) {
            v.live[j] = false;
            return warpedSine(shape, ph, phLock, mod, step, locked);
        }
        const double t = frac(ph / kTwoPi + modCycles);
        const double dt = v.live[j] ? wrapHalf(t - v.lastT[j]) : 0.0;
        v.lastT[j] = t;
        v.live[j] = true;
        const double now = model(j, v.to, ph, phLock, t, dt, step, locked);
        if (v.mix >= 1.0 || v.from == v.to)
            return now;
        return v.mix * now + (1.0 - v.mix) * model(j, v.from, ph, phLock, t, dt, step, locked);
    };
    double out = os.value[stackGain0] * sample(0, phi, phiLock, inc, beatLockOn);
    for (std::size_t j = 1; j < stackEnd; ++j) {
        const double gain = os.value[stackGain0 + j];
        if (gain == 0.0) {
            v.live[j] = false;
            continue;
        }
        const double step = inc * stackMul[j] + stackAdd[j];
        v.phase[j] += step;
        v.phase[j] -= std::floor(v.phase[j]);
        const double ph = kTwoPi * frac(v.phase[j] + offset);
        out += gain * sample(j, ph, ph, step, false);
    }
    return out;
}

// Side voices restart at the same spread-out phases every time (voice B's
// interleaved with A's), so a note sounds the same however many came before it.
void Engine::Impl::resetStacks() noexcept TF_NONBLOCKING {
    hba::dsp::unisonSpreadPhases(0.0, stackA.phase);
    hba::dsp::unisonSpreadPhases(0.5, stackB.phase);
    constexpr std::array<double, 6> kHyperSeedA{0.113, 0.289, 0.461, 0.637, 0.809, 0.941};
    constexpr std::array<double, 6> kHyperSeedB{0.197, 0.373, 0.547, 0.719, 0.883, 0.059};
    stackA.hyperPhase = kHyperSeedA;
    stackB.hyperPhase = kHyperSeedB;
    for (auto& x : stackA.live)
        x = false;
    for (auto& x : stackB.live)
        x = false;
}

void Engine::Impl::goIdle() noexcept TF_NONBLOCKING {
    resetDsp();
    gate.reset();
    filterEnv.reset();
    idle = true;
    silentCount = 0;
    snapNext = true;
}

void Engine::Impl::updateClock(const Transport& t) noexcept TF_NONBLOCKING {
    const double bpm = std::clamp(t.bpm, kMinBpm, kMaxBpm);
    qps = bpm / 60.0 / fs;
    playing = t.playing;
    if (playing) {
        const double expected = anchorPpq + static_cast<double>(sinceAnchor) * qps;
        if (!wasPlaying || bpm != anchorBpm || std::abs(t.ppq - expected) > kPpqTolerance) {
            anchorPpq = t.ppq;
            anchorBpm = bpm;
            sinceAnchor = 0;
        }
    }
    wasPlaying = playing;
}

void Engine::Impl::process(const Params& p, const Transport& transport, float* left, float* right, int numSamples,
                           Taps taps) noexcept TF_NONBLOCKING {
    ScopedFlushDenormals noDenormals;
    clipMaxDb = clipSumDb = 0.0;
    phaseResetOn = p.on(ParamId::phaseReset);
    beatLockOn = p.on(ParamId::beatLock);
    playModeCur = static_cast<PlayMode>(std::clamp(p.choice(ParamId::playMode), 0, 1));
    glideModeCur = static_cast<GlideMode>(std::clamp(p.choice(ParamId::glideMode), 0, 1));
    octaveSt = kOctaveSemitones[static_cast<std::size_t>(std::clamp(p.choice(ParamId::octave), 0, 3))];
    updateClock(transport);
    // A MIDI event can split a block even inside a control period. Only the last tick in this
    // process call is visible through modulation(), and a short call may have no tick at all.
    if (countdown < numSamples)
        prepareModulation(p);

    int n = 0;
    if (!idle) {
        double blockMinLimGain = 1.0;
        for (; n < numSamples; ++n) {
            if (countdown == 0) {
                controlTick(p, numSamples - n <= controlBase);
                countdown = controlBase;
            }
            --countdown;

            if (gate.step() && pendingNote >= 0) {
                const int note = pendingNote;
                const double vel = pendingVelocity;
                pendingNote = -1;
                beginNote(note, vel);
            }
            filterEnv.step();
            const double env = gateDelay.process(gate.value());

            const bool needMasterTap = taps.master != nullptr;
            for (int j = 0; j < factor; ++j)
                oversampledSample(j, needMasterTap);
            const double sub = decSub.process(bufSub.data());
            const double l = decL.process(bufL.data());
            const double r = decR.process(bufR.data());

            base.next();

            // Cohesive bass (subFuse = 0): full-range body without forced HP chasm or clipper slam.
            // Sub bypass (subFuse > 0): smoothly engages the LR4 sub split + dedicated 4x growl clipper.
            const double fuse = std::clamp(base.value[subFuseAmt], 0.0, 1.0);
            const double hpL = growlHpL.process(cSub, l);
            const double hpR = growlHpR.process(cSub, r);
            double gl = (1.0 - fuse) * l + fuse * hpL;
            double gr = (1.0 - fuse) * r + fuse * hpR;
            squash.process(gl, gr, base.value[squashAmt]);
            const double stageGain = 1.0 + fuse * (kGrowlGain - 1.0);
            gl *= stageGain;
            gr *= stageGain;

            // Surgical -48 dB/oct mono-below-xover (2x LR4 HP on side, matched 2x LR4 AP on mid)
            // plus Stereo Dimension strictly above xover, collapsing to bit-exact mono at Width = 0%.
            double midLo = 0.0, midHi = 0.0;
            const double midAligned = midAp.process(cXover, 0.5 * (gl + gr));
            chorusSplit.process(cXover, midAligned, midLo, midHi);
            const double mGain = base.value[midGain];
            midLo *= mGain;
            midHi *= mGain;
            const double side = sideHp2.process(cXover, sideHp.process(cXover, 0.5 * (gl - gr))) * base.value[sideGain];
            double hiL = midHi + side;
            double hiR = midHi - side;
            const double dryHiL = hiL, dryHiR = hiR;
            dimension.process(hiL, hiR, base.value[chorusAmt], base.value[chorusRateHz]);
            const double dL = hiL - dryHiL;
            const double dR = hiR - dryHiR;
            const double dMid = 0.5 * (dL + dR);
            const double dSide =
                chorusSideHp2.process(cXover, chorusSideHp.process(cXover, 0.5 * (dL - dR))) * base.value[chorusWidth];
            const double stL = midLo + dryHiL + dMid + dSide;
            const double stR = midLo + dryHiR + dMid - dSide;

            // Sub lock: the 4x trip + matched 0.5-sample linear midpoint keeps exact latency parity
            // between cohesive mode, split-bypass mode, subOut, and masterTap.
            std::array<float, ClipTrip::kFactor> upSub{};
            const double bypassSubGain = base.value[subLevel] * fuse;
            clip2xSub.up(static_cast<float>(subLp.process(cSub, sub) * bypassSubGain), upSub.data());
            for (std::size_t k = 0; k < ClipTrip::kFactor; ++k) {
                const double vs = upSub[k];
                upSub[k] = static_cast<float>(0.5 * (vs + subClipHalfDelay));
                subClipHalfDelay = vs;
            }
            const double subOut = clip2xSub.down(upSub.data());
            double masterTap = 0.0;
            if (needMasterTap) {
                std::array<float, ClipTrip::kFactor> upMaster{};
                clip2xMaster.up(static_cast<float>(sub), upMaster.data());
                for (std::size_t k = 0; k < ClipTrip::kFactor; ++k) {
                    const double vm = upMaster[k];
                    upMaster[k] = static_cast<float>(0.5 * (vm + masterClipHalfDelay));
                    masterClipHalfDelay = vm;
                }
                masterTap = clip2xMaster.down(upMaster.data());
                masterTapActive = true;
            } else if (masterTapActive) {
                clip2xMaster.reset();
                masterClipHalfDelay = 0.0;
                masterTapActive = false;
            }

            const double held = -subPeakHold.process(-std::abs(subOut));
            subEnvelope = held > subEnvelope ? held : subEnvelope + subEnvelopeRelease * (held - subEnvelope);
            const double level = base.value[growlLevel];
            const double cohesiveThreshold = staging::kMargin / std::max(level, 0.05);
            const double splitThreshold =
                std::min(base.value[growlCeiling], staging::growlThreshold(subEnvelope, level));
            const double growlThreshold = (1.0 - fuse) * cohesiveThreshold + fuse * splitThreshold;
            const double lim = base.value[limitAmt];

            constexpr double clipCeil0 = staging::kClipCeiling0;
            constexpr double clipCeil1 = staging::kClipCeiling1;
            std::array<float, ClipTrip::kFactor> upL{}, upR{};
            const double preClip = 0.5 * (stL + stR);
            clip2xL.up(static_cast<float>(stL), upL.data());
            clip2xR.up(static_cast<float>(stR), upR.data());
            double clipDbNow = 0.0;
            if (fuse > 1.0e-5) {
                for (std::size_t k = 0; k < ClipTrip::kFactor; ++k) {
                    const double rawL = upL[k], rawR = upR[k];
                    const double cleanL = 0.5 * (rawL + cleanHalfDelayL);
                    cleanHalfDelayL = rawL;
                    const double cleanR = 0.5 * (rawR + cleanHalfDelayR);
                    cleanHalfDelayR = rawR;
                    double a = rawL, c = rawR;
                    for (std::size_t pass = 0; pass < kClipPasses; ++pass) {
                        const double gain = pass == 0 ? growlClipAdaa.process(a, c, clipCeil0)
                                                      : softClipLinked(a, c, 0.78 * clipCeil1, clipCeil1);
                        if (pass == 0)
                            clipDbNow = std::max(clipDbNow, -gainToDb(gain));
                        a = postClipHp[pass][0].process(cSubClip, a);
                        c = postClipHp[pass][1].process(cSubClip, c);
                        if (pass == 0) {
                            const double pm = midApPost.process(cXoverClip, 0.5 * (a + c));
                            const double ps = sideHpPost.process(cXoverClip, 0.5 * (a - c));
                            a = pm + ps;
                            c = pm - ps;
                        }
                    }
                    upL[k] = static_cast<float>((1.0 - fuse) * cleanL + fuse * a);
                    upR[k] = static_cast<float>((1.0 - fuse) * cleanR + fuse * c);
                }
                fuseClipActive = true;
            } else {
                if (fuseClipActive) {
                    growlClipAdaa.reset();
                    for (auto& pass : postClipHp)
                        for (auto& f : pass)
                            f.reset();
                    midApPost.reset();
                    sideHpPost.reset();
                    fuseClipActive = false;
                }
                for (std::size_t k = 0; k < ClipTrip::kFactor; ++k) {
                    const double rawL = upL[k], rawR = upR[k];
                    upL[k] = static_cast<float>(0.5 * (rawL + cleanHalfDelayL));
                    cleanHalfDelayL = rawL;
                    upR[k] = static_cast<float>(0.5 * (rawR + cleanHalfDelayR));
                    cleanHalfDelayR = rawR;
                }
            }
            gl = clip2xL.down(upL.data());
            gr = clip2xR.down(upR.data());
            if (clipDbNow > 0.0) {
                clipMaxDb = std::max(clipMaxDb, clipDbNow);
                clipSumDb += clipDbNow;
            }

            // Gate + velocity scaling, then two look-ahead limiters with identical delay,
            // the safety clip at full scale, and Ceiling's gain.
            const double velEnv = env * base.value[ampVel];
            const double subGated = subOut * velEnv;
            double outL = gl * velEnv, outR = gr * velEnv;
            std::array<double, 1> growlDelayed{0.5 * (gl + gr)};
            limiter.process(outL, outR, growlDelayed, growlThreshold, lim);
            outL *= level;
            outR *= level;
            growlDelayed[0] *= level;
            double subL = subGated, subR = subGated;
            std::array<double, 2> subDelayed{masterTap, subOut};
            subLimiter.process(subL, subR, subDelayed, 1.0, lim);
            blockMinLimGain = std::min(blockMinLimGain, std::min(limiter.gain(), subLimiter.gain()));
            outL += subL;
            outR += subR;
            outputClip(outL, outR, 1.0, lim);
            const double ceilingLin = base.value[ceilingGain];

            left[n] = static_cast<float>(outL * ceilingLin);
            right[n] = static_cast<float>(outR * ceilingLin);
            if (taps.master != nullptr)
                taps.master[n] = static_cast<float>(subDelayed[0]);
            // (The limiters delay the taps but do not gain them: their gains are applied here.)
            if (taps.growl != nullptr)
                taps.growl[n] = static_cast<float>(growlDelayed[0] * limiter.gain() * ceilingLin);
            if (taps.sub != nullptr)
                taps.sub[n] = static_cast<float>(subDelayed[1] * subLimiter.gain() * ceilingLin);
            if (taps.growlPreClip != nullptr)
                taps.growlPreClip[n] = static_cast<float>(preClip);

            ++sinceAnchor;
            ++sinceNoteStart;
            ++freeSamples;

            if (gate.silent() && notes.empty() && pendingNote < 0) {
                if (++silentCount > gateDelay.delay() + limiter.latency() + 2) {
                    goIdle();
                    ++n;
                    break;
                }
            } else {
                silentCount = 0;
            }
        }
        grDb = static_cast<float>(-gainToDb(blockMinLimGain));
    }
    clipDb = static_cast<float>(clipMaxDb);
    clipMeanDb = static_cast<float>(clipSumDb / numSamples);
    squashMakeupDb = static_cast<float>(squash.makeupDb());

    // Idle: silence, and the clocks keep running.
    if (n < numSamples) {
        for (int i = n; i < numSamples; ++i) {
            left[i] = 0.0f;
            right[i] = 0.0f;
            if (taps.master != nullptr)
                taps.master[i] = 0.0f;
            if (taps.growl != nullptr)
                taps.growl[i] = 0.0f;
            if (taps.sub != nullptr)
                taps.sub[i] = 0.0f;
            if (taps.growlPreClip != nullptr)
                taps.growlPreClip[i] = 0.0f;
        }
        grDb = 0.0f;
        // The modulation keeps its control periods while the DSP sleeps.
        for (; n < numSamples; ++n) {
            if (countdown == 0) {
                modTick(p, tickCoef, false, numSamples - n <= controlBase);
                countdown = controlBase;
            }
            --countdown;
            ++sinceAnchor;
            ++sinceNoteStart;
            ++freeSamples;
        }
    }
}

Engine::Engine() : impl_(std::make_unique<Impl>()) { impl_->prepare(48000.0, 4); }
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int /*maxBlockSize*/, int oversampling) {
    impl_->prepare(sampleRate > 0.0 ? sampleRate : 48000.0, std::max(1, oversampling));
}
void Engine::reset() noexcept TF_NONBLOCKING { impl_->reset(); }
int Engine::latencySamples() const noexcept TF_NONBLOCKING { return impl_->latency(); }
int Engine::oversamplingFactor() const noexcept TF_NONBLOCKING { return impl_->factor; }

void Engine::noteOn(int midiNote, float velocity) noexcept TF_NONBLOCKING { impl_->noteOn(midiNote, velocity); }
void Engine::noteOff(int midiNote) noexcept TF_NONBLOCKING { impl_->noteOff(midiNote); }
void Engine::sustain(bool down) noexcept TF_NONBLOCKING { impl_->sustain(down); }
void Engine::allNotesOff() noexcept TF_NONBLOCKING { impl_->allNotesOff(); }
void Engine::setModCurves(const ModCurves& curves) noexcept TF_NONBLOCKING { impl_->modCurves = curves; }
void Engine::setRoutes(const ModRoutes& routes) noexcept TF_NONBLOCKING { impl_->routes = routes; }

void Engine::pitchBend(float semitones) noexcept TF_NONBLOCKING {
    impl_->bendTarget = std::clamp(static_cast<double>(semitones), -impl_->bendRange, impl_->bendRange);
}
void Engine::setPitchBendRange(float semitones) noexcept TF_NONBLOCKING {
    impl_->bendRange = std::clamp(static_cast<double>(semitones), 1.0, 48.0);
    impl_->bendTarget = std::clamp(impl_->bendTarget, -impl_->bendRange, impl_->bendRange);
}
void Engine::setModWheel(float norm01) noexcept TF_NONBLOCKING {
    impl_->wheelTarget = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::setSlide(float norm01) noexcept TF_NONBLOCKING {
    impl_->slideTarget = 2.0 * std::clamp(static_cast<double>(norm01), 0.0, 1.0) - 1.0;
}
void Engine::setPressure(float norm01) noexcept TF_NONBLOCKING {
    impl_->pressureTarget = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     Taps taps) noexcept TF_NONBLOCKING {
    if (numSamples <= 0 || left == nullptr || right == nullptr) return;
    impl_->process(params, transport, left, right, numSamples, taps);
}

float Engine::currentHz() const noexcept TF_NONBLOCKING { return impl_->hz; }
bool Engine::gateOpen() const noexcept TF_NONBLOCKING { return !impl_->notes.empty(); }
int Engine::activeNote() const noexcept TF_NONBLOCKING { return impl_->notes.top(); }
float Engine::gainReductionDb() const noexcept TF_NONBLOCKING { return std::max(0.0f, impl_->grDb); }
double Engine::modPpq() const noexcept TF_NONBLOCKING { return impl_->uiPpq; }
double Engine::notePpq() const noexcept TF_NONBLOCKING { return impl_->uiNotePpq; }
double Engine::freeSeconds() const noexcept TF_NONBLOCKING { return impl_->uiFreeSec; }
double Engine::noteSeconds() const noexcept TF_NONBLOCKING { return impl_->uiNoteSec; }
float Engine::growlClipDb() const noexcept TF_NONBLOCKING { return impl_->clipDb; }
float Engine::growlClipMeanDb() const noexcept TF_NONBLOCKING { return impl_->clipMeanDb; }
float Engine::squashMakeupDb() const noexcept TF_NONBLOCKING { return impl_->squashMakeupDb; }
const ModulationState& Engine::modulation() const noexcept TF_NONBLOCKING { return impl_->ui; }
}
