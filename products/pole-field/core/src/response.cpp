// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pf/response.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace pf::response {

namespace {
constexpr double kPi = std::numbers::pi;
constexpr Complex kJ{0.0, 1.0};

// The cut-off of the DC blockers in the lattice's exit and in each shaper.
constexpr double kDcCutoffHz = 10.0;
// The pole frequencies of the rotator's two branches (hba::dsp::PhaseRotator).
constexpr std::array<double, 4> kRotatorI{5.329948, 36.696142, 125.916857, 483.671421};
constexpr std::array<double, 4> kRotatorQ{17.863367, 68.616706, 235.447093, 1621.028894};

// e^{-j w} at `hz` and `rate`: one sample's delay.
Complex zInv(double hz, double rate) noexcept { return std::polar(1.0, -2.0 * kPi * hz / rate); }

// A first-order all-pass section of the rotator, y = c x + s, s' = x - c y: (c + z^-1) / (1 + c z^-1).
Complex allpass1(double coef, Complex z1) noexcept { return (coef + z1) / (1.0 + coef * z1); }

double rotatorCoef(double poleHz, double rate) noexcept {
    const double sr = std::max(rate, 8000.0);
    const double g = std::tan(kPi * std::min(poleHz, 0.45 * sr) / sr);
    return (g - 1.0) / (g + 1.0);
}

// An SVF section's low, band and all-pass outputs from its g and k.
struct SvfOut {
    Complex low, band, high, all;
};
SvfOut svfAt(double g, double k, double w) noexcept {
    const Complex s = kJ * (w / std::max(g, 1.0e-12));
    const Complex d = s * s + k * s + 1.0;
    return {1.0 / d, s / d, s * s / d, (s * s - k * s + 1.0) / d};
}

double slopeAt(hba::dsp::ShaperModel model, double u) noexcept {
    constexpr double h = 1.0e-5;
    return (hba::dsp::evalShaper(model, u + h) - hba::dsp::evalShaper(model, u - h)) / (2.0 * h);
}
} // namespace

SectionCoefs sectionCoefs(const SectionSpec& s, double rate) noexcept HBA_NONBLOCKING {
    const double gp = hba::dsp::SvfCoefs::prewarp(static_cast<double>(s.poleHz), rate);
    const double gz = hba::dsp::SvfCoefs::prewarp(static_cast<double>(s.zeroHz), rate);
    const double kp = 1.0 / std::clamp(static_cast<double>(s.poleQ), 0.5, 45.0);
    const double kz = 1.0 / std::clamp(static_cast<double>(s.zeroQ), 0.5, 24.0);
    const double r = gz / gp;
    const double norm = 1.0 / std::max(0.25, r);
    SectionCoefs c;
    c.g = gp;
    c.k = kp;
    c.m0 = norm;
    c.m1 = norm * (r * kz - kp);
    c.m2 = norm * (r * r - 1.0);
    c.bpGain = std::sqrt(kp);
    return c;
}

namespace {
// tan(pi hz / rate): every section's S at `hz` is j times it over the section's g.
double warped(double hz, double rate) noexcept { return std::tan(kPi * std::clamp(hz, 0.0, 0.4999999 * rate) / rate); }
Complex sectionAt(const SectionCoefs& c, double w) noexcept {
    const auto o = svfAt(c.g, c.k, w);
    return c.m0 + c.m1 * o.band + c.m2 * o.low;
}
Complex sectionBandAt(const SectionCoefs& c, double w) noexcept { return c.bpGain * svfAt(c.g, c.k, w).band; }
} // namespace

Complex bilinearS(double hz, double rate, double g) noexcept { return kJ * (warped(hz, rate) / std::max(g, 1.0e-12)); }

Complex sectionResponse(const SectionCoefs& c, double hz, double rate) noexcept {
    return sectionAt(c, warped(hz, rate));
}

Complex sectionBandResponse(const SectionCoefs& c, double hz, double rate) noexcept {
    return sectionBandAt(c, warped(hz, rate));
}

