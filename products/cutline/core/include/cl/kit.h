// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Cutline's kit: eight synthesised drums, one per lane, and the bus they play through. What each voice's controls
// mean, and the formulas its sound follows (the pitch over the hit, the envelope, each engine's colour), live here
// once: the engine plays them (engine/include/cl/drum_kit.h) and the editor's hit picture draws them.
//
// Every voice has the same eleven controls; three of them (Character, Tone A and Tone B) mean what its engine says:
//   Oscillator an oscillator swept down in pitch: Wave (sine to driven square), FM (a 2:1 modulator), Click.
//   Resonator  24 modes of a struck body: Material (drumhead, shell, pipe, plate, bar, bell, morphed), Strike (centre
//              to rim), Mallet (soft felt to hard stick).
//   Noise      a band of noise over a tuned body: Color (the band, 400 Hz to 14 kHz), Body (tone against noise),
//              Snap (the noise's attack against its tail).
//   Metal      six square oscillators at the classic inharmonic ratios through a band: Color (the band, 2 to 32
//              times the pitch), Ring (how narrow the band rings), Noise.
//   Clap       bursts of band-passed noise and a tail: Spread (the bursts' spacing), Bursts (1 to 6), Width.
// Pitch is each engine's fundamental (Noise: its body; Metal: the cluster's lowest square; Clap: its band's centre).
// Decay is the time the hit falls 60 dB. Sweep moves the pitch up by that many semitones at the hit and falls back
// with the Sweep time as its time constant.
#pragma once

#include <hba/dsp/modal.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cl::kit {

inline constexpr int kVoiceCount = 8;
inline constexpr int kOutputCount = 1 + kVoiceCount;
inline constexpr std::array<std::string_view, kOutputCount> kOutputNames{
    "Main", "Kick", "Snare", "Ghost", "Clap", "Closed hat", "Open hat", "Perc A", "Perc B"};

enum class Engine : std::uint8_t { oscillator = 0, resonator = 1, noise = 2, metal = 3, clap = 4 };
inline constexpr int kEngineCount = 5;
inline constexpr std::array<std::string_view, kEngineCount> kEngineNames{"Oscillator", "Resonator", "Noise", "Metal",
                                                                         "Clap"};

// What Character, Tone A and Tone B are called on each engine.
struct EngineLabels {
    std::string_view character;
    std::string_view toneA;
    std::string_view toneB;
};
inline constexpr std::array<EngineLabels, kEngineCount> kEngineLabels{{
    {"Wave", "FM", "Click"},
    {"Material", "Strike", "Mallet"},
    {"Color", "Body", "Snap"},
    {"Color", "Ring", "Noise"},
    {"Spread", "Bursts", "Width"},
}};
constexpr const EngineLabels& labelsOf(Engine e) noexcept {
    return kEngineLabels[static_cast<std::size_t>(std::clamp(static_cast<int>(e), 0, kEngineCount - 1))];
}

// A voice's controls, in the order its parameters run.
enum class Field : std::uint8_t {
    engine,
    pitch,
    decay,
    level,
    character,
    toneA,
    toneB,
    sweep,
    sweepTime,
    pan,
    filter,
};
inline constexpr int kFieldCount = 11;

// One voice's controls as they play (real values: Hz, ms, dB, 0..1, semitones, ms, -1..1).
struct Voice {
    Engine engine = Engine::oscillator;
    double pitchHz = 55.0;
    double decayMs = 400.0;
    double levelDb = 0.0;
    double character = 0.0;
    double toneA = 0.0;
    double toneB = 0.0;
    double sweepSt = 0.0;
    double sweepMs = 20.0;
    double pan = 0.0;
    bool filter = true;
};

// A new instance's kit, lane by lane: a sub kick, a snare, a ghost, a clap, closed and open hats, a tom and a ride.
inline constexpr std::array<Voice, kVoiceCount> kDefaultKit{{
    {Engine::oscillator, 50.0, 450.0, 0.0, 0.2, 0.08, 0.35, 32.0, 12.0, 0.0, false},
    {Engine::noise, 185.0, 240.0, -2.0, 0.62, 0.45, 0.5, 9.0, 10.0, 0.0, true},
    {Engine::noise, 215.0, 120.0, -10.0, 0.66, 0.3, 0.65, 5.0, 6.0, -0.15, true},
    {Engine::clap, 1250.0, 300.0, -3.0, 0.4, 0.6, 0.5, 0.0, 10.0, 0.05, true},
    {Engine::metal, 410.0, 60.0, -8.0, 0.72, 0.35, 0.45, 0.0, 10.0, 0.2, true},
    {Engine::metal, 410.0, 450.0, -12.0, 0.7, 0.35, 0.5, 0.0, 10.0, 0.22, true},
    {Engine::resonator, 165.0, 420.0, -8.0, 0.08, 0.3, 0.45, 4.0, 25.0, -0.3, true},
    {Engine::metal, 320.0, 1600.0, -18.0, 0.85, 0.7, 0.55, 0.0, 10.0, 0.3, true},
}};

