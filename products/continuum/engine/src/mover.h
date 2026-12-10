// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum's partial mover: one STFT frame in, the same frame with its partials moved. It finds the frame's
// partials (peaks standing clear of the spectrum around them), pairs their amplitude with the target's tones by
// 1-D optimal transport (the monotone coupling, Henderson & Solomon, "Audio Transport", DAFx 2019), and moves
// each partial's main lobe whole, phases and all, by an integer number of bins with a phase rotation that carries
// the exact shift from frame to frame (Laroche & Dolson, "New phase-vocoder techniques for pitch-shifting,
// harmonizing and other exotic effects", WASPAA 1999). Moving lobes whole keeps every partial's shape in the
// window and every onset where it was, so the sound neither smears nor goes phasey; what is not a partial (noise,
// breath, the hits of drums) never moves. At rest (nothing to move) the frame comes out exactly as it went in.
#pragma once

#include "cn/dsp_law.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace cn::detail {

// One partial of a frame: its peak bin, the bins of its main lobe, its frequency and its amplitude.
struct Partial {
    int bin = 0;
    int lo = 0;
    int hi = 0;
    float hz = 0.0f;
    float mass = 0.0f;
};

// Finds a frame's partials. A partial is a local maximum standing at least `focus`'s threshold above the
// log-mean of the spectrum around it; its frequency comes from the phase advance since the last frame.
class PeakPicker {
  public:
    static constexpr int kMaxPartials = 1024;
    static constexpr int kLobe = law::kGuardLobe; // a Hann window's main lobe: two bins either side of the peak

    void prepare(int fftSize, double sampleRate) {
        n_ = fftSize;
        bins_ = fftSize / 2 + 1;
        hop_ = fftSize / 4;
        sr_ = sampleRate;
        const auto b = static_cast<std::size_t>(bins_);
        power_.assign(b, 0.0f);
        logMag_.assign(b, 0.0f);
        floor_.assign(b, 0.0f);
        prefix_.assign(b + 1, 0.0);
        prefixKept_.assign(b + 1, 0.0);
        prefixCount_.assign(b + 1, 0);
        prevReL_.assign(b, 0.0f);
        prevImL_.assign(b, 0.0f);
        prevReR_.assign(b, 0.0f);
        prevImR_.assign(b, 0.0f);
        tonal_.assign(b, 0);
        wasPeak_.assign(b, 0);
        isPeak_.assign(b, 0);
        partials_.assign(kMaxPartials, Partial{});
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        std::fill(prevReL_.begin(), prevReL_.end(), 0.0f);
        std::fill(prevImL_.begin(), prevImL_.end(), 0.0f);
        std::fill(prevReR_.begin(), prevReR_.end(), 0.0f);
        std::fill(prevImR_.begin(), prevImR_.end(), 0.0f);
        std::fill(wasPeak_.begin(), wasPeak_.end(), 0);
        count_ = 0;
    }

    // Finds the partials from bin `lowest` up (those below it are left where they are).
    void analyse(const float* reL, const float* imL, const float* reR, const float* imR, double focus,
                 int lowest = 0) noexcept HBA_NONBLOCKING {
        const int bins = bins_;
        double top = 0.0;
        prefix_[0] = 0.0;
        for (int k = 0; k < bins; ++k) {
            const auto i = static_cast<std::size_t>(k);
            const float p = reL[k] * reL[k] + imL[k] * imL[k] + reR[k] * reR[k] + imR[k] * imR[k];
            power_[i] = p;
            top = std::max(top, static_cast<double>(p));
            logMag_[i] = 0.5f * std::log(p + 1.0e-30f);
            prefix_[i + 1] = prefix_[i] + static_cast<double>(logMag_[i]);
        }
        // The floor under the partials: the log-mean around each bin, then again without the bins standing well
        // above that, so a chord's partials don't raise the floor they are measured against.
        constexpr float kTrim = 0.69f; // 6 dB, in nepers
        meanOver(prefix_, nullptr);
        prefixKept_[0] = 0.0;
        prefixCount_[0] = 0;
        for (int k = 0; k < bins; ++k) {
            const auto i = static_cast<std::size_t>(k);
            const bool kept = logMag_[i] <= floor_[i] + kTrim;
            prefixKept_[i + 1] = prefixKept_[i] + (kept ? static_cast<double>(logMag_[i]) : 0.0);
            prefixCount_[i + 1] = prefixCount_[i] + (kept ? 1 : 0);
        }
        meanOver(prefixKept_, &prefixCount_);

        // Prominence in nepers (ln of amplitude), law::focusDb of Focus: white noise yields almost no peaks above
        // 10 dB. A peak that was one a frame ago needs 4 dB less, so a partial near the threshold doesn't flicker.
        constexpr double kDbToNeper = 0.11512925464970229;
        const double thr = law::focusDb(focus) * kDbToNeper;
        const double held = 4.0 * kDbToNeper;
        const float floorPower = static_cast<float>(std::max(top * 1.0e-9, 1.0e-20));
        std::fill(tonal_.begin(), tonal_.end(), 0);
        std::fill(isPeak_.begin(), isPeak_.end(), 0);
        count_ = 0;
        for (int k = std::max(kLobe + 1, lowest); k < bins - kLobe - 1 && count_ < kMaxPartials; ++k) {
            const auto i = static_cast<std::size_t>(k);
            const float p = power_[i];
            if (p <= floorPower)
                continue;
            if (!(p > power_[i + 1] && p > power_[i + 2] && p >= power_[i - 1] && p >= power_[i - 2]))
                continue;
            const bool was = wasPeak_[i] != 0 || wasPeak_[i - 1] != 0 || wasPeak_[i + 1] != 0;
            if (static_cast<double>(logMag_[i] - floor_[i]) < thr - (was ? held : 0.0))
                continue;
            Partial& part = partials_[static_cast<std::size_t>(count_++)];
            part.bin = k;
            part.hz = static_cast<float>(frequencyAt(k, reL, imL, reR, imR));
            isPeak_[i] = 1;
        }

        // Main lobes, split halfway between peaks closer than two lobes.
        for (int j = 0; j < count_; ++j) {
            Partial& part = partials_[static_cast<std::size_t>(j)];
            part.lo = std::max({1, lowest, part.bin - kLobe}); // a lobe never takes bins from below the guard
            part.hi = std::min(bins - 2, part.bin + kLobe);
            if (j > 0) {
                const Partial& below = partials_[static_cast<std::size_t>(j - 1)];
                part.lo = std::max(part.lo, below.hi + 1);
            }
            if (j + 1 < count_) {
                const int next = partials_[static_cast<std::size_t>(j + 1)].bin;
                if (next - part.bin <= 2 * kLobe)
                    part.hi = std::min(part.hi, (part.bin + next) / 2);
            }
            double e = 0.0;
            for (int k = part.lo; k <= part.hi; ++k) {
                tonal_[static_cast<std::size_t>(k)] = 1;
                e += static_cast<double>(power_[static_cast<std::size_t>(k)]);
            }
            part.mass = static_cast<float>(std::sqrt(e));
        }

        for (int k = 0; k < bins; ++k) {
            const auto i = static_cast<std::size_t>(k);
            prevReL_[i] = reL[k];
            prevImL_[i] = imL[k];
            prevReR_[i] = reR[k];
            prevImR_[i] = imR[k];
        }
        std::swap(wasPeak_, isPeak_);
    }

