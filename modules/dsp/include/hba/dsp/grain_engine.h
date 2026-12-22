// SPDX-License-Identifier: GPL-3.0-or-later
// Granular: windowed grains taken where the head is, each read at the played pitch and overlapped, so the head's
// speed and the pitch part (hba/dsp/sample_view.h has the calls every sample engine shares).
//
// Each tap is a stream of grains reading kGrainTapSpanSeconds x Spacing x its index behind the head, quieter than
// the one before (grain_law.h). A new grain starts every Size / Density, Jitter from where the head is, and Smooth
// looks for the start within reach that lines its waveform up with the grain already playing; at the read's own
// speed that is the file played through unbroken. Grains are summed over their windows' sum wherever that passes
// one, so overlapping windows of any Taper sum to one, and Density below two leaves the gaps a pulse should have. A
// grain reads at most kGrainReachSeconds of the file: where Size at the read's speed would read more, it is shorter.
//
// Hits keep their attacks (sample_onsets.h): where the engine starts and where the head crosses an onset, the file is
// read verbatim through the attack and the grains take over after it, already overlapped as if they had been
// playing. A grain stops short of the next onset ahead of it, so a stretch leaves a gap before a hit rather than an
// early copy of it, and no grain re-reads the attack once it has played. Every tap that reaches a hit plays its
// attack, and the copies are scaled together by how they line up (setLevel), so a hit peaks where the file's does at
// any Taps and Spacing, in step or apart, while the grains between hits keep the taps' own level.
//
// A head that stays (step 0) holds what is where it is, at its own level. One on an onset (closer to it than an
// attack's lead, or than the shortest grain fits before it) plays the attack and then holds what follows the attack's
// hold; one before an onset never reaches it, so neither its start's attack nor its grains play it, and grains closer
// to it than their size are shortened to end before it.
//
// The head's step and the pitch hold for a whole call and move every grain sounding; Size, Density, Jitter, Spread,
// Smooth and Taper are taken by a grain when it starts and kept for its life; the taps' levels (Taps, Spacing) glide
// over kGrainTapGlideSeconds. A jump of the head crosses over in kGrainCrossSeconds; a move of less than that each
// call, or a wrap at the loop, is followed with no crossing. A grain or an attack reads the bounds and the loop it
// began with for its whole life, so moving First, End or the loop never moves a read already sounding: one whose
// read from there on leaves where reads may now go (or comes within its kernel of frames given up) fades over a
// crossing while its stream starts again inside, so frames given up must stay readable that long. Inside a loop longer
// than a grain, grains end at its end and the next begins at its start as they fade; inside a shorter one, grains read
// round it. A grain that reaches the cut no sooner than the head plays on to it, with no successor re-reading the end.
//
// A voice spends at most grainWorkAllowance a sample (grain_law.h), measured in the frames its reads weigh. Where
// Density and Taps would cost more, the quietest taps lay fewer grains (grainTapDensity; the report's `density`), at
// a read's cost of late, so a setting thins as a modulation sweeps it and plays as it did wherever it fits. Where the
// grains already sounding cost more than births can follow (the pitch or Size moved, or the reads near a bound), the
// quietest fade out over a crossing until those left fit. Under a full attack a grain reads nothing. A render with no
// deadline lifts the budget (Params::budget) and plays every grain.
//
// A one-frame call does the per-sample work only: onsets are looked up in what OnsetFinder holds, and a grain's
// values are made when it starts.
#pragma once

#include <hba/dsp/grain_law.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/random.h>
#include <hba/dsp/sample_onsets.h>
#include <hba/dsp/sample_reader.h>
#include <hba/dsp/sample_view.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <tuple>
#include <vector>

namespace hba::dsp {

inline constexpr double kGrainTapGlideSeconds = 0.01;

class GrainEngine {
  public:
    struct Params {
        double size = 40.0; // ms
        double density = 2.0;
        double jitter = 0.03;
        double spread = 0.0;
        double smooth = 1.0;
        double spacing = 0.0;
        int taps = 1; // 1..8: the Taps row's choice + 1
        GrainTaper taper = GrainTaper::smooth;
        // Off where nothing waits for the audio (a bounce, a print): every tap lays every grain and none is shed, at
        // every rate, so what is rendered at 192 kHz is what an unbudgeted voice plays.
        bool budget = true;
        // Lines grains up on tones down to 41 Hz, for material with bass in it and no pitch of its own to set Size by.
        // Off, tones under about 100 Hz drift.
        bool lowTones = false;
    };

    static constexpr int kMaxGrains = 192;

    // What the editor draws: each grain sounding, where it is in the file, how far it reads, how loud it is and where
    // in its window. `level` is GrainWindows::at(taper, age) but where the grain fades in, is cut, stops before an
    // onset or holds at a bound: what it sounded at the last sample, before its tap's attack and normaliser.
    enum class MarkAt { next, played };
    struct Mark {
        float position = 0.0f; // file frames, where it reads next, or last read for MarkAt::played
        float span = 0.0f;     // file frames still to read, negative when reading backwards
        float level = 0.0f;    // its window and fades at the last sample
        float age = 0.0f;      // where in its window it was then: 0 at its birth, 1 at its end
        GrainTaper taper = GrainTaper::smooth;
        std::uint8_t tap = 0;
    };
    struct Report {
        int count = 0;
        std::array<Mark, 64> grains{};
        // The Density each tap's grains start at: Density, or less where the voice's budget thins them, and 0 past
        // Taps (grainTapShare, grain_law.h).
        std::array<float, kGrainMaxTaps> density{};
        // A tap within Taps that has not started: its head, Spacing behind the voice's, has not yet reached where the
        // voice started (outside a loop), so it lays nothing and its density reads 0 without being thinned.
        std::array<bool, kGrainMaxTaps> waiting{};
    };

    void prepare(double maxRate) {
        reader_.prepare();
        windows_ = &GrainWindows::shared();
        finder_.prepare(4096);
        // An attack's span as tapsPeak samples it above kMeasureRate, and its read from as far before it.
        const auto span = static_cast<std::size_t>(
            std::ceil((kAttackLeadSeconds + kAttackHoldSeconds + kAttackFadeSeconds) * kMeasureRate) + 2.0);
        copyEnvelope_.assign(span, 0.0f);
        copyLeft_.assign(2 * span, 0.0f);
        copyRight_.assign(2 * span, 0.0f);
        // A track holds an attack's whole length at the highest rate: copies further apart than that never overlap.
        trackLength_ =
            static_cast<std::int64_t>(std::ceil((kAttackLeadSeconds + kAttackHoldSeconds + kAttackFadeSeconds) *
                                                std::max(std::isfinite(maxRate) ? maxRate : 0.0, kMeasureRate))) +
            2;
        const auto slots = static_cast<std::size_t>(kAttackTracks * trackLength_);
        trackCoord_.assign(slots, kNoCoord);
        trackLeft_.assign(slots, 0.0f);
        trackRight_.assign(slots, 0.0f);
        reset(0u);
    }

    void start(const SampleView& view, const SampleHead& head, double rate,
               std::uint32_t seed) noexcept HBA_NONBLOCKING {
        (void)view;
        (void)rate;
        reset(seed);
        origin_ = head.position;
        reachLo_ = reachHi_ = head.position;
        started_ = true;
    }

    void render(const SampleView& view, const SampleHead& head, double rate, double pitchRatio, const Params& params,
                float* left, float* right, int frames) noexcept HBA_NONBLOCKING {
        const SampleReader::SeamScope seams(reader_);
        attacked_ = false;
        weighed_ = 0.0;
        compared_ = 0.0;
        frames_ = std::max(frames, 0);
        for (int n = 0; n < frames; ++n) {
            left[n] = 0.0f;
            if (right != nullptr)
                right[n] = 0.0f;
        }
        if (!started_ || windows_ == nullptr || !readable(view) || !(rate > 0.0) || frames <= 0 ||
            !std::isfinite(head.position) || !std::isfinite(head.step))
            return;
        Call c = call(view, head, rate, pitchRatio, params, frames);
        rebound(c);
        for (int k = 0; k < kGrainMaxTaps; ++k)
            if (k < c.taps || streams_[static_cast<std::size_t>(k)].live)
                prepareStream(c, k);
        checkAhead(c);
        const bool mono = right == nullptr;
        int active = 0;
        for (int k = 0; k < kGrainMaxTaps; ++k)
            if (const Stream& s = streams_[static_cast<std::size_t>(k)]; k < c.taps || s.live || s.gain > 0.0)
                active = k + 1;
        for (int n = 0; n < frames; ++n) {
            for (int k = 0; k < active; ++k)
                stepStream(c, k, n);
            // Each stream's attacks first: how much room they leave the grains.
            std::array<double, kGrainMaxTaps> attack{}, attackL{}, attackR{};
            attackReads_ = 0;
            for (int k = 0; k < active; ++k) {
                const auto i = static_cast<std::size_t>(k);
                for (auto& at : streams_[i].attacks)
                    attackSample(c, at, streams_[i].gain, attack[i], attackL[i], attackR[i]);
                if (attack[i] > 1.0) {
                    attackL[i] /= attack[i];
                    attackR[i] /= attack[i];
                    attack[i] = 1.0;
                }
            }
            // Every grain's window first, then the reads two at a time, then the sums in the grains' order.
            int reads = 0, stepped = 0, fading = 0;
            for (std::size_t w = 0; w < live_.size(); ++w)
                for (std::uint64_t bits = live_[w]; bits != 0; bits &= bits - 1, ++stepped) {
                    Grain& g = grains_[w * 64 + static_cast<std::size_t>(std::countr_zero(bits))];
                    if (stepGrain(c, g, attack, pending_[static_cast<std::size_t>(reads)]))
                        ++reads;
                    fading += g.active && g.cutLeft >= 0.0 ? 1 : 0;
                }
            for (int j = 0; j + 1 < reads; j += 2)
                reader_.read(*c.view, c.rho, c.keep, pending_[static_cast<std::size_t>(j)].read,
                             pending_[static_cast<std::size_t>(j + 1)].read);
            if (reads % 2 != 0) {
                auto& q = pending_[static_cast<std::size_t>(reads - 1)].read;
                q.taps = reader_.read(*c.view, *q.bounds, q.position, c.rho, *q.fold, q.left, q.right, c.keep);
            }
            std::array<double, kGrainMaxTaps> numL{}, numR{}, den{}, squares{};
            double weighed = 0.0;
            for (int j = 0; j < reads; ++j) {
                const Pending& q = pending_[static_cast<std::size_t>(j)];
                weighed += q.read.taps;
                const auto i = static_cast<std::size_t>(q.stream);
                const double w = q.w;
                if (mono) {
                    numL[i] += w * q.read.left;
                    numR[i] += w * q.read.right;
                } else {
                    numL[i] += w * q.panL * q.read.left;
                    numR[i] += w * q.panR * q.read.right;
                }
                den[i] += w;
                squares[i] += w * w;
            }
            // A read's cost is learnt from reads alone (grains under an attack read nothing now and will later): at
            // first the mean of the reads so far and the estimate, which counts as kGrainShedSeconds of them (the first
            // reads may be whole frames, which cost one), and then over the last kGrainWorkSeconds.
            if (reads > 0) {
                readSamples_ += 1.0;
                readWork_ += std::max(workGlide_, 1.0 / (readSamples_ + kGrainShedSeconds * c.rate)) *
                             (weighed * c.frameWork / reads + kGrainWork - readWork_);
            }
            weighed = weighed * c.frameWork + kGrainWork * stepped;
            recent_ += recentGlide_ * (weighed - recent_);
            if (++shedClock_ >= kGrainShedEvery) {
                shedClock_ = 0;
                if (stepped > 0)
                    shed(c, stepped, fading);
            }
            weighed_ += weighed;
            double outL = 0.0, outR = 0.0;
            for (int k = 0; k < active; ++k) {
                Stream& s = streams_[static_cast<std::size_t>(k)];
                s.gain += (s.target - s.gain) * glide_;
                if (s.gain < 1.0e-6 && s.target == 0.0 && s.grains == 0 && !anyAttack(s)) {
                    s.gain = 0.0;
                    continue;
                }
                const auto i = static_cast<std::size_t>(k);
                s.coherence += (s.coherent - s.coherence) * glide_;
                const double norm = 1.0 / grainOverlapNormaliser(den[i], squares[i], s.coherence);
                const double a = attack[i];
                outL += s.gain * (attackL[i] + (1.0 - a) * numL[i] * norm);
                outR += s.gain * (attackR[i] + (1.0 - a) * numR[i] * norm);
            }
            if (mono) {
                left[n] = static_cast<float>(view.channels > 1 ? 0.5 * (outL + outR) : outL);
            } else {
                left[n] = static_cast<float>(outL);
                right[n] = static_cast<float>(outR);
            }
        }
        const double end = head.position + head.step * frames;
        reachLo_ = std::min(reachLo_, std::min(head.position, end));
        reachHi_ = std::max(reachHi_, std::max(head.position, end));
    }

