// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/AudioHistory.h"
#include "hba/dsp/nonblocking.h"
#include "lc/params.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>

namespace livecut::engine {

using lc::Drum;

// A set of drums, one bit each.
using Drums = unsigned;
constexpr Drums only(Drum drum) noexcept HBA_NONBLOCKING { return 1u << static_cast<unsigned>(drum); }
inline constexpr Drums kEveryDrum = only(Drum::kick) | only(Drum::snare) | only(Drum::other) | only(Drum::layered);

// The last hits of the track, found as they arrive, and which of them are its kicks and its snares. A hit is weighed by
// what it adds to the sound already there, so a bass note under a break is not a kick. What a drum is depends on the
// break around it: a snare is a noisy hit about as strong as the strongest one lately, so a ghost note or a hat is not.
class DrumHits {
  public:
    using Frame = std::int64_t;
    enum Band : std::uint8_t { bass, body, top, bandCount };
    using Bands = std::array<double, bandCount>;

    struct Hit {
        Frame at = 0;
        double level = 0; // 0 until the slot holds a hit
        Bands energy{};   // over the frames heard
        Bands before{};   // mean power over as long before it
        int heard = 0;    // frames of it weighed so far
        bool held() const noexcept HBA_NONBLOCKING { return level > 0; }
    };

    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        rate = sampleRate;
        cellFrames = frames(.004);
        window = cellFrames * static_cast<int>(cells.size());
        gap = frames(.034);
        peakFrames = frames(.004);
        const auto smooth = [this](double hz) { return 1 - std::exp(-2 * std::numbers::pi * hz / rate); };
        lowPass = smooth(150);
        highPass = smooth(3000);
        decay = std::exp(-1 / (.012 * rate));
        rise = 1 - std::exp(-1 / (.001 * rate));
        hold = std::exp(-1 / (.12 * rate));
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        ring = {};
        newest = 0;
        channels = {};
        cells = {};
        cell = {};
        cellAt = cellFilled = 0;
        peak = full = fast = slow = crest = 0;
        strongestKick = strongestSnare = 0;
        plainKickTop = 1;
    }

    // True on the frame a hit starts. A jump in the frames ends the weighing of the hit before it.
    bool process(StereoFrame input, Frame frame) noexcept HBA_NONBLOCKING {
        double level = 0, edge = 0;
        Bands power{};
        const std::array<double, 2> data{input.left, input.right};
        for (std::size_t i = 0; i < data.size(); ++i) {
            auto& c = channels[i];
            const double x = data[i], delta = x - c.last;
            c.last = x;
            level += x * x;
            edge += 12 * delta * delta;
            // Each band falls 12 dB an octave outside itself. What is left after taking the lows from the input would
            // not: the low-pass turns their phase, so most of a kick would still be in it.
            const double low = c.lows[1].low(c.lows[0].low(x, lowPass), lowPass);
            const double treble = c.highs[1].high(c.highs[0].high(x, highPass), highPass);
            const double rest = c.rests[1].high(c.rests[0].high(x, lowPass), lowPass) - treble;
            power[bass] += low * low;
            power[body] += rest * rest;
            power[top] += treble * treble;
        }
        // A peak catches the very first sample of a stick. A second path
        // catches hats that rise through a loud snare without a sudden peak.
        level += edge;
        full += rise * (level - full);
        fast += rise * (edge - fast);
        crest = std::max(fast, crest * hold);
        const bool bright =
            fast > .16 * full && fast > 1.5625 * slow && std::sqrt(fast) - std::sqrt(slow) > .14 * std::sqrt(crest);
        const bool struck =
            level > 1.e-8 && (bright || level > peak * 3.5) && (!latest().held() || frame - latest().at >= gap);
        slow += (1 - decay) * (edge - slow);
        peak = std::max(level, peak * decay);
        if (struck) {
            newest = (newest + 1) % kHits;
            ring[newest] = {.at = frame, .level = level, .before = lately()};
        }
        auto& hit = ring[newest];
        if (hit.held() && hit.heard < window && frame - hit.at == hit.heard) {
            if (hit.heard < peakFrames)
                hit.level = std::max(hit.level, level);
            for (std::size_t b = 0; b < bandCount; ++b)
                hit.energy[b] += power[b];
            if (++hit.heard == window)
                weigh();
        }
        for (std::size_t b = 0; b < bandCount; ++b)
            cell[b] += power[b];
        if (++cellFilled == cellFrames) {
            cells[cellAt] = cell;
            cellAt = (cellAt + 1) % cells.size();
            cell = {};
            cellFilled = 0;
        }
        return struck;
    }