    int count() const noexcept HBA_NONBLOCKING { return count_; }
    const Partial& partial(int j) const noexcept HBA_NONBLOCKING { return partials_[static_cast<std::size_t>(j)]; }
    bool tonal(int k) const noexcept HBA_NONBLOCKING { return tonal_[static_cast<std::size_t>(k)] != 0; }
    float power(int k) const noexcept HBA_NONBLOCKING { return power_[static_cast<std::size_t>(k)]; }
    // The log-mean level around bin k, in nepers: the spectral envelope Formant keeps.
    float envelope(int k) const noexcept HBA_NONBLOCKING {
        return floor_[static_cast<std::size_t>(std::clamp(k, 0, bins_ - 1))];
    }
    const std::vector<float>& envelopes() const noexcept HBA_NONBLOCKING { return floor_; }

  private:
    // floor_ = the mean of the log magnitudes in a window around each bin (wider as the bins rise, a sixth of an
    // octave), from prefix sums; with counts, only over the bins counted.
    void meanOver(const std::vector<double>& sums, const std::vector<int>* counts) noexcept HBA_NONBLOCKING {
        for (int k = 0; k < bins_; ++k) {
            const int w = std::clamp(static_cast<int>(std::lround(0.06 * k)), 6, 64);
            const auto a = static_cast<std::size_t>(std::max(0, k - w));
            const auto b = static_cast<std::size_t>(std::min(bins_ - 1, k + w) + 1);
            const int n = counts != nullptr ? (*counts)[b] - (*counts)[a] : static_cast<int>(b - a);
            if (n > 0)
                floor_[static_cast<std::size_t>(k)] = static_cast<float>((sums[b] - sums[a]) / n);
        }
    }

    // The frequency at peak bin k: the phase advance of the louder side since the last frame, or (where that
    // side was silent then) a parabola through the log magnitudes.
    double frequencyAt(int k, const float* reL, const float* imL, const float* reR,
                       const float* imR) const noexcept HBA_NONBLOCKING {
        const auto i = static_cast<std::size_t>(k);
        const double binHz = sr_ / n_;
        const bool left = reL[k] * reL[k] + imL[k] * imL[k] >= reR[k] * reR[k] + imR[k] * imR[k];
        const double cr = left ? reL[k] : reR[k];
        const double ci = left ? imL[k] : imR[k];
        const double pr = left ? prevReL_[i] : prevReR_[i];
        const double pi = left ? prevImL_[i] : prevImR_[i];
        const double now = cr * cr + ci * ci;
        const double then = pr * pr + pi * pi;
        if (then > now * 1.0e-3 && now > 0.0) {
            const double advance = std::atan2(ci * pr - cr * pi, cr * pr + ci * pi);
            const double expected = hba::dsp::kTwoPi * static_cast<double>(k) * hop_ / n_;
            double dev = advance - expected;
            dev -= hba::dsp::kTwoPi * std::round(dev / hba::dsp::kTwoPi);
            const double offset = std::clamp(dev * n_ / (hba::dsp::kTwoPi * hop_), -1.0, 1.0);
            return (static_cast<double>(k) + offset) * binHz;
        }
        const double a = logMag_[i - 1];
        const double b = logMag_[i];
        const double c = logMag_[i + 1];
        const double den = a - 2.0 * b + c;
        const double offset = den < -1.0e-9 ? std::clamp(0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
        return (static_cast<double>(k) + offset) * binHz;
    }

    int n_ = 2048;
    int bins_ = 1025;
    int hop_ = 512;
    double sr_ = 48000.0;
    int count_ = 0;
    std::vector<float> power_, logMag_, floor_;
    std::vector<double> prefix_, prefixKept_;
    std::vector<int> prefixCount_;
    std::vector<float> prevReL_, prevImL_, prevReR_, prevImR_;
    std::vector<unsigned char> tonal_, wasPeak_, isPeak_;
    std::vector<Partial> partials_;
};

// What overlap-adding keeps of a lobe moved a whole number of bins while its phase turns for a frequency `delta`
// bins from where the lobe now sits. Each grain is the Hann analysis times the Hann synthesis window
// (3/8 - cos/2 + cos2/8), so the level left is that window's transform at delta over its value at 0: 0.905 (-0.87 dB)
// half a bin off. A moved copy is played louder by its inverse, so every pitch it lands on keeps its level.
inline double grainKeeps(double delta) noexcept HBA_NONBLOCKING {
    const auto sinc = [](double x) {
        return std::abs(x) < 1.0e-9 ? 1.0 : std::sin(hba::dsp::kPi * x) / (hba::dsp::kPi * x);
    };
    const double d = std::clamp(delta, -0.5, 0.5);
    return (0.375 * sinc(d) + 0.25 * (sinc(d - 1.0) + sinc(d + 1.0)) + 0.0625 * (sinc(d - 2.0) + sinc(d + 2.0))) /
           0.375;
}

struct MoveSettings {
    const law::Tones* tones = nullptr;
    double morph = 1.0;
    double glideSec = 0.0;
    double reach = 1.5;
    double focus = 0.5;
    double shiftSt = 0.0;
    double stretch = 0.0;
    double pivotHz = 130.0;
    double formant = 0.0;
    double detuneCents = 0.0;
    double texture = 1.0;
    // Stack: each partial also sung at the tones its voicing names (law::kVoicings).
    double stack = 0.0;
    int voicing = 0;
    int stackOctaves = 0;
    double spread = 0.0;
    double bloomSec = 0.0;
    double strumSec = 0.0;
    double driftCents = 0.0;
    double shadeDb = 0.0;
    bool hold = false;
    int guardBin = 0;               // bins below this are not moved
    float belowGuard = 1.0f;        // and keep this much of themselves
    const float* binGain = nullptr; // a gain for every bin of the result, or none
};

// One moving partial as the editor draws it.
struct Arc {
    float fromHz = 0.0f;
    float towardHz = 0.0f;
    float playedHz = 0.0f;
    float level = 0.0f;
};

class PartialMover {
  public:
    static constexpr int kMaxCopies = 6144;
    static constexpr int kMaxArcs = 48;
    static constexpr int kMaxEntries = law::kMaxTones + PeakPicker::kMaxPartials;
    static constexpr int kLobeBins = 2 * PeakPicker::kLobe + 1;

