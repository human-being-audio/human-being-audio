// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What Pole Field does to a signal, as formulas: the pole-zero sections the engine runs (their coefficients come
// from here), the drive's transfer and its small-signal gain, the sub lock's crossover and its Fit rotation, the
// oversampler's round trip, and the whole effect's response at any frequency. The engine renders with the
// coefficients and constants defined here and the editor draws from the same functions, so a picture is the sound;
// tests/engine/TruthTests.cpp holds each one to the engine's own classes, measured with sines (hba/dsp/probe.h).
//
// Every response here is small-signal: the sections' resonance damping (pole_zero.h), the soft guards and the drive
// are linear at low level and are drawn there; at playing level the drive saturates and very high resonance is
// damped, which a static curve cannot show.
#pragma once

#include "pf/cubes.h"
#include "pf/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/nonblocking.h>

#include <array>
#include <complex>
#include <vector>

namespace pf {

inline hba::dsp::ShaperModel toShaperModel(FoldType type) noexcept HBA_NONBLOCKING {
    switch (type) {
    case FoldType::tube:
        return hba::dsp::ShaperModel::tube;
    case FoldType::clip:
        return hba::dsp::ShaperModel::clip;
    case FoldType::fold:
        return hba::dsp::ShaperModel::fold;
    case FoldType::buchla:
        return hba::dsp::ShaperModel::buchla;
    case FoldType::sine:
        return hba::dsp::ShaperModel::sine;
    case FoldType::parabolic:
        return hba::dsp::ShaperModel::parabolic;
    case FoldType::asymSoft:
        return hba::dsp::ShaperModel::asymSoft;
    case FoldType::asymTube:
        return hba::dsp::ShaperModel::asymTube;
    case FoldType::wrap:
        return hba::dsp::ShaperModel::wrap;
    case FoldType::rectifier:
        return hba::dsp::ShaperModel::rectifier;
    case FoldType::bounce:
        return hba::dsp::ShaperModel::bounce;
    }
    return hba::dsp::ShaperModel::tube;
}

} // namespace pf

namespace pf::response {

using Complex = std::complex<double>;

// A section is a TPT state-variable filter (its band output v1 and low output v2, at the frequency of the section's
// poles) mixed into y = m0 x + m1 v1 + m2 v2, which places its zeros: H = norm (S^2 + r kz S + r^2) / (S^2 + kp S +
// 1), S the bilinear frequency over the pole's pre-warped g, r = gz / gp. In the Parallel topology each section
// plays its band output instead, bpGain v1.
struct SectionCoefs {
    double g = 0.1;  // tan(pi poleHz / rate)
    double k = 0.25; // 1 / poleQ (held to 0.5..45)
    double m0 = 1.0; // the input
    double m1 = 0.0; // the band output
    double m2 = 0.0; // the low output
    double bpGain = 1.0;
};
SectionCoefs sectionCoefs(const SectionSpec& s, double rate) noexcept HBA_NONBLOCKING;

// The bilinear frequency variable a TPT filter with pre-warped `g` reads `hz` at: S = j tan(pi hz / rate) / g.
Complex bilinearS(double hz, double rate, double g) noexcept;
// A section's output over its input at `hz` (serial and hybrid: the dipole; parallel: the band).
Complex sectionResponse(const SectionCoefs& c, double hz, double rate) noexcept;
Complex sectionBandResponse(const SectionCoefs& c, double hz, double rate) noexcept;

// What the shaper (engine/src/fold.h) makes of drive and asym: its input gain (0..24 dB), the offset that makes it
// asymmetric, how much of it is in the mix (all of it from 25% drive) and the level it gives back.
struct DriveStage {
    double gain = 1.0;
    double offset = 0.0;
    double blend = 0.0;
    double comp = 1.0;
};
DriveStage driveStage(double drive01, double asym01) noexcept HBA_NONBLOCKING;
// The drive each shaper plays at for Drive at `drive01`: inside the cascade (Between) a little less, by topology.
// Inline: the lattice asks for it every oversampled sample.
inline double shaperDrive(double drive01, Topology topology, DrivePos pos) noexcept HBA_NONBLOCKING {
    if (pos != DrivePos::inter)
        return drive01;
    switch (topology) {
    case Topology::serial:
        return drive01 * 0.78;
    case Topology::hybrid:
        return drive01 * 0.80;
    case Topology::parallel:
        return drive01 * 0.85;
    }
    return drive01;
}
// How many shapers a signal passes through in a row (Between in the Serial cascade: two; otherwise one).
int shapersInSeries(Topology topology, DrivePos pos) noexcept;
// The shaper's static transfer: what a slow input `x` comes out as, before its DC blocker (the offset's DC removed
// at rest: the curve passes through 0).
double driveTransfer(FoldType type, double drive01, double asym01, double x) noexcept;
// Its small-signal response at `hz` at the rate it runs: the dry part one sample late, the shaped part through
// ADAA2's three-sample mean (the antiderivative method's linear response), its slope at the offset and its DC
// blocker.
Complex driveResponse(FoldType type, double drive01, double asym01, double hz, double osRate) noexcept;

// The seven sections as the engine runs them at `osRate` for `stages` sections in `topology` (the makeup spread
// over them as the engine spreads it), the drive at its position, the exit DC blocker and the two-sample alignment
// every topology keeps. Small-signal; FM left out (it moves the poles at audio rate).
struct LatticeSetting {
    Topology topology = Topology::serial;
    DrivePos drivePos = DrivePos::inter;
    FoldType foldType = FoldType::tube;
    int stages = kNumStages;
    double drive = 0.0;
    double asym = 0.0;
};
Complex latticeResponse(const ResolvedLattice& lattice, const LatticeSetting& setting, double hz,
                        double osRate) noexcept;
// The same for one lattice read at many frequencies and settings: its sections' coefficients worked out once.
class LatticeResponse {
  public:
    LatticeResponse(const ResolvedLattice& lattice, double osRate) noexcept;
    Complex at(const LatticeSetting& setting, double hz) const noexcept;

