// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "engine/AudioHistory.h"
#include "hba/dsp/nonblocking.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace livecut::engine
{
// Entirely audio-thread-owned. The published wet phrase is never written while
// held or fading out; WAV capture has separate post-mix ownership and storage.
class WetHold
{
public:
    enum class State { live, waiting, pendingEntry, held, pendingRelease, oversize };
    static constexpr std::size_t maxFrames = 16 * 192000;
    void prepare (double rate, std::size_t frames = 0)
    {
        sampleRate = rate;
        capacity = frames != 0
                       ? std::min(frames, maxFrames)
                       : static_cast<std::size_t>(std::min(std::ceil(16.0 * rate), static_cast<double>(maxFrames)));
        for (auto& slot : slots)
            slot.resize(capacity);
        transitionSamples = std::max (1, static_cast<int> (std::lround (rate * 0.005)));
        seamFrames = std::max (1.0, rate * 0.002);
        interrupt();
    }
    void request(bool on) noexcept HBA_NONBLOCKING {
        requested = on;
        updateState();
    }
    void interrupt() noexcept HBA_NONBLOCKING {
        recording = ready = held = overflow = false;
        barRecording = barOverflow = false;
        written = length = barWritten = 0;
        barCandidateBeats = 0.0;
        seamless = false;
        amount = 0.0f;
        phase = 0.0;
        currentState = requested ? State::waiting : State::live;
    }
    static bool keepsBar(double shiftBeats) noexcept HBA_NONBLOCKING { return std::abs(shiftBeats) < 1.0e-3; }
    // The host went back round its loop, its place in the bar moved by `shiftBeats`. What is held plays on, in time
    // with it, and a bar that kept its place is whole at its end: in a loop of one bar no other ever is.
    void loopedBack(double shiftBeats) noexcept HBA_NONBLOCKING {
        recording = false;
        seamless = keepsBar(shiftBeats);
        if (!seamless)
            dropBar();
        if (frozen()) {
            phase = std::fmod(phase + shiftBeats, durationBeats);
            if (phase < 0.0)
                phase += durationBeats;
        }
        updateState();
    }
    void startPhrase(bool fullStart, double quarterNotes) noexcept HBA_NONBLOCKING {
        recording = fullStart && ! frozen();
        written = 0;
        candidateBeats = quarterNotes;
        overflow = false;
        if (!fullStart && !seamless)
            dropBar();
    }
    // Nothing recorded since the bar began may be held.
    void dropRecording() noexcept HBA_NONBLOCKING {
        recording = false;
        dropBar();
    }
    void completePhrase() noexcept HBA_NONBLOCKING {
        if (! recording)
            return;
        recording = false;
        if (overflow || written == 0 || ! (candidateBeats > 0.0))
            return;
        std::swap(latest, writing);
        length = written;
        durationBeats = candidateBeats;
        ready = true;
        updateState();
    }
    // Called after phrase completion and before the new bar's first sample.
    // When `barBeats > 0`, promotes a completed bar in O(1) if no whole phrase has completed yet so Hold responds
    // within 1 bar.
    void barStarted(double barBeats = 0.0) noexcept HBA_NONBLOCKING {
        if (!ready && !frozen() && barRecording && !barOverflow && barWritten > 0 && barCandidateBeats > 0.0 &&
            barWritten <= capacity) {
            std::swap(latest, barSlot);
            length = barWritten;
            durationBeats = barCandidateBeats;
            ready = true;
        }
        seamless = false;
        barWritten = 0;
        barOverflow = false;
        barCandidateBeats = barBeats > 0.0 ? barBeats : 0.0;
        barRecording = barBeats > 0.0 && !frozen();
        if (requested && ! held && ready)
        {
            held = true;
            recording = false;
            barRecording = false;
            phase = 0.0;
        }
        else if (! requested && held)
        {
            held = false;
            recording = false; // rearm at the next complete natural phrase start
        }
        updateState();
    }
    void process(float& left, float& right, double quarterNotesPerSample) noexcept HBA_NONBLOCKING {
        const StereoFrame live { left, right };
        if (recording && ! frozen())
        {
            if (written == capacity)
            {
                overflow = true;
                recording = ready = false;
                currentState = State::oversize;
            }
            else
                slots[static_cast<std::size_t> (writing)][written++] = live;
        }
        if (barRecording && !barOverflow && !frozen()) {
            if (barWritten < capacity)
                slots[static_cast<std::size_t>(barSlot)][barWritten++] = live;
            else
                barOverflow = true;
        }
        const auto step = 1.0f / static_cast<float> (transitionSamples);
        if (held)
            amount = std::min (1.0f, amount + step);
        else
            amount = std::max (0.0f, amount - step);
        if (amount <= 0.0f)
            return; // preserve the live lane exactly when Hold is off
        const auto frame = phase / durationBeats * static_cast<double> (length);
        const auto first = std::min (static_cast<std::size_t> (frame), length - 1);
        const auto second = (first + 1) % length;
        const auto prev = first == 0 ? length - 1 : first - 1;
        const auto next = (second + 1) % length;
        const auto t = static_cast<float>(frame - static_cast<double>(first));
        const auto& audio = slots[static_cast<std::size_t> (latest)];
        const auto catmull = [t](float p0, float p1, float p2, float p3) noexcept HBA_NONBLOCKING {
            const float a0 = -0.5f * p0 + 1.5f * p1 - 1.5f * p2 + 0.5f * p3;
            const float a1 = p0 - 2.5f * p1 + 2.0f * p2 - 0.5f * p3;
            const float a2 = -0.5f * p0 + 0.5f * p2;
            return ((a0 * t + a1) * t + a2) * t + p1;
        };
        auto heldLeft = length >= 4 ? catmull(audio[prev].left, audio[first].left, audio[second].left, audio[next].left)
                                    : audio[first].left + t * (audio[second].left - audio[first].left);
        auto heldRight = length >= 4
                             ? catmull(audio[prev].right, audio[first].right, audio[second].right, audio[next].right)
                             : audio[first].right + t * (audio[second].right - audio[first].right);
        const auto seam = std::min (seamFrames, static_cast<double> (length) / 4.0);
        const auto window = static_cast<float> (std::clamp (std::min (frame, static_cast<double> (length) - frame) / seam, 0.0, 1.0));
        heldLeft *= window;
        heldRight *= window;
        left = live.left + amount * (heldLeft - live.left);
        right = live.right + amount * (heldRight - live.right);
        phase = std::fmod (phase + quarterNotesPerSample, durationBeats);
    }
    State state() const noexcept HBA_NONBLOCKING { return currentState; }
    bool hasPhrase() const noexcept HBA_NONBLOCKING { return ready; }
    bool isHeld() const noexcept HBA_NONBLOCKING { return held; }
    double capacitySeconds() const noexcept HBA_NONBLOCKING { return static_cast<double>(capacity) / sampleRate; }
    std::size_t phraseFrames() const noexcept HBA_NONBLOCKING { return length; }
    double phaseBeats() const noexcept HBA_NONBLOCKING { return phase; }

  private:
    bool frozen() const noexcept HBA_NONBLOCKING { return held || amount > 0.0f; }
    void dropBar() noexcept HBA_NONBLOCKING {
        barRecording = barOverflow = false;
        barWritten = 0;
        barCandidateBeats = 0.0;
    }
    void updateState() noexcept HBA_NONBLOCKING {
        if (held)
            currentState = requested ? State::held : State::pendingRelease;
        else if (requested)
            currentState = ready ? State::pendingEntry : overflow ? State::oversize : State::waiting;
        else
            currentState = State::live;
    }
    std::array<std::vector<StereoFrame>, 3> slots;
    std::size_t capacity = 0, written = 0, length = 0, barWritten = 0;
    int writing = 0, latest = 1, barSlot = 2, transitionSamples = 1;
    double sampleRate = 48000.0, seamFrames = 96.0, candidateBeats = 0.0, barCandidateBeats = 0.0, durationBeats = 0.0,
           phase = 0.0;
    float amount = 0.0f;
    bool requested = false, recording = false, ready = false, held = false, overflow = false;
    bool barRecording = false, barOverflow = false, seamless = false;
    State currentState = State::live;
};
} // namespace livecut::engine
