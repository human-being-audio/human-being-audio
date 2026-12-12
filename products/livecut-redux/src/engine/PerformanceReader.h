// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/AudioHistory.h"
#include "engine/Performance.h"
#include "engine/RealtimeAssert.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <stdexcept>

namespace livecut::engine {

// A single causal input recording. No gesture ever samples its own output.
class PerformanceReader {
  public:
    void prepare(double sampleRate) {
        rate = sampleRate;
        // Loops may keep folding a beat four positions back until the end
        // of this one, even at the cutter's eight-second bar limit.
        const auto longestBeat = static_cast<std::size_t>(std::ceil(2.0 * rate));
        if (!history.prepare(5 * longestBeat + 2))
            throw std::length_error("Performance needs five beats of stereo history");
        hop = frames(.012);
        release = frames(.004);
        lowAlpha = 1 - std::exp(-2 * std::numbers::pi * 175 / rate);
        highAlpha = 1 - std::exp(-2 * std::numbers::pi * 2800 / rate);
        decay = std::exp(-1 / (.012 * rate));
        rise = 1 - std::exp(-1 / (.001 * rate));
        hold = std::exp(-1 / (.12 * rate));
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        const bool valid = history.reset();
        LC_ASSERT(valid);
        (void)valid;
        clock = 0;
        previousAge = -1;
        join = {};
        detector = {};
        hits = {};
        for (auto& beat : firstBeat)
            beat = -1;
        section = {};
    }

    StereoFrame process(StereoFrame input, const PerformanceMove& move, int age,
                        int beatFrames) noexcept HBA_NONBLOCKING {
        if (age != 0 && age != previousAge + 1)
            reset();
        if (!history.append(input)) {
            LC_ASSERT(false);
            return input;
        }
        const auto now = clock++;
        previousAge = age;
        if (age == 0 || !now) {
            section = {};
            for (std::size_t i = firstBeat.size() - 1; i > 0; --i)
                firstBeat[i] = firstBeat[i - 1];
            firstBeat[0] = now - age;
            frontPeak = 0;
            patternLength = 0;
            picked = -1;
            const auto& last = hits[detector.slot];
            strike = last.level > 0 && now - last.start < hop ? now : -1;
        }
        if (detect(input, now)) {
            if (strike < 0)
                strike = now;
            if (now - strike >= frames(.048))
                section.closed = true;
            else
                section = {};
        }
        if (age < frames(.024))
            frontPeak = std::max(frontPeak, std::max(std::abs(input.left), std::abs(input.right)));
        if (!move.active || age < 0 || age >= beatFrames)
            return input;
        if (move.mode == Gesture::stretch)
            return section.closed ? input : stretch(input, move, age, beatFrames, now);
        if (firstBeat[0] < 0)
            return input;
        if (patternLength != beatFrames || patternMove != move)
            plan(move, beatFrames);
        return (move.mode == Gesture::flip || move.mode == Gesture::tape) ? playSlices(input, age) : play(input, age);
    }

    StereoFrame processShaped(StereoFrame input, const PerformanceMove& move, int age, int beatFrames, float gain,
                              int declickFrames) noexcept HBA_NONBLOCKING {
        const auto played = process(input, move, age, beatFrames);
        if (age == 0) {
            // Cancel only the gain step on the signal already present. The new hit keeps its own leading edge.
            const float delta = join.gain - gain;
            join.offset = {delta * join.previous.left, delta * join.previous.right};
            join.closing = delta > 0;
            join.length = std::abs(delta) > 0 ? std::clamp(declickFrames, frames(.0003), frames(.003)) : 0;
        }
        join.previous = input;
        join.gain = gain;
        StereoFrame out{played.left * gain, played.right * gain};
        if (age < join.length) {
            const double u = static_cast<double>(age) / join.length;
            const float w = static_cast<float>(.5 + .5 * std::cos(std::numbers::pi * u));
            const float tail = w * (join.closing ? 1 - gain : gain);
            out.left += join.offset.left * tail;
            out.right += join.offset.right * tail;
        }
        return out;
    }

