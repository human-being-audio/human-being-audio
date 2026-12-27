// SPDX-License-Identifier: GPL-3.0-or-later
// Held MIDI keys in the order they were pressed, for last-note priority:
// releasing the sounding key returns to the key pressed before it, not to the
// highest key still down. Fixed capacity (one slot per MIDI note), no allocation.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace hba::dsp {

class NoteStack {
  public:
    // Adds `note` (0..127) as the most recent key, moving it up if it is already held.
    // Notes outside the MIDI range are ignored.
    void push(int note) noexcept HBA_NONBLOCKING {
        if (note < 0 || note > 127)
            return;
        remove(note);
        notes_[static_cast<std::size_t>(count_++)] = static_cast<std::uint8_t>(note);
    }
    // Returns true if the note was held.
    bool remove(int note) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < count_; ++i) {
            if (notes_[static_cast<std::size_t>(i)] != note)
                continue;
            for (int j = i + 1; j < count_; ++j)
                notes_[static_cast<std::size_t>(j - 1)] = notes_[static_cast<std::size_t>(j)];
            --count_;
            return true;
        }
        return false;
    }
    void clear() noexcept HBA_NONBLOCKING { count_ = 0; }
    bool empty() const noexcept HBA_NONBLOCKING { return count_ == 0; }
    int size() const noexcept HBA_NONBLOCKING { return count_; }
    // The most recently pressed key still held, or -1.
    int top() const noexcept HBA_NONBLOCKING {
        return count_ > 0 ? static_cast<int>(notes_[static_cast<std::size_t>(count_ - 1)]) : -1;
    }

  private:
    // 128 distinct notes at most: push() removes a re-pressed note before adding it.
    std::array<std::uint8_t, 128> notes_{};
    int count_ = 0;
};

// The keys down, in the order they were pressed, for an engine that plays one note at a time from every channel. An
// MPE controller, or two tracks playing one effect, can hold one pitch on several channels: it is up once every one
// of them has let go. A channel holds a key or does not, however often it says so, so a repeated note-on that gets
// one note-off leaves nothing down.
class HeldKeys {
  public:
    // Presses `note` on `channel` (1..16), making it the most recent key. Anything outside MIDI's ranges is ignored.
    void press(int note, int channel) noexcept HBA_NONBLOCKING {
        if (!valid(note, channel))
            return;
        channels_[static_cast<std::size_t>(note)] |= bit(channel);
        order_.push(note);
    }
    // Returns true if that let the last channel's hold of a pressed key go: false changes nothing.
    bool release(int note, int channel) noexcept HBA_NONBLOCKING {
        if (!valid(note, channel) || !holds(note))
            return false;
        auto& held = channels_[static_cast<std::size_t>(note)];
        held &= ~bit(channel);
        return held == 0u && order_.remove(note);
    }
    void clear() noexcept HBA_NONBLOCKING {
        channels_ = {};
        order_.clear();
    }
    bool holds(int note) const noexcept HBA_NONBLOCKING {
        return note >= 0 && note <= 127 && channels_[static_cast<std::size_t>(note)] != 0u;
    }
    bool empty() const noexcept HBA_NONBLOCKING { return order_.empty(); }
    int size() const noexcept HBA_NONBLOCKING { return order_.size(); }
    // The most recently pressed key still held, or -1.
    int top() const noexcept HBA_NONBLOCKING { return order_.top(); }

  private:
    static bool valid(int note, int channel) noexcept HBA_NONBLOCKING {
        return note >= 0 && note <= 127 && channel >= 1 && channel <= 16;
    }
    static std::uint32_t bit(int channel) noexcept HBA_NONBLOCKING { return 1u << static_cast<unsigned>(channel); }

    NoteStack order_{};
    std::array<std::uint32_t, 128> channels_{}; // of each key: a bit for each channel holding it
};

} // namespace hba::dsp
