// SPDX-License-Identifier: GPL-3.0-or-later
// A sound as the additive bank (hba/dsp/partial_engine.h) plays it, and the offline analysis that makes it.
//
// The model holds no audio: the bank reads the file beside it (PartialView::file) for each hit's verbatim attack.
// It is the file cut at its onsets into segments, each with a frame every `hop` file frames from its start. A frame
// holds, per slot, one partial's frequency and level per channel (a slot keeps one partial for its whole life, the
// partials with the most energy in the lowest slots), and the noisy part as each Bark band's power per channel and,
// for two channels, their correlation. A read never crosses an onset, so nothing of a hit sounds before it.
//
// The analysis (analysePartials) allocates and runs on a worker thread, never the audio thread. It is
// deterministic (the same file gives the same model, byte for byte) and stops when `cancelled()` returns true,
// checked once a frame. It reads the file from frame 0 to `frames`, at most kMaxAnalysedSeconds of it; a view's
// `first` is not used, as the bank keeps out of whatever lies outside [first, frames) as it plays (`reach`). A file
// above kAnalysisRateLimit is first halved (linear phase, no delay) until it is not, so its band ends near 20 kHz and
// a 384 kHz file costs what a 48 kHz one does. How, by measurement on hits and on tones (the numbers are in the
// tests):
// - Onsets: hba/dsp/sample_onsets.h's OnsetFinder, the one every sample engine uses.
// - Frames: one every kHopSeconds, each window centred on its time over the file inside its segment, so a hit's first
//   frames see only the hit. A window that would reach past the segment is squeezed into it, not cut (Framer::lay):
//   a cut one's step to 0 pulls the frequencies near an onset by up to 50 cents and reads as noise 10 to 30 dB under
//   every partial there. A squeezed frame's level is normalised by its own window, its frequency is read at its own
//   time between its measure and a neighbour's, and its noise is measured as its shorter half's lobe and sidelobes
//   would leak.
// - Windows: the shortest of 43, 85 and 171 ms Hann windows that parts the sound's partials by kCrowdBins, from their
//   spacing measured first on kSpacingFrames frames with the longest (or the file's pitch, where lower).
// - Partials: the peaks of that window and, where it is 43 ms, of the 85 ms one below kLongBelowHz, as 43 ms cannot
//   part a kick's tail from its own image below 0 Hz. A peak is a partial when it
//   stands kProminence over its lobe's valleys and kOverFloor over the spectrum around it, and its neighbours'
//   reassigned frequencies lean toward its own (a gliding partial's do, a noise peak's do not). Peaks are tracked
//   frame to frame (one frame's gap bridged); tracks under kMinTrackFrames are dropped; slots go to tracks by energy.
// - Noise: each band's power from a 21, 11 or 5 ms window (low, middle, high bands) over the bins no partial's main
//   lobe covers and no partial's sidelobes dominate, less those sidelobes, as a density across the band. The top
//   band reaches the analysis rate's Nyquist, so a hat keeps its air above 20 kHz.
#pragma once

#include <hba/dsp/bark_bands.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/partial_lanes.h>
#include <hba/dsp/sample_onsets.h>
#include <hba/dsp/sample_view.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numeric>
#include <vector>

namespace hba::dsp {

// The most partials the bank plays: the Partials row's maximum (hba/core/sample_engine_params.h).
inline constexpr int kPartialLimit = 256;

struct PartialModel {
    static constexpr int kBands = kBarkCount;

    struct Segment {
        std::size_t start = 0; // file frames, [start, end)
        std::size_t end = 0;
        int firstFrame = 0;
        int frameCount = 0;
        int onset = -1; // into `onsets`, or -1 for a segment that starts the file without one
        bool operator==(const Segment&) const = default;
    };

    double rate = 0.0;      // the file's rate
    std::size_t frames = 0; // file frames analysed
    int channels = 0;
    int hop = 0;   // file frames between frames
    int reach = 0; // file frames each side of its time a frame's windows saw (cut at its segment's ends)
    int slots = 0;
    float noiseTopHz = 0.0f;    // the top band's upper edge: half the analysis rate, at least the Bark table's 20 kHz
    float fundamentalHz = 0.0f; // 0 when the sound has no pitch
    float referenceHz = 0.0f;   // Inharmonic's pivot and Odd/Even's unit: the fundamental, else the strongest partial

    std::vector<Segment> segments;
    std::vector<std::size_t> onsets;  // file frames
    std::vector<float> hz;            // [frame * slots + slot], 0 where the slot is silent
    std::vector<float> amp;           // [(frame * slots + slot) * channels + channel], peak amplitude
    std::vector<std::int32_t> track;  // [frame * slots + slot], -1 where the slot is silent
    std::vector<float> steadyHz;      // [track]: the partial's pitch held still (Wobble 0)
    std::vector<std::uint16_t> order; // [track]: its harmonic number on referenceHz (Odd/Even)
    std::vector<float> noise;         // [(frame * kBands + band) * channels + channel], power
    std::vector<float> coherence;     // [frame * kBands + band], two channels only
    std::vector<float> onsetPhase;    // [onset * slots + slot]: turns of sine each slot starts an onset at

    int frameCount() const noexcept HBA_NONBLOCKING {
        return segments.empty() ? 0 : segments.back().firstFrame + segments.back().frameCount;
    }

    std::size_t bytes() const noexcept {
        return sizeof(*this) + segments.size() * sizeof(Segment) + onsets.size() * sizeof(std::size_t) +
               (hz.size() + amp.size() + steadyHz.size() + noise.size() + coherence.size() + onsetPhase.size()) *
                   sizeof(float) +
               track.size() * sizeof(std::int32_t) + order.size() * sizeof(std::uint16_t);
    }

