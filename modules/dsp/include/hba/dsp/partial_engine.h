// SPDX-License-Identifier: GPL-3.0-or-later
// The additive bank: a sound's partials (hba/dsp/partial_model.h) played as sines at any speed, its noisy part as
// shaped noise, and each hit's first milliseconds as the file itself, with the same three calls as every sample
// engine (hba/dsp/sample_view.h): prepare(maxRate), start(view, head, rate, seed), render(view, head, rate,
// pitchRatio, params, left, right, frames). start and render are nonblocking: no allocation, lock or system call.
//
// What a render does:
// - Partials: every control period (about 0.67 ms, hba/dsp/partial_lanes.h) the bank reads the model where the head
//   will be at the period's end, through the law (hba/dsp/partial_law.h), and each lane ramps to its partial's
//   frequency and level over the period. Pitch and Shift move smoothly across a call from the last call's values, so
//   a long call has no steps; the rate applies from the call it changes in.
// - Noise: overlap-added frames of noise (10.7 ms, half overlapping) shaped to the model's bands as they sound at
//   the call's pitch and Formant, their level following the head every period; two sides with the file's
//   correlation per band.
// - Attack: where a render starts, and where the head reaches an onset, the file is read verbatim at the played
//   pitch (hba/dsp/sample_reader.h) under attackGain (hba/dsp/sample_onsets.h), the bank's own sound taking the
//   rest, so a hit's first 15 ms are the file's own, as in every sample engine. The law's clock runs in output time
//   from where the read began, so a pitch moved under it changes how fast the read moves, never where its law is.
//   Going forward the read starts so that it reaches the onset with the head (a head already inside the lead starts
//   it late, faded in over 1.5 ms); going backward it starts 25 ms above the onset. A forward head that reaches an
//   onset restarts the lanes there, with the phases the hit was analysed with, when the attack plays whole over
//   them; else they glide on. With two reads playing a third is not started, as cutting either would click.
// - Bounds: a read keeps to the file's [first, frames), or folds into the loop it started in, and never reads across
//   an onset ahead of the head. A loop that moves, or that the head leaves, lets go of a read folding into it: the
//   read fades over 2 ms from where it is, bounded only by the file. Within 2 ms of the bound the head moves toward,
//   the partials and noise fade out; a bound moved past the head between calls fades them over 2 ms, and the
//   verbatim read holds its last sample as it fades, so nothing is read past either end. A loop shorter than a hop
//   holds the model at its centre. A cut too short for any uncontaminated analysis frame keeps playing the
//   bounded verbatim read at the note's pitch instead of bringing in partials or noise from outside the cut.
// - Jumps (a head not where the last call left it, a loop's wrap): the lanes glide to the new place in two 1.5 ms
//   stages, a lane whose partial changes first fading where it is; no phase is reset and the noise runs on. Landing
//   inside an attack from outside it plays the attack from there, faded in over 1.5 ms.
// - Step 0 holds the partials and noise where the head is; -0 does too, as a reverse head. Held inside an attack
//   they hold the frame where its verbatim read's hold ends, so a hit stopped on its onset sustains after it.
// Not done: a start away from an onset has phases unrelated to the file's, so the verbatim read's last 10 ms cross
// into partials out of phase with it; Wobble moves frequency only; Shift moves partials, not the noise.
#pragma once

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/partial_lanes.h>
#include <hba/dsp/partial_law.h>
#include <hba/dsp/partial_model.h>
#include <hba/dsp/random.h>
#include <hba/dsp/sample_onsets.h>
#include <hba/dsp/sample_reader.h>
#include <hba/dsp/sample_view.h>
#include <hba/dsp/spectral_envelope.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace hba::dsp {

// What the editor shows of the bank while it plays.
struct PartialReport {
    double position = 0.0; // where the partials were last read, file frames
    int sounding = 0;      // lanes sounding
    float attack = 0.0f;   // the verbatim attack's share of the output, 0..1
    float noise = 0.0f;    // the noise part's amplitude (rms), the mean of the sides
};

class PartialEngine {
  public:
    using Params = PartialParams;
    static constexpr int kMaxNoiseFft = 4096;
    static constexpr double kNoiseFrameSeconds = 0.0107;
    static constexpr double kGlideSeconds = 0.0015;
    static constexpr double kEdgeSeconds = 0.002;
    static constexpr double kEntrySeconds = kAttackLeadSeconds;
    static constexpr int kRun = 16; // the most samples one pitch, Shift and loop fold serve

    // Sizes everything for output rates up to `maxRate`. Allocates.
    void prepare(double maxRate) {
        lanes_.prepare(kPartialLimit);
        reader_.prepare();
        fft_ = std::make_unique<RealFft<kMaxNoiseFft>>();
        maxNoise_ = noiseSize(maxRate);
        const auto n = static_cast<std::size_t>(kMaxNoiseFft);
        for (auto* v : {&tHz_, &tL_, &tR_})
            v->assign(static_cast<std::size_t>(kPartialLimit), 0.0f);
        tTrack_.assign(static_cast<std::size_t>(kPartialLimit), -1);
        laneTrack_.assign(static_cast<std::size_t>(kPartialLimit), -1);
        for (auto* v : {&window_, &blockL_, &blockR_, &tailL_, &tailR_, &reL_, &imL_, &reR_, &imR_, &timeL_, &timeR_})
            v->assign(n, 0.0f);
        started_ = false;
    }

