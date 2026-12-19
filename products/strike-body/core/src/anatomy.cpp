// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the formulas say each layer of a hit does: the engine's own formulas (sb/formulas.h, sb/performance.h,
// sb/modal_models.h) read from the parameters as played.
#include "sb/anatomy.h"

#include "sb/formulas.h"
#include "sb/modal_models.h"
#include "sb/performance.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace sb::anatomy {

namespace {
double at(const Params& p, ParamId id) { return static_cast<double>(p[id]); }

double dbOf(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-12)); }

double bodyTau(const Params& p, Articulation art) {
    return std::max(kBodyTauFloorSeconds,
                    perf::t60TauSeconds(at(p, ParamId::bodyDecay)) * profileFor(art).bodyDecayMult);
}

double wireTau(const Params& p, Articulation art) {
    return std::max(kWireTauFloorSeconds,
                    perf::t60TauSeconds(at(p, ParamId::wireDecay)) * profileFor(art).wireDecayMult);
}

double wireGainAt(const Params& p, double seconds, Articulation art) {
    const double duck = std::clamp(at(p, ParamId::wireDuck), 0.0, 1.0);
    const double duckTau = perf::t60TauSeconds(at(p, ParamId::wireDuckMs));
    const double t = std::max(0.0, seconds);
    const auto clap = clapOf(p);
    const double tail = std::max(0.0, t - clap.tailMs() * 0.001);
    return clap.gain(t * 1000.0) * std::exp(-tail / wireTau(p, art)) * (1.0 - duck * std::exp(-t / duckTau));
}
} // namespace

double bodyPitchHz(const Params& p, double seconds, Articulation /*art*/) {
    const double base = std::clamp(at(p, ParamId::bodyHz), 32.0, 360.0);
    const double offset = pitchOffsetSt(seconds, std::clamp(at(p, ParamId::pitchDrop), 0.0, 36.0),
                                        perf::dropPlayedSeconds(at(p, ParamId::pitchTime)),
                                        perf::dropShapeExponent(at(p, ParamId::pitchCurve)));
    return base * std::pow(2.0, offset / 12.0);
}

double bodyLevelDb(const Params& p, double seconds, Articulation art) {
    const double t = std::max(0.0, seconds);
    // The half-cosine attack, then the envelope, through the output's DC blocker at the pitch the body has then
    // (a low body loses a little as its drop falls). Its peak is at the attack's end: after it both only fall.
    const double attack = kBodyAttackSeconds;
    const double ramp = t < attack ? 0.5 - 0.5 * std::cos(hba::dsp::kPi * t / attack) : 1.0;
    const auto level = [&](double at, double r) {
        return r * std::exp(-at / bodyTau(p, art)) * dcBlockGain(bodyPitchHz(p, at, art));
    };
    return dbOf(level(t, ramp)) - dbOf(level(attack, 1.0));
}

double shellRootHz(const Params& p, Articulation art) {
    return shellRoot(std::clamp(at(p, ParamId::bodyHz), 32.0, 360.0),
                     at(p, ParamId::shellTune) + profileFor(art).shellPitchSt);
}

