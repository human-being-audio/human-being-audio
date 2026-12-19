// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "tf/params.h"
#include <hba/dsp/curve.h>
#include <array>
#include <cstdint>

namespace tf {
struct Articulation {
    float jaw = .5f, tongue = .5f, breath = 0.f, level = 1.f;
};
using Fseq = std::array<hba::dsp::Curve, 4>;
inline constexpr std::array<std::string_view, 4> kLanes{"Jaw", "Tongue", "Breath", "Level"};
inline double sequenceBeats(int choice) noexcept HBA_NONBLOCKING {
    return .5 * static_cast<double>(1 << std::clamp(choice, 0, 5));
}

template <std::size_t N> inline Fseq phraseCurves(const std::array<Articulation, N>& frames) {
    static_assert(N > 0 && N <= hba::dsp::kMaxCurvePoints);
    Fseq seq{};
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& a = frames[i];
        const std::array v{a.jaw, a.tongue, a.breath, a.level};
        for (std::size_t l = 0; l < seq.size(); ++l) {
            seq[l].count = static_cast<int>(N);
            seq[l].points[i] = {static_cast<float>(i) / static_cast<float>(N), 2.f * v[l] - 1.f, 0.f,
                                hba::dsp::Segment::smooth};
        }
    }
    return seq;
}

struct Capture {
    std::array<Articulation, 64> frames{};
    std::uint64_t filled = 0;
    int previous = -1;
    void clear() noexcept HBA_NONBLOCKING {
        filled = 0;
        previous = -1;
    }
    void record(double phase, Articulation live) noexcept HBA_NONBLOCKING {
        const auto cell = static_cast<std::size_t>(std::clamp(phase * 64., 0., 63.));
        auto& target = frames[cell];
        if (previous != static_cast<int>(cell)) {
            target = live;
            previous = static_cast<int>(cell);
            filled |= std::uint64_t{1} << cell;
            return;
        }
        // Keep short plosives even if they fall between two frame boundaries.
        target.breath = std::max(live.breath, target.breath);
        if (live.level > target.level) {
            target.jaw = live.jaw;
            target.tongue = live.tongue;
            target.level = live.level;
        }
    }
    bool ready() const noexcept { return filled == UINT64_MAX; }
    bool audible() const noexcept {
        for (const auto frame : frames)
            if (frame.level > .01f)
                return true;
        return false;
    }
    Fseq curves() const { return phraseCurves(frames); }
};
inline Fseq defaultFseq() {
    constexpr std::array<Articulation, 8> vowels{{{.08f, .09f, .14f, .75f},
                                                  {.95f, .24f, .02f, 1.f},
                                                  {.52f, .73f, .04f, .85f},
                                                  {.07f, .95f, .12f, .72f},
                                                  {.14f, .25f, .64f, .5f},
                                                  {.53f, .03f, 0.f, 1.f},
                                                  {.9f, .3f, .08f, 1.f},
                                                  {.12f, .1f, 0.f, .62f}}};
    return phraseCurves(vowels);
}

inline Articulation articulate(const Params& p, const Fseq& seq, double phase,
                               Articulation live) noexcept HBA_NONBLOCKING {
    const float depth = p[ParamId::sequence], sc = p[ParamId::follow];
    const bool once = p.choice(ParamId::seqMode) == static_cast<int>(SequenceMode::once);
    auto move = [&](std::size_t i, float initial, float heard) noexcept HBA_NONBLOCKING {
        const auto value = depth > 0.f ? .5f + .5f * (once ? hba::dsp::evaluateOneShot(seq[i], phase)
                                                           : hba::dsp::evaluate(seq[i], phase))
                                       : initial;
        const auto drawn = initial + (value - initial) * depth;
        return std::clamp(drawn + (heard - drawn) * sc, 0.f, 1.f);
    };
    return {move(0, p[ParamId::jaw], live.jaw), move(1, p[ParamId::tongue], live.tongue),
            move(2, p[ParamId::breath], live.breath), move(3, 1.f, live.level)};
}
} // namespace tf
