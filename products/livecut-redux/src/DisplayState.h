// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "engine/Cutter.h"
#include "engine/Fracture.h"
#include "engine/WetHold.h"
#include "spectral/SpectralStage.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace livecut
{

// The processor's status, beside the editor's telemetry (lc::Telemetry): the stream, Hold, Studio's transforms,
// the readers, the resonator and the spectral engine, for status text and tests. The audio thread writes it at
// the end of every block. Each field is atomic on its own, so a read may mix neighbouring blocks, which a status
// line can tolerate.
struct DisplayState {
    enum class Status
    {
        waitingForHost, // the host is stopped or doesn't report its transport
        barTooLong,     // bars last longer than the cutter can record
        startingSoon,   // playing, waiting for the next unit to start cutting
        cutting,
        planOverflow,
        sourceUnavailable,
        filling,
        preparationError,
        streamError
    };

    std::atomic<Status> status { Status::waitingForHost };
    std::atomic<engine::WetHold::State> hold { engine::WetHold::State::live };
    std::atomic<int> phraseBars { 0 };
    std::atomic<int> unitsPerBar { 8 };
    std::atomic<double> blockStart { 0.0 }; // units into the phrase
    std::atomic<double> blockEnd { 0.0 };
    std::atomic<double> position { 0.0 };
    std::atomic<double> beat { 0.0 };  // the host's own place, in quarter notes, when `position` was taken
    std::atomic<double> bpm { 120.0 }; // and its tempo, in quarter notes a minute
    std::atomic<double> beatsPerBar{4.0}; // and its meter, in quarter notes a bar (3.5 in 7/8)
    using TransformReason = engine::Cutter::TransformReason;
    std::atomic<TransformReason> transformReason { TransformReason::off };
    std::atomic<std::uint64_t> transformEligible { 0 }, attackApplied { 0 }, reverseApplied { 0 }, transformIneligible { 0 };

    std::atomic<engine::FractureProcedure> fractureFamily { engine::FractureProcedure::classic };
    std::atomic<engine::FractureState> fractureState { engine::FractureState::off };
    std::atomic<int> fractureVoices { 0 };
    std::atomic<double> fractureTapeSpeed { 0.0 };

    std::atomic<engine::Resonator::State> resonatorState { engine::Resonator::State::ready };
    std::atomic<bool> resonatorRetuning { false }, resonatorPending { false }, effectRouteTransition { false };
    std::atomic<engine::EffectRoute> effectRoute { engine::EffectRoute::impactResonatorFrequency };
    std::atomic<engine::EffectRoute> requestedEffectRoute { engine::EffectRoute::impactResonatorFrequency };

    std::atomic<spectral::Availability> spectralAvailability { spectral::Availability::disabled };
    std::atomic<spectral::Fault> spectralFault { spectral::Fault::none };
    std::atomic<bool> spectralConfigured { false };
    std::atomic<int> spectralFftSize { 0 }, spectralHop { 0 }, spectralDelay { 0 };

    static_assert (std::atomic<Status>::is_always_lock_free);
    static_assert (std::atomic<double>::is_always_lock_free);
    static_assert(std::atomic<float>::is_always_lock_free);
};

} // namespace livecut
