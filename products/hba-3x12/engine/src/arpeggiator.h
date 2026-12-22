// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "hx/telemetry.h"

#include <hba/dsp/member_notes.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hx {

// Input keys belong to the player's fingers. Generated notes borrow a finger's
// expression, but their releases must never be caught by the sustain pedal.
class Arpeggiator {
    static constexpr int audition = hba::dsp::MemberNotes::kAudition;
    struct Key {
        int note{}, member{};
        float velocity{}, pressure{};
        bool down{};
    };
    struct Entry {
        std::uint16_t key{};
        std::uint8_t pitch{};
    };
    static constexpr std::size_t capacity = 17 * 128;
    std::array<Key, capacity> keys_{};
    std::array<Entry, capacity * 4> order_{};
    std::size_t size_ = 0;
    int count_ = 0, step_ = -1, octaves_ = 1;
    int column_ = 0, beat_ = 0, velocity_ = kArpUnity;
    ArpMode mode_ = ArpMode::off;
    bool dirty_ = true, latch_ = false, restart_ = true;
    double phase_ = 0., gate_ = 0.;
    int note_ = -1, source_ = -1, member_ = 0;

    template <class Fn> void remove(Fn matches) noexcept HBA_NONBLOCKING {
        std::size_t write = 0;
        for (std::size_t i = 0; i < size_; ++i) {
            const auto& k = keys_[i];
            if (matches(k)) {
                if (k.note == source_ && k.member == member_)
                    source_ = -1;
                continue;
            }
            if (write != i)
                keys_[write] = k;
            ++write;
        }
        if (write != size_) {
            size_ = write;
            dirty_ = true;
            if (!size_)
                restart_ = true;
        }
    }

    // Stable counting sort by sounding pitch also handles wide voicings
    // whose octave copies overlap. Preserve press order at unisons.
    void arrange() noexcept HBA_NONBLOCKING {
        std::array<int, 128> offsets{};
        const bool played = mode_ == ArpMode::played;
        const auto each = [&](auto visit) noexcept HBA_NONBLOCKING {
            for (int o = 0; o < octaves_; ++o)
                for (std::size_t i = 0; i < size_; ++i) {
                    const int n = keys_[i].note + 12 * o;
                    if (n <= 127)
                        visit(i, static_cast<std::size_t>(n));
                }
        };
        if (!played) {
            each([&](std::size_t, std::size_t n) noexcept HBA_NONBLOCKING { ++offsets[n]; });
            int total = 0;
            for (auto& offset : offsets) {
                const int bucket = offset;
                offset = total;
                total += bucket;
            }
        }
        count_ = 0;
        each([&](std::size_t i, std::size_t n) noexcept HBA_NONBLOCKING {
            const int index = played ? count_ : offsets[n]++;
            order_[static_cast<std::size_t>(index)] = {static_cast<std::uint16_t>(i), static_cast<std::uint8_t>(n)};
            ++count_;
        });
        dirty_ = false;
    }
    int length() const noexcept HBA_NONBLOCKING {
        return mode_ == ArpMode::pendulum && count_ > 1 ? count_ * 2 - 2 : count_;
    }
    Entry entry(int index) const noexcept HBA_NONBLOCKING {
        if (mode_ == ArpMode::down)
            index = count_ - 1 - index;
        else if (index >= count_)
            index = length() - index;
        return order_[static_cast<std::size_t>(index)];
    }

