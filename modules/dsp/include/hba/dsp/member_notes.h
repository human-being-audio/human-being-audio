// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/note_stack.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hba::dsp {

// A master pedal and an individual member's pedal can overlap. Lifting either releases
// only the notes no longer held by the other. Slot zero is the master, not an audition.
class MemberPedals {
  public:
    bool holds(int channel) const noexcept HBA_NONBLOCKING {
        return channel > 0 && channel <= 16 && (down_[0] || down_[static_cast<std::size_t>(channel)]);
    }

    // Update the state and return true only on a down-to-up transition.
    bool set(bool down, int member = 0) noexcept HBA_NONBLOCKING {
        if (member < 0 || member > 16)
            return false;
        auto& pedal = down_[static_cast<std::size_t>(member)];
        const bool up = pedal && !down;
        pedal = down;
        return up;
    }

  private:
    std::array<bool, 17> down_{};
};

// A resonator must keep following the same finger when two notes cross. Each
// lower-zone member owns a stable slot. Its pedal holds the last sounding shape
// while the channel can already be preparing the next strike.
class ExpressiveChord {
  public:
    struct Finger {
        int channel = 0, note = -1;
        float velocity = 0, bend = 0, pressure = 0, slide = 0, lift = 0;
        bool active = false, down = false;
        std::uint64_t strike = 0;
    };

    const auto& fingers() const noexcept HBA_NONBLOCKING { return fingers_; }
    bool active() const noexcept HBA_NONBLOCKING {
        for (const auto& f : fingers_)
            if (f.active)
                return true;
        return false;
    }
    void clear() noexcept HBA_NONBLOCKING {
        fingers_ = {};
        channels_ = {};
        pedals_ = {};
    }
    void noteOn(int channel, int note, float velocity) noexcept HBA_NONBLOCKING {
        if (!member(channel) || note < 0 || note > 127)
            return;
        const auto& c = channels_[index(channel)];
        fingers_[index(channel)] = {channel, note, unit(velocity), c.bend, c.pressure, c.slide, 0, true, true, ++age_};
    }
    void noteOff(int channel, int note, float lift = 0) noexcept HBA_NONBLOCKING {
        if (!member(channel))
            return;
        auto& f = fingers_[index(channel)];
        if (!f.down || f.note != note)
            return;
        f.down = false;
        f.active = pedals_.holds(channel);
        f.lift = unit(lift);
    }
    void bend(int channel, float semitones) noexcept HBA_NONBLOCKING {
        if (!member(channel))
            return;
        auto& f = fingers_[index(channel)];
        auto& x = channels_[index(channel)].bend;
        x = std::isfinite(semitones) ? std::clamp(semitones, -48.f, 48.f) : 0.f;
        if (f.down)
            f.bend = x;
    }
    void pressure(int channel, float value, int note = -1) noexcept HBA_NONBLOCKING {
        if (!member(channel))
            return;
        auto& f = fingers_[index(channel)];
        if (note < 0)
            channels_[index(channel)].pressure = unit(value);
        if (f.down && (note < 0 || f.note == note))
            f.pressure = unit(value);
    }
    void slide(int channel, float bipolar) noexcept HBA_NONBLOCKING {
        if (!member(channel))
            return;
        auto& f = fingers_[index(channel)];
        auto& x = channels_[index(channel)].slide;
        x = std::isfinite(bipolar) ? std::clamp(bipolar, -1.f, 1.f) : 0.f;
        if (f.down)
            f.slide = x;
    }
    void sustain(int channel, bool down) noexcept HBA_NONBLOCKING {
        if (channel != 1 && !member(channel))
            return;
        if (pedals_.set(down, channel == 1 ? 0 : channel))
            for (auto& f : fingers_)
                if (!f.down && !pedals_.holds(f.channel))
                    f.active = false;
    }
    void reset(int channel) noexcept HBA_NONBLOCKING {
        sustain(channel, false);
        for (int ch = 2; ch <= 16; ++ch) {
            if (channel != 1 && channel != ch)
                continue;
            bend(ch, 0);
            pressure(ch, 0);
            slide(ch, 0);
        }
    }
    void panic(int channel) noexcept HBA_NONBLOCKING {
        if (channel == 1)
            clear();
        else if (member(channel)) {
            reset(channel);
            fingers_[index(channel)] = {};
        }
    }

  private:
    struct Channel {
        float bend = 0, pressure = 0, slide = 0;
    };
    static bool member(int ch) noexcept HBA_NONBLOCKING { return ch >= 2 && ch <= 16; }
    static std::size_t index(int ch) noexcept HBA_NONBLOCKING { return static_cast<std::size_t>(ch - 2); }
    static float unit(float v) noexcept HBA_NONBLOCKING { return std::isfinite(v) ? std::clamp(v, 0.f, 1.f) : 0.f; }
    std::array<Finger, 15> fingers_{};
    std::array<Channel, 15> channels_{};
    MemberPedals pedals_{};
    std::uint64_t age_ = 0;
};