    bool operator==(const PartialModel&) const = default;
};

// What the bank plays: the model, and the file it was analysed from as the caller plays it. The file's [first,
// frames), its loop and its octave levels bound every read, the verbatim attacks' and the model's alike; positions
// are the file's frames. `file` must be the file the model was made from: the bank checks its rate and channels and
// plays nothing where they differ, and past the model's last frame the partials and noise are silent.
struct PartialView {
    const PartialModel* model = nullptr;
    SampleView file;
};

inline bool matches(const PartialView& view) noexcept HBA_NONBLOCKING {
    return view.model != nullptr && view.model->rate == view.file.rate && view.model->channels == view.file.channels &&
           readable(view.file);
}

namespace partial {

// The analysis's caps: 30 s of a file (the densest stereo sound, 256 partials, takes about 3.3 s on one core and
// 24 MB of model: 187.5 frames a second of slots x (8 + 4 x channels) bytes plus the noise) and kPartialLimit slots.
inline constexpr double kMaxAnalysedSeconds = 30.0;
inline constexpr double kAnalysisRateLimit = 50000.0;

// Band b's lower edge (b = kBands: the top band's upper edge), in Hz.
inline double bandEdge(const PartialModel& m, std::size_t b) noexcept HBA_NONBLOCKING {
    return b >= static_cast<std::size_t>(PartialModel::kBands)
               ? std::max(kBarkEdgesHz.back(), static_cast<double>(m.noiseTopHz))
               : kBarkEdgesHz[b];
}

// The frames a read uses: global frames k0 and k1 mixed by t, inside one segment.
struct FrameRead {
    int segment = -1; // -1: no partials or noise here
    int k0 = 0;
    int k1 = 0;
    float t = 0.0f;
    bool verbatim = false; // inside the cut, but no analysis frame kept to it
};

// The segment holding `position` (the last starting at or before it), or -1 outside the model.
inline int segmentAt(const PartialModel& m, double position) noexcept HBA_NONBLOCKING {
    if (m.segments.empty() || !(position >= 0.0) || !(position < static_cast<double>(m.frames)))
        return -1;
    int lo = 0, hi = static_cast<int>(m.segments.size()) - 1;
    while (lo < hi) {
        const int mid = (lo + hi + 1) / 2;
        if (static_cast<double>(m.segments[static_cast<std::size_t>(mid)].start) <= position)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

// Reads the model at `position` in [lo, hi) (the loop, or the file's [first, end)) through the frames whose times
// lie in [lo, hi) and which saw nothing outside [first, end): between two such frames it mixes them, and short of
// one it holds the nearest. A loop narrower than a hop can hold the frames around its centre, but only if they
// too saw nothing outside [first, end). Otherwise the bank keeps its verbatim read. Nothing sounds outside
// [lo, hi) or the model.
inline FrameRead readFrames(const PartialModel& m, double position, double lo, double hi, double first,
                            double end) noexcept HBA_NONBLOCKING {
    FrameRead r;
    if (!(position >= lo && position < hi))
        return r;
    const int s = segmentAt(m, position);
    if (s < 0)
        return r;
    const auto& seg = m.segments[static_cast<std::size_t>(s)];
    if (seg.frameCount <= 0 || m.hop <= 0)
        return r;
    const double hop = static_cast<double>(m.hop);
    const double start = static_cast<double>(seg.start);
    const double x = (position - start) / hop;
    const int k = std::clamp(static_cast<int>(std::floor(x)), 0, seg.frameCount - 1);
    const double frac = std::clamp(x - static_cast<double>(k), 0.0, 1.0);
    // The usable frames are those from `ka` to `kb`: in [lo, hi), and seeing past neither first nor end.
    const double reach = static_cast<double>(m.reach);
    const double from = std::max(lo, start >= first ? lo : first + reach);
    const double upto = static_cast<double>(seg.end) <= end ? hi : std::min(hi, end - reach + 0.5);
    const int ka = std::max(0, static_cast<int>(std::ceil((from - start) / hop)));
    const int kb = std::min(seg.frameCount - 1, static_cast<int>(std::ceil((upto - start) / hop)) - 1);
    r.segment = s;
    if (ka > kb) {
        const auto clean = [&](int frame) {
            const double time = start + static_cast<double>(frame) * hop;
            return (start >= first || time >= first + reach) &&
                   (static_cast<double>(seg.end) <= end || time <= end - reach);
        };
        const int next = std::min(k + 1, seg.frameCount - 1);
        const bool left = clean(k), right = clean(next);
        if (!left && !right)
            return {.verbatim = true};
        r.k0 = seg.firstFrame + (left ? k : next);
        r.k1 = seg.firstFrame + (right ? next : k);
        r.t = r.k1 != r.k0 ? static_cast<float>(frac) : 0.0f;
    } else if (k < ka || k >= kb) {
        r.k0 = r.k1 = seg.firstFrame + std::clamp(k, ka, kb);
    } else {
        r.k0 = seg.firstFrame + k;
        r.k1 = r.k0 + 1;
        r.t = static_cast<float>(frac);
    }
    return r;
}

// The same, bounded by the view: its loop where `looped`, else its [first, frames).
inline FrameRead readFrames(const PartialModel& m, const SampleView& file, double position,
                            bool looped) noexcept HBA_NONBLOCKING {
    const double first = static_cast<double>(file.first), end = static_cast<double>(file.frames);
    if (!looped)
        return readFrames(m, position, first, end, first, end);
    const LoopSpan loop = loopSpan(file);
    return readFrames(m, position, loop.a, loop.b, first, end);
}

// One slot as read: its frequency, levels, track, the pitch it holds at Wobble 0 and its harmonic number.
struct SlotRead {
    float hz = 0.0f;
    float ampL = 0.0f;
    float ampR = 0.0f;
    float steadyHz = 0.0f;
    std::int32_t track = -1;
    int order = 1;
};

inline SlotRead readSlot(const PartialModel& m, const FrameRead& r, int slot) noexcept HBA_NONBLOCKING {
    SlotRead out;
    if (r.segment < 0 || slot < 0 || slot >= m.slots)
        return out;
    const auto slots = static_cast<std::size_t>(m.slots);
    const auto i0 = static_cast<std::size_t>(r.k0) * slots + static_cast<std::size_t>(slot);
    const auto i1 = static_cast<std::size_t>(r.k1) * slots + static_cast<std::size_t>(slot);
    const float h0 = m.hz[i0], h1 = m.hz[i1];
    const float t = r.t;
    out.hz = !(h0 > 0.0f) ? h1 : !(h1 > 0.0f) ? h0 : h0 + t * (h1 - h0);
    const auto c = static_cast<std::size_t>(m.channels);
    const float l0 = m.amp[i0 * c], l1 = m.amp[i1 * c];
    out.ampL = l0 + t * (l1 - l0);
    if (c == 2) {
        const float r0 = m.amp[i0 * c + 1], r1 = m.amp[i1 * c + 1];
        out.ampR = r0 + t * (r1 - r0);
    } else {
        out.ampR = out.ampL;
    }
    out.track = m.track[i0] >= 0 && (t < 0.5f || m.track[i1] < 0) ? m.track[i0] : m.track[i1];
    if (out.track >= 0) {
        out.steadyHz = m.steadyHz[static_cast<std::size_t>(out.track)];
        out.order = m.order[static_cast<std::size_t>(out.track)];
    } else {
        out.steadyHz = out.hz;
    }
    return out;
}

// The noisy part as read: each band's power per side and the sides' correlation.
struct NoiseRead {
    std::array<float, PartialModel::kBands> left{};
    std::array<float, PartialModel::kBands> right{};
    std::array<float, PartialModel::kBands> coherence{};
};

// Between frames a band's power moves geometrically, exact for an exponential decay (linear would sit above it).
inline float powerBetween(float p0, float p1, float t) noexcept HBA_NONBLOCKING {
    if (t == 0.0f || p0 == p1)
        return p0;
    if (!(p0 > 0.0f && p1 > 0.0f))
        return p0 + t * (p1 - p0);
    return p0 * fastExp2(t * (fastLog2(p1) - fastLog2(p0)));
}

inline void readNoise(const PartialModel& m, const FrameRead& r, NoiseRead& out) noexcept HBA_NONBLOCKING {
    for (auto& x : out.coherence)
        x = 1.0f;
    if (r.segment < 0) {
        for (std::size_t b = 0; b < out.left.size(); ++b)
            out.left[b] = out.right[b] = 0.0f;
        return;
    }
    const auto c = static_cast<std::size_t>(m.channels);
    const auto b0 = static_cast<std::size_t>(r.k0) * PartialModel::kBands;
    const auto b1 = static_cast<std::size_t>(r.k1) * PartialModel::kBands;
    const float t = r.t;
    for (std::size_t b = 0; b < PartialModel::kBands; ++b) {
        out.left[b] = powerBetween(m.noise[(b0 + b) * c], m.noise[(b1 + b) * c], t);
        if (c == 2) {
            out.right[b] = powerBetween(m.noise[(b0 + b) * c + 1], m.noise[(b1 + b) * c + 1], t);
            const float q0 = m.coherence[b0 + b], q1 = m.coherence[b1 + b];
            out.coherence[b] = q0 + t * (q1 - q0);
        } else {
            out.right[b] = out.left[b];
        }
    }
}

namespace analysis {

inline constexpr double kHopSeconds = 0.00533;
inline constexpr double kShortWindowSeconds = 0.0427;
inline constexpr double kLongWindowSeconds = 0.0853;
inline constexpr double kLongBelowHz = 160.0; // partials under this come from the long window
inline constexpr double kLongestWindowSeconds = 0.1707;
// Partials closer than this many bins of a window are not parted by it: its floor and reassignment tests then fail
// (measured on saws: 4.7 bins part, 3.4 do not).
inline constexpr double kCrowdBins = 4.5;
// A partial's image below 0 Hz pulls its reassigned frequency until it lies this many bins of the window away
// (measured on a 55 Hz sine near its onset: 4.7 bins pull it 10 cents).
inline constexpr double kImageBins = 6.0;
inline constexpr int kSpacingFrames = 16;        // frames the spacing is measured on, spread over the file
inline constexpr double kSpacingFloorDb = -40.0; // partials counted toward it: within this of a frame's strongest
inline constexpr std::array<double, 3> kBandWindowSeconds{0.0213, 0.0107, 0.00533};
inline constexpr std::array<double, 2> kBandWindowSplitHz{400.0, 2000.0};
inline constexpr double kHighestPartial = 0.475; // of the analysis rate
inline constexpr double kLowestPartialHz = 20.0;
inline constexpr int kMaxFft = 8192;
inline constexpr int kMinTrackFrames = 3;
inline constexpr float kProminence = 10.0f;       // a peak's power over its lobe's higher valley
inline constexpr float kAgreeBins = 0.25f;        // its neighbours reassign to within this of its frequency
inline constexpr float kFloorAmplitude = 1.0e-5f; // -100 dBFS
inline constexpr float kRelativeFloorDb = -80.0f; // under the frame's strongest peak
inline constexpr double kMainLobeBins = 2.0;      // a Hann window's main lobe, each side, in its own bins
inline constexpr float kOverFloor = 31.6f;        // a peak's power over its neighbourhood's quietest quarter
inline constexpr int kFloorSpanBins = 12;         // that neighbourhood, each side
inline constexpr double kLeakShare = 0.1;         // a bin whose partials' leakage is more of it says nothing of noise
inline constexpr double kOnsetQuerySeconds = 1.0; // what one OnsetFinder query covers

inline int pow2Near(double samples) {
    const double l = std::log2(std::max(samples, 1.0));
    return 1 << std::clamp(static_cast<int>(std::lround(l)), 6, 13);
}

// A 63-tap linear-phase half-band low-pass (Kaiser, beta 8): flat to 0.21 of the input rate, -80 dB from 0.29.
inline const std::array<double, 63>& halfband() {
    static const std::array<double, 63> taps = [] {
        std::array<double, 63> h{};
        const auto bessel = [](double x) {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k) {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;
            }
            return sum;
        };
        double total = 0.0;
        for (int i = 0; i < 63; ++i) {
            const double n = static_cast<double>(i - 31);
            const double sinc = n == 0.0 ? 0.5 : std::sin(0.5 * kPi * n) / (kPi * n);
            const double r = n / 32.0;
            h[static_cast<std::size_t>(i)] = sinc * bessel(8.0 * std::sqrt(std::max(0.0, 1.0 - r * r))) / bessel(8.0);
            total += h[static_cast<std::size_t>(i)];
        }
        for (auto& v : h)
            v /= total;
        return h;
    }();
    return taps;
}

// Half the rate, no delay: output j is the filtered input at 2j.
inline std::vector<float> halve(const std::vector<float>& x) {
    const auto& h = halfband();
    const auto n = static_cast<long>(x.size());
    std::vector<float> out(static_cast<std::size_t>((n + 1) / 2));
    for (long j = 0; j < static_cast<long>(out.size()); ++j) {
        double acc = 0.0;
        for (long i = -31; i <= 31; ++i) {
            const long at = 2 * j + i;
            if (at >= 0 && at < n)
                acc += h[static_cast<std::size_t>(i + 31)] * static_cast<double>(x[static_cast<std::size_t>(at)]);
        }
        out[static_cast<std::size_t>(j)] = static_cast<float>(acc);
    }
    return out;
}

// A Hann window's power at `d` of its own bins from a sine's frequency, relative to the sine's peak bin.
inline double hannLeak(double d) {
    const double a = std::abs(d);
    if (a < 1.0e-9)
        return 1.0;
    if (std::abs(a - 1.0) < 1.0e-9)
        return 0.25;
    const double s = std::sin(kPi * a) / (kPi * a) / (1.0 - a * a);
    return s * s;
}

// The same past its main lobe without the zeros between its sidelobes: what a squeezed window (Framer::lay) leaks,
// whose sidelobes fall as a Hann's do but not on its grid.
inline double hannLeakBound(double d) {
    const double a = std::abs(d);
    if (a < 2.0)
        return hannLeak(a);
    const double s = 1.0 / (kPi * a * (a * a - 1.0));
    return s * s;
}

struct Peak {
    float hz = 0.0f;
    std::array<float, 2> amp{};
    float power = 0.0f;
    float phase = 0.0f; // turns of sine at the frame's centre (first frames of a segment only)
    float when = 0.0f;  // analysis samples from the frame's centre to its window's centre of energy
    float parts = 0.0f; // the lowest frequency its window holds apart from its image below 0 Hz
};

struct Track {
    int segment = 0;
    int first = 0; // global frame
    bool atOnset = false;
    float phase = 0.0f;
    std::vector<float> hz, a0, a1, when, parts;
    int gap = 0;
    double energy = 0.0;
    float steady = 0.0f;
    int slot = -1;
    int last() const { return first + static_cast<int>(hz.size()) - 1; }
};

// A Hann window and its derivative, laid zero-phase: sample `centre` of the signal lands on index 0.
struct Framer {
    int length = 0;
    std::vector<float> w, dw;
    std::vector<float> used, dUsed; // the window the last fill laid, by index (0 where it laid none)
    int lobe = 0;                   // the length of the Hann whose main lobe the last one's is as wide as
    double centroid = 0.0;          // samples from `centre` to the last one's centre of energy
    void make(int n) {
        length = n;
        w.assign(static_cast<std::size_t>(n), 0.0f);
        dw.assign(static_cast<std::size_t>(n), 0.0f);
        for (int i = 0; i < n; ++i) {
            const double phase = kPi * (static_cast<double>(i) + 0.5) / static_cast<double>(n);
            w[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(phase) * std::sin(phase));
            dw[static_cast<std::size_t>(i)] = static_cast<float>(kPi / static_cast<double>(n) * std::sin(2.0 * phase));
        }
        used = w;
        dUsed = dw;
    }

    // Lays the window over [lo, hi) round `centre` into used and dUsed; returns how many samples it covers. Whole
    // where it fits; where it would reach past either end it is squeezed, not cut: each half spans only what lies on
    // its side, a half shorter than an eighth of the window moving the peak inward. A cut Hann steps from near 1 to 0,
    // and that step's slow sidelobes pull the frequencies it reassigns and read as noise beside every partial. A
    // squeezed window's peak is as narrow as its span makes it, standing on a skirt as wide as its shorter half's.
    int lay(long centre, long lo, long hi) {
        const int half = length / 2;
        if (centre - half >= lo && centre + half <= hi) {
            used = w;
            dUsed = dw;
            lobe = length;
            centroid = 0.0;
            return length;
        }
        for (std::size_t i = 0; i < used.size(); ++i)
            used[i] = dUsed[i] = 0.0f;
        lobe = 0;
        centroid = 0.0;
        if (hi <= lo)
            return 0;
        const long least = std::max(1L, std::min(static_cast<long>(half) / 4, (hi - lo) / 2));
        long peak = centre;
        if (peak < lo + least)
            peak = lo + least;
        if (peak > hi - least)
            peak = hi - least;
        const long rise = std::max(0L, std::min(peak - lo, peak - (centre - half)));
        const long fall = std::max(0L, std::min(hi - peak, centre + half - peak));
        double energy = 0.0, moment = 0.0;
        const auto put = [&](long at, double value, double slope) {
            const long i = at - (centre - half);
            if (i >= 0 && i < length) {
                used[static_cast<std::size_t>(i)] = static_cast<float>(value);
                dUsed[static_cast<std::size_t>(i)] = static_cast<float>(slope);
                energy += value * value;
                moment += value * value * static_cast<double>(at - centre);
            }
        };
        for (long t = 0; t < rise; ++t) {
            const double a = 0.5 * kPi * (static_cast<double>(t) + 0.5) / static_cast<double>(rise);
            put(peak - rise + t, std::sin(a) * std::sin(a), 0.5 * kPi / static_cast<double>(rise) * std::sin(2.0 * a));
        }
        for (long t = 0; t < fall; ++t) {
            const double a = 0.5 * kPi * (static_cast<double>(t) + 0.5) / static_cast<double>(fall);
            put(peak + t, std::cos(a) * std::cos(a), -0.5 * kPi / static_cast<double>(fall) * std::sin(2.0 * a));
        }
        lobe = static_cast<int>(2 * std::min(rise, fall));
        centroid = energy > 0.0 ? moment / energy : 0.0;
        return static_cast<int>(rise + fall);
    }

    // Fills h (and d) with the signal under the window laid over [lo, hi) and the file; returns the window's energy
    // and, in `inside`, how many samples it covers.
    double fill(const std::vector<float>& x, long centre, long lo, long hi, float* h, float* d, int& inside) {
        double squares = 0.0;
        const int half = length / 2;
        inside = lay(centre, std::max(lo, 0L), std::min(hi, static_cast<long>(x.size())));
        for (int i = 0; i < length; ++i) {
            const long at = centre - half + i;
            const auto slot = static_cast<std::size_t>((i - half + length) % length);
            const auto ui = static_cast<std::size_t>(i);
            const float v = used[ui] != 0.0f ? x[static_cast<std::size_t>(at)] : 0.0f;
            squares += static_cast<double>(used[ui]) * used[ui];
            h[slot] = v * used[ui];
            if (d != nullptr)
                d[slot] = v * dUsed[ui];
        }
        return squares;
    }
};

// One window's spectra of a frame, each channel's windowed signal (h) and with the window's derivative (d).
struct Spectrum {
    int n = 0;
    double squares = 0.0;
    int inside = 0;
    int lobe = 0;      // Framer::lobe of the window taken
    double when = 0.0; // its Framer::centroid
    std::unique_ptr<RealFft<kMaxFft>> fft;
    Framer framer;
    std::array<std::vector<float>, 2> reH, imH, reD, imD;

    void make(int length) {
        n = length;
        fft = std::make_unique<RealFft<kMaxFft>>();
        fft->prepare(length);
        framer.make(length);
        for (std::size_t c = 0; c < 2; ++c)
            for (auto* v : {&reH[c], &imH[c], &reD[c], &imD[c]})
                v->assign(static_cast<std::size_t>(length / 2 + 1), 0.0f);
    }

    // Both channels' spectra around `centre`, the signal outside [lo, hi) silent; with the derivative when `reassign`.
    void take(const std::vector<std::vector<float>>& x, long centre, long lo, long hi, bool reassign,
              std::vector<float>& a, std::vector<float>& b, std::vector<float>& sRe, std::vector<float>& sIm) {
        const auto channels = x.size();
        if (reassign) {
            for (std::size_t c = 0; c < channels; ++c) {
                squares = framer.fill(x[c], centre, lo, hi, a.data(), b.data(), inside);
                fft->forwardStereo(a.data(), b.data(), reH[c].data(), imH[c].data(), reD[c].data(), imD[c].data(),
                                   sRe.data(), sIm.data());
            }
        } else {
            squares = framer.fill(x[0], centre, lo, hi, a.data(), nullptr, inside);
            if (channels == 2)
                framer.fill(x[1], centre, lo, hi, b.data(), nullptr, inside);
            else
                std::fill(b.begin(), b.begin() + n, 0.0f);
            fft->forwardStereo(a.data(), b.data(), reH[0].data(), imH[0].data(), reH[1].data(), imH[1].data(),
                               sRe.data(), sIm.data());
        }
        lobe = framer.lobe;
        when = framer.centroid;
    }

    double power(std::size_t c, std::size_t k) const {
        return static_cast<double>(reH[c][k]) * reH[c][k] + static_cast<double>(imH[c][k]) * imH[c][k];
    }
};

// The partials standing in spectrum `s` between fLo and fHi (Hz, at analysis rate ar), added to `out`; with each
// one's phase at the frame's centre when `phase` (under the window `s.framer` last laid).
inline void findPeaks(const Spectrum& s, std::size_t channels, double ar, double fLo, double fHi, bool phase,
                      std::vector<float>& power, std::vector<float>& ifHz, std::vector<Peak>& out) {
    if (!(s.squares > 1.0e-9) || s.inside <= 8)
        return;
    const auto n = static_cast<std::size_t>(s.n);
    const auto bins = n / 2;
    for (std::size_t kb = 0; kb <= bins; ++kb) {
        double p = 0.0, cross = 0.0;
        for (std::size_t c = 0; c < channels; ++c) {
            const double xr = s.reH[c][kb], xi = s.imH[c][kb];
            p += xr * xr + xi * xi;
            cross += static_cast<double>(s.imD[c][kb]) * xr - static_cast<double>(s.reD[c][kb]) * xi;
        }
        power[kb] = static_cast<float>(p);
        ifHz[kb] = p > 1.0e-30
                       ? static_cast<float>((kTwoPi * static_cast<double>(kb) / static_cast<double>(n) - cross / p) *
                                            ar / kTwoPi)
                       : -1.0f;
    }
    const double binHz = ar / static_cast<double>(n);
    const double norm = 4.0 / (static_cast<double>(n) * s.squares);
    const double widen = static_cast<double>(s.n) / static_cast<double>(s.inside);
    const int lobeReach = std::clamp(static_cast<int>(std::ceil(kMainLobeBins * widen)) + 1, 3, 12);
    const double resolutionHz = kMainLobeBins * widen * binHz;
    const auto kLo =
        static_cast<std::size_t>(std::max(2.0, std::ceil(std::max({fLo, kLowestPartialHz, resolutionHz}) / binHz)));
    const auto kHi = static_cast<std::size_t>(
        std::max(0.0, std::min(static_cast<double>(bins) - 2.0, std::ceil(fHi / binHz) - 1.0)));
    const float agree = kAgreeBins * static_cast<float>(binHz);
    for (std::size_t kb = kLo; kb <= kHi; ++kb) {
        const float p = power[kb];
        if (!(p > power[kb - 1] && p >= power[kb + 1]))
            continue;
        std::size_t l = kb, r = kb;
        while (l > 1 && kb - l < static_cast<std::size_t>(lobeReach) && power[l - 1] < power[l])
            --l;
        while (r + 1 < bins && r - kb < static_cast<std::size_t>(lobeReach) && power[r + 1] < power[r])
            ++r;
        if (!(p > kProminence * std::max(power[l], power[r])))
            continue;
        {
            // The neighbourhood's floor: the lower quarter of the bins beside the main lobe.
            std::array<float, 2 * kFloorSpanBins> near{};
            std::size_t count = 0;
            const auto reach = static_cast<std::size_t>(std::ceil(kMainLobeBins * widen));
            const std::size_t from = kb > reach + kFloorSpanBins ? kb - reach - kFloorSpanBins : 1;
            for (std::size_t j = from; j + reach < kb && count < near.size(); ++j)
                near[count++] = power[j];
            for (std::size_t j = kb + reach + 1;
                 j <= std::min(bins, kb + reach + kFloorSpanBins) && count < near.size(); ++j)
                near[count++] = power[j];
            if (count >= 4) {
                const auto quarter = static_cast<std::ptrdiff_t>(count / 4);
                std::nth_element(near.begin(), near.begin() + quarter,
                                 near.begin() + static_cast<std::ptrdiff_t>(count));
                if (!(p > kOverFloor * near[static_cast<std::size_t>(quarter)]))
                    continue;
            }
        }
        const float f = ifHz[kb];
        if (!(f >= static_cast<float>(std::max(fLo, kLowestPartialHz)) && f < static_cast<float>(fHi)))
            continue;
        // Each neighbour reassigns toward the peak: onto its frequency (a steady partial) or between it and the
        // neighbour's own bin (a gliding one); noise's neighbours scatter.
        const auto centreHz = [binHz](std::size_t k) { return static_cast<float>(static_cast<double>(k) * binHz); };
        if (!(std::abs(f - centreHz(kb)) <= static_cast<float>(binHz)))
            continue;
        const float below = ifHz[kb - 1], above = ifHz[kb + 1];
        if (!(below >= std::min(centreHz(kb - 1), f) - agree && below <= f + agree && above >= f - agree &&
              above <= std::max(centreHz(kb + 1), f) + agree))
            continue;
        Peak pk;
        pk.hz = f;
        pk.power = p;
        pk.when = static_cast<float>(s.when);
        pk.parts = static_cast<float>(0.5 * kImageBins * ar / static_cast<double>(std::max(1, s.lobe)));
        for (std::size_t c = 0; c < channels; ++c) {
            double e = 0.0;
            for (std::size_t j = l; j <= r; ++j)
                e += s.power(c, j);
            pk.amp[c] = static_cast<float>(std::sqrt(e * norm));
        }
        if (std::max(pk.amp[0], pk.amp[1]) < kFloorAmplitude)
            continue;
        if (phase) {
            // The phase at the frame's centre: the bin's, less the window's own at the peak's offset from the bin
            // centre over the part of the window inside; of a cosine, then as a sine.
            const std::size_t c = channels == 2 && pk.amp[1] > pk.amp[0] ? 1 : 0;
            const double theta =
                kTwoPi * (static_cast<double>(f) / ar - static_cast<double>(kb) / static_cast<double>(n));
            double wr = 0.0, wi = 0.0;
            for (int i = 0; i < s.n; ++i) {
                const double m = static_cast<double>(i - s.n / 2);
                wr += s.framer.used[static_cast<std::size_t>(i)] * std::cos(theta * m);
                wi += s.framer.used[static_cast<std::size_t>(i)] * std::sin(theta * m);
            }
            const double phi =
                std::atan2(static_cast<double>(s.imH[c][kb]), static_cast<double>(s.reH[c][kb])) - std::atan2(wi, wr);
            pk.phase = static_cast<float>(phi / kTwoPi + 0.25);
        }
        out.push_back(pk);
    }
}

} // namespace analysis
} // namespace partial

enum class PartialAnalysis : std::uint8_t { done, cancelled, empty };

// Analyses `file` into `model`, replacing it. Returns `empty` (and an empty model) for a file with no frames, no
// channel or a rate outside 1 kHz..1 MHz, and `cancelled` (and an empty model) once `cancelled()` returns true.
template <typename Cancelled>
PartialAnalysis analysePartials(const SampleView& file, PartialModel& model, Cancelled&& cancelled) {
    namespace pa = partial::analysis;
    model = PartialModel{};
    const bool usable = file.channels >= 1 && file.channels <= 2 && file.frames > 0 && file.rate >= 1000.0 &&
                        file.rate <= 1.0e6 && file.channel[0] != nullptr &&
                        (file.channels == 1 || file.channel[1] != nullptr);
    if (!usable)
        return PartialAnalysis::empty;
    const auto stop = [&] {
        model = PartialModel{};
        return PartialAnalysis::cancelled;
    };

    const int channels = file.channels;
    const auto ch = static_cast<std::size_t>(channels);
    const double rate = file.rate;
    const auto frames = static_cast<std::size_t>(
        std::min(static_cast<double>(file.frames), std::floor(partial::kMaxAnalysedSeconds * rate)));
    model.rate = rate;
    model.frames = frames;
    model.channels = channels;

    // The analysis signal, halved until its rate is under kAnalysisRateLimit.
    std::vector<std::vector<float>> x(ch);
    for (std::size_t c = 0; c < ch; ++c) {
        x[c].resize(frames);
        for (std::size_t i = 0; i < frames; ++i) {
            const float v = file.channel[c][i];
            x[c][i] = std::isfinite(v) ? v : 0.0f;
        }
    }
    int factor = 1;
    while (rate / factor > partial::kAnalysisRateLimit) {
        for (auto& c : x)
            c = pa::halve(c);
        factor *= 2;
        if (cancelled())
            return stop();
    }
    const double ar = rate / factor;
    const int hopA = std::max(1, static_cast<int>(std::lround(ar * pa::kHopSeconds)));
    model.hop = hopA * factor;
    const double topHz = pa::kHighestPartial * ar;
    model.noiseTopHz = static_cast<float>(std::max(kBarkEdgesHz.back(), 0.5 * ar));

    // Onsets, as every sample engine finds them.
    {
        SampleView whole;
        whole.channel = file.channel;
        whole.channels = channels;
        whole.first = 0;
        whole.frames = frames;
        whole.rate = rate;
        OnsetFinder finder;
        finder.prepare();
        const double query = std::max(1.0, std::floor(pa::kOnsetQuerySeconds * rate));
        double from = -1.0;
        while (from < static_cast<double>(frames) - 1.0) {
            const double to = std::min(static_cast<double>(frames) - 1.0, from + query);
            const double at = finder.next(whole, from, to);
            if (at == OnsetFinder::kNone) {
                from = to;
            } else {
                model.onsets.push_back(static_cast<std::size_t>(at));
                from = at;
            }
            if (cancelled())
                return stop();
        }
    }

    // Segments between onsets.
    {
        int firstFrame = 0;
        const auto add = [&](std::size_t start, std::size_t end, int onset) {
            PartialModel::Segment seg;
            seg.start = start;
            seg.end = end;
            seg.firstFrame = firstFrame;
            seg.frameCount = static_cast<int>((end - start + static_cast<std::size_t>(model.hop) - 1) /
                                              static_cast<std::size_t>(model.hop));
            seg.onset = onset;
            firstFrame += seg.frameCount;
            model.segments.push_back(seg);
        };
        if (model.onsets.empty() || model.onsets.front() > 0)
            add(0, model.onsets.empty() ? frames : model.onsets.front(), -1);
        for (std::size_t i = 0; i < model.onsets.size(); ++i)
            add(model.onsets[i], i + 1 < model.onsets.size() ? model.onsets[i + 1] : frames, static_cast<int>(i));
    }
    const int frameTotal = model.frameCount();
    const auto frameAt = [&](const PartialModel::Segment& seg, int k, long& lo, long& hi) {
        lo = static_cast<long>((seg.start + static_cast<std::size_t>(factor) - 1) / static_cast<std::size_t>(factor));
        hi = static_cast<long>((seg.end + static_cast<std::size_t>(factor) - 1) / static_cast<std::size_t>(factor));
        return std::lround((static_cast<double>(seg.start) + static_cast<double>(k) * model.hop) / factor);
    };

    // The windows: the shortest that parts the partials (below kLongBelowHz the long one, for the shortest), from the
    // partials' spacing: the lower quarter of the frames' median spacing between neighbours.
    const int longestLength = std::min(pa::kMaxFft, pa::pow2Near(ar * pa::kLongestWindowSeconds));
    double spacing = file.pitchHz > 0.0f ? static_cast<double>(file.pitchHz) : 1.0e9;
    {
        pa::Spectrum probe;
        probe.make(longestLength);
        std::vector<double> medians;
        for (int i = 0; i < pa::kSpacingFrames; ++i) {
            const auto at = static_cast<std::size_t>((static_cast<double>(i) + 0.5) / pa::kSpacingFrames *
                                                     static_cast<double>(frames));
            const int s = partial::segmentAt(model, static_cast<double>(at));
            if (s < 0)
                continue;
            const auto& seg = model.segments[static_cast<std::size_t>(s)];
            long lo = 0, hi = 0;
            const int k =
                std::min(seg.frameCount - 1, static_cast<int>((at - seg.start) / static_cast<std::size_t>(model.hop)));
            const long centre = frameAt(seg, k, lo, hi);
            std::vector<float> a(pa::kMaxFft), d(pa::kMaxFft), sRe(pa::kMaxFft), sIm(pa::kMaxFft);
            std::vector<float> power(pa::kMaxFft / 2 + 1), ifHz(pa::kMaxFft / 2 + 1);
            std::vector<pa::Peak> found;
            probe.take(x, centre, lo, hi, true, a, d, sRe, sIm);
            pa::findPeaks(probe, ch, ar, 0.0, topHz, false, power, ifHz, found);
            float strongest = 0.0f;
            for (const auto& pk : found)
                strongest = std::max(strongest, pk.amp[0] + pk.amp[1]);
            std::vector<double> hz;
            for (const auto& pk : found)
                if (pk.amp[0] + pk.amp[1] >= strongest * std::pow(10.0f, pa::kSpacingFloorDb / 20.0f))
                    hz.push_back(static_cast<double>(pk.hz));
            if (hz.size() < 3)
                continue;
            std::sort(hz.begin(), hz.end());
            std::vector<double> gaps;
            for (std::size_t j = 1; j < hz.size(); ++j)
                gaps.push_back(hz[j] - hz[j - 1]);
            std::nth_element(gaps.begin(), gaps.begin() + static_cast<std::ptrdiff_t>(gaps.size() / 2), gaps.end());
            medians.push_back(gaps[gaps.size() / 2]);
            if (cancelled())
                return stop();
        }
        if (!medians.empty()) {
            std::sort(medians.begin(), medians.end());
            spacing = std::min(spacing, medians[medians.size() / 4]);
        }
    }
    const auto parts = [&](int length) { return spacing >= pa::kCrowdBins * ar / static_cast<double>(length); };
    const int shortest = pa::pow2Near(ar * pa::kShortWindowSeconds);
    const int middle = pa::pow2Near(ar * pa::kLongWindowSeconds);
    const int window = parts(shortest) ? shortest : parts(middle) ? middle : longestLength;
    const bool lowPitch = window != shortest;
    const int longLength = lowPitch ? window : middle;
    const int shortLength = window;
    model.reach = longLength / 2 * factor + 31 * (factor - 1); // and each halving's 63 taps
    const double splitHz = lowPitch ? 0.0 : pa::kLongBelowHz;
    pa::Spectrum shortS, longS;
    shortS.make(shortLength);
    if (splitHz > 0.0)
        longS.make(longLength);
    std::array<pa::Spectrum, 3> bandS;
    for (std::size_t i = 0; i < 3; ++i)
        bandS[i].make(std::min(shortLength, pa::pow2Near(ar * pa::kBandWindowSeconds[i])));
    std::array<int, PartialModel::kBands> bandWindow{};
    for (std::size_t b = 0; b < PartialModel::kBands; ++b)
        bandWindow[b] = kBarkCentersHz[b] < pa::kBandWindowSplitHz[0]   ? 0
                        : kBarkCentersHz[b] < pa::kBandWindowSplitHz[1] ? 1
                                                                        : 2;
    std::vector<float> a(pa::kMaxFft), d(pa::kMaxFft), sRe(pa::kMaxFft), sIm(pa::kMaxFft);
    std::vector<float> power(pa::kMaxFft / 2 + 1), ifHz(pa::kMaxFft / 2 + 1);

    // The partials of every frame.
    std::vector<std::vector<pa::Peak>> peaks(static_cast<std::size_t>(frameTotal));
    for (const auto& seg : model.segments) {
        for (int k = 0; k < seg.frameCount; ++k) {
            if (cancelled())
                return stop();
            long lo = 0, hi = 0;
            const long centre = frameAt(seg, k, lo, hi);
            std::vector<pa::Peak> found, low;
            shortS.take(x, centre, lo, hi, true, a, d, sRe, sIm);
            pa::findPeaks(shortS, ch, ar, 0.0, topHz, k == 0, power, ifHz, found);
            if (splitHz > 0.0) {
                // Below the split the long window's partials, and the short window's where the long one has none
                // within the short window's lobe (a partial gliding too fast for the long window).
                longS.take(x, centre, lo, hi, true, a, d, sRe, sIm);
                pa::findPeaks(longS, ch, ar, 0.0, splitHz, k == 0, power, ifHz, low);
                const double lobeHz = pa::kMainLobeBins * ar / shortLength * shortLength / std::max(1, shortS.inside);
                found.erase(std::remove_if(found.begin(), found.end(),
                                           [&](const pa::Peak& pk) {
                                               if (pk.hz >= splitHz)
                                                   return false;
                                               for (const auto& q : low)
                                                   if (std::abs(q.hz - pk.hz) < lobeHz)
                                                       return true;
                                               return false;
                                           }),
                            found.end());
                found.insert(found.end(), low.begin(), low.end());
            }
            float strongest = 0.0f;
            for (const auto& pk : found)
                strongest = std::max(strongest, pk.amp[0] * pk.amp[0] + pk.amp[1] * pk.amp[1]);
            const float relative = strongest * std::pow(10.0f, pa::kRelativeFloorDb / 10.0f);
            found.erase(std::remove_if(found.begin(), found.end(),
                                       [relative](const pa::Peak& pk) {
                                           return pk.amp[0] * pk.amp[0] + pk.amp[1] * pk.amp[1] < relative;
                                       }),
                        found.end());
            std::stable_sort(found.begin(), found.end(), [](const pa::Peak& p, const pa::Peak& q) {
                return p.amp[0] * p.amp[0] + p.amp[1] * p.amp[1] > q.amp[0] * q.amp[0] + q.amp[1] * q.amp[1];
            });
            if (found.size() > static_cast<std::size_t>(2 * kPartialLimit))
                found.resize(static_cast<std::size_t>(2 * kPartialLimit));
            peaks[static_cast<std::size_t>(seg.firstFrame + k)] = std::move(found);
        }
    }

    // Tracks, segment by segment.
    const double trackBinHz = ar / static_cast<double>(shortLength);
    std::vector<pa::Track> tracks;
    for (std::size_t s = 0; s < model.segments.size(); ++s) {
        const auto& seg = model.segments[s];
        std::vector<std::size_t> active;
        for (int k = 0; k < seg.frameCount; ++k) {
            const int frame = seg.firstFrame + k;
            const auto& here = peaks[static_cast<std::size_t>(frame)];
            struct Pair {
                float cost;
                std::size_t track, peak;
            };
            std::vector<Pair> pairs;
            for (std::size_t ti = 0; ti < active.size(); ++ti) {
                const auto& t = tracks[active[ti]];
                float predicted = t.hz.back();
                if (t.hz.size() >= 2) {
                    const float slope = t.hz.back() - t.hz[t.hz.size() - 2];
                    predicted +=
                        std::clamp(slope * static_cast<float>(1 + t.gap), -0.15f * predicted, 0.15f * predicted);
                }
                const float tolerance = std::max(predicted < splitHz ? 0.375f * static_cast<float>(trackBinHz)
                                                                     : 0.75f * static_cast<float>(trackBinHz),
                                                 0.06f * predicted);
                for (std::size_t pi = 0; pi < here.size(); ++pi) {
                    const float delta = std::abs(here[pi].hz - predicted);
                    if (delta < tolerance)
                        pairs.push_back({delta / tolerance, ti, pi});
                }
            }
            std::stable_sort(pairs.begin(), pairs.end(), [](const Pair& p, const Pair& q) { return p.cost < q.cost; });
            std::vector<char> trackTaken(active.size(), 0), peakTaken(here.size(), 0);
            for (const auto& pr : pairs) {
                if (trackTaken[pr.track] || peakTaken[pr.peak])
                    continue;
                trackTaken[pr.track] = 1;
                peakTaken[pr.peak] = 1;
                auto& t = tracks[active[pr.track]];
                const auto& pk = here[pr.peak];
                if (t.gap > 0) {
                    t.hz.push_back(0.5f * (t.hz.back() + pk.hz));
                    t.a0.push_back(0.5f * (t.a0.back() + pk.amp[0]));
                    t.a1.push_back(0.5f * (t.a1.back() + pk.amp[1]));
                    t.when.push_back(0.5f * (t.when.back() + pk.when));
                    t.parts.push_back(std::max(t.parts.back(), pk.parts));
                }
                t.hz.push_back(pk.hz);
                t.a0.push_back(pk.amp[0]);
                t.a1.push_back(pk.amp[1]);
                t.when.push_back(pk.when);
                t.parts.push_back(pk.parts);
                t.gap = 0;
            }
            std::vector<std::size_t> still;
            for (std::size_t ti = 0; ti < active.size(); ++ti)
                if (trackTaken[ti] || ++tracks[active[ti]].gap <= 1)
                    still.push_back(active[ti]);
            for (std::size_t pi = 0; pi < here.size(); ++pi) {
                if (peakTaken[pi])
                    continue;
                pa::Track t;
                t.segment = static_cast<int>(s);
                t.first = frame;
                t.atOnset = k == 0 && seg.onset >= 0;
                t.phase = here[pi].phase;
                t.hz.push_back(here[pi].hz);
                t.a0.push_back(here[pi].amp[0]);
                t.a1.push_back(here[pi].amp[1]);
                t.when.push_back(here[pi].when);
                t.parts.push_back(here[pi].parts);
                tracks.push_back(std::move(t));
                still.push_back(tracks.size() - 1);
            }
            active = std::move(still);
        }
    }
    tracks.erase(std::remove_if(tracks.begin(), tracks.end(),
                                [](const pa::Track& t) { return static_cast<int>(t.hz.size()) < pa::kMinTrackFrames; }),
                 tracks.end());
    if (cancelled())
        return stop();

    // A squeezed window too short to hold a partial apart from its image below 0 Hz reads it pulled: such a frame takes
    // the frequency of the track's nearest frame that does.
    for (auto& t : tracks) {
        const std::vector<float> measured = t.hz;
        const std::size_t n = measured.size();
        const auto held = [&](std::size_t at) { return measured[at] >= t.parts[at]; };
        for (std::size_t i = 0; i < n; ++i) {
            if (held(i))
                continue;
            for (std::size_t away = 1; away < n; ++away) {
                if (i + away < n && held(i + away)) {
                    t.hz[i] = measured[i + away];
                    break;
                }
                if (away <= i && held(i - away)) {
                    t.hz[i] = measured[i - away];
                    break;
                }
            }
        }
    }

    // A squeezed window gives the frequency where its energy lies, not at its frame's time: a sweep near an onset
    // reads late. Such a frame is read at its own time between its measure and the neighbour's on the time's other
    // side; never beyond the two, so a steady partial's small errors are not stretched.
    for (auto& t : tracks) {
        const std::vector<float> measured = t.hz;
        const std::size_t n = measured.size();
        for (std::size_t i = 0; i < n; ++i) {
            const double ti = static_cast<double>(t.when[i]);
            const bool before = ti > 0.0 && i > 0, after = ti < 0.0 && i + 1 < n;
            if (!before && !after)
                continue;
            const std::size_t j = before ? i - 1 : i + 1;
            const double tj = (static_cast<double>(j) - static_cast<double>(i)) * static_cast<double>(hopA) +
                              static_cast<double>(t.when[j]);
            if (!(before ? tj < 0.0 : tj > 0.0))
                continue;
            const double fi = measured[i], fj = measured[j];
            t.hz[i] = static_cast<float>(fi + (fj - fi) * ti / (ti - tj));
        }
    }

    for (auto& t : tracks) {
        double logSum = 0.0;
        for (std::size_t i = 0; i < t.hz.size(); ++i) {
            const double e = 0.5 * (static_cast<double>(t.a0[i]) * t.a0[i] + static_cast<double>(t.a1[i]) * t.a1[i]);
            t.energy += e;
            logSum += e * std::log2(static_cast<double>(t.hz[i]));
        }
        t.steady = t.energy > 0.0 ? static_cast<float>(std::exp2(logSum / t.energy)) : t.hz.front();
    }

    // Slots, the most energy first.
    std::vector<std::size_t> byEnergy(tracks.size());
    std::iota(byEnergy.begin(), byEnergy.end(), std::size_t{0});
    std::stable_sort(byEnergy.begin(), byEnergy.end(), [&](std::size_t p, std::size_t q) {
        if (tracks[p].energy != tracks[q].energy)
            return tracks[p].energy > tracks[q].energy;
        if (tracks[p].first != tracks[q].first)
            return tracks[p].first < tracks[q].first;
        return tracks[p].hz.front() < tracks[q].hz.front();
    });
    std::vector<std::vector<char>> busy;
    int slots = 0;
    for (const auto ti : byEnergy) {
        auto& t = tracks[ti];
        const auto& seg = model.segments[static_cast<std::size_t>(t.segment)];
        const int from = std::max(seg.firstFrame, t.first - 1);
        const int to = std::min(seg.firstFrame + seg.frameCount - 1, t.last() + 1);
        for (int s = 0; s < kPartialLimit; ++s) {
            if (s == static_cast<int>(busy.size()))
                busy.emplace_back(static_cast<std::size_t>(frameTotal), 0);
            auto& lane = busy[static_cast<std::size_t>(s)];
            bool free = true;
            for (int f = from; f <= to && free; ++f)
                free = lane[static_cast<std::size_t>(f)] == 0;
            if (!free)
                continue;
            for (int f = from; f <= to; ++f)
                lane[static_cast<std::size_t>(f)] = 1;
            t.slot = s;
            slots = std::max(slots, s + 1);
            break;
        }
    }

    // The fundamental: the file's, else the highest pitch whose harmonics hold most of the partials' energy.
    double totalEnergy = 0.0;
    for (const auto& t : tracks)
        if (t.slot >= 0)
            totalEnergy += t.energy;
    const auto harmonic = [](double hz, double f0) {
        const double r = hz / f0;
        const double n = std::round(r);
        return n >= 1.0 && n <= 40.0 && std::abs(1200.0 * std::log2(r / n)) < 30.0 ? n : 0.0;
    };
    float f0 = file.pitchHz >= 20.0f && file.pitchHz <= 5000.0f ? file.pitchHz : 0.0f;
    if (f0 == 0.0f && totalEnergy > 0.0) {
        std::vector<std::pair<double, double>> scores;
        double best = 0.0;
        for (double c = 25.0; c <= 2000.0; c *= std::exp2(1.0 / 48.0)) {
            double e = 0.0;
            for (const auto& t : tracks)
                if (t.slot >= 0 && harmonic(t.steady, c) > 0.0)
                    e += t.energy;
            scores.push_back({c, e});
            best = std::max(best, e);
        }
        double chosen = 0.0;
        for (const auto& [c, e] : scores)
            if (e >= 0.92 * best)
                chosen = c;
        if (chosen > 0.0 && best >= 0.6 * totalEnergy) {
            double num = 0.0, den = 0.0;
            for (const auto& t : tracks) {
                const double n = t.slot >= 0 ? harmonic(t.steady, chosen) : 0.0;
                if (n > 0.0) {
                    num += t.energy * std::log2(t.steady / n);
                    den += t.energy;
                }
            }
            f0 = static_cast<float>(den > 0.0 ? std::exp2(num / den) : chosen);
        }
    }
    model.fundamentalHz = f0;
    float reference = f0;
    if (!(reference > 0.0f))
        for (const auto ti : byEnergy)
            if (tracks[ti].slot >= 0) {
                reference = tracks[ti].steady;
                break;
            }
    model.referenceHz = reference;

    // The frames.
    model.slots = slots;
    const auto slotCount = static_cast<std::size_t>(slots);
    const auto cells = static_cast<std::size_t>(frameTotal) * slotCount;
    model.hz.assign(cells, 0.0f);
    model.amp.assign(cells * ch, 0.0f);
    model.track.assign(cells, -1);
    model.onsetPhase.assign(model.onsets.size() * slotCount, 0.0f);
    for (std::size_t o = 0; o < model.onsets.size(); ++o)
        for (int s = 0; s < slots; ++s)
            model.onsetPhase[o * slotCount + static_cast<std::size_t>(s)] = partial::PartialLanes::defaultPhase(s);
    std::int32_t id = 0;
    for (auto& t : tracks) {
        if (t.slot < 0)
            continue;
        model.steadyHz.push_back(t.steady);
        model.order.push_back(static_cast<std::uint16_t>(
            reference > 0.0f ? std::clamp(static_cast<int>(std::lround(t.steady / reference)), 1, 65535) : 1));
        const auto& seg = model.segments[static_cast<std::size_t>(t.segment)];
        const auto put = [&](int frame, float hzValue, float l, float r) {
            const auto cell = static_cast<std::size_t>(frame) * slotCount + static_cast<std::size_t>(t.slot);
            model.hz[cell] = hzValue;
            model.amp[cell * ch] = l;
            if (ch == 2)
                model.amp[cell * 2 + 1] = r;
            model.track[cell] = id;
        };
        if (t.first > seg.firstFrame)
            put(t.first - 1, t.hz.front(), 0.0f, 0.0f);
        for (std::size_t i = 0; i < t.hz.size(); ++i)
            put(t.first + static_cast<int>(i), t.hz[i], t.a0[i], ch == 2 ? t.a1[i] : t.a0[i]);
        if (t.last() < seg.firstFrame + seg.frameCount - 1)
            put(t.last() + 1, t.hz.back(), 0.0f, 0.0f);
        if (t.atOnset && seg.onset >= 0)
            model.onsetPhase[static_cast<std::size_t>(seg.onset) * slotCount + static_cast<std::size_t>(t.slot)] =
                t.phase;
        ++id;
    }

    // The noisy part: each band's density from the bins away from the frame's partials (their main lobes left out,
    // their sidelobes taken off), from the band's own window, else the short window's finer bins, else the nearest
    // bands' but no more than the band holds beyond its partials (so a comb too dense to see between keeps none);
    // times the band's width.
    model.noise.assign(static_cast<std::size_t>(frameTotal) * PartialModel::kBands * ch, 0.0f);
    if (ch == 2)
        model.coherence.assign(static_cast<std::size_t>(frameTotal) * PartialModel::kBands, 1.0f);
    pa::Spectrum& fine = shortS;
    for (const auto& seg : model.segments) {
        for (int k = 0; k < seg.frameCount; ++k) {
            if (cancelled())
                return stop();
            long lo = 0, hi = 0;
            const long centre = frameAt(seg, k, lo, hi);
            const auto f = static_cast<std::size_t>(seg.firstFrame + k);
            std::array<std::array<double, 2>, PartialModel::kBands> density{};
            std::array<double, PartialModel::kBands> cross{};
            std::array<bool, PartialModel::kBands> known{};
            bool fineTaken = false;
            const auto measure = [&](const pa::Spectrum& s, std::size_t b) {
                if (!(s.squares > 1.0e-9) || s.inside <= 8)
                    return false;
                const double bin = ar / s.n;
                const double norm = 2.0 / (static_cast<double>(s.n) * s.squares);
                // A squeezed window's skirt is left out and taken off as its shorter half's lobe and sidelobes.
                const double ownBins = static_cast<double>(s.n) / static_cast<double>(std::max(1, s.lobe));
                const auto k0 = static_cast<std::size_t>(std::max(1.0, std::ceil(partial::bandEdge(model, b) / bin)));
                const auto k1 = static_cast<std::size_t>(
                    std::min(static_cast<double>(s.n / 2) + 1.0,
                             std::ceil(std::min(partial::bandEdge(model, b + 1), 0.5 * ar) / bin)));
                int count = 0;
                std::array<double, 2> sum{};
                double cr = 0.0;
                for (std::size_t kb = k0; kb < k1; ++kb) {
                    const double hzBin = static_cast<double>(kb) * bin;
                    bool masked = false;
                    std::array<double, 2> leak{};
                    for (std::size_t sl = 0; sl < slotCount && !masked; ++sl) {
                        const auto cell = f * slotCount + sl;
                        const double ph = model.hz[cell];
                        if (!(ph > 0.0) || !(model.amp[cell * ch] > 0.0f || model.amp[cell * ch + ch - 1] > 0.0f))
                            continue;
                        const double dist = std::abs(hzBin - ph) / (bin * ownBins);
                        if (dist < pa::kMainLobeBins) {
                            masked = true;
                            break;
                        }
                        if (dist > 40.0)
                            continue;
                        const double r =
                            (s.lobe == s.n ? pa::hannLeak(dist) : pa::hannLeakBound(dist)) / (3.0 * ownBins);
                        for (std::size_t c = 0; c < ch; ++c) {
                            const double amp = model.amp[cell * ch + c];
                            leak[c] += amp * amp * r;
                        }
                    }
                    if (masked)
                        continue;
                    bool dominated = false;
                    for (std::size_t c = 0; c < ch; ++c)
                        dominated = dominated || leak[c] > pa::kLeakShare * s.power(c, kb) * norm;
                    if (dominated)
                        continue;
                    ++count;
                    for (std::size_t c = 0; c < ch; ++c)
                        sum[c] += std::max(0.0, s.power(c, kb) * norm - leak[c]);
                    if (ch == 2)
                        cr += (static_cast<double>(s.reH[0][kb]) * s.reH[1][kb] +
                               static_cast<double>(s.imH[0][kb]) * s.imH[1][kb]) *
                              norm;
                }
                if (count == 0)
                    return false;
                const double width = static_cast<double>(k1 - k0) / count;
                for (std::size_t c = 0; c < ch; ++c)
                    density[b][c] = sum[c] * width;
                cross[b] = cr * width;
                return true;
            };
            for (std::size_t wi = 0; wi < 3; ++wi)
                bandS[wi].take(x, centre, lo, hi, false, a, d, sRe, sIm);
            for (std::size_t b = 0; b < PartialModel::kBands; ++b) {
                known[b] = measure(bandS[static_cast<std::size_t>(bandWindow[b])], b);
                if (!known[b] && fine.n > bandS[static_cast<std::size_t>(bandWindow[b])].n) {
                    if (!fineTaken) {
                        fine.take(x, centre, lo, hi, false, a, d, sRe, sIm);
                        fineTaken = true;
                    }
                    known[b] = measure(fine, b);
                }
            }
            for (std::size_t b = 0; b < PartialModel::kBands; ++b) {
                if (known[b])
                    continue;
                // The nearest measured bands' power density (per Hz), the lower of the two.
                double best = -1.0;
                std::array<double, 2> pick{};
                for (std::size_t o = 1; o < PartialModel::kBands && best < 0.0; ++o)
                    for (const long nb : {static_cast<long>(b) - static_cast<long>(o), static_cast<long>(b + o)}) {
                        if (nb < 0 || nb >= static_cast<long>(PartialModel::kBands) ||
                            !known[static_cast<std::size_t>(nb)])
                            continue;
                        const auto n = static_cast<std::size_t>(nb);
                        const double width = partial::bandEdge(model, n + 1) - partial::bandEdge(model, n);
                        const double total = density[n][0] + density[n][ch - 1];
                        if (best < 0.0 || total / width < best) {
                            best = total / width;
                            for (std::size_t c = 0; c < ch; ++c)
                                pick[c] = density[n][c] / width;
                        }
                    }
                if (best >= 0.0) {
                    const double top = std::min(partial::bandEdge(model, b + 1), 0.5 * ar);
                    const double width = std::max(0.0, top - partial::bandEdge(model, b));
                    if (!fineTaken) {
                        fine.take(x, centre, lo, hi, false, a, d, sRe, sIm);
                        fineTaken = true;
                    }
                    const double bin = ar / fine.n;
                    const double norm = 2.0 / (static_cast<double>(fine.n) * std::max(fine.squares, 1.0e-30));
                    const auto k0 =
                        static_cast<std::size_t>(std::max(1.0, std::ceil(partial::bandEdge(model, b) / bin)));
                    const auto k1 =
                        static_cast<std::size_t>(std::min(static_cast<double>(fine.n / 2) + 1.0, std::ceil(top / bin)));
                    for (std::size_t c = 0; c < ch; ++c) {
                        double held = 0.0;
                        for (std::size_t kb = k0; kb < k1; ++kb)
                            held += fine.power(c, kb) * norm;
                        for (std::size_t sl = 0; sl < slotCount; ++sl) {
                            const auto cell = f * slotCount + sl;
                            const double ph = model.hz[cell];
                            if (ph >= partial::bandEdge(model, b) && ph < top)
                                held -= 0.5 * static_cast<double>(model.amp[cell * ch + c]) * model.amp[cell * ch + c];
                        }
                        density[b][c] = std::clamp(pick[c] * width, 0.0, std::max(0.0, held));
                    }
                }
            }
            for (std::size_t b = 0; b < PartialModel::kBands; ++b) {
                for (std::size_t c = 0; c < ch; ++c)
                    model.noise[(f * PartialModel::kBands + b) * ch + c] = static_cast<float>(density[b][c]);
                if (ch == 2) {
                    const double pl = density[b][0], pr = density[b][1];
                    const double q = known[b] && pl > 0.0 && pr > 0.0 ? cross[b] / std::sqrt(pl * pr) : 1.0;
                    model.coherence[f * PartialModel::kBands + b] = static_cast<float>(std::clamp(q, -1.0, 1.0));
                }
            }
        }
    }
    return PartialAnalysis::done;
}

inline PartialAnalysis analysePartials(const SampleView& file, PartialModel& model) {
    return analysePartials(file, model, [] { return false; });
}

} // namespace hba::dsp