    // A new sound from silence at the head: nothing of what played before carries over, and every random draw
    // comes from `seed`. The partials, noise and attack begin on the next render, which knows the pitch.
    void start(const PartialView& view, const SampleHead& head, double rate,
               std::uint32_t seed) noexcept HBA_NONBLOCKING {
        (void)view;
        if (!fft_)
            return;
        lanes_.silence();
        for (auto& t : laneTrack_)
            t = -1;
        for (auto& s : splices_)
            s = Splice{};
        rng_.seed(seed * 2654435761u + 0x6D2B79F5u);
        noiseN_ = std::min(noiseSize(rate), maxNoise_);
        noiseHop_ = noiseN_ / 2;
        fft_->prepare(noiseN_);
        for (int i = 0; i < noiseN_; ++i)
            window_[static_cast<std::size_t>(i)] =
                static_cast<float>(std::sin(kPi * (static_cast<double>(i) + 0.5) / static_cast<double>(noiseN_)));
        for (auto* v : {&tailL_, &tailR_})
            for (auto& x : *v)
                x = 0.0f;
        noiseBands_ = partial::NoiseRead{};
        noisePos_ = noiseHop_;
        noiseL_ = noiseR_ = dNoiseL_ = dNoiseR_ = tNoiseL_ = tNoiseR_ = 0.0f;
        counter_ = 0;
        glide_ = 0;
        edge_ = 0.0f;
        laneSegment_ = -1;
        lastPos_ = head.position;
        lastStep_ = 0.0;
        lastFrames_ = 0;
        report_ = PartialReport{};
        report_.position = head.position;
        pending_ = true;
        started_ = true;
    }

    void render(const PartialView& view, const SampleHead& head, double rate, double pitchRatio, const Params& params,
                float* left, float* right, int frames) noexcept HBA_NONBLOCKING {
        const SampleReader::SeamScope seams(reader_);
        if (left == nullptr || frames <= 0)
            return;
        for (int i = 0; i < frames; ++i)
            left[i] = 0.0f;
        if (right != nullptr)
            for (int i = 0; i < frames; ++i)
                right[i] = 0.0f;
        if (!started_ || !matches(view) || !(rate >= 1000.0 && rate <= 1.0e6) || !std::isfinite(head.position)) {
            report_.sounding = 0;
            report_.attack = 0.0f;
            report_.noise = 0.0f;
            return;
        }
        Call c;
        c.view = &view;
        c.model = view.model;
        c.rate = rate;
        const double pitch =
            std::isfinite(pitchRatio) && pitchRatio > 0.0 ? std::clamp(pitchRatio, 1.0 / 256.0, 256.0) : 1.0;
        const double shift = partial::shiftOf(params);
        const double step = std::isfinite(head.step) ? head.step : 0.0;
        c.law = partial::Law::of(params, *c.model);
        c.out = c.model->channels == 2 ? (right != nullptr ? partial::LaneOut::stereo : partial::LaneOut::middle)
                                       : partial::LaneOut::left;
        c.loop = loopSpan(view.file);
        c.looped = inLoop(c.loop, head.position);
        c.hold = c.looped && c.loop.length() < static_cast<double>(c.model->hop);
        c.period = partial::controlPeriod(rate);
        c.glide = std::max(1, static_cast<int>(std::lround(kGlideSeconds * rate)));
        c.edgeSamples = std::max(1.0, kEdgeSeconds * rate);
        if (pending_) {
            lastPitch_ = pitch;
            lastShift_ = shift;
        }
        c.pitch = lastPitch_;
        c.lane = {rate, lastPitch_, lastShift_};

        if (pending_) {
            c.step = pieceStep(c, head, step, head.position);
            begin(c, read(c, head.position));
            pending_ = false;
        } else {
            const double expected = read(c, lastPos_ + lastStep_ * static_cast<double>(lastFrames_));
            const double now = read(c, head.position);
            const double tolerance = std::max(1.0, 0.5 * static_cast<double>(c.model->hop));
            if (!(std::abs(now - expected) <= tolerance))
                jumped(c, expected, now);
        }
        float* r = c.out == partial::LaneOut::stereo ? right : nullptr;
        const bool moving = pitch != lastPitch_ || shift != lastShift_;
        const double pitchLog = moving && pitch != lastPitch_ ? std::log2(pitch / lastPitch_) : 0.0;
        double raw = head.position;
        for (int done = 0; done < frames;) {
            c.step = pieceStep(c, head, step, raw);
            const double q = read(c, raw);
            int n = std::min(frames - done, kRun);
            if (c.looped && !c.hold && c.step != 0.0) {
                // Not past the loop's end, nor where a ping-pong turns, inside a piece: the read folds between pieces.
                const double turn = c.loop.wrap == LoopWrap::pingPong ? kPingPongTurn : 0.0;
                const double room = c.step > 0.0 ? c.loop.b - turn - q : q - (c.loop.a - turn);
                // A head gliding to rest can take more than INT_MAX samples to reach the turn.
                n = static_cast<int>(std::clamp(std::ceil(room / std::abs(c.step)), 1.0, static_cast<double>(n)));
            }
            if (moving) {
                const double t = (static_cast<double>(done) + 0.5 * n) / static_cast<double>(frames);
                c.pitch = lastPitch_ * std::exp2(pitchLog * t);
                c.lane.pitchRatio = c.pitch;
                c.lane.shiftHz = lastShift_ + t * (shift - lastShift_);
            } else {
                c.pitch = pitch;
                c.lane.pitchRatio = pitch;
                c.lane.shiftHz = shift;
            }
            piece(c, q, left + done, r != nullptr ? r + done : nullptr, n);
            done += n;
            raw = head.position + step * static_cast<double>(done);
            if (c.looped && !c.hold && c.loop.wrap == LoopWrap::loop) {
                const double reached = q + c.step * static_cast<double>(n);
                const double next = read(c, raw);
                if (std::abs(next - reached) > 0.5)
                    jumped(c, reached, next);
            }
        }
        if (right != nullptr && r == nullptr)
            for (int i = 0; i < frames; ++i)
                right[i] = left[i];
        lastPitch_ = pitch;
        lastShift_ = shift;
        lastPos_ = head.position;
        lastStep_ = step;
        lastFrames_ = frames;
        report_.sounding = lanes_.active();
        report_.noise = 0.5f * (noiseL_ + (c.out == partial::LaneOut::stereo ? noiseR_ : noiseL_));
    }

