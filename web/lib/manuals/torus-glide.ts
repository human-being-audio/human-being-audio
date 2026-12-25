// Torus Glide's manual: its pages and every parameter, as products/torus-glide's code makes them
// (core/include/tg/params.h, manifold.h, pad.h and chord_matrix.h, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Torus Glide is a synthesizer for pitch that keeps moving. It plays one note at a time as five voices, in one of three modes. Spiral is a Shepard-Risset tone whose pitch climbs or falls for ever, in time with the bar. Copedent bends five voices from chord to chord through four chords, as a pedal steel’s pulls do. Möbius runs the same four chords round in a loop that comes back an octave higher each time, so the chords rise without end.",
    "Under all three a mono sub holds the low end still. Above it, the sound goes through a shaper, a filter, a pulsing Risset gate and a halo reverb. You play it from a keyboard or by dragging on the world, the picture in the middle of the window, which draws every pitch the engine plays.",
  ],
  quickStart: [
    "Insert Torus Glide on an instrument track and hold a note. The note is the root, and the five voices are built on it. It plays one note at a time: releasing a note returns to the one still held.",
    "No keyboard to hand? Hold the stage’s note readout to play the Root Key in octave 2, or click DRONE to keep it playing.",
    "Pick a world from the tabs along the top of the stage. Spiral, Möbius and Copedent also switch the mode to match.",
    "Hold a note and drag on the world. Pressing on it brings the world in on the notes you play, and the two readouts in its corners say what X and Y are doing. In the Spiral world, X is the spiral’s speed: the middle is locked to the bar, a quarter of the way across stops it, and further left runs it backwards.",
    "In Copedent or Möbius, open the Chords page and drag a chord’s note up or down to change it. Or hold a chord on your keyboard and click Cap A to Cap D to capture it.",
    "In the library, try Turbine Alley in Lift Off. Hold a low note and turn Spool over two bars. The filter opens ahead of the drive and the gate starts to pulse. In Bent Keys, try Bend on Pale Blue Steel to pull the voices apart in time. In Night Loops, turn Encore on Endless Encore to lift the bell and bring in a halo as the chords go round.",
    "Click WAV beside the world to bounce one cycle, then drag it onto a track. Drag MIDI for the five voices as an MPE clip.",
  ],
  examples: [
    {
      title: "Make the last eighth before the drop count",
      preset: "Phrygian Riser 8Bar",
      setup:
        "In a 172 BPM arrangement in F, bring in Torus Glide at bar 25 for a drop at 33. Keep the existing bass playing until the final beat. Draw one sustained MIDI note 41 with DRONE off.",
      steps: [
        "Leave Retrigger off in PLAY. On SPIRAL keep CYCLE at 8 Bars and PHASE at 0%. Bar 25 lands exactly three cycles into the song, so the rise and the preset’s eight-bar filter sweep start together.",
        "On SUB lower SUB-ANCHOR to 0%. The gate dips the body much further than the sub, so a second bass underneath would soften the gaps.",
        "Automate RISSET GATE from 0% at bar 29 to 90% at bar 32. Pull SPACE from 28% to 0% during bar 32’s first two beats. That clears the reverb filling the gaps as the pulses quicken.",
        "Set RELEASE to 120 ms and end the note an eighth before bar 33. That leaves about 174 ms for the fade and a breath.",
      ],
      listen:
        "Mute the drums across the edit. If the rise still covers the first kick, move note-off one sixteenth earlier and check that DRONE stayed off.",
      controls: ["loopBars", "subAnchor", "rissetGate", "space", "releaseMs"],
    },
    {
      title: "Spread a D minor ninth across a bar",
      preset: "Unison to Min9 Bloom",
      setup:
        "Give a singer two bars of open octaves, then reveal the harmony under the held vowel at the end of the line. On a fresh Torus Glide track, sustain MIDI note 38 across four bars with DRONE off.",
      steps: [
        "On CHORDS, right-click MORPH and remove the Mod 1 route. Keep the mod wheel down. Copedent follows Morph directly, so this puts the timing in your hands.",
        "Set GRAVITY and STAGGER to 0%. In Live, hold MORPH at 0% for two bars, ramp to 33.3% across bar three, then hold there. The four chords divide the travel into thirds. Scene B gives you D, A, E, F and C.",
        "Keep Outside In and raise STAGGER to 80%. The low D stays put. The highest voice starts climbing towards C while the middle voices are still gathered on D.",
        "Raise GRAVITY to 35% in Hybrid mode to hear the bends linger near pitches on the way through.",
      ],
      listen:
        "Solo the transition. Compare STAGGER at 0% and 80% against the vocal entry. If the inner voices arrive too late, lower it to 40% and leave the automation endpoints alone.",
      controls: ["morph", "voicingPack", "gravity", "staggerOrder", "stagger"],
    },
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
        "A world acts only while you press on it (Pad Touch) or DRONE holds it (Drone Hold), and it eases in and out. With no key held, DRONE plays the Root Key in octave 2 by itself, and so does a press once Touch play (on this page) is on; it starts off, so a press only moves the notes a keyboard or a clip plays. Drag on the world to move its dot; hold Shift for fine moves, and double-click to put the dot back in the middle. With the world focused, the arrow keys move the dot. Each world moves the sound this way:",
        "Spiral: X is the cycle’s speed, from twice as fast backwards at the left edge, through stopped at a quarter of the way and locked to the bar at the middle, to three times as fast at the right edge. Y moves the bell and the filter up or down and adds halo. Möbius: X is the turn’s speed, from −1.5× to +2.5×. Y sets Scale Gravity, adds halo and width, and moves the filter. These two speeds work in the Spiral and Möbius modes; in Copedent there is no cycle to speed up.",
        "Copedent: X sets Morph across the chords and Y sets Pedal Stagger, with the filter opening and more halo as Y rises. Abyss: X dives the bell down by up to 2.2 octaves while it raises Sub-Anchor and Sub Warmth. Y drives harder, opens the filter and adds resonance. Risset: X sets the Risset Gate, up to 96%. Y sweeps the filter, adds resonance and sets the bell’s width. Void: X sets the halo from 18% to full and makes it ring longer. Y adds up to 22 cents of detune and widens the voices.",
        `QUALITY oversamples the shaper 2×, 4× or 8×. ${ON_RENDER} Retrigger starts the cycle (the spiral, Möbius’ turn and the Risset gate) again from each note that starts from silence. In Copedent and Möbius, Key switch makes C0 to D#0 switches: each slides the voices to chord A, B, C or D instead of playing, and they stay there until you move Morph in the editor, click a chord or load a preset. In Spiral, or with Key switch off, those keys play as notes.`,
        "Turn on MPE IN here and enable MPE in your host. Use the lower zone with channel 1 for the whole chord and channels 2–16 for fingers, set to ±48 semitones per note. The switch stays with your session. Switch it off to play the programmed chords from one key.",
        "Load MPE Slide Manual. Play F, C and A♭ in order. Bend A♭ up to A and press to bring it forward. Slide down on C to soften it. Watch the dots swell with pressure. Lift quickly to shorten a tail if your controller sends release velocity. The first note anchors the sub until the phrase ends, even if you lift that finger.",
        "Each new note enters on its own pitch and follows one of five moving paths. Join a Möbius turn halfway through, or hold a chord in Spiral and slide one finger to move its spectral peak. A sixth finger takes a fading voice first, then a sustained one, then the oldest held note.",
        "MPE out works independently. It sends the five voices on channels 2–6. With MPE IN it carries the live bends, pressure, slide and release velocity. Otherwise CC 74 follows filter cutoff. Set MPE BEND RANGE on Output to match the receiving instrument. A voice that exceeds the range restarts on the pitch it has reached. Record the MIDI output for the performance. Dragging MIDI or WAV exports the programmed cycle.",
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
        "With MPE IN off, the mod wheel, pressure and slide reach the sound through routes. A new instance routes the wheel to Morph, Slide to the filter (an octave each way) and Pressure to Drive. Every factory preset carries the Slide and Pressure routes. The wheel moves Morph in most of them and Risset Gate in the rest.",
      ],
      sections: ["Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, so a controller’s first bank holds them. The first macro is different on every factory sound. The eighth shapes its space. All eight start at zero and leave at least four matrix slots free.",
    filterHz:
      "Shown with its note. FreqShift’s shift goes up to 780 Hz, and a full route moves the cutoff three octaves.",
    drive: "It is mixed in fully from 80%.",
    loopBars: "A bar is four beats; it also sets the bounce’s length.",
    spiralRatio: "The Bohlen-Pierce step is about 14.6 semitones.",
    bellCenter:
      "Shown with its note. Spiral’s follows the root from octave 2; in Möbius it sits within the four wrapped octaves. Copedent has no bell.",
    phaseOffset: "Not a modulation destination.",
    rissetGate: "At full the sub dips to 78% with it. Off below 0.5%.",
    voicingPack: "There are eight packs.",
    morphAuto:
      "Routes from the modulators to Morph are set aside. Copedent ignores it.",
    stagger: "At 0 the voices move together.",
    subWarmth: "It fades in over its first 5%.",
    subCutoff: "A Linkwitz-Riley crossover; a full route moves it an octave.",
    driveModel: "Eleven curves in all.",
    filterMode:
      "Neuro Notch also lifts above its notch, Post-P1 is a four-pole ladder, and FreqShift moves the left channel up and the right down.",
    limiter:
      "It looks 1.5 ms ahead; off, the clip starts at −1.1 dBFS. The latency is the same either way.",
    bypass:
      "The host’s own bypass switch, which the editor never shows. Presets and undo leave it alone.",
    padProgram:
      "Picking Spiral, Möbius or Copedent in the editor also sets the mode; Möbius loads the Möbius Dim7 pack unless the chords are your own or a Möbius pack is set.",
    padX: "Also the Pad X source, which any route can read, pressed or not. Undo and A/B leave it alone.",
    padY: "Also the Pad Y source, which any route can read, pressed or not. Undo and A/B leave it alone.",
    padTouch: "Not saved in presets.",
    padHold: "DRONE on the stage. Not saved in presets.",
    touchPlay: "Starts off. Not saved in presets, and Undo leaves it alone.",
    "mod{n}Speed": "Multiplies the clock speed of Motion lane {n}.",
    quality:
      "Presets don’t change it, and undo skips it. A bounce always renders at 8×.",
    mpeOut: "Incoming MIDI is not passed through.",
    mpeRange: "The range is sent to each channel.",
    keySwitch: "In Spiral they play as notes.",
    "mod{n}Shape": "ADSR is a rise, fall, plateau and release.",
  },
};

export default manual;