// The ranges, which the parameter table and the random kits share.
inline constexpr double kPitchMinHz = 20.0;
inline constexpr double kPitchMaxHz = 12000.0;
inline constexpr double kDecayMinMs = 10.0;
inline constexpr double kDecayMaxMs = 4000.0;
inline constexpr double kLevelMinDb = -48.0;
inline constexpr double kLevelMaxDb = 6.0;
inline constexpr double kSweepMinSt = -24.0;
inline constexpr double kSweepMaxSt = 48.0;
inline constexpr double kSweepTimeMinMs = 1.0;
inline constexpr double kSweepTimeMaxMs = 400.0;

// ln(1000): an exponential falls 60 dB over this many time constants.
inline constexpr double kLn1000 = 6.907755278982137;
inline constexpr double kAttackSeconds = 0.0005; // every hit rises over half a millisecond, so none starts on a step

// The amplitude envelope's time constant, seconds.
constexpr double decayTau(double decayMs) noexcept { return std::max(decayMs, 1.0) * 0.001 / kLn1000; }

// A hit stops once its envelope is 100 dB down (ln(1e5) time constants), after a clap's bursts.
inline constexpr double kSilent = 1.0e-5;
inline constexpr double kLnSilent = 11.512925464970229;

// How loud a velocity (0..1) plays: 0 dB at full, about -10 dB at half.
inline double velocityGain(double velocity) noexcept HBA_NONBLOCKING {
    return std::pow(std::clamp(velocity, 0.0, 1.0), 1.6);
}

// The pitch at `t` seconds into the hit: Sweep semitones above Pitch at the hit, falling back exponentially with
// the Sweep time as the time constant.
inline double pitchAt(const Voice& v, double t) noexcept HBA_NONBLOCKING {
    const double fall = std::exp(-std::max(t, 0.0) / (std::max(v.sweepMs, kSweepTimeMinMs) * 0.001));
    return v.pitchHz * std::exp2(v.sweepSt * fall / 12.0);
}

// The envelope at `t` (before level and velocity): the half-millisecond rise, then the decay.
inline double envelopeAt(const Voice& v, double t) noexcept HBA_NONBLOCKING {
    if (t < 0.0)
        return 0.0;
    const double rise = std::min(1.0, t / kAttackSeconds);
    return rise * std::exp(-t / decayTau(v.decayMs));
}

// The level a voice plays at, linear: its Level, before velocity.
inline double levelGain(const Voice& v) noexcept HBA_NONBLOCKING { return std::pow(10.0, v.levelDb / 20.0); }

// Constant-power pan: left and right gains for -1..1.
inline void panGains(double pan, double& left, double& right) noexcept HBA_NONBLOCKING {
    const double a = (std::clamp(pan, -1.0, 1.0) + 1.0) * 0.25 * 3.14159265358979323846;
    left = std::cos(a) * 1.41421356237309504880;
    right = std::sin(a) * 1.41421356237309504880;
}

// ---- Oscillator ---------------------------------------------------------------------------------------------------

// Wave: the sine driven through tanh, from pure (0) toward a square (1).
constexpr double oscillatorDrive(double wave) noexcept { return 1.0 + 11.0 * wave * wave; }
// FM: the 2:1 modulator's index at the hit, falling three times faster than the envelope.
constexpr double oscillatorFmIndex(double fm) noexcept { return 5.0 * fm * fm; }
inline constexpr double kOscillatorFmRatio = 2.0;
// Click: a burst of high-passed noise falling with a 1.5 ms time constant (26 dB down at 4.5 ms).
inline constexpr double kClickTau = 0.0015;
inline constexpr double kClickHighpassHz = 2200.0;

// ---- Resonator -------------------------------------------------------------------------------------------------

