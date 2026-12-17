// SPDX-License-Identifier: GPL-3.0-or-later
// Spectral: a phase vocoder over the stored file (hba/dsp/sample_view.h has the calls every sample engine shares).
// Nothing is stored per file: each frame is read where the head will be when it sounds, its bins shaped, its phases
// carried on from the frame before (peak-locked), and the frames overlap-added.
//
// A frame is about kSpectralFrameSeconds long (spectral_law.h), Hann-windowed for analysis and synthesis, a new one
// every quarter of it. It reads the file at the played pitch (view.rate / rate x pitchRatio file frames a sample),
// centred where the head will be at its middle. Its peaks are found and each bin turned with its peak (identity
// phase locking): the turn carries the peak's phase on by its frequency over the hop, less what the read itself
// moved, so a head moving at the read's own speed leaves every phase as the file has it and the frames add back to
// the file exactly. A peak's frequency comes from the frame alone (the time-derivative window), so a held head
// (step 0) sustains, and a head that turns, jumps or crawls is read right however far it moved. Overlapping frames
// are divided by what their windows sum to where they read in step and by the root of their squares' sum where they
// do not (noise, Fill), between the two by how alike the samples just finished show them to be, so a stretch, a
// freeze and Fill keep the level. Each reading is reached along a raised cosine over the hop it plays in (an eighth
// of it where the frames hold new sound), so the level never turns a corner.
//
// Hits keep their attacks (sample_onsets.h): where the engine starts and where the head will cross an onset, the
// frames stop following the head and read the file at the played pitch through the onset with every phase its own
// (a phase reset), so the attack is the file's; they go back to the head once kAttackHoldSeconds of it has played
// and the frames that read it have passed (a stretch holds where the attack ended until the head gets there). Where
// the head moves at another speed than the read, frames before an onset stop short of it, falling over the attack's
// lead, and the attack's frames rise over the same lead, so nothing of a hit sounds before it and a stretch leaves a
// gap before a hit rather than an early copy of it (backwards, the attack is the hit's body read down to its onset:
// the frames before it stop kAttackHoldSeconds + kAttackFadeSeconds short, over the fade). From the start position
// nothing before it is read. A head that stays (step 0) holds what is where it is: frames read on to an onset's lead
// and hold there, and one on an onset (closer than the lead, or than a whole frame fits between the start and it)
// plays the attack and holds what follows it.
//
// Low, High, Comb, Formant, Sift, Blur and Fill (spectral_law.h) act on every frame, attacks included, in that order.
// Every row, the pitch and the head's step are read when a frame is made (every hop, a quarter frame) and kept for
// it: the frames' overlap crosses from one value to the next, so nothing is smoothed further and nothing steps. A
// jump of the head crosses over in the overlap: the frames already made play out as those from where the head is now
// come in. A wrap at the loop is no jump, and a loop, start or end that moves never moves a frame already made. In a
// loop longer than a frame, the frames following the head read wholly inside it, held against its end or its start
// where they would cross the seam or a ping-pong loop's turn, their phases carried on; an attack's frames read the
// file as it is and cross the seam crossed over (kSampleCrossSeconds either side), so no frame holds a step a loop of
// whole periods would not. A loop shorter than a frame reads only itself, round it or mirrored, as Granular's grains
// do.
//
// Above kSpectralInnerRateLimit the frames are made at a half, a quarter or an eighth of the output rate and
// interpolated up (a Kaiser-windowed sinc reaching kInterpolationHalf samples either side, made that far ahead so
// nothing is late): what is heard is under 20 kHz either way, and a 192 kHz voice costs what a 48 kHz one does. A
// one-frame call does the per-sample work only, the frame due at that sample included.
#pragma once

#include <hba/dsp/grain_law.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/random.h>
#include <hba/dsp/sample_onsets.h>
#include <hba/dsp/sample_reader.h>
#include <hba/dsp/sample_view.h>
#include <hba/dsp/spectral_envelope.h>
#include <hba/dsp/spectral_law.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

namespace hba::dsp {

class SpectralEngine {
  public:
    struct Params {
        double fill = 0.0;
        double blur = 0.0;
        double sift = 0.0;
        double low = kSpectralLowestHz;   // Hz
        double high = kSpectralHighestHz; // Hz
        double comb = 0.0;
        double formant = 0.0; // semitones
    };

    // What the editor draws: where the newest frame reads, and its spectrum.
    static constexpr int kReportBands = 48;
    struct Report {
        float position = 0.0f;                   // file frames: the newest frame's middle
        float span = 0.0f;                       // file frames it reads either side of it
        float coherence = 1.0f;                  // how alike the frames sounding are: 1 in step, 0 noise
        bool attack = false;                     // the newest frame reads an attack (or the start) as the file has it
        int frameSize = 0;                       // samples at the engine's own rate
        std::array<float, kReportBands> level{}; // dB re a full-scale sine, the newest frame's output at reportHz(i)
    };

    // The frequency of the report's band i: kSpectralLowestHz to kSpectralHighestHz, evenly in log frequency.
    static double reportHz(int i) noexcept HBA_NONBLOCKING {
        return kSpectralLowestHz *
               std::pow(kSpectralHighestHz / kSpectralLowestHz, static_cast<double>(i) / (kReportBands - 1));
    }

    static constexpr int kInterpolationHalf = 16;

    void prepare(double maxRate) {
        (void)maxRate;
        fft_ = std::make_unique<RealFft<kSpectralMaxFrame>>();
        constexpr auto n = static_cast<std::size_t>(kSpectralMaxFrame);
        constexpr auto bins = n / 2 + 1;
        for (auto* v : {&window_, &slope_, &mask_, &xl_, &xr_, &ta_, &tb_, &scratchRe_, &scratchIm_, &yl_, &yr_})
            v->assign(n, 0.0f);
        for (auto* v : {&numL_, &numR_, &den_, &squares_, &powers_, &heard_, &heardSquares_})
            v->assign(2 * n, 0.0f);
        for (auto* v :
             {&lRe_,     &lIm_,     &rRe_,     &rIm_,   &dlRe_,    &dlIm_,       &drRe_,      &drIm_,    &power_,
              &gain_,    &turn_,    &holdL_,   &holdR_, &unitLRe_, &unitLIm_,    &unitRRe_,   &unitRIm_, &stepLRe_,
              &stepLIm_, &stepRRe_, &stepRIm_, &lastL_, &lastR_,   &peakStepRe_, &peakStepIm_})
            v->assign(bins, 0.0f);
        region_.assign(bins, 0);
        peaks_.assign(bins, 0);
        peakTurn_.assign(bins, 0.0);
        peakSift_.assign(bins, 1.0);
        historyL_.assign(2 * kInterpolationHalf, 0.0f);
        historyR_.assign(2 * kInterpolationHalf, 0.0f);
        buildInterpolation();
        buildRotations();
        reader_.prepare();
        finder_.prepare(4096);
        size_ = 0;
        started_ = false;
    }

