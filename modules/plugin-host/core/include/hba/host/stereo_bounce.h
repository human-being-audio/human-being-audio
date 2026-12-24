// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

namespace hba::host {

struct BounceBlock {
    int start;
    int frames; // A slice or another event inside the block can shorten it.
    double ppq;
    float* left;
    float* right;
};

struct BounceTail {
    double limit;
    double fade;
    double cutFade;
};

// A dragged-out file has an integer frame rate. The engine, beat clock and WAV header must agree on it.
class StereoBounce {
  public:
    static constexpr int blockSize = 256;
    static int rate(double hz, int minimum = 8000) {
        return static_cast<int>(
            std::lround(std::clamp(std::isfinite(hz) ? hz : 48000., static_cast<double>(minimum), 192000.)));
    }

    StereoBounce(double hz, double tempo, int minimum = 8000)
        : sampleRate(rate(hz, minimum)), bpm(std::clamp(std::isfinite(tempo) ? tempo : 120., 20., 400.)) {}

    const int sampleRate;
    const double bpm;

    int framesForBeats(double beats) const { return frames(beats * 60. / bpm); }
    int chordFrames() const { return frames(std::clamp(4. * 60. / bpm, 1.5, 3.)); }

    template <class Cancel, class Play>
    std::vector<float> render(int count, const Cancel& cancelled, const Play& play) const {
        std::vector<float> audio;
        if (!append(audio, count, cancelled, play))
            return {};
        return audio;
    }

    // Ask for decay only at note-off. A synced delay has to see the transport before it knows its length.
    template <class Cancel, class Play, class Release>
    std::vector<float> renderHeld(int hold, BounceTail tail, const Cancel& cancelled, const Play& play,
                                  const Release& release) const {
        return renderHeld(hold, 0., tail, cancelled, play, release, [] { return false; });
    }

    // For notes that outlast their keys: the tail starts once `sounding` says none plays, or after `playOn` seconds.
    template <class Cancel, class Play, class Release, class Sounding>
    std::vector<float> renderHeld(int hold, double playOn, BounceTail tail, const Cancel& cancelled, const Play& play,
                                  const Release& release, const Sounding& sounding) const {
        auto audio = render(hold, cancelled, play);
        if (audio.empty())
            return {};
        const double seconds = release();
        if (std::isnan(seconds))
            return {};
        for (int left = frames(playOn); left > 0 && sounding(); left -= blockSize)
            if (!append(audio, std::min(left, blockSize), cancelled, play))
                return {};
        const bool cut = seconds > tail.limit || sounding();
        if (!append(audio, frames(std::clamp(seconds, 0., tail.limit)), cancelled, play))
            return {};
        fadeOut(audio, cut ? tail.cutFade : tail.fade);
        return audio;
    }

    void fadeOut(std::vector<float>& audio, double seconds) const {
        const int total = static_cast<int>(audio.size() / 2);
        const int count = std::min(total, frames(seconds));
        for (int i = 0; i < count; ++i) {
            const double gain = 0.5 * (1.0 + std::cos(std::numbers::pi * (i + 1) / count));
            const auto frame = static_cast<std::size_t>(total - count + i);
            audio[frame * 2] = static_cast<float>(audio[frame * 2] * gain);
            audio[frame * 2 + 1] = static_cast<float>(audio[frame * 2 + 1] * gain);
        }
    }

  private:
    int frames(double seconds) const { return static_cast<int>(std::llround(seconds * sampleRate)); }

    template <class Cancel, class Play>
    bool append(std::vector<float>& audio, int count, const Cancel& cancelled, const Play& play) const {
        std::array<float, blockSize> left{}, right{};
        int pos = static_cast<int>(audio.size() / 2);
        if (count < 0 || count > std::numeric_limits<int>::max() - pos)
            return false;
        const int end = pos + count;
        const double beatsPerSample = (bpm / 60.) / sampleRate;
        if (cancelled())
            return false;
        audio.resize(static_cast<std::size_t>(end) * 2);
        while (pos < end) {
            const int available = std::min(blockSize, end - pos);
            BounceBlock block{pos, available, pos * beatsPerSample, left.data(), right.data()};
            play(block);
            if (block.frames <= 0 || block.frames > available)
                return false;
            for (int i = 0; i < block.frames; ++i) {
                const auto index = static_cast<std::size_t>(pos + i) * 2;
                audio[index] = left[static_cast<std::size_t>(i)];
                audio[index + 1] = right[static_cast<std::size_t>(i)];
            }
            pos += block.frames;
            if (cancelled())
                return false;
        }
        return true;
    }
};

} // namespace hba::host
