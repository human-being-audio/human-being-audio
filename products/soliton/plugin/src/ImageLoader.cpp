// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ImageLoader.h"

#include <hba/host/audio_file_loader.h>
#include <hba/host/audio_files.h>
#include <juce_graphics/juce_graphics.h>

#include <algorithm>
#include <array>
#include <exception>
#include <vector>

namespace so {
namespace {
// JUCE's RGB bytes already include opacity. Reading them directly avoids unpremultiplying
// and premultiplying every translucent pixel just to get its Rec. 709 luma.
template <class Pixel> void readLuma(const juce::Image::BitmapData& data, float* out) {
    for (int y = 0; y < data.height; ++y) {
        const auto* row = data.getLinePointer(y);
        for (int x = 0; x < data.width; ++x) {
            const auto* p = row + x * data.pixelStride;
            const int luma = 2126 * p[Pixel::indexR] + 7152 * p[Pixel::indexG] + 722 * p[Pixel::indexB];
            *out++ = static_cast<float>(luma) / 2550000.f;
        }
    }
}
} // namespace

ImageResult loadImage(const juce::File& file) try {
    if (hba::host::isAudioFile(file.getFullPathName().toStdString())) {
        // One extra sample distinguishes an exact fit from a clip that would be truncated.
        const auto audio = hba::host::loadAudioFile(file, {.maxFrames = kMaxImageSeconds * 192000 + 1, .mono = true});
        if (!audio.ok())
            return {nullptr, audio.error};
        return analyseAudio(audio.audio.name, audio.audio.channels.front(), audio.audio.sampleRate);
    }
    if (!file.hasFileExtension("png"))
        return {nullptr, "Choose an audio file or a PNG picture."};

    juce::FileInputStream stream(file);
    if (!stream.openedOk())
        return {nullptr, "The PNG could not be opened."};
    // Core Image reads the entire stream. Allow room for 16-bit RGBA and metadata,
    // then check IHDR before the decoder allocates a bitmap.
    if (stream.getTotalLength() > 160 * 1024 * 1024)
        return {nullptr, "Use a PNG of up to 160 MiB."};
    constexpr std::array<unsigned char, 16> signature{137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
    std::array<unsigned char, 24> header{};
    if (stream.read(header.data(), 24) != 24 || !std::equal(signature.begin(), signature.end(), header.begin()))
        return {nullptr, "The file has no valid PNG header."};
    const auto width = juce::ByteOrder::bigEndianInt(header.data() + 16);
    const auto height = juce::ByteOrder::bigEndianInt(header.data() + 20);
    if (!width || !height || width > kMaxImagePixels / height)
        return {nullptr, "Use a PNG of up to 16 megapixels."};

    if (!stream.setPosition(0))
        return {nullptr, "The PNG could not be read."};
    const auto picture = juce::ImageFileFormat::loadFrom(stream);
    if (!picture.isValid() || picture.getWidth() != static_cast<int>(width) ||
        picture.getHeight() != static_cast<int>(height))
        return {nullptr, "The PNG is damaged or unreadable."};

    const juce::Image::BitmapData data(picture, juce::Image::BitmapData::readOnly);
    std::vector<float> pixels(width * height);
    if (data.pixelFormat == juce::Image::ARGB)
        readLuma<juce::PixelARGB>(data, pixels.data());
    else if (data.pixelFormat == juce::Image::RGB)
        readLuma<juce::PixelRGB>(data, pixels.data());
    else
        return {nullptr, "The PNG did not decode to colour pixels."};
    return analysePixels(file.getFileNameWithoutExtension().toStdString(), pixels, picture.getWidth(),
                         picture.getHeight());
} catch (const std::exception& e) {
    return {nullptr, std::string{"Could not analyse the file. "} + e.what()};
}
} // namespace so
