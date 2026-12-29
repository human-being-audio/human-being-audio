// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace tl {

// Put attacks on the tape itself. A delayed, stopped or reversed head reaches them at a
// different time from the live envelope. Each cell stores the last attack up to its end.
class TapeHits {
  public:
    void prepare(int capacity, double rate) {
        shift_ = 0;
        while (static_cast<double>(1U << shift_) < 0.0005 * rate)
            ++shift_;
        const auto size = 1U << shift_;
        // Keep the cell before the oldest readable sample, including after a wrap.
        history_.resize(2 * (static_cast<std::size_t>(capacity) >> shift_));
        mask_ = size - 1;
        fall_ = std::exp(-static_cast<double>(size) / (0.049 * rate));
        floor_ = 0.001 * 48000.0 / rate;
        guard_ = static_cast<std::uint64_t>(0.024 * rate);
        clear();
    }

    void clear() noexcept HBA_NONBLOCKING {
        now_ = last_ = previous_ = next_ = 0;
        prevL_ = prevR_ = held_ = peak_ = 0.0;
    }

    void push(double l, double r) noexcept HBA_NONBLOCKING {
        // A hat over a held sub can be quieter than the sub. Compare slopes in either channel.
        const double edge = std::max(std::abs(l - prevL_), std::abs(r - prevR_));
        peak_ = std::max(peak_, edge);
        prevL_ = l;
        prevR_ = r;
        ++now_;
        if ((last_ == 0 || now_ - last_ > guard_) && edge > 2.35 * held_ + floor_)
            last_ = now_;
        if ((now_ & mask_) == 0) {
            held_ = std::max(held_ * fall_, peak_);
            if (held_ < 1.0e-12)
                held_ = 0.0;
            peak_ = 0.0;
            history_[index(now_ >> shift_)] = last_;
        }
    }

    std::uint64_t frame() const noexcept HBA_NONBLOCKING { return now_; }
    bool arriving() const noexcept HBA_NONBLOCKING { return last_ == now_ && last_ != 0; }

    bool contains(double newest, double oldest) const noexcept HBA_NONBLOCKING {
        const auto mark = atOrBefore(static_cast<double>(now_) - std::max(0.0, newest));
        return mark != 0 && static_cast<double>(now_ - mark) <= oldest;
    }

    bool crossed(double delay, double speed) const noexcept HBA_NONBLOCKING {
        const double end = static_cast<double>(now_) - delay;
        const double start = end - speed;
        if (speed > 0.0) {
            const auto mark = atOrBefore(end);
            return mark != 0 && static_cast<double>(mark) > start;
        }
        if (speed < 0.0) {
            const auto mark = atOrBefore(std::ceil(start) - 1.0);
            return mark != 0 && static_cast<double>(mark) >= end;
        }
        return false;
    }

    double approach(double delay, double speed, double duration) noexcept HBA_NONBLOCKING {
        if (!last_ || speed == 0.0 || duration <= 0.0)
            return 0.0;
        const double position = static_cast<double>(now_) - delay;
        const auto mark = speed > 0.0 ? after(position) : atOrBefore(std::ceil(position) - 1.0);
        if (!mark)
            return 0.0;
        const double remaining = (static_cast<double>(mark) - position) / speed;
        if (remaining >= duration || remaining <= 0.0)
            return 0.0;
        // A short delay may record the attack partway through its requested lead.
        // Start the rise when that happens instead of stepping straight to the peak.
        const double available = static_cast<double>(now_ - mark) + remaining;
        return 1.0 - remaining / std::min(duration, available);
    }

  private:
    std::uint64_t after(double frame) noexcept HBA_NONBLOCKING {
        if (frame >= static_cast<double>(last_))
            return 0;
        const auto before = atOrBefore(frame);
        // Until the head leaves this pair of marks, recording new ones cannot
        // change which is next. On a seek, bisect the tape's monotone timestamps.
        if (next_ != 0 && before == previous_)
            return next_;
        auto lo = static_cast<std::uint64_t>(std::max(0.0, frame)) + 1;
        auto hi = last_;
        while (lo < hi) {
            const auto mid = lo + (hi - lo) / 2;
            if (atOrBefore(static_cast<double>(mid)) == before)
                lo = mid + 1;
            else
                hi = mid;
        }
        previous_ = before;
        next_ = lo;
        return next_;
    }

    std::size_t index(std::uint64_t cell) const noexcept HBA_NONBLOCKING {
        return static_cast<std::size_t>(cell) & (history_.size() - 1);
    }

    std::uint64_t atOrBefore(double frame) const noexcept HBA_NONBLOCKING {
        if (frame < 1.0 || !last_)
            return 0;
        if (frame >= static_cast<double>(last_))
            return last_;
        const auto point = static_cast<std::uint64_t>(frame);
        const auto cell = (point + mask_) >> shift_;
        const auto recent = cell > (now_ >> shift_) ? last_ : history_[index(cell)];
        // The refractory interval is longer than a cell. Before its only mark use the preceding cell.
        if (recent <= point)
            return recent;
        return cell > 1 ? history_[index(cell - 1)] : 0;
    }

    std::vector<std::uint64_t> history_;
    std::uint64_t now_ = 0, last_ = 0, guard_ = 0, mask_ = 0;
    std::uint64_t previous_ = 0, next_ = 0;
    unsigned shift_ = 0;
    double prevL_ = 0.0, prevR_ = 0.0, held_ = 0.0, peak_ = 0.0, fall_ = 0.0, floor_ = 0.0;
};

} // namespace tl
