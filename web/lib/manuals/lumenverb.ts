// Lumenverb's manual: its pages and every parameter, as products/lumenverb's code makes them
// (core/include/ap/params.h, space.h and modulation.h, engine/src/engine.cpp, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Lumenverb is a playable hybrid reverb. It pairs a 128-pulse non-exponential Dark Velvet Noise chamber — whose shape morphs continuously from a tight decay through a flat plate to a reverse suction swell — with an eight-line Kronecker feedback delay network featuring four acoustic geometries, Jot multiband absorption, Doppler-inertia walls, stereo shimmer and an acoustic Choke door.",
    "The Space Envelope and Virtual Chamber at the top of the window draw directly from the formulas the engine plays. Guardrails keep the low end mono (Mono Sub Shield), stop sharp drum transients from smearing the wet chamber (Transient Shield), and duck the tail cleanly from the input or sidechain. Four Motion modulators, an envelope follower, MIDI and eight macros move any continuous value through a 32-route matrix.",
  ],
  quickStart: [
    "Insert Lumenverb on an audio track or a Send bus. It plays stereo to stereo, mono to mono, or a mono track onto a stereo output, with an optional stereo sidechain input. On a Send track, set Mix to 100% and switch on Lock Mix on the Output page so changing presets leaves the send purely wet.",
    "A new instance opens on Init: a balanced 480 ms Plate velvet chamber alongside a 2.40 s Chamber FDN at 38% Mix, with Mono Sub Shield active below 120 Hz and eight performance macros ready.",
    "Drag the DVN handle on the Space Envelope sideways for Window and up and down for Shape (down for tight decay, up for reverse suction). Drag the FDN handle sideways for Decay and up and down for Shimmer.",
    "Drag the Virtual Chamber octagon on the right to sweep Size live with Doppler pitch bend, or click it to open the Space page and switch between Chamber, Plate, Cathedral and Harmonic.",
    "Open the library from the preset name to browse 100 factory sounds. In Drum Rooms, put Chrome Guillotine on a snare and turn Blade to shorten and drive the plate. In Pickups, try Last Train Home on a vocal and turn Depart to hear the swell recede into a narrower hall.",
    "To play the reverb like an instrument, route MIDI into Lumenverb and set MIDI Door on the Envelope page to Gate (opens only while you hold a note) or Choke (shuts and drains the chamber whenever you strike a note).",
  ],
  examples: [
    {
      title: "Pull the snare into the drop",
      preset: "Half-Bar Inhale",
      setup:
        "Copy a single snare to its own audio track on beat three of the bar before a drop. Trim the copy to the first 60 ms. Keep the original break on its own track and insert Lumenverb on the copy.",
      steps: [
        "Set Mix to 100%, Duck to 0% and Shield to 0%. The copy now feeds its full attack into the room without adding a second dry snare.",
        "On Envelope, leave Sync window to tempo on and Window at 1/2. Set Pre-Delay to 0 ms. At 172 BPM the window spans about 698 ms, the two beats left before the drop.",
        "Set Balance to −100% to isolate the velvet chamber. Compare Shape at −80% and +90%. Keep the rising contour so the loud end points into the kick.",
        "Set Door to 12 ms. Automate Choke on just before the downbeat and off again a beat later, while the copy is silent.",
      ],
      listen:
        "Solo the copy, then add only the first kick. If the swell softens the kick, move the Choke point 12 ms earlier. If you hear two snare attacks, check Mix first.",
      controls: ["mix", "dvnBeats", "balance", "shape", "choke"],
    },
    {
      title: "Let a long vocal tail breathe around the break",
      preset: "Sidechain Cloud",
      setup:
        "Send a short vocal chop to a dedicated return with Lumenverb. Loop a two-bar break with a missing snare in the second bar. Use that gap to judge how far the room comes forward between hits.",
      steps: [
        "Set Mix to 100% and lock it on Output. Send only the vocal to the return. Route the kick and snare group to the plug-in’s sidechain, leaving the hats out.",
        "Under Follower Listens To, change Input to Sidechain. Keep Duck at 82% and Attack at 3 ms. Watch the Duck meter during the vocal’s silence. It should still move on the drums.",
        "Compare Release at 60 ms and 300 ms. At 172 BPM an eighth note lasts about 174 ms. Try 150 ms so the tail has room to return before the next offbeat.",
        "Turn Duck down to zero for one pass. Restore it and raise the return fader until the missing snare exposes the shimmer.",
      ],
      listen:
        "Listen to the space after the kick. If the return barely moves and the Duck meter stays low on hits, raise Sens by 6 dB. If the hats make it flutter, check the sidechain routing.",
      controls: ["envSource", "duck", "envAttack", "envRelease", "envSens"],
    },
  ],
  layout: [
    "The window follows the studio layout: the top bar, the stage, the deck of pages and the macro bar. The stage’s top line summarises the active space (the velvet shape and window, the FDN geometry and decay or Frozen state, plus Shimmer and MIDI Door or Choke when active). On the left sits the Space Envelope: the Dark Velvet Noise pulse cloud and contour in cobalt cyan, the 8×8 FDN RT60 tail in aqua-teal (warming toward violet as Shimmer rises), and the combined hybrid outline in ink, with beat markers whenever Window Sync is on and a red shutter curtain whenever Choke closes.",
    "Two handles sit on the Space Envelope: drag DVN sideways for Window and up and down for Shape; drag FDN sideways for Decay and up and down for Shimmer. Each handle’s ring marks its resting position and its dot tracks live modulation. On the right sits the Virtual Chamber octagon, scaled by Size and geometry, with its Diffusion scattering web, inner Shimmer prism and Doppler wave rings when walls move; drag it to sweep Size live (hold Shift for fine movement, double-click to reset), or click without dragging to open the Space page. Below the chamber are the DVN ↔ FDN Balance tape and the Choke and Freeze toggles.",
    "Along the foot of the stage sit five live stations: Envelope, Space, Shimmer, Tone and Output. Click any station to open its page in the deck. The source strip at the top right holds M1 to M4, Env, Key, Bnd, Whl, Sld, AT and the matrix: a modulator chip opens its page, Env opens Output (where the follower lives), and the others open the matrix. The macro bar’s right end shows the last MIDI note and Glide time and opens Output. Lumenverb opens on the Envelope page at 1280 × 800, or scaled to fit smaller screens; the size readout at the top right opens a menu from 70% to 200%, remembered per session.",
  ],
  pages: [
    {
      title: "Envelope",
      body: [
        "Envelope shapes the Dark Velvet Noise (DVN) chamber, Pre-Delay, the DVN ↔ FDN balance and the acoustic Choke door. Up to 128 stratified boxcar pulses sum through a drift-free integer prefix-sum ring and a two-stage stereo micro-diffuser. SHAPE morphs the contour continuously from −100% (tight exponential decay), through 0% (flat plate), to +100% (reverse suction swell that peaks at the end of the window).",
        "DARKNESS widens each boxcar pulse from 1 sample (flat bright spectrum) to a soft sinc rolloff independent of sample rate; switch the centre graph from Contour to Darkness to inspect the exact boxcar rolloff curve and drag Darkness against Density. Turn on Sync window to tempo or Sync pre-delay to lock WINDOW and PRE-DELAY to musical beat divisions of the host tempo (the millisecond tapes recede while synced).",
        "Choke shuts the chamber’s acoustic door over DOOR milliseconds with a smooth raised-cosine curve and rapidly drains the FDN loop so tails stop on a dime without clicking. MIDI DOOR lets MIDI notes drive that door directly: Off leaves Choke manual, Gate keeps the chamber shut until you hold a note, and Choke closes and drains the chamber while a note is held.",
      ],
      sections: ["Envelope"],
    },
    {
      title: "Space",
      body: [
        "Space controls the eight-line Kronecker feedback delay network. GEOMETRY picks one of four calibrated delay spacings: Chamber (coprime room/hall spacing from 29 to 92 ms), Plate (tight, dense studio plate from 13 to 43 ms), Cathedral (wide, cavernous bloom from 47 to 149 ms) and Harmonic (just-intonation chord ratios for tuned resonant tails). Changing geometry morphs the delay lines smoothly with a subtle Doppler glide.",
        "SIZE scales every delay line from 0.20× to 3.00×; DOPPLER sets the physical inertia of the walls so sweeping Size bends pitch like moving room boundaries rather than jumping instantaneously. DIFFUSION controls the norm-preserving Givens scattering angle across the eight lines, and CHORUS / RATE add quadrature modulation to break up metallic ringing. Freeze halts input feeding and sets feedback to unity, locking the current reverb cloud indefinitely.",
        "Switch the centre display between Lines (showing the eight delay taps, loop gain and live wall Doppler velocity) and Decay EQ to inspect and drag Jot’s exact multiband RT60 curve: negative DECAY TILT damps high frequencies up to 3.5× faster for a warm hall or plate; positive Decay Tilt clears low-frequency overhang so club tails stay tight and airy.",
      ],
      sections: ["Space"],
    },
    {
      title: "Shimmer",
      body: [
        "Shimmer adds an in-loop quadrature twin-tap pitch shifter and warm asymmetric saturation inside the wet space. INTERVAL chooses the stereo pitch shift: +12 st (octave up), +7 st (perfect fifth up), −12 st (octave down), Oct+5th (octave left, fifth right) or Sub+Oct (octave down left, octave up right). SPREAD applies up to ±10 cents of opposite stereo micro-detuning so the shimmer blossoms into a wide, phase-decorrelated cloud.",
        "DRIVE adds strictly passive in-loop saturation (preserving RT60 calibration) alongside warm post-FDN asymmetric harmonic bloom. The centre graph plots the exact Drive transfer curve against unity and displays the live PASSIVE ENERGY TANK gauge at the bottom right: the tank regulates loop energy automatically so extreme Shimmer, Drive and Freeze settings stay musical and never run away.",
      ],
      sections: ["Shimmer"],
    },
    {
      title: "Tone",
      body: [
        "Tone shapes the wet tail and guards your mix’s low end and drum punch. The centre graph plots the exact digital response of the wet tone chain: a 24 dB/oct Linkwitz–Riley high-pass at MONO BELOW, a 12 dB/oct Butterworth low-pass at HIGH DAMP, and a 1 kHz TILT shelf. Drag the Low Cut handle sideways for Mono Below, or drag the High Damp handle sideways for High Damp and up and down for Tilt.",
        "With Mono Sub Shield (LR4) enabled, energy below Mono Below splits through a phase-matched crossover: the dry sub is summed to mono and aligned in phase while the wet tail stays cleared out below the split, keeping club subs tight. WIDTH scales the wet stereo side signal above the split from mono (0%) to extra-wide (200%). SHIELD activates the Transient Shield, pulling sharp attacks out of the chamber feed so kicks and snares hit cleanly without splashing the reverb, while keeping 100% wet Send tracks purely wet with zero dry transient bleed.",
      ],
      sections: ["Tone"],
    },
    {
      title: "Output",
      body: [
        "Output combines level staging, equal-power dry/wet MIX, sidechain ducking, peak limiting and MIDI Key glide. Lock Mix (Send mode) preserves your Mix setting whenever you browse or load presets — ideal when Lumenverb sits 100% wet on an auxiliary return. INPUT trims level before the guardrails and chambers; OUTPUT trims the blended signal before the limiter.",
        "The envelope follower listens to either the main Input or the host Sidechain bus (falling back to Input while sidechain is disconnected) with configurable SENS, ATTACK and RELEASE. Raise DUCK to carve the wet tail automatically under kicks, snares or vocals; the centre LEVELS display shows IN/OUT sample peaks from −60 to +6 dBFS, live DUCK attenuation, limiter gain reduction (GR) and reported latency.",
        "With Limit on, a constant-latency look-ahead peak limiter holds output peaks at CEILING; with Limit off, a soft-clip safety ceiling from +6 dBFS remains. Lumenverb reports the limiter’s look-ahead latency to your host and delays the dry bypass path to match. It also reports its full decay tail length from current settings and modulation bounds (reporting an infinite tail when Freeze is active).",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Four Motion modulators, Mod 1 to Mod 4, each have their own page with Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift and ADSR shapes, plus Sync, Retrig, Envelope, Free and Free R modes. FOLLOW links a modulator to another’s shape at RATIO. Retrig, Envelope and Free R restart on incoming MIDI notes. A host can automate each modulator’s Speed and the global Motion depth; macros and routes can modulate Phase, Depth, Rate, Sustain, Speed and Swing.",
        "The matrix holds thirty-two routes with a response curve and optional via scaling source on every slot. Sources are Mod 1 to Mod 4, Env (the follower), Key (last MIDI note glided by Glide, centred at middle C), Bend, Wheel (CC1), Slide (CC74), Pressure (channel or polyphonic aftertouch) and the eight macros. Continuous parameters across Envelope, Space, Shimmer, Tone, Output and Motion are destinations; macros, toggles, choices and Glide are not.",
        "Init opens with Velvet, Suction, Chamber, Shimmer, Tail, Drive, Duck and Space. On the 64 presets in Drum Rooms, Pickups, Overtones and Transitions, the fourth macro also brings in Mod 2. Look for Macro 4 in the Via column. Wheel moves Shape or Decay. Pressure changes Shimmer or Spread. Every factory sound leaves at least four slots free.",
      ],
      sections: ["Matrix", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, mapped to a controller’s first bank.",
    darkness: "The roll-off is the same at every sample rate.",
    balance: "0% plays both equally.",
    dvnBeats: "From 1/16 to 2 Bars.",
    preDelayBeats: "From 1/64 to 1/4.",
    midiDoor:
      "Off leaves the door to the Choke switch, which shuts it in every mode.",
    geometry:
      "Harmonic spaces its lines at just-intonation ratios: 1 : 9/8 : 5/4 : 3/2 : 2 : 9/4 : 5/2 : 3.",
    decayTilt:
      "Negative shortens the highs up to 3.5 times and lengthens the lows up to 1.35 times; positive shortens the lows up to 3.5 times and lengthens the highs up to 1.25 times.",
    modDepth: "It grows with Size, up to 1.5 times at Size 1.5 and above.",
    freeze: "While it is on, Lumenverb tells your host its tail never ends.",
    shimmerShift:
      "Oct+5th puts an octave up on the left and a fifth up on the right; Sub+Oct an octave down on the left and an octave up on the right.",
    drive: "The saturation inside the loop never lengthens the decay.",
    lowCut: "Shown with its note.",
    highCut: "Shown with its note.",
    tilt: "From −12 dB (warmer) to +12 dB (brighter).",
    subLock:
      "The crossover sums flat, so the dry signal’s response does not change.",
    mixLock: "Presets and undo leave Mix Lock itself alone.",
    duck: "Clears space for vocals, kicks or snares.",
    envSource:
      "While the host’s sidechain input is off, Sidechain hears the input.",
    limit:
      "Its look-ahead is the latency Lumenverb reports to your host, on or off.",
    glide: "Not a modulation destination.",
    "mod{n}Speed": "The only one of a modulator’s values a host can automate.",
    "mod{n}Shape":
      "Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release.",
    "mod{n}Mode":
      "Sync follows the host’s position; Retrig restarts on each MIDI note; Envelope plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
  },
};

export default manual;