std::array<Mode, kModeCount> shellModes(const Params& p, double sampleRate, Articulation art) {
    const auto& geom = modalGeometry(static_cast<ShellModel>(std::clamp(p.choice(ParamId::shellModel), 0, 5)));
    const auto prof = profileFor(art);
    const double root = shellRootHz(p, art);
    const double stretch = std::clamp(at(p, ParamId::shellStretch), -0.5, 1.0);
    const double strike = std::clamp(at(p, ParamId::strikePos) + prof.strikeShift, 0.0, 1.0);
    const double baseTau = perf::t60TauSeconds(at(p, ParamId::shellDecay));
    const double damp = std::clamp(at(p, ParamId::shellDamp), 0.0, 1.0);
    const double ceiling = shellModeCeilingHz(sampleRate);

    std::array<Mode, kModeCount> modes{};
    std::array<double, kModeCount> weight{};
    double loudest = 0.0;
    for (int k = 0; k < kModeCount; ++k) {
        const auto ki = static_cast<std::size_t>(k);
        const double ratio = stretchedRatio(geom.ratios[ki], stretch);
        auto& m = modes[ki];
        m.hz = root * ratio;
        m.tauSeconds = std::max(kModeTauFloorSeconds, baseTau / modeDecayDivisor(ratio, damp));
        if (m.hz >= kShellBalanceHz || m.hz >= ceiling)
            continue; // not played
        weight[ki] = strikeModeWeight(geom.gains[ki], geom.radialOrder[ki], geom.angularOrder[ki], strike);
        loudest = std::max(loudest, weight[ki]);
    }
    for (std::size_t k = 0; k < modes.size(); ++k)
        modes[k].weightDb = weight[k] > 0.0 ? std::max(-90.0, dbOf(weight[k] / loudest)) : -90.0;
    return modes;
}

std::pair<double, double> wireBandHz(const Params& p, double sampleRate, Articulation /*art*/) {
    const auto colour = static_cast<WireColor>(std::clamp(p.choice(ParamId::wireColor), 0, 2));
    const double tone = std::clamp(at(p, ParamId::wireTone), 600.0, 14000.0);
    const double nyquist = 0.5 * sampleRate;
    const double holdHz = crushIncrement(tone, sampleRate) * sampleRate;
    // Its magnitude response; Crushed Metal holds its noise first, a sample-and-hold's sinc roll-off.
    const auto gain = [&](double hz) {
        double g = std::abs(wireResponse(hz, colour, tone, sampleRate));
        if (colour == WireColor::crushedMetal) {
            const double x = hba::dsp::kPi * hz / holdHz;
            g *= std::abs(std::sin(x) / x);
        }
        return g;
    };
    // The peak on a fine log grid, then each edge by bisection.
    constexpr int kSteps = 2000;
    const double lo = 20.0, hi = std::min(nyquist * 0.999, 30000.0);
    double peakHz = lo, peak = 0.0;
    for (int i = 0; i <= kSteps; ++i) {
        const double hz = lo * std::pow(hi / lo, static_cast<double>(i) / kSteps);
        if (const double g = gain(hz); g > peak) {
            peak = g;
            peakHz = hz;
        }
    }
    const double target = peak * std::pow(10.0, -6.0 / 20.0);
    const auto edge = [&](double inside, double outside) {
        if (gain(outside) >= target)
            return outside;
        for (int i = 0; i < 60; ++i) {
            const double mid = std::sqrt(inside * outside);
            (gain(mid) >= target ? inside : outside) = mid;
        }
        return std::sqrt(inside * outside);
    };
    return {edge(peakHz, lo), edge(peakHz, hi)};
}

double wireLevelDb(const Params& p, double seconds, Articulation art) {
    // Closed-form maximum of e^(-t/tauW) * (1 - duck * e^(-t/duckTau)) for t >= 0.
    const double duck = std::clamp(at(p, ParamId::wireDuck), 0.0, 1.0);
    const double duckTau = perf::t60TauSeconds(at(p, ParamId::wireDuckMs));
    const double tauW = wireTau(p, art);
    const double factor = duck * (1.0 + tauW / duckTau);
    const double tPeak = factor > 1.0 ? duckTau * std::log(factor) : 0.0;
    const double peak = wireGainAt(p, std::max(tPeak, 0.001 * clapOf(p).tailMs()), art);
    return dbOf(wireGainAt(p, seconds, art)) - dbOf(peak);
}

