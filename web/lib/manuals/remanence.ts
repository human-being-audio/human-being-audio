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
      "A macro: moves whatever the modulation matrix routes it to. The first eight host parameters, mapped to a controller’s first bank.",
    formulation:
      "Selects the Jiles–Atherton ferromagnetic oxide formulation: Ferric (warm balanced), Chrome (tight mid-forward), Metal (high headroom punch) or Worn (heavy hysteresis grit).",
    speed:
      "Sets the physical tape transport speed: 3.75, 7.5, 15 or 30 IPS, coupling both the Head Bump centre frequency and Gap Loss rolloff.",
    drive:
      "Excites the magnetic field H driving the Jiles–Atherton WDF tape head deeper into ferromagnetic saturation and remanence.",
    bias: "Adjusts DC-bias magnetic asymmetry from −100% to +100%, introducing warm even-order harmonic content.",
    headBump:
      "Boosts the low-frequency head-contour resonance whose centre frequency tracks the selected tape speed.",
    gapLoss:
      "Controls high-frequency magnetic gap-length rolloff coupled to the selected tape speed.",
    wow: "Depth of slow capstan speed drift modulating all four playback heads.",
    flutter:
      "Depth of faster capstan flutter and scrape-flutter modulating all four playback heads.",
    head1Time:
      "Base delay time of Head 1 when Tempo Sync is off, from 20 ms to 2.00 s, with smooth capstan Doppler pitch glide.",
    headPattern:
      "Spacing ratio across the four playback heads: 1/4, Dotted, Triplet, Golden, Cascade or Wide.",
    headSync: "Locks the base tap time to musical divisions of the host tempo.",
    headBeats:
      "Musical beat division used for Head 1 while Tempo Sync is on, from 1/32 to 1 Bar.",
    head1Level: "Output level of playback Head 1.",
    head2Level: "Output level of playback Head 2.",
    head3Level: "Output level of playback Head 3.",
    head4Level: "Output level of playback Head 4.",
    routing:
      "Feedback topology: Single, Ping-Pong, Multi-Tap or Kronecker (orthogonal 4×4 Givens scattering across all four heads).",
    feedback:
      "Dub loop regeneration from 0% to 115%; supercritical values above 100% are kept strictly bounded by the passive energy tank.",
    crossFeed:
      "Cross-channel stereo coupling and Kronecker scattering angle inside the feedback loop.",
    dubCutoff:
      "Cutoff frequency of the resonant 12 dB/oct SVF low-pass filter inside the dub feedback loop, from 120 Hz to 16 kHz.",
    dubRes: "Resonance of the in-loop SVF dub low-pass filter, from 0% to 90%.",
    dubHpf:
      "High-pass filter inside the dub feedback loop to keep repeating echoes clear of low-end buildup, from 20 Hz to 1.2 kHz.",
    sendThrow:
      "Gates audio entering the echo loop with a click-free raised-cosine door so tails ring out while new input is muted.",
    freeze:
      "Sound-on-Sound Freeze: mutes new input and holds the current tape loop circulating indefinitely through the passive energy tank.",
    brake:
      "Inertial capstan Tape Brake: smoothly spins the tape transport down to 0 RPM for classic dub pitch-drop stops and recovers on release.",
    subAnchor:
      "Linkwitz–Riley 4th-order crossover frequency below which Mono Sub Anchor keeps low frequencies mono and out of the echo loop, from 40 to 320 Hz.",
    tilt: "First-order 1 kHz tonal tilt shelf from −12 dB (darker/warmer) to +12 dB (brighter/airier).",
    width:
      "Stereo width of the wet playback heads from 0% (mono) to 200% (extra wide).",
    wear: "Oxide aging: adds subtle tape dropouts, extra high-frequency gap loss, azimuth skew and filtered oxide hiss.",
    duck: "Amount the envelope follower ducks the wet echo output under incoming audio or the sidechain.",
    shield:
      "Pure-wet Transient Shield: attenuates sharp drum attacks entering the echo send while keeping 100% wet Send tracks free of dry bleed.",
    mix: "Equal-power dry/wet blend from 0% (dry or Tape Bus only) to 100% (wet only).",
    outputGain: "Output trim from −18 dB to +12 dB before the peak limiter.",
    motion:
      "Global depth scaling all four Motion modulators simultaneously, from 0% to 100%.",
    envSens:
      "Input gain trim for the envelope follower detector, from −24 dB to +24 dB.",
    midiMode:
      "Assigns incoming MIDI notes to control Send Throw, Freeze, Choke or Tape Brake doors.",
    tapeInDry:
      "Tape Bus mode: routes the dry signal through the physical Jiles–Atherton WDF head and speed-coupled tape EQ (preserving mono sub when Sub Anchor Lock is on).",
    subLock:
      "Enables the 24 dB/oct LR4 Mono Sub Anchor crossover below Sub Anchor.",
    envSource:
      "Selects whether the envelope follower listens to the main Input or the host Sidechain bus.",
    envAttack: "Envelope follower attack time, from 1.0 ms to 120 ms.",
    envRelease: "Envelope follower release time, from 20 ms to 1.20 s.",
    inputGain:
      "Input trim before the tape head and echo matrix, from −18 dB to +18 dB.",
    limit: "Enables the constant-latency look-ahead peak limiter at Ceiling.",
    ceiling:
      "Output peak ceiling for the look-ahead limiter, from −12.0 dB to 0.0 dB.",
    glide:
      "Smoothing time for the MIDI Key modulation source, from 0 to 500 ms.",
    mixLock:
      "Session-only Send mode lock: keeps Mix unchanged when loading presets, using Undo/Redo or toggling A/B.",
    "mod{n}On": "Enables or mutes Motion modulator {n}.",
    "mod{n}Rate":
      "Musical cycle length of Motion modulator {n} when synced to tempo, from 32 bars to 1/32.",
    "mod{n}Phase":
      "Starting phase offset of Motion modulator {n}, from 0° to 360°.",
    "mod{n}Depth": "Output amplitude of Motion modulator {n}, from 0% to 100%.",
    "mod{n}Shape":
      "Waveform of Motion modulator {n}: Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift or ADSR.",
    "mod{n}Follow":
      "Makes Motion modulator {n} follow another modulator’s shape at Ratio, or run on its Own.",
    "mod{n}Ratio":
      "Clock multiplier or divider used when Follow links Motion modulator {n} to another modulator.",
    "mod{n}Mode":
      "Clocking mode of Motion modulator {n}: Sync, Retrig, Envelope, Free or Free R.",
    "mod{n}Hz":
      "Free-running frequency of Motion modulator {n} in Free or Free R mode, from 0.05 to 20 Hz.",
    "mod{n}Sustain":
      "Sustain point along the cycle in Envelope mode, from 0% to 100%.",
    "mod{n}Loop":
      "Loops the Envelope cycle up to Sustain while a MIDI note is held.",
    "mod{n}Feel":
      "Metric feel applied to the synced length of Motion modulator {n}: Straight, Dotted or Triplet.",
    "mod{n}Speed":
      "Stepped performance speed multiplier for Motion modulator {n}, from ÷4 to ×4.",
    "mod{n}Swing":
      "Swing warp applied to the synced clock of Motion modulator {n}, from 0% to 100%.",
  },
};

export default manual;
