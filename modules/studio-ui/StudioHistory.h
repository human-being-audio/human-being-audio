// SPDX-License-Identifier: GPL-3.0-or-later
// Shared studio Undo/Redo + A/B compare state manager for Visage plugin models.
// Header-only, dependency-free C++20.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

namespace hba::studio {

// Coalescing window used by History::pushCoalesced when the caller passes none.
inline constexpr std::int64_t kCoalesceWindowMs = 450;

// Undo-coalescing tags. A tag names "the same continuous edit": consecutive pushCoalesced calls with
// one non-zero tag inside the window collapse into a single undo step. Products hand-pick small tags
// for curve/lane/divider gestures (0x1000 + lane, 0x2000, 100 + lane, 200..203, 301, 310 + lane), so
// parameter tags live in their own namespace above 2^32 and never collide with those.
inline constexpr std::uint64_t kParameterTagBase = std::uint64_t{0x5041'5241} << 32; // "PARA"

// Tag for one host parameter, from its enum id (any enum or integer) ...
template <typename Id>
    requires std::is_enum_v<Id> || std::is_integral_v<Id>
constexpr std::uint64_t parameterTag(Id id) noexcept {
    std::uint64_t raw = 0;
    if constexpr (std::is_enum_v<Id>)
        raw = static_cast<std::uint64_t>(static_cast<std::underlying_type_t<Id>>(id));
    else
        raw = static_cast<std::uint64_t>(id);
    return kParameterTagBase | (raw & 0xffff'ffffu);
}

// ... or from its string key (FNV-1a), for products that address parameters by name.
constexpr std::uint64_t parameterTag(std::string_view key) noexcept {
    std::uint32_t hash = 2166136261u;
    for (const char c : key) {
        hash ^= static_cast<std::uint8_t>(c);
        hash *= 16777619u;
    }
    return kParameterTagBase | hash;
}

// Undo/redo history with A/B compare. Each A/B slot keeps its own undo and redo stacks: toggleAB()
// parks the active slot's snapshot and history and brings back the other slot's, so Undo after a
// switch only ever walks back through edits made in the slot that is now active.
//
// Coalescing contract (see parameterTag): a model's discrete nudges (mouse-wheel notches, arrow
// keys) call pushCoalesced(snapshot, parameterTag(id), nowMs) so a burst on one control is one
// step, while deliberate gestures (drag begin, click, menu pick) call push(), which always starts
// a new step and breaks any pending coalescing run. A burst ends after `windowMs` of quiet.
//
// Not thread-safe: the processor owns it so history outlives the editor, but all calls must come from
// one thread.
template <typename Snapshot, std::size_t kMaxDepth = 64> class History {
    static_assert(kMaxDepth > 0, "History kMaxDepth must be positive");

  public:
    void push(const Snapshot& beforeChange) {
        lastCoalesceTag_ = 0;
        auto& h = active();
        h.redo.clear();
        if (!h.undo.empty() && h.undo.back() == beforeChange)
            return;
        pushCapped(h.undo, beforeChange);
    }

    // Closes an edit that ended where it began (a click on a control that moved nothing, a depth
    // dragged back to zero): the step its begin recorded goes, so Undo never does nothing.
    void dropIfUnchanged(const Snapshot& current) {
        auto& h = active();
        if (!h.undo.empty() && h.undo.back() == current)
            h.undo.pop_back();
    }

    // Coalesces rapid continuous edits (e.g. curve point drags, note drags, divider drags, wheel
    // bursts on one knob) sharing the same non-zero `tag` within `windowMs` of the previous call into
    // a single undo entry, so one Undo reverts the whole gesture rather than a single step. A clock
    // that runs backwards never coalesces.
    void pushCoalesced(const Snapshot& beforeChange, std::uint64_t tag, std::int64_t nowMs,
                       std::int64_t windowMs = kCoalesceWindowMs) {
        if (tag != 0 && tag == lastCoalesceTag_ && nowMs >= lastCoalesceMs_ && (nowMs - lastCoalesceMs_) <= windowMs) {
            lastCoalesceMs_ = nowMs;
            return;
        }
        push(beforeChange);
        lastCoalesceTag_ = tag;
        lastCoalesceMs_ = nowMs;
    }

    // Ends any pending coalescing run without recording anything, so the next pushCoalesced starts a
    // new undo step even with the same tag inside the window.
    void breakCoalescing() noexcept { lastCoalesceTag_ = 0; }

    std::optional<Snapshot> undo(const Snapshot& current) {
        lastCoalesceTag_ = 0;
        auto& h = active();
        if (h.undo.empty())
            return std::nullopt;
        Snapshot target = std::move(h.undo.back());
        h.undo.pop_back();
        pushCapped(h.redo, current);
        return target;
    }

    std::optional<Snapshot> redo(const Snapshot& current) {
        lastCoalesceTag_ = 0;
        auto& h = active();
        if (h.redo.empty())
            return std::nullopt;
        Snapshot target = std::move(h.redo.back());
        h.redo.pop_back();
        pushCapped(h.undo, current);
        return target;
    }

    // Swaps between A and B, returning the snapshot to apply. The first switch into B initialises B
    // from A (so the user starts tweaking from their current sound) with an empty B history.
    Snapshot toggleAB(const Snapshot& current) {
        lastCoalesceTag_ = 0;
        const std::size_t from = activeSlot_;
        const std::size_t to = 1u - from;
        slots_[from].snapshot = current;
        if (!slots_[to].snapshot.has_value())
            slots_[to].snapshot = current;
        activeSlot_ = to;
        return *slots_[to].snapshot;
    }

    // Copies the active slot over the other one. The overwrite is recorded in the OTHER slot's own
    // history (its previous snapshot goes on its undo stack and its redo stack is cleared), so after
    // switching to it, Undo restores what it held before the copy. The active slot's history is
    // untouched. Copying into a slot that was never visited just initialises it.
    void copyActiveToOther(const Snapshot& current) {
        lastCoalesceTag_ = 0;
        auto& self = slots_[activeSlot_];
        auto& other = slots_[1u - activeSlot_];
        self.snapshot = current;
        if (other.snapshot.has_value() && !(*other.snapshot == current)) {
            other.redo.clear();
            if (other.undo.empty() || !(other.undo.back() == *other.snapshot))
                pushCapped(other.undo, *other.snapshot);
        }
        other.snapshot = current;
    }

    bool canUndo() const noexcept { return !slots_[activeSlot_].undo.empty(); }
    bool canRedo() const noexcept { return !slots_[activeSlot_].redo.empty(); }
    bool isSlotB() const noexcept { return activeSlot_ == 1u; }

    // Drops the undo/redo stacks of both slots (e.g. after loading a session). A/B snapshots stay.
    void clearHistory() noexcept {
        lastCoalesceTag_ = 0;
        for (auto& slot : slots_) {
            slot.undo.clear();
            slot.redo.clear();
        }
    }

  private:
    struct Slot {
        std::deque<Snapshot> undo;
        std::deque<Snapshot> redo;
        std::optional<Snapshot> snapshot; // the slot's sound while the other slot is active
    };

    Slot& active() noexcept { return slots_[activeSlot_]; }

    static void pushCapped(std::deque<Snapshot>& stack, const Snapshot& value) {
        if (stack.size() >= kMaxDepth)
            stack.pop_front();
        stack.push_back(value);
    }

    std::array<Slot, 2> slots_{};
    std::uint64_t lastCoalesceTag_ = 0;
    std::int64_t lastCoalesceMs_ = 0;
    std::size_t activeSlot_ = 0;
};

} // namespace hba::studio