    const PartialReport& report() const noexcept HBA_NONBLOCKING { return report_; }

  private:
    struct Call {
        const PartialView* view = nullptr;
        const PartialModel* model = nullptr;
        double rate = 48000.0;
        double pitch = 1.0;
        double step = 1.0; // the read's file frames per output sample in this piece
        int dir = 1;
        partial::Law law;
        partial::LaneCall lane;
        partial::LaneOut out = partial::LaneOut::stereo;
        LoopSpan loop;
        bool looped = false;
        bool hold = false;
        int period = 32;
        int glide = 72;
        double edgeSamples = 96.0;
    };

    // A verbatim read of the file under attackGain. Its clock starts at sense (pos - origin) / (file rate x pitch)
    // and runs in output time, so a pitch that moves under it moves the read's speed, never the law.
    struct Splice {
        bool active = false;
        double pos = 0.0;
        double origin = 0.0;
        double seconds = 0.0;
        int dir = 1;
        int sense = 1;
        bool fromStart = false;
        bool verbatim = false; // the cut has no clean frame, so this read outlasts the attack
        bool folds = false; // reads folded into `span`, the loop it started in
        LoopSpan span;
        float entry = 1.0f; // 0..1 along the raised-cosine fade-in of an attack entered by a jump
        float entryStep = 0.0f;
        float edge = 1.0f; // the fade toward a bound, falling no faster than over kEdgeSeconds
        float out = 1.0f;  // 1, falling to 0 once retired
        float outStep = 0.0f;
        bool frozen = false; // past a bound: its last sample held as it fades
        float law = 0.0f;    // attackGain where it last read
        float lastL = 0.0f, lastR = 0.0f;
    };

    static int noiseSize(double rate) noexcept HBA_NONBLOCKING {
        const double samples = std::max(64.0, (std::isfinite(rate) ? rate : 48000.0) * kNoiseFrameSeconds);
        const int n = 1 << std::clamp(static_cast<int>(std::lround(std::log2(samples))), 6, 12);
        return std::min(n, kMaxNoiseFft);
    }

    // Where the reads go for the head at `position`: folded into the loop, the loop's centre when it is shorter
    // than a hop.
    static double read(const Call& c, double position) noexcept HBA_NONBLOCKING {
        if (c.hold)
            return 0.5 * (c.loop.a + c.loop.b);
        return c.looped ? foldIntoLoop(c.loop, position) : position;
    }

    // How far round its ping-pong a head at `raw` is from where it turns at the start (kPingPongTurn, as
    // foldIntoLoop folds it): on the way up within [0, length], on the way back past it.
    static double pingPongPhase(const LoopSpan& loop, double raw) noexcept HBA_NONBLOCKING {
        const double length = loop.length();
        const double x = std::fmod(raw - (loop.a - kPingPongTurn), 2.0 * length);
        return x < 0.0 ? x + 2.0 * length : x;
    }

    // The read's step and direction from the head at `raw`: none in a held loop, turned round on a ping-pong's way
    // back.
    static double pieceStep(Call& c, const SampleHead& head, double step, double raw) noexcept HBA_NONBLOCKING {
        c.dir = readDirection(head);
        if (c.hold)
            return 0.0;
        if (c.looped && c.loop.wrap == LoopWrap::pingPong) {
            const double length = c.loop.length();
            const double x = pingPongPhase(c.loop, raw);
            if (x > length || (x == length && step > 0.0)) {
                c.dir = -c.dir;
                return -step;
            }
        }
        return step;
    }

    // [lo, hi): where the reads may go. A ping-pong's reach from turn to turn, both included.
    static void bounds(const Call& c, double& lo, double& hi) noexcept HBA_NONBLOCKING {
        if (c.looped && c.loop.wrap == LoopWrap::pingPong) {
            lo = c.loop.a - kPingPongTurn;
            hi = std::nextafter(c.loop.b - kPingPongTurn, c.loop.b);
        } else if (c.looped) {
            lo = c.loop.a;
            hi = c.loop.b;
        } else {
            lo = static_cast<double>(c.view->file.first);
            hi = static_cast<double>(c.view->file.frames);
        }
    }

    // The fade toward the bound the read moves to: 1 until kEdgeSeconds of output from it, 0 past it.
    static float edgeTarget(const Call& c, double position) noexcept HBA_NONBLOCKING {
        if (c.looped)
            return 1.0f;
        double lo = 0.0, hi = 0.0;
        bounds(c, lo, hi);
        if (!(position >= lo && position < hi))
            return 0.0f;
        if (c.step == 0.0)
            return 1.0f;
        const double room = c.step > 0.0 ? hi - position : position - lo;
        return static_cast<float>(std::clamp(room / std::abs(c.step) / c.edgeSamples, 0.0, 1.0));
    }

    // The onset whose attack covers file frame `position` read at this pitch (seconds in [-lead, hold + fade)), or -1.
    static int attackAround(const Call& c, double position) noexcept HBA_NONBLOCKING {
        const auto& on = c.model->onsets;
        if (on.empty() || !std::isfinite(position))
            return -1;
        const double scale = c.model->rate * c.pitch;
        const auto it = std::upper_bound(on.begin(), on.end(), position + kAttackLeadSeconds * scale,
                                         [](double p, std::size_t o) { return p < static_cast<double>(o); });
        if (it == on.begin())
            return -1;
        const auto i = static_cast<int>(it - on.begin()) - 1;
        const double seconds = (position - static_cast<double>(on[static_cast<std::size_t>(i)])) / scale;
        return seconds >= -kAttackLeadSeconds && seconds < kAttackHoldSeconds + kAttackFadeSeconds ? i : -1;
    }