DriveStage driveStage(double drive01, double asym01) noexcept HBA_NONBLOCKING {
    const double d = std::max(0.0, drive01);
    DriveStage s;
    s.gain = hba::dsp::dbToGain(d * 24.0);
    s.offset = 0.45 * asym01 * d;
    s.blend = std::min(1.0, d * 4.0);
    s.comp = 1.0 / (1.0 + 0.35 * d);
    return s;
}

int shapersInSeries(Topology topology, DrivePos pos) noexcept {
    return pos == DrivePos::inter && topology == Topology::serial ? 2 : 1;
}

double driveTransfer(FoldType type, double drive01, double asym01, double x) noexcept {
    if (drive01 <= 1.0e-5)
        return x;
    const auto s = driveStage(drive01, asym01);
    const auto model = toShaperModel(type);
    const double wet = hba::dsp::evalShaper(model, s.gain * x + s.offset) - hba::dsp::evalShaper(model, s.offset);
    return (1.0 - s.blend) * x + s.blend * s.comp * wet;
}

Complex driveResponse(FoldType type, double drive01, double asym01, double hz, double osRate) noexcept {
    const Complex z1 = zInv(hz, osRate);
    if (drive01 <= 1.0e-5)
        return z1; // bypassed: the one-sample alignment only
    const auto s = driveStage(drive01, asym01);
    // ADAA2 of a straight line u is the mean of the last three u: (1 + z^-1 + z^-2) / 3.
    const Complex mean3 = (1.0 + z1 + z1 * z1) / 3.0;
    const double slope = slopeAt(toShaperModel(type), s.offset) * s.gain;
    return (1.0 - s.blend) * z1 + s.blend * s.comp * slope * mean3 * dcBlocker(hz, kDcCutoffHz, osRate);
}

namespace {
Complex latticeResponseWithCoefs(const std::array<SectionCoefs, kNumStages>& coefs, double makeupLinear,
                                 const LatticeSetting& setting, double hz, double osRate) noexcept {
    const int n = std::clamp(setting.stages, 1, kNumStages);
    const double makeup = std::max(makeupLinear, 1.0e-5);

    const double shaper = shaperDrive(setting.drive, setting.topology, setting.drivePos);
    const Complex sat = driveResponse(setting.foldType, shaper, setting.asym, hz, osRate);
    const Complex z1 = zInv(hz, osRate);
    const double w = warped(hz, osRate);
    Complex out{};
    switch (setting.topology) {
    case Topology::serial: {
        const double scale = std::pow(makeup, 1.0 / static_cast<double>(n));
        out = 1.0;
        for (int i = 0; i < n; ++i)
            out *= scale * sectionAt(coefs[static_cast<std::size_t>(i)], w);
        break;
    }
    case Topology::hybrid: {
        int evens = 0, odds = 0;
        for (int i = 0; i < n; ++i)
            ((i & 1) == 0 ? evens : odds) += 1;
        const double evenScale = std::pow(makeup, 1.0 / static_cast<double>(std::max(evens, 1)));
        const double oddScale = std::pow(makeup, 1.0 / static_cast<double>(std::max(odds, 1)));
        Complex a = 1.0, b = 1.0;
        for (int i = 0; i < n; ++i) {
            const Complex h = sectionAt(coefs[static_cast<std::size_t>(i)], w);
            if ((i & 1) == 0)
                a *= evenScale * h;
            else
                b *= oddScale * h;
        }
        // A branch with no sections passes its input at the makeup's share of nothing: the engine's empty odd
        // branch is the input itself (scaled by makeup^(1/1) of an empty product, never reached with 2+ stages).
        out = 0.5 * (a + (odds > 0 ? b : Complex{1.0}));
        break;
    }
    case Topology::parallel: {
        const double invSqrtN = 1.0 / std::sqrt(static_cast<double>(n));
        for (int i = 0; i < n; ++i) {
            const Complex band = sectionBandAt(coefs[static_cast<std::size_t>(i)], w);
            out += ((i & 1) == 0 ? invSqrtN : -invSqrtN) * band;
        }
        out *= makeup;
        break;
    }
    }
    // The drive (one shaper, or two in a row inside the Serial cascade) and the alignment: every path is two
    // oversampled samples late (the shapers' one each, a pad for the rest).
    const int shapers = shapersInSeries(setting.topology, setting.drivePos);
    Complex aligned = sat;
    if (shapers == 2)
        aligned = sat * sat;
    else
        aligned = sat * z1;
    return out * aligned * dcBlocker(hz, kDcCutoffHz, osRate);
}
} // namespace