    void start(const SampleView& view, const SampleHead& head, double rate,
               std::uint32_t seed) noexcept HBA_NONBLOCKING {
        (void)view;
        started_ = false;
        if (fft_ == nullptr || !(rate > 0.0) || !std::isfinite(rate) || !std::isfinite(head.position))
            return;
        decimation_ = spectralDecimation(rate);
        const int n = spectralFrameSize(rate / decimation_);
        if (n != size_) {
            size_ = n;
            fft_->prepare(n);
            for (int j = 0; j < n; ++j) {
                const double x = 2.0 * kPi * j / n;
                window_.data()[j] = static_cast<float>(0.5 - 0.5 * std::cos(x));
                slope_.data()[j] = static_cast<float>(kPi / n * std::sin(x));
            }
        }
        hop_ = size_ / kSpectralOverlap;
        bins_ = size_ / 2 + 1;
        ringMask_ = 2 * size_ - 1;
        for (int i = 0; i < 2 * size_; ++i)
            numL_.data()[i] = numR_.data()[i] = den_.data()[i] = squares_.data()[i] = powers_.data()[i] =
                heard_.data()[i] = heardSquares_.data()[i] = 0.0f;
        for (int k = 0; k < bins_; ++k) {
            turn_.data()[k] = holdL_.data()[k] = holdR_.data()[k] = 0.0f;
            unitLRe_.data()[k] = unitRRe_.data()[k] = 1.0f;
            unitLIm_.data()[k] = unitRIm_.data()[k] = lastL_.data()[k] = lastR_.data()[k] = 0.0f;
            // A quarter of k turns: a bin's centre over a hop.
            const auto [cs, sn] = rotation(static_cast<float>(2.0 * kPi * k / kSpectralOverlap));
            stepLRe_.data()[k] = stepRRe_.data()[k] = cs;
            stepLIm_.data()[k] = stepRIm_.data()[k] = sn;
        }
        for (int i = 0; i < 2 * kInterpolationHalf; ++i)
            historyL_.data()[i] = historyR_.data()[i] = 0.0f;
        finder_.reset();
        random_.seed(seed * 2654435761u + 0x2545F491u);
        inner_ = out_ = coherenceAt_ = 0;
        // Voices started together make their frames in different blocks: the seed places each one's frames in the
        // hop, consecutive seeds evenly (the golden ratio's multiples).
        const double place = static_cast<double>(seed) * 0.6180339887498949;
        nextFrame_ = std::min<std::int64_t>(hop_ - 1, static_cast<std::int64_t>((place - std::floor(place)) * hop_));
        dir_ = readDirection(head);
        headU_ = expectU_ = startU_ = dir_ * head.position;
        startCutU_ = startU_;
        unwrap_ = 0.0;
        lastAnchor_ = lastT_ = 0.0;
        floorU_ = heardU_ = -std::numeric_limits<double>::infinity();
        settled_ = false;
        lastContent_ = 0.0;
        coherenceSpan_ = hop_;
        track_ = Track{};
        coherence_ = coherenceFrom_ = 1.0;
        lastHopPower_ = 0.0;
        hasLast_ = primed_ = false;
        turnZero_ = true;
        report_ = Report{};
        report_.frameSize = size_;
        started_ = true;
    }

    void render(const SampleView& view, const SampleHead& head, double rate, double pitchRatio, const Params& params,
                float* left, float* right, int frames) noexcept HBA_NONBLOCKING {
        const SampleReader::SeamScope seams(reader_);
        for (int i = 0; i < frames; ++i) {
            left[i] = 0.0f;
            if (right != nullptr)
                right[i] = 0.0f;
        }
        if (!started_ || !readable(view) || !(rate > 0.0) || !std::isfinite(rate) || frames <= 0 ||
            !std::isfinite(head.position) || !std::isfinite(head.step))
            return;
        const Call c = call(view, head, rate, pitchRatio, params, right == nullptr);
        if (!primed_) {
            primed_ = true;
            beginTrack(c, startU_, 0.0, true, false);
            // One frame under the samples before the first on time, its window at least half open over them, made
            // late: what it would have played before the start is gone. The frames' sum there is divided by what
            // their windows sum to, so one frame fewer than the overlap keeps the level.
            makeFrame(c, 0, nextFrame_);
        }
        const int d = decimation_;
        constexpr int span = 2 * kInterpolationHalf;
        for (int i = 0; i < frames; ++i) {
            float l = 0.0f, r = 0.0f;
            if (d == 1) {
                innerSample(c, l, r);
            } else {
                // The inner samples this output sample's kernel reaches, then the kernel at its phase.
                const std::int64_t centre = out_ / d;
                while (inner_ <= centre + kInterpolationHalf) {
                    const auto at = static_cast<int>(inner_ % span);
                    innerSample(c, historyL_.data()[at], historyR_.data()[at]);
                }
                const float* taps = interpolation_.data() + tableOffset(d) + static_cast<int>(out_ % d) * span;
                const auto first = static_cast<int>((centre - kInterpolationHalf + 1 + 64 * span) % span);
                double sl = 0.0, sr = 0.0;
                for (int t = 0; t < span; ++t) {
                    const int at = (first + t) % span;
                    sl += static_cast<double>(taps[t]) * historyL_.data()[at];
                    sr += static_cast<double>(taps[t]) * historyR_.data()[at];
                }
                l = static_cast<float>(sl);
                r = static_cast<float>(sr);
            }
            left[i] = l;
            if (right != nullptr)
                right[i] = c.channels > 1 ? r : l;
            ++out_;
        }
        expectU_ = headU_ + std::abs(head.step) * frames;
    }

    void report(Report& out) const noexcept HBA_NONBLOCKING { out = report_; }

    // The frame's length at the engine's own rate, and the output rate's divisor that rate is.
    int frameSize() const noexcept HBA_NONBLOCKING { return size_; }
    int decimation() const noexcept HBA_NONBLOCKING { return decimation_; }

    // How many frames have been made since prepare: the engine's work.
    std::int64_t framesMade() const noexcept HBA_NONBLOCKING { return made_; }

  private:
    static constexpr double kPi = 3.14159265358979323846;
    static constexpr int kRotations = 4096;
    // A periodic Hann window's mean square over its frame.
    static constexpr float kWindowMeanSquare = 0.375f;
    // A peak is at a steady level from one frame to the next within this ratio (1 dB) either way.
    static constexpr float kSteady = 1.122f;
    // Under this share of what a bin holds (-80 dB) the frame has nothing there to take a phase from.
    static constexpr float kHeard = 1.0e-4f;
    // Two lines of frames closer than this (file frames) read alike: an attack's frames then cut nothing.
    static constexpr double kSameLine = 1.0e-3;
    // A sample's power (both sides) under which the frames' sums are rounding: -120 dB full scale.
    static constexpr double kCoherenceFloor = 1.0e-12;
    // The share of the in-step power the frames' overlap must add for their coherence to be measured.
    static constexpr double kCoherenceOverlap = 0.01;