    // The grains sounding now; where more sound than the report holds, the loudest. MarkAt::played puts the
    // position and span at the same sample as the level and age, in the direction heard after any reflection.
    void report(Report& out, MarkAt when = MarkAt::next) const noexcept HBA_NONBLOCKING {
        out.count = 0;
        for (int k = 0; k < kGrainMaxTaps; ++k) {
            const auto at = static_cast<std::size_t>(k);
            out.density[at] = k < taps_ ? static_cast<float>(played_[at]) : 0.0f;
            out.waiting[at] = k < taps_ && !streams_[at].live;
        }
        constexpr int capacity = static_cast<int>(std::tuple_size_v<decltype(out.grains)>);
        for (const auto& g : grains_) {
            if (!g.active)
                continue;
            Mark m;
            const bool played = when == MarkAt::played;
            const double at = played ? g.pos - g.dir * lastRho_ : g.pos;
            int dir = g.dir;
            if (played && g.fold && g.loop.wrap == LoopWrap::pingPong) {
                const double phase = lapNear(g.loop, at + kPingPongTurn) - g.loop.a;
                if (phase > g.loop.length() || (phase == g.loop.length() && dir > 0) || (phase == 0.0 && dir < 0))
                    dir = -dir;
            }
            m.position = static_cast<float>(g.fold ? foldIntoLoop(g.loop, at) : at);
            m.span = static_cast<float>(dir * std::max(0.0, g.len - (played ? g.played : g.age)) * lastRho_);
            m.level = static_cast<float>(g.gain);
            m.age = static_cast<float>(std::clamp(g.played / g.len, 0.0, 1.0));
            m.taper = g.taper;
            m.tap = g.stream;
            if (out.count < capacity) {
                out.grains[static_cast<std::size_t>(out.count++)] = m;
                continue;
            }
            std::size_t quietest = 0;
            for (std::size_t i = 1; i < out.grains.size(); ++i)
                if (out.grains[i].level < out.grains[quietest].level)
                    quietest = i;
            if (m.level > out.grains[quietest].level)
                out.grains[quietest] = m;
        }
    }

    // Whether the last call played any of an attack: the file read verbatim around an onset (sample_onsets.h).
    bool attacked() const noexcept HBA_NONBLOCKING { return attacked_; }

    // What the last call cost, in frames weighed a sample (grain_law.h): its grains' reads and Smooth's searches.
    double weighed() const noexcept HBA_NONBLOCKING {
        return frames_ > 0 ? (weighed_ + kGrainCompareWork * compared_) / frames_ : 0.0;
    }

    // How many grains are sounding.
    int sounding() const noexcept HBA_NONBLOCKING {
        int n = 0;
        for (const auto& g : grains_)
            n += g.active ? 1 : 0;
        return n;
    }

  private:
    struct Grain {
        double pos = 0.0; // file frames
        double age = 0.0; // output samples
        double len = 1.0;
        double stop = 0.0; // the onset it falls silent at
        double edge = 0.0; // where a held grain ends, in read coordinates
        double fadeIn = 0.0, fadeInLen = 0.0;
        double cutLeft = -1.0, cutLen = 1.0;
        double holdW = 1.0;
        double gain = 0.0, played = 0.0; // its window and fades at the last sample, and its age then
        // Read coordinates: how far ahead it was checked for an onset, and the furthest it may read
        // (kGrainReachSeconds from where it began).
        double clear = 0.0, limit = 0.0;
        double panL = 1.0, panR = 1.0;
        std::int8_t dir = 1;
        std::uint8_t stream = 0;
        GrainTaper taper = GrainTaper::smooth;
        bool active = false, fold = false, hold = false, stops = false;
        // What it reads, from its birth: the view's bounds, and the loop the reads fold in (inactive: none).
        SampleBounds bounds{};
        LoopSpan loop{};
    };

    struct Attack {
        bool on = false, pending = false, fromStart = false, rolled = false;
        int dir = 1;
        double onset = 0.0;                                    // file frames
        double hit = std::numeric_limits<double>::quiet_NaN(); // the hit's onset it plays, as its copies share it
        double phase = 0.0; // output samples from the onset (from the start for fromStart)
        double begin = 0.0; // the phase it starts sounding at
        double ramp = 0.0;  // samples its gain rises over from `begin` (0: the law's own)
        double pos = 0.0;
        double cutLeft = -1.0, cutLen = 1.0;
        double stop = 0.0; // a start's attack on a head that stays ends before an onset it would otherwise read
        bool stops = false;
        // Its sound against its stream's gain (setLevel), what it leaves the grains not: the level it plays at, the
        // level it falls to over an attack's lead and how far a sample, and the stream gain, the taps' normalisation
        // and the lineup it was set for.
        double level = 1.0, target = 1.0, fall = 0.0;
        double cap = 1.0, norm = 1.0;
        int taps = 1;
        double lag = 0.0;
        SampleBounds bounds{}; // as a grain's
        LoopSpan loop{};
        int track = -1;         // the copies' track it reads on (joinTrack), else none
        std::int64_t coord = 0; // where on it: one further every sample
        std::int64_t from = 0;  // where it joined
        std::int64_t alone = 0; // where it stops reading alone: a copy before it read on from there
    };

    // Copies of one hit, or of the voice's start, read the same frames a few samples apart: tap k's a whole number of
    // samples after another's, or Spacing behind it round a loop. A track holds what its copies read by where on it,
    // so each place is read once while they sound: where it was, the furthest place read and its position, and on
    // which hit, file, bounds and loop.
    struct Track {
        bool live = false, fromStart = false;
        double key = 0.0; // the hit's onset, or for the start the voice's origin
        int dir = 1;
        const float* data = nullptr;
        SampleBounds bounds{};
        LoopSpan loop{};
        std::int64_t refCoord = 0;
        double refPos = 0.0;
    };

    struct AttackRead {
        double at = 0.0;
        SampleBounds bounds{};
        LoopSpan loop{};
        float left = 0.0f, right = 0.0f;
    };

    // A hit, the taps' copies of it, and how much louder they make it (tapsPeak): one level for every tap's attack of
    // it, whichever tap's measures it.
    struct TapsPeak {
        const float* data = nullptr;
        SampleBounds bounds{};
        LoopSpan loop{};
        double onset = 0.0, rho = 0.0;
        int dir = 0, count = 0;
        std::array<GrainTapCopy, kGrainMaxTaps> copies{};
        double peak = 1.0;

        bool same(const TapsPeak& o) const noexcept HBA_NONBLOCKING {
            if (data == nullptr || data != o.data || bounds.first != o.bounds.first ||
                bounds.frames != o.bounds.frames || loop.a != o.loop.a || loop.b != o.loop.b ||
                loop.wrap != o.loop.wrap || onset != o.onset || rho != o.rho || dir != o.dir || count != o.count)
                return false;
            for (int i = 0; i < count; ++i) {
                const GrainTapCopy& m = copies[static_cast<std::size_t>(i)];
                const GrainTapCopy& n = o.copies[static_cast<std::size_t>(i)];
                if (m.tap != n.tap || m.start != n.start || m.behind != n.behind)
                    return false;
            }
            return true;
        }
    };

    struct Stream {
        std::array<Attack, 2> attacks{};
        double head = 0.0;   // its head at the call's start
        double expect = 0.0; // where its head should be at the next call
        // Distances along the head's travel, through a loop's wraps: where the head was at the call's start, how far
        // onsets are known, and how far the head goes in this call.
        double path = 0.0, scanned = 0.0, travel = 0.0;
        double last = 0.0; // its head at the sample before
        double countdown = 0.0;
        double credit = 0.0; // a thinned tap's share of its grains' times, laid when it reaches one
        // Read coordinates: grains laid from the head start beyond the guard (past what the last attack played), and
        // no grain starts before the floor (the last onset the head crossed).
        double guard = -std::numeric_limits<double>::infinity();
        double floor = -std::numeric_limits<double>::infinity();
        double gain = 0.0, target = 0.0;
        // How alike the newest grain is to the one it crosses, and the normalisation's glide toward it.
        double coherent = 1.0, coherence = 1.0;
        double sinceJump = std::numeric_limits<double>::infinity(); // output samples
        double follow = 0.0;                                        // where the newest grain reads now, ended or not
        int followDir = 0;
        LoopSpan followLoop{}; // the loop shorter than itself the newest grain reads round, else none
        int dir = 1;
        int young = -1;
        int grains = 0;
        bool live = false, fresh = true, atEdge = false, seam = false, hasExpect = false, hasLast = false;
        bool scanFromEdge = false; // the scan reached the loop's end: an onset on its start is next
        // The caller moved what the reads may take: onsets are found again, and where a read sounding had to go,
        // a grain where the head is crosses in.
        bool rescan = false, rebound = false;
    };