    // A verbatim read from file frame `pos` of the attack at `origin`, its clock set where it reads at this pitch.
    static Splice spliceAt(const Call& c, double pos, double origin, int sense) noexcept HBA_NONBLOCKING {
        Splice s;
        s.pos = pos;
        s.origin = origin;
        s.dir = c.dir;
        s.sense = sense;
        s.seconds = static_cast<double>(sense) * (pos - origin) / (c.model->rate * c.pitch);
        s.folds = c.looped;
        s.span = c.loop;
        return s;
    }

    static bool sameSpan(const LoopSpan& a, const LoopSpan& b) noexcept HBA_NONBLOCKING {
        return a.a == b.a && a.b == b.b && a.wrap == b.wrap;
    }

    // A read that folded into its loop, out of it: where it reads, moving the way it reads there, its clock as it was.
    static void unfold(Splice& s) noexcept HBA_NONBLOCKING {
        if (s.span.wrap == LoopWrap::pingPong && s.span.active() && pingPongPhase(s.span, s.pos) > s.span.length()) {
            s.dir = -s.dir;
            s.sense = -s.sense;
        }
        s.pos = foldIntoLoop(s.span, s.pos);
        s.folds = false;
    }

    void addSplice(const Call& c, const Splice& s) noexcept HBA_NONBLOCKING {
        // With both reads busy the new one is not played: taking either over would cut it.
        Splice* slot = nullptr;
        for (auto& v : splices_)
            if (!v.active) {
                slot = &v;
                break;
            }
        if (slot == nullptr)
            return;
        // The one playing gives way over kEdgeSeconds.
        for (auto& v : splices_)
            if (v.active && v.outStep == 0.0f)
                v.outStep = static_cast<float>(1.0 / c.edgeSamples);
        *slot = s;
        slot->active = true;
    }

    // Whether the attack at `origin` is playing whole, so the lanes can restart under it unheard.
    bool covered(double origin) const noexcept HBA_NONBLOCKING {
        for (const auto& s : splices_)
            if (s.active && s.origin == origin && s.outStep == 0.0f && s.entry >= 1.0f && !s.frozen && s.edge >= 1.0f &&
                s.law >= 0.999f)
                return true;
        return false;
    }

    // Where a held head (step 0) reads the model: where it is, or, short of an attack's hold's end, there, where the
    // attack gives way to the bank; never past the bounds.
    static double heldAt(const Call& c, double position) noexcept HBA_NONBLOCKING {
        if (c.step != 0.0 || c.hold)
            return position;
        const int onset = attackAround(c, position);
        if (onset < 0)
            return position;
        // The first frame after the verbatim read's hold: one frame, not a blend of two that a track may change
        // between.
        const auto& m = *c.model;
        const double at = static_cast<double>(m.onsets[static_cast<std::size_t>(onset)]);
        const double hop = static_cast<double>(m.hop);
        double after = at + std::ceil(kAttackHoldSeconds * m.rate * c.pitch / hop) * hop;
        const int s = partial::segmentAt(m, at);
        if (s >= 0) {
            const auto& seg = m.segments[static_cast<std::size_t>(s)];
            after = std::min(after, static_cast<double>(seg.start) + static_cast<double>(seg.frameCount - 1) * hop);
        }
        if (!(position < after))
            return position;
        double lo = 0.0, hi = 0.0;
        bounds(c, lo, hi);
        return std::max(position, std::min(after, std::nextafter(hi, lo)));
    }

    static float middlePower(const partial::NoiseRead& n, std::size_t b) noexcept HBA_NONBLOCKING {
        return 0.25f * (n.left[b] + n.right[b] + 2.0f * n.coherence[b] * std::sqrt(n.left[b] * n.right[b]));
    }

    // Whether the reads may go to `position`.
    static bool inside(const Call& c, double position) noexcept HBA_NONBLOCKING {
        double lo = 0.0, hi = 0.0;
        bounds(c, lo, hi);
        return position >= lo && position < hi;
    }

    // The model read at `position`: nothing outside the bounds, nothing a frame saw outside the file's.
    static partial::FrameRead frameAt(const Call& c, double position) noexcept HBA_NONBLOCKING {
        return partial::readFrames(*c.model, c.view->file, position, c.looped);
    }

    // The targets at `position` into tHz_ .. tTrack_, each level times `gain`; returns the count. Noise targets too.
    int targets(const Call& c, double position, float gain, int& segment) noexcept HBA_NONBLOCKING {
        const partial::FrameRead r = frameAt(c, position);
        verbatim_ = r.verbatim;
        segment = r.segment;
        partial::NoiseRead read, bands;
        partial::readNoise(*c.model, r, read);
        if (c.law.formantRatio != 1.0)
            partial::shapeOf(*c.model, r, read, env_);
        partial::noiseBands(read, c.law, env_, bands);
        float pl = 0.0f, pr = 0.0f, pm = 0.0f;
        for (std::size_t b = 0; b < PartialModel::kBands; ++b) {
            pl += bands.left[b];
            pr += bands.right[b];
            pm += middlePower(bands, b);
        }
        tNoiseL_ = gain * std::sqrt(c.out == partial::LaneOut::middle ? pm : pl);
        tNoiseR_ = gain * std::sqrt(pr);
        const int n =
            partial::sourceTargets(*c.model, r, c.law, env_, tHz_.data(), tL_.data(), tR_.data(), tTrack_.data());
        if (gain != 1.0f)
            for (int i = 0; i < n; ++i) {
                tL_[static_cast<std::size_t>(i)] *= gain;
                tR_[static_cast<std::size_t>(i)] *= gain;
            }
        return n;
    }

    void landNoise() noexcept HBA_NONBLOCKING {
        noiseL_ = tNoiseL_;
        noiseR_ = tNoiseR_;
        dNoiseL_ = dNoiseR_ = 0.0f;
    }