    struct Track {
        bool on = false, hasLast = false;
        double onsetU = 0.0; // read coordinates
        double tOn = 0.0;    // inner samples: when the head crosses it
        double tEnd = 0.0;   // the last frame middle that reads it as the file has it
        double cutU = -std::numeric_limits<double>::infinity(); // nothing before this is read
        double riseU = 0.0;              // read frames its frames rise over from cutU (0: at once)
        double lastU = 0.0, lastT = 0.0; // its last frame's middle
    };

    struct Call {
        const SampleView* view = nullptr;
        LoopSpan loop{};
        bool looped = false;
        double rate = 48000.0; // the engine's own
        double pitch = 1.0;
        double rho = 1.0;   // file frames an inner sample, read
        double stepU = 0.0; // file frames an inner sample, the head
        double keep = SampleReader::kKeepHz;
        double t0 = 0.0; // inner time of the call's first output sample
        double rootHz = kSpectralCombRootHz;
        int dir = 1;
        int channels = 1; // what the frames carry: 1 for a mono view or a mono call
        const Params* params = nullptr;
    };

    // A frame's reads: where its middle reads, what it cuts, and whether its phases are the file's.
    struct Plan {
        double anchor = 0.0;
        bool attack = false;
        double leftU = -std::numeric_limits<double>::infinity(), leftRise = 0.0;
        double rightU = std::numeric_limits<double>::infinity(), rightFall = 0.0;
    };

    Call call(const SampleView& view, const SampleHead& head, double rate, double pitchRatio, const Params& p,
              bool mono) noexcept HBA_NONBLOCKING {
        Call c;
        c.view = &view;
        c.loop = loopSpan(view);
        c.looped = inLoop(c.loop, head.position);
        c.rate = rate / decimation_;
        c.pitch = std::clamp(std::isfinite(pitchRatio) ? pitchRatio : 1.0, 1.0 / 64.0, 64.0);
        c.rho = view.rate / c.rate * c.pitch;
        c.stepU = std::abs(head.step) * decimation_;
        c.keep = SampleReader::kKeepHz / c.pitch;
        c.t0 = static_cast<double>(out_) / decimation_;
        c.rootHz = (view.pitchHz > 0.0f ? static_cast<double>(view.pitchHz) : kSpectralCombRootHz) * c.pitch;
        c.dir = readDirection(head);
        c.channels = mono || view.channels < 2 ? 1 : 2;
        const auto number = [](double v, double fallback) noexcept HBA_NONBLOCKING {
            return std::isfinite(v) ? v : fallback;
        };
        const Params defaults{};
        params_.fill = std::clamp(number(p.fill, defaults.fill), 0.0, 1.0);
        params_.blur = std::clamp(number(p.blur, defaults.blur), 0.0, 1.0);
        params_.sift = std::clamp(number(p.sift, defaults.sift), 0.0, 1.0);
        params_.low = std::clamp(number(p.low, defaults.low), kSpectralLowestHz, kSpectralHighestHz);
        params_.high = std::clamp(number(p.high, defaults.high), kSpectralLowestHz, kSpectralHighestHz);
        params_.comb = std::clamp(number(p.comb, defaults.comb), 0.0, 1.0);
        params_.formant =
            std::clamp(number(p.formant, defaults.formant), -kSpectralFormantSemitones, kSpectralFormantSemitones);
        c.params = &params_;
        follow(c, head);
        return c;
    }

    // Where the head is in read coordinates, through the caller's wraps at the loop; a turn or a jump starts the
    // phases afresh and lifts what held the frames back.
    void follow(const Call& c, const SampleHead& head) noexcept HBA_NONBLOCKING {
        const double p = head.position;
        if (c.dir != dir_) {
            dir_ = c.dir;
            unwrap_ = 0.0;
            headU_ = dir_ * p;
            restart();
            return;
        }
        double u = dir_ * p + unwrap_;
        const double limit = std::max(1.0, kGrainCrossSeconds * c.rate * std::max(c.rho, c.stepU));
        if (c.loop.wrap == LoopWrap::loop && c.looped) {
            const double length = c.loop.length();
            const double laps = std::round((expectU_ - u) / length);
            if (laps != 0.0 && std::abs(u + laps * length - expectU_) < limit) {
                unwrap_ += laps * length;
                u += laps * length;
            }
        }
        if (std::abs(u - expectU_) > limit)
            restart();
        headU_ = u;
    }

    void restart() noexcept HBA_NONBLOCKING {
        hasLast_ = false;
        settled_ = false;
        floorU_ = heardU_ = -std::numeric_limits<double>::infinity();
        startCutU_ = -std::numeric_limits<double>::infinity();
        track_ = Track{};
    }

    double headAt(const Call& c, double t) const noexcept HBA_NONBLOCKING { return headU_ + c.stepU * (t - c.t0); }

    // One sample at the engine's own rate: the frame due now, then the sample.
    void innerSample(const Call& c, float& l, float& r) noexcept HBA_NONBLOCKING {
        if (inner_ == nextFrame_) {
            makeFrame(c, inner_, inner_ + size_ / 2);
            nextFrame_ += hop_;
            measureCoherence(inner_);
        }
        const int at = static_cast<int>(inner_ & ringMask_);
        const double den = den_.data()[at];
        // From one reading to the next along a raised cosine: no corner in the level where the move starts or ends.
        const double x = std::clamp(static_cast<double>(inner_ - coherenceAt_) / coherenceSpan_, 0.0, 1.0);
        const double coherence = coherenceFrom_ + (coherence_ - coherenceFrom_) * raised(x);
        const double norm2 = coherence * den * den + (1.0 - coherence) * squares_.data()[at];
        const double scale = den > 1.0e-6 && norm2 > 0.0 ? 1.0 / std::sqrt(norm2) : 0.0;
        l = static_cast<float>(numL_.data()[at] * scale);
        r = static_cast<float>(numR_.data()[at] * scale);
        numL_.data()[at] = numR_.data()[at] = den_.data()[at] = squares_.data()[at] = powers_.data()[at] =
            heard_.data()[at] = heardSquares_.data()[at] = 0.0f;
        ++inner_;
    }

