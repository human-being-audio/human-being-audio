// Aperture's manual: its pages and every parameter, as products/aperture's code makes them
// (core/include/ap/params.h, space.h and modulation.h, engine/src/engine.cpp, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Aperture is a playable hybrid reverb. It pairs a 128-pulse non-exponential Dark Velvet Noise chamber — whose shape morphs continuously from a tight decay through a flat plate to a reverse suction swell — with an eight-line Kronecker feedback delay network featuring four acoustic geometries, Jot multiband absorption, Doppler-inertia walls, stereo shimmer and an acoustic Choke door.",
    "The Space Envelope and Virtual Chamber at the top of the window draw directly from the formulas the engine plays. Guardrails keep the low end mono (Mono Sub Shield), stop sharp drum transients from smearing the wet chamber (Transient Shield), and duck the tail cleanly from the input or sidechain. Four Motion modulators, an envelope follower, MIDI and eight macros move any continuous value through a 32-route matrix.",
  ],
  quickStart: [
    "Insert Aperture on an audio track or a Send bus. It plays stereo to stereo, mono to mono, or a mono track onto a stereo output, with an optional stereo sidechain input. On a Send track, set Mix to 100% and switch on Lock Mix on the Output page so changing presets leaves the send purely wet.",
    "A new instance opens on Init: a balanced 480 ms Plate velvet chamber alongside a 2.40 s Chamber FDN at 38% Mix, with Mono Sub Shield active below 120 Hz and eight performance macros ready.",
    "Drag the DVN handle on the Space Envelope sideways for Window and up and down for Shape (down for tight decay, up for reverse suction). Drag the FDN handle sideways for Decay and up and down for Shimmer.",
    "Drag the Virtual Chamber octagon on the right to sweep Size live with Doppler pitch bend, or click it to open the Space page and switch between Chamber, Plate, Cathedral and Harmonic.",
    "Open the library from the preset name and load one of the 36 factory presets, then play the eight macros along the foot of the window.",
    "To play the reverb like an instrument, route MIDI into Aperture and set MIDI Door on the Envelope page to Gate (opens only while you hold a note) or Choke (shuts and drains the chamber whenever you strike a note).",
  ],
  layout: [
    "The window follows the studio layout: the top bar, the stage, the deck of pages and the macro bar. The stage’s top line summarises the active space (the velvet shape and window, the FDN geometry and decay or Frozen state, plus Shimmer and MIDI Door or Choke when active). On the left sits the Space Envelope: the Dark Velvet Noise pulse cloud and contour in cobalt cyan, the 8×8 FDN RT60 tail in aqua-teal (warming toward violet as Shimmer rises), and the combined hybrid outline in ink, with beat markers whenever Window Sync is on and a red shutter curtain whenever Choke closes.",
    "Two handles sit on the Space Envelope: drag DVN sideways for Window and up and down for Shape; drag FDN sideways for Decay and up and down for Shimmer. Each handle’s ring marks its resting position and its dot tracks live modulation. On the right sits the Virtual Chamber octagon, scaled by Size and geometry, with its Diffusion scattering web, inner Shimmer prism and Doppler wave rings when walls move; drag it to sweep Size live (hold Shift for fine movement, double-click to reset), or click without dragging to open the Space page. Below the chamber are the DVN ↔ FDN Balance tape and the Choke and Freeze toggles.",
    "Along the foot of the stage sit five live stations: Envelope, Space, Shimmer, Tone and Output. Click any station to open its page in the deck. The source strip at the top right holds M1 to M4, Env, Key, Bnd, Whl, Sld, AT and the matrix: a modulator chip opens its page, Env opens Output (where the follower lives), and the others open the matrix. The macro bar’s right end shows the last MIDI note and Glide time and opens Output. Aperture opens on the Envelope page at 1280 × 800, or scaled to fit smaller screens; the size readout at the top right opens a menu from 70% to 200%, remembered per session.",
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
        "Output combines level staging, equal-power dry/wet MIX, sidechain ducking, peak limiting and MIDI Key glide. Lock Mix (Send mode) preserves your Mix setting whenever you browse or load presets — ideal when Aperture sits 100% wet on an auxiliary return. INPUT trims level before the guardrails and chambers; OUTPUT trims the blended signal before the limiter.",
        "The envelope follower listens to either the main Input or the host Sidechain bus (falling back to Input while sidechain is disconnected) with configurable SENS, ATTACK and RELEASE. Raise DUCK to carve the wet tail automatically under kicks, snares or vocals; the centre LEVELS display shows IN/OUT sample peaks from −60 to +6 dBFS, live DUCK attenuation, limiter gain reduction (GR) and reported latency.",
        "With Limit on, a constant-latency look-ahead peak limiter holds output peaks at CEILING; with Limit off, a soft-clip safety ceiling from +6 dBFS remains. Aperture reports the limiter’s look-ahead latency to your host and delays the dry bypass path to match. It also reports its full decay tail length from current settings and modulation bounds (reporting an infinite tail when Freeze is active).",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Four Motion modulators, Mod 1 to Mod 4, each have their own page with Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift and ADSR shapes, plus Sync, Retrig, Envelope, Free and Free R modes. FOLLOW links a modulator to another’s shape at RATIO. Retrig, Envelope and Free R restart on incoming MIDI notes. A host can automate each modulator’s Speed and the global Motion depth; macros and routes can modulate Phase, Depth, Rate, Sustain, Speed and Swing.",
        "The matrix holds thirty-two routes with a response curve and optional via scaling source on every slot. Sources are Mod 1 to Mod 4, Env (the follower), Key (last MIDI note glided by Glide, centred at middle C), Bend, Wheel (CC1), Slide (CC74), Pressure (channel or polyphonic aftertouch) and the eight macros. Continuous parameters across Envelope, Space, Shimmer, Tone, Output and Motion are destinations; macros, toggles, choices and Glide are not.",
        "Init starts with expressive defaults: Wheel sweeps Shape toward reverse suction (+50%), Pressure blooms Shimmer (+45%), and the eight macros are named Suction, Chamber, Shimmer, Darken, Tail, Bloom, Duck and Space.",
      ],
      sections: ["Matrix", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the modulation matrix routes it to. The first eight host parameters, mapped to a controller’s first bank.",
    dvnLength:
      "Length of the Dark Velvet Noise chamber window when Window Sync is off, from 60 ms to 2.00 s.",
    shape:
      "Morphs the Dark Velvet Noise envelope from −100% (tight exponential decay) through 0% (flat plate) to +100% (reverse suction swell).",
    darkness:
      "Widens the Dark Velvet Noise boxcar pulses to roll off high frequencies smoothly with a sample-rate-independent sinc slope.",
    dvnDensity:
      "Number of active Dark Velvet Noise pulses across the window, from 8 sparse taps at 0% up to all 128 stratified pulses at 100%.",
    preDelay:
      "Delay before audio enters the velvet chamber and FDN when Pre-Delay Sync is off, from 0 to 250 ms.",
    choke:
      "Manually shuts the acoustic Choke door over the Door time and rapidly drains the FDN feedback loop.",
    chokeTime:
      "Raised-cosine transition time for the acoustic Choke door (and MIDI Door) to open or shut, from 2 to 120 ms.",
    balance:
      "Equal-power blend between the Dark Velvet Noise chamber (−100%) and the 8×8 Kronecker FDN (+100%); 0% plays both equally.",
    dvnSync:
      "Locks the Dark Velvet Noise Window length to musical beat divisions of the host tempo.",
    dvnBeats:
      "Musical beat division used for the Dark Velvet Noise window while Window Sync is on, from 1/16 to 2 Bars.",
    preDelaySync:
      "Locks Pre-Delay to musical beat divisions of the host tempo.",
    preDelayBeats:
      "Musical beat division used for Pre-Delay while Pre-Delay Sync is on, from 1/64 to 1/4.",
    midiDoor:
      "Lets incoming MIDI notes control the Choke door: Off leaves it manual, Gate opens the chamber only while a note is held, and Choke shuts and drains it while held.",
    geometry:
      "Selects the eight FDN delay-line spacings: Chamber (natural coprime), Plate (tight dense studio), Cathedral (wide cavernous) or Harmonic (just-intonation chord ratios).",
    size: "Scales all eight FDN delay lines from 0.20× to 3.00×; sweeping it bends pitch according to Doppler inertia.",
    decay:
      "Nominal RT60 decay time of the 8×8 Kronecker FDN, from 150 ms to 24.0 s.",
    decayTilt:
      "Jot multiband RT60 tilt around 1 kHz: negative damps highs faster for a warm hall; positive clears lows faster for a tight club tail.",
    diffusion:
      "Controls the norm-preserving Givens scattering angle inside the 8×8 Kronecker FDN and the depth of the DVN stereo micro-diffuser.",
    doppler:
      "Physical wall inertia when Size changes: 0% tracks quickly; higher values slow wall movement for sweeping tape/room Doppler pitch bends.",
    modDepth:
      "Depth of the quadrature chorus modulation applied across the eight FDN delay lines to soften metallic resonances.",
    modRate:
      "Speed of the quadrature chorus oscillators modulating the FDN delay lines, from 0.05 to 6.00 Hz.",
    freeze:
      "Stops new audio entering the chambers and sets FDN feedback to unity, sustaining the current cloud indefinitely.",
    shimmer:
      "Amount of in-loop quadrature pitch-shifted shimmer fed back into the FDN and blended into the late tail.",
    shimmerShift:
      "Stereo pitch-shift interval for Shimmer: +12 st, +7 st, −12 st, Oct+5th (octave left, fifth right) or Sub+Oct (octave down left, octave up right).",
    shimmerSpread:
      "Applies up to ±10 cents of opposite stereo micro-detuning between the left and right shimmer shifters for a wider cloud.",
    drive:
      "Adds strictly passive in-loop saturation (preserving RT60) and warm post-chamber asymmetric harmonic saturation, regulated by the passive energy tank.",
    lowCut:
      "24 dB/oct Linkwitz–Riley high-pass cutoff on the wet tail — and the crossover frequency for Mono Sub Shield when Sub Shield is on.",
    highCut:
      "12 dB/oct Butterworth low-pass damping cutoff on the wet tail, from 800 Hz to 20 kHz.",
    tilt: "Bilinear 1 kHz spectral tilt EQ on the wet tail, from −12 dB (warmer) to +12 dB (brighter).",
    width:
      "Mid/side stereo width of the wet signal above Mono Below, from 0% (mono) through 100% (natural) to 200% (wide).",
    shield:
      "Transient Shield amount: suppresses sharp drum or percussive attacks entering the wet chambers while keeping dry audio untouched and 100% wet sends purely wet.",
    subLock:
      "Enables Mono Sub Shield: splits below Mono Below with a phase-matched LR4 crossover so dry low end sums cleanly to mono and stays out of the stereo reverb.",
    mix: "Equal-power blend between dry (0%) and wet (100%) with no mid-mix volume dip.",
    mixLock:
      "Keeps your current Mix value unchanged when browsing or loading presets — useful when running Aperture 100% wet on a Send bus.",
    duck: "Attenuates the wet reverb tail in response to the envelope follower, carving space cleanly under vocals, kicks or snares.",
    envSource:
      "Selects whether the envelope follower listens to the main Input or the host Sidechain bus (falling back to Input if sidechain is off).",
    envSens:
      "Input gain into the envelope follower detector, from −24 to +24 dB.",
    envAttack:
      "Time for the envelope follower to rise 90% of the way to a louder signal, from 1 to 250 ms.",
    envRelease:
      "Time for the envelope follower to fall 90% of the way to a quieter signal, from 10 ms to 2.00 s.",
    inputGain:
      "Trim applied to the incoming signal before the guardrails, follower and reverb chambers.",
    outputGain:
      "Final output trim applied to the blended dry and wet signal before the peak limiter.",
    limit:
      "Enables the constant-latency look-ahead peak limiter at Ceiling; off leaves a soft-clip safety guard from +6 dBFS.",
    ceiling: "Maximum peak level held by the output limiter when Limit is on.",
    glide:
      "Time for the MIDI Key modulation source to glide 90% of the way to a new note. Not a modulation destination.",
    motion:
      "Global depth multiplier scaling what all four Motion modulators send.",
    "mod{n}Speed":
      "Reads the modulator’s cycle faster or slower in musical steps from ÷4 to ×4. Automatable by the host.",
    "mod{n}On": "Turns the modulator on or off. Off, it sends nothing.",
    "mod{n}Rate":
      "Cycle length of the modulator, from 32 bars to 1/32, in Sync, Retrig and Envelope modes.",
    "mod{n}Phase":
      "Starting phase offset of the modulator’s cycle, 0° to 360°.",
    "mod{n}Depth":
      "Modulation depth before the global Motion control scales it.",
    "mod{n}Shape":
      "Modulator waveform: Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom (drawn curve), Drift (smooth random walk) or ADSR.",
    "mod{n}Follow":
      "Own, or another modulator whose shape this modulator follows at Ratio.",
    "mod{n}Ratio":
      "Speed multiplier applied when following another modulator, from ÷4 to ×4.",
    "mod{n}Mode":
      "Sync locks to host transport; Retrig restarts on each MIDI note; Envelope plays one-shot from MIDI note; Free and Free R run in Hz (Free R restarts on MIDI note).",
    "mod{n}Hz": "Cycle frequency in Hz when Mode is Free or Free R.",
    "mod{n}Sustain":
      "Level where the shape pauses while a MIDI note is held in Envelope mode.",
    "mod{n}Loop":
      "In Envelope mode, repeats the segment up to the sustain point while a note is held.",
    "mod{n}Feel":
      "Scales the synced length straight, dotted (×1.5) or triplet (×2/3).",
    "mod{n}Swing":
      "Delays every second sixteenth note in Sync and Retrig modes.",
  },
};

export default manual;
