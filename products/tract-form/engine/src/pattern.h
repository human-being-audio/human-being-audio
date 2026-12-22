// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tf/params.h"

#include <hba/dsp/member_notes.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tf {

// Input keys retain their MPE identity through transposition. Sustain belongs
// to this pool, never to the short notes generated at the gate boundaries.
class Pattern {
    static constexpr int audition = hba::dsp::MemberNotes::kAudition;
    struct Key {
        int note{}, member{};
        float velocity{}, pressure{};
        bool down{};
        int rank() const noexcept HBA_NONBLOCKING { return note * 17 + member; }
    };
    std::array<Key, 17 * 128> keys_{};
    std::size_t size_ = 0;
    PatternMode mode_ = PatternMode::off;
    int step_ = -1, previous_ = -1;
    bool backwards_ = false, odd_ = false;
    double period_ = 1., stepIn_ = 0., releaseIn_ = 0., swing_ = 0.;
    int note_ = -1, member_ = 0, source_ = -1;

    template <class Predicate> void remove(Predicate matches) noexcept HBA_NONBLOCKING {
        std::size_t write = 0;
        for (std::size_t i = 0; i < size_; ++i) {
            auto& k = keys_[i];
            if (matches(k)) {
                if (k.note == source_ && k.member == member_)
                    source_ = -1;
                continue;
            }
            if (write != i)
                keys_[write] = k;
            ++write;
        }
        size_ = write;
        if (!size_)
            restart();
    }

    // Select the next higher or lower key relative to the last sounding one.
    // Adding or releasing a finger mid-phrase must not skip the next pitch.
    const Key& select() noexcept HBA_NONBLOCKING {
        if (mode_ == PatternMode::sequence)
            return keys_[size_ - 1];
        const Key *low = &keys_[0], *high = low, *above = nullptr, *below = nullptr;
        for (std::size_t i = 0; i < size_; ++i) {
            const auto& k = keys_[i];
            const int rank = k.rank();
            if (rank < low->rank())
                low = &k;
            if (rank > high->rank())
                high = &k;
            if (rank > previous_ && (!above || rank < above->rank()))
                above = &k;
            if (rank < previous_ && (!below || rank > below->rank()))
                below = &k;
        }
        if (mode_ == PatternMode::pendulum && (backwards_ ? !below : !above))
            backwards_ = !backwards_;
        const Key* next = backwards_ ? (below ? below : high) : (above ? above : low);
        previous_ = next->rank();
        return *next;
    }

  public:
    bool enabled() const noexcept HBA_NONBLOCKING { return mode_ != PatternMode::off; }
    int step() const noexcept HBA_NONBLOCKING { return step_; }

    void restart() noexcept HBA_NONBLOCKING { step_ = -1; }
    void reset() noexcept HBA_NONBLOCKING {
        size_ = 0;
        mode_ = PatternMode::off;
        step_ = note_ = source_ = -1;
    }
    void configure(PatternMode mode) noexcept HBA_NONBLOCKING {
        if (mode == mode_)
            return;
        mode_ = mode;
        restart();
        if (!enabled())
            note_ = source_ = -1;
    }

    void clearMidi(int member) noexcept HBA_NONBLOCKING {
        remove([&](const Key& k) noexcept HBA_NONBLOCKING {
            return k.member != audition && (!member || k.member == member);
        });
    }
    void pedalUp(const hba::dsp::MemberPedals& pedals) noexcept HBA_NONBLOCKING {
        remove([&](const Key& k) noexcept HBA_NONBLOCKING { return !k.down && !pedals.holds(k.member); });
    }
    void press(int note, float velocity, int member) noexcept HBA_NONBLOCKING {
        release(note, member, false);
        keys_[size_++] = {note, member, velocity, 0.f, true};
    }
    void release(int note, int member, bool pedal) noexcept HBA_NONBLOCKING {
        remove([&](Key& k) noexcept HBA_NONBLOCKING {
            if (k.note != note || k.member != member)
                return false;
            k.down = false;
            return member == audition || !pedal;
        });
    }
    void pressure(int note, float value, int member) noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < size_; ++i) {
            auto& k = keys_[i];
            if (k.member != audition && (member == 0 || k.member == member) && (note < 0 || k.note == note))
                k.pressure = value;
        }
    }
    template <class On> void resumeHeld(On on) const noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < size_; ++i) {
            const auto& k = keys_[i];
            if (k.down)
                on(k.note, k.velocity, k.member, k.pressure, k.note);
        }
    }

    // The host has moved on by this much of a step more than its tempo said it would (less when negative).
    void follow(double steps) noexcept HBA_NONBLOCKING {
        stepIn_ -= steps * period_;
        releaseIn_ -= steps * period_;
    }

    // Counting down in samples makes each block subtraction exact. Keep the
    // fraction across steps and rescale only when the tempo or division changes.
    template <class Off, class On>
    int advance(const Params& p, int frames, double period, Off off, On on) noexcept HBA_NONBLOCKING {
        if (period_ != period) {
            const double ratio = period / period_;
            stepIn_ *= ratio;
            releaseIn_ *= ratio;
            period_ = period;
        }
        if (note_ >= 0 && (step_ < 0 || source_ < 0 || releaseIn_ < .5)) {
            off(note_, member_);
            note_ = source_ = -1;
        }
        if (!size_)
            return frames;
        if (step_ < 0 || stepIn_ < .5) {
            if (step_ < 0) {
                step_ = 0;
                odd_ = false;
                backwards_ = mode_ == PatternMode::down;
                previous_ = -1;
                stepIn_ = 0.;
            } else {
                const int length =
                    static_cast<int>(clampValue(spec(ParamId::patternLength), p[ParamId::patternLength]));
                step_ = (step_ + 1) % length;
                odd_ = !odd_;
            }
            if (!odd_)
                swing_ = clampValue(spec(ParamId::patternSwing), p[ParamId::patternSwing]);
            const double span = period * (odd_ ? 1. - swing_ : 1. + swing_);
            const float level = p[stepVelocity(step_)];
            if (level > 0.f) {
                const auto& key = select();
                const int transpose = static_cast<int>(clampValue(spec(stepPitch(step_)), p[stepPitch(step_)]));
                source_ = key.note;
                member_ = key.member;
                note_ = std::clamp(key.note + transpose, 0, 127);
                releaseIn_ = stepIn_ + span * clampValue(spec(ParamId::patternGate), p[ParamId::patternGate]);
                on(note_, key.velocity * level, member_, key.pressure, source_);
            }
            stepIn_ += span;
        }
        const double distance = note_ >= 0 ? releaseIn_ : stepIn_;
        if (distance < frames)
            frames = std::max(1, static_cast<int>(std::round(distance)));
        stepIn_ -= frames;
        if (note_ >= 0)
            releaseIn_ -= frames;
        return frames;
    }
};

} // namespace tf
