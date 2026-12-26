// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Processor.h"
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace kd::kit {
// The pad's role, or a Flex pad's label once it holds a sound, else "Flex 1" to "Flex 3".
juce::String padRole(std::size_t pad, const Labels& labels, bool filled);
// "03 Clap - Clap 12", a legal file name.
juce::String padFileName(std::size_t pad, const Labels& labels, const juce::String& sound);

// The beat's chain once through as a type 0 MIDI file at 960 ticks a quarter, each note held until the next step
// as the beat holds it, on the pads' notes at this tempo: what sounds, on the steps as they play (kd::beatSteps).
std::vector<std::uint8_t> beatMidi(const Beat& beat, const Params& params, std::span<const BeatStep> steps, double bpm);
// The notes beatMidi writes: every step that plays, through the chain, on a pad neither muted nor left out by a solo.
std::size_t beatNotes(const Beat& beat, const Params& params);
// A 32-bit float stereo WAV, so a sound above full scale keeps its peaks, written beside `file` first and then moved
// over it.
bool writeWav(const juce::File& file, std::span<const float> interleaved, double rate);
} // namespace kd::kit
