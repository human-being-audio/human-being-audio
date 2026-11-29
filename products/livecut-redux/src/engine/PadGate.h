// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "engine/PadPrograms.h"
#include "hba/dsp/nonblocking.h"

#include <cstdint>
#include <optional>

namespace livecut::engine
{

enum class PadQuantize { beat, bar };

class PadGate
{
public:
    struct Input
    {
        bool alwaysEngaged = false, touch = false, hold = false;
        PadProgram program = PadProgram::cut; // one of the eight
        PadQuantize quantize = PadQuantize::beat;
    };

    struct Step
    {
        float gain = 0.0f;
        bool idle = true;
        bool programChanged = false;
    };

    void prepare (double sampleRate);
    // The full reset at preparation: nothing latched, nothing pending, closed.
    void reset() noexcept HBA_NONBLOCKING;
    // The transport moved or stopped: closes the gate and drops any release
    // or pending switch, but keeps a latched Hold and the active program, so
    // the next process() reopens at once when Hold is still on.
    void resync() noexcept HBA_NONBLOCKING;
    // A switch from Classic over cuts in progress: an armed release at full
    // gain, as if a finger had just lifted, so the cuts carry on to the
    // boundary and fade rather than cutting to the input.
    void arm() noexcept HBA_NONBLOCKING;
    // beatsIntoBar must be normalised to [-h, beatsPerBar - h), where h = .5 *
    // beatsPerSample, as returned by Cutter::renderPosition(), so a bar line
    // is always near zero whatever the meter.
    Step process(const Input&, double beatsIntoBar, double beatsPerSample) noexcept HBA_NONBLOCKING;

    PadProgram activeProgram() const noexcept HBA_NONBLOCKING { return active; }
    std::optional<PadProgram> pendingProgram() const noexcept HBA_NONBLOCKING { return pending; }
    // Remains engaged through an armed release and all nonzero fade samples.
    bool engaged() const noexcept HBA_NONBLOCKING { return state != State::closed; }
    // Touched or latched: engaged, and neither releasing nor fading.
    bool open() const noexcept HBA_NONBLOCKING { return state == State::open; }

  private:
    enum class State { closed, open, armed, fading };
    State state = State::closed;
    bool latch = false;
    std::int64_t fadeSamples = 1, fadePosition = 0;
    PadProgram active = PadProgram::cut;
    std::optional<PadProgram> pending;
};

} // namespace livecut::engine
