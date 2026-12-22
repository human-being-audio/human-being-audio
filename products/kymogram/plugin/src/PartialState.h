// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/core/hash.h>
#include <hba/dsp/partial_model.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace vn::partial_state {

using hba::dsp::PartialModel;
inline constexpr int kVersion = 1;

// The cache travels with the audio. A mismatched or unreadable cache costs one fresh analysis on recall.
inline std::uint64_t checksum(const juce::MemoryBlock& audio, const void* data, std::size_t size) {
    return hba::core::Fnv1a{}.bytes(audio.getData(), audio.getSize()).bytes(data, size).value();
}

inline juce::MemoryBlock save(const PartialModel& m, const juce::MemoryBlock& audio) {
    juce::MemoryOutputStream out(m.bytes());
    out.writeInt(kVersion);
    out.writeDouble(m.rate);
    out.writeInt(static_cast<int>(m.frames));
    out.writeInt(m.channels);
    out.writeInt(m.hop);
    out.writeInt(m.reach);
    out.writeInt(m.slots);
    out.writeFloat(m.noiseTopHz);
    out.writeFloat(m.fundamentalHz);
    out.writeFloat(m.referenceHz);
    out.writeInt(static_cast<int>(m.steadyHz.size()));
    out.writeInt(static_cast<int>(m.onsets.size()));
    for (auto at : m.onsets)
        out.writeInt(static_cast<int>(at));
    // Never write the ABI's structs, padding or size_t. The planes are fixed-width little-endian numbers.
    static_assert(std::endian::native == std::endian::little && sizeof(float) == 4,
                  "Convert the Additive planes to little-endian binary32 before writing them on this platform.");
    const auto write = [&out]<class T>(const std::vector<T>& plane) {
        if (!plane.empty())
            out.write(plane.data(), plane.size() * sizeof(T));
    };
    write(m.hz);
    write(m.amp);
    write(m.track);
    write(m.steadyHz);
    write(m.order);
    write(m.noise);
    write(m.coherence);
    write(m.onsetPhase);
    out.writeInt64(std::bit_cast<juce::int64>(checksum(audio, out.getData(), out.getDataSize())));
    return out.getMemoryBlock();
}

inline std::shared_ptr<const PartialModel> restore(const juce::MemoryBlock& bytes, const juce::MemoryBlock& audio,
                                                   double rate, int frames, int channels) {
    if (bytes.getSize() < 60 || channels < 1 || channels > 2 || frames <= 0)
        return {};
    const auto* data = static_cast<const std::uint8_t*>(bytes.getData());
    const auto size = bytes.getSize() - sizeof(std::uint64_t);
    if (juce::ByteOrder::littleEndianInt64(data + size) != checksum(audio, data, size))
        return {};
    juce::MemoryInputStream in(data, size, false);
    if (in.readInt() != kVersion || in.readDouble() != rate || in.readInt() != frames || in.readInt() != channels)
        return {};
    auto m = std::make_shared<PartialModel>();
    m->rate = rate;
    m->frames = static_cast<std::size_t>(frames);
    m->channels = channels;
    m->hop = in.readInt();
    m->reach = in.readInt();
    m->slots = in.readInt();
    m->noiseTopHz = in.readFloat();
    m->fundamentalHz = in.readFloat();
    m->referenceHz = in.readFloat();
    const int tracks = in.readInt();
    const int onsets = in.readInt();
    // 30 seconds at a 5.33 ms hop with onsets no closer than 10 ms apart.
    if (m->hop <= 0 || m->hop > rate || m->reach <= 0 || m->reach > rate || m->slots < 0 ||
        m->slots > hba::dsp::kPartialLimit || !(m->noiseTopHz >= 20000 && m->noiseTopHz <= 25000) ||
        !(m->fundamentalHz >= 0 && m->fundamentalHz <= 25000) || !(m->referenceHz >= 0 && m->referenceHz <= 25000) ||
        tracks < 0 || onsets < 0 || onsets > 4096 || in.getNumBytesRemaining() < 4 * onsets)
        return {};
    // Each onset starts a segment. Reconstruct the indices so no stored offset can address another plane.
    int first = 0, start = 0;
    for (int i = 0; i <= onsets; ++i) {
        const int end = i < onsets ? in.readInt() : frames;
        if (end < start || (i > 0 && end == start) || end > frames)
            return {};
        if (end > start) {
            const int count = 1 + (end - start - 1) / m->hop;
            m->segments.push_back(
                {static_cast<std::size_t>(start), static_cast<std::size_t>(end), first, count, i - 1});
            first += count;
        }
        if (i < onsets)
            m->onsets.push_back(static_cast<std::size_t>(end));
        start = end;
    }
    if (first > 12000 || tracks > first * m->slots)
        return {};
    const auto cells = static_cast<std::size_t>(first * m->slots);
    const auto bands = static_cast<std::size_t>(first * PartialModel::kBands);
    const auto ch = static_cast<std::size_t>(channels);
    const auto read = [&in]<class T>(std::vector<T>& plane, std::size_t n, T low, T high) {
        if (n == 0)
            return true;
        const auto length = static_cast<int>(n * sizeof(T));
        if (in.getNumBytesRemaining() < length)
            return false;
        plane.resize(n);
        return in.read(plane.data(), length) == length &&
               std::ranges::all_of(plane, [&](T x) { return x >= low && x <= high; });
    };
    if (!read(m->hz, cells, 0.f, 25000.f) || !read(m->amp, cells * ch, 0.f, 32.f) ||
        !read(m->track, cells, -1, tracks - 1) || !read(m->steadyHz, static_cast<std::size_t>(tracks), 0.f, 25000.f) ||
        !read(m->order, static_cast<std::size_t>(tracks), std::uint16_t{1}, std::uint16_t{65535}) ||
        !read(m->noise, bands * ch, 0.f, 1024.f) || !read(m->coherence, ch == 2 ? bands : 0, -1.f, 1.f) ||
        !read(m->onsetPhase, static_cast<std::size_t>(onsets * m->slots), -2.f, 2.f) || !in.isExhausted())
        return {};
    return m;
}

} // namespace vn::partial_state
