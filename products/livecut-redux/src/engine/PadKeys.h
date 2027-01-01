// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <hba/dsp/nonblocking.h>
#include <array>
#include <cstdint>

namespace livecut::engine {
struct PadInput {
    int pad = -1;
    float velocity = 1, pressure = 0, slide = 0;
    unsigned strike = 0;
    bool held = false, panic = false;
};

// MIDI 36..43 are the phrase keys. A release falls back to the most recently
// pressed key. The legacy gate also accepts notes outside this octave.
class PadKeys {
  public:
    void note(unsigned key, unsigned channel, float velocity) noexcept HBA_NONBLOCKING {
        const auto index = key & 127u;
        auto& bits = notes[channel & 15u][index >> 6u];
        const auto mask = std::uint64_t{1} << (index & 63u);
        if (velocity > 0) {
            if (!(bits & mask))
                ++held;
            bits |= mask;
        } else if (bits & mask) {
            bits &= ~mask;
            --held;
        }
        if (index < 36 || index >= 44)
            return;
        auto& press = keys[(channel & 15u) * 8 + index - 36];
        press = velocity > 0 ? Press{++counter, velocity} : Press{};
        if (velocity > 0)
            last = index - 36 + (channel & 15u) * 8;
        else if (last == index - 36 + (channel & 15u) * 8) {
            for (unsigned i = 0; i < keys.size(); ++i)
                if (keys[i].time > keys[last].time)
                    last = i;
        }
    }
    void releaseKeys() noexcept HBA_NONBLOCKING {
        notes = {};
        keys = {};
        held = 0;
    }
    void clear() noexcept HBA_NONBLOCKING {
        releaseKeys();
        panic = true;
    }
    bool pendingPanic() const noexcept HBA_NONBLOCKING { return panic; }
    PadInput take(float pressure, float slide) noexcept HBA_NONBLOCKING {
        auto key = keys[last];
        const PadInput input{key.time ? static_cast<int>(last % 8) : -1,
                             key.velocity,
                             pressure,
                             slide,
                             static_cast<unsigned>(key.time),
                             held != 0,
                             panic};
        panic = false;
        return input;
    }

  private:
    struct Press {
        std::uint64_t time = 0;
        float velocity = 0;
    };
    std::array<Press, 128> keys{};
    std::array<std::array<std::uint64_t, 2>, 16> notes{};
    std::uint64_t counter = 0;
    unsigned last = 0, held = 0;
    bool panic = false;
};
} // namespace livecut::engine