    // What the reads may take, as the last call left it.
    struct Limits {
        SampleBounds bounds{};
        LoopSpan loop{};
        bool inLoop = false;
        std::array<const float*, 2> channel{};
    };

    // What one call holds still.
    struct Call {
        const SampleView* view = nullptr;
        LoopSpan loop{};
        double rate = 48000.0, rho = 1.0, pitch = 1.0;
        double keep = SampleReader::kKeepHz; // the file's highest frequency heard, in its own Hz
        double step = 1.0, head = 0.0;
        int dir = 1;
        int frames = 0;
        int taps = 1;
        double spacingFrames = 0.0;
        // Output samples between two taps' copies of a hit: Spacing at the head's speed, or at its read's held.
        double lag = 0.0;
        double stopSpan = 1.0;
        double cross = 1.0;
        double lead = 1.0, holdFade = 1.0; // output samples
        double allowance = 0.0;            // frames weighed a sample (grain_law.h)
        double frameWork = 1.0;            // what a frame a read weighs counts
        bool budget = true;
        const Params* params = nullptr;
    };

    static double rise(double u) noexcept HBA_NONBLOCKING {
        return u <= 0.0 ? 0.0 : u >= 1.0 ? 1.0 : 0.5 - 0.5 * std::cos(3.14159265358979323846 * u);
    }

    void reset(std::uint32_t seed) noexcept HBA_NONBLOCKING {
        for (auto& g : grains_)
            g = Grain{};
        live_ = {};
        for (auto& s : streams_) {
            s.attacks = {};
            s.countdown = s.credit = 0.0;
            s.guard = -std::numeric_limits<double>::infinity();
            s.floor = -std::numeric_limits<double>::infinity();
            s.gain = s.target = 0.0;
            s.young = -1;
            s.grains = 0;
            s.coherent = s.coherence = 1.0;
            s.sinceJump = std::numeric_limits<double>::infinity();
            s.follow = 0.0;
            s.followDir = 0;
            s.followLoop = {};
            s.path = s.scanned = s.travel = 0.0;
            s.live = s.atEdge = s.seam = s.hasExpect = s.hasLast = s.scanFromEdge = false;
            s.rescan = s.rebound = false;
            s.fresh = true;
        }
        finder_.reset();
        tracks_ = {};
        peaks_ = {};
        nextPeak_ = 0;
        readWork_ = -1.0;
        readSamples_ = 0.0;
        birthWork_ = 0.0;
        played_ = {};
        shedClock_ = 0;
        recent_ = 0.0;
        random_.seed(seed * 2654435761u + 0x9E3779B9u);
        limitsKnown_ = false;
        started_ = false;
        glideRate_ = 0.0;
        taps_ = 0;
    }

    static bool anyAttack(const Stream& s) noexcept HBA_NONBLOCKING {
        return s.attacks[0].on || s.attacks[0].pending || s.attacks[1].on || s.attacks[1].pending;
    }

    Call call(const SampleView& view, const SampleHead& head, double rate, double pitchRatio, const Params& p,
              int frames) noexcept HBA_NONBLOCKING {
        Call c;
        c.view = &view;
        c.loop = loopSpan(view);
        c.rate = rate;
        c.pitch = std::clamp(std::isfinite(pitchRatio) ? pitchRatio : 1.0, 1.0 / 64.0, 64.0);
        c.rho = view.rate / rate * c.pitch;
        c.keep = SampleReader::kKeepHz / c.pitch;
        c.step = head.step;
        c.head = head.position;
        c.dir = readDirection(head);
        c.frames = frames;
        // Every value in range and a number, whatever the caller sends.
        const auto number = [](double v, double fallback) noexcept HBA_NONBLOCKING {
            return std::isfinite(v) ? v : fallback;
        };
        const Params defaults{};
        params_.size = std::clamp(number(p.size, defaults.size), kGrainSizeMinMs, kGrainSizeMaxMs);
        params_.density = std::clamp(number(p.density, defaults.density), kGrainDensityMin, kGrainDensityMax);
        params_.jitter = std::clamp(number(p.jitter, defaults.jitter), 0.0, 1.0);
        params_.spread = std::clamp(number(p.spread, defaults.spread), 0.0, 1.0);
        params_.smooth = std::clamp(number(p.smooth, defaults.smooth), 0.0, 1.0);
        params_.spacing = std::clamp(number(p.spacing, defaults.spacing), 0.0, 1.0);
        params_.taps = std::clamp(p.taps, 1, kGrainMaxTaps);
        params_.taper = static_cast<GrainTaper>(std::clamp(static_cast<int>(p.taper), 0, kGrainTaperCount - 1));
        params_.budget = p.budget;
        params_.lowTones = p.lowTones;
        c.taps = params_.taps;
        c.spacingFrames = grainTapOffset(1, params_.spacing, view.rate);
        c.lag = c.spacingFrames / (c.step != 0.0 ? std::abs(c.step) : c.rho);
        c.stopSpan = std::max(1.0, kAttackLeadSeconds * rate * c.rho);
        c.cross = std::max(1.0, kGrainCrossSeconds * rate);
        c.lead = kAttackLeadSeconds * rate;
        c.holdFade = (kAttackHoldSeconds + kAttackFadeSeconds) * rate;
        c.params = &params_;
        c.allowance = grainWorkAllowance(rate);
        c.budget = params_.budget;
        c.frameWork = view.channels > 1 ? kGrainStereoWork : 1.0;
        if (rate != workRate_) {
            workRate_ = rate;
            workGlide_ = 1.0 - std::exp(-1.0 / (kGrainWorkSeconds * rate));
            recentGlide_ = 1.0 - std::exp(-1.0 / (kGrainShedSeconds * rate));
        }
        if (readWork_ < 0.0) {
            // Before a grain has read: what a read clear of the bounds costs, and Smooth's search at its own size.
            readWork_ = reader_.taps(view, c.rho, c.keep) * c.frameWork + kGrainWork;
            birthWork_ = params_.smooth > 0.0 ? kGrainSearchWork : 0.0;
        }
        if (rate != glideRate_) {
            glideRate_ = rate;
            glide_ = 1.0 - std::exp(-1.0 / (kGrainTapGlideSeconds * rate));
        }
        lastRho_ = c.rho;
        if (c.taps != taps_) {
            taps_ = c.taps;
            const double norm = grainTapNormalisation(c.taps);
            for (int k = 0; k < kGrainMaxTaps; ++k)
                streams_[static_cast<std::size_t>(k)].target = k < c.taps ? grainTapGain(k) * norm : 0.0;
        }
        return c;
    }

    // The region a stream's grains read, in read coordinates (u = dir x frame): the view, or the loop once the head
    // is in it, and never before where the hit started.
    struct Region {
        double lo = 0.0, hi = 0.0;
        bool loop = false;
    };
    Region region(const Call& c, int dir, double at) const noexcept HBA_NONBLOCKING {
        const SampleView& v = *c.view;
        double lo = static_cast<double>(v.first), hi = static_cast<double>(v.frames) - 1.0;
        Region r;
        r.loop = inLoop(c.loop, at);
        if (r.loop) {
            lo = std::max(lo, c.loop.a);
            hi = std::min(hi, c.loop.b);
        } else if (dir > 0) {
            lo = std::max(lo, std::min(reachLo_, hi));
        } else {
            hi = std::min(hi, std::max(reachHi_, lo));
        }
        r.lo = dir > 0 ? lo : -hi;
        r.hi = dir > 0 ? hi : -lo;
        return r;
    }

    double streamHead(const Call& c, int k, int n) const noexcept HBA_NONBLOCKING {
        double p = c.head + c.step * n - c.dir * c.spacingFrames * k;
        if (inLoop(c.loop, c.head))
            p = foldIntoLoop(c.loop, p);
        return p;
    }

    // Per call: jumps, wraps and turns, and the onsets the head reaches in it.
    void prepareStream(const Call& c, int k) noexcept HBA_NONBLOCKING {
        Stream& s = streams_[static_cast<std::size_t>(k)];
        const double p0 = streamHead(c, k, 0);
        const bool turned = s.hasExpect && c.dir != s.dir;
        s.path += s.travel;
        if (s.rescan) {
            s.rescan = false;
            restartScan(s);
        }
        bool jumped = false;
        if (s.live && s.hasExpect && !turned) {
            const double moved = p0 - s.expect;
            const bool wrapped = inLoop(c.loop, p0) && std::abs(foldIntoLoop(c.loop, s.expect) - p0) < 1.0;
            if (std::abs(moved) > c.cross * c.rho && !wrapped) {
                jump(c, k, p0);
                jumped = true;
            } else if (wrapped && std::abs(moved) > 1.0) {
                // The caller wrapped the head where it was not expected to be: the head goes on, its onsets found
                // again.
                if (!s.seam && !grainsFold(k)) {
                    jump(c, k, p0);
                    jumped = true;
                }
                wrap(s);
                restartScan(s);
            }
        }
        if (s.rebound) {
            s.rebound = false;
            if (s.live && !jumped)
                crossTo(c, k, p0);
        }
        if (turned) {
            s.atEdge = false;
            wrap(s);
            restartScan(s);
        }
        s.dir = c.dir;
        s.head = p0;
        s.expect = streamHead(c, k, c.frames);
        s.hasExpect = true;
        s.travel = std::abs(c.step) * c.frames;
        if (s.live && k >= c.taps && s.grains == 0 && !anyAttack(s) && s.gain < 1.0e-4) {
            s.live = false;
            s.fresh = false;
        }
        if (!s.live || k >= c.taps)
            return;
        if (c.step == 0.0) {
            // A head that stays reaches no onset; one it is on was played when it got there, or at its start.
            if (!std::isfinite(s.floor))
                holdPast(c, s, p0);
            return;
        }
        // The onsets whose attack starts in this call: forward the attack leads the onset by the lead, backward by
        // its hold and fade.
        const double ahead = c.dir > 0 ? c.lead : c.holdFade;
        const double u0 = c.dir * p0;
        const double speed = std::abs(c.step);
        const double end = s.path + speed * (c.frames + ahead);
        if (s.scanned < s.path - speed * ahead - 1.0) {
            s.scanned = s.path - 1.0e-6;
            s.scanFromEdge = false;
        }
        // The travel ahead in read coordinates, a piece at a time: in a loop, each piece ends at its end and the next
        // starts again at its start; a ping-pong loop's head turns at its end and reaches nothing past it.
        const bool looped = c.loop.wrap == LoopWrap::loop && inLoop(c.loop, p0);
        const bool bounces = c.loop.wrap == LoopWrap::pingPong && inLoop(c.loop, p0);
        const double turn = bounces ? kPingPongTurn : 0.0;
        const double lo = c.dir > 0 ? c.loop.a - turn : turn - c.loop.b;
        const double hi = c.dir > 0 ? c.loop.b - turn : turn - c.loop.a;
        for (int piece = 0; piece < 8 && s.scanned < end; ++piece) {
            double from = u0 + (s.scanned - s.path);
            double to = u0 + (end - s.path);
            if (looped) {
                const double laps = std::floor((from - lo) / (hi - lo));
                from -= laps * (hi - lo);
                to = std::min(to - laps * (hi - lo), hi);
                if (s.scanFromEdge)
                    from = std::min(from, lo - 1.0e-6);
            } else if (bounces) {
                to = std::min(to, hi);
                if (to <= from) {
                    s.scanned = end;
                    break;
                }
            }
            s.scanFromEdge = false;
            const double found = finder_.next(*c.view, c.dir * from, c.dir * to);
            if (found == OnsetFinder::kNone) {
                s.scanned += to - std::max(from, looped ? lo : from);
                s.scanFromEdge = looped && to >= hi;
                continue;
            }
            s.scanned += c.dir * found - std::max(from, looped ? lo : from);
            schedule(c, s, found, (s.scanned - s.path) / speed); // when the head gets there, in this call's samples
        }
    }