    // The first render after start: lanes, noise and attack from the head, at once.
    void begin(const Call& c, double position) noexcept HBA_NONBLOCKING {
        edge_ = edgeTarget(c, position);
        int segment = -1;
        const int n = targets(c, heldAt(c, position), edge_, segment);
        const int onset = attackAround(c, position);
        const auto& m = *c.model;
        if (onset >= 0 && c.dir > 0) {
            const double since = (position - static_cast<double>(m.onsets[static_cast<std::size_t>(onset)])) / m.rate;
            if (since >= 0.0)
                onsetPhases(m, onset, n, since);
        }
        lanes_.jumpTo(n, tHz_.data(), tL_.data(), tR_.data());
        for (int i = 0; i < kPartialLimit; ++i)
            laneTrack_[static_cast<std::size_t>(i)] = i < n ? tTrack_[static_cast<std::size_t>(i)] : -1;
        laneSegment_ = segment;
        landNoise();
        noiseFrame(c, position);
        noiseFrame(c, position);
        Splice s = onset >= 0 && c.dir > 0
                       ? spliceAt(c, position, static_cast<double>(m.onsets[static_cast<std::size_t>(onset)]), 1)
                       : spliceAt(c, position, position, c.dir);
        s.fromStart = true;
        s.verbatim = verbatim_;
        addSplice(c, s);
        report_.attack = 1.0f;
        counter_ = 0;
        glide_ = 0;
    }

    void onsetPhases(const PartialModel& m, int onset, int lanes, double since) noexcept HBA_NONBLOCKING {
        const auto slots = static_cast<std::size_t>(m.slots);
        for (int i = 0; i < lanes; ++i) {
            const auto s = static_cast<std::size_t>(i);
            lanes_.setPhase(i, static_cast<double>(m.onsetPhase[static_cast<std::size_t>(onset) * slots + s]) +
                                   static_cast<double>(tHz_[s]) * since);
        }
    }

    // A read that is not where the last one left it (`from`): glide there, and play an attack landed in.
    void jumped(const Call& c, double from, double to) noexcept HBA_NONBLOCKING {
        glide_ = 2;
        counter_ = 0;
        const int onset = attackAround(c, to);
        if (onset < 0 || attackAround(c, from) == onset)
            return;
        Splice s = spliceAt(c, to, static_cast<double>(c.model->onsets[static_cast<std::size_t>(onset)]), 1);
        s.entry = 0.0f;
        s.entryStep = static_cast<float>(1.0 / std::max(1.0, kEntrySeconds * c.rate));
        addSplice(c, s);
    }

    // A forward head reaching an onset: the lanes restart there with the hit's phases, under the attack.
    void restart(const Call& c, int onset) noexcept HBA_NONBLOCKING {
        const auto& m = *c.model;
        const double at = static_cast<double>(m.onsets[static_cast<std::size_t>(onset)]);
        edge_ = std::min(edge_, edgeTarget(c, at));
        int segment = -1;
        const int n = targets(c, at, edge_, segment);
        lanes_.silence();
        onsetPhases(m, onset, n, 0.0);
        lanes_.jumpTo(n, tHz_.data(), tL_.data(), tR_.data());
        for (int i = 0; i < kPartialLimit; ++i)
            laneTrack_[static_cast<std::size_t>(i)] = i < n ? tTrack_[static_cast<std::size_t>(i)] : -1;
        laneSegment_ = segment;
        landNoise();
        counter_ = 0;
        glide_ = 0;
    }

    // The next ramp, from the read at `position`.
    void control(const Call& c, double position) noexcept HBA_NONBLOCKING {
        int ramp = glide_ > 0 ? c.glide : c.period;
        const auto ahead = [&](int samples) {
            double p = position + c.step * static_cast<double>(samples);
            if (c.looped && !c.hold) {
                if (c.loop.wrap == LoopWrap::loop)
                    p = std::clamp(p, c.loop.a, std::nextafter(c.loop.b, c.loop.a));
                else
                    p = foldIntoLoop(c.loop, p);
            }
            if (c.step > 0.0) {
                // Not across an onset ahead: the head restarts the lanes there itself.
                const auto& on = c.model->onsets;
                const auto it = std::upper_bound(on.begin(), on.end(), position,
                                                 [](double q, std::size_t o) { return q < static_cast<double>(o); });
                if (it != on.end() && static_cast<double>(*it) <= p)
                    p = std::nextafter(static_cast<double>(*it), position);
            }
            return heldAt(c, p);
        };
        // The fade toward a bound: to its target at the ramp's end, falling and rising no faster than kEdgeSeconds.
        const auto fade = [&](int samples) {
            const float most = static_cast<float>(static_cast<double>(samples) / c.edgeSamples);
            return std::clamp(edgeTarget(c, ahead(samples)), edge_ - most, edge_ + most);
        };
        float edge = fade(ramp);
        if (!inside(c, ahead(ramp))) {
            // Past a bound nothing is read: what plays fades where it is.
            const float factor = edge_ > 0.0f ? edge / edge_ : 0.0f;
            lanes_.scale(factor, ramp);
            tNoiseL_ = noiseL_ * factor;
            tNoiseR_ = noiseR_ * factor;
            dNoiseL_ = (tNoiseL_ - noiseL_) / static_cast<float>(ramp);
            dNoiseR_ = (tNoiseR_ - noiseR_) / static_cast<float>(ramp);
            edge_ = edge;
            counter_ = ramp;
            glide_ = 0;
            report_.position = position;
            return;
        }
        int segment = -1;
        int n = targets(c, ahead(ramp), edge, segment);
        if (glide_ == 0 && segment != laneSegment_ && laneSegment_ >= 0 && segment >= 0) {
            glide_ = 2;
            ramp = c.glide;
            edge = fade(ramp);
            n = targets(c, ahead(ramp), edge, segment);
        }
        if (glide_ == 2) {
            // A lane whose partial changes fades where it is before it moves.
            for (int i = 0; i < n; ++i) {
                const auto s = static_cast<std::size_t>(i);
                if (tTrack_[s] != laneTrack_[s]) {
                    tL_[s] = tR_[s] = 0.0f;
                    tHz_[s] = 0.0f;
                }
            }
        } else {
            for (int i = 0; i < kPartialLimit; ++i)
                laneTrack_[static_cast<std::size_t>(i)] = i < n ? tTrack_[static_cast<std::size_t>(i)] : -1;
            laneSegment_ = segment;
        }
        lanes_.retarget(n, tHz_.data(), tL_.data(), tR_.data(), ramp);
        dNoiseL_ = (tNoiseL_ - noiseL_) / static_cast<float>(ramp);
        dNoiseR_ = (tNoiseR_ - noiseR_) / static_cast<float>(ramp);
        edge_ = edge;
        counter_ = ramp;
        if (glide_ > 0)
            --glide_;
        report_.position = position;
    }

