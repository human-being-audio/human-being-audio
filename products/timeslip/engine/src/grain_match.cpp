// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/engine.h"

#include <algorithm>
#include <cmath>

namespace tl {
double Engine::localPeriod(const RingBuffer& ring, const RingBuffer* stereo, int anchor, int first, int last,
                           double& worst) const noexcept HBA_NONBLOCKING {
    // Keep the comparison a cycle and a half long. A fixed window can mistake
    // the changing level of two close bass notes for a change in their pitch.
    const auto mismatch = [&](int period) noexcept HBA_NONBLOCKING {
        double error = 0.0, energy = 0.0;
        const auto measure = [&](const RingBuffer& channel) noexcept HBA_NONBLOCKING {
            for (int k = 0; k < 24; ++k) {
                // Stagger taps so an upper partial cannot hide between them.
                const int at = anchor + (k * 4 + k % 3) * period / 64;
                const double a = channel.atOffset(at), b = channel.atOffset(at + period);
                error += (a - b) * (a - b);
                energy += a * a + b * b;
            }
        };
        measure(ring);
        if (stereo)
            measure(*stereo);
        return energy < 1.0e-10 ? 1.0 : error / energy;
    };
    const int step = std::max(1, static_cast<int>(sampleRate_ / 12000.0));
    double best = 0.12;
    int match = 0;
    const auto consider = [&](int period) noexcept HBA_NONBLOCKING {
        const double value = mismatch(period);
        if (value < best) {
            best = value;
            match = period;
        }
    };
    for (int n = first; n <= last && best >= 0.002; n += step)
        consider(n);
    if (!match)
        return 0.0;
    const int coarse = match;
    for (int n = coarse - step; n <= coarse + step; ++n)
        consider(n);
    if (match < first || match > last)
        return 0.0;

    // Require a local minimum. A slow wave near its peak also matches
    // small offsets, but its best match is at zero.
    const double a = mismatch(match - 1), b = mismatch(match + 1);
    if (a <= best || b <= best)
        return 0.0;
    const double curvature = std::max(1.0e-12, a + b - 2.0 * best);
    const double fine = 0.5 * (a - b) / curvature;
    worst = std::max(worst, best - 0.5 * curvature * fine * fine);
    return worst < 0.015 ? match + fine : 0.0;
}

bool Engine::movingPeriod(const RingBuffer& ring, const RingBuffer* stereo, int base,
                          int stride) const noexcept HBA_NONBLOCKING {
    // A whole vibrato can repeat more exactly than the note. Compare individual
    // cycles across the same tape span as the long match, staying near the first
    // cycle so multiples of a high note cannot masquerade as pitch changes.
    double worst = 0.0;
    const int limit = std::min(64 * stride, static_cast<int>(0.020 * sampleRate_));
    const double now = localPeriod(ring, stereo, base, static_cast<int>(0.0008 * sampleRate_), limit, worst);
    if (now <= 0.0)
        return false;
    const int first = static_cast<int>(0.9 * now);
    const int last = static_cast<int>(1.1 * now) + std::max(1, static_cast<int>(sampleRate_ / 8500.0));
    double low = now, high = now;
    constexpr std::array<double, 4> ages{0.023, 0.053, 0.086, 0.119};
    for (double age : ages) {
        const double earlier =
            localPeriod(ring, stereo, base + static_cast<int>(age * sampleRate_), first, last, worst);
        if (earlier <= 0.0)
            return false;
        low = std::min(low, earlier);
        high = std::max(high, earlier);
    }
    // A quiet second note also nudges each apparent cycle. Trust a bend only
    // when the change in period stands out above the waveform mismatch.
    const double spread = (high - low) / now;
    return spread > 0.007 && spread < 0.096 && spread * spread > 0.80 * worst;
}

int Engine::periodMatch(const RingBuffer& ring, const RingBuffer* stereo, double desired, double reference,
                        double headroom, int local, int stride, GrainLock& lock) const noexcept HBA_NONBLOCKING {
    const int base = static_cast<int>(std::ceil(desired));
    const int ref = static_cast<int>(reference);
    const int limit = maxDelaySamples_ - 8;
    // A low interval can take hundreds of milliseconds to repeat. Scan just one
    // slice per search, keeping the best verified match between grain launches.
    constexpr int slices = 5;
    const int slice = static_cast<int>(0.103 * sampleRate_);
    const int margin = slice / 2 + matchTaps_.back() + 3;
    const int width = std::min(slices * slice, ring.mask - margin - base);
    if (width < slice || ref > ring.mask - margin)
        return -1;

    // Irregular spacing avoids measuring the same phase repeatedly. The first half
    // screens candidates. All sixteen positions must agree before using a long match.
    const auto cost = [&](int anchor, int other, std::size_t count) noexcept HBA_NONBLOCKING {
        double error = 0.0, energy = 0.0;
        const auto inspect = [&](const RingBuffer& channel) noexcept HBA_NONBLOCKING {
            for (std::size_t k = 0; k < count; ++k) {
                const double a = channel.atOffset(anchor + matchTaps_[k]);
                const double b = channel.atOffset(other + matchTaps_[k]);
                error += (a - b) * (a - b);
                energy += a * a + b * b;
            }
        };
        inspect(ring);
        if (stereo)
            inspect(*stereo);
        return energy < 1.e-10 ? 1.0 : error / energy;
    };
    const bool sameAudio = std::abs(local - ref) < 2 && std::abs(ref - base) > 0.004 * sampleRate_;
    if (!sameAudio && cost(ref, local, matchTaps_.size()) <= 0.00003)
        return -1;

    // Check the waveform again half a slice earlier before borrowing older audio.
    // One coincident cycle is not enough to reach back into a previous chord.
    const auto mismatch = [&](int period) noexcept HBA_NONBLOCKING {
        const double now = cost(base, base + period, matchTaps_.size());
        if (period <= slice)
            return now;
        if (now > 0.048 || hits_.contains(base, base + period))
            return 1.0;
        const int earlier = base + slice / 2;
        return 0.5 * (now + cost(earlier, earlier + period, matchTaps_.size()));
    };
    const double prior = lock.period && lock.period <= width ? mismatch(lock.period) : 1.0;
    // Hold a verified period through a beat minimum. A new candidate needs a
    // closer match than the one already playing.
    constexpr double acquire = 0.012, release = 0.026;
    if (prior > release)
        lock.period = 0;
    if (hits_.frame() >= lock.searchAfter && (!lock.period || prior > 0.00001)) {
        struct Candidate {
            int period = 0;
            double error = 1.0;
        };
        std::array<Candidate, 6> candidates{};
        const int hop = std::max(1, static_cast<int>(sampleRate_ / 8500.0));
        const int start = lock.slice * slice;
        const int end = std::min(width, start + slice);
        lock.slice = end >= width ? 0 : lock.slice + 1;
        for (int offset = std::max(start, static_cast<int>(0.001 * sampleRate_)); offset <= end; offset += hop) {
            const double error = cost(base, base + offset, matchTaps_.size() / 2);
            if (error >= 0.08 || error >= candidates.back().error)
                continue;
            std::size_t j = candidates.size() - 1;
            while (j > 0 && error < candidates[j - 1].error) {
                candidates[j] = candidates[j - 1];
                --j;
            }
            candidates[j] = {offset, error};
        }

        // The same small phase error accumulates faster over shorter repeats.
        const auto drift = [&](int period, double error) noexcept HBA_NONBLOCKING {
            return error / std::max(1.0, period / (0.020 * sampleRate_));
        };
        double least = lock.period ? drift(lock.period, prior) : 1.0;
        const int radius = (hop + 1) / 2;
        for (const auto& guess : candidates) {
            if (!guess.period)
                break;
            const int last = std::min(width, guess.period + radius);
            for (int offset = std::max(1, guess.period - radius); offset <= last; ++offset) {
                const double error = mismatch(offset);
                const double score = drift(offset, error);
                if (score < least && error < acquire) {
                    lock.period = offset;
                    least = score;
                }
            }
        }
        if (lock.period && movingPeriod(ring, stereo, base, stride)) {
            lock.period = 0;
            lock.searchAfter = hits_.frame() + static_cast<std::uint64_t>(0.190 * sampleRate_);
            return -1;
        }
        lock.searchAfter = hits_.frame() + static_cast<std::uint64_t>((lock.period ? 0.016 : 0.007) * sampleRate_);
    }
    if (!lock.period)
        return -1;

    // An interval found on the new tape says nothing about the outgoing grain
    // after a jump. Check that pair too, at the nearest playable whole period.
    const int cycles = static_cast<int>(std::round((desired - reference) / lock.period));
    int target = ref + lock.period * cycles;
    const int first = std::max(base - width, static_cast<int>(std::ceil(headroom)));
    const int last = std::min(base + width, limit);
    // Leave room for the fractional correction. Clipping the same negative fraction
    // on every hop produces a sustained tuning error.
    if (target < first + 2 && target + lock.period <= last)
        target += lock.period;
    if (target < first || target > last)
        return -1;
    double least = 0.03;
    int found = -1;
    for (int candidate = std::max(first, target - 2); candidate <= std::min(last, target + 2); ++candidate) {
        const double error = cost(ref, candidate, matchTaps_.size());
        if (error < least) {
            found = candidate;
            least = error;
        }
    }
    if (found >= 0 && std::abs(found - base) > slice &&
        hits_.contains(std::min(base, found), std::max(base, found) + 0.01 * sampleRate_))
        return -1;
    return found;
}

double Engine::alignGrain(const RingBuffer& ring, const RingBuffer* stereo, double desired, double reference,
                          double headroom, double length, GrainLock* lock) const noexcept HBA_NONBLOCKING {
    const bool treble = lock == nullptr;
    if (desired == reference)
        return desired;
    constexpr int span = 24;
    const int base = static_cast<int>(std::ceil(desired));
    const int ref = static_cast<int>(reference);
    int stride = 1;
    if (!treble) {
        // A bass cycle is longer than the usual match window. Spread the same number
        // of comparisons over more of it when adjacent samples change slowly.
        double power = 0.0, change = 0.0;
        const auto inspect = [&](const RingBuffer& channel) noexcept HBA_NONBLOCKING {
            const int spacing =
                std::min(static_cast<int>(std::ceil(0.00036 * sampleRate_)), (ring.mask - ref - 2) / span);
            for (int k = 0; k < span; ++k) {
                const int at = ref + spacing * k;
                const double x = channel.atOffset(at);
                const double y = channel.atOffset(at + 1);
                power += x * x + y * y;
                change += 2.0 * (x - y) * (x - y);
            }
        };
        inspect(ring);
        if (stereo)
            inspect(*stereo);
        if (power < 1.0e-12)
            return desired;
        stride = static_cast<int>(
            std::clamp(0.42 * std::sqrt(power / (change + 1.0e-16)), 1.0, std::ceil(sampleRate_ * 0.00125)));
    }
    // Shrinking playback windows at the live edge must not shorten the search for a bass cycle.
    const int reach = std::min(static_cast<int>(0.5 * std::max(length, 0.088 * sampleRate_)), 192 + (stride - 1) * 36);
    const int range = treble ? 16 : std::max(1, reach);
    const int first = -std::min(range, static_cast<int>(base - headroom));
    const int last = std::min(range, maxDelaySamples_ - 8 - static_cast<int>(std::ceil(desired)));
    stride = std::min(stride, (ring.mask - std::max(ref, base + last) - 3) / span);
    // Normalise joint correlation so a nearby loud hit cannot win solely on level.
    // Look backwards from both anchors, even when matching right at the leading edge.
    const auto correlation = [&](int off) noexcept HBA_NONBLOCKING {
        double dot = 0.0, energy = 0.0;
        const auto accumulate = [&](const RingBuffer& channel) noexcept HBA_NONBLOCKING {
            for (int k = 1; k <= span; ++k) {
                const auto value = [&](int offset) noexcept HBA_NONBLOCKING {
                    const double x = channel.atOffset(offset);
                    return treble ? x - 2.0 * channel.atOffset(offset + 1) + channel.atOffset(offset + 2) : x;
                };
                const double a = value(ref + k * stride);
                const double b = value(base + off + k * stride);
                dot += a * b;
                energy += a * a + b * b;
            }
        };
        accumulate(ring);
        if (stereo)
            accumulate(*stereo);
        return 2.0 * dot / (energy + 1.0e-12);
    };
    double bestScore = 0.0;
    int best = 0;
    const auto tryOffset = [&](int off) noexcept HBA_NONBLOCKING {
        const double similarity = correlation(off);
        const double penalty = std::min(0.01, std::max(0.0, 1.0 - similarity));
        const double score = similarity - penalty * std::abs(off) / range;
        if (score > bestScore) {
            bestScore = score;
            best = off;
        }
    };
    const int step = std::max(4, stride);
    if (treble) {
        for (int off = first; off <= last; ++off)
            tryOffset(off);
        return desired + best;
    }
    // Refine an interior match before testing the bounds. At the live edge a peak
    // just beyond the tape can otherwise beat the coarse sample next to a full match.
    for (int off = first + step; off <= last - step; off += step)
        tryOffset(off);
    for (int width = step;;) {
        const int centre = best;
        const int spacing = std::max(1, width / 6);
        for (int off = std::max(first, centre - width); off <= std::min(last, centre + width); off += spacing)
            tryOffset(off);
        if (spacing == 1)
            break;
        width = spacing;
    }
    tryOffset(0);
    tryOffset(first);
    tryOffset(last);
    const int repeat = periodMatch(ring, stereo, desired, reference, headroom, base + best, stride, *lock);
    if (repeat >= 0)
        best = repeat - base;
    else if (bestScore < 0.35)
        return desired;
    // Fit the time offset from the difference of the waves and their summed
    // slopes. The half-angle correction keeps a high note in phase across hops.
    double diff = 0.0, slope = 0.0, joint = 0.0, beside = 0.0;
    const auto measure = [&](const RingBuffer& channel) noexcept HBA_NONBLOCKING {
        for (int k = 1; k <= span; ++k) {
            const int r = ref + k * stride;
            const int j = base + best + k * stride;
            const double a = channel.atOffset(r), b = channel.atOffset(j);
            const double prev = static_cast<double>(channel.atOffset(r - 1)) + channel.atOffset(j - 1);
            const double next = static_cast<double>(channel.atOffset(r + 1)) + channel.atOffset(j + 1);
            diff += (a - b) * (next - prev);
            slope += (next - prev) * (next - prev);
            joint += (a + b) * (a + b);
            beside += (a + b) * (next + prev);
        }
    };
    measure(ring);
    if (stereo)
        measure(*stereo);
    const double cosine = beside / (2.0 * joint + 1.0e-20);
    double fine = slope > 1.0e-15 ? 4.0 * diff / slope : 0.0;
    if (cosine > -0.9999 && cosine < 0.99999)
        fine = 2.0 * std::atan(0.5 * fine * std::sqrt(1.0 - cosine * cosine)) / std::acos(cosine);
    const double position = base + best + std::clamp(fine, -0.5, 0.5) + (reference - ref);
    return std::clamp(position, headroom, static_cast<double>(maxDelaySamples_ - 8));
}

} // namespace tl