    // How alike the frames are over the hop about to play: its samples' power against the frames' powers summed
    // (apart) and against what the same frames would give in step, each frame weighed by what it holds there (its
    // window where it read, nothing where it was cut).
    void measureCoherence(std::int64_t from) noexcept HBA_NONBLOCKING {
        double sum = 0.0, apart = 0.0, inStep = 0.0;
        for (int i = 0; i < hop_; ++i) {
            const int at = static_cast<int>((from + i) & ringMask_);
            const double den = heard_.data()[at], sq = heardSquares_.data()[at];
            const double l = numL_.data()[at], r = numR_.data()[at];
            const double each = powers_.data()[at];
            sum += l * l + r * r;
            apart += each;
            if (sq > 1.0e-12)
                inStep += each * den * den / sq;
        }
        coherenceFrom_ = coherence_;
        coherenceAt_ = from;
        // Under kCoherenceFloor the sums are the transform's rounding, and where one frame holds nearly all of each
        // sample there is no overlap to measure: the last reading holds.
        if (inStep > kCoherenceFloor * hop_ && inStep - apart > kCoherenceOverlap * inStep)
            coherence_ = std::clamp((sum - apart) / (inStep - apart), 0.0, 1.0);
        // Frames holding 6 dB over the last hop's are new sound, which the last reading did not describe: it reaches
        // its own within an eighth of the hop, not at once, which would be a step in what was already sounding. What
        // the frames hold, not what they sum to: two lines crossing over cancel in part, and the hop after is no louder
        // than what sounded.
        coherenceSpan_ = apart > 4.0 * lastHopPower_ ? std::max(1, hop_ / 8) : hop_;
        lastHopPower_ = apart;
    }

    // How far before an onset its attack's frames start (inner samples) and what they rise over.
    static double beforeSamples(const Call& c) noexcept HBA_NONBLOCKING {
        return (c.dir > 0 ? kAttackLeadSeconds : kAttackHoldSeconds + kAttackFadeSeconds) * c.rate;
    }
    static double riseSamples(const Call& c) noexcept HBA_NONBLOCKING {
        return (c.dir > 0 ? kAttackLeadSeconds : kAttackFadeSeconds) * c.rate;
    }

    // How long after its onset an attack's frames read it as the file has it (inner samples), less half a frame.
    static double afterSamples(const Call& c, bool fromStart) noexcept HBA_NONBLOCKING {
        return (fromStart || c.dir > 0 ? kAttackHoldSeconds : kAttackLeadSeconds) * c.rate;
    }

    // An attack's frames from the next frame on. One on the line the frames already read (the head at the read's
    // speed, or the attack before at it) cuts nothing.
    void beginTrack(const Call& c, double onsetU, double tOn, bool fromStart, bool joins) noexcept HBA_NONBLOCKING {
        track_ = Track{};
        track_.on = true;
        track_.onsetU = onsetU;
        track_.tOn = tOn;
        track_.tEnd = tOn + afterSamples(c, fromStart) + size_ / 2;
        if (fromStart) {
            track_.cutU = onsetU;
        } else if (!joins) {
            track_.cutU = onsetU - beforeSamples(c) * c.rho;
            track_.riseU = riseSamples(c) * c.rho;
        }
    }

    // The first onset in read coordinates strictly after fromU up to toU, through the loop's wraps; NaN if none.
    double onsetAhead(const Call& c, double fromU, double toU) noexcept HBA_NONBLOCKING {
        const double none = std::numeric_limits<double>::quiet_NaN();
        if (!(toU > fromU))
            return none;
        const SampleView& v = *c.view;
        if (!c.looped || c.loop.wrap != LoopWrap::loop) {
            const double at = finder_.next(v, c.dir * (fromU - unwrap_), c.dir * (toU - unwrap_));
            return at == OnsetFinder::kNone ? none : c.dir * at + unwrap_;
        }
        const double lo = c.dir > 0 ? c.loop.a : -c.loop.b;
        const double hi = c.dir > 0 ? c.loop.b : -c.loop.a;
        const double length = hi - lo;
        double from = fromU - unwrap_;
        const double to = toU - unwrap_;
        double base = std::floor((from - lo) / length) * length;
        for (int piece = 0; piece < 4 && from < to; ++piece) {
            const double f = from - base;
            const double t = std::min(to - base, hi);
            if (t > f) {
                const double at = finder_.next(v, c.dir * f, c.dir * t);
                if (at != OnsetFinder::kNone)
                    return c.dir * at + base + unwrap_;
            }
            base += length;
            from = base + lo - 1.0e-6;
        }
        return none;
    }

    // A head that stays (step 0) has reached an onset within its attack's frames behind it, or one ahead closer than
    // the attack's lead, or than a whole frame fits between the start and it: the frames hold past them.
    void settle(const Call& c, double head) noexcept HBA_NONBLOCKING {
        const double after = (afterSamples(c, false) + size_ / 2) * c.rho;
        const double lead = kAttackLeadSeconds * c.rate * c.rho;
        const double whole = lead + size_ * c.rho;
        double from = head - after - 1.0, last = std::numeric_limits<double>::quiet_NaN();
        for (int i = 0; i < 4; ++i) {
            const double at = onsetAhead(c, from, head + whole);
            if (std::isnan(at) || (at > head + lead && at - whole >= startCutU_))
                break;
            last = at;
            from = at;
        }
        if (!std::isnan(last)) {
            heardU_ = std::max(heardU_, last);
            floorU_ = std::max(floorU_, last + after);
        }
    }

    Plan plan(const Call& c, double s, double t) noexcept HBA_NONBLOCKING {
        Plan p;
        const double half = size_ / 2;
        const double before = beforeSamples(c);
        const double head = headAt(c, s);
        if (c.stepU > 0.0) {
            settled_ = false;
        } else if (!settled_) {
            settled_ = true;
            settle(c, head);
        }
        const double reach = c.stepU * (size_ + 2 * hop_ + before) + (size_ + before) * c.rho +
                             std::max(0.0, floorU_ - head) + std::max(0.0, track_.on ? track_.lastU - head : 0.0);
        const double from = std::max(std::max(head, heardU_), track_.on ? track_.onsetU : head);
        double next = onsetAhead(c, from, from + reach);
        const auto crossing = [&](double u) noexcept HBA_NONBLOCKING {
            return c.stepU > 0.0 ? s + (u - head) / c.stepU : std::numeric_limits<double>::infinity();
        };
        // Where the frames would read at t if they kept on at the read's own speed.
        const double onward = track_.on && track_.hasLast ? track_.lastU + (t - track_.lastT) * c.rho
                              : hasLast_                  ? lastAnchor_ + (t - lastT_) * c.rho
                                                          : std::numeric_limits<double>::quiet_NaN();
        if (!std::isnan(next) && t > crossing(next) - before - half) {
            const double tOn = crossing(next);
            const double line = next + (t - tOn) * c.rho;
            beginTrack(c, next, tOn, false, std::abs(line - onward) <= kSameLine);
            next = onsetAhead(c, next, next + reach);
        }
        if (track_.on && t > track_.tEnd) {
            if (track_.hasLast)
                floorU_ = std::max(floorU_, track_.lastU);
            track_.on = false;
        }
        if (track_.on) {
            p.attack = true;
            p.anchor =
                track_.hasLast ? track_.lastU + (t - track_.lastT) * c.rho : track_.onsetU + (t - track_.tOn) * c.rho;
            track_.lastU = p.anchor;
            track_.lastT = t;
            track_.hasLast = true;
            p.leftU = track_.cutU;
            p.leftRise = track_.riseU;
        } else {
            p.anchor = std::max(headAt(c, t), floorU_);
        }
        if (startCutU_ >= p.leftU) {
            p.leftU = startCutU_;
            p.leftRise = 0.0;
        }
        // The next onset: frames reading another line than its attack's stop short of it; a head that stays brings
        // no attack, so its frames read on to the attack's lead.
        if (!std::isnan(next)) {
            const double tOn = crossing(next);
            const bool same = std::isfinite(tOn) && std::abs(p.anchor - (next + (t - tOn) * c.rho)) <= kSameLine;
            const double lead = kAttackLeadSeconds * c.rate;
            if (!same) {
                p.rightU = next - (c.stepU > 0.0 ? before : lead) * c.rho;
                p.rightFall = (c.stepU > 0.0 ? riseSamples(c) : lead) * c.rho;
            }
        }
        // A head that stays never reaches the next onset: its frames hold where they end before it, after the start.
        if (c.stepU == 0.0 && !p.attack && std::isfinite(p.rightU)) {
            p.anchor = std::min(p.anchor, p.rightU - half * c.rho);
            if (std::isfinite(p.leftU))
                p.anchor = std::max(p.anchor, p.leftU + half * c.rho);
        }
        return p;
    }