    // The head is somewhere new to the grains: nothing that held them back holds.
    static void wrap(Stream& s) noexcept HBA_NONBLOCKING {
        s.seam = false;
        s.guard = -std::numeric_limits<double>::infinity();
        s.floor = -std::numeric_limits<double>::infinity();
    }

    // Onsets are found again from where the head is, and none already found waits for it.
    static void restartScan(Stream& s) noexcept HBA_NONBLOCKING {
        for (auto& a : s.attacks)
            if (a.pending)
                a = Attack{};
        s.path = 0.0;
        s.scanned = -1.0e-6;
        s.scanFromEdge = false;
    }

    bool grainsFold(int k) const noexcept HBA_NONBLOCKING {
        for (const auto& g : grains_)
            if (g.active && g.stream == k && g.fold)
                return true;
        return false;
    }

    void schedule(const Call& c, Stream& s, double onset, double at) noexcept HBA_NONBLOCKING {
        // Found again (onsets are looked for again after a wrap, a turn, a jump or a move of the bounds, and a cut
        // that moves moves its own): no two onsets of one file are that close (kOnsetQuietCells).
        const double same = kOnsetQuietCells * kOnsetCellSeconds * c.view->rate;
        for (const auto& a : s.attacks)
            if ((a.on || a.pending) && !a.fromStart && a.dir == c.dir && std::abs(a.onset - onset) < same)
                return;
        Attack& a = freeAttack(s);
        a.pending = true;
        a.dir = c.dir;
        a.onset = a.hit = onset;
        a.begin = -(c.dir > 0 ? c.lead : c.holdFade);
        a.phase = -at; // counts up to the begin as the samples pass
    }

    // A stream's attack not sounding, else the older's place.
    static Attack& freeAttack(Stream& s) noexcept HBA_NONBLOCKING {
        for (auto& a : s.attacks)
            if (!a.on && !a.pending)
                return a = Attack{};
        Attack& a = s.attacks[0].phase >= s.attacks[1].phase ? s.attacks[0] : s.attacks[1];
        return a = Attack{};
    }

    // A tap that Spacing moves past a crossing onto a hit tap 0's attack is playing (the head itself did not jump, so
    // tap 0's attack goes on) plays the hit too, from where it lands: it is one of the hit's copies, so their level
    // holds, where its grains would read the hit at the taps' in-step level over tap 0's.
    void join(const Call& c, int k, double p0) noexcept HBA_NONBLOCKING {
        if (k == 0 || k >= c.taps)
            return;
        for (const Attack& b : streams_[0].attacks) {
            if (!b.on || !std::isfinite(b.hit) || b.cutLeft >= 0.0 || b.dir != c.dir)
                continue;
            const double phase = c.dir * (p0 - b.hit) / c.rho;
            const double begin = -(c.dir > 0 ? c.lead : c.holdFade);
            if (!(phase > begin && phase < (c.dir > 0 ? c.holdFade : c.lead)))
                continue;
            Attack& a = freeAttack(streams_[static_cast<std::size_t>(k)]);
            a.pending = true;
            a.dir = c.dir;
            a.onset = a.hit = b.hit;
            a.begin = begin;
            a.phase = phase; // past its begin: it rises over a lead from here (activate)
            return;
        }
    }

    // The head moved further than a crossing: what plays fades out over one while a grain where the head is now fades
    // in. A jump while the last is still crossing lets that crossing finish and the grains go on starting where the
    // head is, so a head jumping every call costs what steady playback does.
    void jump(const Call& c, int k, double p0) noexcept HBA_NONBLOCKING {
        Stream& s = streams_[static_cast<std::size_t>(k)];
        s.atEdge = false;
        wrap(s);
        restartScan(s);
        if (s.sinceJump < c.cross)
            return;
        for (auto& g : grains_)
            if (g.active && g.stream == k)
                cut(g.cutLeft, g.cutLen, c.cross);
        for (auto& a : s.attacks)
            if (a.on)
                cut(a.cutLeft, a.cutLen, c.cross);
        crossTo(c, k, p0);
        join(c, k, p0);
    }

    // A grain where the head is, entering at its peak over a crossing; one crossing at a time.
    void crossTo(const Call& c, int k, double p0) noexcept HBA_NONBLOCKING {
        Stream& s = streams_[static_cast<std::size_t>(k)];
        if (s.sinceJump < c.cross)
            return;
        s.sinceJump = 0.0;
        if (c.step == 0.0 && !std::isfinite(s.floor))
            holdPast(c, s, p0);
        const int i = birth(c, k, p0, -1.0, c.cross, false);
        if (i >= 0)
            s.young = i;
    }

    static bool sameLoop(const LoopSpan& a, const LoopSpan& b) noexcept HBA_NONBLOCKING {
        return a.wrap == b.wrap && (!a.active() || (a.a == b.a && a.b == b.b));
    }

    // The caller moved First, End or the loop, the head went into or out of the loop, or the file changed. Reads
    // sounding keep what they began with; one whose read from here on leaves where reads may now go, or comes within
    // its kernel of frames given up, fades over a crossing, and its stream starts again where the head is. A new
    // file can only be read inside its own bounds.
    void rebound(const Call& c) noexcept HBA_NONBLOCKING {
        const SampleView& v = *c.view;
        Limits now;
        now.bounds = boundsOf(v);
        now.loop = c.loop;
        now.inLoop = inLoop(c.loop, c.head);
        now.channel = {v.channel[0], v.channels > 1 ? v.channel[1] : nullptr};
        const Limits was = limits_;
        limits_ = now;
        if (!limitsKnown_) {
            limitsKnown_ = true;
            return;
        }
        const bool swapped = was.channel != now.channel;
        if (!swapped && was.bounds.first == now.bounds.first && was.bounds.frames == now.bounds.frames &&
            was.inLoop == now.inLoop && sameLoop(was.loop, now.loop))
            return;
        const LoopSpan fold = now.inLoop ? now.loop : LoopSpan{};
        const double lo = now.inLoop ? now.loop.a : static_cast<double>(now.bounds.first);
        const double hi = now.inLoop ? now.loop.b : static_cast<double>(now.bounds.frames) - 1.0;
        const double kernel = SampleReader::kHalfTaps * std::clamp(c.rho, 1.0, SampleReader::kMaxRate);
        const auto stays = [&](const SampleBounds& had, const LoopSpan& loop, bool folds, double from,
                               double to) noexcept HBA_NONBLOCKING {
            if (swapped)
                return false;
            const double a = std::min(from, to), b = std::max(from, to);
            // A read folds its taps round its loop wherever they reach past its ends, as well as its position where
            // that folds: it then takes the loop's frames and those its seam reaches beside them, which only the same
            // loop, still inside the bounds, keeps.
            if (folds || (loop.active() && (a - kernel - 1.0 < loop.a || b + kernel + 1.0 > loop.b))) {
                if (!now.inLoop || !sameLoop(loop, now.loop))
                    return false;
                double reachLo = 0.0, reachHi = 0.0;
                SampleReader::foldReach(loop, reachLo, reachHi);
                if (std::min(static_cast<double>(had.frames), reachHi) > static_cast<double>(now.bounds.frames) ||
                    std::max(static_cast<double>(had.first), reachLo) < static_cast<double>(now.bounds.first))
                    return false;
                if (folds)
                    return true;
            }
            if (a < lo - 1.0e-6 || b > hi + 1.0e-6)
                return false;
            if (now.bounds.first > had.first && a - kernel < static_cast<double>(now.bounds.first))
                return false;
            return !(now.bounds.frames < had.frames && b + kernel > static_cast<double>(now.bounds.frames) - 1.0);
        };
        for (auto& s : streams_)
            s.rescan = s.rescan || s.live;
        for (auto& g : grains_) {
            if (!g.active)
                continue;
            const double end = g.hold ? g.dir * g.edge : g.pos + g.dir * std::max(0.0, g.len - g.age) * c.rho;
            const bool edgeMoved = g.hold && (now.inLoop || g.edge != (g.dir > 0 ? hi : -lo));
            if (!edgeMoved && stays(g.bounds, g.loop, g.fold, g.pos, end))
                continue;
            if (swapped) {
                g.bounds = now.bounds;
                g.loop = fold;
                g.fold = g.fold && fold.active();
            }
            cut(g.cutLeft, g.cutLen, c.cross);
            Stream& s = streams_[g.stream];
            s.rebound = true;
            s.atEdge = false;
            s.seam = false;
        }
        for (auto& s : streams_)
            for (auto& a : s.attacks) {
                if (!a.on)
                    continue;
                const double last = a.fromStart || a.dir > 0 ? c.holdFade : c.lead;
                const double end = a.pos + a.dir * std::max(0.0, last - a.phase) * c.rho;
                if (stays(a.bounds, a.loop, a.loop.active(), a.pos, end))
                    continue;
                if (swapped) {
                    a.bounds = now.bounds;
                    a.loop = fold;
                    a.track = -1;
                }
                cut(a.cutLeft, a.cutLen, c.cross);
                s.rebound = true;
            }
    }

    static void cut(double& left, double& len, double over) noexcept HBA_NONBLOCKING {
        if (left < 0.0 || left > over) {
            left = over;
            len = over;
        }
    }

