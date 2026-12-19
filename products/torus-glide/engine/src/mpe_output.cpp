// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tg/engine.h"

#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <cmath>

namespace tg {

void Engine::noteOn(int note, float velocity, bool allowKeySwitch) noexcept HBA_NONBLOCKING {
    const int n = std::clamp(note, 0, 127);
    if (allowKeySwitch && n >= 12 && n <= 15) {
        // Low-octave C0..D#0 keyswitches glide straight to Scene A, B, C, or D without transposing root!
        keySwitchScene_ = n - 12;
        return;
    }
    const bool wasClosed = !gateOpen_;
    keysDown_[static_cast<std::size_t>(n)] = true;
    heldNotes_.push(n);
    currentNote_ = n;
    velocity_ = std::clamp(velocity, 0.05f, 1.0f);
    gateOpen_ = true;
    silentTailSamples_ = 0;
    if (wasClosed)
        openGate();
}

// A note that opens the gate starts the note clocks (Note Retrig's loop, the Retrig and Envelope modulators) and
// draws the note's Random level. A legato note keeps them.
void Engine::openGate() noexcept HBA_NONBLOCKING {
    retrigPpqOffset_ = lastTransportPpq_;
    openNoteClock();
}

// The modulators' note clock and the note's Random level, started by a note or by the pad opening the gate with no
// key held (a drone).
void Engine::openNoteClock() noexcept HBA_NONBLOCKING {
    noteSamples_ = 0;
    notePpq_ = 0.0;
    releasePpq_ = -1.0;
    ++noteCounter_;
    noteRandom_ = noteRandomLevel(noteCounter_);
}

void Engine::noteOff(int note) noexcept HBA_NONBLOCKING {
    const int n = std::clamp(note, 0, 127);
    if (n >= 12 && n <= 15 && !keysDown_[static_cast<std::size_t>(n)])
        return;
    keysDown_[static_cast<std::size_t>(n)] = false;
    heldNotes_.remove(n);
    if (sustainDown_)
        return;

    // Last-note priority: fall back to the key pressed before this one.
    if (const int previous = heldNotes_.top(); previous >= 0)
        currentNote_ = previous;
    else
        gateOpen_ = false;
}

void Engine::sustain(bool down) noexcept HBA_NONBLOCKING {
    sustainDown_ = down;
    releasePedalled();
    if (down)
        return;
    if (const int latest = heldNotes_.top(); latest >= 0)
        currentNote_ = latest;
    else
        gateOpen_ = false;
}

void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    for (auto& x : keysDown_)
        x = false;
    heldNotes_.clear();
    fingers_.channels = {};
    for (auto& f : fingers_.lanes) {
        f.channel = 0;
        f.down = false;
    }
    mpeThrottleCounter_ = 0;
    sustainDown_ = false;
    gateOpen_ = false;
}

void Engine::emitMpeConfig(OutMidiBuffer& out, int offset, int rangeSt) noexcept HBA_NONBLOCKING {
    // MPE Lower Zone: Master ch 1 (0), 5 member channels (ch 2..6 -> 1..5).
    out.push(offset, 0xB0, 101, 0);
    out.push(offset, 0xB0, 100, 6);
    out.push(offset, 0xB0, 6, static_cast<std::uint8_t>(kVoiceCount));
    const auto clampedRange = static_cast<std::uint8_t>(std::clamp(rangeSt, 1, 96));
    for (int v = 0; v < kVoiceCount; ++v) {
        const auto ch = static_cast<std::uint8_t>(v + 1);
        out.push(offset, static_cast<std::uint8_t>(0xB0 | ch), 101, 0);
        out.push(offset, static_cast<std::uint8_t>(0xB0 | ch), 100, 0);
        out.push(offset, static_cast<std::uint8_t>(0xB0 | ch), 6, clampedRange);
        out.push(offset, static_cast<std::uint8_t>(0xB0 | ch), 38, 0);
    }
    mpeConfigured_ = true;
    lastMpeRangeSt_ = rangeSt;
}

void Engine::emitMpeAllNotesOff(OutMidiBuffer& out, int offset) noexcept HBA_NONBLOCKING {
    for (int v = 0; v < kVoiceCount; ++v) {
        auto& mv = mpeVoices_[static_cast<std::size_t>(v)];
        if (mv.active) {
            const auto ch = static_cast<std::uint8_t>(v + 1);
            out.push(offset, static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(mv.baseNote), mv.lift);
            mv.active = false;
        }
    }
}