    // The loop the head is in, in read coordinates, where it is longer than a frame (else lo == hi).
    std::pair<double, double> wholeLoop(const Call& c) const noexcept HBA_NONBLOCKING {
        const double lo = c.dir > 0 ? c.loop.a : -c.loop.b, hi = c.dir > 0 ? c.loop.b : -c.loop.a;
        if (!c.looped || hi - lo < (size_ + 2) * c.rho)
            return {0.0, 0.0};
        return {lo, hi};
    }

    // Where a frame whose middle is at u (unwrapped) reads, folded into the loop where it loops.
    double inLoopAt(const Call& c, double u, double lo, double hi) const noexcept HBA_NONBLOCKING {
        const double r = u - unwrap_;
        return c.loop.wrap == LoopWrap::loop ? r - (hi - lo) * std::floor((r - lo) / (hi - lo)) : r;
    }

    static double raised(double x) noexcept HBA_NONBLOCKING {
        return x <= 0.0 ? 0.0 : x >= 1.0 ? 1.0 : 0.5 - 0.5 * std::cos(kPi * x);
    }

    // Makes the frame whose middle is at inner time t, at inner time s: what it would add before s is gone.
    void makeFrame(const Call& c, std::int64_t s, std::int64_t t) noexcept HBA_NONBLOCKING {
        ++made_;
        const Plan p = plan(c, static_cast<double>(s), static_cast<double>(t));
        const int n = size_, half = n / 2;
        const double rho = c.rho;
        // Where the frame's middle reads (read coordinates). Inside a loop longer than the frame, a frame following
        // the head reads wholly inside it, against its end or its start where it would cross the seam or a ping-pong
        // loop's turn, and the phases carry on across the move: no frame holds the seam's step. It moves no further
        // into what it cuts, so a frame whose phases are carried on never holds a cut's edge; an attack's frames read
        // the file as it is, the seam too.
        double anchor = p.anchor;
        const auto [lo, hi] = wholeLoop(c);
        double content = anchor;
        if (hi > lo) {
            double f = inLoopAt(c, anchor, lo, hi);
            if (!p.attack) {
                const double reach = half * rho;
                double g = std::clamp(f, lo + reach, hi - reach);
                g = std::max(g, std::min(f, f + p.leftU + p.leftRise + reach - anchor));
                g = std::min(g, std::max(f, f + p.rightU - reach - anchor));
                anchor += g - f;
                f = g;
            }
            content = f;
        }
        const bool stereo = c.channels > 1;
        const bool fold = c.view->channels > 1 && !stereo;
        const SampleView& v = *c.view;
        const LoopSpan loop = c.looped ? c.loop : LoopSpan{};
        float* xl = xl_.data();
        float* xr = xr_.data();
        float* mask = mask_.data();
        const float* w = window_.data();
        bool cut = false;
        double held = 0.0;
        // A frame that still crosses the seam of a loop longer than a frame (an attack's, or one a cut holds there)
        // reads it crossed over: what follows the seam, and what led to it, fade in and out over kSampleCrossSeconds
        // either side, so no frame holds a step a loop of whole periods would not.
        const bool seams = hi > lo && c.loop.wrap == LoopWrap::loop;
        const double length = hi - lo;
        const double zone = std::max(0.5 * kSampleCrossSeconds * c.rate * rho,
                                     SampleReader::kHalfTaps * std::clamp(rho, 1.0, SampleReader::kMaxRate) + 1.0);
        for (int j = 0; j < n; ++j) {
            const double u = anchor + (j - half) * rho;
            double m = 1.0;
            if (u < p.leftU + p.leftRise)
                m = p.leftRise > 0.0 ? raised((u - p.leftU) / p.leftRise) : (u >= p.leftU ? 1.0 : 0.0);
            if (u > p.rightU)
                m *= p.rightFall > 0.0 ? 1.0 - raised((u - p.rightU) / p.rightFall) : 0.0;
            mask[j] = static_cast<float>(m);
            cut = cut || m < 1.0;
            held += m * m * w[j] * w[j];
            float l = 0.0f, r = 0.0f;
            if (m > 0.0) {
                const double f = seams ? inLoopAt(c, u, lo, hi) : 0.0;
                const double x = f - hi > -zone ? f - hi : f - lo;
                if (seams && std::abs(x) < zone) {
                    // Past the seam the read is the loop's start; before it, what follows the loop's end.
                    const double after = raised(0.5 * (x + zone) / zone);
                    const double other = x < 0.0 ? f - length : f + length;
                    float ol = 0.0f, orr = 0.0f;
                    reader_.read(v, c.dir * f, rho, LoopSpan{}, l, r, c.keep);
                    reader_.read(v, c.dir * other, rho, LoopSpan{}, ol, orr, c.keep);
                    const double keep = x < 0.0 ? 1.0 - after : after;
                    l = static_cast<float>(keep * l + (1.0 - keep) * ol);
                    r = static_cast<float>(keep * r + (1.0 - keep) * orr);
                } else {
                    double at = c.dir * (u - unwrap_);
                    if (c.looped)
                        at = foldIntoLoop(c.loop, at);
                    reader_.read(v, at, rho, loop, l, r, c.keep);
                }
            }
            if (stereo) {
                xl[j] = static_cast<float>(l * m);
                xr[j] = static_cast<float>(r * m);
            } else {
                xl[j] = static_cast<float>((fold ? 0.5 * (static_cast<double>(l) + r) : l) * m);
            }
        }
        // Phases: the file's in an attack and from nothing after a start, a turn or a jump; carried on otherwise,
        // unless every turn is nothing and the read moved exactly as the frames do.
        const double moved = hasLast_ ? content - lastContent_ : 0.0;
        const bool fresh = p.attack || !hasLast_;
        const bool still = !fresh && turnZero_ && std::abs(moved - rho * hop_) <= 1.0e-9 * std::max(1.0, rho * hop_);
        const Params& q = *c.params;
        const bool carry = !(fresh || still);
        analyse(stereo, carry);
        if (carry || q.sift > 0.0 || q.blur > 0.0)
            findPeaks();
        if (carry) {
            carryPhases(stereo, moved, rho);
        } else if (fresh) {
            for (int k = 0; k < bins_; ++k)
                turn_.data()[k] = 0.0f;
            turnZero_ = true;
        }
        shape(c, stereo);
        if (q.blur > 0.0)
            blur(stereo, spectralBlurRetain(q.blur, hop_ / c.rate));
        if (q.fill > 0.0)
            fill(stereo, spectralFillSpread(q.fill));
        synthesise(stereo, t - half, s, cut, 1.0 - spectralFillKept(q.fill), held / n);
        lastAnchor_ = p.anchor;
        lastContent_ = content;
        lastT_ = static_cast<double>(t);
        hasLast_ = true;
        report(c, anchor, p.attack, stereo);
    }

