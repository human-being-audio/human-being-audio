// SPDX-License-Identifier: GPL-3.0-or-later
// Voicing: how notes are played. Every HBA instrument offers the same controls for it, in the same words
// and the same order, so a player finds them without looking: VOICE (mono, legato, poly...; a drum's choke),
// KEYS (what the keys play: a kit of articulations or chromatic pitch), PORTAMENTO
// (when the pitch glides), GLIDE (how long), BEND (the wheel's range), MPE where the processor keeps it
// (Model::mpe), OCTAVE and QUALITY (oversampling), with ON RENDER beside it: the step a host's offline render plays
// at (hba/core/render_quality.h).
// A product names the parameters it has and leaves out what it lacks. The macro bar's right end sums them
// up in every product and opens the page that holds them (Context::openVoicing).
#pragma once

#include "graph.h"
#include "page.h"
#include "pads.h"

#include <functional>
#include <string>

namespace hba::kit {

// The groups the voicing's controls stand in in a narrow window (Page::group).
inline constexpr const char* kTuningGroup = "Tuning";

struct Voicing {
    int mode = -1;      // voice mode: mono, legato, poly... (a drum's choke)
    int keys = -1;      // what keys play: kit (articulations, slots) or chromatic
    int glideMode = -1; // when it glides: always, legato only
    int glide = -1;     // glide time
    int bend = -1;      // pitch-bend range
    int octave = -1;
    int refPitch = -1; // A4 concert reference pitch (Hz)
    int quality = -1;  // oversampling
    // How far the pitch has come (0..1) `seconds` into a glide of `time` seconds, as the engine plays it.
    // Empty: linear in pitch, arriving at `time`.
    std::function<float(float seconds, float time)> glideProgress;
    template <ParamEnum E> static int id(E e) { return static_cast<int>(e); }
};

// The choices down the page's left column, in the standard order and words.
void voicingColumn(Page& page, const Voicing& voicing);

// ON RENDER for the Quality parameter `quality`: "As live", then each step above the live one. Null where the model
// keeps no on-render step (Model::renderQuality). voicingColumn puts it beside the QUALITY; a product that places its
// Quality itself places this beside it.
SessionChooser* renderQualityChooser(Page& page, int quality);
template <ParamEnum E> SessionChooser* renderQualityChooser(Page& page, E quality) {
    return renderQualityChooser(page, static_cast<int>(quality));
}

// The glide, drawn: the pitch sliding up from the note before (an octave below) over the glide time, on
// a time axis that gives short glides room. Drag it across to set the time. Returns the graph, so a
// product can draw more on the same picture.
Graph& glideGraph(Page& page, const Voicing& voicing, float x, float y, float w, float h);

// "Legato  ·  12.5 ms  ·  ±2 st  ·  4×": the summary the macro bar shows, with MPE after the bend while it is on.
std::string voicingSummary(const Context& context, const Voicing& voicing);

} // namespace hba::kit
