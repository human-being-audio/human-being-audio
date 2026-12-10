// SPDX-License-Identifier: AGPL-3.0-or-later
// A source as the voices read it: mono samples at their own rate with octave mip levels, its pitch, its slices and,
// for a scan table, its frames. The vault's sources and the player's own sample are the same thing. Built off the
// audio thread, read-only after that.
#pragma once

#include "vn/nonblocking.h"
#include "vn/params.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vn {

inline constexpr int kScanFrames = 64;
inline constexpr int kScanFrameLength = 1024;
inline constexpr int kScanMips = 8;   // frames of 1024 .. 8 samples
inline constexpr int kSampleMips = 4; // full rate .. an eighth
inline constexpr int kOverviewPoints = 512;
// The longest sample the player can load, in seconds at its own rate.
inline constexpr double kMaxImportSeconds = 30.0;

struct SampleData {
    std::string name;
    double rate = 32000.0;   // samples per second at mip 0
    double rootHz = 261.626; // the pitch it plays at its own rate
    int length = 0;          // samples at mip 0
    int mipCount = 1;
    // Mip k holds length >> k samples, band-limited below its own Nyquist. A scan table's mips are its frames, one
    // after another, each frame (kScanFrameLength >> k) long.
    std::array<std::vector<float>, kScanMips> mips{};
    int frames = 0;                           // 0 for a sample, kScanFrames for a scan table
    std::array<int, kMaxSlices + 1> slices{}; // slice starts at mip 0, then the end
    int sliceCount = 0;
    // Min and max of each of kOverviewPoints stretches, for the editor's picture of the whole source.
    std::array<float, kOverviewPoints> overviewMin{};
    std::array<float, kOverviewPoints> overviewMax{};
    bool user = false;

    bool scan() const noexcept VN_NONBLOCKING { return frames > 0; }
    int frameLength(int mip) const noexcept VN_NONBLOCKING { return kScanFrameLength >> mip; }
    int mipLength(int mip) const noexcept VN_NONBLOCKING { return length >> mip; }
    double seconds() const noexcept VN_NONBLOCKING { return rate > 0.0 ? static_cast<double>(length) / rate : 0.0; }
    // Where slice `i` starts and ends, at mip 0.
    int sliceStart(int i) const noexcept VN_NONBLOCKING {
        return sliceCount <= 0 ? 0 : slices[static_cast<std::size_t>(std::clamp(i, 0, sliceCount - 1))];
    }
    int sliceEnd(int i) const noexcept VN_NONBLOCKING {
        return sliceCount <= 0 ? length : slices[static_cast<std::size_t>(std::clamp(i, 0, sliceCount - 1) + 1)];
    }
};

// The vault: the twelve scan tables then the twelve samples, in the Source list's order. Built on first use.
const std::array<std::shared_ptr<const SampleData>, kVaultCount>& vault();

// What the analysis of a loaded file found, alongside the source it made.
struct ImportReport {
    double detectedHz = 0.0; // 0 when no steady pitch was found
    int slices = 0;
    double peakDb = 0.0;    // the file's own peak, before it was raised to the house level
    bool truncated = false; // longer than kMaxImportSeconds
};

// The player's own sample from mono audio at `rate`: DC removed, the peak set to -1 dBFS, its pitch detected (or
// middle C when it has none), up to sixteen slices placed on its transients, and the mips built. Not real-time.
std::shared_ptr<SampleData> buildUserSample(std::span<const float> mono, double rate, const std::string& name,
                                            ImportReport* report = nullptr);

// The detected pitch of a stretch of audio in Hz (YIN), or 0 when it has none.
double detectPitch(std::span<const float> mono, double rate);

// Up to `maxSlices` slice starts on the clearest onsets (always including 0), sorted.
std::vector<int> detectSlices(std::span<const float> mono, double rate, int maxSlices);

// Fills a source's overview from its mip 0.
void buildOverview(SampleData& data);

} // namespace vn