  private:
    struct {
        StereoFrame previous{}, offset{};
        float gain = 1;
        int length = 0;
        bool closing = false;
    } join;
    using Frame = std::int64_t;
    AudioHistory history;
    double rate = 48000;
    Frame clock = 0;
    int hop = 576, release = 192, previousAge = -1;

    std::array<Frame, 5> firstBeat{};
    double lowAlpha = 0, highAlpha = 0, decay = 0, rise = 0, hold = 0;

    // Score the first 44 ms of an attack, preferring a stick with both a
    // midrange body and some top over a bare hat or a loud low thump.
    struct Hit {
        Frame start = 0;
        double level = 0, bass = 0, body = 0, top = 0;
        double score() const noexcept HBA_NONBLOCKING { return level * top * body / (.3 * body + bass + 1.e-5); }
    };
    std::array<Hit, 128> hits{};
    struct {
        std::size_t slot = 0;
        double peak = 0, full = 0, fast = 0, slow = 0, crest = 0;
        std::array<double, 2> low{}, high{}, last{};
    } detector;

    bool detect(StereoFrame input, Frame now) noexcept HBA_NONBLOCKING {
        double level = 0, edge = 0, top = 0, bass = 0, body = 0;
        const std::array<double, 2> data{input.left, input.right};
        for (std::size_t i = 0; i < data.size(); ++i) {
            const double x = data[i], delta = x - detector.last[i];
            detector.last[i] = x;
            level += x * x;
            edge += 12 * delta * delta;
            const auto lo = detector.low[i] += lowAlpha * (x - detector.low[i]);
            const auto hi = detector.high[i] += highAlpha * (x - detector.high[i]);
            bass += lo * lo;
            body += (hi - lo) * (hi - lo);
            top += (x - hi) * (x - hi);
        }
        // A peak catches the very first sample of a stick. A second path
        // catches hats that rise through a loud snare without a sudden peak.
        level += edge;
        detector.full += rise * (level - detector.full);
        detector.fast += rise * (edge - detector.fast);
        detector.crest = std::max(detector.fast, detector.crest * hold);
        const bool bright = detector.fast > .16 * detector.full && detector.fast > 1.5625 * detector.slow &&
                            std::sqrt(detector.fast) - std::sqrt(detector.slow) > .14 * std::sqrt(detector.crest);
        const auto& last = hits[detector.slot];
        const bool onset = level > 1.e-8 && (bright || level > detector.peak * 3.5) &&
                           (last.level == 0 || now - last.start >= frames(.034));
        detector.slow += (1 - decay) * (edge - detector.slow);
        detector.peak = std::max(level, detector.peak * decay);
        if (onset) {
            detector.slot = (detector.slot + 1) % hits.size();
            hits[detector.slot] = {now, level};
        }
        auto& hit = hits[detector.slot];
        if (hit.level > 0 && now - hit.start < frames(.044)) {
            if (now - hit.start < frames(.004))
                hit.level = std::max(hit.level, level);
            hit.bass += bass;
            hit.body += body;
            hit.top += top;
        }
        return onset;
    }

    Frame donor(Frame start, int length) const noexcept HBA_NONBLOCKING {
        Frame pos = start;
        double best = 0;
        for (const auto& hit : hits) {
            if (hit.start < start - length * 2LL - length / 10 || hit.start > start + length * 6LL / 100 ||
                hit.start < history.retainedRegion().firstFrame)
                continue;
            const double value = hit.score();
            if (value > best) {
                pos = hit.start;
                best = value;
            }
        }
        return pos;
    }

    struct Splice {
        int start, stop;
        Frame source;
        double speed, gain, wet, pan, damping;
    };
    std::array<Splice, 8> pattern{};
    PerformanceMove patternMove{};
    int patternLength = 0;
    std::size_t count = 0;
    Frame picked = -1, strike = -1;
    float frontPeak = 0;

    struct DrumSlice {
        int start, stop, gate;
        Frame source;
    };
    std::array<DrumSlice, 4> drumSlices{};

