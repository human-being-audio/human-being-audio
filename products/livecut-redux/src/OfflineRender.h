// SPDX-License-Identifier: GPL-3.0-or-later
// A preset played through the engine off the audio thread, for the library's prints and Mutate's level: a synthetic
// break from bar 0 at a fixed tempo, cut by the Cutter with the modulation runtime answering it (Live mode, Play:
// Always) or, in a Pads preset, by its default pad with no key held, through the output stage. Not real time: it
// allocates.
#pragma once

#include <lc/preset.h>

#include <cstdint>
#include <vector>

namespace livecut {

struct OfflineAudio {
    std::vector<float> left, right;
};

// A drum break, `bars` bars of 4/4 at `bpm` (kick, snare and hats), deterministic.
OfflineAudio syntheticBreak(double sampleRate, double bpm, int bars);

OfflineAudio renderPresetOffline(const lc::PresetData& preset, double sampleRate, double bpm, int bars);

// A key for everything a preset plays with: its parameters, routes (maps included) and curves.
std::uint64_t presetKey(const lc::PresetData& preset);

} // namespace livecut