    static constexpr std::size_t kHits = 128;
    std::span<const Hit> hits() const noexcept HBA_NONBLOCKING { return ring; }
    // The nth hit back from the latest. One that never came is not held.
    const Hit& recent(std::size_t n) const noexcept HBA_NONBLOCKING { return ring[(newest + kHits - n) % kHits]; }
    const Hit& latest() const noexcept HBA_NONBLOCKING { return recent(0); }

    Drum drum(const Hit& hit) const noexcept HBA_NONBLOCKING {
        // The start of any drum is its stick. The next hit cannot cut one shorter than the gap.
        if (hit.heard < gap)
            return Drum::other;
        const auto added = gain(hit);
        if (lowDrum(added)) {
            if (added[bass] < kNearKick * strongestKick)
                return Drum::other;
            return added[top] > plainKickTop * added[bass] ? Drum::layered : Drum::kick;
        }
        return snareLike(added) && added[body] >= kNearSnare * strongestSnare ? Drum::snare : Drum::other;
    }

  private:
    // A kick this far under the strongest lately is not one. A ghost note is about a seventh of the snare it follows.
    static constexpr double kNearKick = .1, kNearSnare = .2;
    static constexpr std::size_t kRecent = 32;

    // A steady note measures up to a fifth louder in one window than in the next, so that much is not a hit's.
    static Bands gain(const Hit& hit) noexcept HBA_NONBLOCKING {
        Bands added{};
        for (std::size_t b = 0; b < bandCount; ++b)
            added[b] = std::max(0., hit.energy[b] - 1.25 * hit.before[b] * hit.heard);
        return added;
    }
    static bool lowDrum(const Bands& added) noexcept HBA_NONBLOCKING {
        return added[bass] > .6 * added[body] && added[top] < .15 * (added[bass] + added[body]);
    }
    static bool snareLike(const Bands& added) noexcept HBA_NONBLOCKING {
        return added[body] > 0 && added[top] < added[bass] + added[body];
    }

    Bands lately() const noexcept HBA_NONBLOCKING {
        Bands mean{};
        for (std::size_t b = 0; b < bandCount; ++b) {
            for (const auto& c : cells)
                mean[b] += c[b];
            mean[b] /= window;
        }
        return mean;
    }

    void weigh() noexcept HBA_NONBLOCKING {
        strongestKick = strongestSnare = 0;
        std::array<double, kRecent> tops{}; // in order
        std::size_t kicks = 0;
        for (std::size_t i = 0; i < kRecent; ++i) {
            const auto added = gain(recent(i));
            if (lowDrum(added)) {
                strongestKick = std::max(strongestKick, added[bass]);
                // MSVC's sorting algorithms are not known to be nonblocking.
                const double share = added[top] / added[bass];
                std::size_t place = kicks++;
                for (; place > 0 && tops[place - 1] > share; --place)
                    tops[place] = tops[place - 1];
                tops[place] = share;
            } else if (snareLike(added))
                strongestSnare = std::max(strongestSnare, added[body]);
        }
        // Half the kicks of a four-to-the-floor groove carry its clap, so the plain ones are the quarter with the
        // least top. A snare on a kick has about three times theirs. Calling a plain kick a layer only leaves it out of
        // the new rhythm. Calling a layer a kick puts a snare where the break has none.
        plainKickTop = 2.5 * std::max(.001, tops[kicks / 4]);
    }

    int frames(double seconds) const noexcept HBA_NONBLOCKING {
        return std::max(1, static_cast<int>(std::lround(rate * seconds)));
    }

    struct Pole {
        double state = 0;
        double low(double x, double turn) noexcept HBA_NONBLOCKING { return state += turn * (x - state); }
        double high(double x, double turn) noexcept HBA_NONBLOCKING { return x - low(x, turn); }
    };
    struct Channel {
        std::array<Pole, 2> lows{}, rests{}, highs{};
        double last = 0;
    };

    std::array<Hit, kHits> ring{};
    std::size_t newest = 0;
    std::array<Channel, 2> channels{};
    std::array<Bands, 11> cells{}; // the last 44 ms, 4 ms each
    Bands cell{};
    std::size_t cellAt = 0;
    double rate = 48000;
    int cellFilled = 0, cellFrames = 192, window = 2112, gap = 1632, peakFrames = 192;
    double lowPass = 0, highPass = 0, decay = 0, rise = 0, hold = 0;
    double peak = 0, full = 0, fast = 0, slow = 0, crest = 0;
    double strongestKick = 0, strongestSnare = 0, plainKickTop = 1;
};

} // namespace livecut::engine
