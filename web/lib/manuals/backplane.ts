// Backplane's manual: its pages and every parameter, as products/backplane's code makes them
// (core/include/bn, engine/src/engine.cpp and modules.h, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const LANES = ["A", "B", "C"] as const;

const laneParameters = (): Record<string, string> =>
  Object.fromEntries(
    LANES.flatMap((lane) => [
      [`lane${lane}Mod{n}`, "Bypass passes the lane through untouched."],
      [
        `lane${lane}Amt{n}`,
        "The page names it for the module: Drive, FM Index, Lock, Rattle, Morph, Punch, Mix, Crush or Depth.",
      ],
      [
        `lane${lane}Tone{n}`,
        "The page names it for the module: Bias, Delay, Ratio, Pitch, Shift, Cutoff, Voicing, Chirp Hz, Shift Hz, Clock or Center.",
      ],
      [
        `lane${lane}Char{n}`,
        "The page names it for the module: Mix, Damp, Chaos, Stiff, Res, Topology, Fold, Dispersion, Spread/FB, Bits or Feedback.",
      ],
    ])
  );

const manual: ProductManual = {
  intro: [
    "Backplane is a multi-effect that splits a sound into three lanes, treats each lane on its own and puts them back together. It splits by character (the steady tones, the transients and the noise), by frequency (low, mid and high), into sub, mid and side, or into three parallel copies. With every slot on Bypass, each split adds back up to the sound you put in.",
    "Each lane runs through two slots chosen from eleven effects: a waveshaper whose curve you draw, a self-modulating delay, a pitch-following oscillator, a metal resonator, a formant filter, a ladder filter, an overdrive and folder, a transient shaper, a frequency shifter, a crusher and a phaser. The lanes can feed each other in a ring, and the whole finishes through a filter, a tilt EQ, a mono sub and a true-peak limiter.",
  ],
  quickStart: [
    "Insert Backplane on an audio track or bus and play audio through it. No audio to hand? Pick a loop from AUD on the stage’s top strip (Neuro Bass, Drum Break, Choir Pad or Pluck Arp): it plays through Backplane at the host’s tempo, added to any input.",
    "Choose the split on the top strip: STN, 3-Band, M/S + Sub or Parallel. The three rows under the analyser are the lanes, named for what each holds. Click a row’s S to hear that lane alone.",
    "Click a row, or its station along the bottom, to open the lane’s page. Pick a module for each slot, then drag the handle on the picture: sideways sets slot 1’s Tone, up and down its Amt.",
    "Drag the puck on the analyser. Morph X pushes every slot’s Tone, and Morph Y every slot’s Amt and Char, so one gesture moves all six effects at once.",
    "Open the library from the preset name. The 100 factory sounds include eight in Signature. Try Pirate Radio on Drum Break. Turn Dial to change the attack, then raise Wobble to bring in the quarter-note sweep on Mod 2.",
    "Click DRAG WAV at the analyser’s top right to render two bars of the audition loop through your settings. When it reads Drag WAV · 2 bars, drag it onto a track.",
  ],
  examples: [
    {
      title: "Let the snare push the cymbal wash aside",
      preset: "Break Transient Scalpel",
      setup:
        "Loop two bars of a break with a ride over the snare. In the second bar, keep a softer ghost note just before the backbeat. Use that quieter hit to decide how much of the break should trigger the effect.",
      steps: [
        "Keep STN and solo lane B. Switch Trans Chirp to Bypass while you listen to the split. At 70% Split Focus you should hear short attacks. If the ghost is missing, try 50%. Solo C instead to check what’s left of the ride.",
        "Restore Trans Chirp on B. Set Punch to 45% and Dispersion to 20%. Turn off all solos. This puts a short edge back on the transient while C still carries the shifted, crushed wash.",
        "Open the matrix. The preset routes Env B to Lane C Gain at −22%. Compare zero with −40%. Each attack in B now turns down the wash. Env B reads the lane before its effects, so you can change Punch without changing the trigger.",
        "Bring the kick and bass back and choose the shallowest cut that lets the ghost lead into the snare.",
      ],
      listen:
        "Listen between the two snares. If the ride vanishes on every hat, raise Split Focus and check B again. If the ride dips too far on the backbeat alone, pull the route back toward −22%.",
      controls: [
        "splitFocus",
        "laneBSolo",
        "laneBAmt1",
        "laneBChar1",
        "laneCGain",
      ],
    },
    {
      title: "Answer a centred bass riff with moving sides",
      preset: "Sub-Locked Growl Rack",
      setup:
        "Loop four bars of a detuned stereo bass. Repeat exactly the same two-bar riff twice. Keep its centre line playing through the drop and let the wide, filtered answer arrive on the repeat.",
      steps: [
        "Keep M/S + Sub and Low Split at 125 Hz. Solo A for the bottom octave, B for the centre above the split and C for the left–right difference. If C is silent, check the source in stereo before adding any effects.",
        "On A, set slot 1 to Bypass to take the waveshaper off the bass foundation. On Master, set Mono Below to 125 Hz with Sub Shield on. Low Split chooses what reaches each lane. Mono Below catches lows created later by the effects.",
        "Clear the solos and mute C. Shape B’s Post-P1 Cutoff until you can follow the riff over the kick. Leave the second slot’s Pedal Drive in place.",
        "Unmute C. Automate Lane C Gain from −18 dB to 0 dB across the last beat of bar two. Mod 2 already moves Z-Plane Morph before the phaser, so the new width has a rhythm of its own.",
      ],
      listen:
        "Check in mono. You should still recognise the repeat. If all the character lives at the edges, raise B’s Topology from 62% to 70% for a stronger vowel and reduce C Width from 140% toward 100%.",
      controls: [
        "splitLowHz",
        "subSplit",
        "laneBTone1",
        "laneCGain",
        "laneCWidth",
      ],
    },
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage’s top strip holds the split, AUD (the audition loop) and the source strip: Mod 1 to 6, Env A, Env B, Env C, Side Env, Centroid, Flux and the matrix. Below it the analyser draws each lane’s spectrum live, with the Morph puck over it, the mono sub region when Sub Shield is on, and the cross-lane feedback while Bus Feedback is up. Under the analyser are the three lane rows, each with its modules, its level, and M and S to mute and solo it. Along the bottom are the stations, Split, Lane A, Lane B, Lane C, LUT Lab, Master and Motion; click one to open its page in the deck.",
    "Backplane opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size. The macro bar’s right end reads the oversampling, the latency and the split, and opens the Master page. Backplane’s latency is the same in every split, so a 50% Mix never comb-filters; Quality changes it.",
    "Backplane takes MIDI as well as audio. A held note sets the pitch of Loopback FM, Schumann PLL, Rattle SAV and Key Crush, restarts the Retrig and Envelope modulators, and feeds the Note, Wheel and Pressure sources.",
  ],
  pages: [
    {
      title: "Split",
      body: [
        "SPLIT MODE decides what each lane holds. STN splits the sound, frequency by frequency, into Sines (steady tones, Lane A), Transients (Lane B) and Noise (Lane C); at every frequency the three add up to one. 3-Band splits at Low Split and High Split into Low, Mid and High, with Linkwitz–Riley crossovers that add back flat. M/S + Sub sends everything below Low Split to Lane A, and above it the mid to Lane B and the side to Lane C. Parallel gives each lane a third of the whole sound.",
        `The picture shows the split: in STN, the three masks against how tonal or how sudden a frequency is, with a handle for Split Focus; otherwise each lane’s response, with handles for the split frequencies. Bus Feedback feeds each lane’s output into the next one’s input, C into A, A into B and B into C, softly limited and with DC removed; high settings ring on after the input stops. QUALITY oversamples the lanes 1×, 2× or 4×; at 1× Fast the STN analysis is also shorter, which lowers the latency. ${ON_RENDER} Drag WAV renders at it too.`,
      ],
      sections: ["Split"],
    },
    {
      title: "Lanes A, B and C",
      body: [
        "Each lane page holds the lane’s two slots, SLOT 1 MODULE and SLOT 2 MODULE, with Amt, Tone and Char for each, the lane’s Gain and Width, and Mute and Solo. The title names the lane’s part of the split (Sines, Low, Sub or Bus A for Lane A). The picture draws the drawn curve for LUT-ADAA, the filter’s response for Z-Plane, Post-P1 and the phaser, and the lane’s live spectrum for the others. Its handle sets slot 1’s Tone sideways and Amt up and down.",
        "LUT-ADAA drives the lane into the curve drawn on the LUT Lab page: Drive, Bias (shifts where the sound sits on the curve) and Mix. Loopback FM feeds the lane through a short delay that modulates itself: FM Index, Delay (the loop’s pitch) and Damp (darker and wider). Schumann PLL is an oscillator that locks to the input’s pitch and goes silent with it: Lock (its level), Ratio (from an octave below through unison, a fifth and an octave to a twelfth above) and Chaos (looser, brighter tracking). Rattle SAV is four metal-plate modes that rattle when struck hard: Rattle (level), Pitch and Stiff (harder, longer ringing, more rattle).",
        "Z-Plane is a formant filter of seven peaks morphing through four shapes: Morph, Shift (±1.5 octaves) and Res. Post-P1 is a resonant 24 dB/octave ladder low-pass: Drive (also its resonance), Cutoff, and Topology, which crossfades between 35% and 70% into a bank of five talking band-passes. Pedal Drive is an overdrive and a wavefolder: Drive, Voicing (one of six voicings, Bright, Mid, Scoop, Octave, Bounce or Metal, in sixths of its range) and Fold. Trans Chirp lifts the attack and lowers the body with Punch, then smears the phase through up to sixteen all-passes around Chirp Hz, set by Dispersion, without changing the level.",
        "Bode Shift moves every frequency up or down by the same number of hertz: Mix, Shift Hz (none at the middle, fine near it, about ±520 Hz at the ends) and Spread/FB (left and right apart by up to 32 Hz, plus feedback). Key Crush lowers the sample rate and bit depth: Crush (level), Clock and Bits (from 14 down to about 3.5, off at the bottom). The 12-Pole Phaser has Depth, Center and Feedback (none at the middle, negative below it); the right channel sits 18% higher. It has no sweep of its own: route a modulator to Center. Loopback FM, Schumann PLL, Rattle SAV and Key Crush follow a held MIDI note.",
      ],
      sections: ["Lane A", "Lane B", "Lane C"],
    },
    {
      title: "LUT Lab",
      body: [
        "The LUT Lab draws the waveshaper that every LUT-ADAA slot plays: input along the bottom from −1 to +1, output up the side. Drag a point to move it; the two end points move only up and down. Double-click empty space to add a point (up to sixteen), double-click a point to remove it, and right-click a segment to cycle it through Smooth, Line and Hold. SHAPER PRESETS loads Tube, Fold, Step, Diode, SineFold, Rectify or Linear.",
        "While sound plays, a dot shows where it sits on the curve. Every edit is heard at once, with its aliasing held down, and is one undo step; the curve is saved with the session and the preset, and A and B keep their own. LUT Drive and Lane A’s first slot sit beside the curve, with Morph X and Y, Mix and Output.",
      ],
      sections: ["LUT Lab"],
    },
    {
      title: "Master",
      body: [
        "The three lanes add up, then pass through POST FILTER (Lowpass, Bandpass, Highpass or Notch, a state-variable filter), the Tilt EQ pivoting at 1 kHz, Width and, with LR4 Mono Sub Shield on, a crossover that makes everything below Mono Below mono. The picture draws the filter and tilt together, with a handle for Filter and Resonance, and the sub crossover faint, with its own handle.",
        "Mix then blends this with the dry sound, Output sets the level, and the 4× True-Peak Limiter holds the peaks, between samples too, at Ceiling. The dry sound is delayed and filtered to match, so a part-way Mix doesn’t comb-filter. The latency is the same with the limiter on or off.",
      ],
      sections: ["Master"],
    },
    {
      title: "Motion",
      body: [
        "Six modulators, Mod 1 to Mod 6, each with its own page. Each has a shape (Sine, Triangle, Ramp Up, Ramp Down, Square, S&H, Custom, Drift or ADSR), a mode (Sync, Retrig, Envelope, Free or Free R), a length or rate, Feel, Speed, Phase, Swing and Depth. Retrig, Envelope and Free R restart on a MIDI note sent to Backplane. Follow makes a modulator play another’s shape at a ratio. Mod 1 and Mod 2 are on in a new instance; the rest are off. Motion, on the matrix page, scales what every modulator sends.",
        "The matrix holds thirty-two routes. Its sources are the six modulators; Env A, Env B and Env C, each lane’s level before its slots; Side Env, the envelope of Backplane’s optional external stereo sidechain input; Centroid, the input’s brightness; Flux, how fast its spectrum changes, high on onsets; Wheel (CC1), Pressure (channel or poly aftertouch) and Note (0 at C4, ±1 three octaves away); and the eight macros. Its destinations are Backplane’s continuous values. In a new instance the macros are Drive, Punch, Shift, Morph, Split, Space, Filter and Chaos, and Mod 1 and Mod 2 move Lane A’s and Lane C’s second Tone.",
      ],
      sections: [
        "Matrix",
        "Mod 1",
        "Mod 2",
        "Mod 3",
        "Mod 4",
        "Mod 5",
        "Mod 6",
      ],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, so a controller’s first bank holds them.",
    perfX: "The puck’s sideways position on the analyser.",
    perfY: "The puck’s height on the analyser.",
    mix: "It comes after the master filter, tilt, width and sub.",
    ...laneParameters(),
    busFeedback: "High settings ring on after the input stops.",
    subShield: "It acts after the master filter and width.",
    limit: "It is 4× oversampled.",
    quality:
      "1x Fast also shortens the STN analysis, so it has the lowest latency.",
    auditionLoop: "Drag WAV renders it; with Off, it renders Drum Break.",
    "mod{n}Mode":
      "Sync follows the host’s position; Retrig restarts on each MIDI note; Envelope plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
    "mod{n}Shape":
      "Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release.",
  },
};

export default manual;
