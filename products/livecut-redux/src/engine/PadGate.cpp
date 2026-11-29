// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/PadGate.h"
#include "engine/RealtimeAssert.h"

#include <cassert>
#include <cmath>

namespace livecut::engine
{

void PadGate::prepare (double sampleRate)
{
    assert (std::isfinite (sampleRate) && sampleRate > 0.0);
    fadeSamples = static_cast<std::int64_t>(std::llround(0.005 * sampleRate));
    assert (fadeSamples > 0);
    reset();
}

void PadGate::reset() noexcept HBA_NONBLOCKING {
    resync();
    latch = false;
}

void PadGate::resync() noexcept HBA_NONBLOCKING {
    state = State::closed;
    fadePosition = 0;
    pending.reset();
}

void PadGate::arm() noexcept HBA_NONBLOCKING {
    state = State::armed;
    fadePosition = 0;
    pending.reset();
}

PadGate::Step PadGate::process(const Input& input, double beatsIntoBar,
                               double beatsPerSample) noexcept HBA_NONBLOCKING {
    LC_ASSERT(static_cast<std::size_t>(input.program) < padProgramCount);
    Step step;
    latch = input.hold && (latch || input.touch);
    const bool want = input.alwaysEngaged || input.touch || latch;
    const double h = .5 * beatsPerSample;
    const bool boundary = input.quantize == PadQuantize::beat
        ? std::ceil (beatsIntoBar - h) < beatsIntoBar + h
        : beatsIntoBar < h;

    // Only the current selection may be pending; reselection cancels an older request.
    pending.reset();
    if (input.program != active) {
        if (state == State::closed || boundary)
        {
            active = input.program;
            step.programChanged = true;
        }
        else
            pending = input.program;
    }

    if (state == State::closed)
    {
        if (! want)
            return step;

        state = State::open;
        fadePosition = 0;
    }

    if (want)
    {
        state = State::open;
        if (fadePosition > 0)
            --fadePosition;
    }
    else
    {
        if (state == State::open)
            state = State::armed;
        if (state == State::armed && boundary)
            state = State::fading;
        // A release during the recovery from an earlier fade keeps rising to full gain.
        if (state == State::armed && fadePosition > 0)
            --fadePosition;
        if (state == State::fading)
        {
            ++fadePosition;
            if (fadePosition == fadeSamples)
            {
                state = State::closed;
                pending.reset();
                return step;
            }
        }
    }

    step.gain = 1.f - static_cast<float> (fadePosition) / static_cast<float> (fadeSamples);
    step.idle = false;
    return step;
}

} // namespace livecut::engine
