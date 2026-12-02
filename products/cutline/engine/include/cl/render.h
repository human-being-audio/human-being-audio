// SPDX-License-Identifier: AGPL-3.0-or-later
// Offline rendering of what Cutline plays, through the engine itself: the audition kit as audio (the WAV drag-out,
// the renderer, the website's clips) and the MIDI it sends.
#pragma once

#include "cl/groove.h"
#include "cl/held_notes.h"
#include "cl/midi_event.h"
#include "cl/modulation.h"
#include "cl/params.h"

#include <vector>

namespace cl {

struct RenderRequest {
    Params params;
    ModRoutes routes{};
    MotionCurves curves = defaultMotionCurves();
    GrooveBank bank{};
    HeldNotes held{}; // MIDI Slicer mode: the chord held
    double bpm = 172.0;
    double sampleRate = 48000.0;
};

// What the engine plays from the start of the timeline for `beats` quarter notes, as the audition kit sounds it:
// interleaved stereo, `beats * 60 / bpm` seconds long. Audition is switched on for the render.
std::vector<float> renderAudio(const RenderRequest& request, double beats);

// The edited scene's pattern as a seamless loop: the clip (its bars at Rate) played twice, the second pass kept, so a
// hit that rings past the loop's end is heard again at its start, as it is when the loop repeats.
std::vector<float> renderLoop(const RenderRequest& request);

// The length of the scene's clip, in quarter notes: its bars at Rate.
double clipBeats(const Params& params, const GrooveBank& bank);

} // namespace cl
