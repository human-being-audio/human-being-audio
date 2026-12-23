// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// How long Orbit Tension sounds once its input stops, worked out from the loops it closes: inside the nodes, between
// them through the cross feedback, and in the post filter.
//
// A loop that dies as e^(-s t) gives every delay in it e^(s delay) more gain, so the fastest rate `s` at which all the
// loops still stay under 1 is how fast they die. The loops are read at one frequency after another, and the tail is
// the longest of them. The numbers in addNode are the ones the nodes in engine.cpp play with.
#pragma once

#include "co/field_law.h"
#include "co/modulation.h"
#include "co/params.h"

#include <hba/dsp/comb.h>
#include <hba/dsp/control.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/nonlinear_mod.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <utility>

namespace co::tail {

inline constexpr double kForever = std::numeric_limits<double>::infinity();
inline constexpr double kFloorNepers = 10.361632918473205; // -90 dB
inline constexpr double kGuardSeconds = 0.35;
// Read a little low, a loop from here up can ring on.
inline constexpr double kSustains = 0.88;
// Where the delays move slower than this, a peak stays put.
inline constexpr double kStillHz = 0.1;

inline constexpr std::size_t kBands = 20;
inline constexpr double kLowestBandHz = 90.0, kHighestBandHz = 9000.0;
// Decay rates in nepers a second: none at all, then from a tail of minutes to one shorter than the guard.
inline constexpr std::size_t kRates = 16;
inline constexpr double kSlowestRate = 0.05, kFastestRate = 60.0;

// Where the loops are read, spaced evenly in octaves.
struct Grid {
    std::array<double, kBands> hz{};
    std::array<double, kRates> rate{};

    Grid() noexcept {
        for (std::size_t b = 0; b < kBands; ++b)
            hz[b] = kLowestBandHz * std::pow(kHighestBandHz / kLowestBandHz, static_cast<double>(b) / (kBands - 1.0));
        for (std::size_t r = 1; r < kRates; ++r)
            rate[r] = kSlowestRate * std::pow(kFastestRate / kSlowestRate, static_cast<double>(r - 1) / (kRates - 2.0));
    }
};

inline double highPass(double hz, double corner) noexcept { return hz / std::sqrt(hz * hz + corner * corner); }
inline double lowPass(double hz, double corner) noexcept { return corner / std::sqrt(hz * hz + corner * corner); }
inline double nepers(double gain) noexcept { return std::log(std::max(gain, 1.0e-9)); }

// A gain at one frequency in nepers: its average while sweeps and taps move, and the most it reaches.
struct Gain {
    double mean = 0.0;
    double peak = 0.0;
};

// One after the other. Their averages add; their peaks seldom meet, and add as independent ones do.
inline Gain inSeries(Gain a, Gain b) noexcept {
    const double mean = a.mean + b.mean;
    const double over = a.peak - a.mean, beyond = b.peak - b.mean;
    return {mean, mean + std::sqrt(over * over + beyond * beyond)};
}
inline Gain scaled(Gain a, double by) noexcept { return {a.mean + nepers(by), a.peak + nepers(by)}; }
// `a` beside a path of gain `dry`. Over every phase between them, the louder one is the average.
inline Gain beside(double dry, Gain a) noexcept {
    return {std::max(nepers(dry), a.mean), nepers(dry + std::exp(a.peak))};
}
inline Gain steady(double gain) noexcept { return {nepers(gain), nepers(gain)}; }
// Around a loop of gain `round`, whose average over every phase is nothing.
inline Gain looped(double round) noexcept { return {0.0, round < 1.0 ? -std::log1p(-round) : kForever}; }
// Taps that wander against each other: `rms` when they are unrelated, at most `sum`.
inline Gain taps(double rms, double sum) noexcept {
    constexpr double kAverageOfUnrelated = -0.29;
    return {nepers(rms) + kAverageOfUnrelated, nepers(std::min(sum, 2.6 * rms))};
}

struct NodeSetting {
    NodeEngine engine = NodeEngine::phaserDdl;
    double rate = 0.0, depth = 0.0, spread = 0.0, feedback = 0.0, level = 0.0, morph = 0.0, swirl = 0.0;
    bool sync = false;
    double bpm = 120.0;
};

// A node at every band and decay rate, and what of it passes with no delay: the most of any setting it is given.
struct NodeGains {
    std::array<std::array<Gain, kRates>, kBands> through{};
    std::array<std::complex<double>, kBands> undelayed{};
    double swaysHz = kForever; // the slowest its delays move, nothing where they stand still
    bool any = false;