    // Flip keeps the first drum, then permutes distinct earlier attacks. The
    // nearest unused hit in the requested beat wins. Sparse breaks can borrow
    // from another completed beat, never from the incoming slice or an echo.
    void planFlip(double x, double y, std::size_t variant, bool end, int length) noexcept HBA_NONBLOCKING {
        constexpr int rhythms[][5] = {{5, 8}, {2, 6, 8}, {3, 5, 7, 8}, {2, 4, 7, 8}, {2, 3, 5, 7, 8}};
        constexpr int cells[][4] = {{2, 0, 3, 1}, {1, 3, 0, 2}, {3, 1, 2, 0}};
        const auto& grid = rhythms[std::min(4, static_cast<int>(5 * x) + static_cast<int>(end))];
        const auto& order = cells[(variant + static_cast<std::size_t>(end)) % 3];
        const auto reach = 1 + std::min(3, static_cast<int>(4 * y));
        const auto oldest = history.retainedRegion().firstFrame;
        for (int j = 0; grid[j] < 8; ++j) {
            Frame source = -1;
            double best = 10.;
            for (const auto& hit : hits) {
                if (hit.level == 0 || hit.start < oldest || hit.start >= firstBeat[0])
                    continue;
                bool used = false;
                for (std::size_t k = 0; k < count; ++k)
                    used = used || drumSlices[k].source == hit.start;
                if (used)
                    continue;
                for (std::size_t back = 1; back < firstBeat.size(); ++back) {
                    const auto start = firstBeat[back], stop = firstBeat[back - 1];
                    if (start < 0 || hit.start < start || hit.start >= stop)
                        continue;
                    const double phase = static_cast<double>(hit.start - start) / static_cast<double>(stop - start);
                    const double distance = std::abs(static_cast<int>(back) - reach) + std::abs(phase - .25 * order[j]);
                    if (distance < best) {
                        best = distance;
                        source = hit.start;
                    }
                    break;
                }
            }
            if (source < 0)
                break;
            // Never smuggle a second strike into a longer slot. Silence
            // after the selected drum belongs to the rhythm.
            auto next = firstBeat[0];
            for (const auto& hit : hits) {
                if (hit.level > 0 && hit.start > source && hit.start < next)
                    next = hit.start;
            }
            const int start = static_cast<int>(std::lround(length * (grid[j] / 8.)));
            const int stop = static_cast<int>(std::lround(length * (grid[j + 1] / 8.)));
            drumSlices[count++] = {start, stop, start + static_cast<int>(std::min<Frame>(stop - start, next - source)),
                                   source};
        }
    }

    // Close only the outgoing read before the new hit. A crossfade over
    // the incoming attack would either shave it or admit the preceding drum.
    StereoFrame playSlices(StereoFrame input, int age) const noexcept HBA_NONBLOCKING {
        if (count == 0)
            return input;
        // A rest before a syncopated entry is not a donor. Keep a late strike intact if no audio
        // preceded it. A detected attack inside the front window lands right on the new grid line.
        const bool tape = patternMove.mode == Gesture::tape;
        const auto leadIn = strike - firstBeat[0];
        const bool fromStrike =
            tape && strike >= 0 && leadIn >= 0 && leadIn < std::min(frames(.024), drumSlices[0].start / 2);
        if (tape && !fromStrike && frontPeak < .0001f)
            return input;
        const int lead = std::max(1, std::min(release / 3, patternLength / 32));
        const auto gate = [&](int end) { return fade(static_cast<double>(end - 1 - age) / lead); };
        if (age < drumSlices[0].start)
            return blend({}, input, gate(drumSlices[0].start));
        for (std::size_t i = 0; i < count; ++i) {
            const auto& sp = drumSlices[i];
            if (age >= sp.stop)
                continue;
            StereoFrame current{};
            if (age < sp.gate) {
                const auto region = history.retainedRegion();
                const auto local = age - sp.start;
                const auto original = (fromStrike ? strike : sp.source) + local - region.firstFrame;
                // Braking is a speed envelope on the copy. The initial strike is always a direct read.
                const int keep = frames(.024);
                const auto source = [&]() noexcept HBA_NONBLOCKING {
                    if (patternMove.mode != Gesture::tape || patternMove.y <= 0 || local <= keep)
                        return history.read(region, original);
                    const double t = local - keep;
                    const double u = t / (sp.stop - sp.start - keep);
                    const double delay = patternMove.y * t * u * u * (1 - .5 * u);
                    const auto offset = static_cast<Frame>(std::ceil(delay));
                    return history.readFractional(region, original - offset, static_cast<double>(offset) - delay);
                }();
                if (!source)
                    return input;
                current = *source;
            }
            if (i + 1 < count)
                return blend({}, current, gate(sp.gate));
            if (sp.gate < sp.stop)
                current = blend({}, current, gate(sp.gate));
            return blend(input, current, gate(sp.stop));
        }
        return input;
    }