    // Per sample: arrivals, attacks starting, and births.
    void stepStream(const Call& c, int k, int n) noexcept HBA_NONBLOCKING {
        Stream& s = streams_[static_cast<std::size_t>(k)];
        const Params& p = *c.params;
        if (!s.live) {
            if (k >= c.taps)
                return;
            const double h = streamHead(c, k, n);
            if (k > 0 && c.dir * (h - origin_) < 0.0 && !inLoop(c.loop, c.head))
                return;
            arrive(c, k, n, h, k > 0 || !s.fresh);
        }
        // A head wrapping round its loop starts the grains again from where it lands.
        const double now = streamHead(c, k, n);
        if (s.hasLast && c.loop.wrap == LoopWrap::loop && inLoop(c.loop, now) &&
            c.dir * (now - s.last) < -0.5 * c.loop.length())
            wrap(s);
        s.last = now;
        s.hasLast = true;
        if (s.followDir != 0)
            s.follow += s.followDir * c.rho;
        s.sinceJump += 1.0;
        for (auto& a : s.attacks) {
            if (!a.pending)
                continue;
            if (a.phase >= a.begin)
                activate(c, s, a);
            else
                a.phase += 1.0;
        }
        for (auto& a : s.attacks)
            if (a.on && !a.rolled && a.phase >= 0.0 && !a.fromStart) {
                a.rolled = true;
                for (auto& g : grains_)
                    if (g.active && g.stream == k && g.cutLeft < 0.0 && g.dir == a.dir && !g.stops)
                        cut(g.cutLeft, g.cutLen, c.stopSpan / c.rho);
                preRoll(c, k, a.pos);
                pastOnset(c, s, a.dir, a.onset);
            }
        if (k >= c.taps)
            return;
        s.countdown -= 1.0;
        if (s.countdown > 0.0 || s.atEdge)
            return;
        // While an attack leads in to its onset, a grain laid now would stop there: the onset lays it instead.
        for (const auto& a : s.attacks)
            if (a.on && !a.rolled) {
                s.countdown = 0.0;
                return;
            }
        const double size = grainLength(p.size, c.rate, c.rho, c.view->rate);
        const double density = std::clamp(p.density, kGrainDensityMin, kGrainDensityMax);
        const double played = tapDensity(c, k, size, density);
        played_[static_cast<std::size_t>(k)] = played;
        s.countdown += std::max(1.0, size / density);
        // A tap thinned lays a grain at as many of its times as its share of Density.
        s.credit += played / density;
        if (s.credit < 1.0)
            return;
        s.credit -= 1.0;
        // On an attack the grain goes on from where the attack reads; else its middle reads where the head will be
        // then, so a stretch's grains neither run ahead of the head nor lag it.
        const Attack* latest = nullptr;
        for (const auto& a : s.attacks)
            if (a.on && !a.fromStart && (latest == nullptr || a.phase < latest->phase))
                latest = &a;
        const double len = size;
        const double before = compared_;
        const int i = latest != nullptr
                          ? birth(c, k, latest->pos, 0.0, 0.0, true)
                          : birth(c, k, streamHead(c, k, n), 0.0, 0.0, true, 0.5 * len * (c.rho - std::abs(c.step)));
        birthWork_ += 0.25 * (kGrainCompareWork * (compared_ - before) - birthWork_);
        if (i >= 0) {
            s.young = i;
            // One shortened to fit is followed as soon as its own length over the density, so the overlap holds.
            s.countdown = std::min(s.countdown, std::max(1.0, grains_[static_cast<std::size_t>(i)].len / density));
        }
    }

    // An attack played the onset: grains start after it and past what the attack played of it.
    static void pastOnset(const Call& c, Stream& s, int dir, double onset) noexcept HBA_NONBLOCKING {
        s.floor = dir * onset;
        s.guard = dir * onset + (dir > 0 ? c.holdFade : c.lead) * c.rho;
    }

    // The head is on an onset where that onset's attack would already have begun (a lead before it) or still holds
    // grains back (its guard after it): grains start past it, as they would had the head played through it. A head
    // that stays is on one too where not even the shortest grain would fit before it. The last such onset, else kNone.
    double holdPast(const Call& c, Stream& s, double h) noexcept HBA_NONBLOCKING {
        const int dir = c.dir;
        const double after = (dir > 0 ? c.holdFade : c.lead) * c.rho;
        const double before = c.lead * c.rho + (c.step == 0.0 ? c.stopSpan + shortestGrain(c) : 0.0);
        double from = dir * h - after - 1.0;
        const double to = dir * h + before;
        double last = OnsetFinder::kNone;
        for (int i = 0; i < 4; ++i) {
            const double onset = finder_.next(*c.view, dir * from, dir * to);
            if (onset == OnsetFinder::kNone)
                break;
            last = onset;
            from = dir * onset;
        }
        if (last != OnsetFinder::kNone)
            pastOnset(c, s, dir, last);
        return last;
    }

    static double shortestGrain(const Call& c) noexcept HBA_NONBLOCKING {
        return kGrainSizeMinMs * 1.0e-3 * c.rate * c.rho;
    }

    void arrive(const Call& c, int k, int n, double h, bool ramp) noexcept HBA_NONBLOCKING {
        Stream& s = streams_[static_cast<std::size_t>(k)];
        s.live = true;
        s.fresh = false;
        s.dir = c.dir;
        s.path = -std::abs(c.step) * n;
        s.scanned = 0.0;
        s.scanFromEdge = false;
        s.countdown = 0.0;
        if (k == 0 && !ramp)
            s.gain = s.target;
        Attack& a = s.attacks[0];
        a = Attack{};
        a.on = true;
        a.fromStart = true;
        a.rolled = true;
        a.dir = c.dir;
        a.onset = h;
        a.pos = h;
        a.ramp = ramp ? c.lead : 0.0;
        a.bounds = boundsOf(*c.view);
        a.loop = inLoop(c.loop, c.head) ? c.loop : LoopSpan{};
        const double onset = holdPast(c, s, h);
        if (onset != OnsetFinder::kNone) {
            s.scanned = std::max(0.0, c.dir * (onset - h)); // found, not to be scheduled again
            a.hit = onset;
            setLevel(c, k, a); // a start on a hit plays its attack
        }
        if (c.step == 0.0) {
            // A head that stays never reaches an onset further on: the start's attack does not play it either.
            const double from = c.dir * h + c.lead * c.rho + c.stopSpan + shortestGrain(c);
            const double to = c.dir * h + c.holdFade * c.rho;
            const double ahead = finder_.next(*c.view, c.dir * from, c.dir * to);
            if (ahead != OnsetFinder::kNone) {
                a.stops = true;
                a.stop = ahead;
            }
        }
        joinTrack(c, k, a);
        if (!startFits(c, k, a))
            a = Attack{};
        preRoll(c, k, h);
    }

    void activate(const Call& c, Stream& s, Attack& a) noexcept HBA_NONBLOCKING {
        a.pending = false;
        a.on = true;
        a.bounds = boundsOf(*c.view);
        a.loop = inLoop(c.loop, c.head) ? c.loop : LoopSpan{};
        if (a.phase > a.begin + 1.0) {
            a.begin = a.phase;
            a.ramp = c.lead;
        }
        a.pos = a.onset + a.dir * c.rho * a.phase;
        // Not before where the hit started, nor outside the loop the head is in.
        const Region r = region(c, a.dir, s.head);
        if (a.dir * a.pos < r.lo) {
            a.phase = (r.lo - a.dir * a.onset) / c.rho;
            a.begin = a.phase;
            a.ramp = c.lead;
            a.pos = a.dir * r.lo;
        }
        const int k = static_cast<int>(&s - streams_.data());
        setLevel(c, k, a);
        joinTrack(c, k, a);
    }

    // A copy of a hit, or of the start, joins the track of the copies already sounding it (Track) before its gain has
    // risen, its position moved onto theirs by at most half a sample's read, or for a hit's copy to where tapsPeak
    // measured it (lineUp): from then on where it reads is where they read a whole number of samples before. The first
    // starts the track. One tap has no copies to share with.
    void joinTrack(const Call& c, int k, Attack& a) noexcept HBA_NONBLOCKING {
        a.track = -1;
        a.coord = 0;
        if (c.taps < 2 || trackLength_ <= 0)
            return;
        const double key = a.fromStart ? origin_ : a.hit;
        if (!std::isfinite(key) || !std::isfinite(a.pos))
            return;
        const float* data = c.view->channel[0];
        int free = -1;
        for (int t = 0; t < kAttackTracks; ++t) {
            const Track& tr = tracks_[static_cast<std::size_t>(t)];
            if (!tr.live || !trackInUse(t)) {
                free = free < 0 ? t : free;
                continue;
            }
            if (tr.fromStart != a.fromStart || tr.key != key || tr.dir != a.dir || tr.data != data ||
                tr.bounds.first != a.bounds.first || tr.bounds.frames != a.bounds.frames || !sameLoop(tr.loop, a.loop))
                continue;
            // Round a loop, places a whole period apart read the same frames the same way.
            double apart = a.pos - tr.refPos;
            if (a.loop.active())
                apart = std::remainder(apart, (a.loop.wrap == LoopWrap::pingPong ? 2.0 : 1.0) * a.loop.length());
            const double steps = std::round(a.dir * apart / c.rho);
            if (!(std::abs(steps) < 1.0e12))
                return;
            a.track = t;
            a.coord = tr.refCoord + static_cast<std::int64_t>(steps);
            lineUp(c, k, a);
            a.from = a.coord;
            a.pos = tr.refPos + a.dir * c.rho * static_cast<double>(a.coord - tr.refCoord);
            a.alone = aloneTo(c, a);
            return;
        }
        if (free < 0)
            return;
        Track& tr = tracks_[static_cast<std::size_t>(free)];
        tr = Track{true, a.fromStart, key, a.dir, data, a.bounds, a.loop, 0, a.pos};
        for (std::int64_t i = 0; i < trackLength_; ++i)
            trackCoord_[static_cast<std::size_t>(free * trackLength_ + i)] = kNoCoord;
        a.track = free;
        a.alone = aloneTo(c, a);
    }

    // A copy of a hit that tap 0's copy is sounding on its track sits exactly where tapsPeak measured it behind that
    // one, which its read reaches within half that measure's unit: the copies sum as their level was set for.
    void lineUp(const Call& c, int k, Attack& a) const noexcept HBA_NONBLOCKING {
        if (k <= 0 || !std::isfinite(a.hit))
            return;
        for (const Attack& b : streams_[0].attacks) {
            if (!b.on || b.track != a.track || b.hit != a.hit || b.dir != a.dir || b.fromStart != a.fromStart)
                continue;
            double start = 0.0, behind = 0.0;
            if (!lineup(c, k, a, measureSpan(c, a), start, behind))
                return;
            const double unit = measureUnit(c);
            const auto lag = static_cast<std::int64_t>(std::lround(std::round(behind) * unit));
            if (static_cast<double>(std::abs(b.coord - lag - a.coord)) <= std::ceil(0.5 * unit) + 1.0)
                a.coord = b.coord - lag;
            return;
        }
    }