    void prepare(int fftSize, double sampleRate) {
        n_ = fftSize;
        bins_ = fftSize / 2 + 1;
        hop_ = fftSize / 4;
        sr_ = sampleRate;
        picker_.prepare(fftSize, sampleRate);
        const auto b = static_cast<std::size_t>(bins_);
        for (auto* v : {&scrReL_, &scrImL_, &scrReR_, &scrImR_, &sumReL_, &sumImL_, &sumReR_, &sumImR_, &powL_, &powR_,
                        &topL_, &topR_, &topReL_, &topImL_, &topReR_, &topImR_, &heldEnvelope_})
            v->assign(b, 0.0f);
        const auto parts = static_cast<std::size_t>(PeakPicker::kMaxPartials);
        sources_.assign(parts, Source{});
        held_.assign(parts, Source{});
        selfMass_.assign(parts, 0.0);
        toneMass_.assign(static_cast<std::size_t>(law::kMaxTones), 0.0);
        entries_.assign(static_cast<std::size_t>(kMaxEntries), Entry{});
        copies_.assign(static_cast<std::size_t>(kMaxCopies), Copy{});
        prev_.assign(static_cast<std::size_t>(kMaxCopies), Copy{});
        followed_.assign(static_cast<std::size_t>(kMaxCopies), nullptr);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        picker_.reset();
        prevCount_ = 0;
        frames_ = 0;
        heldCount_ = 0;
        holding_ = false;
        waitEnergy_ = 0.0;
        arcCount_ = 0;
        tonalShare_ = 0.0f;
    }

    // Moves one frame's partials in place.
    void process(float* reL, float* imL, float* reR, float* imR, const MoveSettings& s) noexcept HBA_NONBLOCKING {
        picker_.analyse(reL, imL, reR, imR, s.focus, s.guardBin);
        collectSources(reL, imL, reR, imR, s.hold);
        const int copies = transport(s);
        place(copies, s);
        ++frames_;
        mergeResidual(reL, imL, reR, imR, s);
        write(reL, imL, reR, imR, s.binGain);
    }

    int arcCount() const noexcept HBA_NONBLOCKING { return arcCount_; }
    const Arc& arc(int i) const noexcept HBA_NONBLOCKING { return arcs_[static_cast<std::size_t>(i)]; }
    // How much of the frame's energy was in partials (0..1).
    float tonalShare() const noexcept HBA_NONBLOCKING { return tonalShare_; }
    int fftSize() const noexcept HBA_NONBLOCKING { return n_; }

  private:
    struct Source {
        Partial part{};
        std::array<float, kLobeBins> reL{}, imL{}, reR{}, imR{};
        float energy = 0.0f;
    };
    struct Entry {
        double hz = 0.0;
        double mass = 0.0;
    };
    struct Copy {
        int source = 0;
        int bin = 0; // the source's peak bin (what the next frame matches on)
        double towardHz = 0.0;
        double share = 0.0;
        double travelled = 0.0; // semitones travelled toward the target so far
        double thetaL = 0.0;
        double thetaR = 0.0;
        int shiftL = 0;
        int shiftR = 0;
        double gain = 1.0;
        double keepL = 1.0; // grainKeeps of each side's move: its gain is divided by this
        double keepR = 1.0;
        double playedHz = 0.0;
        double panL = 1.0; // Spread's constant-power gains
        double panR = 1.0;
        int voice = 0;       // 0 the partial's own copies, 1.. the voices Stack sings it at
        double baseHz = 0.0; // a voice's: where its partial lands, which its interval is from
        double age = 0.0;    // seconds since this copy began
        double heard = 1.0;  // its share as heard now (a voice coming in under Strum)
    };

    void collectSources(const float* reL, const float* imL, const float* reR, const float* imR,
                        bool hold) noexcept HBA_NONBLOCKING {
        if (!hold) {
            holding_ = false;
            waitEnergy_ = 0.0;
        } else if (!holding_ && settled()) {
            heldCount_ = 0;
            for (int j = 0; j < picker_.count(); ++j)
                held_[static_cast<std::size_t>(heldCount_++)] = capture(picker_.partial(j), reL, imL, reR, imR);
            std::copy(picker_.envelopes().begin(), picker_.envelopes().end(), heldEnvelope_.begin());
            holding_ = true;
        }
        if (holding_) {
            // Each held partial carries on at its own frequency: its lobe turns by that much every hop.
            for (int j = 0; j < heldCount_; ++j) {
                Source& h = held_[static_cast<std::size_t>(j)];
                const double turn = hba::dsp::kTwoPi * static_cast<double>(h.part.hz) * hop_ / sr_;
                const auto c = static_cast<float>(std::cos(turn));
                const auto sn = static_cast<float>(std::sin(turn));
                for (std::size_t b = 0; b < static_cast<std::size_t>(kLobeBins); ++b) {
                    rotate(h.reL[b], h.imL[b], c, sn);
                    rotate(h.reR[b], h.imR[b], c, sn);
                }
                sources_[static_cast<std::size_t>(j)] = h;
            }
            sourceCount_ = heldCount_;
            return;
        }
        sourceCount_ = picker_.count();
        for (int j = 0; j < sourceCount_; ++j)
            sources_[static_cast<std::size_t>(j)] = capture(picker_.partial(j), reL, imL, reR, imR);
    }