    // The frame's spectrum with the Hann window, and with its slope where the phases are carried on.
    void analyse(bool stereo, bool slope) noexcept HBA_NONBLOCKING {
        const int n = size_;
        const float* w = window_.data();
        const float* dw = slope_.data();
        const float* xl = xl_.data();
        const float* xr = xr_.data();
        float* a = ta_.data();
        float* b = tb_.data();
        if (stereo) {
            for (int j = 0; j < n; ++j) {
                a[j] = xl[j] * w[j];
                b[j] = xr[j] * w[j];
            }
            fft_->forwardStereo(a, b, lRe_.data(), lIm_.data(), rRe_.data(), rIm_.data(), scratchRe_.data(),
                                scratchIm_.data());
            if (slope) {
                for (int j = 0; j < n; ++j) {
                    a[j] = xl[j] * dw[j];
                    b[j] = xr[j] * dw[j];
                }
                fft_->forwardStereo(a, b, dlRe_.data(), dlIm_.data(), drRe_.data(), drIm_.data(), scratchRe_.data(),
                                    scratchIm_.data());
            }
        } else {
            // One side: the window and its slope in one transform.
            for (int j = 0; j < n; ++j) {
                a[j] = xl[j] * w[j];
                b[j] = xl[j] * dw[j];
            }
            fft_->forwardStereo(a, b, lRe_.data(), lIm_.data(), dlRe_.data(), dlIm_.data(), scratchRe_.data(),
                                scratchIm_.data());
        }
        float* pw = power_.data();
        for (int k = 0; k < bins_; ++k) {
            pw[k] = lRe_.data()[k] * lRe_.data()[k] + lIm_.data()[k] * lIm_.data()[k];
            if (stereo)
                pw[k] += rRe_.data()[k] * rRe_.data()[k] + rIm_.data()[k] * rIm_.data()[k];
        }
    }

    // The power's peaks and the bins each leads: from the lowest point below it to the lowest point above.
    void findPeaks() noexcept HBA_NONBLOCKING {
        const float* pw = power_.data();
        int* peaks = peaks_.data();
        int* region = region_.data();
        float loudest = 0.0f;
        for (int k = 0; k < bins_; ++k)
            loudest = std::max(loudest, pw[k]);
        const float floor = loudest * 1.0e-12f;
        count_ = 0;
        for (int k = 1; k + 1 < bins_; ++k)
            if (pw[k] > pw[k - 1] && pw[k] >= pw[k + 1] && pw[k] > floor)
                peaks[count_++] = k;
        if (count_ == 0) {
            int at = 0;
            for (int k = 1; k < bins_; ++k)
                if (pw[k] > pw[at])
                    at = k;
            peaks[count_++] = at;
        }
        int k = 0;
        for (int i = 0; i < count_; ++i) {
            int end = bins_;
            if (i + 1 < count_) {
                end = peaks[i] + 1;
                for (int m = peaks[i] + 1; m < peaks[i + 1]; ++m)
                    if (pw[m] < pw[end])
                        end = m;
            }
            for (; k < end; ++k)
                region[k] = i;
        }
    }

    // Each peak's turn carried on by its frequency over the hop, less what the read moved; its bins turned with it.
    void carryPhases(bool stereo, double moved, double rho) noexcept HBA_NONBLOCKING {
        const int n = size_;
        const float* pw = power_.data();
        float* turn = turn_.data();
        const int* peaks = peaks_.data();
        const int* region = region_.data();
        double* peakTurn = peakTurn_.data();
        for (int i = 0; i < count_; ++i) {
            const int k = peaks[i];
            double im = static_cast<double>(dlIm_.data()[k]) * lRe_.data()[k] -
                        static_cast<double>(dlRe_.data()[k]) * lIm_.data()[k];
            if (stereo)
                im += static_cast<double>(drIm_.data()[k]) * rRe_.data()[k] -
                      static_cast<double>(drRe_.data()[k]) * rIm_.data()[k];
            const double centre = 2.0 * kPi * k / n;
            const double omega =
                pw[k] > 0.0f ? std::clamp(centre - im / pw[k], centre - 2.0 * kPi / n, centre + 2.0 * kPi / n) : centre;
            peakTurn[i] = std::remainder(static_cast<double>(turn[k]) + omega * hop_ - omega / rho * moved, 2.0 * kPi);
        }
        for (int k = 0; k < bins_; ++k)
            turn[k] = static_cast<float>(peakTurn[region[k]]);
        turnZero_ = false;
    }

