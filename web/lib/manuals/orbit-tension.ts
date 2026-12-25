// Orbit Tension's manual: its pages and every parameter, as products/orbit-tension's code makes them
// (core/include/co/params.h, field_law.h and modulation.h, engine/src/engine.cpp, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Orbit Tension is a four-node cross-feedback modulation, nonlinear resonance and live audio-morphing space effect. Load any of eight hardware-derived engines — Phaser-DDL, Doppler, Van der Pol, Cavity, Octa-Chorus, Vortex, Micro-Pitch and Non-Lin Halo — into Nodes A, B, C and D, wire them through Serial, Dual, Quad or Cross topologies with bipolar cross-feedback regulated by a passive energy tank, and perform live from the Orbital Morph Arena.",
    "Every response curve in the editor (asymmetric 4–12 stage Phaser-DDL, three-band Tunable Cavity, Van der Pol phase portrait, 3D binaural Doppler orbit, ESP wet bus saturation, LR4 Mono Sub Shield and the 23-model Post Filter with 1 kHz Tilt) is drawn from the shared equations in field_law.h, keeping what you see locked to what plays.",
  ],
  quickStart: [
    "Insert Orbit Tension on a Reese bass, drum break, synth pad, cowbell stab, vocal or return bus. It processes stereo to stereo, mono to mono, or a mono track widened onto a stereo output, with an optional stereo sidechain input for Env to Morph and wet Duck.",
    "Drag the glowing orb inside the Orbital Morph Arena sideways to sweep Morph and up and down to sweep Swirl. Click SPRING to arm critically damped elastic return on mouse-up, toggle SYNC to lock Phaser-DDL, Doppler, Octa-Chorus, Vortex and Non-Lin Halo to host tempo, or click MUTATE for a single-undo curated FX randomization.",
    "Shift-click any Node Orb (A, B, C or D) in the arena to mute or unmute it instantly, right-click a Node Orb to swap its engine without leaving the Stage, or click FREEZE to hold active delay and halo loops indefinitely.",
    "Click any of the seven live stations beneath the arena (Node A, Node B, Node C, Node D, Routing, Tone, Output) to inspect and sculpt its interactive graph, or use the eight loudness-compensated macros along the foot of the window.",
    "Keep low end club-tight with Sub Shield on the Tone page: frequencies below Mono Below stay strictly mono and bypass modulation, cross-feedback and post-filter smear.",
    "Open the preset library from the top bar to browse 100 factory presets. Try Snare Guillotine in Drums or Two Takes Apart in Vocals. Look in Space for dub echoes and atmospheres, Motion for modulation, pitch and transitions, and Bass for growls and tuned resonance. Start with the first macro.",
  ],
  examples: [
    {
      title: "Play the growl from a ghost snare",
      preset: "Reese VDP Snarl",
      setup:
        "Hold a Reese across two bars. Make a separate audio track with a short snare on the last sixteenth of beat two and a quieter one on beat four. Feed that track to Orbit Tension’s sidechain before its fader and turn the fader down.",
      steps: [
        "Keep Serial routing and Mono Below at 120 Hz with Sub Shield on. On the matrix page set Motion to 0% to stop Mod 1 moving Node A’s Tune.",
        "On Output set Follower to Sidechain and Duck to 0%. Start with Attack at 3 ms and Release at 110 ms. The two snare accents should register separately on the follower graph.",
        "Set Morph to 30%. On Routing compare Env to Morph at 0% and +55%. The louder hit pulls Morph further up, raising the Van der Pol tuning before the signal reaches the phaser.",
        "Set B to A to zero, then try +20% to feed some of that phaser output back into the resonator.",
      ],
      listen:
        "Listen with the snare fader still down. If both growls sound equally strong and the follower peaks flatten at the top, lower Sensitivity by 6 dB. If they linger, shorten Release to 70 ms.",
      controls: ["motion", "envSource", "envToMorph", "envRelease", "fbBtoA"],
    },
    {
      title: "Fold a percussion echo into a pitched fill",
      preset: "Vortex Cycloid Scatter",
      setup:
        "Insert Orbit Tension on a track with a clipped metal hit on beat three and a softer copy on beat four. Leave the first beat of the next bar empty so you can hear where the fill ends.",
      steps: [
        "Keep Dual routing. Set Node C’s Level and Routing’s Spiral to 0% to hear the Vortex lane without the Doppler part feeding back across it.",
        "Turn Motion and Env to Morph down to 0%. Leave Sync on. Set Node A’s Time to 57% for an eighth-note base at the project tempo. The six taps spread around that timing.",
        "At 35% Morph compare Rev/Regen at +60% and −60%. The negative setting reverses alternate output taps while the forward taps keep circulating. Keep the negative setting.",
        "Automate Morph from 35% to 95% over beat four. Above 55% the base delay shortens towards a resonator. Hold it high through the gap and reset before the next hit.",
      ],
      listen:
        "Compare the two hits at equal playback volume. If the rising ring buries the next kick, reduce Rev/Regen to −35% and pull Mix down to 40%.",
      controls: [
        "nodeCLevel",
        "fbSpiral",
        "nodeARate",
        "nodeAFeedback",
        "morph",
      ],
    },
  ],
  layout: [
    "Orbit Tension follows the studio layout: top bar, stage, deck of seven stations and the macro bar. The stage pairs the live Orbital Morph Arena on the left with the quick-access Topology, Mutate, Spring, Sync, Freeze, Morph, Swirl, Spiral, Env to Morph and Mix rail on the right.",
    "Inside the Orbital Morph Arena, Nodes A, B, C and D illuminate with their live audio level and orbiting phase markers, linked by glowing violet and cyan feedback filaments showing real-time cross-feedback energy along B to A, D to C and Spiral paths. When Env to Morph is active, a live tether pulls the orb dynamically from its rest anchor.",
    "Seven live stations run beneath the arena: Node A, Node B, Node C, Node D, Routing, Tone and Output. The source strip at top right holds M1 to M4, Morph, Swirl, Env, Key, Bnd, Whl, Sld, AT and Matrix: modulator chips open their Motion pages, Morph and Swirl open Routing, Env opens Output, and the others open the 32-slot matrix. Orbit Tension opens at 1280 × 800 (or scaled to fit smaller screens), with a 70%–200% size menu remembered per session.",
  ],
  pages: [
    {
      title: "Stage & Routing",
      body: [
        "The Orbital Morph Arena maps X to Morph (0% to 100%) and Y to Swirl (0% to 100%). In Latch mode the orb stays where you drop it; in Spring mode (armed via the SPRING pad or Orb Return) releasing the mouse returns the orb smoothly along a critically damped spring set by Spring Time (60 ms to 1.20 s). Shift-click any node orb to mute/unmute, right-click a node orb to swap its engine, or click MUTATE in the console header for a single-undo curated randomization that preserves Mix, Output and Sub Shield.",
        "TOPOLOGY wires the four nodes into Serial (A → B → C → D cascade), Dual (parallel A → B and C → D lanes), Quad (four parallel lanes with coupled return paths) or Cross (X-coupled A/C front end feeding cross-summed B/D stages).",
        "B TO A, D TO C and SPIRAL apply bipolar (−100% to +100%) saturating cross-feedback across the node graph. A passive energy tank continuously monitors loop energy so supercritical settings sustain lush resonance without runaway clipping, while the Routing page plots the live asymmetric ESP Bus Drive transfer curve.",
      ],
      sections: ["Morph Field"],
    },
    {
      title: "Nodes A, B, C & D",
      body: [
        "Each of the four identical slots can load any of eight engines: Phaser-DDL (4/6/8/12-stage asymmetric ZDF allpass cascade with re-entrant 3:2 stereo feedback delay), Doppler (velocity-bounded 3D binaural orbit out to about 26 m with counter-rotating Horn+Rotor on positive feedback and Sample-and-Hold 3D coordinate stepping on negative feedback), Van der Pol (envelope-tracked bounded relaxation oscillator-filter entrained to incoming audio), Cavity (three-band resonant enclosure tuned to 264 / 736 / 6332 Hz ratios with 3-wall stereo reflections and transient bend), Octa-Chorus (eight velocity-capped staggered voices spanning jet-flange to lush symphonic chorus), Vortex (six-tap echo-to-resonator morphing constellation with tape-style Doppler glide above 55% Morph and Hann-windowed reverse slices on negative feedback), Micro-Pitch (dual-window stereo pitch shifter spanning fine micro-detune through +12/+7 fifth+octave shimmer and −12/−5 sub spirals) and Non-Lin Halo (steep reverse-suction to gated-slam early reflections feeding cascaded stereo Schroeder diffusers and a four-line Kronecker halo).",
        "Every Node page draws an interactive picture tailored to its active engine (notch spectrum for Phaser-DDL, 3D ear-orbit map for Doppler, live limit-cycle phase portrait for Van der Pol, 3-band cavity magnitude curve for Cavity, tap constellation for Vortex, voice trajectories for Octa-Chorus, pitch shift intervals for Micro-Pitch, and pulse contour for Non-Lin Halo). Drag the handle directly on the graph to sweep the engine’s two primary axes while Rate, Depth, Spread, Feedback and Level sit beside it.",
      ],
      sections: ["Node A", "Node B", "Node C", "Node D"],
    },
    {
      title: "Tone & Space",
      body: [
        "After the four-node feedback graph and ESP Bus Drive, the wet signal passes through a 23-model Post Filter (`hba::dsp::Filter`: state-variable LP/HP/BP, Notch, Peak, Allpass, Morph, saturating ladders, Sallen-Key, variable-slope shapes, Vowel, Stagger 5, tuned Combs, Frequency Shifter and Thru) followed by a 1 kHz bilinear Tilt shelf and Mid/Side stereo Width.",
        "When Sub Shield is enabled, an LR4 crossover splits the input at Mono Below (20 to 300 Hz): sub-bass sums cleanly to mono, bypasses modulation and cross-feedback, and recombines phase-coherently before the equal-power wet/dry Mix.",
        "Drag the filter handle on the Tone graph for Cutoff and Resonance, or drag the vertical cyan Sub Shield marker sideways to set Mono Below while watching both the composite filter+tilt curve and the LR4 crossover slopes update live.",
      ],
      sections: ["Tone & Space"],
    },
    {
      title: "Output",
      body: [
        "Output gathers pre-chain Input gain, equal-power dry/wet Mix with session-level Mix Lock, wet Duck driven by the follower, post-chain Output trim, a safety Limiter with Ceiling, MIDI Key Glide and the envelope follower’s Source (Input or external Sidechain), Sensitivity, Attack and Release.",
        "Lock Mix keeps your current dry/wet balance intact while browsing factory or user presets (excluded from Undo and A/B). Enable Sidechain as the Follower Source to pump wet spaces around a kick drum or drive Env to Morph from another track’s rhythm.",
        `QUALITY oversamples the wet ESP bus drive at 1×, 2× or 4× (default 2×; presets, Undo and A/B leave it alone). ${ON_RENDER}`,
      ],
      sections: ["Output"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Four Motion modulators, Mod 1 to Mod 4, each provide Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift and ADSR shapes with Sync, Retrig, Envelope, Free and Free R modes, plus Follow and Ratio linking and Straight/Dotted/Triplet feel with Swing. Host automation reaches Mod 1–4 Speed and global Motion depth directly.",
        "The modulation matrix holds thirty-two routes with a custom response curve and optional via scaling source on every slot. Sources are Mod 1 to Mod 4, Morph, Swirl, Env, Key (glided by Glide), Bend, Wheel (CC1), Slide (CC74), Pressure and the eight macros. Continuous controls across Morph Field, Nodes A–D, Tone & Space, Output and Motion are destinations.",
        "Each of the 100 presets maps eight named macros to the first eight host parameters and leaves at least four matrix slots free. In Bass, Drums, Motion, Space and Vocals, macro 4 also controls how much a Motion lane moves the stereo width. Look for Macro 4 in the Via column.",
      ],
      sections: ["Matrix", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "A performance macro: drives its assigned routes in the modulation matrix. Mapped to the first eight host parameters.",
    morph:
      "Horizontal axis of the Orbital Morph Arena (0% to 100%): transforms geometry, harmonic ratios, delay constellations and engine character across all four nodes simultaneously.",
    swirl:
      "Vertical axis of the Orbital Morph Arena (0% to 100%): scales modulation rate, Doppler orbital velocity and stereo swirl depth across all four nodes.",
    topology:
      "Selects how Nodes A, B, C and D interconnect: Serial (A→B→C→D), Dual (parallel A→B and C→D), Quad (four parallel paths) or Cross (X-coupled A/C into B/D).",
    fbBtoA:
      "Bipolar cross-feedback (−100% to +100%) routing Node B back into Node A through the ESP bus saturator and passive energy tank.",
    fbDtoC:
      "Bipolar cross-feedback (−100% to +100%) routing Node D back into Node C through the ESP bus saturator and passive energy tank.",
    fbSpiral:
      "Bipolar global spiral cross-feedback (−100% to +100%) coupling the outer return of the four-node graph back into its entry, regulated by the passive energy tank.",
    envToMorph:
      "Dynamic modulation depth (−100% to +100%) allowing the input or sidechain envelope follower to push the Orbital Morph orb live.",
    freeze:
      "Locks active Phaser-DDL, Vortex, Micro-Pitch and Non-Lin Halo delay lines at high regeneration while muting new input writes so textures hold indefinitely.",
    springMode:
      "Switches Orbital Morph Arena release behaviour between Latch (holds last position) and Spring (critically damped elastic return on mouse-up).",
    springTime:
      "Return settling time for Spring mode on the Orbital Morph Arena, from 60.0 ms to 1.20 s.",
    tempoSync:
      "Locks Phaser-DDL, Doppler, Octa-Chorus, Vortex and Non-Lin Halo delay times and orbital modulation rates to musical subdivisions of host BPM, from 20 to 400 BPM. At slow tempos the longest delays stop at a limit: 920 ms in Vortex, 950 and 640 ms in Phaser-DDL and 520 ms in Non-Lin Halo.",
    nodeAEngine: "Selects the active DSP engine loaded into Node A.",
    nodeARate:
      "Primary rate, tuning, scale or window size control for Node A (0% to 100%).",
    nodeADepth:
      "Modulation depth, excitation, resonance or decay density for Node A (0% to 100%).",
    nodeASpread:
      "Stereo phase offset, stage count, constellation pattern or reflection density for Node A (0% to 100%).",
    nodeAFeedback:
      "Bipolar internal feedback, polarity, coupling or contour shape for Node A (−100% to +100%).",
    nodeALevel:
      "Wet mix level of Node A within the four-node graph (0% to 100%).",
    nodeBEngine: "Selects the active DSP engine loaded into Node B.",
    nodeBRate:
      "Primary rate, tuning, scale or window size control for Node B (0% to 100%).",
    nodeBDepth:
      "Modulation depth, excitation, resonance or decay density for Node B (0% to 100%).",
    nodeBSpread:
      "Stereo phase offset, stage count, constellation pattern or reflection density for Node B (0% to 100%).",
    nodeBFeedback:
      "Bipolar internal feedback, polarity, coupling or contour shape for Node B (−100% to +100%).",
    nodeBLevel:
      "Wet mix level of Node B within the four-node graph (0% to 100%).",
    nodeCEngine: "Selects the active DSP engine loaded into Node C.",
    nodeCRate:
      "Primary rate, tuning, scale or window size control for Node C (0% to 100%).",
    nodeCDepth:
      "Modulation depth, excitation, resonance or decay density for Node C (0% to 100%).",
    nodeCSpread:
      "Stereo phase offset, stage count, constellation pattern or reflection density for Node C (0% to 100%).",
    nodeCFeedback:
      "Bipolar internal feedback, polarity, coupling or contour shape for Node C (−100% to +100%).",
    nodeCLevel:
      "Wet mix level of Node C within the four-node graph (0% to 100%).",
    nodeDEngine: "Selects the active DSP engine loaded into Node D.",
    nodeDRate:
      "Primary rate, tuning, scale or window size control for Node D (0% to 100%).",
    nodeDDepth:
      "Modulation depth, excitation, resonance or decay density for Node D (0% to 100%).",
    nodeDSpread:
      "Stereo phase offset, stage count, constellation pattern or reflection density for Node D (0% to 100%).",
    nodeDFeedback:
      "Bipolar internal feedback, polarity, coupling or contour shape for Node D (−100% to +100%).",
    nodeDLevel:
      "Wet mix level of Node D within the four-node graph (0% to 100%).",
    subLock:
      "Engages the LR4 Mono Sub Shield so sub-bass below Mono Below stays strictly mono and bypasses modulation and cross-feedback.",
    subShieldHz:
      "Crossover frequency of the LR4 Mono Sub Shield, from 20.0 Hz to 300 Hz.",
    filterModel:
      "Selects any of the studio’s 23 filter models (or Thru) applied to the wet high band after the four-node graph.",
    filterCutoff:
      "Cutoff or centre frequency of the wet Post Filter, from 20.0 Hz to 20.0 kHz.",
    filterRes:
      "Resonance, feedback or focus amount of the wet Post Filter (0% to 100%).",
    filterShape:
      "Moves the Morph model from low-pass to high-pass, or sets a Vari model's slope; other models ignore it (0% to 100%).",
    tilt: "1 kHz bilinear spectral tilt shelf on the wet path, from −12.0 dB (warm) to +12.0 dB (bright).",
    width:
      "Mid/Side stereo width of the wet high band, from 0% (mono) through 100% (natural) to 200% (extra wide).",
    drive:
      "Asymmetric ESP bus saturation amount on the wet signal and cross-feedback loop (0% to 100%, bypassed cleanly at 0%).",
    duck: "Attenuates the wet signal dynamically in response to the input or sidechain envelope follower (0% to 100%).",
    mix: "Equal-power dry/wet blend between the input and the processed signal (0% to 100%).",
    mixLock:
      "Session-level toggle that preserves your current Mix percentage when loading or browsing presets (excluded from Undo and A/B).",
    inputGain: "Pre-processing input gain trim from −24.0 to +24.0 dB.",
    outputGain: "Post-processing output trim from −24.0 to +24.0 dB.",
    limit: "Engages the look-ahead output safety limiter.",
    ceiling:
      "Maximum output ceiling enforced when the safety limiter is active, from −12.0 to 0.0 dB.",
    envSens:
      "Gain trim feeding the input or sidechain envelope follower, from −24.0 to +24.0 dB.",
    envSource:
      "Selects whether the Env follower listens to the main Input or the external Sidechain bus.",
    envAttack: "Attack time of the envelope follower, from 1.00 to 250 ms.",
    envRelease:
      "Release time of the envelope follower, from 10.0 ms to 2.00 s.",
    glide:
      "Portamento smoothing time for the MIDI Key modulation source, from 0.00 ms to 2.00 s.",
    quality:
      "Presets, Undo and A/B leave Quality alone; reported latency adjusts cleanly for the active oversampling factor.",
    motion:
      "Global depth scaling all four Motion modulators together (0% to 100%).",
    "mod{n}Speed":
      "Continuous playback speed multiplier for Motion modulator {n}, from ÷4 to ×4 (automatable).",
    "mod{n}On": "Enables or mutes Motion modulator {n}.",
    "mod{n}Rate":
      "Host-synced musical cycle length for Motion modulator {n}, from 32 bars down to 1/32.",
    "mod{n}Phase":
      "Starting phase offset for Motion modulator {n}, from 0° to 360°.",
    "mod{n}Depth":
      "Output amplitude depth of Motion modulator {n}, from 0% to 100%.",
    "mod{n}Shape":
      "Waveform or contour generator for Motion modulator {n}: Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift or ADSR.",
    "mod{n}Follow":
      "Links Motion modulator {n} to track another modulator’s curve instead of its own.",
    "mod{n}Ratio":
      "Frequency ratio applied when Motion modulator {n} follows another modulator, from ÷4 to ×4.",
    "mod{n}Mode":
      "Clocking and trigger behaviour for Motion modulator {n}: Sync, Retrig, Envelope, Free or Free R.",
    "mod{n}Hz":
      "Free-running oscillator frequency for Motion modulator {n} when Mode is Free or Free R, from 0.05 to 20.0 Hz.",
    "mod{n}Sustain":
      "In Envelope mode, how far through its shape Motion modulator {n} holds while a MIDI note is held, from 0% to 100%.",
    "mod{n}Loop":
      "In Envelope mode, repeats the shape of Motion modulator {n} up to its Sustain point while a MIDI note is held. Set Sustain below 100% to hear it.",
    "mod{n}Feel":
      "Rhythmic subdivision multiplier for synced Motion modulator {n}: Straight, Dotted or Triplet.",
    "mod{n}Swing":
      "Swing displacement applied to rhythmic steps in Motion modulator {n}, from 50% (straight) to 75%.",
  },
};

export default manual;
