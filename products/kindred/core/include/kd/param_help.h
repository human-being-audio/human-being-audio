// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One plain sentence for every Kindred parameter: the manual, the hover tips and screen readers. A numbered family's
// key ("pad{n}Level") describes all nine pads, or all four Motion modulators.
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace kd {

inline constexpr std::array<hba::core::ParamHelp, 66> kParamHelp{{
    {"macro{n}", "Moves everything this macro is routed to; the kit names what it does."},
    {"pad{n}Level", "How loud the pad plays, in decibels."},
    {"pad{n}Tune", "Transposes the pad in semitones, on top of the kit's tune."},
    {"pad{n}Speed",
     "How fast the pad moves through its sound: in Classic the pitch follows and 0 stops it; elsewhere 0 freezes it."},
    {"pad{n}Start",
     "Where in its sound the pad begins: Classic takes it at each hit, the other engines scrub with it as it plays."},
    {"pad{n}End", "Where in its sound the pad stops, or where its loop turns back."},
    {"pad{n}Loop", "In Loop mode, where the repeat begins: the pad plays from Start, then loops from here to End."},
    {"pad{n}Pan", "Places the pad from left to right."},
    {"pad{n}Fade", "The crossfade at the loop's seam and at every jump the pad makes, so nothing clicks."},
    {"pad{n}Attack", "How long the pad takes to rise to full level after a hit."},
    {"pad{n}Hold", "How long the pad stays at full level before it decays."},
    {"pad{n}Decay", "How long the pad takes to fall from full level to its sustain level."},
    {"pad{n}Sustain", "The level the pad holds while its note is down."},
    {"pad{n}Release",
     "How long the pad takes to fade once its note is released, or, on a One shot pad, to fade out by End."},
    {"pad{n}Mode", "One shot plays the whole region, Gate plays while the note is held, Loop repeats it while held."},
    {"pad{n}Engine", "Classic reads the sound like tape; Granular, Additive and Spectral resynthesise it, keeping "
                     "Speed and Tune apart."},
    {"pad{n}Reverse", "Plays the same region backwards."},
    {"pad{n}Mute", "Silences the pad without changing its pattern."},
    {"pad{n}Solo", "Plays only the soloed pads."},
    {"pad{n}Choke", "Pads in the same group cut each other off, as a closed hat cuts an open one."},
    {"pad{n}Bus", "Sends the pad to the Body bus or the Air bus, each with its own level."},
    {"pad{n}Output", "Sends the pad to Main or to a separate stereo output bus, keeping its Bus and Output levels; "
                     "loading a kit leaves it alone."},
    {"pad{n}Size", "Granular: how long each grain lasts."},
    {"pad{n}Density", "Granular: how many grains overlap; a new one starts every Size divided by Density."},
    {"pad{n}Jitter", "Granular: moves each grain's read point at random, for a looser, grainier sound."},
    {"pad{n}Spread", "Granular: places each grain at random across the stereo field."},
    {"pad{n}Smooth",
     "Granular: 0 splices the grains as they fall; 100% lines each up with the last for a clean stretch."},
    {"pad{n}Spacing", "Granular: how far apart in the sound the taps read."},
    {"pad{n}Taps",
     "Granular: how many streams of grains play, each further along the sound and quieter than the last."},
    {"pad{n}Taper", "Granular: the window each grain fades in and out with: smooth, sharp, plucked or swelling."},
    {"pad{n}Fill", "Spectral: from the sound's own phases, which keep its tone, to noise in every band."},
    {"pad{n}Blur", "Spectral: how long each frequency's level lingers, smearing the sound in time."},
    {"pad{n}Sift", "Spectral: keeps only the strongest frequencies, from all of them at 0 to a few peaks at 100%."},
    {"pad{n}Low", "Spectral: nothing below this frequency sounds."},
    {"pad{n}High", "Spectral: nothing above this frequency sounds."},
    {"pad{n}Comb", "Spectral: a comb across the frequencies at the played pitch, for a metallic ring."},
    {"pad{n}Partials", "Additive: how many partials sound, strongest first."},
    {"pad{n}Wobble", "Additive: 0 holds every partial at its steady pitch; 100% follows how it moves in the sound."},
    {"pad{n}OddEven", "Additive: tips the balance toward the odd partials or toward the even ones."},
    {"pad{n}Inharmonic", "Additive: squeezes or stretches the spacing of the partials."},
    {"pad{n}Shift", "Additive: moves every partial by the same number of hertz, so harmonics part from each other."},
    {"pad{n}Noise", "Additive: the level of the sound's noisy part, played beside the partials."},
    {"pad{n}Formant", "Spectral and Additive: moves the sound's formants in semitones without moving its pitch."},
    {"level", "The level of the whole kit after both buses."},
    {"swing",
     "Delays every second sixteenth of the pattern; dragged MIDI keeps what the macros add, not Motion or other "
     "sources."},
    {"tune", "Transposes every pad in semitones, on top of each pad's own tune."},
    {"speed", "Makes every pad move faster or slower, multiplied into each pad's own speed."},
    {"bodyLevel", "The level of the pads sent to the Body bus."},
    {"airLevel", "The level of the pads sent to the Air bus."},
    {"tempo", "The pattern's speed when it does not follow the host."},
    {"followHost", "Plays the pattern at the host's tempo and position; armed by Play, it sounds while the host runs."},
    {"matchHits", "Evens out the pads' loudness, so a new sound sits at the level of the one it replaced."},
    {"mod{n}On", "Turns the Motion modulator on or off."},
    {"mod{n}Rate", "The length of one cycle in note values."},
    {"mod{n}Phase", "Where in its cycle the modulator starts, in degrees."},
    {"mod{n}Depth", "How much the modulator sends."},
    {"mod{n}Shape", "The shape the modulator plays: a waveform, a drawn curve, a random drift or an ADSR."},
    {"mod{n}Follow", "Locks the modulator's clock to another modulator's."},
    {"mod{n}Ratio", "How much faster or slower the modulator runs than the one it follows."},
    {"mod{n}Mode", "Runs the modulator with the song, restarted by hits, once as an envelope, or free in hertz."},
    {"mod{n}Hz", "The modulator's rate in hertz when it runs free."},
    {"mod{n}Sustain", "In Envelope mode, where the modulator holds (or loops back to) while a note is held."},
    {"mod{n}Loop", "In Envelope mode, loops the modulator from its start to the sustain point while a note is held."},
    {"mod{n}Feel", "Plays the cycle straight, dotted or as a triplet."},
    {"mod{n}Speed", "Plays the modulator faster or slower in musical steps, staying in sync."},
    {"mod{n}Swing", "Delays every second sixteenth of the modulator."},
}};

} // namespace kd
