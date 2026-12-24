// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the colour engines do, as formulas the engine runs and the editor draws (one table, two readers): the
// Lattice's modes (where each partial sits, how loud, how long it rings, where it pans) and their response; the
// Comb's loop (its tuned delay, feedback for an exact decay, damping) and its response; the Vocoder's bands; the
// vowel's formants; the sub crossover; the Bark bands the tame reports in and its focus; the spectrum analyser's
// columns.
#pragma once

#include "pv/chords.h"
#include "pv/params.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/loop_math.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>

namespace pv {

inline constexpr int kMaxPartials = 16;
inline constexpr int kMaxModes = kMaxVoices * kMaxPartials;
// The Lattice plays no mode at or above this share of the sample rate.
inline constexpr double kModeTopRatio = 0.45;
// Damp shortens each partial's ring by 2^-damp per octave above this.
inline constexpr double kDampRefHz = 200.0;
// What Freeze holds a resonance at: a minute to -60 dB.
inline constexpr double kFreezeT60Seconds = 60.0;
// The Lattice and Comb are excited by this share of the body (the level matcher evens out the rest).
inline constexpr double kExcite = 0.5;

// Partial n (1-based) of a series, as a ratio to the chord note, bent by `stretch` (-1..1): r^(1 + stretch/2).
// Harmonic 1, 2, 3...; Odd 1, 3, 5...; Bell a church bell's hum, prime, tierce, quint, nominal and up; Bar a free
// bar's modes (1, 2.756, 5.404, 8.933, then ((2n + 1) / 3)^2).
double partialRatio(Series series, int n, double stretch) noexcept HBA_NONBLOCKING;
// A partial's level relative to the fundamental at `tiltDbPerOct` dB per octave of its ratio.
inline double partialGain(double ratio, double tiltDbPerOct) noexcept HBA_NONBLOCKING {
    return std::pow(10.0, tiltDbPerOct * std::log2(std::max(ratio, 1.0e-3)) / 20.0);
}
// How much of partial n plays for a Partials of `partials` (1..16): whole up to floor(partials), the next faded in
// by the fraction.
inline double partialFade(int n, double partials) noexcept HBA_NONBLOCKING {
    return std::clamp(partials - static_cast<double>(n - 1), 0.0, 1.0);
}
// The time to -60 dB of a mode at `hz`: Decay, shortened by 2^-damp each octave above kDampRefHz.
inline double dampOctaves(double hz) noexcept HBA_NONBLOCKING {
    return std::log2(std::max(hz, kDampRefHz) / kDampRefHz);
}
inline double modeT60Seconds(double hz, double decayMs, double damp) noexcept HBA_NONBLOCKING {
    return std::max(1.0e-3, decayMs * 0.001 * std::exp2(-damp * dampOctaves(hz)));
}
// The same for a bin whose dampOctaves are known, in a loop that vectorises.
inline double binT60Seconds(double octaves, double decayMs, double damp) noexcept HBA_NONBLOCKING {
    return std::max(1.0e-3, decayMs * 0.001 * hba::dsp::loop::exp2(-damp * octaves));
}
// The TPT state-variable filter's damping k (= 1/Q) that makes its digital poles decay 60 dB in `t60` seconds at
// pre-warped `g = tan(pi hz / fs)`: pole radius r = sqrt((1 + g^2 - g k) / (1 + g^2 + g k)) with r^(fs t60) = 1e-3.
inline double svfKForT60WithG(double g, double t60, double sampleRate) noexcept HBA_NONBLOCKING {
    const double rho = std::pow(10.0, -6.0 / (sampleRate * std::max(t60, 1.0e-4)));
    return std::clamp((1.0 + g * g) * (1.0 - rho) / (g * (1.0 + rho)), 1.0e-7, 2.0);
}
inline double svfKForT60(double hz, double t60, double sampleRate) noexcept HBA_NONBLOCKING {
    const double g = std::tan(hba::dsp::kPi * std::clamp(hz, 1.0, 0.49 * sampleRate) / sampleRate);
    return svfKForT60WithG(g, t60, sampleRate);
}
// A mode's -3 dB bandwidth for its T60 (Hz): a ring that lasts longer is narrower, ln(1000) / (pi T60).
inline double modeBandwidthHz(double t60) noexcept HBA_NONBLOCKING {
    return 6.907755278982137 / (hba::dsp::kPi * std::max(t60, 1.0e-4));
}
// Each mode's level is raised by sqrt(kModeRefBandwidthHz / bandwidth), so a narrow mode gives back about as much of
// a broad sound as a wide one: Decay changes the ring, not the loudness, and the level matcher has little left to do.
// (Freeze keeps the level of the decay it froze.)
inline constexpr double kModeRefBandwidthHz = 4000.0;
inline double modeLoudness(double t60) noexcept HBA_NONBLOCKING {
    return std::sqrt(kModeRefBandwidthHz / modeBandwidthHz(t60));
}

// Constant-power pan for `pan` -1 (left) .. 1 (right).
struct PanGains {
    double left = 0.70710678118654752;
    double right = 0.70710678118654752;
};
inline PanGains panGains(double pan) noexcept HBA_NONBLOCKING {
    const double a = (std::clamp(pan, -1.0, 1.0) + 1.0) * 0.78539816339744831;
    return {std::cos(a), std::sin(a)};
}
// Each partial's own spin: a rate 0.5..1.5 of Spin Rate (golden-ratio steps, so no two turn together) and a start
// angle.
inline double spinRatio(int index) noexcept HBA_NONBLOCKING {
    const double golden = 0.6180339887498949 * static_cast<double>(index + 1);
    return 0.5 + (golden - std::floor(golden));
}
inline double spinStart(int index) noexcept HBA_NONBLOCKING {
    const double x = 0.7548776662466927 * static_cast<double>(index + 1);
    return 6.283185307179586 * (x - std::floor(x));
}
// Where partial n of a voice sits before Spin: the voice's side and the partials alternately to either side of
// it (odd ones one way, even the other, flipped on alternate voices), spread by Width (0.5 as voiced, 1 twice as
// wide, 0 mono).
inline double partialSide(const Voice& voice, int voiceIndex, int n, double width) noexcept HBA_NONBLOCKING {
    const double flip = (voiceIndex % 2 == 0) ? 1.0 : -1.0;
    const double partial = n == 1 ? 0.0 : ((n % 2 == 0) ? 1.0 : -1.0) * flip;
    return std::clamp(2.0 * width * (0.55 * static_cast<double>(voice.side) + 0.45 * partial), -1.0, 1.0);
}
// The pan a partial plays at: its side plus Spin's turn (`spinCycles`: Spin Rate integrated over time).
inline double spunPan(double side, int index, double spin, double spinCycles) noexcept HBA_NONBLOCKING {
    if (spin <= 0.0)
        return side;
    return std::clamp(side + spin * std::sin(6.283185307179586 * spinRatio(index) * spinCycles + spinStart(index)),
                      -1.0, 1.0);
}

// One mode of the Lattice: a TPT band-pass (unity peak at `hz`) whose ring is exact, weighted into each side.
struct Mode {
    double hz = 0.0;
    double g = 0.0;    // tan(pi hz / fs)
    double k = 1.0;    // the damping for the mode's T60 (a minute when frozen)
    double kOut = 1.0; // its output's scale: the damping of its ring unfrozen, so Freeze holds the level it rings at
    double gainL = 0.0;
    double gainR = 0.0;
    int voice = 0;
    int partial = 1;
};
struct ModeTable {
    std::array<Mode, kMaxModes> mode{};
    int count = 0;
};
// The settings the Lattice's modes come from (as played: routes applied).
struct LatticeShape {
    Series series = Series::harmonic;
    double partials = 10.0;
    double stretch = 0.0;
    double tiltDb = -3.0;
    double decayMs = 1200.0;
    double damp = 0.35;
    double width = 0.5;
    double spin = 0.0;
    double spinCycles = 0.0;
    bool frozen = false;
};
LatticeShape latticeShape(const Params& played, double spinCycles) noexcept HBA_NONBLOCKING;
// Every mode of every voice, voice by voice: each voice's partials up to Partials (and below kModeTopRatio of the
// rate), weighted 1/sqrt(voices), tilted, faded, panned and decaying as above.
void buildModes(const Voices& voices, const LatticeShape& shape, double sampleRate,
                ModeTable& out) noexcept HBA_NONBLOCKING;
// The response of one mode at `hz`: k s / (s^2 + k s + 1) at s = j tan(pi hz / fs) / g, which is what its TPT
// filter plays.
std::complex<double> modeResponse(const Mode& mode, double hz, double sampleRate) noexcept;
// The whole bank's response to its excitation at `hz`, each side (excitation share included).
void latticeResponse(const ModeTable& modes, double hz, double sampleRate, std::complex<double>& left,
                     std::complex<double>& right) noexcept;

// One comb voice's loop: a fractional delay (linear interpolation), a one-pole low-pass for the damping and a
// Butterworth high-pass, fed back through a soft clip (linear below its knee). The delay is tuned so the whole loop's
// phase at the note is one period (the note is in tune); the feedback makes the note ring exactly its T60 over the
// loop's round trip. The high-pass puts the loop's gain peak on the note: anywhere else the feedback that holds the
// note would carry a gain past the note's, and a harmonic of a low note, or a mode under a damped one, would outring
// it or never die.
struct CombLoop {
    double delay = 240.0; // samples
    double feedback = 0.9;
    double lpCoef = 0.5; // the one-pole's y += c (x - y)
    hba::dsp::BiquadCoefs highPass{};
    double highPassHz = 25.0;
    double gainAtNote = 1.0;  // the filters' and delay's gain at the note, |A|
    double roundTrip = 240.0; // samples: the loop's group delay at the note
    double t60 = 1.0;
    // What the tuning was made for (combTuning's arguments).
    double noteHz = 0.0;
    double damp = -1.0;
    double sampleRate = 0.0;
};
// The high-pass never sits below this share of the note: lower, the loop's modes under the note (which are the
// high-pass's own ring) would ring far longer than it, for a peak above the note's by under 1e-4.
inline constexpr double kCombHighPassFloor = 1.0 / 8.0;
// How far past the note's T60 the loop's slowest mode can ring: a mode under the lowest note (24 Hz, its high-pass
// at 3 Hz) at a short Decay.
inline constexpr double kCombUnderNoteSeconds = 0.6;
// The damping's cutoff for Damp: 18 kHz at 0, down six octaves at 1 (held below 0.45 fs).
inline double combDampHz(double damp, double sampleRate) noexcept HBA_NONBLOCKING {
    return std::min(18000.0 * std::exp2(-6.0 * std::clamp(damp, 0.0, 1.0)), 0.45 * sampleRate);
}
// The loop's filters and delay at `hz` (z = e^(j 2 pi hz / fs)): what the feedback multiplies.
std::complex<double> combLoopFilter(const CombLoop& loop, double hz, double sampleRate) noexcept;
// The loop for a note and Damp, its feedback aside: the tuned delay and the filters.
CombLoop combTuning(double noteHz, double damp, double sampleRate) noexcept HBA_NONBLOCKING;
// The feedback that makes `loop`'s note ring `t60` seconds to -60 dB.
void setCombDecay(CombLoop& loop, double t60) noexcept HBA_NONBLOCKING;
CombLoop combLoop(double noteHz, double t60, double damp, double sampleRate) noexcept HBA_NONBLOCKING;
// How long the loop rings at `hz`, to -60 dB: its gain there over the round trip there (its group delay).
double combRingSeconds(const CombLoop& loop, double hz, double sampleRate) noexcept;
// A comb voice's response from its excitation to its output: A / (1 - fb A).
std::complex<double> combResponse(const CombLoop& loop, double hz, double sampleRate) noexcept;
// A comb voice's level for its loop gain at the note (rho = feedback x |A|): 5 sqrt(1 - rho^2), so a longer ring
// (which gathers more power) is not louder for it, as the Lattice's modes.
inline double combLoudness(double loopGain) noexcept HBA_NONBLOCKING {
    return 5.0 * std::sqrt(std::max(1.0e-6, 1.0 - loopGain * loopGain));
}
// The Comb's voices as the engine plays them: their loops and their gains into each side.
struct CombVoiceShape {
    CombLoop loop;
    double gainL = 0.0;
    double gainR = 0.0;
};
struct CombTable {
    std::array<CombVoiceShape, kMaxVoices> voice{};
    int count = 0;
};
void buildCombs(const Voices& voices, const LatticeShape& shape, double sampleRate,
                CombTable& out) noexcept HBA_NONBLOCKING;
// The Comb's response to a mono excitation at `hz`, each side (before the output's soft guard, which is linear
// below 0.95).
void combBankResponse(const CombTable& table, double hz, double sampleRate, std::complex<double>& left,
                      std::complex<double>& right) noexcept;
// The drive inside the loop: the soft clip's input gain (1 at Drive 0: linear up to the knee).
inline double combDriveGain(double drive) noexcept HBA_NONBLOCKING { return 1.0 + 9.0 * std::clamp(drive, 0.0, 1.0); }
// The loop's soft clip (hba/dsp/limiter.h softClip): linear below the knee, bounded; Drive scales its input up and
// its output back down, so its slope never passes 1 and the loop stays stable.
inline constexpr double kCombClipKnee = 1.2;
inline constexpr double kCombClipBound = 2.2;

inline constexpr double kVocoderLowHz = 80.0;
inline constexpr double kVocoderHighHz = 16000.0;
inline constexpr int kMaxVocoderBands = 40;
// Band b's centre: `count` bands log-spaced from 80 Hz to 16 kHz (or 0.45 fs).
double vocoderBandHz(int band, int count, double sampleRate) noexcept HBA_NONBLOCKING;
// How much of `hz` belongs to band b: triangles on a log axis between neighbouring centres (they sum to 1; the
// first band takes everything below it, the last everything above).
double vocoderBandWeight(int band, int count, double hz, double sampleRate) noexcept HBA_NONBLOCKING;
// The most a band lifts the carrier toward the input's envelope (and the least it lets through).
inline constexpr double kVocoderMaxGainDb = 30.0;

// The spectral engines' window lasts about 21 ms at any rate, so a bin is as wide in Hz and a hop as long in time
// everywhere: 1024 points up to 48 kHz, 2048 at 88.2 and 96 kHz, 4096 at 176.4 and 192 kHz.
inline constexpr int kMinSpectralFft = 1024;
inline constexpr int kMaxSpectralFft = 8192;
inline int spectralFftSize(double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 768000.0) : 48000.0;
    const int steps = static_cast<int>(std::lround(std::log2(sr / 48000.0)));
    return std::clamp(kMinSpectralFft << std::max(steps, 0), kMinSpectralFft, kMaxSpectralFft);
}

