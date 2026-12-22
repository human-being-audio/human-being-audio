// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Each MPE key owns a family of octave-related destinations. Their order can change while a
// partial sounds, but the pressure, colour and release belong to the finger, never its rank.
#pragma once

#include "cn/dsp_law.h"

#include <hba/dsp/adsr.h>
#include <hba/dsp/member_notes.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace cn::detail {
struct FingerField {
    using Chord = hba::dsp::ExpressiveChord;
    Chord chord{};
    std::array<double, 15> remaining{};
    law::Held held{};

    // The latest strike restarts note-synced Motion. Pedal and bends never do.
    int update(const Chord& next) noexcept HBA_NONBLOCKING {
        int struck = -1;
        held = {};
        for (std::size_t i = 0; i < remaining.size(); ++i) {
            const auto& f = next.fingers()[i];
            if (f.active) {
                if (f.strike != chord.fingers()[i].strike)
                    struck = f.note;
                remaining[i] = 1;
                held.classes = static_cast<std::uint16_t>(held.classes | (1u << static_cast<unsigned>(f.note % 12)));
                if (held.lowest < 0 || f.note < held.lowest)
                    held.lowest = f.note;
            } else if (f.strike == 0) {
                remaining[i] = 0; // panic
            }
        }
        chord = next;
        return struck;
    }

    // The note of the last finger struck of those that still sound, or -1.
    int newest() const noexcept HBA_NONBLOCKING {
        const Chord::Finger* last = nullptr;
        for (const auto& f : chord.fingers())
            if (f.active && (!last || f.strike > last->strike))
                last = &f;
        return last ? last->note : -1;
    }

    bool holds(int note) const noexcept HBA_NONBLOCKING {
        for (const auto& f : chord.fingers())
            if (f.active && f.note == note)
                return true;
        return false;
    }

    // Progress at the analysis hop, independent of MIDI block boundaries and sample rate.
    double advance(double seconds) noexcept HBA_NONBLOCKING {
        double strongest = 0;
        for (std::size_t i = 0; i < remaining.size(); ++i) {
            const auto& f = chord.fingers()[i];
            if (!f.active && remaining[i] > 0)
                remaining[i] = std::max(0.0, remaining[i] - seconds * hba::dsp::liftRate(f.lift) / 0.380);
            strongest = std::max(strongest, remaining[i]);
        }
        return strongest;
    }

    // Merge exact unisons rather than giving the same pitch two shares of a partial.
    static void insert(law::Tones& tones, law::Tone tone) noexcept HBA_NONBLOCKING {
        int at = tones.count;
        while (at > 0 && tones.tone[static_cast<std::size_t>(at - 1)].hz > tone.hz)
            --at;
        if (at > 0) {
            auto& other = tones.tone[static_cast<std::size_t>(at - 1)];
            if (other.hz == tone.hz) {
                other.weight = std::max(other.weight, tone.weight);
                other.gain = std::max(other.gain, tone.gain);
                return;
            }
        }
        // Fifteen members plus the saved scale, at most eleven octaves each.
        static_assert(27 * 11 <= law::kMaxTones);
        for (int j = tones.count; j > at; --j)
            tones.tone[static_cast<std::size_t>(j)] = tones.tone[static_cast<std::size_t>(j - 1)];
        tones.tone[static_cast<std::size_t>(at)] = tone;
        ++tones.count;
    }

    static law::Tone shade(law::Tone t, const Chord::Finger& f, double strength) noexcept HBA_NONBLOCKING {
        // Tilt around the middle register. The upper and lower octaves trade places
        // in the foreground without any change of pitch.
        const double height = std::clamp(std::log2(t.hz / 800.0) * 0.46, -1.0, 1.0);
        const double colour = std::exp2(height * f.slide * strength);
        t.weight *= static_cast<float>(colour * (1.0 + 3.0 * f.pressure * strength));
        t.gain = static_cast<float>(std::min(2.0, colour * (1.0 + 0.60 * f.pressure * strength)));
        return t;
    }

    void build(const Params& p, law::Held fallback, double bend, double top, double strength,
               law::Tones& out) const noexcept HBA_NONBLOCKING {
        out.count = 0;
        if (static_cast<Target>(p.choice(ParamId::target)) == Target::harmonics) {
            // The series still has one fundamental. With no fingers down, let it
            // return to the preset root instead of stacking two harmonic series.
            const Chord::Finger* bass = nullptr;
            for (std::size_t i = 0; i < remaining.size(); ++i) {
                const auto& f = chord.fingers()[i];
                if (remaining[i] <= 0 || (!f.active && held.lowest >= 0))
                    continue;
                if (!bass || f.note < bass->note)
                    bass = &f;
            }
            if (!bass)
                return;
            const double hz = hba::dsp::midiToHz(bass->note + static_cast<double>(bass->bend));
            const double root = law::harmonicsHz(p, fallback);
            const double f0 = root * std::exp2((bend + strength * law::semitonesBetween(root, hz)) / 12.0);
            law::harmonicTones(f0, p[ParamId::odd], top, out);
            for (int j = 0; j < out.count; ++j) {
                auto& t = out.tone[static_cast<std::size_t>(j)];
                t = shade(t, *bass, strength);
            }
            return;
        }

        if (strength < 1) {
            law::targetTones(p, fallback, bend, top, out);
            for (int j = 0; j < out.count; ++j)
                out.tone[static_cast<std::size_t>(j)].weight *= static_cast<float>(1 - strength);
        }
        for (std::size_t i = 0; i < remaining.size(); ++i) {
            if (remaining[i] <= 0)
                continue;
            const auto& f = chord.fingers()[i];
            const double key = f.note + static_cast<double>(f.bend) + bend;
            const double pc = key - 12.0 * std::floor(key / 12.0);
            const float weight = static_cast<float>(remaining[i]) * (f.note == held.lowest ? 1.0f : 0.8f);
            for (int n = 12; n <= 132; n += 12) {
                const double hz = hba::dsp::midiToHz(n + pc);
                if (hz > top)
                    break;
                if (hz >= law::kLowestToneHz)
                    insert(out, shade({static_cast<float>(hz), weight}, f, remaining[i]));
            }
        }
    }
};
} // namespace cn::detail
