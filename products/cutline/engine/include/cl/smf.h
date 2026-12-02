// SPDX-License-Identifier: AGPL-3.0-or-later
// 960-PPQ Standard MIDI File (Type 0) export. Drum notes come from resolveBar and forEachHit,
// the same two functions the engine plays from.
#pragma once

#include "cl/groove.h"
#include "cl/held_notes.h"
#include "cl/modulation.h"
#include "cl/params.h"

#include <cstdint>
#include <vector>

namespace cl {

inline constexpr std::uint16_t kSmfPpq = 960;

// Writes `scene`'s pattern once through, bar 1 to the last bar, as the engine plays it from the start of the timeline:
// each bar with the Density, Dynamics, Velocity, Swing and Gate the routes play at its start (the macros as set, the
// Motion modulators where they are at that bar), and Rate. The clip is `bars * 4 / rate` beats long. The last bar
// includes the fill when Fill is not Off. In MIDI Slicer mode it writes the compiled slicer phrase for `held` instead.
// The Motion modulators that send to a CC or to pressure write it every 1/8 beat.
std::vector<std::uint8_t> exportSmf(const Params& params, const ModRoutes& routes, const MotionCurves& curves,
                                    const HeldNotes& held, double bpm, int scene, const GrooveBank& bank);

} // namespace cl
