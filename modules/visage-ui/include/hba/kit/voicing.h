// SPDX-License-Identifier: GPL-3.0-or-later
// Voicing: how notes are played. Every HBA instrument offers the same controls for it, in the same words
// and the same order, so a player finds them without looking: VOICE (mono, legato, poly...; a drum's choke),
// KEYS (what the keys play: a kit of articulations or chromatic pitch), PORTAMENTO
// (when the pitch glides), GLIDE (how long), BEND (the wheel's range), OCTAVE and QUALITY (oversampling).
// A product names the parameters it has and leaves out what it lacks. The macro bar's right end sums them
// up in every product and opens the page that holds them (Context::openVoicing).
#pragma once

#include "graph.h"
#include "page.h"

#include <functional>
#include <string>

namespace hba::kit {

struct Voicing {
    int mode = -1;      // voice mode: mono, legato, poly... (a drum's choke)
    int keys = -1;      // what keys play: kit (articulations, slots) or chromatic
    int glideMode = -1; // when it glides: always, legato only
    int glide = -1;     // glide time
    int bend = -1;      // pitch-bend range
    int octave = -1;
    int quality = -1; // oversampling
    // How far the pitch has come (0..1) `seconds` into a glide of `time` seconds, as the engine plays it.
    // Empty: linear in pitch, arriving at `time` (Tract Form's).
    std::function<float(float seconds, float time)> glideProgress;
    template <ParamEnum E> static int id(E e) { return static_cast<int>(e); }
};

// The choices down the page's left column, in the standard order and words.
void voicingColumn(Page& page, const Voicing& voicing);

// The glide, drawn: the pitch sliding up from the note before (an octave below) over the glide time, on
// a time axis that gives short glides room. Drag it across to set the time. Returns the graph, so a
// product can draw more on the same picture (Tract Form adds its pitch punch).
Graph& glideGraph(Page& page, const Voicing& voicing, float x, float y, float w, float h);

// "Legato  ·  12.5 ms  ·  ±2 st  ·  4×": the summary the macro bar shows.
std::string voicingSummary(const Context& context, const Voicing& voicing);

} // namespace hba::kit
