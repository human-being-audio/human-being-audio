// SPDX-License-Identifier: GPL-3.0-or-later
// Shared spec-compliant 32-bit IEEE float WAV writer (18-byte fmt + fact chunk + UTF-8 path), and a reader for the
// WAV files the tools take in.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hba::core {

namespace detail {
inline void writeLe16(std::ofstream& out, std::uint16_t v) {
    const char bytes[2] = {static_cast<char>(v & 0xFFu), static_cast<char>((v >> 8u) & 0xFFu)};
    out.write(bytes, 2);
}

inline void writeLe32(std::ofstream& out, std::uint32_t v) {
    const char bytes[4] = {static_cast<char>(v & 0xFFu), static_cast<char>((v >> 8u) & 0xFFu),
                           static_cast<char>((v >> 16u) & 0xFFu), static_cast<char>((v >> 24u) & 0xFFu)};
    out.write(bytes, 4);
}

inline std::filesystem::path pathFromUtf8(std::string_view utf8Path) {
    std::u8string u8Path;
    u8Path.reserve(utf8Path.size());
    for (char c : utf8Path)
        u8Path.push_back(static_cast<char8_t>(static_cast<unsigned char>(c)));
    return std::filesystem::path(u8Path);
}
} // namespace detail

inline bool writeWavFloat(std::string_view utf8Path, std::span<const float> interleaved, int channels, int sampleRate) {
    if (utf8Path.empty() || channels <= 0 || channels > 16383 || sampleRate <= 0)
        return false;
    const auto ch = static_cast<std::uint16_t>(channels);
    const auto sr = static_cast<std::uint32_t>(sampleRate);
    const std::size_t frameCount = interleaved.size() / static_cast<std::size_t>(ch);
    constexpr std::uint32_t kHeaderPayload = 4u + (8u + 18u) + (8u + 4u) + 8u;
    const std::size_t maxDataBytes = std::numeric_limits<std::uint32_t>::max() - kHeaderPayload;
    const std::size_t blockAlignSz = static_cast<std::size_t>(ch) * sizeof(float);
    if (frameCount > maxDataBytes / blockAlignSz ||
        static_cast<std::uint64_t>(sr) * static_cast<std::uint64_t>(blockAlignSz) >
            std::numeric_limits<std::uint32_t>::max())
        return false;
    const auto frames = static_cast<std::uint32_t>(frameCount);
    const auto dataBytes = static_cast<std::uint32_t>(frameCount * blockAlignSz);
    const auto blockAlign = static_cast<std::uint16_t>(blockAlignSz);
    const auto byteRate = sr * static_cast<std::uint32_t>(blockAlign);

    // RIFF header + 18-byte IEEE float fmt (cbSize=0) + mandatory 4-byte fact chunk + data chunk.
    const std::uint32_t riffSize = kHeaderPayload + dataBytes;

    std::ofstream out(detail::pathFromUtf8(utf8Path), std::ios::binary);
    if (!out)
        return false;

    out.write("RIFF", 4);
    detail::writeLe32(out, riffSize);
    out.write("WAVE", 4);

    out.write("fmt ", 4);
    detail::writeLe32(out, 18u);
    detail::writeLe16(out, 3u); // WAVE_FORMAT_IEEE_FLOAT
    detail::writeLe16(out, ch);
    detail::writeLe32(out, sr);
    detail::writeLe32(out, byteRate);
    detail::writeLe16(out, blockAlign);
    detail::writeLe16(out, 32u);
    detail::writeLe16(out, 0u); // cbSize = 0

    out.write("fact", 4);
    detail::writeLe32(out, 4u);
    detail::writeLe32(out, frames);

    out.write("data", 4);
    detail::writeLe32(out, dataBytes);
    if (dataBytes > 0u)
        out.write(reinterpret_cast<const char*>(interleaved.data()), static_cast<std::streamsize>(dataBytes));
    out.close();
    return out.good();
}

// A WAV file's samples, interleaved, as floats.
struct WavData {
    std::vector<float> interleaved;
    int channels = 0;
    int sampleRate = 0;
};

// Reads 16- or 24-bit PCM or 32-bit float, plain or WAVE_FORMAT_EXTENSIBLE. nullopt for a missing file, any other
// format, or a "data" chunk with no "fmt " before it.
inline std::optional<WavData> readWav(std::string_view utf8Path) {
    std::ifstream in(detail::pathFromUtf8(utf8Path), std::ios::binary);
    if (!in)
        return std::nullopt;
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto u16 = [&](std::size_t at) {
        return static_cast<std::uint32_t>(bytes[at]) | (static_cast<std::uint32_t>(bytes[at + 1]) << 8u);
    };
    const auto u32 = [&](std::size_t at) { return u16(at) | (u16(at + 2) << 16u); };
    if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
        return std::nullopt;
    WavData wav;
    std::uint32_t format = 0, bits = 0;
    for (std::size_t at = 12; at + 8 <= bytes.size();) {
        const std::size_t size = u32(at + 4);
        const std::size_t body = at + 8;
        if (std::memcmp(bytes.data() + at, "fmt ", 4) == 0 && body + 16 <= bytes.size()) {
            format = u16(body);
            wav.channels = static_cast<int>(u16(body + 2));
            wav.sampleRate = static_cast<int>(u32(body + 4));
            bits = u16(body + 14);
            if (format == 0xFFFEu && body + 26 <= bytes.size())
                format = u16(body + 24); // the sub-format's first two bytes are its format code
        } else if (std::memcmp(bytes.data() + at, "data", 4) == 0) {
            const bool readable = (format == 1u && (bits == 16u || bits == 24u)) || (format == 3u && bits == 32u);
            if (!readable || wav.channels <= 0 || wav.sampleRate <= 0)
                return std::nullopt;
            const std::size_t width = bits / 8u;
            const std::size_t channels = static_cast<std::size_t>(wav.channels);
            const std::size_t frames = std::min(size, bytes.size() - body) / (width * channels);
            wav.interleaved.resize(frames * channels);
            for (std::size_t i = 0; i < wav.interleaved.size(); ++i) {
                const std::size_t p = body + i * width;
                if (bits == 32u) {
                    const std::uint32_t v = u32(p);
                    std::memcpy(&wav.interleaved[i], &v, sizeof(float));
                } else if (bits == 16u) {
                    wav.interleaved[i] = static_cast<float>(static_cast<std::int16_t>(u16(p))) / 32768.0f;
                } else {
                    const std::uint32_t v = u16(p) | (static_cast<std::uint32_t>(bytes[p + 2]) << 16u);
                    wav.interleaved[i] = static_cast<float>(static_cast<std::int32_t>(v << 8u) >> 8) / 8388608.0f;
                }
            }
            return wav;
        }
        at = body + size + (size & 1u);
    }
    return std::nullopt;
}

} // namespace hba::core
