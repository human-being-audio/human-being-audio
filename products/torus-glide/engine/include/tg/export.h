// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tg/chord_matrix.h"
#include "tg/modulation.h"
#include "tg/modulators.h"
#include "tg/params.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tg {

struct RenderRequest {
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    SceneMatrix matrix = matrixForPack(0);
    int note = 41; // F2 (root note played during bounce)
    double bpm = 172.0;
    double sampleRate = 48000.0;
    int oversampling = 8; // offline bounce runs at the Ultra (8x) factor
};

// Polled by renderOfflineLoop once per block; returning true abandons the render.
using RenderCancelFn = std::function<bool()>;

// Renders an exact bar-locked seamless stereo loop (interleaved L/R floats) matching `params.loopBars`.
// Pre-warms the engine by 1 full bar so Shepard partials, filters, and smoothers are steady-state at sample 0.
// Returns an empty buffer when `cancelled` stopped it.
std::vector<float> renderOfflineLoop(const RenderRequest& request, const RenderCancelFn& cancelled = {});

// Writes an IEEE-float 32-bit stereo WAV file.
bool writeWavFloat(const std::string& path, const std::vector<float>& interleavedStereo, int sampleRate);

// Exports a 960-PPQ Type 1 MIDI file with an MPE setup track and one track per voice: the five voices' pitches over
// one loop as the engine plays them for the note renderOfflineLoop bounces (struck a bar before the loop at
// kShownVelocity and held, the first note a fresh engine hears, so its Random level is noteRandomLevel(1)), with its
// routes, Motion modulators and macros applied. The live-only inputs are left out: the wheel, pressure, slide, the pad,
// a key switch and the pitches' smoothing. The modulators step as the engine steps them, every
// Engine::kControlInterval samples at `sampleRate` from the start of the bounce's pre-roll, so a modulator routed to
// its own or another's settings feeds back exactly as it plays. A voice that leaves its bend range or MIDI's notes is
// struck again as the live MPE output strikes it (MpePitch).
std::vector<std::uint8_t> exportMpeSmf(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                       const SceneMatrix& matrix, int rootNote, double bpm,
                                       double sampleRate = 48000.0);

} // namespace tg