    // One noise frame shaped at `position`, overlap-added into the next noiseHop_ samples.
    void noiseFrame(const Call& c, double head) noexcept HBA_NONBLOCKING {
        const double position = heldAt(c, head);
        if (inside(c, position)) {
            const partial::FrameRead r = frameAt(c, position);
            partial::NoiseRead read;
            partial::readNoise(*c.model, r, read);
            if (c.law.formantRatio != 1.0)
                partial::shapeOf(*c.model, r, read, env_);
            partial::noiseBands(read, c.law, env_, noiseBands_);
        }
        const partial::NoiseRead& bands = noiseBands_; // past a bound, the last shape read
        const bool stereo = c.out == partial::LaneOut::stereo;
        std::array<float, PartialModel::kBands> pL{}, pR{};
        float totalL = 0.0f, totalR = 0.0f;
        for (std::size_t b = 0; b < PartialModel::kBands; ++b) {
            pL[b] = c.out == partial::LaneOut::middle ? middlePower(bands, b) : bands.left[b];
            pR[b] = bands.right[b];
            totalL += pL[b];
            totalR += pR[b];
        }
        const int n = noiseN_, half = n / 2;
        const double binHz = c.rate / static_cast<double>(n);
        // Each bin takes the bands' power under the source frequencies it plays at this pitch.
        std::size_t band = 0;
        double belowL = 0.0, belowR = 0.0; // the power of the bands under `band`
        const auto upTo = [&](double f, const std::array<float, PartialModel::kBands>& p, double below) {
            if (band >= PartialModel::kBands)
                return below;
            const double e0 = partial::bandEdge(*c.model, band);
            const double e1 = partial::bandEdge(*c.model, band + 1);
            return below + static_cast<double>(p[band]) * std::clamp(f - e0, 0.0, e1 - e0) / (e1 - e0);
        };
        const auto advance = [&](double f) {
            while (band < PartialModel::kBands && f >= partial::bandEdge(*c.model, band + 1)) {
                belowL += pL[band];
                belowR += pR[band];
                ++band;
            }
        };
        const bool whiteL = !(totalL > 1.0e-20f), whiteR = !(totalR > 1.0e-20f);
        double edge = 0.5 * binHz / c.pitch;
        advance(edge);
        double lastL = upTo(edge, pL, belowL), lastR = upTo(edge, pR, belowR);
        const double scaleL = whiteL ? 1.0 / (half - 1) : 1.0 / totalL;
        const double scaleR = whiteR ? 1.0 / (half - 1) : 1.0 / totalR;
        reL_[0] = imL_[0] = reR_[0] = imR_[0] = 0.0f;
        for (int k = 1; k < half; ++k) {
            edge = (static_cast<double>(k) + 0.5) * binHz / c.pitch;
            advance(edge);
            const double cl = upTo(edge, pL, belowL), cr = upTo(edge, pR, belowR);
            const double shareL = whiteL ? 1.0 : cl - lastL, shareR = whiteR ? 1.0 : cr - lastR;
            lastL = cl;
            lastR = cr;
            const float rho = band < PartialModel::kBands ? bands.coherence[band] : 1.0f;
            const auto mL = static_cast<float>(n * std::sqrt(std::max(0.0, shareL * scaleL) * 0.5));
            const auto mR = static_cast<float>(n * std::sqrt(std::max(0.0, shareR * scaleR) * 0.5));
            const float tl = turns(), tw = turns();
            const float cl0 = cosTurns(tl), sl0 = sinTurns(tl);
            const auto ki = static_cast<std::size_t>(k);
            reL_[ki] = mL * cl0;
            imL_[ki] = mL * sl0;
            if (stereo) {
                const float other = std::sqrt(std::max(0.0f, 1.0f - rho * rho));
                reR_[ki] = mR * (rho * cl0 + other * cosTurns(tw));
                imR_[ki] = mR * (rho * sl0 + other * sinTurns(tw));
            } else {
                reR_[ki] = imR_[ki] = 0.0f;
            }
        }
        const auto top = static_cast<std::size_t>(half);
        reL_[top] = imL_[top] = reR_[top] = imR_[top] = 0.0f;
        fft_->inverseStereo(reL_.data(), imL_.data(), reR_.data(), imR_.data(), timeL_.data(), timeR_.data());
        for (int i = 0; i < half; ++i) {
            const auto a = static_cast<std::size_t>(i), b = static_cast<std::size_t>(i + half);
            blockL_[a] = tailL_[a] + window_[a] * timeL_[a];
            blockR_[a] = tailR_[a] + window_[a] * timeR_[a];
            tailL_[a] = window_[b] * timeL_[b];
            tailR_[a] = window_[b] * timeR_[b];
        }
        noisePos_ = 0;
    }