// What a steady sine at `fractionalBin` puts into bin `bin` of an N-point periodic-Hann-windowed FFT, relative to its
// peak (the window's transform W(bin - fractionalBin) / W(0), the frame starting at the window's first sample). The
// Freeze engine writes each chord partial into the frame through this, so it sounds at the partial's exact
// frequency (not at a bin's centre). Real arithmetic, for the audio thread; exact but for sin(pi d / N) read as
// pi d / N (a relative error below 5e-5 within six bins).
void hannBinKernel(double bin, double fractionalBin, int fftSize, double& re, double& im) noexcept HBA_NONBLOCKING;

struct Formant {
    double hz = 700.0;
    double q = 6.0;
    double gain = 1.0;
};
using Formants = std::array<Formant, 3>;
// The three formants of `vowel` (0 A, 1 E, 2 I, 3 O, 4 U; between them, log-interpolated) moved by `sizeSt`.
Formants vowelFormants(double vowel, double sizeSt, double sampleRate) noexcept HBA_NONBLOCKING;
// Their parallel TPT band-passes' response (unity peak each, times its gain), the filter Talk blends in.
std::complex<double> formantResponse(const Formants& formants, double hz, double sampleRate) noexcept;
// "A", "A-E 40%" (40% of the way from A to E).
std::string vowelName(double vowel);

