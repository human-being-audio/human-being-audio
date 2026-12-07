// Prism Vein's manual: its pages and every parameter, as products/prism-vein's code makes them
// (core/include/pv/params.h, chords.h and resonator.h, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Prism Vein is a chord resonator and colour effect. Whatever comes in (drums, a reese, a growl, a pad) rings out in a chord: the one its four chord slots step through with your bars, or the one you hold on MIDI. Four engines do the ringing: Lattice, Comb, Vocoder and Freeze.",
    "The colour is mixed back over the dry sound, and only above Sub Lock: the sub passes around it untouched and in phase, the Shield passes the hits around it dry, and the Tame cuts any resonance that stands out of its neighbours. A level matcher keeps the coloured sound at the dry sound’s loudness, so Color changes the colour, not the level.",
  ],
  quickStart: [
    "Insert Prism Vein on an audio track or bus and play a drum loop, a bass or a pad through it. A new instance rings in F m9, Db maj7, Ab and Eb sus2, holding the first.",
    "Open the library from the preset name. The factory presets are sorted into Resonate, Drums, Bass, Vocode, Freeze and Utility.",
    "Set the chord on the stage’s keyboard: click a key to add or remove that note, and Shift-click a key to make it the root. Click one of the four chords under the keyboard to edit it; while Progression is Hold, the chord you click is also the one that plays.",
    "To step through the chords, open the Chords page and set Progression to 1/2 bar, 1 bar, 2 bars or 4 bars. The chords follow your host’s position.",
    "Or play the chord: send a MIDI track to Prism Vein and hold notes. By default a held MIDI chord takes over from the progression, and MIDI hold keeps it after you let go.",
    "Set how much of the sound is coloured with Mix on the stage, and how long it rings with Decay on the Colour page. Raise Shield to keep the hits sharp.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. Along the stage’s top are the input’s meter, Mix (Color), the latency your host compensates for, whether a sidechain is connected and heard, and the source strip, captioned Motion: M1 to M4, In, SC, Hit, Vel, Key, Whl, AT, Rnd and the matrix. A modulator’s chip opens its page; the others open the matrix.",
    "Under them is the prism: the output’s spectrum over the last four seconds as a heat map, with each chord note’s partials drawn through it as veins in that note’s colour. Under Sub Lock it is shaded and marked Mono below (or Dry below, with Sub Mono off); at its right edge the input and output are drawn side by side, with the tame’s cut per band. Three handles move Shift (the root’s vein, on the right), Sub Lock (on the left) and Tame Focus (at the right edge). Dragging Shift moves in whole semitones while Shift sits on one. Beside the prism, the chord panel names the chord it pulls toward and where it comes from, with the keyboard and the four chords.",
    "Along the stage’s bottom are the eight stations: Colour, Chords, Space, Vowel, Shield, Sub, Tame and Output, each with a small picture and its main value. Click one to open its page in the deck. The macro bar’s right end shows the chord playing, the glide and Quality, and opens the Chords page. Prism Vein opens on the Colour page at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
    "A sound goes through it in this order: Input; a split at Sub Lock, where the sub goes around the colour; the Shield, which sends the hits around it; the engine, rung by everything above Sub Lock; the Vowel; the level matcher and Color; Grit and Air on the coloured body; then the sub and the hits back in, Output and the ceiling. The sidechain input, for the Vocoder’s carrier and the Sidechain source, is off until you turn it on in your host.",
  ],
  pages: [
    {
      title: "Colour",
      body: [
        "The Colour page changes with the engine. Lattice puts a tuned resonator on every partial of every chord note, up to 16 a note, in four series. Comb rings a tuned comb on each chord note, with Drive saturating inside its loop so the ring growls. Vocoder lays the input’s band levels on a carrier: the chord played by saws, pulses or tuned noise, or the sidechain. Freeze holds a cloud of what came in and sings it back as sines at the chord’s exact partials. Switching engines crossfades. The left column holds the engines, SERIES on the Lattice, CARRIER on the Vocoder, and the Freeze switch.",
        "Decay is how long a resonance takes to fall 60 dB at and below 200 Hz; Damp shortens it above, so the top dies sooner. On the Lattice and the Comb the RING strip under the response shows that time across the spectrum, with a handle for Decay at the bottom and one for Damp at 3.2 kHz. On the Lattice, the handle on the root’s highest partial moves Partials sideways and Tilt up and down. On the Comb, a handle on the right moves Drive. On the Vocoder, a handle moves Bands sideways and Morph up and down, over the bands and the input and output spectra. The Freeze page draws the partials the cloud is sung on.",
        "Freeze holds the colour. The Lattice and the Comb stop listening and ring on, for a minute to −60 dB, at the level they rang at. The Vocoder and the Freeze engine hold the spectrum they have and sing it on the chord’s partials.",
      ],
      sections: ["Colour"],
    },
    {
      title: "Chords",
      body: [
        "PROGRESSION is Hold, which plays CHORD, or steps through the chords every 1/2 bar, 1 bar, 2 bars or 4 bars of your host’s position, starting from CHORD at bar 1 and skipping empty slots. With the host stopped, it runs on at the host’s tempo. The grid shows the four chords by pitch class: click a cell to add or remove that note, and Shift-click to make it the root. Each chord is voiced from its root, placed between A2 and G#3, with its other notes above it within the octave.",
        "CHORDS FROM sets where the chord comes from. Progression ignores MIDI. MIDI waits for a held chord and colours nothing until one comes. MIDI, else progression plays a held chord when there is one and the progression otherwise. A MIDI chord plays the notes as you hold them, up to the lowest twelve, and the sustain pedal holds them. MIDI hold keeps the chord after you let go, until you play the next one. The pitch wheel bends the chord two semitones each way, or as far as an RPN 0 message from your controller sets.",
        "SHIFT, DETUNE, GLIDE, OCTAVE and TUNING set how the chord is played. QUALITY oversamples the grit 1×, 2× or 4×; it changes the latency, and presets and undo leave it alone. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step.",
      ],
      sections: ["Chords"],
    },
    {
      title: "Space",
      body: [
        "The picture places every partial across the stereo field (left to right) by its frequency (up), each dot as large as the partial is loud. Width spreads the partials about their chord note, and the chord notes about the root, which sits in the middle. Spin turns each partial around the field at its own rate, between half and one and a half times Spin Rate, so no two move together. Its handle moves Width sideways and Spin up and down.",
        "Below Sub Lock the sound stays mono with Sub Mono on, whatever Width does.",
      ],
      sections: ["Space"],
    },
    {
      title: "Vowel",
      body: [
        "Vowel speaks the colour through three formants, as a voice shapes a vowel: A, E, I, O and U, and every blend between them. Talk sets how much of the colour goes through them; at 0 the vowel is off. Size moves all three formants up or down, as a smaller or larger throat.",
        "Click a vowel in the left column, or drag the handle on the response: sideways for Vowel and up for Talk. The vowel shapes only the colour, never the dry sound, the sub or the hits.",
      ],
      sections: ["Vowel"],
    },
    {
      title: "Shield",
      body: [
        "The Shield keeps the hits sharp. It measures how suddenly the sound above Sub Lock rises (its crest), and the sharper the rise, the more of it passes around the colour, dry. Shield sets the most it passes; Sensitivity lowers the crest a sound needs to count as a hit. The detector ignores the low end, so a sub does not trigger it.",
        "The picture draws the share that passes dry against the crest, with a dot where the detector is now. Drag the handle at the foot of the curve for Sensitivity and the one at the right for Shield. The hits still ring the colour; the Shield only keeps their attack dry.",
      ],
      sections: ["Shield"],
    },
    {
      title: "Sub",
      body: [
        "Below Sub Lock, a Linkwitz-Riley crossover (24 dB per octave) sends the sound around the colour, untouched and in phase with the rest; with Sub Mono on, it is mono. Sub Level sets its level. The colour itself is cut below Sub Lock with the same slope, so it adds nothing down there.",
        "The picture draws the sub (light) and the body (ink) from 20 Hz to 1 kHz. The handle on the split moves Sub Lock, and the handle at 30 Hz moves Sub Level.",
      ],
      sections: ["Sub"],
    },
    {
      title: "Tame",
      body: [
        "The tame cuts a resonance that stands out of its neighbours, hardest near Focus and less far from it. On the Lattice it turns down each partial that rings louder than the partials in its own and the neighbouring critical bands. On the Vocoder and Freeze it works on each frequency of the spectrum against those around it. On the Comb it is one cut at Focus, deeper as the comb rings louder, by up to 10 dB.",
        "The picture shows the cut now in each of the 24 critical (Bark) bands, and in ink the most it will cut at each frequency. Drag the handle sideways for Focus and up and down for Tame.",
      ],
      sections: ["Tame"],
    },
    {
      title: "Output",
      body: [
        "Grit drives the coloured body (not the sub or the hits) through the SHAPER, oversampled at Quality; the sub and the hits take the same delay, so they stay in time. Air is a high shelf at 7.6 kHz on the coloured body. Then the sub and the hits come back in, and Output sets the level.",
        "The Ceiling switch (the Limit parameter) soft-clips the sample peaks from 78% of the ceiling up to it. With it off, a soft guard from about +8 dBFS, bounded at +12 dBFS, stays. The picture draws the ceiling’s curve from −24 to +6 dB in, with a dot at the output’s peak while it sounds; drag its handle to set Ceiling. The top bar’s meter shows the output’s peaks after the ceiling.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion",
      body: [
        "Four modulators, Mod 1 to Mod 4, each with its own page. Each has a shape (Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift or ADSR), a mode (Sync, Retrig, Envelope, Free or Free R), a length or rate, Feel, Speed, Phase, Swing or Sustain, and Depth. Retrig and Envelope start on each MIDI note, and on each hit the Shield hears while no note is held. In Envelope mode a modulator plays once, holds at Sustain while a note is held, and with Loop to sustain on repeats up to it. Mod 1 starts on, a sine over 2 bars; the others start off.",
        "The matrix holds thirty-two routes. Its sources are the four modulators, Input (the input’s level, from −60 dBFS to 0 dBFS), Sidechain (the sidechain’s level), Transient (how much of the sound is a hit right now), Velocity, Key (the chord’s root, 0 at C3 and ±1 two octaves either side), Wheel (CC1), Pressure (channel or poly aftertouch), Random (drawn anew at every chord change) and the eight macros. Its destinations are Prism Vein’s continuous values except Bands and the macros, grouped as Colour, Engines, Chords, Space, Vowel, Shield, Sub, Tame, Output and Motion. A new instance sends Mod 1 to Color, the wheel to Talk and pressure to Spin, and names its macros Bright, Ring, Stretch, Growl, Punch, Spin, Shift and Width.",
      ],
      sections: ["Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
    {
      title: "Latency and demo",
      body: [
        "Two settings have no control in the editor; both are host parameters your host can’t automate. Latency is Spectral or Zero. Spectral delays everything by 1024 samples (21.3 ms at 48 kHz) plus the grit’s oversampling, so the Vocoder and Freeze can work and switching engines never moves the sound in time. Zero drops those 1024 samples, leaving only the grit’s delay (one sample at 1×); the Vocoder and Freeze then play as the Lattice. The stage’s Latency readout shows the delay your host compensates for.",
        "Demo Loop adds a built-in neuro reese and break to the input, at your host’s tempo (held between 60 and 220 BPM), so you can hear a preset with nothing playing through it. The library’s fingerprints are measured from it.",
        "Changing Latency or Quality restarts the engine and tells your host the new latency. Presets, undo and A/B leave all three alone.",
      ],
      sections: ["Setup"],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    engine:
      "The colour engine: Lattice (a resonator on every partial), Comb (a comb on each chord note), Vocoder or Freeze. Switching crossfades.",
    color:
      "How much of the body above Sub Lock is coloured: 0% the dry body, 100% the engine alone, held at the dry body’s loudness. The stage shows it as Mix.",
    decay:
      "How long a resonance takes to fall 60 dB at and below 200 Hz; Damp shortens it above. On Freeze, how fast the cloud lets go.",
    shift: "Transposes the chord the colour pulls toward.",
    tilt: "The partials’ level per octave up the series, against the fundamental.",
    damp: "Shortens the ring above 200 Hz: at 100% each octave rings half as long. On the Comb, it darkens the loop, from 18 kHz down six octaves.",
    partials:
      "How many partials each chord note rings with, on the Lattice and Freeze. A fraction fades the last one in.",
    stretch:
      "Bends the series upward: at 100%, partial n sits at its ratio to the power 1.5.",
    series:
      "The Lattice’s partials: Harmonic (1, 2, 3…), Odd (1, 3, 5…), Bell (a church bell’s, its hum an octave below) or Bar (a free bar’s modes, 1, 2.76, 5.40, 8.93…).",
    drive:
      "Saturation inside the Comb’s loop, up to ten times the gain into its soft clip, so the ring growls as it sustains.",
    detune:
      "Pulls the chord’s notes apart: every note above the root moves half of it, alternately up and down.",
    morph:
      "The Vocoder: 0% lays the input’s band levels on the carrier; 100% is a cross of the input and the carrier.",
    bands:
      "How many Vocoder bands, spaced evenly in pitch from 80 Hz to 16 kHz. Not a modulation destination.",
    carrier:
      "What the Vocoder sings with: the Sidechain, or the chord as saws, pulses, or noise tuned to the chord’s partials. Sidechain plays the saw chord while no sidechain is heard.",
    freeze:
      "Holds the colour: the Lattice and Comb stop listening and ring on; the Vocoder and Freeze hold their spectrum and sing it on the chord’s partials.",
    shimmer: "Adds the octave above each partial, on the Vocoder and Freeze.",
    progression:
      "Hold plays Chord; the others step through the chords every half bar, bar, 2 bars or 4 bars of the host’s position.",
    chord:
      "The chord Hold plays, and the one a progression starts from at bar 1.",
    octave: "Moves the chord, and a MIDI chord, by whole octaves.",
    glideMs:
      "How long a new chord’s notes take to glide 90% of the way from the last.",
    width:
      "Spreads the partials and chord notes across the stereo field: 50% as voiced, 0% mono, 100% twice as wide.",
    spin: "How far each partial turns around the stereo field, each at its own rate.",
    spinRate:
      "How fast Spin turns: each partial between half and one and a half times this.",
    vowel:
      "The vowel the formants speak: A, E, I, O or U, or a blend between two, read as “A-E 40%”.",
    talk: "How much of the colour speaks through the vowel. At 0 the vowel is off.",
    size: "Moves the formants up or down, as a smaller or larger throat.",
    shield:
      "The most of a hit that passes around the colour, dry. At 0 everything above Sub Lock is coloured.",
    shieldSens:
      "Lowers how sharp a rise must be to count as a hit, so more of the sound passes dry.",
    subLockHz:
      "Where the crossover sends the sub around the colour; the colour is cut below it too.",
    subLevelDb: "The sub’s level.",
    tame: "How hard the tame cuts a resonance that stands out of its neighbours, by up to 17 dB (10 dB on the Comb).",
    tameFocusHz:
      "Where the tame cuts hardest; far from it, it cuts about a quarter as hard. On the Comb, where its one cut sits.",
    tameSelect:
      "How far a resonance must stand out before the tame cuts it: higher cuts smaller peaks. On the Comb it narrows the cut.",
    grit: "Drives the coloured body through the Shaper, oversampled at Quality. The sub and the hits stay clean.",
    gritType: "Which of the eleven shapers Grit drives.",
    airDb: "A high shelf at 7.6 kHz on the coloured body.",
    inputDb: "The level into Prism Vein, before everything.",
    outputDb: "The output level, before the ceiling.",
    ceilingDb: "The highest sample peak the ceiling lets out, with Limit on.",
    limitOn:
      "Soft-clips the output from 78% of the ceiling up to it. Off, a soft guard from about +8 dBFS stays. The Output page labels it Ceiling.",
    "mod{n}Speed":
      "Reads the modulator’s cycle faster or slower, in musical steps from ÷4 to ×4. Host automation can move it.",
    carrierTilt:
      "Tilts the Vocoder’s carrier around 1 kHz, by up to 6 dB per octave either way.",
    hold: "Keeps a MIDI chord after you let go of the keys, until you play the next one. The Chords page labels it MIDI hold.",
    tuning:
      "Equal; Just, which tunes each note to a pure ratio from the root; or Neuro, which stretches every octave slightly (to 2.0045).",
    subMono: "Makes everything below Sub Lock mono.",
    chordSource:
      "Progression ignores MIDI; MIDI colours only while a chord is held; MIDI, else progression plays a held chord, and the progression otherwise.",
    latencyMode:
      "Spectral delays everything by 1024 samples plus the grit’s; Zero drops the 1024, and the Vocoder and Freeze play as the Lattice.",
    quality:
      "How far the grit is oversampled. It changes the latency; presets and undo leave it alone.",
    demo: "Adds a built-in neuro reese and break to the input at the host’s tempo. Not saved in presets or undo.",
    "mod{n}On": "Turns the modulator on. Off, it sends nothing.",
    "mod{n}Rate":
      "The modulator’s length, from 32 bars to 1/32, in every mode but Free and Free R.",
    "mod{n}Phase": "Where the modulator’s cycle starts.",
    "mod{n}Depth": "How far the modulator moves what it is routed to.",
    "mod{n}Shape":
      "The modulator’s wave. Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release.",
    "mod{n}Follow":
      "Own, or another modulator whose shape this one plays at Ratio.",
    "mod{n}Ratio": "How fast a follower runs against its leader.",
    "mod{n}Mode":
      "Sync follows the host’s position; Retrig restarts on each note or hit; Envelope plays once from it; Free and Free R run in Hz, Free R restarting on each note or hit.",
    "mod{n}Hz": "The modulator’s rate in the Free modes.",
    "mod{n}Sustain":
      "In Envelope mode, where the shape holds while a note is held.",
    "mod{n}Loop":
      "In Envelope mode, repeats the shape up to the sustain point while a note is held.",
    "mod{n}Feel":
      "Plays the length straight, dotted (×1.5) or as a triplet (×2/3).",
    "mod{n}Swing":
      "Delays every second sixteenth, in Sync and Retrig: 50% is straight, 75% the most.",
  },
};

export default manual;
