// Remanence's manual: its pages and every parameter, as products/remanence's code makes them
// (core/include/rm/params.h, tape.h and modulation.h, engine/src/engine.cpp, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Remanence is a physical magnetic tape machine and four-head nonlinear dub echo. It couples a zero-allocation Wave Digital Filter (WDF) head inductance and gap capacitance network directly to a Jiles–Atherton ferromagnetic hysteresis core across four oxide formulations (Ferric, Chrome, Metal and Worn) and four tape speeds (3.75 to 30 IPS).",
    "Behind the magnetic head sits a four-head fractional Catmull-Rom Hermite tape transport with capstan Doppler pitch glide, quadrature wow, flutter and scrape-flutter, in-loop resonant dub filtering, and Single, Ping-Pong, Multi-Tap or orthogonal Kronecker 4×4 feedback bounded by a passive energy tank. Turn on Tape Bus to run the WDF head directly on dry tracks, or keep low end strictly mono with LR4 Mono Sub Anchor.",
  ],
  quickStart: [
    "Insert Remanence on a track or Send bus. It plays stereo to stereo, mono to mono, or a mono track onto a stereo output, with an optional stereo sidechain input. On a Send track, set Mix to 100% and switch on Lock Mix on the Output page so changing presets keeps the return purely wet.",
    "A new instance opens on Init: Ferric 15 IPS tape paired with a Dotted 1/8. four-head Ping-Pong dub matrix at 36% Mix, Mono Sub Anchor active below 110 Hz, and eight performance macros ready.",
    "Drag the B–H Hysteresis plane on the right of the stage vertically for Tape Drive and horizontally for DC Bias asymmetry, watching the live magnetic flux dot trace the loop as audio plays.",
    "Drag the 4-Head Tape Transport on the left to adjust Feedback and free Tap Time, or toggle Send Throw, Freeze and Tape Bus directly from the transport header.",
    "Open the library from the preset name to explore all 36 factory presets across Tape Bus, Dub Echo, Slap & Room, Multi-Tap, Lo-Fi & Drift and Experimental.",
    "To play Remanence rhythmically from MIDI clips, set MIDI Door on the Dub Loop page to Send Throw, Freeze or Choke.",
  ],
  layout: [
    "The window follows the studio layout: the top bar, the stage, the deck of pages and the macro bar. On the left of the stage sits the 4-Head Tape Transport showing twin counter-rotating reels, four playback heads (H1–H4) spaced at their exact millisecond delay times, live head glow, regeneration echoes and tactile Send Throw, Freeze and Tape Bus toggles.",
    "On the right sits the Jiles–Atherton B–H Hysteresis scope drawn directly from the ferromagnetic core equation, with a live magnetic flux operating dot when audio plays and a draggable Drive × Bias reticle.",
    "Along the foot of the stage sit five live stations: Tape, Heads, Dub Loop, Tone and Output. Click any station to open its page in the deck. The source strip at the top right holds M1 to M4, Env, Key, Bnd, Whl, Sld, AT and the matrix. Remanence opens at 1280 × 800, or scaled to fit smaller screens; the size readout at the top right opens a menu from 70% to 200%, remembered per session.",
  ],
  pages: [
    {
      title: "Tape",
      body: [
        "Tape controls the physical Jiles–Atherton ferromagnetic WDF head stage and capstan motion. FORMULATION selects between Ferric, Chrome, Metal and Worn oxide hysteresis curves; TAPE SPEED chooses 3.75, 7.5, 15 or 30 IPS, shifting both the Head Bump centre frequency and the Gap Loss rolloff.",
        "DRIVE excites the magnetic field H deeper into ferromagnetic saturation and remanence; BIAS adds controlled DC-bias asymmetry for rich even harmonics. Switch on Tape Bus (dry saturation) to pass the dry signal through the WDF head and speed-coupled Head Bump / Gap Loss / Tilt stage.",
        "Switch the centre display between B–H Loop and Tape EQ to inspect either the ferromagnetic hysteresis loop or the speed-coupled frequency response.",
      ],
      sections: ["Tape"],
    },
    {
      title: "Heads",
      body: [
        "Heads sets the four fractional Catmull-Rom Hermite playback heads. PATTERN arranges the four taps into 1/4, Dotted, Triplet, Golden, Cascade or Wide rhythmic ratios. Turn on Tempo Sync to lock the base tap to musical divisions of the host tempo, or leave it off to dial TAP TIME freely from 20 ms to 2.00 s with smooth capstan Doppler pitch glide.",
        "HEAD 1 through HEAD 4 set each playback head’s output level across the stereo panorama.",
      ],
      sections: ["Heads"],
    },
    {
      title: "Dub Loop",
      body: [
        "Dub Loop governs regeneration, feedback topology, in-loop filtering and MIDI playability. ROUTING chooses Single, Ping-Pong, Multi-Tap or Kronecker (an orthogonal 4×4 Givens scattering matrix across all four playback heads).",
        "FEEDBACK runs up to 115% (supercritical self-oscillation) while the passive energy tank shown at the bottom right of the filter plot keeps loop energy strictly bounded. Shape every repeat with the resonant SVF DUB CUTOFF / RESONANCE low-pass and LOOP HPF. Use Send Throw to gate the echo feed, Sound-on-Sound Freeze to lock the tape loop indefinitely, or assign MIDI DOOR to trigger Send Throw, Freeze or Choke from MIDI notes.",
      ],
      sections: ["Dub Loop"],
    },
    {
      title: "Tone",
      body: [
        "Tone shapes the wet echo colour and mix guardrails. The centre plot draws the exact Head Bump + Gap Loss + 1 kHz Tilt response tested against sine probes within 0.05 dB, along with the shaded SUB ANCHOR zone and live spectrum overlay when audio plays.",
        "With Mono Sub Anchor (LR4) enabled, energy below SUB ANCHOR stays strictly mono and out of the echo feedback loop. TILT pivots tonal balance around 1 kHz, WIDTH scales wet stereo spread from mono to 200%, TAPE WEAR introduces oxide dropouts, high-frequency darkening and subtle tape hiss, and SHIELD pulls sharp drum attacks out of the delay send with zero dry bleed.",
      ],
      sections: ["Tone"],
    },
    {
      title: "Output",
      body: [
        "Output combines level staging, equal-power dry/wet MIX, sidechain ducking, peak limiting and MIDI Key glide. Lock Mix (Send mode) preserves Mix when loading presets on a Send track. INPUT trims level before the tape and echo stages; OUTPUT trims the final blend before the limiter.",
        "The envelope follower listens to either main Input or Sidechain with configurable SENS, ATTACK and RELEASE, driving DUCK to tuck echoes cleanly under kicks or vocals. With Limit on, a constant-latency look-ahead peak limiter holds peaks at CEILING; Remanence reports its latency and accurate −90 dBFS tail length to the host.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Four Motion modulators (Mod 1 to Mod 4) offer Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift and ADSR shapes across Sync, Retrig, Envelope, Free and Free R modes, with FOLLOW/RATIO linking and stepped Speed automation.",
        "The 32-slot modulation matrix supports a per-route response curve and optional via scaling source on every slot. Sources are Mod 1–4, Env, Key, Bend, Wheel, Slide, Pressure and the eight macros.",
      ],
      sections: ["Matrix", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, mapped to a controller’s first bank.",
    speed:
      "3.75, 7.5, 15 or 30 IPS. Gap Loss’s floor runs from 1.8 kHz at 3.75 IPS to 7.6 kHz at 30 IPS.",
    gapLoss: "Tape Wear lowers the cutoff further.",
    wow: "The left and right sides sway at slightly different rates.",
    flutter: "The left and right sides waver at slightly different rates.",
    headBeats: "From 1/32 to 1 Bar.",
    "head{n}Level":
      "Each head sits at its own place in the stereo field, spread by Width.",
    routing:
      "Kronecker mixes all four heads through an orthogonal 4×4 matrix, crossing the sides.",
    feedback:
      "Up to 115%; the loop’s level is held in bounds however high it goes.",
    dubCutoff: "A 12 dB/oct low-pass, from 120 Hz to 16 kHz.",
    sendThrow: "The input opens and closes over 8 ms, so the tails ring on.",
    freeze: "While it is on, Remanence tells your host its tail never ends.",
    brake: "The echoes fall up to 750 ms behind as the tape slows.",
    subAnchor: "A 24 dB/oct crossover.",
    tilt: "From −12 dB (darker) to +12 dB (brighter).",
    wear: "It also delays the right side very slightly.",
    mix: "With Tape Bus on, 0% plays the dry through the tape.",
    midiMode: "Each mode acts only while a note is held.",
    envSource:
      "While the host’s sidechain input is off, Sidechain hears the input.",
    limit:
      "Its look-ahead is part of the latency Remanence reports to your host, on or off.",
    glide: "Not a modulation destination.",
    mixLock: "Presets, undo and A/B leave Mix Lock itself alone.",
    "mod{n}Speed": "The only one of a modulator’s values a host can automate.",
    "mod{n}Shape":
      "Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release.",
    "mod{n}Mode":
      "Sync follows the host’s position; Retrig restarts on each MIDI note; Envelope plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
  },
};

export default manual;
