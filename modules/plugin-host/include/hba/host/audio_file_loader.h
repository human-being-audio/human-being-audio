// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hba::host {

// Rates and channel counts a file's header may claim. Every size the loader allocates follows from them, and a
// product whose engine plays a narrower range of rates checks LoadedAudio::sampleRate itself.
inline constexpr double kMinLoadSampleRate = 8000.0;
inline constexpr double kMaxLoadSampleRate = 768000.0;
inline constexpr unsigned int kMaxLoadChannels = 64;
// No product reads more than this, so a length a header claims beyond it is never allocated.
inline constexpr std::int64_t kMaxLoadFrames = std::int64_t{1} << 25;

struct AudioLoadOptions {
    // At most this much of the file, from its start; 0 sets no limit. When both are set, the shorter applies.
    double maxSeconds = 0.0;
    std::int64_t maxFrames = 0;
    // One channel, the mean of all the file's channels; otherwise two, its first two (a mono file's one twice).
    bool mono = false;
};

struct LoadedAudio {
    std::vector<std::vector<float>> channels; // one when folded to mono, else left and right; every sample finite
    double sampleRate = 0.0;                  // the file's own
    std::string name;                         // the file's name without its extension

    std::size_t frames() const noexcept { return channels.empty() ? 0u : channels.front().size(); }
};

struct AudioLoadResult {
    LoadedAudio audio; // empty unless ok()
    std::string error; // why the file did not load, in words for the player; empty when it did

    bool ok() const noexcept { return error.empty(); }
};

// Decodes the start of an audio file the player dropped or imported (every format JUCE's registerBasicFormats
// reads). Not for the audio thread: it allocates and reads the disk. A sample that is not a finite number reads
// as silence, so a damaged float file never reaches an engine.
inline AudioLoadResult loadAudioFile(const juce::File& file, const AudioLoadOptions& options = {}) {
    const auto fail = [&file](const juce::String& why) {
        return AudioLoadResult{{}, (file.getFileName() + " " + why).toStdString()};
    };
    if (!file.existsAsFile())
        return fail("could not be found.");

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr)
        return fail("is not an audio file that can be read.");

    const double rate = reader->sampleRate;
    if (!std::isfinite(rate) || rate < kMinLoadSampleRate || rate > kMaxLoadSampleRate)
        return fail("has a sample rate of " + juce::String(rate, 0) + " Hz; files from 8 kHz to 768 kHz load.");
    const unsigned int fileChannels = reader->numChannels;
    if (fileChannels == 0u || fileChannels > kMaxLoadChannels)
        return fail("has " + juce::String(fileChannels) + " channels; files with 1 to 64 load.");

    std::int64_t frames = std::min<std::int64_t>(reader->lengthInSamples, kMaxLoadFrames);
    if (options.maxFrames > 0)
        frames = std::min(frames, options.maxFrames);
    if (options.maxSeconds > 0.0)
        frames = std::min(frames, static_cast<std::int64_t>(std::ceil(rate * options.maxSeconds)));
    if (frames <= 0)
        return fail("holds no audio.");

    LoadedAudio audio;
    audio.sampleRate = rate;
    audio.name = file.getFileNameWithoutExtension().toStdString();
    audio.channels.assign(options.mono ? 1u : 2u, std::vector<float>(static_cast<std::size_t>(frames)));

    // Read in pieces, so folding every channel of a long file never holds more than one piece of each.
    constexpr int kPiece = 16384;
    const int readChannels = options.mono ? static_cast<int>(fileChannels) : 2;
    juce::AudioBuffer<float> piece(readChannels, static_cast<int>(std::min<std::int64_t>(frames, kPiece)));
    const auto finite = [](float x) { return std::isfinite(x) ? x : 0.0f; };
    const float invChannels = 1.0f / static_cast<float>(readChannels);
    for (std::int64_t start = 0; start < frames; start += kPiece) {
        const int n = static_cast<int>(std::min<std::int64_t>(kPiece, frames - start));
        if (!reader->read(&piece, 0, n, start, true, true))
            return fail("is damaged: it could not be read to its end.");
        const auto at = static_cast<std::size_t>(start);
        if (options.mono) {
            for (int i = 0; i < n; ++i) {
                float sum = 0.0f;
                for (int ch = 0; ch < readChannels; ++ch)
                    sum += finite(piece.getSample(ch, i));
                audio.channels[0][at + static_cast<std::size_t>(i)] = sum * invChannels;
            }
        } else {
            for (std::size_t ch = 0; ch < 2u; ++ch) {
                const float* src = piece.getReadPointer(static_cast<int>(ch));
                std::transform(src, src + n, audio.channels[ch].begin() + static_cast<std::ptrdiff_t>(at), finite);
            }
        }
    }
    return {std::move(audio), {}};
}

} // namespace hba::host
