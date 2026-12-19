// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include <hba/dsp/nonblocking.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace afterbar {
struct ClickSettings {
    enum Mode { off, count, soft, on };
    Mode mode = off;
    int bars = 1;
    bool operator==(const ClickSettings&) const = default;
    bool valid() const { return mode >= off && mode <= on && bars >= 0 && bars <= 2 && (bars || mode != count); }
};
static_assert(std::atomic<ClickSettings>::is_always_lock_free);

// One block on the owning transport. Preview wraps at its exact integer sample
// boundary. Capture and continuous MIDI use absolute, unrounded beat spacing.
struct BeatWindow {
    int64_t frame{};
    double spacing{};
    int beats{};
    int64_t end{};
    bool loop{};
    int64_t recordingStart{};
};

class ClickTrack {
    static constexpr float accentLevel = .21f, overtone = .25f;
    std::array<std::vector<float>, 2> sounds;

  public:
    std::atomic<ClickSettings> settings{};
    void prepare(double rate) {
        if (!(rate >= 8000 && std::isfinite(rate))) {
            sounds = {};
            return;
        }
        for (int accent = 0; accent < 2; ++accent) {
            auto& sound = sounds[size_t(accent)];
            sound.resize(size_t(std::round(rate * .030)));
            for (size_t i = 0; i < sound.size(); ++i) {
                double t = double(i) / rate;
                double phase = 6.283185307179586 * ((accent ? 1560. : 1040.) * t + .18 * (1. - std::exp(-850. * t)));
                double env = std::min(1., t * 5000.) * std::exp(-190. * t) * std::min(1., (.03 - t) * 250.);
                sound[i] = float((accent ? accentLevel : .145f) * env *
                                 (std::sin(phase) + overtone * std::sin(2.18 * phase) * std::exp(-360. * t)));
            }
        }
    }
    void process(BeatWindow clock, float* left, float* right, int frames) const noexcept HBA_NONBLOCKING {
        auto mode = settings.load(std::memory_order_relaxed).mode;
        if (mode == ClickSettings::off || clock.end <= 0)
            return;
        if (mode == ClickSettings::count)
            clock.end = clock.recordingStart;
        const float gain = mode == ClickSettings::soft ? .4f : 1.f;
        // Intersect clicks with the block, so a seek, stop or cancel needs no queued tail.
        for (int offset = 0; offset < frames && clock.frame < clock.end;) {
            const int n = int(std::min<int64_t>(frames - offset, clock.end - clock.frame));
            for (auto beat = int64_t(std::floor(double(clock.frame) / clock.spacing));; ++beat) {
                const auto start = int64_t(std::round(double(beat) * clock.spacing)) - clock.frame;
                if (start >= n)
                    break;
                const auto& sound = sounds[beat % clock.beats == 0];
                for (int i = int(std::max<int64_t>(0, start)); i < n && i - start < int64_t(sound.size()); ++i) {
                    // Preserve the preview. Ease the click down together on both sides of loud stereo peaks.
                    const auto peak = std::max(std::abs(left[offset + i]), right ? std::abs(right[offset + i]) : 0.f);
                    constexpr float bound = accentLevel * (1.f + overtone);
                    const float room = std::clamp((1.f - peak) / bound, 0.f, gain);
                    const float value = room * sound[size_t(i - start)];
                    left[offset + i] += value;
                    if (right)
                        right[offset + i] += value;
                }
            }
            offset += n;
            clock.frame += n;
            if (clock.loop && clock.frame == clock.end)
                clock.frame = 0;
        }
    }
};
} // namespace afterbar