// The LR4 split's two bands at `hz` for a crossover at `cutoff` (two Butterworth TPT sections each, read at the
// bilinear ratio): what goes to the sub and what goes on to the shield and the colour. They sum to an all-pass.
std::complex<double> crossoverLow(double hz, double cutoff, double sampleRate) noexcept;
std::complex<double> crossoverHigh(double hz, double cutoff, double sampleRate) noexcept;

inline constexpr int kBarkBands = 24;
// Zwicker's critical bands: band b runs from kBarkEdges[b] to kBarkEdges[b + 1] Hz.
inline constexpr std::array<double, kBarkBands + 1> kBarkEdges{
    0.0,    100.0,  200.0,  300.0,  400.0,  510.0,  630.0,  770.0,  920.0,  1080.0, 1270.0,  1480.0, 1720.0,
    2000.0, 2320.0, 2700.0, 3150.0, 3700.0, 4400.0, 5300.0, 6400.0, 7700.0, 9500.0, 12000.0, 15500.0};
int barkBandOf(double hz) noexcept HBA_NONBLOCKING;
inline double barkCentreHz(int band) noexcept HBA_NONBLOCKING {
    const auto b = static_cast<std::size_t>(std::clamp(band, 0, kBarkBands - 1));
    return 0.5 * (kBarkEdges[b] + kBarkEdges[b + 1]);
}
// How hard the tame leans on a resonance at `hz`: 1 at the focus, falling to 0.28 far from it (a Gaussian on a
// log axis, 1.65 octaves wide).
inline double tameFocusWeight(double hz, double focusHz) noexcept HBA_NONBLOCKING {
    const double oct = std::log2(std::max(hz, 120.0) / std::max(focusHz, 300.0));
    return 0.28 + 0.72 * std::exp(-0.5 * oct * oct / (1.65 * 1.65));
}
// The same for a bin, given tameOctaves of its frequency less tameFocusOctaves of the focus, in a loop that vectorises.
inline double tameOctaves(double hz) noexcept HBA_NONBLOCKING { return std::log2(std::max(hz, 120.0)); }
inline double tameFocusOctaves(double focusHz) noexcept HBA_NONBLOCKING { return std::log2(std::max(focusHz, 300.0)); }
inline double binTameFocusWeight(double octaves) noexcept HBA_NONBLOCKING {
    return 0.28 + 0.72 * hba::dsp::loop::exp2(octaves * octaves * (-0.5 / (1.65 * 1.65) * 1.44269504088896340736));
}
// The gain the tame wants for a resonance standing `ratio` above its neighbours (amplitude): none below the
// threshold Select sets (1.85 down to 1.0), then a cut that grows with the excess, at most 0.86 (-17 dB).
inline double tameTarget(double ratio, double select, double amount, double focusWeight) noexcept HBA_NONBLOCKING {
    const double thresh = 1.85 - 0.85 * std::clamp(select, 0.0, 1.0);
    if (ratio <= thresh || amount <= 0.005)
        return 1.0;
    const double excess = (ratio - thresh) / std::max(ratio, 1.0);
    return 1.0 - std::clamp(excess * amount * focusWeight * 1.15, 0.0, 0.86);
}
// The Comb's tame: one peaking cut at the focus, Q 1.2 .. 3.6 by Select, as deep as 10 dB times Tame times how
// loud the comb rings (its envelope x 2.2, held to 1). Its response at `hz`.
inline double combTameCutDb(double tame, double envelope) noexcept HBA_NONBLOCKING {
    return 10.0 * std::clamp(tame, 0.0, 1.0) * std::clamp(envelope * 2.2, 0.0, 1.0);
}
inline double combTameQ(double select) noexcept HBA_NONBLOCKING { return 1.2 + 2.4 * std::clamp(select, 0.0, 1.0); }
std::complex<double> combTameResponse(double focusHz, double select, double cutDb, double hz,
                                      double sampleRate) noexcept;
