// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Phase Weld's engine over a pair of files: the track and its key. One JSON line in, then the track and the key as
// interleaved stereo f32. Out comes the processed track, latency removed, then one telemetry row per block.
#include "cd/engine.h"
#include "cd/preset.h"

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

cd::ParamId find(const std::string& key) {
    for (std::size_t i = 0; i < cd::kParamCount; ++i)
        if (key == cd::spec(static_cast<cd::ParamId>(i)).key)
            return static_cast<cd::ParamId>(i);
    throw std::runtime_error("Unknown parameter " + key);
}
} // namespace

int main() try {
    std::string line;
    std::getline(std::cin, line);
    const auto job = Json::parse(line);
    const int frames = job.at("frames");
    const auto track = readStereo(frames), key = readStereo(frames);
    std::string error;
    const auto preset = cd::parsePreset(job.at("preset").dump(), &error);
    if (!preset)
        throw std::runtime_error(error);
    auto params = preset->params;
    const auto engine = std::make_unique<cd::Engine>();
    engine->prepare(48000.0, kBlock);
    engine->setRoutes(preset->routes);
    engine->setModCurves(preset->curves);
    engine->setParams(params);
    const int latency = engine->latencySamples();
    const double bpm = job.value("bpm", 120.0);

    std::vector<float> out(2 * static_cast<std::size_t>(frames));
    std::vector<float> rows;
    constexpr int kColumns = 6 + 4 * static_cast<int>(cd::kBarkCount);
    for (int at = 0; at < frames + latency; at += kBlock) {
        const double seconds = at / 48000.0;
        for (const auto& [name, points] : job.at("lanes").items()) {
            float value = points.back().at(1);
            for (std::size_t i = 0; i < points.size(); ++i)
                if (seconds < points[i].at(0).get<double>()) {
                    const auto& b = points[i];
                    const auto& a = points[i ? i - 1 : 0];
                    const double span = b.at(0).get<double>() - a.at(0).get<double>();
                    const double t = span > 0 ? (seconds - a.at(0).get<double>()) / span : 0;
                    value = static_cast<float>(std::lerp(a.at(1).get<double>(), b.at(1).get<double>(), t));
                    break;
                }
            params[find(name)] = value;
        }
        engine->setParams(params);
        float in[4][kBlock]{}, left[kBlock]{}, right[kBlock]{};
        for (int i = 0; i < kBlock && at + i < frames; ++i) {
            const auto n = 2 * static_cast<std::size_t>(at + i);
            in[0][i] = track[n], in[1][i] = track[n + 1], in[2][i] = key[n], in[3][i] = key[n + 1];
        }
        engine->process(in[0], in[1], left, right, kBlock, {bpm, seconds * bpm / 60.0, true, true}, {}, in[2], in[3]);
        for (int i = 0; i < kBlock; ++i)
            if (const int to = at + i - latency; to >= 0 && to < frames) {
                out[2 * static_cast<std::size_t>(to)] = left[i];
                out[2 * static_cast<std::size_t>(to) + 1] = right[i];
            }
        const auto& t = engine->telemetry();
        rows.insert(rows.end(), {static_cast<float>(seconds), t.rawPhaseErrDeg, t.lockedPhaseErrDeg, t.subCoherence,
                                 t.collisionPeak, t.gainReductionDb});
        rows.insert(rows.end(), t.barkGainDb.begin(), t.barkGainDb.end());
        rows.insert(rows.end(), t.barkPart.begin(), t.barkPart.end());
        rows.insert(rows.end(), t.barkMain.begin(), t.barkMain.end());
        rows.insert(rows.end(), t.barkKey.begin(), t.barkKey.end());
    }
    std::cerr << "latency " << latency << " columns " << kColumns << '\n';
    std::cout.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size() * sizeof(float)));
    std::cout.write(reinterpret_cast<const char*>(rows.data()),
                    static_cast<std::streamsize>(rows.size() * sizeof(float)));
    return std::cout ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
