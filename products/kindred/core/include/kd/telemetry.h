// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the sampler reports for the editor once a block, through the processor's TelemetryChannel: plain data in core
// so the editor reads it without linking the engine. The editor's Visuals (ui/include/kd/ui/model.h) are this and the
// processor's meter.
#pragma once

#include "kd/modulation.h"
#include "kd/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace kd {

// A grain a Granular pad plays, from its engine's report, at the sample it sounded last: where it read as a fraction of
// the file as it lies, the seconds of file left in its window from there (negative where it reads toward the file's
// start, as a reversed pad's do), the gain it sounded at (0..1: its window, less where a crossing, a cut or a stop
// fades it), where it was in its window (0 at its birth, 1 at its end), its window's Taper and its tap (0: the head's
// own stream).
struct GrainMark {
    float at = 0, seconds = 0, level = 0, age = 0;
    std::uint8_t taper = 0, tap = 0;
};
// The most a pad reports: the engine's own report holds the loudest this many.
inline constexpr std::size_t kReportGrains = 64;
// Granular's most taps (hba::dsp::kGrainMaxTaps).
inline constexpr std::size_t kReportTaps = 8;
// The bands of Spectral's report (hba::dsp::SpectralEngine::kReportBands, reportHz).
inline constexpr std::size_t kReportBands = 48;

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
    // Each pad's play head as a fraction of its file as it lies, whichever way it plays, -1 while silent, and the
    // loudest sample it sent to its bus over the block.
    std::array<float, kPadCount> padPosition{-1, -1, -1, -1, -1, -1, -1, -1, -1};
    std::array<float, kPadCount> padLevel{};
    // The grains each pad's newest hit plays while Granular plays it: the first grainCount of each row.
    std::array<std::array<GrainMark, kReportGrains>, kPadCount> grains{};
    std::array<std::uint8_t, kPadCount> grainCount{};
    // The share of its grains each tap of that hit lays (hba::dsp::grainTapShare, of the Density it asks): 1 where it
    // lays every grain and for a tap that has not started yet, less as the voice's budget thins it, 0 where only its
    // attacks sound and past Taps. Every tap 1 while the pad plays no Granular hit.
    std::array<std::array<float, kReportTaps>, kPadCount> tapShare{};
    // The newest frame each pad's newest hit sounds while Spectral plays it, dB re a full-scale sine in each band;
    // spectralLive marks the pads it is for.
    std::array<std::array<float, kReportBands>, kPadCount> spectralLevel{};
    std::array<bool, kPadCount> spectralLive{};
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