    // Grid positions are rounded once, with each splice owning [start, stop).
    // A tempo change replans the endpoints against the same recorded beats.
    void plan(const PerformanceMove& move, int length) noexcept HBA_NONBLOCKING {
        patternMove = move;
        patternLength = length;
        count = 0;
        const auto add = [&](double from, double until, Frame source, double speed, double gain = 1., double wet = 1.,
                             double pan = 0., double damping = 0.) {
            if (source < 0)
                return; // the requested earlier beat has not played yet
            pattern[count++] = {static_cast<int>(std::lround(length * from)),
                                static_cast<int>(std::lround(length * until)),
                                source,
                                speed,
                                gain,
                                wet,
                                pan,
                                damping};
        };
        const auto r = static_cast<std::size_t>(std::clamp(move.variant, 0, 2));
        const double sign = r % 2 ? -1 : 1;
        const double x = std::clamp(move.x, 0.f, 1.f), y = std::clamp(move.y, 0.f, 1.f);
        const auto mode = move.mode;
        if (mode == Gesture::flip) {
            planFlip(x, y, r, move.end, length);
        } else if (mode == Gesture::reply) {
            constexpr double offsets[][5] = {{.5, 1}, {.375, .75, 1}, {.25, .625, .875, 1}, {.25, .5, .75, .875, 1}};
            constexpr int notes[][4] = {{0, -5, 0, -12}, {0, 7, 0, -5}, {-5, 0, -12, 0}};
            const auto& at = offsets[std::min(3, static_cast<int>(4 * x) + move.end)];
            for (int j = 0; at[j] < 1; j++)
                add(at[j], at[j + 1], 0, std::exp2(notes[r][j] / 12.), (.63 + .54 * y) * (j % 2 ? .83 : 1),
                    .38 + .6 * y, sign * (j % 2 ? -.19 : .19), 1.15 - .85 * y);
        } else if (mode == Gesture::tape) {
            constexpr int patterns[][4] = {{6, 8}, {4, 8}, {3, 6, 8}, {2, 4, 6, 8}};
            const auto& grid = patterns[std::min(3, static_cast<int>(4 * x) + static_cast<int>(move.end))];
            for (int j = 0; grid[j] < 8; ++j) {
                const int start = static_cast<int>(std::lround(length * (grid[j] / 8.)));
                const int stop = static_cast<int>(std::lround(length * (grid[j + 1] / 8.)));
                drumSlices[count++] = {start, stop, stop, firstBeat[0]};
            }
        } else if (mode == Gesture::rush || mode == Gesture::warpCut) {
            const bool rush = mode == Gesture::rush;
            const int n = 2 + static_cast<int>(std::lround((rush ? 5 : 4) * x)) + move.end;
            const double ratio = rush ? .79 : .61 + .77 * y;
            const double floor = std::min(1. / n, .031 * rate / length);
            double sum = 0, smallest = 1;
            for (int j = 0; j < n; ++j) {
                const double v = std::pow(ratio, j);
                sum += v;
                smallest = std::min(v, smallest);
            }
            smallest /= sum;
            const double even = smallest < floor ? (floor - smallest) / (1. / n - smallest) : 0;
            double start = 0.;
            for (int j = 0; j < n; ++j) {
                const double stop = start + (1 - even) * std::pow(ratio, j) / sum + even / n;
                const double t = static_cast<double>(j) / (n - 1);
                if (j)
                    add(start, stop, firstBeat[0], rush ? std::exp2((2 * y - 1) * t) : 1, .64 + .36 * t, .98,
                        sign * (j % 2 ? .09 : -.09), .3);
                start = stop;
            }
        } else if (mode == Gesture::loops) {
            const int n = 1 << std::min(3, static_cast<int>(x * 4));
            const auto back = 1U << std::min(2, static_cast<int>(y * 3));
            for (int j = 0; j < n; ++j)
                add(1. * j / n, (1. + j) / n, firstBeat[back], 1);
        } else if (mode == Gesture::bounce) {
            const int n = x > .68 || move.end ? 6 : 3;
            for (int j = 1; j < n; j++) {
                const double t = 1. * j / n;
                add(t, (1. + j) / n, firstBeat[0], std::exp2(std::round(12 * (y - .35) * t) / 12), j % 2 ? .73 : 1, .98,
                    .07 * sign, .55);
            }
        } else if (mode == Gesture::sqPusher) {
            const int n = x > .68 || move.end ? 8 : 4;
            constexpr int rhythm[][8] = {{0, 3, 0, 2, 1, 3, 0, 3}, {0, 1, 3, 1, 2, 0, 2, 1}, {0, 2, 1, 0, 3, 1, 0, 2}};
            if (firstBeat[1] < 0)
                return;
            const auto quarter = (firstBeat[0] - firstBeat[1]) / 4;
            for (int j = 1; j < n; j++)
                if (j % 2 || x > .32)
                    add(1. * j / n, (1. + j) / n, firstBeat[1] + rhythm[r][j] * quarter, j % 3 == 0 ? .75 : 1, .96, .96,
                        0, 1.6 * (1 - y));
        } else if (mode == Gesture::cutProc11) {
            const int n = 1 + static_cast<int>(std::lround(3 * x));
            constexpr double offsets[] = {.25, .5, .375};
            const double at = offsets[r];
            for (int j = 0; j < n; j++)
                add(at + (1 - at) * j / n, at + (1 - at) * (j + 1) / n, firstBeat[y > .6 ? 2 : 1], 1, .95, .96, 0,
                    1.3 * (1 - y));
        }
    }