    bool still() const noexcept { return swaysHz < kStillHz; }

    // `at(hz)` gives the node's wet gain there as a function of `lag`, a delay's gain from its seconds.
    template <typename At, typename Undelayed>
    void add(const Grid& grid, double level, At&& at, Undelayed&& undelayedWet) noexcept {
        for (std::size_t b = 0; b < kBands; ++b) {
            const auto wet = at(grid.hz[b]);
            for (std::size_t r = 0; r < kRates; ++r) {
                const double rate = grid.rate[r];
                Gain g = wet([rate](double seconds) noexcept { return std::exp(rate * seconds); });
                g = level < 1.0 ? beside(1.0 - level, scaled(g, level)) : g;
                auto& held = through[b][r];
                held = any ? Gain{std::max(held.mean, g.mean), std::max(held.peak, g.peak)} : g;
            }
            const std::complex<double> now = (1.0 - level) + level * std::complex<double>(undelayedWet(grid.hz[b]));
            if (!any || std::abs(now) < std::abs(undelayed[b]))
                undelayed[b] = now;
        }
        any = true;
    }
    // At Level 0 the node is passed by.
    void addBypass(const Grid& grid) noexcept {
        add(
            grid, 1.0, [](double) noexcept { return [](const auto&) noexcept { return Gain{}; }; },
            [](double) noexcept { return 1.0; });
    }
};

inline void addNode(NodeGains& out, const Grid& grid, const NodeSetting& q, double sampleRate) noexcept {
    const double level = std::clamp(q.level, 0.0, 1.0);
    const auto sways = [&out](double hz) noexcept { out.swaysHz = std::min(out.swaysHz, hz); };
    if (level <= 1.0e-4) {
        sways(0.0);
        out.addBypass(grid);
        return;
    }
    const double fb = std::abs(q.feedback);
    const auto nothing = [](double) noexcept { return 0.0; };
    switch (q.engine) {
    case NodeEngine::phaserDdl: {
        const auto law = PhaserDdlLaw::make(q.rate, q.depth, q.spread, q.feedback, q.morph, q.swirl, q.sync, q.bpm);
        sways(0.0); // its stages hold next to no delay, and a ring follows their peaks
        const double norm = 1.0 - 0.55 * std::max(0.0, law.feedback);
        const Gain phaser{nepers(0.5 * norm), nepers(norm / (1.0 - law.feedback))};
        const double guard = law.feedback > 0.0 ? std::max(1.0, norm / std::max(0.08, 1.0 - law.feedback)) : 1.0;
        const double round = 0.58 * fb + law.reinject * 0.42 / guard * std::exp(phaser.peak);
        out.add(
            grid, level,
            [&](double hz) noexcept {
                const double band = highPass(hz, 180.0) * lowPass(hz, 5500.0);
                return [&, band](const auto& lag) noexcept {
                    const double trip = band * lag(law.delayLeftMs * 0.001);
                    return inSeries(phaser, beside(1.0, scaled(looped(trip * round), law.delayWet * trip)));
                };
            },
            nothing);
        break;
    }
    case NodeEngine::doppler: {
        const auto law = DopplerLaw::make(q.rate, q.depth, q.spread, q.feedback, q.morph, q.swirl, q.sync, q.bpm);
        sways(law.orbitHz);
        const double span = law.maxDistM - law.minDistM;
        const double nearness = 1.0 / (1.0 + 0.22 * std::log1p(0.35 * span / std::max(law.minDistM, 0.35)));
        out.add(
            grid, level,
            [&](double hz) noexcept {
                const double air = lowPass(hz, 18000.0 * std::exp(-1.4 * law.airDamp));
                const double returned = std::abs(law.fbGain) * lowPass(hz, 5500.0);
                return [&, air, returned](const auto& lag) noexcept {
                    constexpr double kSoundMps = 343.0;
                    const double pass = 1.04 * nearness * air * lag((law.minDistM + 0.5 * span) / kSoundMps);
                    return scaled(looped(returned * pass * lag(0.016 + 0.028 * q.spread)), pass);
                };
            },
            nothing);
        break;
    }
    case NodeEngine::vanDerPol: {
        // In silence its gate is shut and only its dry path is left, once the resonator has rung out.
        const auto law = VanDerPolLaw::make(q.rate, q.depth, q.spread, q.feedback, q.morph, q.swirl);
        sways(0.0);
        const double settles = 0.5 * law.gamma * hba::dsp::kTwoPi * std::min(law.freqHzL, law.freqHzR);
        out.add(
            grid, level,
            [settles](double) noexcept {
                return [settles](const auto& lag) noexcept {
                    const double seconds = 1.0 / settles;
                    return scaled(looped(std::min(1.0, std::log(lag(seconds)))), 0.28);
                };
            },
            [](double) noexcept { return 0.28; });
        break;
    }
    case NodeEngine::cavity: {
        const auto law = CavityLaw::make(q.rate, q.depth, q.spread, q.feedback, q.morph, q.swirl);
        sways(0.0);
        const auto coefs = law.coefsL(sampleRate);
        const double reflect = std::abs(law.reflectFb), outNorm = 1.0 / (1.0 + 0.35 * reflect);
        const double guard = std::max(1.0, coefs.midPeakGain * coefs.trimGain);
        const auto body = [&](double hz) noexcept {
            // The loudest of the band: its peaks are narrower than the bands are apart.
            std::complex<double> loudest = 0.0;
            for (const double beside : {0.92, 1.0, 1.085}) {
                const std::complex<double> at =
                    hba::dsp::TunableCavity3Band::complexResponse(hz * beside, coefs, sampleRate);
                loudest = std::abs(at) > std::abs(loudest) ? at : loudest;
            }
            return loudest * outNorm;
        };
        out.add(
            grid, level,
            [&](double hz) noexcept {
                const double gain = std::abs(body(hz)), walls = lowPass(hz, 5500.0);
                return [&, gain, walls](const auto& lag) noexcept {
                    // Three walls, of which seven tenths return together.
                    const double trip = walls * lag(1.37 * law.reflectMs * 0.001);
                    const Gain box = beside(1.0, steady(0.28 * reflect * trip));
                    return scaled(inSeries(box, looped(0.7 * reflect * 0.44 * trip * gain / outNorm / guard)), gain);
                };
            },
            body);
        break;
    }
    case NodeEngine::octaChorus:
        sways(q.sync ? 0.5 * syncedRateHz(q.rate, q.bpm, q.swirl) : 0.08 * std::exp2(q.rate * 3.8 + q.swirl * 0.9));
        out.add(
            grid, level,
            [&](double hz) noexcept {
                const double band = highPass(hz, 180.0) * lowPass(hz, 5500.0);
                return [&, band](const auto& lag) noexcept {
                    // Four voices a side at 0.44, around 18 ms at a middling Spread.
                    const double voices = lag(0.018 * (0.20 + 1.05 * q.spread));
                    return inSeries(beside(0.28, taps(0.88 * voices, 1.58 * voices)),
                                    looped(0.48 * fb * 0.75 * voices * band));
                };
            },
            [](double) noexcept { return 0.28; });
        break;
    case NodeEngine::vortex: {
        sways(0.10 * std::exp2(q.swirl * 2.4 + q.depth * 1.1));
        const double base = vortexBaseMs(q.rate, q.morph, q.sync, q.bpm) * 0.001;
        const auto ratios = vortexTapRatios(q.spread, q.morph);
        const double damped = 1.0 / (hba::dsp::kTwoPi * (0.000022 + 0.000048 * (1.0 - q.morph)));
        out.add(
            grid, level,
            [&](double hz) noexcept {
                const double band = highPass(hz, 140.0) * lowPass(hz, damped);
                return [&, band](const auto& lag) noexcept {
                    // Six taps at 0.24, of which the first four return.
                    const double out6 = lag(0.6 * base);
                    return inSeries(taps(0.658 * out6, 1.45 * out6),
                                    looped(0.74 * fb * 0.8 * band * lag(0.5 * base * (ratios[0] + ratios[3]))));
                };
            },
            nothing);
        break;
    }
    case NodeEngine::microPitch: {
        const double wet = 0.45 + 0.55 * q.depth, dry = 1.0 - 0.85 * wet;
        const auto semis = microPitchStereoSemitones(q.rate, q.depth, q.feedback, q.morph);
        for (const double st : semis)
            sways(std::abs(std::exp2(st / 12.0) - 1.0) / (0.036 + 0.064 * q.spread));
        // A loop that shifts moves on from its own ring every trip, and finds it again half as strong.
        const double held = std::min(std::abs(semis[0]), std::abs(semis[1])) > 1.0 ? 0.43 : 1.0;
        out.add(
            grid, level,
            [&](double hz) noexcept {
                const double band = highPass(hz, 180.0) * lowPass(hz, 8500.0);
                return [&, band](const auto& lag) noexcept {
                    const double window = held * lag(0.5 * (0.036 + 0.064 * q.spread));
                    return inSeries(beside(dry, steady(0.96 * wet * window)), looped(0.72 * fb * window * band));
                };
            },
            [dry](double) noexcept { return dry; });
        break;
    }
    case NodeEngine::nonLinHalo: {
        sways(0.0);
        const double window =
            (q.sync ? std::clamp(syncedDelayMs(q.rate, q.bpm), 55.0, 520.0) : 55.0 + 440.0 * q.rate) * 0.001;
        const double size = 0.55 + 1.55 * q.rate;
        const double kept = std::clamp(0.22 + 0.69 * q.depth, 0.18, 0.91);
        const double damped = 1.0 / (hba::dsp::kTwoPi * (0.000018 + 0.000040 * (1.0 - q.spread)));
        out.add(
            grid, level,
            [&](double hz) noexcept {
                const double band = highPass(hz, 140.0) * lowPass(hz, damped);
                return [&, band](const auto& lag) noexcept {
                    const double early = 0.75 * lag(0.5 * window), line = lag(0.0515 * size);
                    constexpr double kLate = 0.78 * 0.55 * 0.56 * 1.414;
                    return inSeries(taps(early, 2.3 * early),
                                    beside(0.58, scaled(looped(kept * band * line), kLate * line)));
                };
            },
            nothing);
        break;
    }
    case NodeEngine::count:
        out.addBypass(grid);
        break;
    }
}

struct CrossFeedback {
    double ba = 0.0, dc = 0.0, spiral = 0.0;
};

// The loops between the nodes at one band.
class CrossLoops {
  public:
    CrossLoops(Topology topology, const std::array<NodeGains, kNodeCount>& nodes, std::size_t band, double hz,
               const CrossFeedback& fb) noexcept
        : nodes_(nodes), band_(band), hz_(hz) {
        const auto [ba, dc, sp] = fb;
        switch (topology) {
        case Topology::serial:
            first_ = {around(ba, 1, {0, 1}), around(sp, 1, {0, 1, 2, 3})};
            second_ = {around(dc, 1, {2, 3}), first_[1]};
            break;
        case Topology::dual:
            first_ = {around(ba, 1, {0, 1}), around(0.3025 * sp * sp, 2, {0, 1, 2, 3})};
            second_ = {around(dc, 1, {2, 3}), first_[1]};
            break;
        case Topology::quad:
            first_ = {around(ba * ba, 2, {0, 1}), around(sp * sp, 2, {0, 3})};
            second_ = {around(dc * dc, 2, {2, 3}), first_[1]};
            break;
        case Topology::cross: {
            constexpr double kHalf = 0.7071, kMixed = 0.318;
            first_ = {around(kHalf * ba, 1, {0, 1}), around(-sp * sp, 2, {0, 2}),
                      around(-kMixed * dc * sp, 2, {0, 3, 2}), around(kMixed * ba * sp, 2, {2, 1, 0})};
            second_ = {around(kHalf * dc, 1, {2, 3}), first_[1]};
            third_ = {around(0.1225 * sp * sp, 2, {1, 3})};
            break;
        }
        case Topology::count:
            break;
        }
    }