    // The samples left of an attack from where it is.
    static double attackLeft(const Call& c, const Attack& a) noexcept HBA_NONBLOCKING {
        return std::max(0.0, (a.fromStart || a.dir > 0 ? c.holdFade : c.lead) - a.phase);
    }

    // Where a copy that has just joined its track stops reading alone: at once where a copy before it has read where
    // it is, else where the nearest copy ahead of it joined, else at its end. A track holds trackLength_ places behind
    // the furthest read: a copy further behind than that finds them read over.
    std::int64_t aloneTo(const Call& c, const Attack& a) const noexcept HBA_NONBLOCKING {
        std::int64_t to = a.coord + static_cast<std::int64_t>(std::ceil(attackLeft(c, a)));
        if (tracks_[static_cast<std::size_t>(a.track)].refCoord - a.coord >= trackLength_)
            return to;
        for (const auto& s : streams_)
            for (const auto& b : s.attacks) {
                if (!b.on || &b == &a || b.track != a.track)
                    continue;
                if (b.from <= a.coord && a.coord < b.coord && b.coord - a.coord < trackLength_)
                    return a.coord;
                if (b.from > a.coord)
                    to = std::min(to, b.from);
            }
        return to;
    }

    // Past what a voice's allowance leaves its taps' starts (kGrainAttackShare), the quietest give way and their taps
    // start with their grains: a start's copy that reads frames no copy before it read costs a read a sample for as
    // long as it does, counted over kGrainWorkSeconds. Tap 0's always plays, as does a start on a hit (its grains are
    // held past the hit), and every one where the budget is lifted.
    bool startFits(const Call& c, int k, const Attack& a) const noexcept HBA_NONBLOCKING {
        if (k == 0 || !c.budget || std::isfinite(a.hit))
            return true;
        const double window = std::max(1.0, kGrainWorkSeconds * c.rate);
        const double read = reader_.taps(*c.view, c.rho, c.keep) * c.frameWork;
        const auto share = [&](const Attack& b) noexcept HBA_NONBLOCKING {
            const double left = b.track < 0 ? attackLeft(c, b) : static_cast<double>(b.alone - b.coord);
            return read * std::clamp(left, 0.0, window) / window;
        };
        double used = share(a);
        for (std::size_t j = 1; j < streams_.size(); ++j)
            for (const auto& b : streams_[j].attacks)
                if (b.on && &b != &a)
                    used += share(b);
        return used <= kGrainAttackShare * c.allowance;
    }

    bool trackInUse(int t) const noexcept HBA_NONBLOCKING {
        for (const auto& s : streams_)
            for (const auto& a : s.attacks)
                if (a.on && a.track == t)
                    return true;
        return false;
    }

    std::size_t trackSlot(int t, std::int64_t coord) const noexcept HBA_NONBLOCKING {
        const std::int64_t at = ((coord % trackLength_) + trackLength_) % trackLength_;
        return static_cast<std::size_t>(t * trackLength_ + at);
    }

    // An attack's gain at `phase` as its law and its ramp in make it, before a cut or a stop ends it.
    static double attackEnvelope(const Call& c, const Attack& a, double phase) noexcept HBA_NONBLOCKING {
        double g = 0.0;
        if (a.fromStart)
            g = attackGain(phase / c.rate, true);
        else if (a.dir > 0)
            g = phase < 0.0 ? 1.0 : attackGain(phase / c.rate, true);
        else
            g = attackGain(-phase / c.rate, false);
        if (a.ramp > 0.0)
            g *= rise((phase - a.begin) / a.ramp);
        else if (!a.fromStart && a.dir > 0)
            g *= rise((phase - a.begin) / -a.begin);
        return g;
    }

    // A hit's attack sounds in every tap that reaches it, and its copies sum as they line up: in step they add as
    // amplitudes, far apart each sounds alone. Each attack's level against its stream's (whose gain carries the taps'
    // normalisation) scales them together so their sum peaks where the file's attack does, tap 0's copy alone as loud
    // as the file and the rest its echoes at their taps' levels.
    // Tap k's copy plays at grainTapGain(k) over the measured peak (tapsPeak), copies out of phase lifted back to the
    // file's peak by at most kLiftMost. Its level holds only while the lineup it was measured for does: the copies of a
    // hit sounding together play at the quietest level any of them was measured for, a lift falls once Taps, Spacing
    // or the head's speed move, and a copy's stream gain counts only up to what it was, so a lineup that moves while a
    // hit sounds never makes it louder than either lineup would.
    void setLevel(const Call& c, int k, Attack& a) noexcept HBA_NONBLOCKING {
        const bool several = c.taps > 1;
        a.taps = c.taps;
        a.lag = c.lag;
        a.fall = 0.0;
        a.norm = several ? grainTapNormalisation(c.taps) : 1.0;
        a.cap = grainTapGain(k) * a.norm;
        double coherence = several ? 1.0 / std::max(tapsPeak(c, a), 1.0 / kLiftMost) : 1.0; // over grainTapGain(k)
        for (const Stream& s : streams_)
            for (const Attack& b : s.attacks)
                if (b.on && &b != &a && b.hit == a.hit && b.dir == a.dir)
                    coherence = std::min(coherence, b.target * b.norm);
        a.level = a.target = coherence / a.norm;
        for (Stream& s : streams_)
            for (Attack& b : s.attacks)
                if (b.on && &b != &a && b.hit == a.hit && b.dir == a.dir)
                    lower(c, b, coherence / b.norm);
    }

    // An attack's level falls to `to` over an attack's lead, if that is quieter.
    static void lower(const Call& c, Attack& a, double to) noexcept HBA_NONBLOCKING {
        if (!(to < a.target))
            return;
        a.target = to;
        a.fall = std::max(a.fall, (a.level - a.target) / std::max(1.0, c.lead));
    }

    // How much louder the taps make the hit an attack plays than one copy of it, the taps lined up as they are now:
    // moving, each crosses it Spacing behind the one before at the head's speed (round a loop, Spacing folded into
    // it); held in a loop, each sounds from Spacing behind the head at once, and one whose read does not reach the hit
    // within an attack plays something else. Measured from the file once per hit and lineup, at every output sample up
    // to kMeasureRate and as often above it (a hit costs what it does there), each copy a whole number of those behind.
    double tapsPeak(const Call& c, const Attack& a) noexcept HBA_NONBLOCKING {
        const double unit = measureUnit(c);
        const int span = measureSpan(c, a);
        if (span <= 0)
            return 1.0;
        TapsPeak key;
        key.count = 1;
        for (int k = 1; k < c.taps; ++k) {
            double start = 0.0, behind = 0.0;
            if (lineup(c, k, a, span, start, behind))
                key.copies[static_cast<std::size_t>(key.count++)] = {k, static_cast<int>(std::lround(start)),
                                                                     static_cast<int>(std::lround(behind))};
        }
        if (key.count < 2)
            return 1.0;
        int before = 0;
        bool overlap = false;
        for (int i = 0; i < key.count; ++i) {
            const GrainTapCopy& m = key.copies[static_cast<std::size_t>(i)];
            before = std::max(before, m.behind - m.start);
            for (int j = 0; j < i; ++j)
                overlap = overlap || std::abs(m.start - key.copies[static_cast<std::size_t>(j)].start) < span;
        }
        before = std::min(before, span);
        if (!overlap)
            return 1.0;
        key.data = c.view->channel[0];
        key.bounds = a.bounds;
        key.loop = a.loop;
        key.onset = a.onset;
        key.rho = c.rho;
        key.dir = a.dir;
        for (const TapsPeak& p : peaks_)
            if (p.same(key))
                return p.peak;
        for (int i = 0; i < before + span; ++i) {
            const double pos = a.onset + a.dir * c.rho * (a.phase + (i - before) * unit);
            float l = 0.0f, r = 0.0f;
            const int taps = reader_.read(*c.view, a.bounds, a.loop.active() ? foldIntoLoop(a.loop, pos) : pos, c.rho,
                                          a.loop, l, r, c.keep);
            weighed_ += taps * c.frameWork;
            copyLeft_[static_cast<std::size_t>(i)] = l;
            copyRight_[static_cast<std::size_t>(i)] = r;
        }
        for (int i = 0; i < span; ++i)
            copyEnvelope_[static_cast<std::size_t>(i)] =
                static_cast<float>(attackEnvelope(c, a, a.phase + static_cast<double>(i) * unit));
        key.peak = grainTapAttackPeak(copyEnvelope_.data(), copyLeft_.data(), copyRight_.data(), before, span,
                                      key.copies.data(), key.count);
        peaks_[static_cast<std::size_t>(nextPeak_)] = key;
        nextPeak_ = (nextPeak_ + 1) % static_cast<int>(peaks_.size());
        return key.peak;
    }

    // The output samples tapsPeak measures an attack at one of: each one up to kMeasureRate, and as often above it.
    static double measureUnit(const Call& c) noexcept HBA_NONBLOCKING { return std::max(1.0, c.rate / kMeasureRate); }

    // The units of an attack left to measure from where it is.
    int measureSpan(const Call& c, const Attack& a) const noexcept HBA_NONBLOCKING {
        return static_cast<int>(
            std::min(std::ceil(attackLeft(c, a) / measureUnit(c)), static_cast<double>(copyEnvelope_.size())));
    }

    // Where tap k's copy of the hit `a` plays sits behind tap 0's as tapsPeak measures them, in its units: `start`
    // where its attack begins, `behind` where it reads. False where it does not sound within `span` of tap 0's.
    static bool lineup(const Call& c, int k, const Attack& a, int span, double& start,
                       double& behind) noexcept HBA_NONBLOCKING {
        constexpr double kFar = 1.0e7; // units: never within an attack of another copy
        const double unit = measureUnit(c);
        double apart = c.spacingFrames * k;
        if (a.loop.active() && a.loop.wrap == LoopWrap::loop)
            apart = std::fmod(apart, a.loop.length());
        if (const double speed = std::abs(c.step); speed > 0.0) {
            start = behind = apart / speed / unit;
            return start < kFar;
        }
        start = 0.0;
        behind = apart / c.rho / unit;
        return a.loop.active() && behind < span;
    }

