// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ss/engine.h"

#include <hba/core/smf.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ss::performance {

inline constexpr std::uint16_t ppq = 960;
inline constexpr std::uint32_t bars = 4;
inline constexpr std::uint32_t endTick = 4 * bars * ppq;

// The WAV and MIDI file play the same quantised messages. Keep the controller events in
// the flat take too so both renders use the same audio block boundaries.
inline std::vector<hba::core::SmfEvent> hands(bool moving) {
    using Event = hba::core::SmfEvent;
    std::vector<Event> events;
    const auto value = [](double x) { return static_cast<std::uint8_t>(std::lround(std::clamp(x, 0., 1.) * 127.)); };
    const auto tick = [](double beat) { return static_cast<std::uint32_t>(std::lround(beat * ppq)); };
    const auto stroke = [&](double beat, std::uint8_t note, int channel, double velocity, double length, double bend,
                            double slide, double palm, double lift) {
        const auto status = [channel](int kind) { return static_cast<std::uint8_t>(kind + channel - 1); };
        const auto start = tick(beat);
        const auto duration = tick(length);
        for (std::uint32_t i = 0; i < duration; i += 16) {
            const double t = static_cast<double>(i) / duration;
            const double semitones = moving ? bend * std::sin(t * 2.65) : 0.;
            const int pitch = static_cast<int>(std::lround(8192. + semitones * (8192. / 48.)));
            const double y = moving ? 0.5 + slide * 0.5 * (1. - 1.85 * t) : 0.5;
            const double z = moving ? palm * std::clamp((t - .42) * 4., 0., 1.) : 0.;
            events.push_back(Event::msg(start + i, 1, status(0xe0), static_cast<std::uint8_t>(pitch & 127),
                                        static_cast<std::uint8_t>(pitch >> 7)));
            events.push_back(Event::msg(start + i, 2, status(0xb0), 74, value(y)));
            events.push_back(Event::msg2(start + i, 3, status(0xd0), value(z)));
        }
        events.push_back(Event::msg(start, 4, status(0x90), note, value(velocity)));
        events.push_back(Event::msg(start + duration, 0, status(0x80), note, value(moving ? lift : 0.)));
    };
    for (std::uint32_t bar = 0; bar < bars; ++bar) {
        const double beat = 4. * bar;
        const double direction = bar % 2 == 0 ? 1. : -1.;
        stroke(beat, bar == 0 || bar == 3 ? 49 : 51, 2, .83, 1.55, 2. * direction, -.61, .84, .1);
        stroke(beat + .51, 46, 3, .76, .45, -.8, .52, .82, .7);
        stroke(beat + .79, 70, 4, .55, .29, 1.4, -.64, .26, .2);
        stroke(beat + 1., 56, 5, .82, .56, -2.5, .31, .35, .48);
        stroke(beat + 1.52, 42, 3, .61, .22, .6, -.78, .2, .48);
        stroke(beat + 1.8, 70, 4, .58, .31, 1.4, .62, .18, .3);
        stroke(beat + 2., 53, 2, .75, 1.34, -1.5 * direction, .64, .42, .6);
        stroke(beat + 2.52, 46, 3, .87, .69, 1.2, -.73, .58, .6);
        if (bar != 2)
            stroke(beat + 2.79, 70, 4, .49, .28, -.7, -.58, .25, .1);
        stroke(beat + 3., bar == 3 ? 56 : 61, 5, .78, .54, 2.8, -.52, .16, .35);
        if (bar < 3)
            stroke(beat + 3.54, 42, 3, .67, .29, -1., .56, .72, .8);
        if (bar == 1)
            stroke(beat + 3.78, 66, 5, .64, .18, -3.5, .7, .18, .65);
    }
    std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
        return a.tick != b.tick ? a.tick < b.tick : a.order < b.order;
    });
    return events;
}

inline void play(Engine& engine, const hba::core::SmfEvent& event) {
    const auto& bytes = event.data;
    const int ch = (bytes[0] & 15) + 1;
    switch (bytes[0] & 0xf0) {
    case 0x80:
        engine.noteOff(bytes[1], ch, bytes[2] / 127.f);
        break;
    case 0x90:
        engine.noteOn(bytes[1], bytes[2] / 127.f, ch);
        break;
    case 0xb0:
        engine.setChannelSlide(ch, bytes[2] == 64 ? 0.f : 2.f * (bytes[2] / 127.f) - 1.f);
        break;
    case 0xd0:
        engine.setChannelPressure(ch, bytes[1] / 127.f);
        break;
    case 0xe0: {
        const int bend = bytes[1] + (bytes[2] << 7) - 8192;
        engine.setChannelPitchBend(ch, 48.f * (static_cast<float>(bend) / (bend < 0 ? 8192.f : 8191.f)));
        break;
    }
    }
}

} // namespace ss::performance
