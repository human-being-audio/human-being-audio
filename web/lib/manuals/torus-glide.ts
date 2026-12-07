// Torus Glide's manual: its pages and every parameter, as products/torus-glide's code makes them
// (core/include/tg/params.h, manifold.h, pad.h and chord_matrix.h, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Torus Glide is a synthesizer for pitch that keeps moving. It plays one note at a time as five voices, in one of three modes. Spiral is a Shepard-Risset tone whose pitch climbs or falls for ever, in time with the bar. Copedent bends five voices from chord to chord through four chords, as a pedal steel’s pulls do. Möbius runs the same four chords round in a loop that comes back an octave higher each time, so the chords rise without end.",
    "Under all three a mono sub holds the low end still. Above it, the sound goes through a shaper, a filter, a pulsing Risset gate and a halo reverb. You play it from a keyboard or by dragging on the world, the picture in the middle of the window, which draws every pitch the engine plays.",
  ],
  quickStart: [
    "Insert Torus Glide on an instrument track and hold a note. The note is the root, and the five voices are built on it. It plays one note at a time: releasing a note returns to the one still held.",
    "No keyboard to hand? Hold the stage’s note readout to play the Root Key in octave 2, or click DRONE to keep it playing.",
    "Pick a world from the tabs along the top of the stage. Spiral, Möbius and Copedent also switch the mode to match.",
    "Drag on the world. Pressing on it plays the world, and the two readouts in its corners say what X and Y are doing. In the Spiral world, X is the spiral’s speed: the middle is locked to the bar, a quarter of the way across stops it, and further left runs it backwards.",
    "In Copedent or Möbius, open the Chords page and drag a chord’s note up or down to change it. Or hold a chord on your keyboard and click Cap A to Cap D to capture it.",
    "Click WAV beside the world to bounce one cycle, then drag it onto a track. Drag MIDI for the five voices as an MPE clip.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. Along the stage’s top are the note readout, DRONE, the six world tabs (Spiral, Möbius, Copedent, Abyss, Risset and Void) and the source strip, captioned Motion: M1 to M4 (the modulators), Env, Vel, Key, Whl, AT, Sld, Rnd, PadX, PadY and Matrix. A modulator’s chip opens its page, and the others open the matrix.",
    "Below them is the world, and beside it a panel. In Spiral the panel draws the bell. In Copedent and Möbius it shows the four chords, A to D, with Auto-lead, Reset and Cap A to Cap D. The WAV and MIDI tiles sit at its foot. Along the stage’s bottom are the eight stations, in this order: Play, Spiral, Chords, Sound, Sub, Shape, Space and Output. Each has a small live picture and its value line; click one to open its page in the deck.",
    "The world is the sound as a picture. Pitch runs up the world. Across it runs the cycle in Spiral, the chords from A to D in Copedent, and A to D and round to A again in Möbius. Every line the engine plays is drawn as bright as it sounds, through the bell, the crossover, the filter and the gate, and while a note sounds a playhead marks where the engine is.",
    "The macro bar’s right end shows the held note and the voicing, and opens the Play page. Torus Glide opens on the Play page at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
  ],
  pages: [
    {
      title: "Play",
      body: [
        "MODE picks how the five voices move: Spiral, Copedent or Möbius. WORLD picks what the world does when you play it, the same six as the stage’s tabs. KEY is the root the drone plays and the key Scale Gravity uses, with SCALE. The held key is the root, and the last key pressed wins. Every new note glides from the last over GLIDE, and a note played while another is held keeps the envelope and the cycle going. The sustain pedal holds notes. The pitch wheel bends the root by two semitones, or as far as an RPN 0 message from your controller sets.",
        "The AMP graph draws the envelope held, then let go: Attack is the time to 90% of the note’s level, which its velocity sets, and Release the time to −60 dB. Drag its handles to set them.",
        "A world acts only while you press on it (Pad Touch) or DRONE holds it (Drone Hold), and it eases in and out. With no key held, either one plays the Root Key in octave 2 by itself. Drag on the world to move its dot; hold Shift for fine moves, and double-click to put the dot back in the middle. With the world focused, the arrow keys move the dot. Each world moves the sound this way:",
        "Spiral: X is the cycle’s speed, from twice as fast backwards at the left edge, through stopped at a quarter of the way and locked to the bar at the middle, to three times as fast at the right edge. Y moves the bell and the filter up or down and adds halo. Möbius: X is the turn’s speed, from −1.5× to +2.5×. Y sets Scale Gravity, adds halo and width, and moves the filter. These two speeds work in the Spiral and Möbius modes; in Copedent there is no cycle to speed up.",
        "Copedent: X sets Morph across the chords and Y sets Pedal Stagger, with the filter opening and more halo as Y rises. Abyss: X dives the bell down by up to 2.2 octaves while it raises Sub-Anchor and Sub Warmth. Y drives harder, opens the filter and adds resonance. Risset: X sets the Risset Gate, up to 96%. Y sweeps the filter, adds resonance and sets the bell’s width. Void: X sets the halo from 18% to full and makes it ring longer. Y adds up to 22 cents of detune and widens the voices.",
        "QUALITY oversamples the shaper 2×, 4× or 8×. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step. Retrigger starts the cycle (the spiral, Möbius’ turn and the Risset gate) again from each note that starts from silence. In Copedent and Möbius, Key switch makes C0 to D#0 switches: each slides the voices to chord A, B, C or D instead of playing, and they stay there until you move Morph in the editor, click a chord or load a preset. In Spiral, or with Key switch off, those keys play as notes.",
        "MPE out sends the five voices from Torus Glide’s MIDI output as an MPE lower zone: one voice on each of channels 2 to 6, each a note at the played velocity whose pitch bend follows the voice as it glides, with CC74 following the filter’s cutoff. MPE BEND RANGE on the Output page sets the range, and Torus Glide sends it to each channel. A voice that would bend past the range is struck again on the note it has reached. The MIDI output carries only these notes: the MIDI that comes in is not passed through.",
      ],
      sections: ["Play"],
    },
    {
      title: "Spiral",
      body: [
        "Spiral is a Shepard-Risset tone. Seven copies of the note, each a ratio above the last, climb together under a bell. A copy fades out as it rises out of the top of the bank and fades back in at the bottom, so the pitch seems to rise for ever and never arrives. RATIO sets the step: an octave, a fifth, a tritone, a minor third or the Bohlen-Pierce step. Each cycle the bank moves one step. Rise climbs, Fall falls, and Pendulum rises a step and comes back within the cycle.",
        "CYCLE sets how long a cycle is, from half a bar to 16 bars. It follows the host’s position while the host plays, and runs on at the host’s tempo while it is stopped. PHASE moves the cycle against the bar. STACK puts a chord on the spiral: each of its notes plays its own seven copies, so the whole chord climbs.",
        "The display draws the bell over frequency, with the partials where the engine has them now. Drag its peak for Bell Center and its shoulder for Bell Width. Bell Center follows the note: it moves three quarters of an octave for each octave the root moves from octave 2. The Spiral’s sub is the root’s copies near 52 Hz, so the low end stays steady while the spiral turns.",
      ],
      sections: ["Spiral"],
    },
    {
      title: "Chords",
      body: [
        "Copedent plays five voices that slide through four chords, A to D. Morph sets where they are: 0% is chord A and 100% is chord D. VOICING loads one of eight packs of four chords; the stage shows each chord’s name. In Möbius the four chords run round in a loop: past D the voices slide on to A an octave higher. Each voice plays four copies an octave apart, wrapped into four octaves under the bell, so the chords rise for ever. With Auto-morph on, Möbius turns once per cycle and Morph offsets the turn; routes from Mod 1 to Mod 4 to Morph are then set aside. Copedent ignores Auto-morph.",
        "The display draws the chords as notes and the voices as ribbons through them. Drag a note up or down to change it, in semitones (Shift moves it freely), from two octaves below the root to four above. Double-click it to put the pack’s note back. Drag between the notes to move Morph, which turns Auto-morph off. The page reads Custom once the chords are your own.",
        "On the stage, click a chord to slide there; that turns Auto-morph off. Hold a chord on the keyboard and click Cap A to Cap D to capture its lowest five notes into that chord; fewer than five are filled out with octaves, and the chords are voice-led again. Auto-lead reorders the voices so each moves as little as it can from one chord to the next. Reset puts the pack’s chords back.",
        "Scale Gravity pulls the voices toward notes as they glide, so a bend lingers near them and passes quickly between them. Scale Wells pulls toward the notes of KEY and SCALE, Just Intonation toward just intervals above voice 1, and Hybrid toward both. Pedal Stagger makes the voices start their move between two chords at different times, in STAGGER ORDER. With Anchor voice 1 as a sub drone on, voice 1 holds chord A’s first note in Copedent.",
      ],
      sections: ["Chords"],
    },
    {
      title: "Sound",
      body: [
        "Every partial and voice is two oscillators of the same timbre, detuned apart by Detune: Reese Saw, Pure Sine, Formant Choir, Wavefold FM, Pulse Sub, Glass Bell or Super Organ. The top display shows two cycles of the pair’s sum (the centre) and difference (the sides).",
        "The BEATING display shows the pair beating over two seconds at the root. Drag its handle sideways for Detune and up for Width. Width sends the pair’s difference to the sides and spreads the chord voices across the stereo field. PULSE WIDTH applies to Pulse Sub only.",
      ],
      sections: ["Sound"],
    },
    {
      title: "Sub",
      body: [
        "A Linkwitz-Riley crossover at Sub X-Over splits the sound. Below it is a mono sine sub; above it is the stereo body that the shaper, the filter, the gate and the halo work on. In Spiral and Möbius the sub is the root’s copies near 52 Hz, silent below 18 Hz and above 180 Hz. In Copedent it is voice 1’s sine.",
        "Sub-Anchor sets the sub’s level, and Sub Warmth adds a saturated, low-passed copy of it. Drag the display’s crossover handle for Sub X-Over and the floor’s handle for Sub-Anchor.",
      ],
      sections: ["Sub"],
    },
    {
      title: "Shape",
      body: [
        "The body goes through the shaper, then the filter, then the Risset gate. SHAPER picks one of eleven curves. Drive pushes the body into it and mixes it in, fully from 80%, oversampled at QUALITY; below 0.5% the shaper is bypassed. Drive also sets the fold of the Wavefold FM and Glass Bell timbres and the drive into the Post-P1 filter.",
        "The filter modes are LP 12, LP 24, Bandpass, Neuro Notch, Post-P1, Stagger 5, FreqShift and VariSlope. Drag the response’s handle across for Cutoff and up for Resonance. FreqShift is not a filter: it moves every frequency by the same number of Hz, up on the left and down on the right, and Cutoff sets how far.",
        "The RISSET GATE display draws the gate over one cycle, with a playhead while a note sounds. Drag it for the gate’s depth.",
      ],
      sections: ["Shape"],
    },
    {
      title: "Space",
      body: [
        "The halo is a chorus and a four-line feedback reverb on the body only; the sub stays dry and mono. It comes after the Risset gate, so it rings on between the gate’s pulses. Space sets both how much is mixed in and how long it rings. The display draws the tail with its time to −60 dB; drag it for Space. Width is here too.",
      ],
      sections: ["Space"],
    },
    {
      title: "Output",
      body: [
        "Output sets the level. With Limiter on, a true-peak limiter with 1.5 ms of look-ahead holds the output under −0.5 dBFS. Off, a soft clip starts at −1.1 dBFS. The latency is the same either way. The display draws the peak in against the peak out, marks the output’s peak, and the page reads how much the limiter takes off.",
        "MPE BEND RANGE sets the pitch-bend range for MPE out (see the Play page).",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Four modulators, Mod 1 to Mod 4, each with its own page. Each has a shape (Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift or ADSR), a mode (Sync, Retrig, Envelope, Free or Free R), a length or rate, Feel, Speed, Phase, Swing and Depth. Follow makes one modulator play another’s shape at a Ratio. A modulator’s note clock starts at each note that starts from silence, and when the world starts the drone. In a new instance, Mod 1 is a 4-bar ramp that moves Morph across the chords and Mod 2 a 2-bar triangle on the filter; Mod 3 and Mod 4 are off.",
        "The matrix holds thirty-two routes, read every 32 samples. Its sources are the four modulators, Amp Env (the envelope’s shape without the velocity), Velocity, Note (0 at C2, reaching ±1 three octaves either side), Wheel (CC1), Pressure (channel or poly aftertouch), Slide (CC74, 0 at 64), Random (one value per note), Pad X, Pad Y and the eight macros. Its destinations are Torus Glide’s continuous values, grouped as Play & Output, Spiral, Chords, Sound, Sub, Shape, Space and Motion. Choices, switches, the macros, the pad’s position and Phase Offset are not destinations.",
        "The mod wheel, pressure and slide reach the sound only through routes. A new instance routes the wheel to Morph, Slide to the filter (an octave each way) and Pressure to Drive, and every factory preset carries those three routes.",
      ],
      sections: ["Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    mode: "Spiral: a Shepard-Risset tone that climbs or falls for ever. Copedent: five voices bending through four chords. Möbius: the four chords in a loop that rises an octave each time round.",
    rootKey:
      "The key: what the drone and the note readout play (in octave 2), and the root Scale Gravity uses.",
    scale:
      "The scale whose notes Scale Gravity pulls the voices toward in Scale Wells and Hybrid.",
    timbre:
      "The oscillator every partial and voice plays: Reese Saw, Pure Sine, Formant Choir (its formant follows Filter), Wavefold FM (its depth follows Drive), Pulse Sub, Glass Bell or Super Organ.",
    filterHz:
      "The filter’s cutoff, shown with its note. In FreqShift it sets the shift instead: 155 Hz per octave away from 800 Hz, up to 780 Hz. A full route moves it three octaves.",
    filterRes:
      "The filter’s resonance. In VariSlope it also sets the slope, steeper as it rises.",
    drive:
      "How hard the body drives the shaper, mixed in fully from 80%. It also sets the Wavefold FM and Glass Bell timbres’ fold and the Post-P1 filter’s drive.",
    space:
      "The halo: how much chorus and reverb is mixed in above the sub, and how long it rings.",
    spiralDir:
      "Rise climbs one ratio step per cycle; Fall falls; Pendulum rises a step and returns within each cycle. In Möbius, Fall turns the loop backwards.",
    loopBars:
      "CYCLE: how long one cycle is, from half a bar to 16 bars of four beats. It sets the spiral’s step, Möbius’ turn with Auto-Morph, the Risset gate and the bounce’s length.",
    spiralRatio:
      "How far apart the seven copies are, and so how far the spiral moves each cycle: an octave, a fifth, a tritone (6 semitones), a minor third or the Bohlen-Pierce step (about 14.6 semitones).",
    spiralStack:
      "The chord on the spiral: Single Bass, Power Fifth, Phrygian b9, Tritone Dyad, Quartal Dark or Minor 9th. Each note plays its own seven copies.",
    bellCenter:
      "Where the bell is loudest, shown with its note. In Spiral it follows the root, three quarters of an octave per octave from octave 2; in Möbius it sits within the four wrapped octaves. Copedent has no bell.",
    bellWidth: "How wide the bell is, and so how many copies sound at once.",
    phaseOffset:
      "Moves the cycle against the bar, by up to a whole cycle. Not a modulation destination.",
    rissetGate:
      "Pulses the body with a train of pulses that speeds up across each cycle. At full the body dips to 12% between pulses and the sub to 78%. Off below 0.5%.",
    voicingPack:
      "Loads one of eight packs of four chords, replacing chords you have edited.",
    morph:
      "Copedent: where the voices are between chord A (0%) and chord D (100%). Möbius: where they are round the loop, or an offset to the turn with Auto-Morph on.",
    morphAuto:
      "Möbius turns once per cycle, and Morph offsets the turn; routes from the modulators to Morph are set aside. Copedent ignores it.",
    gravity:
      "How hard the voices are pulled toward notes as they glide, so a bend lingers near them.",
    gravityMode:
      "Scale Wells: toward the notes of the key and scale. Just Intonation: toward just intervals above voice 1. Hybrid: both.",
    stagger:
      "How far apart in time the voices start their move between two chords. At 0 they move together.",
    staggerOrder:
      "Which voices move first: Inner First, Low to High, High to Low or Outside In.",
    anchorSub:
      "In Copedent, voice 1 holds chord A’s first note through every chord, as a drone.",
    detune:
      "How far apart the two oscillators of each partial and voice are, in cents.",
    width:
      "Sends the oscillator pair’s difference to the sides and spreads the chord voices across the stereo field. The sub stays mono.",
    pulseWidth: "The Pulse Sub timbre’s duty cycle.",
    subAnchor: "The mono sub’s level.",
    subWarmth:
      "Adds a saturated, low-passed copy of the sub, faded in over its first 5%.",
    subCutoff:
      "The Linkwitz-Riley crossover between the mono sub and the stereo body. A full route moves it an octave.",
    driveModel:
      "Which of the eleven curves the shaper drives the body through.",
    filterMode:
      "LP 12, LP 24, Bandpass, Neuro Notch (a notch at the cutoff and a lift above it), Post-P1 (a four-pole ladder), Stagger 5 (five resonant bands around the cutoff), FreqShift (moves every frequency, left up, right down) or VariSlope.",
    glideMs:
      "How long the root takes to glide 90% of the way to a new note. At 0 it jumps.",
    attackMs: "The time to 90% of the note’s level.",
    releaseMs: "The time a released note takes to fall to −60 dB.",
    retrig:
      "Starts the cycle (the spiral, Möbius’ turn and the Risset gate) again from each note that starts from silence. Off, the cycle follows the bar.",
    limiter:
      "On: a true-peak limiter holds the output under −0.5 dBFS, with 1.5 ms of look-ahead. Off: a soft clip from −1.1 dBFS. The latency is the same either way.",
    outputDb: "The output level.",
    bypass:
      "The host’s own bypass switch, which the editor never shows. On, Torus Glide is silent and ends its MPE notes. Presets and undo leave it alone.",
    padProgram:
      "The world the pad plays: Spiral, Möbius, Copedent, Abyss, Risset or Void. Picking Spiral, Möbius or Copedent in the editor also sets the mode; Möbius loads the Möbius Dim7 pack unless the chords are your own or a Möbius pack is set.",
    padX: "Where the world’s dot sits across: what the world’s X plays while it is pressed or held. Also the Pad X source, which any route can read, pressed or not. Undo and A/B leave it alone.",
    padY: "Where the world’s dot sits up: what the world’s Y plays while it is pressed or held. Also the Pad Y source, which any route can read, pressed or not. Undo and A/B leave it alone.",
    padTouch:
      "On while you press on the world: the world acts and, with no key held, plays the Root Key in octave 2. Not saved in presets.",
    padHold:
      "DRONE on the stage: holds the world on and plays the Root Key in octave 2 until you turn it off. Not saved in presets.",
    "mod{n}Speed":
      "Reads the modulator’s cycle faster or slower, in musical steps from ÷4 to ×4. The one modulator value a host can automate.",
    quality:
      "How far the shaper is oversampled. Presets don’t change it, and undo skips it. A bounce always renders at 8×.",
    mpeOut:
      "Sends the five voices from the MIDI output as MPE notes on channels 2 to 6, bending as they glide. Incoming MIDI is not passed through.",
    mpeRange:
      "The pitch-bend range MPE out uses and sends to each channel: 12, 24 or 48 semitones.",
    keySwitch:
      "In Copedent and Möbius, C0 to D#0 slide the voices to chord A to D instead of playing. In Spiral they play as notes.",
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
      "Sync follows the host’s position; Retrig restarts on each note; Envelope plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
    "mod{n}Hz": "The modulator’s rate in the Free modes.",
    "mod{n}Sustain":
      "In Envelope mode, where the shape holds while the note is held.",
    "mod{n}Loop":
      "In Envelope mode, repeats the shape up to the sustain point while the note is held.",
    "mod{n}Feel":
      "Plays the length straight, dotted (×1.5) or as a triplet (×2/3).",
    "mod{n}Swing":
      "Delays every second sixteenth, in Sync and Retrig: 50% is straight, 75% the most.",
  },
};

export default manual;