Complex latticeResponse(const ResolvedLattice& lattice, const LatticeSetting& setting, double hz,
                        double osRate) noexcept {
    const int n = std::clamp(setting.stages, 1, kNumStages);
    std::array<SectionCoefs, kNumStages> coefs{};
    for (int i = 0; i < n; ++i)
        coefs[static_cast<std::size_t>(i)] = sectionCoefs(lattice.stages[static_cast<std::size_t>(i)], osRate);
    return latticeResponseWithCoefs(coefs, static_cast<double>(lattice.makeupLinear), setting, hz, osRate);
}

LatticeResponse::LatticeResponse(const ResolvedLattice& lattice, double osRate) noexcept
    : makeup_(static_cast<double>(lattice.makeupLinear)), osRate_(osRate) {
    for (std::size_t i = 0; i < coefs_.size(); ++i)
        coefs_[i] = sectionCoefs(lattice.stages[i], osRate);
}

Complex LatticeResponse::at(const LatticeSetting& setting, double hz) const noexcept {
    return latticeResponseWithCoefs(coefs_, makeup_, setting, hz, osRate_);
}

Complex lr4Low(double hz, double split, double rate) noexcept { return hba::dsp::response::lr4Lp(hz, split, rate); }

Complex lr4High(double hz, double split, double rate) noexcept { return hba::dsp::response::lr4Hp(hz, split, rate); }

Complex lr4Allpass(double hz, double split, double rate) noexcept {
    return hba::dsp::response::svfAllpass(hz, split, hba::dsp::kButterworthQ, rate);
}

Complex rotatorReference(double hz, double rate) noexcept {
    const Complex z1 = zInv(hz, rate);
    Complex h = 1.0;
    for (double p : kRotatorI)
        h *= allpass1(rotatorCoef(p, rate), z1);
    return h;
}

Complex rotatorQuadrature(double hz, double rate) noexcept {
    const Complex z1 = zInv(hz, rate);
    Complex h = 1.0;
    for (double p : kRotatorQ)
        h *= allpass1(rotatorCoef(p, rate), z1);
    return h;
}

Complex rotatorResponse(double hz, double rate, double fitDegrees) noexcept {
    const double a = fitDegrees * kPi / 180.0;
    return std::cos(a) * rotatorReference(hz, rate) + std::sin(a) * rotatorQuadrature(hz, rate);
}

double subPhaseLead(double hz, double rate, double fitDegrees) noexcept {
    return std::arg(rotatorResponse(hz, rate, fitDegrees) / rotatorReference(hz, rate)) * 180.0 / kPi;
}

Complex dcBlocker(double hz, double cutoff, double rate) noexcept {
    const double r = std::exp(-2.0 * kPi * cutoff / rate);
    const Complex z1 = zInv(hz, rate);
    return (1.0 - z1) / (1.0 - r * z1);
}

Complex delay(double hz, double samples, double rate) noexcept {
    return std::polar(1.0, -2.0 * kPi * hz * samples / rate);
}

OversamplerResponse::OversamplerResponse(int factor, double sampleRate) : factor_(factor), rate_(sampleRate) {
    hba::dsp::Oversampler os;
    os.prepare(factor);
    constexpr int kLength = 1024;
    impulse_.assign(kLength, 0.0);
    std::array<float, hba::dsp::kMaxOversampling> buffer{};
    for (int n = 0; n < kLength; ++n) {
        os.up(n == 0 ? 1.0f : 0.0f, buffer.data());
        impulse_[static_cast<std::size_t>(n)] = static_cast<double>(os.down(buffer.data()));
    }
}

