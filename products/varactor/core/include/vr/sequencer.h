// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor 32-step polymetric parameter-lock sequencer data model & MIDI export helpers.
#pragma once

#include "vr/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace vr {

struct SeqStep {
    bool active = false;
    std::int8_t semi = 0;     // -24..+24 semitone offset from root / played key
    bool accent = false;      // Triggers 303/SBS wow-capacitor accent surge + bright LED strike
    bool slide = false;       // Exponential pitch slide into next active step without gate retrigger
    std::uint8_t ratchet = 1; // 1..4 sub-step retrigger bursts
    std::uint8_t prob = 100;  // 0..100% deterministic trigger probability
    float foldLock = 0.0f;    // -1..+1 bipolar wavefolder depth lock
    float cutoffLock = 0.0f;  // -1..+1 bipolar acid cutoff lock
    float pingLock = 0.0f;    // 0..1 extra vactrol LED ping strike lock
};

struct SeqPattern {
    std::array<SeqStep, kSeqMaxSteps> steps{};

    bool operator==(const SeqPattern& o) const noexcept {
        for (int i = 0; i < kSeqMaxSteps; ++i) {
            const auto& a = steps[static_cast<std::size_t>(i)];
            const auto& b = o.steps[static_cast<std::size_t>(i)];
            if (a.active != b.active || a.semi != b.semi || a.accent != b.accent || a.slide != b.slide ||
                a.ratchet != b.ratchet || a.prob != b.prob || std::abs(a.foldLock - b.foldLock) > 1e-4f ||
                std::abs(a.cutoffLock - b.cutoffLock) > 1e-4f || std::abs(a.pingLock - b.pingLock) > 1e-4f)
                return false;
        }
        return true;
    }
};

inline SeqStep clampStep(SeqStep s) noexcept HBA_NONBLOCKING {
    s.semi = static_cast<std::int8_t>(std::clamp<int>(s.semi, -24, 24));
    s.ratchet = static_cast<std::uint8_t>(std::clamp<int>(s.ratchet, 1, 4));
    s.prob = static_cast<std::uint8_t>(std::clamp<int>(s.prob, 0, 100));
    s.foldLock = std::isfinite(s.foldLock) ? std::clamp(s.foldLock, -1.0f, 1.0f) : 0.0f;
    s.cutoffLock = std::isfinite(s.cutoffLock) ? std::clamp(s.cutoffLock, -1.0f, 1.0f) : 0.0f;
    s.pingLock = std::isfinite(s.pingLock) ? std::clamp(s.pingLock, 0.0f, 1.0f) : 0.0f;
    return s;
}

// Default 16-step hypnotic West-Coast acid bass/lead pattern ready the instant Seq Mode turns on.
inline SeqPattern defaultSeqPattern() noexcept {
    SeqPattern p{};
    constexpr std::array<int, 16> notes{0, 0, 12, 0, 3, 7, 10, 0, 0, 12, 15, 12, 7, 3, 5, -2};
    constexpr std::array<bool, 16> gates{true, false, true,  true, true, false, true,  true,
                                         true, true,  false, true, true, true,  false, true};
    constexpr std::array<bool, 16> accs{true,  false, false, false, true, false, false, false,
                                        false, true,  false, false, true, false, false, true};
    constexpr std::array<bool, 16> slides{false, false, true,  false, false, false, true,  false,
                                          false, true,  false, false, false, true,  false, false};
    constexpr std::array<float, 16> folds{0.35f, 0.0f,  -0.15f, 0.10f, 0.55f, 0.0f,  0.25f, -0.10f,
                                          0.20f, 0.70f, 0.0f,   0.30f, 0.50f, 0.15f, 0.0f,  0.45f};
    constexpr std::array<float, 16> cuts{0.30f, 0.0f,  0.15f, -0.15f, 0.45f, 0.0f,  0.20f, -0.10f,
                                         0.10f, 0.60f, 0.0f,  0.25f,  0.40f, 0.10f, 0.0f,  0.35f};
    for (int i = 0; i < 16; ++i) {
        auto& st = p.steps[static_cast<std::size_t>(i)];
        st.active = gates[static_cast<std::size_t>(i)];
        st.semi = static_cast<std::int8_t>(notes[static_cast<std::size_t>(i)]);
        st.accent = accs[static_cast<std::size_t>(i)];
        st.slide = slides[static_cast<std::size_t>(i)];
        st.ratchet = 1;
        st.prob = 100;
        st.foldLock = folds[static_cast<std::size_t>(i)];
        st.cutoffLock = cuts[static_cast<std::size_t>(i)];
        st.pingLock = st.accent ? 0.55f : 0.15f;
    }
    // Mirror into steps 16..31 with a variation tail for 32-step expansion.
    for (int i = 16; i < 32; ++i) {
        p.steps[static_cast<std::size_t>(i)] = p.steps[static_cast<std::size_t>(i - 16)];
        if (i == 27)
            p.steps[static_cast<std::size_t>(i)].semi = 14;
        if (i == 30) {
            p.steps[static_cast<std::size_t>(i)].active = true;
            p.steps[static_cast<std::size_t>(i)].semi = 10;
            p.steps[static_cast<std::size_t>(i)].ratchet = 2;
        }
        if (i == 31) {
            p.steps[static_cast<std::size_t>(i)].semi = 7;
            p.steps[static_cast<std::size_t>(i)].slide = true;
        }
    }
    return p;
}

