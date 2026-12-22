// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A source as the voices read it: samples at their own rate with octave mip levels, its pitch, its slices and,
// for a scan table, its frames. The vault's sources and the player's own sample are the same thing. Built off the
// audio thread, read-only after that.
#pragma once

#include "vn/params.h"

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/sample_view.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace hba::dsp {
struct PartialModel;
}

namespace vn {

inline constexpr int kScanFrames = 64;
inline constexpr int kScanFrameLength = 1024;
inline constexpr int kScanMips = 8;   // frames of 1024 .. 8 samples
inline constexpr int kSampleMips = 4; // full rate .. an eighth
inline constexpr int kOverviewPoints = 2048;
// Beats mode keeps the attacks at up to this many transients a source.
inline constexpr int kMaxOnsets = 64;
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
    // Classic reads the mono fold above. Only a stereo import needs two more planes for the sample engines.
    std::array<std::array<std::vector<float>, kSampleMips>, 2> stereo{};
    std::shared_ptr<const hba::dsp::PartialModel> partials;
    int frames = 0;                           // 0 for a sample, kScanFrames for a scan table
    std::array<int, kMaxSlices + 1> slices{}; // slice starts at mip 0, then the end
    int sliceCount = 0;
    std::array<int, kMaxOnsets> onsets{}; // transients at mip 0, sorted, the first after 0
    int onsetCount = 0;
    // Min and max of each of kOverviewPoints stretches, for the editor's picture of the whole source.
    std::array<float, kOverviewPoints> overviewMin{};
    std::array<float, kOverviewPoints> overviewMax{};
    bool user = false;

    bool scan() const noexcept HBA_NONBLOCKING { return frames > 0; }
    int frameLength(int mip) const noexcept HBA_NONBLOCKING { return kScanFrameLength >> mip; }
    int mipLength(int mip) const noexcept HBA_NONBLOCKING { return length >> mip; }
    double seconds() const noexcept HBA_NONBLOCKING { return rate > 0.0 ? static_cast<double>(length) / rate : 0.0; }
    // Where slice `i` starts and ends, at mip 0.
    int sliceStart(int i) const noexcept HBA_NONBLOCKING {
        return sliceCount <= 0 ? 0 : slices[static_cast<std::size_t>(std::clamp(i, 0, sliceCount - 1))];
    }
    int sliceEnd(int i) const noexcept HBA_NONBLOCKING {
        return sliceCount <= 0 ? length : slices[static_cast<std::size_t>(std::clamp(i, 0, sliceCount - 1) + 1)];
    }
    // The index of the first transient after `pos` (onsetCount when there is none).
    int onsetAfter(double pos) const noexcept HBA_NONBLOCKING {
        const auto* first = onsets.data();
        const auto* last = first + std::clamp(onsetCount, 0, kMaxOnsets);
        return static_cast<int>(
            std::upper_bound(first, last, pos, [](double p, int at) { return p < static_cast<double>(at); }) - first);
    }
};

inline hba::dsp::SampleView sampleView(const SampleData& data) noexcept HBA_NONBLOCKING {
    hba::dsp::SampleView v;
    const bool stereo = !data.stereo[0][0].empty();
    v.channels = stereo ? 2 : 1;
    v.frames = static_cast<std::size_t>(data.length);
    v.rate = data.rate;
    v.pitchHz = static_cast<float>(data.rootHz);
    const auto planes = [&](std::size_t k) noexcept HBA_NONBLOCKING -> std::array<const float*, 2> {
        if (stereo)
            return {data.stereo[0][k].data(), data.stereo[1][k].data()};
        return {data.mips[k].data(), data.mips[k].data()};
    };
    v.channel = planes(0);
    v.levels = std::min(data.mipCount, stereo ? kSampleMips : kScanMips) - 1;
    for (int k = 0; k < v.levels; ++k)
        v.level[static_cast<std::size_t>(k)] = planes(static_cast<std::size_t>(k + 1));
    return v;
}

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

// An empty right plane means mono. A recalled analysis belongs to this exact pair of planes.
std::shared_ptr<SampleData> buildUserSample(std::span<const float> left, std::span<const float> right, double rate,
                                            const std::string& name, ImportReport* report = nullptr,
                                            std::shared_ptr<const hba::dsp::PartialModel> saved = {},
                                            const std::function<bool()>& cancelled = {});

// The detected pitch of a stretch of audio in Hz (YIN), or 0 when it has none.
double detectPitch(std::span<const float> mono, double rate);

// Up to `maxSlices` slice starts on the clearest onsets (always including 0), sorted.
std::vector<int> detectSlices(std::span<const float> mono, double rate, int maxSlices);

// Fills a source's transients from its mip 0: detectSlices' onsets, less the start.
void buildOnsets(SampleData& data);

// Fills a source's overview from its mip 0.
void buildOverview(SampleData& data);

} // namespace vn