    // Hold takes the first frame whose partials have stopped growing: turned on over silence or a note's onset (a
    // recalled session, a bounce with Hold on from the start) it waits for the note, rather than holding nothing or
    // the sliver of it the window first caught. Until then the partials play live.
    bool settled() noexcept HBA_NONBLOCKING {
        double e = 0.0;
        for (int j = 0; j < picker_.count(); ++j)
            e += static_cast<double>(picker_.partial(j).mass) * static_cast<double>(picker_.partial(j).mass);
        const bool grown = picker_.count() > 0 && e <= 1.05 * waitEnergy_;
        waitEnergy_ = e;
        return grown;
    }

    static Source capture(const Partial& p, const float* reL, const float* imL, const float* reR,
                          const float* imR) noexcept HBA_NONBLOCKING {
        Source s;
        s.part = p;
        double e = 0.0;
        for (int k = p.lo; k <= p.hi; ++k) {
            const auto b = static_cast<std::size_t>(k - p.lo);
            s.reL[b] = reL[k];
            s.imL[b] = imL[k];
            s.reR[b] = reR[k];
            s.imR[b] = imR[k];
            e += static_cast<double>(reL[k] * reL[k] + imL[k] * imL[k] + reR[k] * reR[k] + imR[k] * imR[k]);
        }
        s.energy = static_cast<float>(e);
        return s;
    }

    static void rotate(float& re, float& im, float c, float s) noexcept HBA_NONBLOCKING {
        const float r = re * c - im * s;
        im = re * s + im * c;
        re = r;
    }

    // Shares each source's amplitude among the target's tones (by Reach) and itself, then couples the sources to
    // those shares in frequency order: the 1-D optimal transport plan. Writes the copies; returns how many.
    int transport(const MoveSettings& s) noexcept HBA_NONBLOCKING {
        const law::Tones* tones = s.tones;
        const int toneCount = tones != nullptr ? tones->count : 0;
        const double reach = std::max(s.reach, 0.05);
        const double span = law::kReachSpan * reach;
        std::fill(toneMass_.begin(), toneMass_.begin() + toneCount, 0.0);
        for (int i = 0; i < sourceCount_; ++i) {
            const Partial& p = sources_[static_cast<std::size_t>(i)].part;
            const double hz = static_cast<double>(p.hz);
            double total = law::kStay;
            const double lowest = hz * std::exp2(-span / 12.0);
            int t = toneCount > 0 ? firstToneFrom(*tones, toneCount, lowest) : 0;
            const int first = t;
            for (; t < toneCount; ++t) {
                const auto& tone = tones->tone[static_cast<std::size_t>(t)];
                const double d = law::semitonesBetween(hz, static_cast<double>(tone.hz));
                if (d > span)
                    break;
                total += static_cast<double>(tone.weight) * law::kernel(d, reach);
            }
            const double m = static_cast<double>(p.mass) / total;
            for (t = first; t < toneCount; ++t) {
                const auto& tone = tones->tone[static_cast<std::size_t>(t)];
                const double d = law::semitonesBetween(hz, static_cast<double>(tone.hz));
                if (d > span)
                    break;
                toneMass_[static_cast<std::size_t>(t)] += m * static_cast<double>(tone.weight) * law::kernel(d, reach);
            }
            selfMass_[static_cast<std::size_t>(i)] = m * law::kStay;
        }

        // The target's masses in frequency order: the tones and each source's share that stays, merged.
        int entries = 0;
        {
            int t = 0;
            int i = 0;
            while ((t < toneCount || i < sourceCount_) && entries < kMaxEntries) {
                const double toneHz =
                    t < toneCount ? static_cast<double>(tones->tone[static_cast<std::size_t>(t)].hz) : 1.0e30;
                const double selfHz =
                    i < sourceCount_ ? static_cast<double>(sources_[static_cast<std::size_t>(i)].part.hz) : 1.0e30;
                if (toneHz < selfHz) {
                    if (toneMass_[static_cast<std::size_t>(t)] > 0.0)
                        entries_[static_cast<std::size_t>(entries++)] = {toneHz,
                                                                         toneMass_[static_cast<std::size_t>(t)]};
                    ++t;
                } else {
                    entries_[static_cast<std::size_t>(entries++)] = {selfHz, selfMass_[static_cast<std::size_t>(i)]};
                    ++i;
                }
            }
        }

        // The monotone coupling: the k-th part of the sources' amplitude, low to high, goes to the k-th part of the
        // target's.
        int copies = 0;
        int j = 0;
        double left = entries > 0 ? entries_[0].mass : 0.0;
        for (int i = 0; i < sourceCount_ && entries > 0; ++i) {
            const double mass = static_cast<double>(sources_[static_cast<std::size_t>(i)].part.mass);
            double need = mass;
            const int firstCopy = copies;
            while (need > mass * 1.0e-9 && copies < kMaxCopies) {
                const double take = (j == entries - 1) ? need : std::min(need, left);
                if (take > 0.0) {
                    Copy& c = copies_[static_cast<std::size_t>(copies++)];
                    c.source = i;
                    c.bin = sources_[static_cast<std::size_t>(i)].part.bin;
                    c.towardHz = entries_[static_cast<std::size_t>(j)].hz;
                    c.share = take / std::max(mass, 1.0e-30);
                }
                need -= take;
                left -= take;
                if (left <= mass * 1.0e-9 && j < entries - 1)
                    left = entries_[static_cast<std::size_t>(++j)].mass;
            }
            // Shares too small to hear go to the others.
            double kept = 0.0;
            int out = firstCopy;
            for (int c = firstCopy; c < copies; ++c) {
                if (copies_[static_cast<std::size_t>(c)].share < law::kMinShare)
                    continue;
                kept += copies_[static_cast<std::size_t>(c)].share;
                copies_[static_cast<std::size_t>(out++)] = copies_[static_cast<std::size_t>(c)];
            }
            if (out == firstCopy && copies > firstCopy) {
                // Every share was tiny: keep the largest whole.
                int best = firstCopy;
                for (int c = firstCopy + 1; c < copies; ++c)
                    if (copies_[static_cast<std::size_t>(c)].share > copies_[static_cast<std::size_t>(best)].share)
                        best = c;
                copies_[static_cast<std::size_t>(firstCopy)] = copies_[static_cast<std::size_t>(best)];
                kept = copies_[static_cast<std::size_t>(firstCopy)].share;
                out = firstCopy + 1;
            }
            for (int c = firstCopy; c < out; ++c)
                copies_[static_cast<std::size_t>(c)].share /= std::max(kept, 1.0e-30);
            copies = out;
            if (copies > firstCopy)
                copies = addVoices(i, firstCopy, copies, s);
        }
        return copies;
    }

