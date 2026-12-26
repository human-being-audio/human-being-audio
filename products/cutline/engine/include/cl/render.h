// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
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
    HeldNotes held{};          // MIDI Slicer mode: the chord held
    PlayedControls controls{}; // the mod wheel and the pitch bend the routes read, held where they are throughout
    double bpm = 172.0;
    double sampleRate = 48000.0;

    bool operator==(const RenderRequest&) const = default;
};

// What the engine plays from the start of the timeline for `beats` quarter notes, as the audition kit sounds it:
// interleaved stereo, `beats * 60 / bpm` seconds long. Audition is switched on for the render.
std::vector<float> renderAudio(const RenderRequest& request, double beats);

// The edited scene's pattern as a seamless loop: the clip (clipBeats) played twice, the second pass kept, so a
// hit that rings past the loop's end is heard again at its start, as it is when the loop repeats. Empty where the clip
// has no notes (clipIsEmpty).
std::vector<float> renderLoop(const RenderRequest& request);

// The request as its clip plays it. An export plays the pattern: the notes held are the slicer's chord, never the Keys,
// and Clip Slice has none, as it replays what the plug-in heard, which an export cannot have.
RenderRequest clipOf(const RenderRequest& request);

// The scene's clip as it loops, in pattern bars: its own bars, or in Drums every bar until the pattern and the fill's
// schedule (every 2, 4, 8 or 16 bars) both come round again, so each fill the engine plays is in it once.
int clipBars(const Params& params, const GrooveBank& bank);
// The same length in quarter notes: the clip's bars at Rate.
double clipBeats(const Params& params, const GrooveBank& bank);

} // namespace cl