// Material morphs through these bodies, dullest to most inharmonic.
inline constexpr std::array<hba::dsp::ModalBody, 6> kMaterialOrder{
    hba::dsp::ModalBody::drumhead, hba::dsp::ModalBody::snareShell, hba::dsp::ModalBody::pipe,
    hba::dsp::ModalBody::plate,    hba::dsp::ModalBody::bar,        hba::dsp::ModalBody::bell};

struct Mode {
    double ratio = 1.0;
    double weight = 0.0;   // excitation, normalised over the modes
    double tauScale = 1.0; // the mode's time constant as a share of the envelope's
};
using Modes = std::array<Mode, hba::dsp::kModalModes>;

// The modes of the body at `material` (0..1 across kMaterialOrder, each pair's ratios and weights interpolated),
// struck at `strike` (centre 0, rim 1). Higher modes ring shorter, a membrane's much shorter and a metal's barely: a
// mode `ratio` times the fundamental lasts 1 / (1 + k (ratio - 1)) as long, k falling from 0.45 (skin) to 0.02 (bell).
constexpr double modeDamping(double material) noexcept {
    const double x = 1.0 - std::clamp(material, 0.0, 1.0);
    return 0.02 + 0.43 * x * x;
}
inline Modes resonatorModes(double material, double strike) noexcept HBA_NONBLOCKING {
    const double x = std::clamp(material, 0.0, 1.0) * static_cast<double>(kMaterialOrder.size() - 1);
    const auto lo = static_cast<std::size_t>(std::min(std::floor(x), static_cast<double>(kMaterialOrder.size() - 2)));
    const double f = x - static_cast<double>(lo);
    const auto& a = hba::dsp::modalGeometry(kMaterialOrder[lo]);
    const auto& b = hba::dsp::modalGeometry(kMaterialOrder[lo + 1]);
    const double k = modeDamping(material);
    Modes modes{};
    double sum = 0.0;
    for (std::size_t i = 0; i < modes.size(); ++i) {
        const double ratio = a.ratios[i] + (b.ratios[i] - a.ratios[i]) * f;
        const double gain = a.gains[i] + (b.gains[i] - a.gains[i]) * f;
        const double radial = a.radialOrder[i] + (b.radialOrder[i] - a.radialOrder[i]) * f;
        const int angular = f < 0.5 ? a.angularOrder[i] : b.angularOrder[i];
        const double w = hba::dsp::strikeModeWeight(gain, radial, angular, std::clamp(strike, 0.0, 1.0));
        modes[i] = {ratio, w, 1.0 / (1.0 + k * std::max(0.0, ratio - 1.0))};
        sum += w * w;
    }
    const double norm = 1.0 / std::sqrt(std::max(sum, 1.0e-9));
    for (auto& m : modes)
        m.weight *= norm;
    return modes;
}

// Mallet: the strike is a raised-cosine pulse whose length is 0.6 period of the pitch when soft (0) down to 0.03
// period when hard (1), held to 0.05..5 ms; a pulse that long passes little above twice 1 / its length, so a soft
// mallet sounds the fundamental and its nearest modes and a hard one all of them.
inline double malletSeconds(double mallet, double pitchHz) noexcept HBA_NONBLOCKING {
    const double m = std::clamp(mallet, 0.0, 1.0);
    const double periods = 0.6 - 0.57 * m * (2.0 - m);
    return std::clamp(periods / std::max(pitchHz, 1.0), 0.00005, 0.005);
}

// ---- Noise -----------------------------------------------------------------------------------------------------

// Color: the noise band's centre, 400 Hz to 14 kHz, moved by the Sweep with the pitch.
inline double noiseColorHz(double color) noexcept HBA_NONBLOCKING {
    return 400.0 * std::pow(35.0, std::clamp(color, 0.0, 1.0));
}
// The body (a sine at the pitch) decays twice as fast as the noise.
inline constexpr double kNoiseBodyDecayShare = 0.5;
// Snap: a burst of noise high-passed at 2.5 kHz, falling eight times faster than the tail (but over at least 2 ms),
// that takes over from the banded noise as Snap rises.
inline constexpr double kSnapDecayShare = 0.125;
inline constexpr double kSnapMinTau = 0.002;
inline constexpr double kSnapHighpassHz = 2500.0;

// ---- Metal -----------------------------------------------------------------------------------------------------