    // Stack: the partial's voices, each on the tone nearest its interval from where the partial mostly lands. The
    // partial's own copies keep law::stackPartialWeight of their shares; with no voice to sing, they keep all.
    int addVoices(int source, int first, int copies, const MoveSettings& s) noexcept HBA_NONBLOCKING {
        for (int c = first; c < copies; ++c) {
            Copy& cp = copies_[static_cast<std::size_t>(c)];
            cp.voice = 0;
            cp.baseHz = cp.towardHz;
        }
        const law::Tones* tones = s.tones;
        if (s.stack <= 0.0 || tones == nullptr || tones->count == 0)
            return copies;
        int main = first;
        for (int c = first + 1; c < copies; ++c)
            if (copies_[static_cast<std::size_t>(c)].share > copies_[static_cast<std::size_t>(main)].share)
                main = c;
        const Copy lead = copies_[static_cast<std::size_t>(main)];
        const auto& voicing = law::kVoicings[static_cast<std::size_t>(
            std::clamp(s.voicing, 0, static_cast<int>(law::kVoicings.size()) - 1))];
        const int before = copies;
        for (int v = 0; v < voicing.count && copies < kMaxCopies; ++v) {
            const double hz = law::voiceHz(
                lead.towardHz, voicing.semitones[static_cast<std::size_t>(v)] + 12.0 * s.stackOctaves, *tones);
            if (hz <= 0.0)
                continue;
            bool taken = false;
            for (int c = before; c < copies; ++c)
                taken = taken || copies_[static_cast<std::size_t>(c)].towardHz == hz;
            if (taken)
                continue;
            Copy& cp = copies_[static_cast<std::size_t>(copies++)];
            cp = lead;
            cp.source = source;
            cp.towardHz = hz;
            cp.baseHz = lead.towardHz;
            cp.voice = v + 1;
            cp.share = law::stackVoiceWeight(s.stack);
        }
        if (copies == before)
            return copies;
        const double keep = law::stackPartialWeight(s.stack);
        int out = first;
        for (int c = first; c < copies; ++c) {
            Copy& cp = copies_[static_cast<std::size_t>(c)];
            if (cp.voice == 0)
                cp.share *= keep;
            if (cp.share > 0.0)
                copies_[static_cast<std::size_t>(out++)] = cp;
        }
        return out;
    }

    static int firstToneFrom(const law::Tones& tones, int count, double hz) noexcept HBA_NONBLOCKING {
        int lo = 0;
        int hi = count;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            if (static_cast<double>(tones.tone[static_cast<std::size_t>(mid)].hz) < hz)
                lo = mid + 1;
            else
                hi = mid;
        }
        return lo;
    }

