// SPDX-License-Identifier: GPL-3.0-or-later
#include "showcase_common.h"
#include "cl/engine.h"
#include "cl/groove_state.h"
#include "cl/preset.h"
#include <algorithm>
#include <functional>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <vector>

namespace hba::showcase {

namespace {

// One hold of the PLAY pad, in bars from the clip's start: the program held from `from` until `to`, the puck moving
// in a straight line from (x0, y0) to (x1, y1).
struct PadHold {
    double from, to;
    cl::PadProgram program;
    float x0, y0, x1, y1;
};

void playPad(cl::Params& p, double bar, std::initializer_list<PadHold> holds) {
    p[cl::ParamId::padTouch] = 0.0f;
    for (const auto& h : holds) {
        if (bar < h.from || bar >= h.to)
            continue;
        const double t = (bar - h.from) / (h.to - h.from);
        p[cl::ParamId::padProgram] = static_cast<float>(h.program);
        p[cl::ParamId::padX] = lerpF(h.x0, h.x1, t);
        p[cl::ParamId::padY] = lerpF(h.y0, h.y1, t);
        p[cl::ParamId::padTouch] = 1.0f;
    }
}

// What Cutline plays from the start of the timeline on its own kit (and the Slicer's synth), as the plug-in sounds
// with Audition on: the preset's kit, groove, routes and Motion, and `held` the chord the Slicer is given. `automate`
// sets each block's parameters as they stand at the block's end (`bar` counts from 0), as a host hands a block the
// last value it automates in it: a pad touched on a bar line is touched in the block that holds the line, so it
// engages on that line's 16th, not the next.
std::vector<float> renderCutline(const fs::path& presetPath, double bpm, int bars,
                                 const std::function<void(cl::Params&, double bar)>& automate,
                                 std::initializer_list<int> held = {}) {
    const auto preset = cl::parsePreset(readTextFile(presetPath));
    if (!preset)
        throw std::runtime_error("Bad Cutline preset: " + presetPath.string());

    cl::Params params = preset->params;
    params[cl::ParamId::audition] = 1.0f;
    // The pattern plays; notes held in are the Slicer's chord, never the Keys.
    params[cl::ParamId::keysMode] = static_cast<float>(cl::KeysMode::off);

    auto engine = std::make_unique<cl::Engine>();
    engine->prepare(kSr, kBlock);
    engine->setMotionCurves(preset->curves);
    engine->setRoutes(preset->routes);
    engine->setGroove(cl::GrooveState(preset->bank));
    for (int note : held)
        engine->inputNoteOn(note, 104);

    const int totalFrames = static_cast<int>(std::llround((4.0 * bars * 60.0 / bpm) * kSr));
    const double beatsPerSample = bpm / 60.0 / kSr;
    std::vector<float> out(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::vector<float> left(kBlock), right(kBlock);
    auto midi = std::make_unique<cl::MidiEventBuffer>();
    for (int pos = 0; pos < totalFrames; pos += kBlock) {
        const int n = std::min(kBlock, totalFrames - pos);
        const double beat = static_cast<double>(pos) * beatsPerSample;
        if (automate)
            automate(params, (beat + static_cast<double>(n) * beatsPerSample) / 4.0);
        midi->clear();
        engine->process(params, {bpm, beat, true}, *midi, left.data(), right.data(), n);
        for (int i = 0; i < n; ++i) {
            out[static_cast<std::size_t>(pos + i) * 2u] = left[static_cast<std::size_t>(i)];
            out[static_cast<std::size_t>(pos + i) * 2u + 1u] = right[static_cast<std::size_t>(i)];
        }
    }
    return out;
}

} // namespace

void renderCutlineClips(const fs::path& repoRoot, const fs::path& outDir) {
    const fs::path dir = repoRoot / "products/cutline/presets";
    using cl::PadProgram;
    using cl::ParamId;

    // Each pad hold lets go a 32nd before the next starts, so the next engages on its own 16th.
    emitClip(outDir, "cutline", "01-ragga-play-pad", "Ragga · PLAY Pad", "PLAY Pad", 172.0, "Drum Kit",
             "Ragga's own kit through the PLAY pad: Repeat falling an octave, a snare roll from 1/16 to 1/32, a "
             "ratcheted fill",
             renderCutline(dir / "ragga.json", 172.0, 4,
                           [](cl::Params& p, double bar) {
                               playPad(p, bar,
                                       {{1.0, 1.97, PadProgram::repeat, 0.62f, 0.0f, 0.62f, 0.0f},
                                        {2.0, 2.97, PadProgram::roll, 0.38f, 0.5f, 0.9f, 0.5f},
                                        {3.0, 4.0, PadProgram::fill, 0.3f, 0.95f, 0.92f, 0.95f}});
                           }),
             -12.4);

    emitClip(outDir, "cutline", "02-electro-kick-sweep", "Electro · Kick Sweep", "Drum Synth", 128.0, "Drum Kit",
             "Electro's own kit, its Zap macro stretching the kick's pitch sweep from 8 to 32 ms and deepening it "
             "from 30 to 44 semitones",
             renderCutline(dir / "electro.json", 128.0, 4,
                           [](cl::Params& p, double bar) {
                               p[ParamId::macro5] = static_cast<float>(std::clamp((bar - 1.0) / 2.0, 0.0, 1.0));
                           }),
             -12.4);

    emitClip(outDir, "cutline", "03-afro-drawn-fill", "Afro · Drawn Fill", "Fill", 124.0, "Drum Kit",
             "Afro on its own kit, its hand-drawn two-beat fill closing every second bar",
             renderCutline(dir / "afro.json", 124.0, 4,
                           [](cl::Params& p, double) {
                               p[ParamId::fillEvery] = 1.0f; // "2 bars"
                           }),
             -12.6);

    // Cm9 as C3, B♭3, D4, E♭4, G4.
    emitClip(outDir, "cutline", "04-ukg-chord-slicer", "UKG Chord Stab Slicer", "MIDI Slicer", 132.0, "C min9",
             "A held Cm9 cut into stabs by the MIDI Slicer and played on Cutline's own stab synth",
             renderCutline(dir / "slicer-ukg-chord-stabs.json", 132.0, 4, nullptr, {48, 58, 62, 63, 67}), -13.2);

    emitClip(outDir, "cutline", "05-dubstep-rate-drop", "Dubstep · Rate and Drop", "PLAY Pad", 140.0, "Drum Kit",
             "Dubstep's kit on the PLAY pad: a bar at double time, then the kick dropped under a rising DJ high-pass, "
             "then the whole kit back",
             renderCutline(dir / "dubstep.json", 140.0, 4,
                           [](cl::Params& p, double bar) {
                               playPad(p, bar,
                                       {{1.0, 1.97, PadProgram::rate, 0.88f, 0.5f, 0.88f, 0.5f},
                                        {2.0, 3.0, PadProgram::drop, 0.88f, 0.5f, 0.88f, 0.8f}});
                           }),
             -12.4);

    emitClip(outDir, "cutline", "06-darkstep-density", "Darkstep · Density", "Density", 172.0, "Drum Kit",
             "Darkstep on its own kit, Density riding up from 35% until every Groove and Detail step plays",
             renderCutline(dir / "darkstep.json", 172.0, 6,
                           [](cl::Params& p, double bar) {
                               p[ParamId::density] =
                                   static_cast<float>(0.35 + 0.65 * std::clamp((bar - 1.0) / 4.0, 0.0, 1.0));
                           }),
             -12.4);
}

} // namespace hba::showcase
