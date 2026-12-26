// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// 960-PPQ Standard MIDI File (Type 0) export. Drum notes come from resolveBar and forEachHit,
// the same two functions the engine plays from.
#pragma once

#include "cl/groove.h"
#include "cl/held_notes.h"
#include "cl/modulation.h"
#include "cl/params.h"
#include "cl/render.h"

#include <cstdint>
#include <vector>

namespace cl {

inline constexpr std::uint16_t kSmfPpq = 960;

// Writes `scene` as a loop of what the engine plays: the engine plays it from the start of the timeline, with the
// parameters, routes and Motion modulators as given, and the second time round is kept. So every route read per block,
// Shift, the fill schedule and the pads' settings are in it, each hit once where it falls when the clip loops (an early
// hit of the first bar closes the clip; a late hit of the last bar opens it). The loop is the pattern's bars, or the
// fill cycle when Fill is every more bars than that, at Rate. CC, pressure and pitch bend the Motion modulators send go
// in with it. In MIDI Slicer mode it is the phrase `held` plays. `controls` are the mod wheel and the pitch bend its
// routes read, held where they are throughout; the engine sends neither on, so the clip has no events of theirs. Empty
// where the clip has nothing in it (clipIsEmpty).
std::vector<std::uint8_t> exportSmf(const Params& params, const ModRoutes& routes, const MotionCurves& curves,
                                    const HeldNotes& held, double bpm, int scene, const GrooveBank& bank,
                                    const PlayedControls& controls = {});

enum class ClipFile : std::uint8_t { midi, wav };

// Whether the request's clip has nothing for the file to hold: for a WAV, no note; for MIDI, no note and nothing sent
// by Motion or the pad. The writers play the clip the same way, so they write a file exactly when this is false. It
// stops at the first event it finds; an empty clip is played through twice.
bool clipIsEmpty(const RenderRequest& request, ClipFile file);

} // namespace cl