// The six squares' ratios to the lowest: the classic analogue cymbal's 205, 304, 370, 523, 540 and 800 Hz.
inline constexpr std::array<double, 6> kMetalRatios{1.0, 1.48270, 1.80029, 2.54603, 2.63030, 3.89674};
// Color: the band's centre, 2 to 32 times the pitch.
inline double metalColorRatio(double color) noexcept HBA_NONBLOCKING {
    return 2.0 * std::pow(16.0, std::clamp(color, 0.0, 1.0));
}
// Ring: the band's Q, broad (0.7) to ringing (14): a narrow band picks single partials of the six out, and they ring.
constexpr double metalQ(double ring) noexcept {
    const double r = std::clamp(ring, 0.0, 1.0);
    return 0.7 + 13.3 * r * r;
}

// ---- Clap ------------------------------------------------------------------------------------------------------

// Bursts: 1 to 6; Spread: 3 to 30 ms between them; each burst falls with a 2.5 ms time constant, the last into the
// tail.
inline int clapBursts(double bursts) noexcept HBA_NONBLOCKING {
    return 1 + static_cast<int>(std::lround(std::clamp(bursts, 0.0, 1.0) * 5.0));
}
constexpr double clapSpacingSeconds(double spread) noexcept {
    const double s = std::clamp(spread, 0.0, 1.0);
    return 0.003 + 0.027 * s * s;
}
inline constexpr double kClapBurstTau = 0.0025;
// When the tail starts: at the last burst.
inline double clapTailStart(const Voice& v) noexcept HBA_NONBLOCKING {
    return static_cast<double>(clapBursts(v.toneA) - 1) * clapSpacingSeconds(v.character);
}

// How long a hit sounds as set: from the strike until it stops.
inline double tailSeconds(const Voice& v) noexcept HBA_NONBLOCKING {
    return decayTau(v.decayMs) * kLnSilent + (v.engine == Engine::clap ? clapTailStart(v) : 0.0);
}

// ---- The bus ---------------------------------------------------------------------------------------------------

// The bus filter's types, by the shared filter's model names (hba/dsp/filter.h).
enum class BusFilter : std::uint8_t { lp24 = 0, lp12 = 1, hp24 = 2, hp12 = 3, bp12 = 4, comb = 5, vowel = 6 };
inline constexpr int kBusFilterCount = 7;
inline constexpr std::array<std::string_view, kBusFilterCount> kBusFilterNames{"LP 24", "LP 12", "HP 24", "HP 12",
                                                                               "BP 12", "Comb",  "Vowel"};

// Pump: the kick's hit ducks the other voices by up to Pump x 100% (at full velocity), recovering with a time constant
// of 40 to 240 ms as Pump rises.
constexpr double pumpRecoverySeconds(double pump) noexcept { return 0.040 + 0.200 * std::clamp(pump, 0.0, 1.0); }
inline double pumpGain(double pump, double sinceKick, double kickVelocity) noexcept HBA_NONBLOCKING {
    if (!(sinceKick >= 0.0))
        return 1.0;
    const double depth = std::clamp(pump, 0.0, 1.0) * velocityGain(kickVelocity);
    const double held = 0.008; // the duck is held through the kick's first 8 ms, then recovers
    const double t = std::max(0.0, sinceKick - held);
    return 1.0 - depth * std::exp(-t / pumpRecoverySeconds(pump));
}

// Glue: a bus compressor whose threshold falls from -6 to -24 dB and ratio rises from 1.5 to 4 as Glue rises, with
// half its gain reduction at full scale made up.
constexpr double glueThresholdDb(double glue) noexcept { return -6.0 - 18.0 * std::clamp(glue, 0.0, 1.0); }
constexpr double glueRatio(double glue) noexcept { return 1.5 + 2.5 * std::clamp(glue, 0.0, 1.0); }
constexpr double glueMakeupDb(double glue) noexcept {
    return -0.5 * glueThresholdDb(glue) * (1.0 - 1.0 / glueRatio(glue));
}

// Drive: tanh with a gain of 1 to 16, scaled so a hit at kDriveReference keeps its level: quieter hits come up,
// louder ones are held, and the kit plays as loud as it did with no drive.
constexpr double driveGain(double drive) noexcept {
    const double d = std::clamp(drive, 0.0, 1.0);
    return 1.0 + 15.0 * d * d;
}
inline constexpr double kDriveReference = 0.18;
// What the bus multiplies tanh(G x) by; its gain at small signals is driveMakeup x driveGain.
inline double driveMakeup(double drive) noexcept HBA_NONBLOCKING {
    const double g = driveGain(drive);
    return kDriveReference / std::tanh(g * kDriveReference);
}

} // namespace cl::kit