    // The attack's gain and read for this sample, added to a, l and r.
    void attackSample(const Call& c, Attack& a, double streamGain, double& gain, double& l,
                      double& r) noexcept HBA_NONBLOCKING {
        if (!a.on)
            return;
        double g = attackEnvelope(c, a, a.phase);
        const bool over = a.fromStart || a.dir > 0 ? a.phase >= c.holdFade : a.phase >= c.lead;
        bool cutDone = false;
        if (a.cutLeft >= 0.0) {
            g *= rise(a.cutLeft / a.cutLen);
            a.cutLeft -= 1.0;
            cutDone = a.cutLeft < 0.0;
        }
        if (a.stops) {
            const double dist = a.dir * (a.stop - a.pos);
            g *= dist > 0.0 ? rise(dist / c.stopSpan) : 0.0;
            cutDone = cutDone || dist <= 0.0;
        }
        if (g > 0.0) {
            attacked_ = true;
            const double at = a.loop.active() ? foldIntoLoop(a.loop, a.pos) : a.pos;
            float xl = 0.0f, xr = 0.0f;
            if (a.track >= 0)
                trackRead(c, a, at, xl, xr);
            else
                sharedRead(c, a, at, xl, xr);
            if (a.target * a.norm > 1.0 && (c.taps != a.taps || c.lag != a.lag))
                lower(c, a, 1.0 / a.norm);
            if (a.level > a.target)
                a.level = std::max(a.target, a.level - a.fall);
            const double level = streamGain > a.cap ? a.level * (a.cap / streamGain) : a.level;
            gain += g;
            l += g * level * xl;
            r += g * level * xr;
        }
        a.phase += 1.0;
        a.pos += a.dir * c.rho;
        ++a.coord;
        if (over || cutDone)
            a.on = false;
    }

    // A copy on a track takes what a copy before it read there; the first to get there reads it.
    void trackRead(const Call& c, const Attack& a, double at, float& xl, float& xr) noexcept HBA_NONBLOCKING {
        const std::size_t slot = trackSlot(a.track, a.coord);
        if (trackCoord_[slot] == a.coord) {
            xl = trackLeft_[slot];
            xr = trackRight_[slot];
            return;
        }
        const int taps = reader_.read(*c.view, a.bounds, at, c.rho, a.loop, xl, xr, c.keep);
        weighed_ += taps * c.frameWork;
        trackCoord_[slot] = a.coord;
        trackLeft_[slot] = xl;
        trackRight_[slot] = xr;
        Track& tr = tracks_[static_cast<std::size_t>(a.track)];
        if (a.coord > tr.refCoord) {
            tr.refCoord = a.coord;
            tr.refPos = a.pos;
        }
    }

    // Attacks on no track that read the same place this sample share the one read.
    void sharedRead(const Call& c, const Attack& a, double at, float& xl, float& xr) noexcept HBA_NONBLOCKING {
        for (int j = 0; j < attackReads_; ++j) {
            const AttackRead& e = attackRead_[static_cast<std::size_t>(j)];
            if (e.at == at && e.bounds.first == a.bounds.first && e.bounds.frames == a.bounds.frames &&
                e.loop.a == a.loop.a && e.loop.b == a.loop.b && e.loop.wrap == a.loop.wrap) {
                xl = e.left;
                xr = e.right;
                return;
            }
        }
        const int taps = reader_.read(*c.view, a.bounds, at, c.rho, a.loop, xl, xr, c.keep);
        weighed_ += taps * c.frameWork;
        if (attackReads_ < static_cast<int>(attackRead_.size()))
            attackRead_[static_cast<std::size_t>(attackReads_++)] = {at, a.bounds, a.loop, xl, xr};
    }

    // The grains a stream would have playing now had it been playing all along, every one reading from `at`.
    void preRoll(const Call& c, int k, double at) noexcept HBA_NONBLOCKING {
        const Params& p = *c.params;
        const double len = grainLength(p.size, c.rate, c.rho, c.view->rate);
        const double density = std::clamp(p.density, kGrainDensityMin, kGrainDensityMax);
        const double played = tapDensity(c, k, len, density);
        if (!(played > 0.0))
            return;
        const double hop = std::max(1.0, len / density) * (density / played);
        const double wait = std::max(0.0, streams_[static_cast<std::size_t>(k)].countdown);
        Stream& s = streams_[static_cast<std::size_t>(k)];
        bool first = true;
        for (int m = 1; m < 16; ++m) {
            const double age = m * hop - wait;
            if (age >= len)
                break;
            if (age <= 0.0)
                continue;
            const int i = birth(c, k, at, age, 0.0, false);
            if (first && i >= 0) {
                s.young = i;
                first = false;
            }
        }
    }

    // A new grain on stream k at `at`, `age` samples into its window (negative: a jump's, entering at its peak),
    // fading in over `fadeIn`; `steered` grains take Jitter and Smooth, and those laid from the head start `behind`
    // file frames back from it, never back over an attack.
    int birth(const Call& c, int k, double at, double age, double fadeIn, bool steered,
              double behind = std::numeric_limits<double>::quiet_NaN()) noexcept HBA_NONBLOCKING {
        Stream& s = streams_[static_cast<std::size_t>(k)];
        const Params& p = *c.params;
        const int slot = freeSlot();
        if (slot < 0)
            return -1;
        const GrainTaper taper = static_cast<GrainTaper>(std::clamp(static_cast<int>(p.taper), 0, 3));
        double len = grainLength(p.size, c.rate, c.rho, c.view->rate);
        if (age < 0.0)
            age = GrainWindows::peak(taper) * len;
        const int dir = c.dir;
        const Region r = region(c, dir, s.head);
        double span = (len - age) * c.rho;
        const double room = r.hi - r.lo;
        bool fold = false;
        if (span > room) {
            if (r.loop && c.loop.active()) {
                fold = true;
            } else {
                if (room < c.rho * 2.0)
                    return -1;
                len = age + room / c.rho;
                span = room;
            }
        }
        if (c.step == 0.0 && steered && !fold) {
            // A head that stays never reaches the next onset's attack: grains end before it, shorter where there is
            // less room than a grain, leaving the search for a start that lines up (Smooth) up to half the room.
            const double lo = std::max(r.lo, std::max(s.floor, s.guard));
            const double free = std::clamp(p.smooth, 0.0, 1.0) * searchSeconds(p) * c.view->rate;
            const double onset = finder_.next(*c.view, dir * lo, dir * (lo + span + free + c.stopSpan));
            if (onset != OnsetFinder::kNone) {
                const double fits = dir * onset - c.stopSpan - lo;
                const double want = std::min(span, fits - std::min(free, 0.5 * fits));
                if (want < c.rho * 2.0)
                    return -1;
                len = age + want / c.rho;
                span = want;
            }
        }
        double u = dir * at;
        const double jitterU = steered ? std::clamp(p.jitter, 0.0, 1.0) * span * random_.nextBipolar() : 0.0;
        const GrainPan pan = grainPan(p.spread, random_.nextBipolar());
        bool seamNow = false;
        if (steered && !fold) {
            // Between the seam and the head's wrap, grains follow the loop's new start.
            if (s.seam && s.followDir == dir)
                u = dir * s.follow;
            else if (!std::isnan(behind))
                u = std::max(u - behind, s.guard);
            u += jitterU;
            if (u + span > r.hi) {
                // At the edge: a loop starts again at its start; a cut needs no successor when the grain playing
                // gets there no sooner than the head.
                const Grain* young = s.young >= 0 ? &grains_[static_cast<std::size_t>(s.young)] : nullptr;
                const bool youngLive = young != nullptr && young->active && young->stream == k && young->dir == dir;
                const double headU = dir * streamHead(c, k, 0);
                const double headTime = c.step != 0.0 ? (r.hi - headU) / std::abs(c.step) : 1.0e300;
                const double youngTime = youngLive ? (r.hi - dir * young->pos) / c.rho : -1.0;
                if (youngLive && youngTime >= headTime - 1.0 && young->len - young->age >= youngTime - 1.0) {
                    if (r.loop && !s.seam) {
                        s.seam = true;
                        seamNow = true;
                        u = r.lo;
                    } else if (!r.loop) {
                        Grain& y = grains_[static_cast<std::size_t>(s.young)];
                        y.hold = true;
                        y.edge = r.hi;
                        const double x = y.age / y.len;
                        y.holdW = x >= GrainWindows::peak(y.taper) ? windows_->at(y.taper, x) : 1.0;
                        s.atEdge = true;
                        return -1;
                    } else {
                        u = r.hi - span;
                    }
                } else {
                    u = r.hi - span;
                }
            }
            const double radius =
                std::clamp(p.smooth, 0.0, 1.0) * std::max(searchSeconds(p) * c.view->rate, 2.0 * std::abs(jitterU));
            // However it is jittered or lined up, a grain starts after the last onset the head crossed and, laid
            // before the next, before that one.
            const double uLo = seamNow ? r.lo : std::min(std::max(r.lo, s.floor), std::max(r.lo, r.hi - span));
            double uHi = std::max(uLo, r.hi - span);
            if (!seamNow) {
                // A head that stays never reaches the next onset's attack: its grains end before the onset.
                const double whole = c.step == 0.0 ? span : 0.0;
                const double reach = std::max(dir * at, u) + radius + c.stopSpan + whole;
                const double onset = finder_.next(*c.view, dir * std::max(dir * at, s.floor), dir * reach);
                if (onset != OnsetFinder::kNone)
                    uHi = std::max(uLo, std::min(uHi, dir * onset - c.stopSpan - whole));
            }
            u = std::clamp(u, uLo, uHi);
            if (s.followDir == dir && !seamNow) {
                const double rise = GrainWindows::peak(taper) * len;
                const double low = std::min(rise, kGrainLowMatchSeconds * c.view->rate / std::max(c.rho, 0.25));
                const double spacing = p.lowTones ? std::max(1.0, low / kGrainTemplate) : 1.0;
                const double offset = std::max(0.0, 0.5 * rise - 0.5 * kGrainTemplate * spacing);
                double score = 1.0;
                int compared = 0;
                u = dir * grainAlignedStart(*c.view, dir, s.follow, dir * u, radius, c.rho, dir > 0 ? uLo : -uHi,
                                            dir > 0 ? uHi : -uLo, offset, std::abs(jitterU) + 1.0, score, &compared,
                                            spacing, p.lowTones);
                // How alike they are past what the search matched, so that matching noise does not pass for a tone.
                if (score < 0.999) {
                    score = grainCorrelation(*c.view, dir, s.follow, dir * u, c.rho, offset + kGrainTemplate * spacing,
                                             4 * kGrainTemplate);
                    compared += 2 * 4 * kGrainTemplate;
                }
                compared_ += compared;
                s.coherent = std::clamp(score, 0.0, 1.0);
            } else if (seamNow || s.followDir != dir) {
                s.coherent = 0.0;
            }
        } else if (!fold) {
            u = std::clamp(std::max(u, s.guard), r.lo, std::max(r.lo, r.hi - span));
        } else if (s.followDir == dir && s.followLoop.active() && sameLoop(s.followLoop, c.loop)) {
            // Round a loop shorter than a grain, the grain starts where the one before it reads, whole laps nearer
            // the loop: the two read the same frames as they cross, so the loop sounds at the read's speed however
            // the head moves in it.
            u = dir * lapNear(c.loop, s.follow);
        }
        if (c.step == 0.0 && !fold) {
            // A head that stays never reaches the next onset's attack: a grain closer to it than its length is
            // shortened to end before it.
            const double onset = finder_.next(*c.view, dir * std::max(u, s.floor), dir * (u + span + c.stopSpan));
            if (onset != OnsetFinder::kNone) {
                const double fits = dir * onset - c.stopSpan - u;
                if (fits < c.rho * 2.0)
                    return -1;
                if (fits < span) {
                    len = age + fits / c.rho;
                    span = fits;
                }
            }
        }
        Grain& g = grains_[static_cast<std::size_t>(slot)];
        g = Grain{};
        g.active = true;
        live_[static_cast<std::size_t>(slot / 64)] |= std::uint64_t{1} << (slot % 64);
        g.pos = dir * u;
        g.age = age;
        g.len = len;
        g.dir = static_cast<std::int8_t>(dir);
        g.stream = static_cast<std::uint8_t>(k);
        g.taper = taper;
        g.fold = fold;
        g.bounds = boundsOf(*c.view);
        g.loop = fold || inLoop(c.loop, c.head) ? c.loop : LoopSpan{};
        g.panL = pan.left;
        g.panR = pan.right;
        // A grain reading round a loop shorter than itself reads its laps as the one before did: in step.
        if (fadeIn > 0.0) {
            g.fadeIn = g.fadeInLen = fadeIn;
            s.coherent = 0.0;
        } else if (!steered || fold) {
            s.coherent = 1.0;
        }
        s.follow = g.pos;
        s.followDir = dir;
        s.followLoop = fold ? c.loop : LoopSpan{};
        if (!fold) {
            const double onset = finder_.next(*c.view, g.pos, g.pos + dir * span);
            if (onset != OnsetFinder::kNone) {
                g.stops = true;
                g.stop = onset;
            }
            g.clear = u + span;
            g.limit = u + kGrainReachSeconds * c.view->rate;
        }
        ++s.grains;
        return slot;
    }