// Key pressure follows the physical key even if a sequencer transposes the sounding voice.
class KeyPressures {
  public:
    void set(int note, float pressure, int member = 0) noexcept HBA_NONBLOCKING {
        if (note < 0 || note >= 128)
            return;
        const auto n = static_cast<std::size_t>(note);
        if (!member) {
            for (auto& row : values_)
                row[n] = pressure;
        } else if (member > 0 && member <= 16) {
            values_[static_cast<std::size_t>(member)][n] = pressure;
        }
    }

    float get(int note, int member) const noexcept HBA_NONBLOCKING {
        return note >= 0 && note < 128 && member >= 0 && member <= 16
                   ? values_[static_cast<std::size_t>(member)][static_cast<std::size_t>(note)]
                   : 0.f;
    }

    void clear(int member = 0) noexcept HBA_NONBLOCKING {
        if (!member)
            values_ = {};
        else if (member > 0 && member <= 16)
            values_[static_cast<std::size_t>(member)] = {};
    }

  private:
    std::array<std::array<float, 128>, 17> values_{};
};

// Mono/legato last-note priority over all 16 MIDI members. A note number alone is not
// enough to return to the previous finger's bend, velocity, slide and pressure.
class MemberNotes {
  public:
    // Owner 0 is reserved for a local audition so external note-offs and CC123 cannot release it.
    static constexpr int kAudition = 0;

    struct Held {
        int note = -1;
        int channel = 0;
        float velocity = 0;
        float pressure = 0;
    };

    void push(int note, int channel, float velocity) noexcept HBA_NONBLOCKING {
        if (!valid(note, channel))
            return;
        auto& ch = channels_[static_cast<std::size_t>(channel)];
        ch.order.push(note);
        ch.notes[static_cast<std::size_t>(note)] = {++age_, velocity, 0};
    }

    bool release(int note, int channel) noexcept HBA_NONBLOCKING {
        return valid(note, channel) && channels_[static_cast<std::size_t>(channel)].order.remove(note);
    }

    void setPressure(int note, float pressure, int member = 0) noexcept HBA_NONBLOCKING {
        if (note < 0 || note >= 128)
            return;
        forMidi(member, [&](Channel& ch) noexcept HBA_NONBLOCKING {
            ch.notes[static_cast<std::size_t>(note)].pressure = pressure;
        });
    }

    void clearPressures(int member = 0) noexcept HBA_NONBLOCKING {
        forMidi(member, [](Channel& ch) noexcept HBA_NONBLOCKING {
            for (auto& key : ch.notes)
                key.pressure = 0;
        });
    }

    Held top() const noexcept HBA_NONBLOCKING {
        Held result{};
        std::uint64_t latest = 0;
        for (std::size_t i = 0; i < channels_.size(); ++i) {
            const auto& ch = channels_[i];
            const int note = ch.order.top();
            if (note < 0)
                continue;
            const auto& key = ch.notes[static_cast<std::size_t>(note)];
            if (key.age > latest) {
                latest = key.age;
                result = {note, static_cast<int>(i), key.velocity, key.pressure};
            }
        }
        return result;
    }

    void clearMidi(int member = 0) noexcept HBA_NONBLOCKING {
        forMidi(member, [](Channel& ch) noexcept HBA_NONBLOCKING { ch.order.clear(); });
    }

    void clear() noexcept HBA_NONBLOCKING {
        age_ = 0;
        for (auto& ch : channels_)
            ch.order.clear();
    }

  private:
    static bool valid(int note, int channel) noexcept HBA_NONBLOCKING {
        return note >= 0 && note <= 127 && channel >= kAudition && channel <= 16;
    }
    struct Key {
        std::uint64_t age = 0;
        float velocity = 0;
        float pressure = 0;
    };
    struct Channel {
        NoteStack order{};
        std::array<Key, 128> notes{};
    };
    // A command without a member applies to all MIDI channels and leaves the audition alone.
    template <class Fn> void forMidi(int member, Fn fn) noexcept HBA_NONBLOCKING {
        if (member == 0) {
            for (std::size_t i = 1; i < channels_.size(); ++i)
                fn(channels_[i]);
        } else if (member >= 1 && member <= 16) {
            fn(channels_[static_cast<std::size_t>(member)]);
        }
    }
    std::array<Channel, 17> channels_{};
    std::uint64_t age_ = 0;
};

} // namespace hba::dsp