    StereoFrame play(StereoFrame input, int age) noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < count; ++i) {
            const auto& sp = pattern[i];
            if (age < sp.start || age >= sp.stop)
                continue;
            const auto mode = patternMove.mode;
            if (picked < 0) {
                if (mode == Gesture::reply)
                    picked = donor(firstBeat[0], patternLength);
                else
                    picked = strike >= 0 ? strike : firstBeat[0];
            }
            const bool retrigger =
                mode == Gesture::rush || mode == Gesture::warpCut || mode == Gesture::bounce || mode == Gesture::reply;
            const double t = age - sp.start;
            const double f = t / (sp.stop - sp.start);
            const double offset = t * sp.speed;
            const auto region = history.retainedRegion();
            const auto frame = (retrigger ? picked : sp.source) + static_cast<Frame>(offset);
            const auto sample = history.readFractional(region, frame - region.firstFrame, offset - std::floor(offset));
            if (!sample)
                return input;
            const double k = std::min<double>(release, (sp.stop - sp.start) * .25);
            const double w = sp.wet * fade(t / std::min(.0007 * rate, k)) * fade((sp.stop - 1 - age) / k);
            const double gain = sp.gain * std::exp(-sp.damping * f);
            return blend(input,
                         {static_cast<float>(sample->left * gain * (1 - sp.pan)),
                          static_cast<float>(sample->right * gain * (1 + sp.pan))},
                         w);
        }
        return input;
    }

    struct Section {
        bool closed = false;
        int first = 0, next = 0;
        Frame previous = 0, current = 0;
        double compensation = 0;
    } section;

    int frames(double seconds) const noexcept HBA_NONBLOCKING {
        return std::max(1, static_cast<int>(std::lround(rate * seconds)));
    }
    static double fade(double x) noexcept HBA_NONBLOCKING {
        return .5 - .5 * std::cos(std::numbers::pi * std::clamp(x, 0., 1.));
    }
    static StereoFrame blend(StereoFrame a, StereoFrame b, double amount, double gain = 1) noexcept HBA_NONBLOCKING {
        return {static_cast<float>(gain * ((1 - amount) * a.left + amount * b.left)),
                static_cast<float>(gain * ((1 - amount) * a.right + amount * b.right))};
    }

    // Align the already-recorded lead-in of both reads. A full future overlap
    // would require latency on the first splice. Both channels vote together.
    Frame aligned(Frame reference, Frame target, Frame first, Frame latest) noexcept HBA_NONBLOCKING {
        const int stride = std::max(1, hop / 96);
        const int span = std::min(hop / 2, static_cast<int>(target - first));
        const auto region = history.retainedRegion();
        const auto window = history.readWindow(region, 0, static_cast<std::size_t>(region.frameCount));
        LC_ASSERT(window);
        const auto at = [&](Frame frame) {
            const auto i = static_cast<std::size_t>(frame - region.firstFrame);
            return i < window->first.size() ? window->first[i] : window->second[i - window->first.size()];
        };
        // A ±5 ms search cannot reach a phase match for a 40 Hz kick.
        // Estimate how quickly this body changes over the last hop. Widen
        // only for slow cycles so a snare keeps its local decay and texture.
        double energy = 0, change = 0;
        auto last = at(reference);
        for (int i = stride; i <= hop; i += stride) {
            const auto cur = at(reference - i);
            const double l = cur.left - last.left, r = cur.right - last.right;
            energy += cur.left * cur.left + cur.right * cur.right;
            change += l * l + r * r;
            last = cur;
        }
        const double threshold = 2 * std::numbers::pi * 150 * stride / rate;
        const int radius = frames(change < energy * threshold * threshold ? .021 : .005);
        const Frame lo = std::max(first + span, target - radius);
        const Frame hi = std::min(latest, target + radius);
        section.compensation = 0;
        if (lo >= hi || span < stride)
            return target;
        Frame best = target;
        double highest = -2.;
        const auto probe = [&](Frame candidate) {
            double ab = 0, aa = 0, bb = 0;
            for (int i = 0; i <= span; i += stride) {
                const auto a = at(reference - i), b = at(candidate - i);
                aa += a.left * a.left + a.right * a.right;
                bb += b.left * b.left + b.right * b.right;
                ab += a.left * b.left + a.right * b.right;
            }
            const double d = static_cast<double>(candidate - target) / radius;
            const double score = ab / std::sqrt(aa * bb + 1.e-18) - .056 * d * d;
            if (score > highest) {
                highest = score;
                best = candidate;
            }
        };
        const int coarse = std::max(1, radius / 60);
        for (Frame i = lo; i <= hi; i += coarse)
            probe(i);
        for (int step = coarse; step > 1;) {
            step = (step + 1) / 2;
            const Frame centre = best;
            probe(std::max(lo, centre - step));
            probe(std::min(hi, centre + step));
        }
        section.compensation = std::clamp(1 - highest, 0., 1.);
        return best;
    }

    StereoFrame stretch(StereoFrame input, const PerformanceMove& move, int age, int length,
                        Frame now) noexcept HBA_NONBLOCKING {
        if (move.y == 0)
            return input;
        if (!section.next) {
            section.first = age + frames(.006 + .054 * move.x);
            section.next = section.first + hop;
            section.current = now + section.first - age;
        }
        if (age < section.next && !section.previous)
            return input;
        const auto region = history.retainedRegion();
        if (age == section.next) {
            section.previous = section.current + hop;
            const auto first = now - age + section.first;
            const auto centre = first + std::llround((age - section.first) / (1. + 6. * move.y));
            if (first < region.firstFrame)
                return input;
            section.current = aligned(section.previous, centre, first, now);
            section.next += hop;
        }
        const int offset = age + hop - section.next;
        const auto a = history.read(region, section.previous + offset - region.firstFrame);
        const auto b = history.read(region, section.current + offset - region.firstFrame);
        if (!a || !b)
            return input;
        const double w = fade(static_cast<double>(offset) / hop);
        const double gain = 1 + section.compensation * (1 / std::sqrt(w * w + (1 - w) * (1 - w)) - 1);
        return blend(input, blend(*a, *b, w, gain), fade((length - age - 1) / (.009 * rate)));
    }
};
} // namespace livecut::engine