    // Follows each copy on from the last frame (the same partial heading for the nearest target), glides how far
    // it has travelled, turns its phase by the shift it plays, and writes every source's copies into the frame.
    void place(int copies, const MoveSettings& s) noexcept HBA_NONBLOCKING {
        const double binHz = sr_ / n_;
        const double glide = s.glideSec > 1.0e-4 ? 1.0 - std::exp(-hop_ / (sr_ * s.glideSec)) : 1.0;
        const double detune = std::exp2(std::clamp(s.detuneCents, 0.0, 100.0) / 1200.0);
        const double turnPerHz = hba::dsp::kTwoPi * hop_ / sr_;
        const double formant = std::clamp(s.formant, 0.0, 1.0);
        const double bloom = s.bloomSec > 1.0e-4 ? 1.0 - std::exp(-hop_ / (sr_ * s.bloomSec)) : 1.0;
        const double hopSec = hop_ / sr_;
        const double now = static_cast<double>(frames_) * hopSec;
        const double morph = std::clamp(s.morph, 0.0, 1.0);
        const auto& envelope = holding_ ? heldEnvelope_ : picker_.envelopes();

        std::fill(sumReL_.begin(), sumReL_.end(), 0.0f);
        std::fill(sumImL_.begin(), sumImL_.end(), 0.0f);
        std::fill(sumReR_.begin(), sumReR_.end(), 0.0f);
        std::fill(sumImR_.begin(), sumImR_.end(), 0.0f);
        std::fill(powL_.begin(), powL_.end(), 0.0f);
        std::fill(powR_.begin(), powR_.end(), 0.0f);
        std::fill(topL_.begin(), topL_.end(), 0.0f);
        std::fill(topR_.begin(), topR_.end(), 0.0f);
        arcCount_ = 0;

        double tonalEnergy = 0.0;
        int c = 0;
        while (c < copies) {
            const int src = copies_[static_cast<std::size_t>(c)].source;
            int end = c;
            while (end < copies && copies_[static_cast<std::size_t>(end)].source == src)
                ++end;
            const Source& source = sources_[static_cast<std::size_t>(src)];
            const double hz = static_cast<double>(source.part.hz);
            int lowest = bins_;
            int highest = 0;
            double shares = 0.0;
            double weighted = 0.0;
            // How long the partial has sounded: its longest-lived copy (at full Stack it has only its voices).
            double partialAge = 0.0;
            for (int k = c; k < end; ++k) {
                Copy& cp = copies_[static_cast<std::size_t>(k)];
                const Copy* before = follow(cp);
                followed_[static_cast<std::size_t>(k)] = before;
                cp.age = before != nullptr ? before->age + hopSec : 0.0;
                partialAge = std::max(partialAge, cp.age);
            }
            for (int k = c; k < end; ++k) {
                Copy& cp = copies_[static_cast<std::size_t>(k)];
                const Copy* before = followed_[static_cast<std::size_t>(k)];
                const double from = before != nullptr ? before->travelled : 0.0;
                double driftL = 1.0, driftR = 1.0;
                if (cp.voice == 0) {
                    const double toward = law::semitonesBetween(hz, cp.towardHz) * morph;
                    cp.travelled = from + glide * (toward - from);
                    cp.heard = cp.share;
                } else {
                    // A voice keeps its partial's way (Morph of it) and adds its interval. Strum counts from when the
                    // partial started; from then, or from when the voice itself appeared if later, it fades in and
                    // rises with Bloom (law::bloomRisen at every hop).
                    const double toward =
                        law::semitonesBetween(hz, cp.baseHz) * morph + law::semitonesBetween(cp.baseHz, cp.towardHz);
                    const double in = std::min(partialAge - law::strumAt(cp.voice, s.strumSec), cp.age);
                    const double rise = in >= hopSec          ? bloom
                                        : in <= 0.0           ? 0.0
                                        : s.bloomSec > 1.0e-4 ? 1.0 - std::exp(-in / s.bloomSec)
                                                              : 1.0;
                    cp.travelled = from + rise * (toward - from);
                    cp.heard = cp.share * std::clamp(in / law::kStrumFadeSec, 0.0, 1.0);
                    driftL = std::exp2(law::driftCents(cp.voice, 0, now, s.driftCents) / 1200.0);
                    driftR = std::exp2(law::driftCents(cp.voice, 1, now, s.driftCents) / 1200.0);
                }
                const double ratio = law::playedRatio(hz, cp.travelled, 1.0, s.shiftSt, s.stretch, s.pivotHz);
                const double dfL = hz * (ratio * detune * driftL - 1.0);
                const double dfR = hz * (ratio / detune * driftR - 1.0);
                cp.thetaL = wrap((before != nullptr ? before->thetaL : 0.0) + turnPerHz * dfL);
                cp.thetaR = wrap((before != nullptr ? before->thetaR : 0.0) + turnPerHz * dfR);
                cp.shiftL = static_cast<int>(std::lround(dfL / binHz));
                cp.shiftR = static_cast<int>(std::lround(dfR / binHz));
                cp.keepL = grainKeeps(dfL / binHz - cp.shiftL);
                cp.keepR = grainKeeps(dfR / binHz - cp.shiftR);
                cp.playedHz = hz * ratio;
                const double env = formant > 0.0 ? static_cast<double>(envelopeAt(envelope, cp.playedHz, binHz) -
                                                                       envelopeAt(envelope, hz, binHz))
                                                 : 0.0;
                cp.gain = cp.heard * std::clamp(std::exp(formant * env), 0.1, 4.0);
                if (cp.voice > 0)
                    cp.gain *= law::shadeGain(law::semitonesBetween(cp.baseHz, cp.towardHz), s.shadeDb);
                const auto [panL, panR] = law::panGains(law::voicePan(cp.voice, s.spread));
                cp.panL = panL;
                cp.panR = panR;
                shares += cp.heard * cp.heard;
                weighted += cp.gain * cp.gain * 0.5 *
                            (panL * panL / (cp.keepL * cp.keepL) + panR * panR / (cp.keepR * cp.keepR));
                lowest = std::min(lowest, source.part.lo + std::min(cp.shiftL, cp.shiftR));
                highest = std::max(highest, source.part.hi + std::max(cp.shiftL, cp.shiftR));
            }
            lowest = std::max(lowest, 1);
            highest = std::min(highest, bins_ - 2);
            if (lowest <= highest) {
                // Only the bins the copies write: a voice a tenth up leaves hundreds of empty bins between.
                const int spans = spansOf(source, c, end, lowest, highest);
                for (int n = 0; n < spans; ++n)
                    for (int k = spans_[static_cast<std::size_t>(n)].lo; k <= spans_[static_cast<std::size_t>(n)].hi;
                         ++k) {
                        const auto i = static_cast<std::size_t>(k);
                        scrReL_[i] = scrImL_[i] = scrReR_[i] = scrImR_[i] = 0.0f;
                    }
                for (int k = c; k < end; ++k)
                    deposit(source, copies_[static_cast<std::size_t>(k)]);
                double out = 0.0;
                for (int n = 0; n < spans; ++n)
                    for (int k = spans_[static_cast<std::size_t>(n)].lo; k <= spans_[static_cast<std::size_t>(n)].hi;
                         ++k) {
                        const auto i = static_cast<std::size_t>(k);
                        out += static_cast<double>(scrReL_[i] * scrReL_[i] + scrImL_[i] * scrImL_[i] +
                                                   scrReR_[i] * scrReR_[i] + scrImR_[i] * scrImR_[i]);
                    }
                // The partial leaves with the energy it came with (times what Formant asks of each copy): shares
                // that land apart add as powers, shares on the same bins as amplitudes, and either way it is kept.
                const double want = static_cast<double>(source.energy) * weighted / std::max(shares, 1.0e-30);
                const double g = out > 1.0e-30 ? std::min(std::sqrt(want / out), 4.0) : 0.0;
                // Nothing is moved into the guard: what Shift, Stretch or Climb would take below it is dropped.
                for (int n = 0; n < spans; ++n)
                    for (int k = std::max(spans_[static_cast<std::size_t>(n)].lo, s.guardBin);
                         k <= spans_[static_cast<std::size_t>(n)].hi; ++k)
                        add(k, static_cast<float>(g));
                tonalEnergy += static_cast<double>(source.energy);
            }
            // Each copy is heard at its gain over the partial's amplitude spread across the shares (law::energyShare).
            const double each = std::sqrt(static_cast<double>(source.energy) / std::max(shares, 1.0e-30));
            for (int k = c; k < end; ++k) {
                const Copy& cp = copies_[static_cast<std::size_t>(k)];
                noteArc(cp, hz, each * std::sqrt(keptAbove(source, cp.shiftL, s.guardBin)));
            }
            c = end;
        }

        std::copy(copies_.begin(), copies_.begin() + copies, prev_.begin());
        prevCount_ = copies;
        tonalEnergy_ = tonalEnergy;
    }

