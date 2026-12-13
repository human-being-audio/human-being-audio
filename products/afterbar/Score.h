// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Capture.h"
#include <string>
#include <span>
#include <cstdint>

namespace afterbar {
enum class Mode { continuation, bridge, part, transcribe, replace, extract, vary };
struct Plan {
    Mode mode;
    int bars;
    bool drums;
    std::string direction;
};

std::vector<std::uint8_t> midiFile(const Clip& clip, int channel = 0, int bendRange = 0);
Clip readMidi(std::span<const std::uint8_t> bytes, Grid grid);
struct SpaceMap {
    static constexpr int step = resolution / 4;
    static constexpr int threshold = -18;
    int firstBar = 0, columns = 0;
    std::vector<float> db;
    bool quiet(int i) const { return db[size_t(i)] <= threshold; }
    int bars() const { return columns ? int(db.size()) / columns : 0; }
    static constexpr std::string_view guidance =
        "Effects can fill MIDI rests. When answering or leaving space, place accents in these gaps and release "
        "before the sound returns. Keep the feel, respect the brief. ";
    std::vector<std::pair<int, int>> spans(int bar) const;
    std::string cue(bool guide) const;
};
inline bool mapsSpace(const Clip& c, Mode mode, bool extra) {
    return mode != Mode::transcribe && mode != Mode::extract && !extra &&
           (!c.audio.empty() || (c.alignedPrint() && c.use != SoundUse::local));
}
SpaceMap measureSpace(const Clip& clip);
std::string drumTail(const Clip& midi);
inline constexpr double uploadRate = 48000.;
inline size_t uploadFrames(size_t frames, double sampleRate) {
    return sampleRate <= uploadRate ? frames : size_t(std::round(double(frames) * uploadRate / sampleRate));
}
std::string waveUrl(const Clip& clip, size_t first = 0, std::string* note = nullptr);
void appendBends(Clip& dest, const Clip& src, int offset);
Clip joined(const Clip& a, const Clip& result, const Clip* b);
Clip decode(const std::string& response, Grid grid, const Plan& plan);
} // namespace afterbar
