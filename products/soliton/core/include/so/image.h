// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/nonblocking.h>

#include <array>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace so {

struct SpectralImage {
    static constexpr int columns = 128;
    static constexpr int harmonics = 512;
    using Column = std::array<float, harmonics>;

    std::string name;
    std::array<Column, columns> amplitudes{};

    // H1 is at the foot of a picture and the first harmonic of the detected series in a sound.
    float amplitude(int harmonic, float position) const noexcept HBA_NONBLOCKING {
        if (harmonic < 1 || harmonic > harmonics)
            return 0.f;
        const auto h = static_cast<std::size_t>(harmonic - 1);
        if (!(position > 0.f))
            return amplitudes.front()[h];
        if (position >= 1.f)
            return amplitudes.back()[h];
        const float x = position * (columns - 1);
        const auto i = static_cast<std::size_t>(x);
        return amplitudes[i][h] + (x - static_cast<float>(i)) * (amplitudes[i + 1][h] - amplitudes[i][h]);
    }
};

using ImagePtr = std::shared_ptr<const SpectralImage>;

struct ImageResult {
    ImagePtr image;
    std::string error;
};

inline constexpr int kMaxImageSeconds = 8;
inline constexpr int kMaxImagePixels = 16 * 1024 * 1024;

// Analysis and recall run off the audio thread. Only the immutable time columns reach the voices.
ImageResult analyseAudio(std::string name, std::span<const float> samples, double sampleRate);
ImageResult analysePixels(std::string name, std::span<const float> luminance, int width, int height);
std::string serializeImage(const SpectralImage& image);
ImagePtr parseImage(std::string_view data, std::string* error = nullptr);

} // namespace so
