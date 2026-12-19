// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A preset played offline with a phrase of notes: what tf-render writes and what the engine tests audition the
// factory bank with, so a WAV and a test's measurement are the same take.
#pragma once

#include "tf/preset.h"

#include <string>
#include <vector>

namespace tf::offline {

struct NoteEvent {
    int sample = 0;
    bool on = true;
    int note = 60;
    float vel = 0.82f;
};

// bass, held, four-bars, chord, keys, pluck or lead, cut to fit `seconds`; empty for any other name.
std::vector<NoteEvent> phrase(const std::string& name, double sampleRate, double bpm, double seconds);

struct Setup {
    std::string phrase = "bass";
    double sampleRate = 48000.0;
    double bpm = 128.0;
    double seconds = 4.2;
    int oversampling = 0; // 0 plays the preset's Quality
    float wheel = 0.0f;
    bool dry = false; // Engine::setDryAudition
};

// How the bank is auditioned: at the preset's own tempo, for eight beats and a two-second tail, with the phrase its
// category is played with on the website (one held F for a step pattern, chords for an arpeggio or a pad).
Setup audition(const Preset& preset);

struct Take {
    std::vector<float> left, right;
    float limiterGrDb = 0.0f; // the most the limiter took anywhere in the take
};

Take render(const Preset& preset, const Setup& setup);

} // namespace tf::offline