    // Low, High, Comb, Formant and Sift as one gain on both sides, and each bin's turn.
    void shape(const Call& c, bool stereo) noexcept HBA_NONBLOCKING {
        const Params& q = *c.params;
        float* g = gain_.data();
        const float* pw = power_.data();
        const int bins = bins_;
        const double binHz = c.rate / size_;
        const bool shaping = q.low > kSpectralLowestHz || q.high < kSpectralHighestHz || q.comb > 0.0 ||
                             q.formant != 0.0 || q.sift > 0.0;
        if (shaping) {
            double whole = 0.0, combed = 0.0;
            for (int k = 0; k < bins; ++k) {
                const double hz = k * binHz;
                const double band = spectralBandGain(hz, q.low, q.high);
                const double comb = q.comb > 0.0 ? spectralCombGain(hz, c.rootHz, q.comb) : 1.0;
                g[k] = static_cast<float>(band * comb);
                whole += pw[k] * band * band;
                combed += pw[k] * band * band * comb * comb;
            }
            if (q.comb > 0.0 && combed > 0.0) {
                const auto up = static_cast<float>(std::min(std::sqrt(whole / combed), spectralCombLevel(q.comb)));
                for (int k = 0; k < bins; ++k)
                    g[k] *= up;
            }
            if (q.formant != 0.0) {
                envelope_.clear();
                for (int k = 1; k < bins; ++k)
                    envelope_.add(k * binHz, pw[k]);
                envelope_.finish();
                const double ratio = std::exp2(q.formant / 12.0);
                for (int k = 1; k < bins; ++k)
                    g[k] *= static_cast<float>(envelope_.formantGain(k * binHz, ratio));
            }
            if (q.sift > 0.0) {
                const int* peaks = peaks_.data();
                const int* region = region_.data();
                double* keep = peakSift_.data();
                double loudest = 0.0;
                for (int i = 0; i < count_; ++i) {
                    const int k = peaks[i];
                    loudest = std::max(loudest, static_cast<double>(pw[k]) * g[k] * g[k]);
                }
                for (int i = 0; i < count_; ++i) {
                    const int k = peaks[i];
                    const double level = static_cast<double>(pw[k]) * g[k] * g[k];
                    keep[i] = level > 0.0 && loudest > 0.0
                                  ? spectralSiftGain(10.0 * std::log10(level / loudest), q.sift)
                                  : 0.0;
                }
                for (int k = 0; k < bins; ++k)
                    g[k] *= static_cast<float>(keep[region[k]]);
            }
        }
        const float* turn = turn_.data();
        if (!shaping && turnZero_)
            return;
        for (int side = 0; side < (stereo ? 2 : 1); ++side) {
            float* re = side == 0 ? lRe_.data() : rRe_.data();
            float* im = side == 0 ? lIm_.data() : rIm_.data();
            for (int k = 0; k < bins; ++k) {
                float a = re[k], b = im[k];
                if (shaping) {
                    a *= g[k];
                    b *= g[k];
                }
                // DC and Nyquist stay real.
                if (!turnZero_ && k > 0 && k + 1 < bins) {
                    const auto [cs, sn] = rotation(turn[k]);
                    const float ra = a * cs - b * sn;
                    b = a * sn + b * cs;
                    a = ra;
                }
                re[k] = a;
                im[k] = b;
            }
        }
    }

    void fill(bool stereo, double spread) noexcept HBA_NONBLOCKING {
        for (int k = 1; k + 1 < bins_; ++k) {
            const auto [cs, sn] = rotation(static_cast<float>(spread * random_.nextBipolar()));
            for (int side = 0; side < (stereo ? 2 : 1); ++side) {
                float* re = side == 0 ? lRe_.data() : rRe_.data();
                float* im = side == 0 ? lIm_.data() : rIm_.data();
                const float a = re[k], b = im[k];
                re[k] = a * cs - b * sn;
                im[k] = a * sn + b * cs;
            }
        }
    }

    // Each bin's level held and let fall by `retain` a hop, at the phase of whatever the frame has there. Where the
    // frame has nothing (kHeard under what is held) the bin goes on turning as its peak last turned from one frame to
    // the next at a steady level, every bin of a peak's region with it (as the phases are carried), so a held tone
    // keeps its shape and stays in tune; a bin never under a steady peak turns at its centre, which keeps it in step
    // from frame to frame.
    void blur(bool stereo, double retain) noexcept HBA_NONBLOCKING {
        const auto keep = static_cast<float>(retain);
        const int* peaks = peaks_.data();
        const int* region = region_.data();
        float* pr = peakStepRe_.data();
        float* pi = peakStepIm_.data();
        for (int side = 0; side < (stereo ? 2 : 1); ++side) {
            float* re = side == 0 ? lRe_.data() : rRe_.data();
            float* im = side == 0 ? lIm_.data() : rIm_.data();
            float* hold = side == 0 ? holdL_.data() : holdR_.data();
            float* ur = side == 0 ? unitLRe_.data() : unitRRe_.data();
            float* ui = side == 0 ? unitLIm_.data() : unitRIm_.data();
            float* tr = side == 0 ? stepLRe_.data() : stepRRe_.data();
            float* ti = side == 0 ? stepLIm_.data() : stepRIm_.data();
            float* last = side == 0 ? lastL_.data() : lastR_.data();
            // Each peak's turn since the last frame, where its level held steady (0 where it did not).
            for (int i = 0; i < count_; ++i) {
                const int k = peaks[i];
                const float a = re[k], b = im[k];
                const float level = std::sqrt(a * a + b * b), was = last[k];
                pr[i] = pi[i] = 0.0f;
                if (level > 0.0f && was > 0.0f && level < kSteady * was && was < kSteady * level) {
                    pr[i] = (a * ur[k] + b * ui[k]) / level;
                    pi[i] = (b * ur[k] - a * ui[k]) / level;
                }
            }
            for (int k = 0; k < bins_; ++k) {
                const float a = re[k], b = im[k];
                const float level = std::sqrt(a * a + b * b);
                const float held = std::max(level, hold[k] * keep);
                hold[k] = held;
                float nr = 0.0f, ni = 0.0f;
                if (level > kHeard * held && level > 0.0f) {
                    nr = a / level;
                    ni = b / level;
                    const int i = region[k];
                    if (pr[i] != 0.0f || pi[i] != 0.0f) {
                        tr[k] = pr[i];
                        ti[k] = pi[i];
                    }
                    last[k] = level;
                } else {
                    nr = ur[k] * tr[k] - ui[k] * ti[k];
                    ni = ur[k] * ti[k] + ui[k] * tr[k];
                    last[k] = 0.0f;
                }
                ur[k] = nr;
                ui[k] = ni;
                re[k] = held * nr;
                im[k] = held * ni;
            }
        }
    }

    // `spread` is the share of the frame's power Fill made noise, which lies evenly over the frame at `meanSquare`
    // (its window's, as cut) and not under its window: the frames' squares, what their sum is divided by where they
    // are apart, count it so.
    void synthesise(bool stereo, std::int64_t first, std::int64_t now, bool cut, double spread,
                    double meanSquare) noexcept HBA_NONBLOCKING {
        const int n = size_;
        float* yl = yl_.data();
        float* yr = yr_.data();
        if (stereo)
            fft_->inverseStereo(lRe_.data(), lIm_.data(), rRe_.data(), rIm_.data(), yl, yr);
        else
            fft_->inverseStereo(lRe_.data(), lIm_.data(), lRe_.data(), lIm_.data(), yl, yr);
        const float* w = window_.data();
        const float* mask = mask_.data();
        const auto noise = static_cast<float>(std::clamp(spread, 0.0, 1.0));
        const float kept = 1.0f - noise;
        const auto heardMean = static_cast<float>(meanSquare);
        for (int j = std::max(0, static_cast<int>(now - first)); j < n; ++j) {
            const int i = static_cast<int>((first + j) & ringMask_);
            const float m = cut ? mask[j] : 1.0f;
            const float ws = m > 0.0f ? w[j] : 0.0f;
            const float l = yl[j] * ws, r = stereo ? yr[j] * ws : l;
            numL_.data()[i] += l;
            numR_.data()[i] += r;
            const float ww = w[j] * w[j];
            den_.data()[i] += ww;
            squares_.data()[i] += kept * ww * ww + noise * kWindowMeanSquare * ww;
            powers_.data()[i] += l * l + r * r;
            const float held = m * ww;
            heard_.data()[i] += held;
            heardSquares_.data()[i] += kept * held * held + (m > 0.0f ? noise * heardMean * ww : 0.0f);
        }
    }

