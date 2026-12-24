// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Backplane's engine over a track. One JSON line in, then the track as interleaved stereo f32. Out comes the processed
// track, latency removed, then one telemetry row per block: each lane's level and spectrum.
#include "bn/engine.h"
#include "bn/preset.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using Json = nlohmann::json;
constexpr int kBlock = 160; // 300 rows a second at 48 kHz: ten per film frame

std::vector<float> readStereo(int frames) {
    std::vector<float> audio(2 * static_cast<std::size_t>(frames));
    if (!std::cin.read(reinterpret_cast<char*>(audio.data()),
                       static_cast<std::streamsize>(audio.size() * sizeof(float))))
        throw std::runtime_error("Send stereo PCM for every requested frame");
    return audio;
}

bn::ParamId find(const std::string& key) {
    for (std::size_t i = 0; i < bn::kParamCount; ++i)
        if (key == bn::spec(static_cast<bn::ParamId>(i)).key)
            return static_cast<bn::ParamId>(i);
    throw std::runtime_error("Unknown parameter " + key);
}

float at(const Json& points, double seconds) {
    for (std::size_t i = 0; i < points.size(); ++i)
        if (seconds < points[i].at(0).get<double>()) {
            const auto& b = points[i];
            const auto& a = points[i ? i - 1 : 0];
            const double span = b.at(0).get<double>() - a.at(0).get<double>();
            const double t = span > 0 ? (seconds - a.at(0).get<double>()) / span : 0;
            return static_cast<float>(std::lerp(a.at(1).get<double>(), b.at(1).get<double>(), t));
        }
    return points.back().at(1);
}
} // namespace

int main() try {
    std::string line;
    std::getline(std::cin, line);
    const auto job = Json::parse(line);
    const int frames = job.at("frames");
    const auto track = readStereo(frames);
    const auto preset = bn::parsePreset(job.at("preset").dump());
    if (!preset)
        throw std::runtime_error("Could not read the preset");
    auto params = preset->params;
    const auto engine = std::make_unique<bn::Engine>();
    engine->prepare(48000.0, kBlock);
    engine->setRoutes(preset->routes);
    engine->setModCurves(preset->curves);
    engine->setLutCurve(preset->lutCurve);
    engine->setParams(params);
    const int latency = engine->latencySamples();
    const double bpm = job.value("bpm", 120.0);
    const auto notes = job.value("notes", Json::array()); // [second, length, key]

    std::vector<float> out(2 * static_cast<std::size_t>(frames)), rows;
    for (int from = 0; from < frames + latency; from += kBlock) {
        const double seconds = from / 48000.0;
        for (const auto& [name, points] : job.at("lanes").items())
            params[find(name)] = at(points, seconds);
        engine->setParams(params);
        bn::MidiState midi;
        for (const auto& n : notes)
            if (const double start = n.at(0); seconds >= start && seconds < start + n.at(1).get<double>()) {
                midi.lastNote = n.at(2);
                midi.gate = true;
                midi.noteOn = seconds < start + kBlock / 48000.0;
            }
        float in[2][kBlock]{}, left[kBlock]{}, right[kBlock]{};
        for (int i = 0; i < kBlock && from + i < frames; ++i) {
            const auto n = 2 * static_cast<std::size_t>(from + i);
            in[0][i] = track[n], in[1][i] = track[n + 1];
        }
        engine->process(in[0], in[1], left, right, kBlock, {bpm, seconds * bpm / 60.0, true, true}, midi);
        for (int i = 0; i < kBlock; ++i)
            if (const int to = from + i - latency; to >= 0 && to < frames) {
                out[2 * static_cast<std::size_t>(to)] = left[i];
                out[2 * static_cast<std::size_t>(to) + 1] = right[i];
            }
        const auto& t = engine->telemetry();
        rows.insert(rows.end(), {static_cast<float>(seconds), t.gainReductionDb});
        rows.insert(rows.end(), t.laneLevel.begin(), t.laneLevel.end());
        for (const auto* lane : {&t.specA, &t.specB, &t.specC})
            rows.insert(rows.end(), lane->begin(), lane->end());
    }
    std::cout.write(reinterpret_cast<const char*>(out.data()),
                    static_cast<std::streamsize>(out.size() * sizeof(float)));
    std::cout.write(reinterpret_cast<const char*>(rows.data()),
                    static_cast<std::streamsize>(rows.size() * sizeof(float)));
    return std::cout ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
