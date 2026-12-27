// SPDX-License-Identifier: GPL-3.0-or-later
// Shared real-time-safe microtuning table for studio instruments: 128 MIDI keys with exact
// frequencies (from 12-TET, Scala .scl/.kbm, or an MTS-ESP master), unmapped-key filtering,
// and an A4 concert reference pitch (415..466 Hz, default 440 Hz).
//
// Everything here is value-typed, zero-allocation, and [[clang::nonblocking]] clean so engines
// stay deterministic and independent of any host or IPC library.
#pragma once

#include <hba/dsp/last_value.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/pitch.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hba::dsp {

struct TuningTable {
    static constexpr int kNotes = 128;
    static constexpr double kDefaultRefPitchHz = 440.0;
    static constexpr double kMinRefPitchHz = 415.0;
    static constexpr double kMaxRefPitchHz = 466.0;
    static constexpr double kMinFreqHz = 1.0;
    static constexpr double kMaxFreqHz = 24000.0;

    // Exact base frequencies in Hz for MIDI keys 0..127 (before A4 reference scaling), plus their
    // continuous 12-TET MIDI pitch equivalents relative to A4 = 440 Hz (`69 + 12 * log2(hz / 440)`),
    // and whether each MIDI key is mapped (false -> ignore note-on, per Scala .kbm 'x' / MTS-ESP).
    std::array<double, kNotes> keyHz{};
    std::array<double, kNotes> keyPitch{};
    std::array<bool, kNotes> mapped{};
    double refPitchHz = kDefaultRefPitchHz;
    bool custom = false; // true when loaded from Scala or driven by MTS-ESP / MTS SysEx

    constexpr TuningTable() noexcept = default;

    static TuningTable equal12(double refHz = kDefaultRefPitchHz) noexcept HBA_NONBLOCKING {
        TuningTable t;
        t.resetEqual12(refHz);
        return t;
    }

    void resetEqual12(double refHz = kDefaultRefPitchHz) noexcept HBA_NONBLOCKING {
        for (int n = 0; n < kNotes; ++n) {
            const auto i = static_cast<std::size_t>(n);
            keyPitch[i] = static_cast<double>(n);
            keyHz[i] = midiToHz(static_cast<double>(n));
            mapped[i] = true;
        }
        setRefPitch(refHz);
        custom = false;
    }

    void setRefPitch(double refHz) noexcept HBA_NONBLOCKING {
        refPitchHz = std::isfinite(refHz) ? std::clamp(refHz, kMinRefPitchHz, kMaxRefPitchHz) : kDefaultRefPitchHz;
    }

    [[nodiscard]] double refScale() const noexcept HBA_NONBLOCKING { return refPitchHz / kDefaultRefPitchHz; }

    // What setNoteHz keeps of `hz`: within the table's range, or the key's 12-TET pitch where it is no frequency.
    [[nodiscard]] static double keptHz(int midiNote, double hz) noexcept HBA_NONBLOCKING {
        return (std::isfinite(hz) && hz > 0.0) ? std::clamp(hz, kMinFreqHz, kMaxFreqHz)
                                               : midiToHz(static_cast<double>(midiNote));
    }

    void setNoteHz(int midiNote, double hz, bool isMapped = true) noexcept HBA_NONBLOCKING {
        if (midiNote < 0 || midiNote >= kNotes)
            return;
        const auto i = static_cast<std::size_t>(midiNote);
        keyHz[i] = keptHz(midiNote, hz);
        keyPitch[i] = hzToMidi(keyHz[i]);
        mapped[i] = isMapped;
    }

    [[nodiscard]] bool isMapped(int midiNote) const noexcept HBA_NONBLOCKING {
        if (midiNote < 0 || midiNote >= kNotes)
            return true;
        return mapped[static_cast<std::size_t>(midiNote)];
    }

    // Continuous 12-TET MIDI pitch (relative to A4 = 440 Hz) for a MIDI key.
    [[nodiscard]] double keyMidi(int midiNote) const noexcept HBA_NONBLOCKING {
        const int clamped = std::clamp(midiNote, 0, kNotes - 1);
        return keyPitch[static_cast<std::size_t>(clamped)] + static_cast<double>(midiNote - clamped);
    }

    // Exact frequency in Hz for a MIDI key plus any continuous semitone offset (glide, octave,
    // pitch bend, LFO/envelope modulation, oscillator detune). Zero log2/exp2 round-trip error
    // when offsetSemi == 0.
    [[nodiscard]] double noteToHz(int midiNote, double offsetSemi = 0.0) const noexcept HBA_NONBLOCKING {
        LastExp2 fresh;
        return noteToHz(midiNote, offsetSemi, fresh);
    }

    // The same, for an engine that asks every sample: `ratio` keeps the offset's ratio while the offset stands.
    [[nodiscard]] double noteToHz(int midiNote, double offsetSemi, LastExp2& ratio) const noexcept HBA_NONBLOCKING {
        const int clamped = std::clamp(midiNote, 0, kNotes - 1);
        const double semi = offsetSemi + static_cast<double>(midiNote - clamped);
        const double base = keyHz[static_cast<std::size_t>(clamped)] * refScale();
        return semi == 0.0 ? base : base * ratio(semi / 12.0);
    }

    // Frequency in Hz from a continuous 12-TET pitch coordinate (relative to A4 = 440 Hz), scaled
    // by the current A4 reference pitch.
    [[nodiscard]] double pitchToHz(double pitchMidi) const noexcept HBA_NONBLOCKING {
        return midiToHz(pitchMidi) * refScale();
    }

    bool operator==(const TuningTable&) const = default;
};

} // namespace hba::dsp