    void report(const Call& c, double anchor, bool attack, bool stereo) noexcept HBA_NONBLOCKING {
        double at = c.dir * (anchor - unwrap_);
        if (c.looped)
            at = foldIntoLoop(c.loop, at);
        report_.position = static_cast<float>(at);
        report_.span = static_cast<float>(size_ / 2 * c.rho);
        report_.coherence = static_cast<float>(coherence_);
        report_.attack = attack;
        report_.frameSize = size_;
        // A full-scale sine's bin through the Hann window: a quarter of the frame.
        const double reference = 0.0625 * size_ * size_;
        // A band is the loudest bin between its edges, halfway (in log frequency) to its neighbours: a sine anywhere
        // in it reads its own level, within the window's scalloping. A band narrower than a bin reads the nearest.
        const double edge = std::pow(kSpectralHighestHz / kSpectralLowestHz, 0.5 / (kReportBands - 1));
        const double perHz = size_ / c.rate;
        for (int i = 0; i < kReportBands; ++i) {
            const double hz = reportHz(i);
            const int nearest = std::clamp(static_cast<int>(std::lround(hz * perHz)), 0, bins_ - 1);
            const int lo = std::clamp(static_cast<int>(std::ceil(hz / edge * perHz)), 0, bins_ - 1);
            const int hi = std::clamp(static_cast<int>(std::floor(hz * edge * perHz)), 0, bins_ - 1);
            double most = 0.0;
            for (int k = hi < lo ? nearest : lo; k <= (hi < lo ? nearest : hi); ++k) {
                double pw = static_cast<double>(lRe_.data()[k]) * lRe_.data()[k] +
                            static_cast<double>(lIm_.data()[k]) * lIm_.data()[k];
                if (stereo)
                    pw = 0.5 * (pw + static_cast<double>(rRe_.data()[k]) * rRe_.data()[k] +
                                static_cast<double>(rIm_.data()[k]) * rIm_.data()[k]);
                most = std::max(most, pw);
            }
            report_.level[static_cast<std::size_t>(i)] =
                static_cast<float>(10.0 * std::log10(std::max(most / reference, 1.0e-12)));
        }
    }

    std::pair<float, float> rotation(float angle) const noexcept HBA_NONBLOCKING {
        double x = static_cast<double>(angle) * (kRotations / (2.0 * kPi));
        x -= kRotations * std::floor(x / kRotations);
        const auto i = static_cast<std::size_t>(static_cast<int>(x + 0.5) & (kRotations - 1));
        return {cos_[i], sin_[i]};
    }

    void buildRotations() {
        for (int i = 0; i < kRotations; ++i) {
            const double a = 2.0 * kPi * i / kRotations;
            cos_[static_cast<std::size_t>(i)] = static_cast<float>(std::cos(a));
            sin_[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(a));
        }
    }

    // The tables for 2, 4 and 8 one after another, each its phases' taps.
    static int tableOffset(int d) noexcept HBA_NONBLOCKING {
        return (d == 2 ? 0 : d == 4 ? 2 : 6) * 2 * kInterpolationHalf;
    }

    // A Kaiser-windowed sinc at each phase of each decimation, normalised to sum to one.
    void buildInterpolation() {
        interpolation_.assign(static_cast<std::size_t>(14 * 2 * kInterpolationHalf), 0.0f);
        constexpr double beta = 8.0;
        const auto bessel = [](double x) {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 64; ++k) {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;
            }
            return sum;
        };
        const double norm = bessel(beta);
        for (int d : {2, 4, 8}) {
            for (int phase = 0; phase < d; ++phase) {
                float* taps = interpolation_.data() + tableOffset(d) + phase * 2 * kInterpolationHalf;
                double sum = 0.0;
                for (int t = 0; t < 2 * kInterpolationHalf; ++t) {
                    // Tap t reads inner sample centre - half + 1 + t; the output is phase / d after centre.
                    const double x = static_cast<double>(phase) / d + kInterpolationHalf - 1 - t;
                    const double sinc = x == 0.0 ? 1.0 : std::sin(kPi * x) / (kPi * x);
                    const double u = x / kInterpolationHalf;
                    const double win = std::abs(u) < 1.0 ? bessel(beta * std::sqrt(1.0 - u * u)) / norm : 0.0;
                    taps[t] = static_cast<float>(sinc * win);
                    sum += sinc * win;
                }
                for (int t = 0; t < 2 * kInterpolationHalf; ++t)
                    taps[t] = static_cast<float>(taps[t] / sum);
            }
        }
    }

    std::unique_ptr<RealFft<kSpectralMaxFrame>> fft_;
    std::vector<float> window_, slope_, mask_, xl_, xr_, ta_, tb_, scratchRe_, scratchIm_, yl_, yr_;
    std::vector<float> numL_, numR_, den_, squares_, powers_, heard_, heardSquares_;
    std::vector<float> lRe_, lIm_, rRe_, rIm_, dlRe_, dlIm_, drRe_, drIm_, power_, gain_, turn_;
    std::vector<float> holdL_, holdR_, unitLRe_, unitLIm_, unitRRe_, unitRIm_, stepLRe_, stepLIm_, stepRRe_, stepRIm_;
    std::vector<float> lastL_, lastR_, peakStepRe_, peakStepIm_;
    std::vector<int> region_, peaks_;
    std::vector<double> peakTurn_, peakSift_;
    std::vector<float> historyL_, historyR_, interpolation_;
    std::array<float, kRotations> cos_{}, sin_{};
    SpectralEnvelope envelope_;
    SampleReader reader_;
    OnsetFinder finder_;
    XorShift32 random_;
    Params params_{};
    Report report_{};
    Track track_{};
    std::int64_t inner_ = 0, out_ = 0, nextFrame_ = 0, coherenceAt_ = 0, made_ = 0;
    double headU_ = 0.0, expectU_ = 0.0, unwrap_ = 0.0, startU_ = 0.0, lastAnchor_ = 0.0, lastT_ = 0.0;
    double floorU_ = -std::numeric_limits<double>::infinity();
    double startCutU_ = -std::numeric_limits<double>::infinity();
    double heardU_ = -std::numeric_limits<double>::infinity(); // the last onset played: none at or before it is found
    double lastContent_ = 0.0;                                 // where the last frame's middle read
    double coherence_ = 1.0, coherenceFrom_ = 1.0, lastHopPower_ = 0.0;
    int size_ = 0, hop_ = 1, bins_ = 1, ringMask_ = 1, decimation_ = 1, dir_ = 1, count_ = 0, coherenceSpan_ = 1;
    bool started_ = false, primed_ = false, hasLast_ = false, turnZero_ = true, settled_ = false;
};

} // namespace hba::dsp
