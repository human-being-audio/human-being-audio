// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sb/engine.h"
#include "sb/params.h"

#include <functional>
#include <string>
#include <vector>

namespace sb {

struct OneShotRequest {
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    Articulation articulation = Articulation::main;
    float velocity = 1.0f;
    float pitchRatio = 1.0f;
    float wheel = 0.0f; // what the Wheel routes read
    double sampleRate = 48000.0;
    int oversampling = 8;
    bool normalizePeak = true;
};

// Renders a single stereo one-shot hit (interleaved L/R) that starts at its onset (latency and leading silence
// removed), long enough for Engine::tailSeconds (capped at kMaxOneShotSeconds) before trailing silence below
// -72 dBFS is trimmed. Peak-normalised to -0.5 dBFS when normalizePeak is set. Bypass and Humanize are ignored; the
// routes play (a velocity route at the request's velocity, Random as the first hit's).
// `cancelled` is polled every block; once it returns true the render stops and returns nothing.
inline constexpr double kMaxOneShotSeconds = 12.0;
std::vector<float> renderOneShot(const OneShotRequest& req, const std::function<bool()>& cancelled = {});

// Writes 32-bit IEEE float stereo WAV.
bool writeWavFloat(const std::string& path, const std::vector<float>& interleavedStereo, int sampleRate);

// Builds a key & Hz tagged filename stem, e.g. "Neuro_Crack_F#3_185Hz".
std::string keyTaggedStem(const std::string& presetName, float bodyHz);

} // namespace sb