  private:
    std::array<SectionCoefs, kNumStages> coefs_{};
    double makeup_ = 1.0;
    double osRate_ = 192000.0;
};

// The LR4 split at `split` Hz (two Butterworth sections each way), the all-pass the pair sums to (one section),
// and the Hilbert rotator that turns the sub by Fit: its reference branch (what the body passes through) and the
// rotated branch (cos Fit through the reference plus sin Fit through the quadrature branch).
Complex lr4Low(double hz, double split, double rate) noexcept;
Complex lr4High(double hz, double split, double rate) noexcept;
Complex lr4Allpass(double hz, double split, double rate) noexcept;
Complex rotatorReference(double hz, double rate) noexcept;
Complex rotatorQuadrature(double hz, double rate) noexcept;
Complex rotatorResponse(double hz, double rate, double fitDegrees) noexcept;
// The sub's phase against the body below the split, in degrees: what Fit turns (+Fit, within the rotator's 0.15 deg
// from 20 to 400 Hz).
double subPhaseLead(double hz, double rate, double fitDegrees) noexcept;

Complex dcBlocker(double hz, double cutoff, double rate) noexcept;
Complex delay(double hz, double samples, double rate) noexcept;

// The HIIR up and down round trip at `factor`, measured from hba::dsp::Oversampler itself (an impulse through
// it) and read at any frequency: its passband ripple and its phase are part of what plays.
class OversamplerResponse {
  public:
    OversamplerResponse() = default;
    OversamplerResponse(int factor, double sampleRate);
    int factor() const noexcept { return factor_; }
    double sampleRate() const noexcept { return rate_; }
    Complex at(double hz) const noexcept;

  private:
    int factor_ = 0;
    double rate_ = 48000.0;
    std::vector<double> impulse_;
};

// Pole Field as it plays `played` (every parameter as the routes move it) at `sampleRate` and `osFactor`, for a
// mono input (the same signal on both channels): what comes out of each channel, the input gain, the sub lock, the
// routing, the mix and the output gain included, the limiter's look-ahead left out (the host compensates the
// latency the plug-in reports). Built once per picture; at() reads it at any frequency.
struct Stereo {
    Complex left{};
    Complex right{};
};
class EffectResponse {
  public:
    EffectResponse(const Params& played, const ImprintData* imprint, double sampleRate, int osFactor,
                   const OversamplerResponse* oversampler = nullptr);
    Stereo at(double hz) const noexcept;
    // The same with the oversampler's round trip at `hz` already worked out (a picture reads it once per grid).
    // When `latticeLeftOut` is non-null, stores the oversampled left-channel lattice response there to avoid a second
    // pass.
    Stereo atWith(double hz, Complex oversampler, Complex* latticeLeftOut = nullptr) const noexcept;
    // The filterbank alone in each channel (the lattice, oversampled, no sub lock or mix): what the poles do.
    Stereo latticeAt(double hz) const noexcept;
    const ResolvedLattice& left() const noexcept { return left_; }
    const ResolvedLattice& right() const noexcept { return right_; }
    double sampleRate() const noexcept { return rate_; }
    double osRate() const noexcept { return osRate_; }

  private:
    ResolvedLattice left_{}, right_{};
    std::array<SectionCoefs, kNumStages> coefsL_{}, coefsR_{};
    LatticeSetting setting_{};
    StereoMode routing_ = StereoMode::stereo;
    const OversamplerResponse* oversampler_ = nullptr;
    double rate_ = 48000.0, osRate_ = 192000.0;
    double inGain_ = 1.0, outGain_ = 1.0, mix_ = 1.0, split_ = 110.0, fit_ = 0.0;
    bool subLock_ = true;
};

// The lattice the engine resolves from `played` for one channel (`side` -1 left, +1 right: Spread's offset).
ResolvedLattice playedLattice(const Params& played, const ImprintData* imprint, double side) noexcept;

// Where Freq's handles sit: the centre of the poles as they play in the left channel (the geometric mean of the
// active sections' pole frequencies). Freq moves every pole by the same interval, so the centre moves with it
// semitone for semitone (less only where poles meet their 30 Hz..18.5 kHz bounds) and never back, as a morph moves
// it a little at a time; the response's highest point instead leaps from one resonance to another.
double poleCentreHz(const Params& played, const ImprintData* imprint) noexcept;
// The Freq (within +-kFreqPlayedLimit) that puts that centre at `hz`, everything else in `played` held: a handle
// dragged to a frequency lands there, or as near as the poles can go.
double freqForPoleCentre(const Params& played, const ImprintData* imprint, double hz) noexcept;

// Where a section's poles and zeros sit on the z-plane at the host's rate: the section's analogue poles (its
// pole frequency and Q) and zeros mapped by the bilinear transform pre-warped at their own frequencies, so each
// sits at the angle of its frequency (2 pi f / fs) with the radius its bandwidth gives it. The engine runs the
// sections at the oversampled rate; this is where the same resonances sit at the rate you hear.
ZPlanePoint zPoint(const SectionSpec& s, double sampleRate) noexcept;

} // namespace pf::response