// Its magnitude (real arithmetic, for the audio thread's report).
double combTameGain(const hba::dsp::BiquadCoefs& c, double hz, double sampleRate) noexcept HBA_NONBLOCKING;
double combTameGain(double focusHz, double select, double cutDb, double hz, double sampleRate) noexcept HBA_NONBLOCKING;

// 108 columns a twelfth of an octave wide, centred from 31.25 Hz to 15.1 kHz, each the loudest FFT bin in it (or the
// spectrum interpolated at its centre where it is narrower than a bin), in dBFS: a full-scale sine reads 0 dB.
// 2048-point Hann window, a new frame every 512 samples, no averaging.
inline constexpr int kSpectrumBins = 108;
inline constexpr int kAnalysisSize = 2048;
inline constexpr int kAnalysisHop = 512;
inline constexpr double kSpectrumLowHz = 31.25;
inline double spectrumBinHz(int bin) noexcept HBA_NONBLOCKING {
    return kSpectrumLowHz * std::exp2(static_cast<double>(bin) / 12.0);
}
inline constexpr float kSpectrumFloorDb = -120.0f;

// The colour's level matcher: it holds the wet's loudness to the dry body's (power over ~0.4 s each), within
// +/-24 dB, learning only while the dry plays. It keeps its gain while the input is quieter than -60 dBFS, or falling
// away (its last ~15 ms 6 dB under the 0.4 s average: the input stopped), so a tail rings out for its Decay rather
// than following the dry's average down; and while Freeze holds the ring, at the level it had.
// The engines' own levels differ by up to 20 dB, and so do two sounds on one engine. So another engine, or a quarter of
// its travel or more at once on a control that shapes the colour (another preset, not a turned knob), is learnt afresh:
// the averages start at 2 ms and grow by a third of the time heard, back to 0.4 s. Until they reach 45 ms (its first
// ~0.1 s past the latency) the gain falls as fast as they start, and rises no higher than it was before the change.
inline constexpr double kMatchSeconds = 0.4;
inline constexpr double kMatchStartSeconds = 0.002;
inline constexpr double kMatchHeardSeconds = 0.045;
inline constexpr double kMatchGrowth = 1.0 / 3.0;
inline constexpr float kMatchJump = 0.25f;
inline constexpr double kMatchRangeDb = 24.0;
inline constexpr double kMatchGateDb = -60.0;
inline constexpr double kMatchFastSeconds = 0.015;
inline constexpr double kMatchFallDb = -6.0;
// The Input source's level: the input's RMS (5 ms up, 120 ms down) from -60 dBFS (0) to 0 dBFS (1).
inline double levelSource(double rms) noexcept HBA_NONBLOCKING {
    const double db = 20.0 * std::log10(std::max(rms, 1.0e-9));
    return std::clamp((db + 60.0) / 60.0, 0.0, 1.0);
}

} // namespace pv