void Engine::updateMpeVoices(OutMidiBuffer& out, int offset, const std::array<double, kVoiceCount>& pitches,
                             bool sounding, int rangeSt, double filterNorm) noexcept HBA_NONBLOCKING {
    if (!mpeConfigured_ || lastMpeRangeSt_ != rangeSt)
        emitMpeConfig(out, offset, rangeSt);

    if (!sounding) {
        emitMpeAllNotesOff(out, offset);
        return;
    }

    for (int v = 0; v < kVoiceCount; ++v) {
        auto& mv = mpeVoices_[static_cast<std::size_t>(v)];
        const auto ch = static_cast<std::uint8_t>(v + 1);
        const auto& f = fingers_.lanes[static_cast<std::size_t>(v)];
        const bool keyboard = fingers_.engaged;
        const std::uint64_t strike = keyboard ? f.strike : 0;
        if (mv.active && (mv.strike != strike || (keyboard && f.channel == 0))) {
            out.push(offset, static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(mv.baseNote), mv.lift);
            mv.active = false;
        }
        if (keyboard && f.channel == 0)
            continue;
        const int vel7 = std::clamp(
            static_cast<int>(std::lround(keyboard ? f.velocity * 127.0 : static_cast<double>(velocity_ * 127.0f))), 1,
            127);
        const int timbre7 =
            std::clamp(static_cast<int>(std::lround((keyboard ? 0.5 + 0.5 * f.slide : filterNorm) * 127.0)), 0, 127);
        const int pressure7 = keyboard ? static_cast<int>(std::lround(f.pressure * 127.0)) : 0;
        // An endless climb (Möbius turning) folds by octaves into MIDI's 12..116, and a voice whose bend would run
        // past the range is struck again on the note it has reached.
        double targetPitch = pitches[static_cast<std::size_t>(v)];
        int fold = 0;
        if (targetPitch > 116.0)
            fold = static_cast<int>(std::ceil((targetPitch - 116.0) / 12.0));
        else if (targetPitch < 12.0)
            fold = -static_cast<int>(std::ceil((12.0 - targetPitch) / 12.0));
        targetPitch = std::clamp(targetPitch - 12.0 * static_cast<double>(fold), 12.0, 116.0);
        if (mv.active && (fold != mv.fold || std::abs(targetPitch - static_cast<double>(mv.baseNote)) >
                                                 static_cast<double>(rangeSt) - 0.5)) {
            out.push(offset, static_cast<std::uint8_t>(0x80 | (v + 1)), static_cast<std::uint8_t>(mv.baseNote),
                     mv.lift);
            mv.active = false;
        }

        if (!mv.active) {
            mv.fold = fold;
            mv.strike = strike;
            mv.lift = 0;
            if (keyboard || mv.lastPressure7 != 0) {
                out.push(offset, static_cast<std::uint8_t>(0xd0 | ch), static_cast<std::uint8_t>(pressure7), 0, 2);
                mv.lastPressure7 = pressure7;
            }
            mv.baseNote = std::clamp(static_cast<int>(std::lround(targetPitch)), 12, 116);
            mv.lastBend14 = 8192;
            mv.lastTimbre7 = timbre7;
            out.push(offset, static_cast<std::uint8_t>(0xE0 | ch), 0, 64);
            out.push(offset, static_cast<std::uint8_t>(0xB0 | ch), 74, static_cast<std::uint8_t>(timbre7));
            out.push(offset, static_cast<std::uint8_t>(0x90 | ch), static_cast<std::uint8_t>(mv.baseNote),
                     static_cast<std::uint8_t>(vel7));
            mv.active = true;
        }

        const double bendSt = std::clamp(targetPitch - static_cast<double>(mv.baseNote), -static_cast<double>(rangeSt),
                                         static_cast<double>(rangeSt));
        const double bendNorm = bendSt / std::max(1.0, static_cast<double>(rangeSt));
        const int bend14 = std::clamp(static_cast<int>(std::lround(8192.0 + bendNorm * 8191.0)), 0, 16383);

        if (std::abs(bend14 - mv.lastBend14) >= 4) {
            out.push(offset, static_cast<std::uint8_t>(0xE0 | ch), static_cast<std::uint8_t>(bend14 & 0x7F),
                     static_cast<std::uint8_t>((bend14 >> 7) & 0x7F));
            mv.lastBend14 = bend14;
        }
        if (pressure7 != mv.lastPressure7) {
            out.push(offset, static_cast<std::uint8_t>(0xd0 | ch), static_cast<std::uint8_t>(pressure7), 0, 2);
            mv.lastPressure7 = pressure7;
        }
        if (std::abs(timbre7 - mv.lastTimbre7) >= 2) {
            out.push(offset, static_cast<std::uint8_t>(0xB0 | ch), 74, static_cast<std::uint8_t>(timbre7));
            mv.lastTimbre7 = timbre7;
        }
    }
}

} // namespace tg