    // The most any of them gives back at a decay rate. Loops that share a node add in full.
    double most(std::size_t rate) const noexcept {
        double loudest = 0.0;
        for (const auto* group : {&first_, &second_, &third_}) {
            double sum = 0.0;
            for (const auto& loop : *group)
                if (loop.gain > 0.0)
                    sum += returned(loop, rate);
            loudest = std::max(loudest, sum);
        }
        return loudest;
    }

  private:
    struct Loop {
        std::array<std::size_t, kNodeCount> path{};
        std::size_t nodes = 0;
        double gain = 0.0;      // of what is not a node
        double undelayed = 0.0; // what returns with no delay
        double inPhase = 0.0;   // ... and as much of it as adds to the signal
    };
    using Group = std::array<Loop, 4>;

    // `trips` are its ways through the feedback bus: a 140 Hz high-pass and a 9 kHz low-pass.
    Loop around(double gain, int trips, std::initializer_list<std::size_t> path) const noexcept {
        Loop loop;
        if (gain == 0.0)
            return loop;
        const std::complex<double> bus =
            std::complex<double>(0.0, hz_ / 140.0) /
            (std::complex<double>(1.0, hz_ / 140.0) * std::complex<double>(1.0, hz_ / 9000.0));
        std::complex<double> undelayed = gain;
        loop.gain = std::abs(gain);
        for (int i = 0; i < trips; ++i) {
            undelayed *= bus;
            loop.gain *= std::abs(bus);
        }
        for (const auto n : path) {
            loop.path[loop.nodes++] = n;
            undelayed *= nodes_[n].undelayed[band_];
        }
        loop.undelayed = std::abs(undelayed);
        loop.inPhase = undelayed.real();
        return loop;
    }