  public:
    bool enabled() const noexcept HBA_NONBLOCKING { return mode_ != ArpMode::off; }
    void reset() noexcept HBA_NONBLOCKING {
        size_ = 0;
        count_ = 0;
        note_ = source_ = step_ = -1;
        mode_ = ArpMode::off;
        latch_ = false;
        dirty_ = restart_ = true;
    }
    void clearMidi(int member) noexcept HBA_NONBLOCKING {
        remove([&](const Key& k) noexcept HBA_NONBLOCKING {
            return k.member != audition && (!member || member == k.member);
        });
    }
    void pedalUp(const hba::dsp::MemberPedals& pedals) noexcept HBA_NONBLOCKING {
        if (!latch_)
            remove([&](const Key& k) noexcept HBA_NONBLOCKING { return !k.down && !pedals.holds(k.member); });
    }
    void press(int note, float velocity, int member, bool pedal) noexcept HBA_NONBLOCKING {
        if (latch_ && member != audition && !pedal) {
            bool anyDown = false;
            for (std::size_t i = 0; i < size_; ++i)
                anyDown |= keys_[i].down && keys_[i].member != audition;
            if (!anyDown)
                clearMidi(0);
        }
        remove([&](const Key& k) noexcept HBA_NONBLOCKING { return note == k.note && member == k.member; });
        keys_[size_++] = {note, member, velocity, 0.f, true};
        dirty_ = true;
    }
    void release(int note, int member, bool pedal) noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < size_; ++i) {
            auto& k = keys_[i];
            if (k.note == note && k.member == member)
                k.down = false;
        }
        if (member == audition || (!latch_ && !pedal))
            remove([&](const Key& k) noexcept HBA_NONBLOCKING { return k.note == note && k.member == member; });
    }
    void pressure(int note, float value, int member) noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < size_; ++i) {
            auto& k = keys_[i];
            if ((note < 0 || k.note == note) && k.member != audition && (!member || k.member == member))
                k.pressure = value;
        }
    }
    void configure(const Params& p, const hba::dsp::MemberPedals& pedals) noexcept HBA_NONBLOCKING {
        const auto next = static_cast<ArpMode>(p.choice(ParamId::arpMode));
        const int span = p.choice(ParamId::arpOctaves) + 1;
        if (next != mode_ || octaves_ != span) {
            mode_ = next;
            octaves_ = span;
            restart_ = dirty_ = true;
        }
        const bool latch = enabled() && p.on(ParamId::arpLatch);
        if (latch_ && !latch)
            remove([&](const Key& k) noexcept HBA_NONBLOCKING { return !k.down && !pedals.holds(k.member); });
        latch_ = latch;
    }
    void restart() noexcept HBA_NONBLOCKING { restart_ = true; }
    // The host has moved on by this much of a step more than its tempo said it would (less when negative).
    void follow(double steps) noexcept HBA_NONBLOCKING { phase_ += steps; }
    template <class Fn> void playDirect(Fn play) noexcept HBA_NONBLOCKING {
        note_ = source_ = step_ = -1;
        for (std::size_t i = 0; i < size_; ++i) {
            auto& k = keys_[i];
            if (k.down)
                play(k.note, k.member, k.velocity, k.pressure, k.note);
        }
    }

    // The phase remainder stays in musical units across tempo changes. Split
    // the engine control block at a gate or step, never at a rounded period.
    template <class Off, class On> bool trigger(const Params& p, Off off, On on) noexcept HBA_NONBLOCKING {
        if (dirty_)
            arrange();
        if (note_ >= 0 && (source_ < 0 || restart_ || phase_ >= gate_ - 1.e-10)) {
            off(note_, member_);
            note_ = source_ = -1;
        }
        if (count_ == 0) {
            step_ = -1;
            return false;
        }
        if (restart_) {
            phase_ = 0.;
            step_ = column_ = beat_ = 0;
            restart_ = false;
        } else if (phase_ >= 1. - 1.e-10) {
            phase_ = std::max(0., phase_ - 1.);
            step_ = (step_ + 1) % length();
            column_ = (column_ + 1) % ArpReport::columns;
            beat_ = (beat_ + 1) % (1 + p.choice(ParamId::arpLength));
        } else {
            step_ %= length();
            return false;
        }
        // A rest uses a pitch. Neither a live edit nor a wrap of the pitch order resets the rhythm.
        velocity_ = p.choice(arpStep(beat_));
        if (!velocity_)
            return false;
        const auto e = entry(step_);
        const auto& key = keys_[e.key];
        source_ = key.note;
        member_ = key.member;
        note_ = e.pitch;
        const float scale = static_cast<float>(velocity_) / kArpUnity;
        on(note_, member_, std::min(1.f, key.velocity * scale), key.pressure, source_);
        return true;
    }
    int advance(int frames, double increment, bool attack, double gate) noexcept HBA_NONBLOCKING {
        if (step_ < 0)
            return frames;
        if (attack)
            gate_ = std::clamp(gate, .1, 1.);
        const double end = note_ >= 0 ? gate_ : 1.;
        const double remaining = (end - phase_ - 1.e-10) / increment;
        if (remaining < frames)
            frames = std::max(1, static_cast<int>(std::ceil(remaining)));
        phase_ += frames * increment;
        return frames;
    }
    void report(ArpReport& out) const noexcept HBA_NONBLOCKING {
        if (!enabled() || !count_) {
            out.length = 0;
            out.note = -1;
            return;
        }
        out.length = length();
        out.step = step_;
        out.column = column_;
        out.beat = beat_;
        out.velocity = velocity_;
        out.note = note_;
        out.phase = static_cast<float>(std::clamp(phase_, 0., 1.));
        out.gate = static_cast<float>(gate_);
        const int first = (step_ + length() - column_ % length()) % length();
        for (int i = 0; i < ArpReport::columns; ++i)
            out.pitches[static_cast<std::size_t>(i)] = entry((first + i) % length()).pitch;
    }
};

} // namespace hx