Complex OversamplerResponse::at(double hz) const noexcept {
    if (impulse_.empty())
        return 1.0;
    Complex sum{};
    const double w = 2.0 * kPi * hz / rate_;
    for (std::size_t n = 0; n < impulse_.size(); ++n)
        sum += impulse_[n] * std::polar(1.0, -w * static_cast<double>(n));
    return sum;
}

ResolvedLattice playedLattice(const Params& played, const ImprintData* imprint, double side) noexcept {
    const int stageCount = kStageCounts[static_cast<std::size_t>(played.choice(ParamId::stages))];
    const double stereoSt = static_cast<double>(played[ParamId::spread]) * 5.0;
    return resolveLattice(played.choice(ParamId::cube), played[ParamId::morphX], played[ParamId::morphY],
                          played[ParamId::morphZ], played[ParamId::freq], played[ParamId::res],
                          played[ParamId::transform], static_cast<float>(side * stereoSt), imprint, stageCount,
                          played.choice(ParamId::topology));
}

double poleCentreHz(const Params& played, const ImprintData* imprint) noexcept {
    const auto lattice = playedLattice(played, imprint, -1.0);
    const int n = kStageCounts[static_cast<std::size_t>(played.choice(ParamId::stages))];
    double logSum = 0.0;
    for (int i = 0; i < n; ++i)
        logSum += std::log(static_cast<double>(lattice.stages[static_cast<std::size_t>(i)].poleHz));
    return std::exp(logSum / static_cast<double>(n));
}

double freqForPoleCentre(const Params& played, const ImprintData* imprint, double hz) noexcept {
    Params at = played;
    const auto centreAt = [&](double freq) {
        at[ParamId::freq] = static_cast<float>(freq);
        return poleCentreHz(at, imprint);
    };
    // The centre never falls as Freq rises and stops only where every pole has met a bound, so bisection finds it;
    // out of reach, Freq stops where the poles do, not at the end of its range.
    double lo = -static_cast<double>(kFreqPlayedLimit), hi = static_cast<double>(kFreqPlayedLimit);
    const double bottom = centreAt(lo);
    if (hz <= bottom) {
        for (int i = 0; i < 32; ++i) {
            const double mid = 0.5 * (lo + hi);
            (centreAt(mid) <= bottom ? lo : hi) = mid;
        }
        return lo;
    }
    const double target = std::min(hz, centreAt(hi));
    for (int i = 0; i < 32; ++i) {
        const double mid = 0.5 * (lo + hi);
        (centreAt(mid) < target ? lo : hi) = mid;
    }
    return hi;
}

EffectResponse::EffectResponse(const Params& played, const ImprintData* imprint, double sampleRate, int osFactor,
                               const OversamplerResponse* oversampler)
    : left_(playedLattice(played, imprint, -1.0)), right_(playedLattice(played, imprint, 1.0)),
      oversampler_(oversampler) {
    rate_ = std::max(sampleRate, 22050.0);
    osRate_ = rate_ * static_cast<double>(osFactor == 2 || osFactor == 8 ? osFactor : 4);
    setting_.topology = static_cast<Topology>(played.choice(ParamId::topology));
    setting_.drivePos = static_cast<DrivePos>(played.choice(ParamId::drivePos));
    setting_.foldType = static_cast<FoldType>(played.choice(ParamId::foldType));
    setting_.stages = kStageCounts[static_cast<std::size_t>(played.choice(ParamId::stages))];
    setting_.drive = std::clamp(static_cast<double>(played[ParamId::drive]), 0.0, 1.0);
    setting_.asym = std::clamp(static_cast<double>(played[ParamId::asym]), 0.0, 1.0);
    routing_ = static_cast<StereoMode>(played.choice(ParamId::stereoMode));
    inGain_ = hba::dsp::dbToGain(static_cast<double>(played[ParamId::inputGain]));
    outGain_ = hba::dsp::dbToGain(static_cast<double>(played[ParamId::outputGain]));
    mix_ = std::clamp(static_cast<double>(played[ParamId::mix]), 0.0, 1.0);
    split_ = std::clamp(static_cast<double>(played[ParamId::subSplit]), 40.0, 250.0);
    fit_ = static_cast<double>(played[ParamId::fit]);
    subLock_ = played.on(ParamId::subLock);
    for (int i = 0; i < setting_.stages; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        coefsL_[idx] = sectionCoefs(left_.stages[idx], osRate_);
        coefsR_[idx] = sectionCoefs(right_.stages[idx], osRate_);
    }
}

