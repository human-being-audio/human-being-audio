// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "tg/chord_matrix.h"
#include "tg/params.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tg {

struct RenderRequest {
    Params params = Params::defaults();
    LaneCurves curves = defaultLaneCurves();
    SceneMatrix matrix = matrixForPack(0);
    int note = 41; // F2 (root note played during bounce)
    double bpm = 172.0;
    double sampleRate = 48000.0;
    int oversampling = 8; // offline bounce runs at the Ultra (8x) factor
};

// Polled by renderOfflineLoop once per block; returning true abandons the render.
using RenderCancelFn = std::function<bool()>;

// Renders an exact bar-locked seamless stereo loop (interleaved L/R floats) matching `params.loopBars`.
// Pre-warms the engine by 1 full bar so Shepard partials, filters, and smoothers are steady-state at sample 0!
// Returns an empty buffer when `cancelled` stopped it.
std::vector<float> renderOfflineLoop(const RenderRequest& request, const RenderCancelFn& cancelled = {});

// Writes an IEEE-float 32-bit stereo WAV file cleanly (zero external dependencies).
bool writeWavFloat(const std::string& path, const std::vector<float>& interleavedStereo, int sampleRate);

// Exports a 960-PPQ Type 1 MIDI file with an MPE setup track and one track per voice.
std::vector<std::uint8_t> exportMpeSmf(const Params& params, const LaneCurves& curves, const SceneMatrix& matrix,
                                       int rootNote, double bpm);

} // namespace tg
