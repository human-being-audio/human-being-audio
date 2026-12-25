// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Resolvent's partial mover: one STFT frame in, the same frame with its partials moved. It finds the frame's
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
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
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
        standing_.assign(b, 0);
        candidate_.assign(b, 0);
        windowLo_.assign(b, 0);
        windowHi_.assign(b, 0);
        for (int k = 0; k < bins_; ++k) {
            const int w = std::clamp(static_cast<int>(std::lround(0.06 * k)), 6, 64);
            windowLo_[static_cast<std::size_t>(k)] = std::max(0, k - w);
            windowHi_[static_cast<std::size_t>(k)] = std::min(bins_ - 1, k + w) + 1;
        }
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
        for (auto& x : prevReL_)
            x = 0.0f;
        for (auto& x : prevImL_)
            x = 0.0f;
        for (auto& x : prevReR_)
            x = 0.0f;
        for (auto& x : prevImR_)
            x = 0.0f;
        for (auto& x : wasPeak_)
            x = 0;
        count_ = 0;
    }

    // Finds the partials from bin `lowest` up (those below it are left where they are).
    // When `needEnvelope` is false, the trimmed second floor is computed only at standing peak candidates.
    void analyse(const float* reL, const float* imL, const float* reR, const float* imR, double focus, int lowest = 0,
                 bool needEnvelope = true) noexcept HBA_NONBLOCKING {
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
        // Separate the independent divisions from the kept prefix sum so the divisions vectorise and overlap.
        constexpr float kTrim = 0.69f; // 6 dB, in nepers
        const double* __restrict pre = prefix_.data();
        const int* __restrict wLo = windowLo_.data();
        const int* __restrict wHi = windowHi_.data();
        float* __restrict fl = floor_.data();
        for (int k = 0; k < bins; ++k) {
            const int a = wLo[k];
            const int b = wHi[k];
            fl[k] = static_cast<float>((pre[b] - pre[a]) / static_cast<double>(b - a));
        }
        prefixKept_[0] = 0.0;
        prefixCount_[0] = 0;
        for (int k = 0; k < bins; ++k) {
            const auto i = static_cast<std::size_t>(k);
            const bool kept = logMag_[i] <= floor_[i] + kTrim;
            prefixKept_[i + 1] = prefixKept_[i] + (kept ? static_cast<double>(logMag_[i]) : 0.0);
            prefixCount_[i + 1] = prefixCount_[i] + (kept ? 1 : 0);
        }
        if (needEnvelope)
            for (int k = 0; k < bins; ++k)
                meanAt(k, prefixKept_, &prefixCount_);

        // Prominence in nepers (ln of amplitude), law::focusDb of Focus: white noise yields almost no peaks above
        // 10 dB. A peak that was one a frame ago needs 4 dB less, so a partial near the threshold doesn't flicker.
        constexpr double kDbToNeper = 0.11512925464970229;
        const double thr = law::focusDb(focus) * kDbToNeper;
        const double held = 4.0 * kDbToNeper;
        const float floorPower = static_cast<float>(std::max(top * 1.0e-9, 1.0e-20));
        for (auto& x : tonal_)
            x = 0;
        for (auto& x : isPeak_)
            x = 0;
        count_ = 0;
        // Mark bins standing above the frame's floor and above two bins either side in a vectorisable pass,
        // then pack only the rare candidates 8 bytes at a time.
        const int first = std::max(kLobe + 1, lowest);
        const int last = bins - kLobe - 1;
        const float* __restrict pw = power_.data();
        unsigned char* __restrict cand = candidate_.data();
        for (int k = first; k < last; ++k) {
            const float p = pw[k];
            cand[k] = static_cast<unsigned char>((p > floorPower) & (p > pw[k + 1]) & (p > pw[k + 2]) &
                                                 (p >= pw[k - 1]) & (p >= pw[k - 2]));
        }
        int standing = 0;
        int ck = first;
        for (; ck + 8 <= last; ck += 8) {
            std::uint64_t word = 0;
            std::memcpy(&word, cand + ck, sizeof(word));
            if (word == 0)
                continue;
            for (int j = 0; j < 8; ++j)
                if (cand[ck + j] != 0)
                    standing_[static_cast<std::size_t>(standing++)] = ck + j;
        }
        for (; ck < last; ++ck)
            if (cand[ck] != 0)
                standing_[static_cast<std::size_t>(standing++)] = ck;

        for (int c = 0; c < standing && count_ < kMaxPartials; ++c) {
            const int k = standing_[static_cast<std::size_t>(c)];
            if (!needEnvelope)
                meanAt(k, prefixKept_, &prefixCount_);
            const auto i = static_cast<std::size_t>(k);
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
            part.lo = std::max(1, std::max(lowest, part.bin - kLobe)); // a lobe never takes bins from below the guard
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

        for (int k = 0; k < bins; ++k)
            prevReL_[static_cast<std::size_t>(k)] = reL[k];
        for (int k = 0; k < bins; ++k)
            prevImL_[static_cast<std::size_t>(k)] = imL[k];
        for (int k = 0; k < bins; ++k)
            prevReR_[static_cast<std::size_t>(k)] = reR[k];
        for (int k = 0; k < bins; ++k)
            prevImR_[static_cast<std::size_t>(k)] = imR[k];
        std::swap(wasPeak_, isPeak_);
    }

    int count() const noexcept HBA_NONBLOCKING { return count_; }
    const Partial& partial(int j) const noexcept HBA_NONBLOCKING { return partials_[static_cast<std::size_t>(j)]; }
    bool tonal(int k) const noexcept HBA_NONBLOCKING { return tonal_[static_cast<std::size_t>(k)] != 0; }
    const unsigned char* tonalBins() const noexcept HBA_NONBLOCKING { return tonal_.data(); }
    float power(int k) const noexcept HBA_NONBLOCKING { return power_[static_cast<std::size_t>(k)]; }
    // The log-mean level around bin k, in nepers: the spectral envelope Formant keeps.
    float envelope(int k) const noexcept HBA_NONBLOCKING {
        return floor_[static_cast<std::size_t>(std::clamp(k, 0, bins_ - 1))];
    }
    const std::vector<float>& envelopes() const noexcept HBA_NONBLOCKING { return floor_; }

  private:
    // floor_[k] = the mean of the log magnitudes in a window around bin k (wider as the bins rise, a sixth of an
    // octave: windowLo_, windowHi_), from prefix sums; with counts, only over the bins counted.
    void meanAt(int k, const std::vector<double>& sums, const std::vector<int>* counts) noexcept HBA_NONBLOCKING {
        const auto a = static_cast<std::size_t>(windowLo_[static_cast<std::size_t>(k)]);
        const auto b = static_cast<std::size_t>(windowHi_[static_cast<std::size_t>(k)]);
        const int n = counts != nullptr ? (*counts)[b] - (*counts)[a] : static_cast<int>(b - a);
        if (n > 0)
            floor_[static_cast<std::size_t>(k)] = static_cast<float>((sums[b] - sums[a]) / n);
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
    std::vector<int> windowLo_, windowHi_; // each bin's window for the floor, [lo, hi)
    std::vector<int> standing_;            // the bins that may be peaks, ascending
    std::vector<unsigned char> candidate_; // 1 where a bin stands above its floor and two neighbours either side
    std::vector<float> prevReL_, prevImL_, prevReR_, prevImR_;
    std::vector<unsigned char> tonal_, wasPeak_, isPeak_;
    std::vector<Partial> partials_;
};

// What overlap-adding keeps of a lobe moved a whole number of bins while its phase turns for a frequency `delta`
// bins from where the lobe now sits. Each grain is the Hann analysis times the Hann synthesis window
// (3/8 - cos/2 + cos2/8), so the level left is that window's transform at delta over its value at 0: 0.905 (-0.87 dB)
// half a bin off. A moved copy is played louder by its inverse, so every pitch it lands on keeps its level.
inline double grainKeeps(double delta) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(delta, -0.5, 0.5);
    if (std::abs(d) < 1.0e-9)
        return 1.0;
    const double d2 = d * d;
    const double pid = hba::dsp::kPi * d;
    return 4.0 * std::sin(pid) / (pid * (1.0 - d2) * (4.0 - d2));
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
    bool expressive = false;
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
        pull_.assign(static_cast<std::size_t>(law::kMaxTones), 0.0);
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
        const bool needEnvelope = std::clamp(s.formant, 0.0, 1.0) > 0.0 || s.hold;
        picker_.analyse(reL, imL, reR, imR, s.focus, s.guardBin, needEnvelope);
        collectSources(reL, imL, reR, imR, s.hold);
        const int copies = transport(s);
        place(copies, s);
        ++frames_;
        mergeAndWrite(reL, imL, reR, imR, s);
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
        } else if (holding_) {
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
            }
        } else if (settled()) {
            heldCount_ = 0;
            for (int j = 0; j < picker_.count(); ++j)
                held_[static_cast<std::size_t>(heldCount_++)] = capture(picker_.partial(j), reL, imL, reR, imR);
            std::copy(picker_.envelopes().begin(), picker_.envelopes().end(), heldEnvelope_.begin());
            holding_ = true;
        }
        if (holding_) {
            for (int j = 0; j < heldCount_; ++j)
                sources_[static_cast<std::size_t>(j)] = held_[static_cast<std::size_t>(j)];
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
        const double below = std::exp2(-span / 12.0);
        for (int i = 0; i < toneCount; ++i)
            toneMass_[static_cast<std::size_t>(i)] = 0.0;
        for (int i = 0; i < sourceCount_; ++i) {
            const Partial& p = sources_[static_cast<std::size_t>(i)].part;
            const double hz = static_cast<double>(p.hz);
            double total = law::kStay;
            const double lowest = hz * below;
            int t = toneCount > 0 ? firstToneFrom(*tones, toneCount, lowest) : 0;
            const int first = t;
            for (; t < toneCount; ++t) {
                const auto& tone = tones->tone[static_cast<std::size_t>(t)];
                const double d = law::semitonesBetween(hz, static_cast<double>(tone.hz));
                if (d > span)
                    break;
                const double pull = law::kernel(d, reach);
                pull_[static_cast<std::size_t>(t - first)] = pull;
                total += static_cast<double>(tone.weight) * pull;
            }
            const double m = static_cast<double>(p.mass) / total;
            for (int u = first; u < t; ++u) {
                const auto& tone = tones->tone[static_cast<std::size_t>(u)];
                toneMass_[static_cast<std::size_t>(u)] +=
                    m * static_cast<double>(tone.weight) * pull_[static_cast<std::size_t>(u - first)];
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
        // Spread's gains depend on the voice alone, so every copy of a voice takes the same.
        std::array<std::pair<double, double>, law::kMaxVoices + 1> pans{};
        for (int v = 0; v <= law::kMaxVoices; ++v)
            pans[static_cast<std::size_t>(v)] = law::panGains(law::voicePan(v, s.spread));

        for (auto& x : sumReL_)
            x = 0.0f;
        for (auto& x : sumImL_)
            x = 0.0f;
        for (auto& x : sumReR_)
            x = 0.0f;
        for (auto& x : sumImR_)
            x = 0.0f;
        for (auto& x : powL_)
            x = 0.0f;
        for (auto& x : powR_)
            x = 0.0f;
        for (auto& x : topL_)
            x = 0.0f;
        for (auto& x : topR_)
            x = 0.0f;
        arcCount_ = 0;

        double tonalEnergy = 0.0;
        int prevLo = 0;
        int c = 0;
        while (c < copies) {
            const int src = copies_[static_cast<std::size_t>(c)].source;
            int end = c;
            while (end < copies && copies_[static_cast<std::size_t>(end)].source == src)
                ++end;
            const Source& source = sources_[static_cast<std::size_t>(src)];
            const double hz = static_cast<double>(source.part.hz);
            while (prevLo < prevCount_ &&
                   prev_[static_cast<std::size_t>(prevLo)].bin < source.part.bin - PeakPicker::kLobe)
                ++prevLo;
            int lowest = bins_;
            int highest = 0;
            double shares = 0.0;
            double weighted = 0.0;
            // How long the partial has sounded: its longest-lived copy (at full Stack it has only its voices).
            double partialAge = 0.0;
            for (int k = c; k < end; ++k) {
                Copy& cp = copies_[static_cast<std::size_t>(k)];
                const Copy* before = followFrom(cp, prevLo);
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
                    const double toward =
                        (cp.towardHz == hz && hz >= 1.0e-3) ? 0.0 : law::semitonesBetween(hz, cp.towardHz) * morph;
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
                const double ratio = (cp.travelled == 0.0 && s.shiftSt == 0.0 && s.stretch == 0.0 && hz >= 1.0e-3)
                                         ? 1.0
                                         : law::playedRatio(hz, cp.travelled, 1.0, s.shiftSt, s.stretch, s.pivotHz);
                const double dfL = hz * (ratio * detune * driftL - 1.0);
                const double dfR = hz * (ratio / detune * driftR - 1.0);
                cp.thetaL = wrap((before != nullptr ? before->thetaL : 0.0) + turnPerHz * dfL);
                cp.shiftL = static_cast<int>(std::lround(dfL / binHz));
                cp.keepL = grainKeeps(dfL / binHz - cp.shiftL);
                // Without Detune or Drift both sides move alike, and each side's phase has turned alike since the
                // copy began: the right side is the left, bit for bit, and is not made again.
                if (sameBits(dfR, dfL)) {
                    cp.shiftR = cp.shiftL;
                    cp.keepR = cp.keepL;
                    cp.thetaR = before == nullptr || sameBits(before->thetaR, before->thetaL)
                                    ? cp.thetaL
                                    : wrap(before->thetaR + turnPerHz * dfR);
                } else {
                    cp.thetaR = wrap((before != nullptr ? before->thetaR : 0.0) + turnPerHz * dfR);
                    cp.shiftR = static_cast<int>(std::lround(dfR / binHz));
                    cp.keepR = grainKeeps(dfR / binHz - cp.shiftR);
                }
                cp.playedHz = hz * ratio;
                const double env = formant > 0.0 ? static_cast<double>(envelopeAt(envelope, cp.playedHz, binHz) -
                                                                       envelopeAt(envelope, hz, binHz))
                                                 : 0.0;
                cp.gain = cp.heard * (formant == 0.0 ? 1.0 : std::clamp(std::exp(formant * env), 0.1, 4.0));
                // Never apply a finger's gain in the feedback path: the echoes can
                // resolve into these tones again without getting louder each pass.
                if (s.expressive && s.tones) {
                    const int t = firstToneFrom(*s.tones, s.tones->count, cp.towardHz);
                    if (t < s.tones->count) {
                        const auto& dest = s.tones->tone[static_cast<std::size_t>(t)];
                        if (dest.hz == cp.towardHz)
                            cp.gain *= 1.0 + morph * (dest.gain - 1.0);
                    }
                }
                if (cp.voice > 0)
                    cp.gain *= law::shadeGain(law::semitonesBetween(cp.baseHz, cp.towardHz), s.shadeDb);
                const auto [panL, panR] = pans[static_cast<std::size_t>(std::clamp(cp.voice, 0, law::kMaxVoices))];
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
                    add(std::max(spans_[static_cast<std::size_t>(n)].lo, s.guardBin),
                        spans_[static_cast<std::size_t>(n)].hi, static_cast<float>(g));
                tonalEnergy += static_cast<double>(source.energy);
            }
            // Each copy is heard at its gain over the partial's amplitude spread across the shares (law::energyShare).
            const double each = std::sqrt(static_cast<double>(source.energy) / std::max(shares, 1.0e-30));
            for (int k = c; k < end; ++k) {
                const Copy& cp = copies_[static_cast<std::size_t>(k)];
                const double kept = source.part.lo + cp.shiftL >= s.guardBin
                                        ? 1.0
                                        : std::sqrt(keptAbove(source, cp.shiftL, s.guardBin));
                noteArc(cp, hz, each * kept);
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
    // `lo` is the first entry in `prev_` whose bin is >= cp.bin - kLobe (maintained monotonically across sources).
    const Copy* followFrom(const Copy& cp, int lo) const noexcept HBA_NONBLOCKING {
        const Copy* best = nullptr;
        double bestCost = 1.0e30;
        for (int k = lo; k < prevCount_; ++k) {
            const Copy& p = prev_[static_cast<std::size_t>(k)];
            if (p.bin > cp.bin + PeakPicker::kLobe)
                break;
            const double baseCost =
                0.01 * std::abs(static_cast<double>(p.bin - cp.bin)) + (p.voice != cp.voice ? 0.05 : 0.0);
            if (baseCost >= bestCost)
                continue;
            // Most copies head for the tone they headed for a frame ago, whose ratio's log is 0.
            const double ratio = cp.towardHz / std::max(p.towardHz, 1.0e-3);
            const double cost = std::abs(ratio == 1.0 ? 0.0 : std::log(ratio)) + baseCost;
            if (cost < bestCost) {
                bestCost = cost;
                best = &p;
                if (bestCost == 0.0)
                    break;
            }
        }
        return best;
    }

    static bool sameBits(double a, double b) noexcept HBA_NONBLOCKING {
        return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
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
        const double cosL = std::cos(cp.thetaL);
        const double sinL = std::sin(cp.thetaL);
        const bool alike = sameBits(cp.thetaR, cp.thetaL);
        const double cosR = alike ? cosL : std::cos(cp.thetaR);
        const double sinR = alike ? sinL : std::sin(cp.thetaR);
        const auto cL = static_cast<float>(cosL) * gainL;
        const auto sL = static_cast<float>(sinL) * gainL;
        const auto cR = static_cast<float>(cosR) * gainR;
        const auto sR = static_cast<float>(sinR) * gainR;
        if (cp.shiftL == cp.shiftR && source.part.lo + cp.shiftL >= 1 && source.part.hi + cp.shiftL <= bins_ - 2) {
            for (int k = source.part.lo; k <= source.part.hi; ++k) {
                const auto b = static_cast<std::size_t>(k - source.part.lo);
                const auto i = static_cast<std::size_t>(k + cp.shiftL);
                scrReL_[i] += source.reL[b] * cL - source.imL[b] * sL;
                scrImL_[i] += source.reL[b] * sL + source.imL[b] * cL;
                scrReR_[i] += source.reR[b] * cR - source.imR[b] * sR;
                scrImR_[i] += source.reR[b] * sR + source.imR[b] * cR;
            }
            return;
        }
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

    // Adds the scratch's bins [lo, hi], times g, to the sums.
    void add(int lo, int hi, float g) noexcept HBA_NONBLOCKING {
        addSide(lo, hi, g, scrReL_.data(), scrImL_.data(), sumReL_.data(), sumImL_.data(), powL_.data(), topL_.data(),
                topReL_.data(), topImL_.data());
        addSide(lo, hi, g, scrReR_.data(), scrImR_.data(), sumReR_.data(), sumImR_.data(), powR_.data(), topR_.data(),
                topReR_.data(), topImR_.data());
    }

    static void addSide(int lo, int hi, float g, const float* __restrict scrRe, const float* __restrict scrIm,
                        float* __restrict sumRe, float* __restrict sumIm, float* __restrict pow, float* __restrict top,
                        float* __restrict topRe, float* __restrict topIm) noexcept HBA_NONBLOCKING {
        for (int k = lo; k <= hi; ++k)
            accumulate(k, scrRe[k] * g, scrIm[k] * g, sumRe, sumIm, pow, top, topRe, topIm);
    }

    // One contribution to bin k: its amplitude to the bin's sum, its power to the bin's power, and the strongest
    // contribution's phase kept for a bin whose sum cancels. Selected, not branched: which contribution is the
    // strongest is as good as random bin to bin, and a loop of these runs several bins at once.
    static void accumulate(int k, float re, float im, float* __restrict sumRe, float* __restrict sumIm,
                           float* __restrict pow, float* __restrict top, float* __restrict topRe,
                           float* __restrict topIm) noexcept HBA_NONBLOCKING {
        const float p = re * re + im * im;
        sumRe[k] += re;
        sumIm[k] += im;
        pow[k] += p;
        const bool stronger = p > top[k];
        top[k] = stronger ? p : top[k];
        topRe[k] = stronger ? re : topRe[k];
        topIm[k] = stronger ? im : topIm[k];
    }

    // Merges the residual and settles every bin in one branchless pass per side: contributions from different
    // partials add as powers, so two that meet never cancel or double, and no intermediate arrays are written back.
    void mergeAndWrite(float* reL, float* imL, float* reR, float* imR, const MoveSettings& s) noexcept HBA_NONBLOCKING {
        const auto texture = static_cast<float>(std::clamp(s.texture, 0.0, 1.0));
        const unsigned char* __restrict tonal = picker_.tonalBins();
        double residual = 0.0;
        for (int k = 0; k < bins_; ++k)
            residual += tonal[k] == 0 ? static_cast<double>(picker_.power(k)) : 0.0;

        const int guard = std::clamp(s.guardBin, 0, bins_);
        mergeAndSettleRange(0, guard, tonal, s.belowGuard, sumReL_.data(), sumImL_.data(), powL_.data(), topL_.data(),
                            topReL_.data(), topImL_.data(), reL, imL);
        mergeAndSettleRange(guard, bins_, tonal, texture, sumReL_.data(), sumImL_.data(), powL_.data(), topL_.data(),
                            topReL_.data(), topImL_.data(), reL, imL);
        mergeAndSettleRange(0, guard, tonal, s.belowGuard, sumReR_.data(), sumImR_.data(), powR_.data(), topR_.data(),
                            topReR_.data(), topImR_.data(), reR, imR);
        mergeAndSettleRange(guard, bins_, tonal, texture, sumReR_.data(), sumImR_.data(), powR_.data(), topR_.data(),
                            topReR_.data(), topImR_.data(), reR, imR);

        if (s.binGain != nullptr) {
            const float* __restrict g = s.binGain;
            for (int k = 0; k < bins_; ++k) {
                const float gk = g[k];
                reL[k] *= gk;
                imL[k] *= gk;
                reR[k] *= gk;
                imR[k] *= gk;
            }
        }
        const double total = residual + tonalEnergy_;
        tonalShare_ = total > 1.0e-20 ? static_cast<float>(tonalEnergy_ / total) : 0.0f;
    }

    // One side's contiguous range [from, to) with a constant residual gain `t`, fused merge + settle.
    // Every load and the sqrt run unconditionally so the loop compiles to pure branchless SIMD.
    static void mergeAndSettleRange(int from, int to, const unsigned char* __restrict tonal, float t,
                                    const float* __restrict sumRe, const float* __restrict sumIm,
                                    const float* __restrict pow, const float* __restrict top,
                                    const float* __restrict topRe, const float* __restrict topIm, float* __restrict re,
                                    float* __restrict im) noexcept HBA_NONBLOCKING {
        if (from >= to)
            return;
        constexpr float kMaxF = std::numeric_limits<float>::max();
        if (t <= 0.0f) {
            for (int k = from; k < to; ++k) {
                const float p = pow[k];
                const float sumR = sumRe[k];
                const float sumI = sumIm[k];
                const float topR = topRe[k];
                const float topI = topIm[k];
                const float sumS = sumR * sumR + sumI * sumI;
                const float topS = topR * topR + topI * topI;
                const bool cancels = sumS < 0.01f * p;
                const float sr = cancels ? topR : sumR;
                const float si = cancels ? topI : sumI;
                const float sVal = cancels ? topS : sumS;
                const float safeS = sVal > 1.0e-30f ? sVal : 1.0f;
                const float root = std::sqrt(p / safeS);
                const float scale = (sVal == p && p <= kMaxF) ? 1.0f : (sVal > 1.0e-30f ? root : 0.0f);
                const bool silent = p <= 1.0e-30f;
                re[k] = silent ? 0.0f : sr * scale;
                im[k] = silent ? 0.0f : si * scale;
            }
            return;
        }
        for (int k = from; k < to; ++k) {
            const float rk = re[k] * t;
            const float mk = im[k] * t;
            const bool takes = tonal[k] == 0;
            const float r = takes ? rk : 0.0f;
            const float m = takes ? mk : 0.0f;
            const float rp = r * r + m * m;
            const float sumR = sumRe[k] + r;
            const float sumI = sumIm[k] + m;
            const float p = pow[k] + rp;
            const float tr0 = topRe[k];
            const float ti0 = topIm[k];
            const bool stronger = rp > top[k];
            const float topR = stronger ? r : tr0;
            const float topI = stronger ? m : ti0;
            const float sumS = sumR * sumR + sumI * sumI;
            const float topS = topR * topR + topI * topI;
            const bool cancels = sumS < 0.01f * p;
            const float sr = cancels ? topR : sumR;
            const float si = cancels ? topI : sumI;
            const float sVal = cancels ? topS : sumS;
            const float safeS = sVal > 1.0e-30f ? sVal : 1.0f;
            const float root = std::sqrt(p / safeS);
            const float scale = (sVal == p && p <= kMaxF) ? 1.0f : (sVal > 1.0e-30f ? root : 0.0f);
            const bool silent = p <= 1.0e-30f;
            re[k] = silent ? 0.0f : sr * scale;
            im[k] = silent ? 0.0f : si * scale;
        }
    }

    void noteArc(const Copy& cp, double hz, double level) noexcept HBA_NONBLOCKING {
        const Arc a{static_cast<float>(hz), static_cast<float>(cp.towardHz), static_cast<float>(cp.playedHz),
                    static_cast<float>(level * cp.gain)};
        if (arcCount_ < kMaxArcs) {
            arcs_[static_cast<std::size_t>(arcCount_++)] = a;
            if (arcCount_ == kMaxArcs)
                weakest_ = weakestArc();
            return;
        }
        if (a.level > arcs_[static_cast<std::size_t>(weakest_)].level) {
            arcs_[static_cast<std::size_t>(weakest_)] = a;
            weakest_ = weakestArc();
        }
    }

    // The first of the weakest arcs: the one a louder copy takes the place of. It changes only when an arc does.
    int weakestArc() const noexcept HBA_NONBLOCKING {
        int weakest = 0;
        for (int k = 1; k < kMaxArcs; ++k)
            if (arcs_[static_cast<std::size_t>(k)].level < arcs_[static_cast<std::size_t>(weakest)].level)
                weakest = k;
        return weakest;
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
    std::vector<double> pull_; // law::kernel of each tone within reach of the source transport() is sharing out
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
    int weakest_ = 0; // weakestArc(), while all kMaxArcs are taken
};

// Hears a sidechain's partials as a target's tones: each partial a tone, weighted by its level against the loudest.
class ToneListener {
  public:
    static constexpr int kMaxHeardTones = 160; // a sidechain's strongest; more is a wash, not a harmony
    void prepare(int fftSize, double sampleRate) { picker_.prepare(fftSize, sampleRate); }
    void reset() noexcept HBA_NONBLOCKING { picker_.reset(); }

    void listen(const float* reL, const float* imL, const float* reR, const float* imR, double focus,
                law::Tones& out) noexcept HBA_NONBLOCKING {
        picker_.analyse(reL, imL, reR, imR, focus, 0, false);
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
