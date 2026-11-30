// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "hba/dsp/nonblocking.h"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>
#include <vector>

namespace livecut::engine {

// A value held from an input frame until it next changes, read back on a
// render clock that trails the input clock by up to delayFrames
// (DelayTimeline's companion for large, rarely changing payloads such as
// settings). Only changes are stored: recording the newest value again costs
// nothing, so the ring is sized for the changes pending in the delay rather
// than for every callback.
//
// Stored changes are at least spacingFrames apart. A change recorded sooner
// after the newest stored one overwrites it instead: it lands early, by less
// than spacingFrames, and the latest value is never lost. So delay/spacing + 2
// slots always suffice and recording never fails for capacity; changes that
// are spacingFrames or more apart are exact. coalesced() counts merged
// changes. valueAt() returns copies valid after retirement, reset or ring reuse.
// Single audio thread only.
template <typename Value>
    requires std::is_trivially_copyable_v<Value> && std::equality_comparable<Value>
class ValueTimeline {
  public:
    ValueTimeline() = default;
    ValueTimeline(const ValueTimeline&) = delete;
    ValueTimeline& operator=(const ValueTimeline&) = delete;
    ValueTimeline(ValueTimeline&&) = delete;
    ValueTimeline& operator=(ValueTimeline&&) = delete;

    // Only allocating operation. Invalid sizes and allocation failures leave
    // the old ring intact.
    bool prepare(std::int64_t delayFrames, std::int64_t spacingFrames) {
        if (delayFrames < 0 || spacingFrames < 1)
            return false;
        std::vector<Change> fresh(static_cast<std::size_t>(delayFrames / spacingFrames) + 2);
        changes.swap(fresh);
        spacing = spacingFrames;
        reset();
        return true;
    }

    void reset() noexcept HBA_NONBLOCKING {
        head = size = 0;
        merged = 0;
        latest = -1;
    }

    // frame must not precede an earlier record. A value equal to the newest is
    // already in effect and is not stored again. The owner must retire frames
    // the render clock has passed, or the ring fills and changes merge further.
    bool record(std::int64_t frame, const Value& value) noexcept HBA_NONBLOCKING {
        if (changes.empty() || frame < 0 || frame < latest)
            return false;
        latest = frame;
        if (size > 0 && at(size - 1).value == value)
            return true;
        if (size > 0 && at(size - 1).frame == frame)
            at(size - 1).value = value; // a second value for the same frame replaces the first
        else if (size > 0 && (frame - at(size - 1).frame < spacing || size == changes.size())) {
            at(size - 1).value = value; // merged into the newest stored change, a little early
            ++merged;
        } else
            at(size++) = Change{frame, value};
        return true;
    }

    // The value in effect at frame, or nothing before the oldest retained change.
    std::optional<Value> valueAt(std::int64_t frame) const noexcept HBA_NONBLOCKING {
        std::size_t low = 0, high = size;
        while (low < high) {
            const auto middle = low + (high - low) / 2;
            if (at(middle).frame <= frame)
                low = middle + 1;
            else
                high = middle;
        }
        if (low == 0)
            return std::nullopt;
        return at(low - 1).value;
    }

    // Drops changes superseded at or before cursor, keeping the one in effect there.
    void retireBefore(std::int64_t cursor) noexcept HBA_NONBLOCKING {
        while (size > 1 && at(1).frame <= cursor) {
            head = (head + 1) % changes.size();
            --size;
        }
    }

    std::size_t changeCount() const noexcept HBA_NONBLOCKING { return size; }
    std::size_t capacity() const noexcept HBA_NONBLOCKING { return changes.size(); }
    std::uint64_t coalesced() const noexcept HBA_NONBLOCKING { return merged; }
    std::size_t allocatedBytes() const noexcept HBA_NONBLOCKING { return changes.capacity() * sizeof(Change); }

  private:
    struct Change {
        std::int64_t frame = 0;
        Value value{};
    };
    Change& at(std::size_t index) noexcept HBA_NONBLOCKING { return changes[(head + index) % changes.size()]; }
    const Change& at(std::size_t index) const noexcept HBA_NONBLOCKING {
        return changes[(head + index) % changes.size()];
    }
    std::vector<Change> changes;
    std::size_t head = 0, size = 0;
    std::uint64_t merged = 0;
    std::int64_t latest = -1, spacing = 1;
};

} // namespace livecut::engine
