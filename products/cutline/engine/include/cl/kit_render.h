// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Cutline's kit offline: one voice's hit rendered alone (what the hit picture measures and the random kits level),
// and the random kits, drawn per lane from what that lane's drum can be and set to the level the default kit's voice
// of that lane plays at. Allocates: never on the audio thread.
#pragma once

#include "cl/kit.h"

#include <hba/core/mutate.h>

#include <array>
#include <cstdint>
#include <vector>

namespace cl {

// A hit's stereo render: `voice` struck alone at `velocity` (0..1), no bus, `seconds` long.
struct HitRender {
    std::vector<float> left, right;
    double sampleRate = 48000.0;
};
HitRender renderHit(const kit::Voice& voice, double velocity, double sampleRate, double seconds);

// How long a hit picture or a level reading renders a voice: its whole tail, within 0.25..3 s.
double hitSeconds(const kit::Voice& voice);

// A voice's level at full velocity, struck alone: its peak and its loudest 100 ms.
hba::core::Level hitLevel(const kit::Voice& voice);

// The loudest 100 ms each lane's voice of the default kit plays at: the level a random voice of that lane is set to.
const std::array<float, kit::kVoiceCount>& laneLoudestDb();

// Sets `voice`'s Level so it plays its lane's loudest 100 ms (within the Level's range, and never so loud that it
// peaks above -1 dBFS alone).
void levelVoice(int lane, kit::Voice& voice);

// A new voice for `lane`, drawn from what that lane's drum can be (a kick: an oscillator or a resonant body with a
// pitch sweep; a hat: metal or noise, short; ...), levelled. The same seed draws the same voice.
kit::Voice randomVoice(int lane, std::uint32_t seed);

// A whole new kit: every lane drawn, the open hat drawn as the closed hat let ring (most of the time), levelled.
std::array<kit::Voice, kit::kVoiceCount> randomKit(std::uint32_t seed);

} // namespace cl
