// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// How one voice's pitch travels over MPE, live and in the dragged file: a note and a bend on it. An endless climb
// (Möbius turning) folds by octaves into MIDI's 12..116, and a voice whose bend would run past the range is struck
// again on the note it has reached.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace tg {

struct MpePitch {
    static constexpr int kCentre = 8192;

    int note = 41;
    int bend14 = kCentre; // as last sent
    int fold = 0;         // octaves the pitch was brought down by when the note was struck

    // Whether the note struck still reaches `pitch`. When it does not, let it go and strike() again.
    bool reaches(double pitch, int rangeSt) const noexcept HBA_NONBLOCKING {
        return foldFor(pitch) == fold &&
               std::abs(folded(pitch) - static_cast<double>(note)) <= static_cast<double>(rangeSt) - 0.5;
    }

    // The note nearest to `pitch`, its bend centred.
    void strike(double pitch) noexcept HBA_NONBLOCKING {
        fold = foldFor(pitch);
        note = std::clamp(static_cast<int>(std::lround(folded(pitch))), kLowest, kHighest);
        bend14 = kCentre;
    }

    // Bends the note to `pitch`; true when that moves the bend far enough to send bend14.
    bool bendTo(double pitch, int rangeSt) noexcept HBA_NONBLOCKING {
        const double range = static_cast<double>(rangeSt);
        const double semitones = std::clamp(folded(pitch) - static_cast<double>(note), -range, range);
        const int next = std::clamp(
            static_cast<int>(std::lround(kCentre + semitones / std::max(1.0, range) * (kCentre - 1.0))), 0, 16383);
        if (std::abs(next - bend14) < 4)
            return false;
        bend14 = next;
        return true;
    }

  private:
    static constexpr int kLowest = 12, kHighest = 116;

    static int foldFor(double pitch) noexcept HBA_NONBLOCKING {
        if (pitch > kHighest)
            return static_cast<int>(std::ceil((pitch - kHighest) / 12.0));
        if (pitch < kLowest)
            return -static_cast<int>(std::ceil((kLowest - pitch) / 12.0));
        return 0;
    }
    static double folded(double pitch) noexcept HBA_NONBLOCKING {
        return std::clamp(pitch - 12.0 * static_cast<double>(foldFor(pitch)), static_cast<double>(kLowest),
                          static_cast<double>(kHighest));
    }
};

} // namespace tg