// What a picture marks at one step. The notes loop on Pitch Steps; accent, slide, ratchet and probability loop on Lock
// Steps beside the locks, so with two lengths they belong to the step the lock lane is on, not to the note they fall
// on.
struct SeqMarks {
    bool note = false;         // the note lane plays here
    bool accentedNote = false; // and the lock lane accents that note on every pass
    bool locked = false;       // the lock lane reaches this step: the marks below play
    bool accent = false;
    bool slide = false;
    int ratchet = 1;
    int prob = 100;
};

inline SeqMarks seqMarks(const SeqPattern& pattern, int step, int pitchLen, int lockLen) noexcept {
    const auto& st = pattern.steps[static_cast<std::size_t>(step)];
    SeqMarks marks{};
    marks.note = step < pitchLen && st.active;
    marks.accentedNote = marks.note;
    for (int pass = 0; pass < lockLen; ++pass)
        marks.accentedNote &= pattern.steps[static_cast<std::size_t>((step + pass * pitchLen) % lockLen)].accent;
    marks.locked = step < lockLen;
    if (marks.locked) {
        marks.accent = st.accent;
        marks.slide = st.slide;
        marks.ratchet = std::clamp<int>(st.ratchet, 1, 4);
        marks.prob = std::clamp<int>(st.prob, 0, 100);
    }
    return marks;
}

enum class SeqLane : std::uint8_t { notes, locks };

// `pattern` with one lane's loop of `len` steps turned by `by` steps, everything that lane plays with it.
inline SeqPattern turnedLane(const SeqPattern& pattern, SeqLane lane, int len, int by) noexcept {
    SeqPattern out = pattern;
    for (int i = 0; i < len; ++i) {
        const auto& from = pattern.steps[static_cast<std::size_t>(((i - by) % len + len) % len)];
        auto& to = out.steps[static_cast<std::size_t>(i)];
        const SeqStep was = to;
        if (lane == SeqLane::notes) {
            to.active = from.active;
            to.semi = from.semi;
        } else {
            to = from;
            to.active = was.active;
            to.semi = was.semi;
        }
    }
    return out;
}

// How many steps the MIDI file writes: both loops until they meet again, up to 64.
int seqMidiSteps(int pitchLen, int lockLen) noexcept;

struct SeqTiming {
    double gate = 0.55;
    double swing = 0.0;
};

// Convert active sequencer pattern to Standard MIDI File bytes (via hba::core::smf) for drag-to-DAW export.
// `timing` holds Step Gate and Swing as they play, a new entry every `timingBeats`; the last one holds to the end.
std::vector<std::uint8_t> buildSeqMidiBytes(const SeqPattern& pattern, int pitchLen, int transposeSt, int rateIdx,
                                            std::span<const SeqTiming> timing, double timingBeats, double bpm,
                                            int lockLen = -1);
std::vector<std::uint8_t> buildSeqMidiBytes(const SeqPattern& pattern, int pitchLen, int transposeSt, int rateIdx,
                                            float gateFrac, float swingFrac, double bpm, int lockLen = -1);

} // namespace vr
