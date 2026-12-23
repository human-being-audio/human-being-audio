// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What a dropped audio file becomes: the samples the User WAV table is built from, which the session keeps.
#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace vl {

inline constexpr std::size_t kUserWavFrames = 32;
inline constexpr std::size_t kUserWavFrameSamples = 512;
inline constexpr std::size_t kMaxUserWavSamples = kUserWavFrames * kUserWavFrameSamples;

struct UserWav {
    std::vector<float> samples; // at most kMaxUserWavSamples
    // Every frame is one whole cycle, as a wavetable file's are; otherwise a recording the engine cuts into frames.
    bool cycles = false;
};

// How many samples each cycle of a wavetable file has, or 0 where `mono` is a recording. `clm` is the text of the
// file's `clm ` chunk, empty where it has none: "<!>2048 ..." marks a wavetable and names its cycle.
//
// A file without the chunk is one when it is 2 to 256 whole cycles of 2048 samples, the cycles close on themselves
// and neighbours are alike. Closing: the steps from each cycle's end back to its own start are, together, no more than
// a tenth larger than the cycle's largest step or the step on into the next cycle, whichever is larger. A recording
// runs smoothly on into the next 2048 samples and jumps going back. Alike: the median correlation of neighbours is at
// least a half, which noise, whose steps are all large, does not reach. Of 402 wavetable files without the chunk this
// takes 401, and of 3861 recordings trimmed to whole cycles 75.
std::size_t wavetableCycle(std::span<const float> mono, std::string_view clm);

// A wavetable's cycles as 32 frames spread evenly over them: every one, each frame between its two neighbours, where
// there are 32 or fewer, else the nearest 32. Each keeps the harmonics 512 samples hold.
UserWav userWavFromCycles(std::span<const float> mono, std::size_t cycle);

// A recording as at most 16,384 samples, low-passed first where it is longer.
UserWav userWavFromRecording(std::span<const float> mono);

} // namespace vl