    // The bins copies [first, end) of one source write, as ascending spans that do not overlap; past kMaxSpans
    // copies, the one span [lowest, highest].
    int spansOf(const Source& source, int first, int end, int lowest, int highest) noexcept HBA_NONBLOCKING {
        if (end - first > kMaxSpans) {
            spans_[0] = {lowest, highest};
            return 1;
        }
        int count = 0;
        for (int k = first; k < end; ++k) {
            const Copy& cp = copies_[static_cast<std::size_t>(k)];
            const Span span{std::max(source.part.lo + std::min(cp.shiftL, cp.shiftR), 1),
                            std::min(source.part.hi + std::max(cp.shiftL, cp.shiftR), bins_ - 2)};
            if (span.lo > span.hi)
                continue;
            int at = count++;
            for (; at > 0 && spans_[static_cast<std::size_t>(at - 1)].lo > span.lo; --at)
                spans_[static_cast<std::size_t>(at)] = spans_[static_cast<std::size_t>(at - 1)];
            spans_[static_cast<std::size_t>(at)] = span;
        }
        int merged = 0;
        for (int n = 0; n < count; ++n) {
            const Span span = spans_[static_cast<std::size_t>(n)];
            if (merged > 0 && span.lo <= spans_[static_cast<std::size_t>(merged - 1)].hi + 1)
                spans_[static_cast<std::size_t>(merged - 1)].hi =
                    std::max(spans_[static_cast<std::size_t>(merged - 1)].hi, span.hi);
            else
                spans_[static_cast<std::size_t>(merged++)] = span;
        }
        return merged;
    }

    // The part of a source's lobe (left side) still heard once moved `shift` bins: nothing lands under the guard.
    static double keptAbove(const Source& source, int shift, int guardBin) noexcept HBA_NONBLOCKING {
        double all = 0.0, kept = 0.0;
        for (int k = source.part.lo; k <= source.part.hi; ++k) {
            const auto b = static_cast<std::size_t>(k - source.part.lo);
            const double e = static_cast<double>(source.reL[b] * source.reL[b] + source.imL[b] * source.imL[b]);
            all += e;
            if (k + shift >= guardBin)
                kept += e;
        }
        return all > 0.0 ? kept / all : 1.0;
    }

