// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Processor.h"
#include <hba/core/preset_json.h>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace kd::kit {
using Names = std::array<juce::String, kPads>;
// The one text a kit is kept in, in a session and in a kit file. A kit file leaves out whether the kit page is
// open; `names` are the sounds' captions, which a missing sound is reported by.
std::string write(const KitState& kit, bool session, const Names& names = {});
// False, and `kit` unchanged, unless the text is a whole, valid kit.
bool read(std::string_view text, KitState& kit, Names* names = nullptr);

// The pad's role, or a Flex pad's label once it holds a sound, else "Flex 1" to "Flex 3".
juce::String padRole(std::size_t pad, const Labels& labels, bool filled);
// "03 Clap - Clap 12", a legal file name.
juce::String padFileName(std::size_t pad, const Labels& labels, const juce::String& sound);

// The beat's chain once through as a type 0 MIDI file at 960 ticks a quarter, each note held until the next step
// as the beat holds it, on the pads' notes at this tempo and swing.
std::vector<std::uint8_t> beatMidi(const Beat& beat, float swing, double bpm);
// The notes beatMidi writes: every step that plays, through the chain.
std::size_t beatNotes(const Beat& beat);
// One chain pass of the beat as an offline sampler plays the bank `audio` was rendered into, after one pass
// that lets every tail reach the loop's start: interleaved stereo at `rate`, without the output level.
std::vector<float> renderBeat(const KitAudio& audio, const SoundKeys& keys, const Params& params, const Beat& beat,
                              double bpm, double rate);
// A 24-bit stereo WAV, written beside `file` first and then moved over it.
bool writeWav24(const juce::File& file, std::span<const float> interleaved, double rate);
} // namespace kd::kit