    // What returns with no delay always meets the signal at the same phase, and rings only where it adds to it.
    double returned(const Loop& loop, std::size_t rate) const noexcept {
        // Peaks that stand still meet somewhere and add in full.
        double mean = 0.0, still = 0.0, squares = 0.0;
        for (std::size_t i = 0; i < loop.nodes; ++i) {
            const auto& node = nodes_[loop.path[i]];
            const Gain g = node.through[band_][rate];
            const double over = g.peak - g.mean;
            mean += g.mean;
            (node.still() ? still : squares) += node.still() ? over : over * over;
        }
        const double over = std::sqrt(still * still + squares);
        const double most = std::max(loop.gain * std::exp(mean + over), loop.undelayed);
        return std::max(0.0, most - loop.undelayed + loop.inPhase);
    }

    const std::array<NodeGains, kNodeCount>& nodes_;
    std::size_t band_;
    double hz_;
    Group first_{}, second_{}, third_{};
};

// Calls `visit(corner)` for each way of taking the values in `ids` from either end of their travel.
template <std::size_t N, typename Visit>
void eachCorner(const Params& low, const Params& high, const std::array<ParamId, N>& ids, Visit&& visit) noexcept {
    for (unsigned corner = 0; corner < (1u << N); ++corner) {
        std::array<double, N> at{};
        bool same = false;
        for (std::size_t i = 0; i < N; ++i) {
            const bool top = ((corner >> i) & 1u) != 0;
            same = same || (top && low[ids[i]] == high[ids[i]]);
            at[i] = static_cast<double>((top ? high : low)[ids[i]]);
        }
        if (!same)
            visit(at);
    }
}

// How long one band rings, or no more than `known` where it rings no longer than that.
inline double bandSeconds(Topology topology, const std::array<NodeGains, kNodeCount>& nodes, const Params& low,
                          const Params& high, const Grid& grid, std::size_t band, double known) noexcept {
    double seconds = 0.0;
    eachCorner(low, high, std::array{ParamId::fbBtoA, ParamId::fbDtoC, ParamId::fbSpiral},
               [&](const auto& at) noexcept {
                   constexpr double kReturn = 0.82;
                   const CrossLoops loops(topology, nodes, band, grid.hz[band],
                                          {kReturn * at[0], kReturn * at[1], kReturn * at[2]});
                   if (loops.most(0) >= kSustains) {
                       seconds = kForever;
                       return;
                   }
                   // From the fastest rate down, the time falls to its least just under the rate the loops still allow.
                   double least = kForever;
                   for (std::size_t r = kRates; --r > 0 && least > known;) {
                       double rise = looped(loops.most(r)).peak;
                       for (const auto& node : nodes)
                           rise += std::max(0.0, node.through[band][r].peak);
                       const double now = (kFloorNepers + rise) / grid.rate[r];
                       if (now > least)
                           break;
                       least = now;
                   }
                   seconds = std::max(seconds, least);
               });
    return seconds;
}

inline double nodeSeconds(const Params& low, const Params& high, double bpm, double sampleRate) noexcept {
    const Grid grid;
    std::array<NodeGains, kNodeCount> nodes{};
    for (int n = 0; n < kNodeCount; ++n) {
        const std::array ids{nodeParam(n, NodeField::rate),
                             nodeParam(n, NodeField::depth),
                             nodeParam(n, NodeField::spread),
                             nodeParam(n, NodeField::feedback),
                             nodeParam(n, NodeField::level),
                             ParamId::morph,
                             ParamId::swirl};
        const auto engine = static_cast<NodeEngine>(low.choice(nodeParam(n, NodeField::engine)));
        eachCorner(low, high, ids, [&](const auto& at) noexcept {
            addNode(nodes[static_cast<std::size_t>(n)], grid,
                    {engine, at[0], at[1], at[2], at[3], at[4], at[5], at[6], low.on(ParamId::tempoSync), bpm},
                    sampleRate);
        });
    }

    const auto topology = static_cast<Topology>(low.choice(ParamId::topology));
    double longest = 0.0;
    for (std::size_t b = 0; b < kBands; ++b) {
        const double seconds = bandSeconds(topology, nodes, low, high, grid, b, longest);
        if (seconds == kForever)
            return kForever;
        longest = std::max(longest, seconds);
    }
    return longest;
}

// How long the post filter rings by itself.
inline double filterSeconds(const hba::dsp::FilterSpec& spec, const hba::dsp::FilterRate& rate) noexcept {
    using hba::dsp::FilterModel;
    const double sr = rate.sampleRate;
    hba::dsp::FilterCoefs c;
    c.set(spec, rate);
    // From the loudest a resonance gives down to the floor, through `stages` like it in a row.
    const auto ring = [](double tau, double gain, int stages) noexcept {
        const double depth = kFloorNepers + std::log(std::max(1.0, 3.0 * gain));
        return tau * (depth + static_cast<double>(stages - 1) * std::log(2.0 * depth));
    };
    // `g` and `k` are a stage's pre-warped cutoff and damping; under a Q of a half the slower of its two decays is
    // left.
    const auto resonance = [&](double g, double k, int stages, double extraTau = 0.0) noexcept {
        const double w = std::sin(std::min(2.0 * std::atan(g), 0.9 * hba::dsp::kPi));
        const double tau = (k > 2.0 ? k : 2.0 / k) / (sr * w);
        return ring(tau + extraTau, 2.0 / k, stages);
    };
    switch (spec.model) {
    case FilterModel::lp12:
    case FilterModel::hp12:
    case FilterModel::bp12:
    case FilterModel::notch:
    case FilterModel::peak:
    case FilterModel::allpass:
    case FilterModel::morph:
        return resonance(c.svf.g, c.svf.k, 1);
    case FilterModel::lp24:
    case FilterModel::hp24:
    case FilterModel::bp24:
        return resonance(c.svf.g, c.svf.k, 2);
    // Under their edge they still hiss.
    case FilterModel::ladder6:
    case FilterModel::ladder12:
    case FilterModel::ladder18:
    case FilterModel::ladder24:
        return kForever;
    case FilterModel::ms20: {
        const double damping = hba::dsp::TptKorg35::kSelfOscillation - c.feedback;
        return damping > 0.0 ? resonance(c.g, damping, 1) : kForever;
    }
    case FilterModel::variLp:
    case FilterModel::variHp:
    case FilterModel::variBp:
    case FilterModel::stagger5: {
        const hba::dsp::FilterResponse response(c);
        if (response.selfOscillates())
            return kForever;
        const bool stagger = spec.model == FilterModel::stagger5;
        const hba::dsp::SvfCoefs& stage = stagger ? c.stagger.stages[0] : c.vari.c1;
        return resonance(stage.g, stage.k, stagger ? 1 : 3, response.loopTau());
    }
    case FilterModel::vowel: {
        double longest = 0.0;
        for (const auto& formant : c.vowel.formants)
            longest = std::max(longest, resonance(formant.g, formant.k, 1));
        return longest;
    }
    case FilterModel::combPos:
    case FilterModel::combNeg: {
        const bool negative = spec.model == FilterModel::combNeg;
        const double fed = std::abs(hba::dsp::CombTuning::feedback(c.feedback, negative));
        const double trip = hba::dsp::CombTuning::make(sr).delayFor(c.hz, negative) / sr;
        return ring(trip / -std::log(fed), 2.0, 1);
    }
    case FilterModel::freqShift: {
        // The Hilbert pair in its loop holds the lowest notes for up to 10 ms.
        const double fed = std::max(1.0e-6, c.feedback);
        return ring(0.010 * (1.0 - 1.0 / std::log(fed)), 2.0, 1);
    }
    case FilterModel::thru:
        break;
    }
    return 0.0;
}

// The longest over what the routes can move: resonance rings longest at its most, and where along a cutoff's or a
// slope's travel a ring is longest depends on the model.
inline double postFilterSeconds(const Params& low, const Params& high, double sampleRate) noexcept {
    const auto rate = hba::dsp::FilterRate::make(sampleRate);
    const auto model = static_cast<hba::dsp::FilterModel>(low.choice(ParamId::filterModel));
    const double hzLow = static_cast<double>(low[ParamId::filterCutoff]);
    const double hzHigh = static_cast<double>(high[ParamId::filterCutoff]);
    const double shapeLow = static_cast<double>(low[ParamId::filterShape]);
    const double shapeHigh = static_cast<double>(high[ParamId::filterShape]);
    const int cutoffs = hzHigh > hzLow ? 9 : 1, shapes = shapeHigh > shapeLow ? 5 : 1;
    double longest = 0.0;
    for (int i = 0; i < cutoffs; ++i)
        for (int j = 0; j < shapes; ++j) {
            const double hz = i == 0 ? hzLow : hzLow * std::pow(hzHigh / hzLow, static_cast<double>(i) / (cutoffs - 1));
            const double shape =
                j == 0 ? shapeLow : shapeLow + (shapeHigh - shapeLow) * static_cast<double>(j) / (shapes - 1);
            longest = std::max(longest,
                               filterSeconds({model, hz, static_cast<double>(high[ParamId::filterRes]), shape}, rate));
        }
    return longest;
}

} // namespace co::tail