    // The copy a frame ago this one carries on: the same partial (within a lobe) heading for the nearest target.
    const Copy* follow(const Copy& cp) const noexcept HBA_NONBLOCKING {
        int lo = 0;
        int hi = prevCount_;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            if (prev_[static_cast<std::size_t>(mid)].bin < cp.bin - PeakPicker::kLobe)
                lo = mid + 1;
            else
                hi = mid;
        }
        const Copy* best = nullptr;
        double bestCost = 1.0e30;
        for (int k = lo; k < prevCount_; ++k) {
            const Copy& p = prev_[static_cast<std::size_t>(k)];
            if (p.bin > cp.bin + PeakPicker::kLobe)
                break;
            const double cost = std::abs(std::log(cp.towardHz / std::max(p.towardHz, 1.0e-3))) +
                                0.01 * std::abs(static_cast<double>(p.bin - cp.bin)) +
                                (p.voice != cp.voice ? 0.05 : 0.0);
            if (cost < bestCost) {
                bestCost = cost;
                best = &p;
            }
        }
        return best;
    }

    static double wrap(double theta) noexcept HBA_NONBLOCKING {
        return theta - hba::dsp::kTwoPi * std::round(theta / hba::dsp::kTwoPi);
    }

    static float envelopeAt(const std::vector<float>& env, double hz, double binHz) noexcept HBA_NONBLOCKING {
        const int k = static_cast<int>(std::lround(hz / binHz));
        return env[static_cast<std::size_t>(std::clamp(k, 0, static_cast<int>(env.size()) - 1))];
    }

    // The frame's time origin is its first sample, so a sinusoid's lobe alternates in sign from bin to bin: a lobe
    // moved an odd number of bins is negated to sound as one at its new place would.
    void deposit(const Source& source, const Copy& cp) noexcept HBA_NONBLOCKING {
        const auto gL = static_cast<float>(cp.gain * cp.panL / cp.keepL);
        const auto gR = static_cast<float>(cp.gain * cp.panR / cp.keepR);
        const float gainL = (cp.shiftL & 1) != 0 ? -gL : gL;
        const float gainR = (cp.shiftR & 1) != 0 ? -gR : gR;
        const auto cL = static_cast<float>(std::cos(cp.thetaL)) * gainL;
        const auto sL = static_cast<float>(std::sin(cp.thetaL)) * gainL;
        const auto cR = static_cast<float>(std::cos(cp.thetaR)) * gainR;
        const auto sR = static_cast<float>(std::sin(cp.thetaR)) * gainR;
        for (int k = source.part.lo; k <= source.part.hi; ++k) {
            const auto b = static_cast<std::size_t>(k - source.part.lo);
            const int dl = k + cp.shiftL;
            if (dl >= 1 && dl <= bins_ - 2) {
                const auto i = static_cast<std::size_t>(dl);
                scrReL_[i] += source.reL[b] * cL - source.imL[b] * sL;
                scrImL_[i] += source.reL[b] * sL + source.imL[b] * cL;
            }
            const int dr = k + cp.shiftR;
            if (dr >= 1 && dr <= bins_ - 2) {
                const auto i = static_cast<std::size_t>(dr);
                scrReR_[i] += source.reR[b] * cR - source.imR[b] * sR;
                scrImR_[i] += source.reR[b] * sR + source.imR[b] * cR;
            }
        }
    }

    // Adds one contribution to bin k: its amplitude to the bin's sum, its power to the bin's power, and keeps the
    // strongest contribution's phase for a bin whose sum cancels.
    void add(int k, float g) noexcept HBA_NONBLOCKING {
        const auto i = static_cast<std::size_t>(k);
        accumulate(i, scrReL_[i] * g, scrImL_[i] * g, sumReL_, sumImL_, powL_, topL_, topReL_, topImL_);
        accumulate(i, scrReR_[i] * g, scrImR_[i] * g, sumReR_, sumImR_, powR_, topR_, topReR_, topImR_);
    }

    static void accumulate(std::size_t i, float re, float im, std::vector<float>& sumRe, std::vector<float>& sumIm,
                           std::vector<float>& pow, std::vector<float>& top, std::vector<float>& topRe,
                           std::vector<float>& topIm) noexcept HBA_NONBLOCKING {
        const float p = re * re + im * im;
        sumRe[i] += re;
        sumIm[i] += im;
        pow[i] += p;
        if (p > top[i]) {
            top[i] = p;
            topRe[i] = re;
            topIm[i] = im;
        }
    }

    void mergeResidual(const float* reL, const float* imL, const float* reR, const float* imR,
                       const MoveSettings& s) noexcept HBA_NONBLOCKING {
        const auto texture = static_cast<float>(std::clamp(s.texture, 0.0, 1.0));
        double residual = 0.0;
        for (int k = 0; k < bins_; ++k) {
            if (picker_.tonal(k))
                continue;
            const auto i = static_cast<std::size_t>(k);
            residual += static_cast<double>(picker_.power(k));
            const float t = k < s.guardBin ? s.belowGuard : texture;
            if (t <= 0.0f)
                continue;
            accumulate(i, reL[k] * t, imL[k] * t, sumReL_, sumImL_, powL_, topL_, topReL_, topImL_);
            accumulate(i, reR[k] * t, imR[k] * t, sumReR_, sumImR_, powR_, topR_, topReR_, topImR_);
        }
        const double total = residual + tonalEnergy_;
        tonalShare_ = total > 1.0e-20 ? static_cast<float>(tonalEnergy_ / total) : 0.0f;
    }

    // Each bin leaves with the power of all that landed on it, in the phase of their sum: contributions from
    // different partials add as powers, so two that meet never cancel or double.
    void write(float* reL, float* imL, float* reR, float* imR, const float* binGain) const noexcept HBA_NONBLOCKING {
        for (int k = 0; k < bins_; ++k) {
            const auto i = static_cast<std::size_t>(k);
            settle(i, sumReL_, sumImL_, powL_, topReL_, topImL_, reL[k], imL[k]);
            settle(i, sumReR_, sumImR_, powR_, topReR_, topImR_, reR[k], imR[k]);
            if (binGain != nullptr) {
                reL[k] *= binGain[k];
                imL[k] *= binGain[k];
                reR[k] *= binGain[k];
                imR[k] *= binGain[k];
            }
        }
    }

    static void settle(std::size_t i, const std::vector<float>& sumRe, const std::vector<float>& sumIm,
                       const std::vector<float>& pow, const std::vector<float>& topRe, const std::vector<float>& topIm,
                       float& re, float& im) noexcept HBA_NONBLOCKING {
        const float p = pow[i];
        if (p <= 1.0e-30f) {
            re = im = 0.0f;
            return;
        }
        float sr = sumRe[i];
        float si = sumIm[i];
        float s = sr * sr + si * si;
        if (s < 0.01f * p) {
            sr = topRe[i];
            si = topIm[i];
            s = sr * sr + si * si;
        }
        const float scale = s > 1.0e-30f ? std::sqrt(p / s) : 0.0f;
        re = sr * scale;
        im = si * scale;
    }

    void noteArc(const Copy& cp, double hz, double level) noexcept HBA_NONBLOCKING {
        const Arc a{static_cast<float>(hz), static_cast<float>(cp.towardHz), static_cast<float>(cp.playedHz),
                    static_cast<float>(level * cp.gain)};
        if (arcCount_ < kMaxArcs) {
            arcs_[static_cast<std::size_t>(arcCount_++)] = a;
            return;
        }
        int weakest = 0;
        for (int k = 1; k < kMaxArcs; ++k)
            if (arcs_[static_cast<std::size_t>(k)].level < arcs_[static_cast<std::size_t>(weakest)].level)
                weakest = k;
        if (a.level > arcs_[static_cast<std::size_t>(weakest)].level)
            arcs_[static_cast<std::size_t>(weakest)] = a;
    }

    int n_ = 2048;
    int bins_ = 1025;
    int hop_ = 512;
    double sr_ = 48000.0;
    PeakPicker picker_;
    std::vector<float> scrReL_, scrImL_, scrReR_, scrImR_;
    std::vector<float> sumReL_, sumImL_, sumReR_, sumImR_, powL_, powR_;
    std::vector<float> topL_, topR_, topReL_, topImL_, topReR_, topImR_;
    std::vector<float> heldEnvelope_;
    std::vector<Source> sources_, held_;
    std::vector<double> selfMass_, toneMass_;
    std::vector<Entry> entries_;
    std::vector<Copy> copies_, prev_;
    std::vector<const Copy*> followed_; // each copy's a frame ago (follow), while place() runs
    int sourceCount_ = 0;
    int heldCount_ = 0;
    int prevCount_ = 0;
    bool holding_ = false;
    double waitEnergy_ = 0.0; // the partials' energy a frame ago, while Hold waits for them to stop growing
    double tonalEnergy_ = 0.0;
    float tonalShare_ = 0.0f;
    std::array<Arc, kMaxArcs> arcs_{};
    struct Span {
        int lo = 0;
        int hi = -1;
    };
    // A partial's shares (each at least law::kMinShare) and its voices.
    static constexpr int kMaxSpans = 64;
    std::array<Span, kMaxSpans> spans_{};
    long long frames_ = 0; // hops since reset: Drift's clock
    int arcCount_ = 0;
};

// Hears a sidechain's partials as a target's tones: each partial a tone, weighted by its level against the loudest.
class ToneListener {
  public:
    static constexpr int kMaxHeardTones = 160; // a sidechain's strongest; more is a wash, not a harmony
    void prepare(int fftSize, double sampleRate) { picker_.prepare(fftSize, sampleRate); }
    void reset() noexcept HBA_NONBLOCKING { picker_.reset(); }

    void listen(const float* reL, const float* imL, const float* reR, const float* imR, double focus,
                law::Tones& out) noexcept HBA_NONBLOCKING {
        picker_.analyse(reL, imL, reR, imR, focus);
        out.count = 0;
        float strongest = 0.0f;
        for (int j = 0; j < picker_.count(); ++j)
            strongest = std::max(strongest, picker_.partial(j).mass);
        if (strongest <= 0.0f)
            return;
        // Tones within 40 dB of the loudest; where there are more than kMaxHeardTones, the bar rises until they fit.
        float bar = strongest * 0.01f;
        for (int pass = 0; pass < 8; ++pass) {
            int n = 0;
            for (int j = 0; j < picker_.count(); ++j)
                n += picker_.partial(j).mass >= bar ? 1 : 0;
            if (n <= kMaxHeardTones)
                break;
            bar *= 2.0f;
        }
        for (int j = 0; j < picker_.count(); ++j) {
            const Partial& p = picker_.partial(j);
            if (p.mass >= bar && p.hz >= law::kLowestToneHz)
                out.add(p.hz, p.mass / strongest);
        }
    }

  private:
    PeakPicker picker_;
};

} // namespace cn::detail