    static double searchSeconds(const Params& p) noexcept HBA_NONBLOCKING {
        return p.lowTones ? kGrainLowSearchSeconds : kGrainSearchSeconds;
    }

    // The Density tap k's grains start at, `size` output samples long (grain_law.h).
    double tapDensity(const Call& c, int k, double size, double density) const noexcept HBA_NONBLOCKING {
        if (!c.budget)
            return density;
        return grainTapDensity(k, c.taps, density, readWork_ + birthWork_ / std::max(size, 1.0), c.allowance);
    }

    // Past kGrainShedOver of the budget (the pitch or the reads' place moving costs more than thinning births can
    // follow, as the grains sounding play on), grains fade out over a crossing until as many sound as a read's recent
    // cost fits, the quietest tap's first and of those the ones with least left to play: grains already fading count
    // as gone. A read's cost, not this moment's, says how many: reads round a short loop cost more near its seam and
    // less away from it, and the one grain that is left always plays.
    void shed(const Call& c, int stepped, int fading) noexcept HBA_NONBLOCKING {
        if (!c.budget || !(recent_ > kGrainShedOver * c.allowance))
            return;
        const int fit = std::max(1, static_cast<int>(c.allowance / readWork_));
        for (int excess = stepped - fading - fit; excess > 0; --excess) {
            Grain* least = nullptr;
            for (auto& g : grains_)
                if (g.active && g.cutLeft < 0.0 &&
                    (least == nullptr || g.stream > least->stream ||
                     (g.stream == least->stream && g.len - g.age < least->len - least->age)))
                    least = &g;
            if (least == nullptr)
                return;
            cut(least->cutLeft, least->cutLen, c.cross);
        }
    }

    // The pitch holds for a call and moves every grain sounding: a grain whose read now reaches past where it was
    // checked for an onset is checked on to its end, and one that would read past its reach stops there.
    void checkAhead(const Call& c) noexcept HBA_NONBLOCKING {
        for (auto& g : grains_) {
            if (!g.active || g.stops || g.fold || g.hold)
                continue;
            double end = g.dir * g.pos + std::max(0.0, g.len - g.age) * c.rho;
            if (end <= g.clear + 1.0)
                continue;
            if (end > g.limit) {
                end = g.limit;
                g.stops = true;
                g.stop = g.dir * g.limit;
            }
            const double onset = finder_.next(*c.view, g.dir * g.clear, g.dir * end);
            if (onset != OnsetFinder::kNone) {
                g.stops = true;
                g.stop = onset;
            }
            g.clear = end;
        }
    }

    // Position p moved by whole laps of the loop (a ping-pong's lap is there and back) to its first lap: it reads
    // what p does.
    static double lapNear(const LoopSpan& loop, double p) noexcept HBA_NONBLOCKING {
        const double lap = (loop.wrap == LoopWrap::pingPong ? 2.0 : 1.0) * loop.length();
        return p - lap * std::floor((p - loop.a) / lap);
    }

    int freeSlot() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kMaxGrains; ++i) {
            const int at = (next_ + i) % kMaxGrains;
            if (!grains_[static_cast<std::size_t>(at)].active) {
                next_ = (at + 1) % kMaxGrains;
                return at;
            }
        }
        return -1;
    }

    // A sounding grain's read this sample, made once every window is known.
    struct Pending {
        SampleReader::Request read{};
        double w = 0.0, panL = 1.0, panR = 1.0;
        std::uint8_t stream = 0;
    };

    // A grain's window this sample and its move to the next: whether it reads, and what, in `out`.
    bool stepGrain(const Call& c, Grain& g, const std::array<double, kGrainMaxTaps>& attack,
                   Pending& out) noexcept HBA_NONBLOCKING {
        const double x = g.age / g.len;
        double w = g.hold && x >= GrainWindows::peak(g.taper) ? g.holdW : windows_->at(g.taper, x);
        bool done = false;
        if (g.fadeIn > 0.0) {
            w *= rise(1.0 - g.fadeIn / g.fadeInLen);
            g.fadeIn -= 1.0;
        }
        if (g.cutLeft >= 0.0) {
            w *= rise(g.cutLeft / g.cutLen);
            g.cutLeft -= 1.0;
            done = g.cutLeft < 0.0;
        }
        const auto i = static_cast<std::size_t>(g.stream);
        if (g.stops) {
            const double dist = g.dir * (g.stop - g.pos);
            if (dist <= 0.0) {
                w = 0.0;
                done = true;
            } else if (dist < c.stopSpan) {
                // It fades by the lesser of its stop and the room the attack leaves: where the attack's lead and
                // the stop fall together (the head at the grains' own speed) they cross over once, not twice.
                const double fade = rise(dist / c.stopSpan), room = 1.0 - attack[i];
                w *= room > fade ? fade / room : 1.0;
            }
        }
        g.gain = w;
        g.played = g.age;
        // Under an attack that leaves it no room it sounds nothing, so it reads nothing.
        const bool reads = w > 0.0 && attack[i] < 1.0;
        if (reads) {
            out.read.bounds = &g.bounds;
            out.read.fold = &g.loop;
            out.read.position = g.fold ? foldIntoLoop(g.loop, g.pos) : g.pos;
            out.w = w;
            out.panL = g.panL;
            out.panR = g.panR;
            out.stream = g.stream;
        }
        g.pos += g.dir * c.rho;
        g.age += 1.0;
        if (g.hold)
            done = done || g.dir * g.pos >= g.edge;
        else
            done = done || g.age >= g.len;
        if (done) {
            g.active = false;
            const auto slot = static_cast<std::size_t>(&g - grains_.data());
            live_[slot / 64] &= ~(std::uint64_t{1} << (slot % 64));
            --streams_[i].grains;
        }
        return reads;
    }

    std::array<Grain, kMaxGrains> grains_{};
    // The slots sounding, a bit each: a sample visits only them, in the slots' order.
    static_assert(kMaxGrains % 64 == 0);
    std::array<std::uint64_t, kMaxGrains / 64> live_{};
    std::array<Pending, kMaxGrains> pending_{};
    std::array<Stream, kGrainMaxTaps> streams_{};
    // One for every tap: what it answers depends on the query alone, and the taps read near one another.
    OnsetFinder finder_;
    SampleReader reader_;
    const GrainWindows* windows_ = nullptr;
    XorShift32 random_;
    double origin_ = 0.0, reachLo_ = 0.0, reachHi_ = 0.0;
    double lastRho_ = 1.0;
    double glide_ = 0.0, glideRate_ = 0.0;
    // What the grains cost as they play (grain_law.h): frames weighed a sample per grain sounding (below zero before a
    // grain has read), and per birth; the Density they last started at.
    double readWork_ = -1.0, readSamples_ = 0.0, birthWork_ = 0.0;
    std::array<double, kGrainMaxTaps> played_{};
    double workGlide_ = 0.0, workRate_ = 0.0;
    double recent_ = 0.0, recentGlide_ = 0.0; // what the grains cost over the last kGrainShedSeconds
    double weighed_ = 0.0;                    // this call's grains, in frames weighed
    double compared_ = 0.0;                   // frames this call's searches compared
    int frames_ = 0;
    int shedClock_ = 0;
    // This sample's attack reads, for the taps that read the same place.
    std::array<AttackRead, 2 * kGrainMaxTaps> attackRead_{};
    int attackReads_ = 0;
    // An attack measured through the taps (tapsPeak): the rate it is measured at, its gain and its read, and the last
    // few hits and lineups.
    static constexpr double kMeasureRate = 48000.0;
    // The most an attack's copies out of phase are lifted back toward the file's peak.
    static constexpr double kLiftMost = 2.0;
    std::vector<float> copyEnvelope_, copyLeft_, copyRight_;
    // The copies' tracks, and each one's reads by where on it, trackLength_ places a track.
    static constexpr int kAttackTracks = 4;
    static constexpr std::int64_t kNoCoord = std::numeric_limits<std::int64_t>::min();
    std::array<Track, kAttackTracks> tracks_{};
    std::int64_t trackLength_ = 0;
    std::vector<std::int64_t> trackCoord_;
    std::vector<float> trackLeft_, trackRight_;
    std::array<TapsPeak, 4> peaks_{};
    int nextPeak_ = 0;
    Params params_{};
    Limits limits_{};
    bool limitsKnown_ = false;
    int next_ = 0;
    int taps_ = 0;
    bool started_ = false;
    bool attacked_ = false;
};

} // namespace hba::dsp