    float turns() noexcept HBA_NONBLOCKING {
        return static_cast<float>(rng_.nextU32() >> 8u) * (1.0f / 16777216.0f) - 0.5f;
    }
    static float sinTurns(float t) noexcept HBA_NONBLOCKING { return partial::lanes_detail::sineTurns(t); }
    static float cosTurns(float t) noexcept HBA_NONBLOCKING {
        return partial::lanes_detail::sineTurns(partial::lanes_detail::wrapTurns(t + 0.25f));
    }

    struct Event {
        int at = 0;
        int onset = 0;
        bool restart = false; // else an attack's start
        double reaches = 0.0; // the sample the head reaches the onset at
    };

    // The onsets a piece's read reaches: attack starts and, going forward, lane restarts, in sample order.
    static int events(const Call& c, double p0, int n, std::array<Event, 8>& out) noexcept HBA_NONBLOCKING {
        const auto& on = c.model->onsets;
        int count = 0;
        if (on.empty() || c.step == 0.0)
            return 0;
        const double s = std::abs(c.step);
        const double lead = kAttackLeadSeconds * c.rate;
        const double above = (kAttackHoldSeconds + kAttackFadeSeconds) * c.rate;
        const auto push = [&](double at, int onset, bool restart, double reaches) {
            const double j = std::ceil(at);
            if (j >= 0.0 && j < static_cast<double>(n) && count < static_cast<int>(out.size()))
                out[static_cast<std::size_t>(count++)] = {static_cast<int>(j), onset, restart, reaches};
        };
        if (c.step > 0.0) {
            const double from = p0 - s, to = p0 + s * (static_cast<double>(n) + lead);
            auto it = std::upper_bound(on.begin(), on.end(), from,
                                       [](double q, std::size_t o) { return q < static_cast<double>(o); });
            for (; it != on.end() && static_cast<double>(*it) <= to; ++it) {
                const auto i = static_cast<int>(it - on.begin());
                const double k = (static_cast<double>(*it) - p0) / s;
                // A head already inside the lead (one that stood or turned there) starts the attack now, late.
                push(k >= 0.0 && k < lead ? 0.0 : k - lead, i, false, k);
                push(k, i, true, k);
            }
        } else {
            const double from = p0 - s * (static_cast<double>(n) + above), to = p0 + s;
            auto it = std::lower_bound(on.begin(), on.end(), from,
                                       [](std::size_t o, double q) { return static_cast<double>(o) < q; });
            for (; it != on.end() && static_cast<double>(*it) < to; ++it)
                push((p0 - static_cast<double>(*it)) / s - above, static_cast<int>(it - on.begin()), false, 0.0);
        }
        std::sort(out.begin(), out.begin() + count, [](const Event& a, const Event& b) {
            return a.at < b.at || (a.at == b.at && !a.restart && b.restart);
        });
        return count;
    }

    void piece(const Call& c, double p0, float* left, float* right, int n) noexcept HBA_NONBLOCKING {
        std::array<Event, 8> ev{};
        const int count = events(c, p0, n, ev);
        int next = 0;
        int j = 0;
        while (j < n) {
            while (next < count && ev[static_cast<std::size_t>(next)].at <= j) {
                const Event& e = ev[static_cast<std::size_t>(next++)];
                const auto& m = *c.model;
                const double o = static_cast<double>(m.onsets[static_cast<std::size_t>(e.onset)]);
                if (e.restart) {
                    // Under the attack whole the lanes restart in its phases; else they glide on.
                    if (covered(o))
                        restart(c, e.onset);
                    else
                        counter_ = 0;
                } else {
                    bool playing = false;
                    for (const auto& s : splices_)
                        playing = playing || (s.active && s.origin == o && s.outStep == 0.0f && s.dir == c.dir);
                    if (!playing) {
                        const double reach = m.rate * c.pitch;
                        const double lead = kAttackLeadSeconds * c.rate;
                        const double before = e.reaches - static_cast<double>(j);
                        const bool late = c.dir > 0 && before < lead - 1.0;
                        Splice s = spliceAt(c,
                                            c.dir < 0 ? o + (kAttackHoldSeconds + kAttackFadeSeconds) * reach
                                            : late    ? o - before * reach / c.rate
                                                      : o - kAttackLeadSeconds * reach,
                                            o, 1);
                        if (late) {
                            s.entry = 0.0f;
                            s.entryStep = static_cast<float>(1.0 / std::max(1.0, kEntrySeconds * c.rate));
                        }
                        addSplice(c, s);
                    }
                }
            }
            if (counter_ == 0)
                control(c, p0 + c.step * static_cast<double>(j));
            int len = std::min(n - j, std::min(counter_, noiseHop_ - noisePos_));
            if (next < count)
                len = std::min(len, ev[static_cast<std::size_t>(next)].at - j);
            len = std::max(len, 1);
            lanes_.render(left + j, right != nullptr ? right + j : nullptr, len, c.lane, c.out);
            addNoise(left + j, right != nullptr ? right + j : nullptr, len);
            splice(c, p0 + c.step * static_cast<double>(j), left + j, right != nullptr ? right + j : nullptr, len);
            counter_ -= len;
            if (counter_ == 0)
                landNoise();
            noisePos_ += len;
            j += len;
            if (noisePos_ >= noiseHop_)
                noiseFrame(c, p0 + c.step * static_cast<double>(j));
        }
    }

    void addNoise(float* left, float* right, int n) noexcept HBA_NONBLOCKING {
        const auto at = static_cast<std::size_t>(noisePos_);
        for (int i = 0; i < n; ++i) {
            left[i] += noiseL_ * blockL_[at + static_cast<std::size_t>(i)];
            noiseL_ += dNoiseL_;
        }
        if (right != nullptr)
            for (int i = 0; i < n; ++i) {
                right[i] += noiseR_ * blockR_[at + static_cast<std::size_t>(i)];
                noiseR_ += dNoiseR_;
            }
        else
            noiseR_ += dNoiseR_ * static_cast<float>(n);
    }

