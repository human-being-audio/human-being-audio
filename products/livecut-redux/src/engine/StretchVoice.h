// SPDX-License-Identifier: GPL-3.0-or-later
//
// One cut read at its own speed and its own pitch. The studio's granular engine plays each hit's first milliseconds
// as they were recorded, at the cut's pitch, and lines grains up to fill the time between hits.

#pragma once

#include "engine/AudioHistory.h"

#include <hba/dsp/grain_engine.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

namespace livecut::engine {

class StretchVoice {
  public:
    struct Read {
        SourceRegion source{};
        double from = 0.0;       // where the cut starts, in frames into the source
        double speed = 1.0;      // source frames an output frame: negative reads backward
        double pitchRatio = 1.0; // 1 keeps the recorded pitch
        bool live = false;       // it starts on the frame being recorded
    };

    // `capacity` is the longest source a cut reads, in frames.
    void prepare(double newSampleRate, int capacity) {
        sampleRate = newSampleRate;
        engine.prepare(sampleRate);
        growth = frames(hba::dsp::kOnsetCellSeconds);
        behind = growth + hba::dsp::SampleReader::kHalfTaps + 1;
        joinFrom = frames(.010);
        joinFrames = frames(.005);
        chunk = frames(.020);
        for (auto& side : copy)
            side.assign(static_cast<std::size_t>(capacity), 0.0f);
        first = last = 0;
        age = 0;
    }

    void start(const Read& newRead) noexcept HBA_NONBLOCKING {
        read = newRead;
        age = 0;
        begun = false;
        // Backward, everything after the cut's start is behind the read, where grains still line up.
        first = last = read.speed < 0.0 ? limit() : 0;
        // As far as a grain at this pitch reads and looks past the head.
        ahead = frames(grainSeconds * read.pitchRatio + .050);
    }

    // The cut's next frame, reading nothing recorded from `recordedEnd` on. Empty once the source is gone.
    std::optional<StereoFrame> next(const AudioHistory& history, std::int64_t recordedEnd) noexcept HBA_NONBLOCKING {
        const auto at = age++;
        std::optional<StereoFrame> input;
        if (read.live && at < joinFrom + joinFrames) {
            input = history.read(read.source, at);
            if (!input || at < behind)
                return input;
        }
        // A live cut opens at the recording's own speed, as close behind it as the engine reads, until its place at
        // its own speed has fallen that far back.
        const auto own = read.from + read.speed * at;
        const auto trailing = static_cast<double>(at - behind);
        const auto catching = read.live && trailing < own;
        const hba::dsp::SampleHead head{catching ? trailing : own, catching ? 1.0 : read.speed};
        if (!fill(history, recordedEnd, head.position))
            return std::nullopt;
        hba::dsp::SampleView view;
        view.channel = {copy[0].data(), copy[1].data()};
        view.channels = 2;
        view.rate = sampleRate;
        view.first = static_cast<std::size_t>(first);
        view.frames = static_cast<std::size_t>(last);
        if (!begun) {
            engine.start(view, head, sampleRate, 0);
            begun = true;
        }
        StereoFrame out{};
        engine.render(view, head, sampleRate, read.pitchRatio, params(), &out.left, &out.right, 1);
        if (input) {
            const auto x = std::clamp(static_cast<double>(at - joinFrom) / joinFrames, 0.0, 1.0);
            const auto w = static_cast<float>(.5 - .5 * std::cos(std::numbers::pi * x));
            out = {input->left + w * (out.left - input->left), input->right + w * (out.right - input->right)};
        }
        return out;
    }

  private:
    // Short enough for a 1/32 roll's repeats, and long enough to line up a break's bass.
    static constexpr double grainSeconds = .030;

    static hba::dsp::GrainEngine::Params params() noexcept HBA_NONBLOCKING {
        hba::dsp::GrainEngine::Params p;
        p.size = 1000.0 * grainSeconds;
        p.jitter = 0.0;
        p.lowTones = true;
        return p;
    }

    int frames(double seconds) const noexcept HBA_NONBLOCKING {
        return std::max(1, static_cast<int>(std::lround(seconds * sampleRate)));
    }

    std::int64_t limit() const noexcept HBA_NONBLOCKING {
        return std::min(read.source.frameCount, static_cast<std::int64_t>(copy[0].size()));
    }

    // Copies what the engine is about to read, a chunk at a time: the history is an interleaved ring and the engine
    // reads whole channels. The engine looks for hits again whenever its source grows, so a source still being
    // recorded grows a cell of that search at a time.
    bool fill(const AudioHistory& history, std::int64_t recordedEnd, double head) noexcept HBA_NONBLOCKING {
        const auto place = static_cast<std::int64_t>(head);
        if (read.speed < 0.0) {
            const auto from = std::min(first, std::max<std::int64_t>(0, (place - ahead) / chunk * chunk));
            return take(history, from, std::exchange(first, from));
        }
        const auto recorded = std::clamp<std::int64_t>(recordedEnd - read.source.firstFrame, 0, limit());
        const auto whole = recorded == limit() ? recorded : recorded / growth * growth;
        const auto to = std::max(last, std::min(whole, ((place + ahead) / chunk + 1) * chunk));
        return take(history, std::exchange(last, to), to);
    }

    bool take(const AudioHistory& history, std::int64_t from, std::int64_t to) noexcept HBA_NONBLOCKING {
        if (from >= to)
            return true;
        const auto window = history.readWindow(read.source, from, static_cast<std::size_t>(to - from));
        if (!window)
            return false;
        auto at = static_cast<std::size_t>(from);
        for (const auto span : {window->first, window->second})
            for (const auto& frame : span) {
                copy[0][at] = frame.left;
                copy[1][at++] = frame.right;
            }
        return true;
    }

    hba::dsp::GrainEngine engine;
    std::array<std::vector<float>, 2> copy;
    Read read;
    double sampleRate = 48000.0;
    int growth = 1, behind = 1, joinFrom = 1, joinFrames = 1, chunk = 1, ahead = 1;
    std::int64_t first = 0, last = 0; // the frames copied so far
    int age = 0;
    bool begun = false;
};

} // namespace livecut::engine