// The click as it plays at 48 kHz (its burst is 5 samples there; at other rates the same time): a burst of 1, then
// noise, under its envelope, through its filter (Click Tone's band-pass and some of the burst itself).
namespace {
constexpr double kClickRate = 48000.0;

double clickTone(const Params& p) { return std::clamp(at(p, ParamId::clickTone), 800.0, 12000.0); }

// Its excitation's energy spectrum at `hz`: the burst's (under the envelope) and the noise's, flat.
double clickExcitation(double hz) {
    const double g = std::exp(-1.0 / (kClickTauSeconds * kClickRate));
    const auto burst = static_cast<int>(std::lround(kClickBurstSeconds * kClickRate));
    const double w = hba::dsp::kTwoPi * hz / kClickRate;
    double re = 0.0, im = 0.0, gn = 1.0;
    for (int n = 0; n < burst; ++n, gn *= g) {
        re += gn * std::cos(w * n);
        im -= gn * std::sin(w * n);
    }
    // The noise from the burst's end on: its variance times the envelope's energy there.
    const double noise = kClickNoiseGain * kClickNoiseGain * kNoiseVariance * std::pow(g, 2.0 * burst) / (1.0 - g * g);
    return re * re + im * im + noise;
}
} // namespace

double clickSeconds(const Params& p, Articulation /*art*/) {
    // Its expected power per sample: the burst's response squared plus the noise's (its variance under the
    // envelope, through the filter's impulse response squared: summed recursively, as the envelope is
    // exponential). Then where that falls 60 dB under its peak. The bus's DC blocker is left out: it turns the
    // click's DC (its burst and its noise's mean) into a recovery below 30 Hz, no part of the click as heard.
    const auto c = clickCoefs(clickTone(p), kClickRate);
    const double g = std::exp(-1.0 / (kClickTauSeconds * kClickRate));
    const auto burst = static_cast<int>(std::lround(kClickBurstSeconds * kClickRate));
    const double noise = kClickNoiseGain * kClickNoiseGain * kNoiseVariance * std::pow(g, 2.0 * burst);
    hba::dsp::SvfState onBurst{}, onImpulse{};
    WireLowpass burstLowpass(kClickRate), impulseLowpass(kClickRate);
    double env = 1.0, noisePower = 0.0, peak = 0.0, previousDb = 0.0;
    const int limit = static_cast<int>(0.2 * kClickRate);
    for (int n = 0; n < limit; ++n, env *= g) {
        const double y = burstLowpass.process(clickFilterTick(onBurst, c, n < burst ? env : 0.0));
        // The impulse response, `burst` samples late: h[n - burst], what the noise's first sample reaches now.
        const double h = impulseLowpass.process(clickFilterTick(onImpulse, c, n == burst ? 1.0 : 0.0));
        noisePower = g * g * noisePower + noise * h * h;
        const double power = y * y + noisePower;
        if (power > peak) {
            peak = power;
            continue;
        }
        const double db = 10.0 * std::log10(std::max(power / peak, 1.0e-30));
        if (n > burst && db < -60.0 && noisePower >= y * y) { // the noise's smooth decay, not a burst ripple's null
            const double fraction = previousDb > -60.0 ? (-60.0 - previousDb) / (db - previousDb) : 1.0;
            return (static_cast<double>(n - 1) + fraction) / kClickRate;
        }
        previousDb = db;
    }
    return static_cast<double>(limit) / kClickRate;
}

double clickHz(const Params& p, Articulation /*art*/) {
    // The centre of its energy in log frequency (each octave's share weighed by the energy in it, as the anatomy's
    // rows hold it) over Click Tone +-1 octave (to 20 kHz). Its filter is symmetric about Click Tone in log frequency;
    // the energy an octave holds grows with its width in Hz, and the excitation tilts it (the 5-sample burst rolls off
    // above a few kHz).
    const double tone = clickTone(p);
    const double top = std::min(1.0, std::log2(20000.0 / tone)); // the audible top
    constexpr int kSteps = 240;
    double num = 0.0, den = 0.0;
    for (int i = 0; i <= kSteps; ++i) {
        const double octave = -1.0 + (top + 1.0) * static_cast<double>(i) / kSteps;
        const double hz = tone * std::pow(2.0, octave);
        const double e = std::norm(clickResponse(hz, tone, kClickRate)) * clickExcitation(hz) * hz;
        num += e * octave;
        den += e;
    }
    return tone * std::pow(2.0, num / den);
}

} // namespace sb::anatomy