Stereo EffectResponse::latticeAt(double hz) const noexcept {
    const Complex os = oversampler_ != nullptr ? oversampler_->at(hz) : Complex{1.0};
    return {os * latticeResponseWithCoefs(coefsL_, static_cast<double>(left_.makeupLinear), setting_, hz, osRate_),
            os * latticeResponseWithCoefs(coefsR_, static_cast<double>(right_.makeupLinear), setting_, hz, osRate_)};
}

Stereo EffectResponse::at(double hz) const noexcept {
    return atWith(hz, oversampler_ != nullptr ? oversampler_->at(hz) : Complex{1.0});
}

Stereo EffectResponse::atWith(double hz, Complex os, Complex* latticeLeftOut) const noexcept {
    const Complex align = delay(hz, 2.0, osRate_); // the dry and the sub wait the lattice's two samples
    // The lattice in each channel for a mono input (Mid: both channels share the left lattice on the mid; Side: the
    // side of a mono input is silent and the mid passes, delayed).
    Complex wetL{}, wetR{};
    const Complex latL =
        latticeResponseWithCoefs(coefsL_, static_cast<double>(left_.makeupLinear), setting_, hz, osRate_);
    if (latticeLeftOut != nullptr)
        *latticeLeftOut = os * latL;
    switch (routing_) {
    case StereoMode::stereo:
        wetL = latL;
        wetR = latticeResponseWithCoefs(coefsR_, static_cast<double>(right_.makeupLinear), setting_, hz, osRate_);
        break;
    case StereoMode::mid:
        wetL = wetR = latL;
        break;
    case StereoMode::side:
        wetL = wetR = align;
        break;
    }
    wetL *= os;
    wetR *= os;
    Complex outL{}, outR{}, dry = os * align;
    if (subLock_) {
        // The lattice hears the input above the split; after it the mid passes whole and the side is high-passed
        // again, both through the rotator's reference; the mono sub below the split is turned by Fit.
        const Complex high = lr4High(hz, split_, rate_);
        const Complex mid = 0.5 * (wetL + wetR) * high;
        const Complex side = 0.5 * (wetL - wetR) * high * lr4High(hz, split_, rate_);
        const Complex ref = rotatorReference(hz, rate_);
        const Complex sub = lr4Low(hz, split_, rate_) * rotatorResponse(hz, rate_, fit_) * os * align;
        outL = ref * (mid + side) + sub;
        outR = ref * (mid - side) + sub;
        dry *= lr4Allpass(hz, split_, rate_) * ref;
    } else {
        outL = wetL;
        outR = wetR;
    }
    const double wetGain = mix_ * outGain_ * inGain_;
    return {wetGain * outL + (1.0 - mix_) * dry, wetGain * outR + (1.0 - mix_) * dry};
}

ZPlanePoint zPoint(const SectionSpec& s, double sampleRate) noexcept {
    const double fs = std::max(sampleRate, 22050.0);
    const auto root = [&](double hz, double q) -> std::pair<float, float> {
        const double g = std::tan(kPi * std::clamp(hz, 20.0, 0.47 * fs) / fs);
        const double k = 1.0 / std::clamp(q, 0.5, 45.0);
        const double disc = std::max(0.0, 1.0 - 0.25 * k * k);
        const Complex sc(-0.5 * g * k, g * std::sqrt(disc));
        const Complex z = (1.0 + sc) / (1.0 - sc);
        return {static_cast<float>(std::clamp(std::abs(z), 0.0, 0.9995)),
                static_cast<float>(std::clamp(std::abs(std::arg(z)), 0.0, kPi))};
    };
    const auto [pr, pt] = root(static_cast<double>(s.poleHz), static_cast<double>(s.poleQ));
    const auto [zr, zt] = root(static_cast<double>(s.zeroHz), static_cast<double>(s.zeroQ));
    return {pr, pt, zr, zt};
}

} // namespace pf::response