    // The verbatim attacks over n samples of the bank's own sound, which they take their share of.
    void splice(const Call& c, double position, float* left, float* right, int n) noexcept HBA_NONBLOCKING {
        const SampleView& file = c.view->file;
        const double speed = file.rate / c.rate * c.pitch;
        const double tick = 1.0 / c.rate;
        const auto fall = static_cast<float>(1.0 / c.edgeSamples);
        const bool middle = c.out == partial::LaneOut::middle;
        // A read not folding keeps to the file's [first, frames): the loop it left, or never had, does not bound it.
        const double lo = static_cast<double>(file.first), hi = static_cast<double>(file.frames);
        bool any = false, held = false;
        for (auto& s : splices_) {
            if (!s.active)
                continue;
            any = true;
            if (s.folds && !(c.looped && sameSpan(s.span, c.loop))) {
                // Its loop moved or was left: it gives way where it reads.
                unfold(s);
                if (s.outStep == 0.0f)
                    s.outStep = fall;
            }
            if (s.verbatim && !verbatim_)
                s.outStep = fall;
            held = held || (s.verbatim && s.outStep == 0.0f && !s.frozen);
        }
        if (verbatim_ && !held && inside(c, position)) {
            // The window has moved onto a region without a clean frame. Enter its own read with a fade.
            Splice s = spliceAt(c, position, position, c.dir);
            s.verbatim = true;
            s.entry = 0.0f;
            s.entryStep = fall;
            addSplice(c, s);
        } else if (!any) {
            report_.attack = 0.0f;
            return;
        }
        float share = 0.0f;
        for (int i = 0; i < n; ++i) {
            float g = 0.0f, sl = 0.0f, sr = 0.0f;
            for (auto& s : splices_) {
                if (!s.active)
                    continue;
                float law = 0.0f;
                if (!s.frozen) {
                    law = s.verbatim ? 1.0f : static_cast<float>(attackGain(s.seconds, s.fromStart));
                    if (!s.folds) {
                        // Toward a bound the read fades out and holds past it; the fade moves no faster than over
                        // kEdgeSeconds either way.
                        const double room = s.dir > 0 ? hi - s.pos : s.pos - lo;
                        const auto target = static_cast<float>(std::clamp(room / speed / c.edgeSamples, 0.0, 1.0));
                        s.edge = std::clamp(target, s.edge - fall, s.edge + fall);
                        if (!(room > 0.0) || !(s.pos >= lo && s.pos < hi))
                            s.frozen = true;
                    }
                    if (!s.frozen)
                        reader_.read(file, s.folds ? foldIntoLoop(s.span, s.pos) : s.pos, speed,
                                     s.folds ? s.span : LoopSpan{}, s.lastL, s.lastR);
                    const int travel = s.sense * s.dir;
                    if (!s.verbatim && ((travel > 0 && s.seconds >= kAttackHoldSeconds + kAttackFadeSeconds) ||
                                        (travel < 0 && s.seconds <= -kAttackLeadSeconds)))
                        s.active = false;
                    s.pos += static_cast<double>(s.dir) * speed;
                    s.seconds += static_cast<double>(travel) * tick;
                    if (s.entry < 1.0f)
                        s.entry = std::min(1.0f, s.entry + s.entryStep);
                    s.law = law;
                } else {
                    s.edge = std::max(0.0f, s.edge - fall);
                    if (s.edge <= 0.0f)
                        s.active = false;
                    law = s.law;
                }
                const float entry = s.entry >= 1.0f ? 1.0f : 0.5f - 0.5f * std::cos(static_cast<float>(kPi) * s.entry);
                const float gain = law * entry * s.edge * s.out;
                if (s.outStep > 0.0f) {
                    s.out -= s.outStep;
                    if (s.out <= 0.0f)
                        s.active = false;
                }
                g += gain;
                sl += gain * s.lastL;
                sr += gain * s.lastR;
            }
            if (g > 1.0f) {
                sl /= g;
                sr /= g;
                g = 1.0f;
            }
            const float keep = 1.0f - g;
            if (right != nullptr) {
                left[i] = keep * left[i] + sl;
                right[i] = keep * right[i] + sr;
            } else {
                left[i] = keep * left[i] + (middle ? 0.5f * (sl + sr) : sl);
            }
            share = g;
        }
        report_.attack = share;
    }

    partial::PartialLanes lanes_;
    SampleReader reader_;
    SpectralEnvelope env_;
    std::unique_ptr<RealFft<kMaxNoiseFft>> fft_;
    XorShift32 rng_;
    std::array<Splice, 2> splices_{};
    partial::NoiseRead noiseBands_{};
    std::vector<float> tHz_, tL_, tR_;
    std::vector<std::int32_t> tTrack_, laneTrack_;
    std::vector<float> window_, blockL_, blockR_, tailL_, tailR_, reL_, imL_, reR_, imR_, timeL_, timeR_;
    int maxNoise_ = 512;
    int noiseN_ = 512;
    int noiseHop_ = 256;
    int noisePos_ = 256;
    float noiseL_ = 0.0f, noiseR_ = 0.0f, dNoiseL_ = 0.0f, dNoiseR_ = 0.0f, tNoiseL_ = 0.0f, tNoiseR_ = 0.0f;
    float edge_ = 0.0f;
    int counter_ = 0;
    int glide_ = 0;
    int laneSegment_ = -1;
    double lastPos_ = 0.0;
    double lastStep_ = 0.0;
    int lastFrames_ = 0;
    double lastPitch_ = 1.0;
    double lastShift_ = 0.0;
    bool pending_ = false;
    bool started_ = false;
    bool verbatim_ = false;
    PartialReport report_;
};

} // namespace hba::dsp
