// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Remanence's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against tape.h, engine/src/engine.cpp, engine/src/tone_stage.h and the shared Motion modulators
// (hba/core/motion.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace rm {

inline constexpr std::array<hba::core::ParamHelp, 68> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"formulation",
     "Picks the oxide whose magnetic curve the tape follows, changing how soon and how hard it saturates."},
    {"speed",
     "Moves the head bump from 55 to 148 Hz and lets Gap Loss keep more highs as it rises; echo times stay put."},
    {"drive", "Drives the tape from clean to saturated and squashed, on every repeat and on the dry with Tape Bus on."},
    {"bias",
     "Offsets the tape's magnetising field either way from 0, making it saturate lopsided with more even harmonics."},
    {"headBump", "Boosts the lows by up to 7.5 dB at a frequency Tape Speed sets, on the echoes and on Tape Bus."},
    {"gapLoss",
     "Rolls off the highs at 12 dB per octave, from 19.5 kHz down to a floor Tape Speed sets, on echoes and Tape Bus."},
    {"wow", "Slowly sways the tape's speed, near 0.5 Hz and by up to 4.2 ms, so the echoes drift in pitch."},
    {"flutter", "Adds fast tape speed wobble, near 7 and 16 Hz and up to 0.85 ms, so the echoes waver."},
    {"head1Time",
     "Sets the base echo time, from 20 ms to 2 s, when Tempo Sync is off; changing it glides the pitch like tape."},
    {"headPattern",
     "Spaces the four heads against the base time: even quarters, dotted, triplet, golden ratio, cascade or wide."},
    {"headSync", "Sets the base echo time from Tap Division at the host's tempo instead of in milliseconds."},
    {"headBeats", "Sets the base echo time in note values while Tempo Sync is on, held between 20 ms and 2 s."},
    {"head{n}Level", "Sets how loud this head's echo is in the output; it does not change what feeds back."},
    {"routing",
     "Picks what feeds back: head 1 alone, head 1 crossing sides, all four heads, or all four mixed across sides."},
    {"feedback", "Sets how much echo goes back on tape: higher repeats longer, and past 100% it can build, sooner with "
                 "Dub Resonance up."},
    {"crossFeed",
     "Sets how much the repeats cross between left and right, or Kronecker mixes the heads; Multi-Tap ignores it."},
    {"dubCutoff", "Low-passes the feedback inside the loop, so each repeat comes back darker than the last."},
    {"dubRes", "Adds a resonant peak at Dub Cutoff inside the loop; the higher it is, the lower the Feedback at which "
               "the loop builds."},
    {"dubHpf", "High-passes the feedback inside the loop at 12 dB per octave, so each repeat comes back thinner."},
    {"sendThrow",
     "Closes the echo input except while a MIDI note is held, so only what you play is thrown to the tape."},
    {"freeze",
     "Loops what is on the tape at full feedback and stops new sound going in; the loop's filters still shape it."},
    {"subAnchor",
     "Sets where Sub Anchor Lock splits off the low end, from 40 to 320 Hz; with the lock off it does nothing."},
    {"tilt", "Leans the echoes' spectrum about 1 kHz, and the dry's with Tape Bus: positive lifts highs, cuts lows."},
    {"width", "Spreads the four heads across the stereo field and widens the echoes: 0% is mono, 200% the widest."},
    {"wear", "Ages the tape: duller highs, random dropouts, faint hiss and a little bleed between the sides."},
    {"duck", "Turns the echoes down as the follower's Env rises: at 100%, a full-scale Env lowers them about 15 dB."},
    {"shield",
     "Turns sharp attacks down on their way into the echoes, so repeats come from the body; the dry is untouched."},
    {"mix", "Blends the dry signal with the echoes at equal power: 0% is all dry, 100% all echo."},
    {"outputGain", "Sets the level of the dry and echo blend, from -18 to +12 dB, before the limiter."},
    {"motion", "Scales how far all four modulators move their destinations, from still to their full depth."},
    {"envSens", "Sets how hard the follower hears its signal, so Env rises further for the same level."},
    {"mod{n}Speed", "Reads the modulator's cycle faster or slower in musical steps, from a quarter to four times."},
    {"midiMode", "Lets held notes throw into the echo, freeze or choke the loop, brake the tape, kick the spring or "
                 "reverse."},
    {"tapeInDry", "Runs the dry signal through the tape and its tone as well; off, the dry passes clean."},
    {"brake",
     "Spins the tape motor down while on, dragging the echoes' pitch down into silence; off, it spins back up."},
    {"varispeed",
     "Runs the tape up to an octave faster or slower, shortening or stretching every echo and bending their pitch."},
    {"shift",
     "Pitches the feedback inside the loop, so every repeat climbs or falls by this many semitones from the last."},
    {"reverse", "Plays every head backwards, a head's own echo time at a time, so the echoes swell in reversed."},
    {"smear", "Diffuses the feedback inside the loop, so each repeat blurs further toward reverb, never louder."},
    {"spring", "Sends the echoes through a spring tank and mixes its return in beside them, outside the tape loop."},
    {"springDecay",
     "Sets how long the spring rings: the time its reverb takes to fall 60 dB in the mids; highs die sooner."},
    {"kick", "Knocks the spring tank as it turns on, a crash that rings out through the spring beside the echoes."},
    {"dubThrow",
     "Opens the echo input while on if Send Throw is on; otherwise pushes 6 dB more of the input into the echoes."},
    {"subLock",
     "Keeps everything below Sub Anchor out of the echoes and, with Tape Bus on, mono and off the tape in the dry."},
    {"envSource", "Chooses what the follower hears: the input after Input, or the host's sidechain."},
    {"envAttack", "Sets how fast Env rises toward a louder level: the time it takes to go about 63% of the way."},
    {"envRelease", "Sets how fast Env falls toward a quieter level: the time it takes to go about 63% of the way."},
    {"inputGain",
     "Sets the level of everything coming in, dry and echo, and what the follower hears, from -18 to +18 dB."},
    {"limit",
     "Holds peaks, between samples too, at the ceiling with a look-ahead limiter; off, nothing caps the output."},
    {"ceiling", "Sets the highest peak the limiter lets out."},
    {"glide", "Sets how long the Key source takes to slide 90% of the way to a new note."},
    {"mixLock", "Keeps Mix where it is when a preset loads, so a fully wet send stays fully wet."},
    {"inertia", "Sets how long the tape motor takes to reach a new echo time, so changes glide in pitch: short snaps, "
                "long drifts."},
    {"quality", "Oversamples the tape heads at 1, 2 or 4 times the host rate: higher aliases less and costs more CPU."},
    {"mod{n}On", "Starts or stops the modulator; stopped, it sends nothing to its routes."},
    {"mod{n}Rate",
     "Sets one cycle's length in note values, from 32 bars to a 1/32, in every mode but Free and Free R."},
    {"mod{n}Phase", "Sets where in its cycle the modulator starts."},
    {"mod{n}Depth", "Sets how far the modulator moves its destinations, before Motion scales it."},
    {"mod{n}Shape",
     "Picks the modulator's wave: classic shapes, eight random steps, a drawn curve, a smooth random drift or an "
     "ADSR."},
    {"mod{n}Follow", "Plays another modulator's shape, at Ratio, in place of this one's own."},
    {"mod{n}Ratio",
     "Sets how fast a following modulator runs against the one it follows, from a quarter to four times."},
    {"mod{n}Mode", "Chooses its clock: the host's timeline, a restart on each MIDI note, a one-shot envelope, or Hz, "
                   "free or restarted."},
    {"mod{n}Hz", "Sets the cycles per second in Free and Free R, from 0.05 to 20."},
    {"mod{n}Sustain", "Sets where an Envelope-mode shape holds while the note is held."},
    {"mod{n}Loop", "Repeats an Envelope-mode shape up to its sustain point while the note is held."},
    {"mod{n}Feel", "Plays the length straight, dotted (half as long again) or as a triplet (two thirds as long)."},
    {"mod{n}Swing",
     "Delays every second sixteenth in Sync and Retrig: 50% and below plays straight, 75% and up the most."},
}};

} // namespace rm
