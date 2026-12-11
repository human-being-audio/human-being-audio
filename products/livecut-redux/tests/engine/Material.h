// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "engine/AudioHistory.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace livecut::engine::testing {

using Material = StereoFrame (*)(std::int64_t);

namespace detail {
// The source whose table was read last, and the table: the same one for a whole run.
inline Material lastSource = nullptr;
inline std::vector<StereoFrame>* lastTable = nullptr;

inline StereoFrame growMaterial(Material source, std::int64_t frame) {
    // Six minutes at 48 kHz; a frame past it, or before the first, is computed each time.
    constexpr std::int64_t kept = std::int64_t{1} << 24;
    constexpr std::size_t ahead = 1 << 16;
    static std::map<Material, std::vector<StereoFrame>> tables;
    if (frame < 0 || frame >= kept)
        return source(frame);
    lastSource = source;
    lastTable = &tables[source];
    const auto at = static_cast<std::size_t>(frame);
    if (at >= lastTable->size())
        for (auto next = lastTable->size(); next < at + ahead; ++next)
            lastTable->push_back(source(static_cast<std::int64_t>(next)));
    return (*lastTable)[at];
}
} // namespace detail

// A source's frame, computed once a process: a test plays the same frames at every tempo, rate and buffer size, and
// their sines cost more than the table. `source` gives the same frame for the same number every time.
inline StereoFrame material(Material source, std::int64_t frame) {
    if (source == detail::lastSource && static_cast<std::uint64_t>(frame) < detail::lastTable->size())
        return (*detail::lastTable)[static_cast<std::size_t>(frame)];
    return detail::growMaterial(source, frame);
}

// The tempo tests' material: two sines on the left and a cosine on the right.
inline StereoFrame toneFrame(std::int64_t frame) {
    const auto t = static_cast<double>(frame);
    return {static_cast<float>(.6 * std::sin(.031 * t) + .2 * std::sin(.0047 * t)),
            static_cast<float>(.5 * std::cos(.023 * t))};
}

inline StereoFrame tone(std::int64_t frame) { return material(toneFrame, frame); }

} // namespace livecut::engine::testing
