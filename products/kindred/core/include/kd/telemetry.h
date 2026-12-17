// SPDX-License-Identifier: AGPL-3.0-or-later
// What the sampler reports for the editor once a block, through the processor's TelemetryChannel: plain data in core
// so the editor reads it without linking the engine. The editor's Visuals (ui/include/kd/ui/model.h) are this and the
// processor's meter.
#pragma once

#include "kd/modulation.h"
#include "kd/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <type_traits>

namespace kd {

struct Report {
    // Every parameter as played at the block's last control tick, the routes applied for the pad hit last (the kit's
    // own destinations always play that pad's view of the pad sources).
    std::array<float, kParamCount> played{};
    // Each source's level and each route's send (its source through its response, times its amount, scaled by its
    // via) at that tick, for the pad hit last.
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    // Each Motion modulator: its phase 0..1, what it sends, its time as played and the clock it read (quarter notes:
    // the host's or the kit's for Sync, the hit's for Retrig and Envelope; seconds for Free and Free R).
    std::array<float, kModCount> modPhase{};
    std::array<float, kModCount> modSend{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
    // Each pad's play head as a fraction of its file in the order it plays, -1 while silent, and the loudest sample it
    // sent to its bus over the block.
    std::array<float, kPadCount> padPosition{-1, -1, -1, -1, -1, -1, -1, -1, -1};
    std::array<float, kPadCount> padLevel{};
    // The pad hit last, -1 before any.
    int lastPad = -1;
    // The beat's sounding step and variation, both -1 while it is stopped.
    int step = -1;
    int variation = -1;
    double bpm = 96.0;
    double ppq = 0.0;
    bool sounding = false;
    // The beat plays; it is armed (it may be waiting for the host); it plays locked to the host's transport.
    bool playing = false;
    bool armed = false;
    bool withHost = false;
    bool hostPlaying = false;
};
static_assert(std::is_trivially_copyable_v<Report>, "Report crosses a TelemetryChannel by copy");

} // namespace kd
