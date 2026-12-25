// Hitglide's manual: its pages and every parameter, as products/hitglide's code makes them
// (core/include/rc/params.h and modulation.h, engine/src/engine.cpp, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Hitglide is a closed-loop ballistic rhythm-to-pitch continuum instrument and live break-to-tone audio effect. It accelerates live captured transients, dropped audio samples or six built-in percussion hits across the ~30 Hz human temporal-fusion threshold until discrete rhythmic ratchets fuse seamlessly into phase-locked bass, leads and stereo harmonic chords.",
    "At its core sits a closed-loop boundary-value integrator (BallisticSolver) that enforces an exact integer cycle count across any musical span so the final hit always lands sample-exact on Beat 1 while the fused apex locks to any chosen MIDI pitch with 0-sample latency — even as you bend Curve, Apex, Dynamics or Target Pitch live with the mouse.",
  ],
  quickStart: [
    "Insert Hitglide on a drum bus, breakbeat, percussion loop or MIDI instrument track. It processes stereo to stereo, mono to mono, or a mono track widened onto a stereo output, with an optional stereo sidechain input for the envelope follower.",
    "A new instance opens on Init in Auto Bar mode (2 Beats span on a 1 Bar cycle) with Auto source capture: Hitglide latches the strongest transient from your incoming drum loop automatically — or falls back to its built-in Snare when fed silence — and fires a Beat-1-locked acceleration into F2 every bar.",
    "Drop any audio one-shot straight onto the editor (or click LOAD) to fuse your own snares, foley, vocals or percussion, or click slots 1 to 4 in the Last-4 Hit History to lock and PIN any live captured drum hit right into the session.",
    "Grab the glowing pink Apex × Curve handle right inside the Ballistic Stage and drag mid-flight to bend the acceleration live (Shift + wheel tilts Dynamics from gravity decay to crescendo), drag the golden Target Pitch handle vertically to snap to any MIDI note, or engage TOUCH to play the trajectory canvas and 2D Cutoff × Fusion pad like a touch ribbon.",
    "Switch Trigger to MIDI to play Hitglide as a pitched ballistic instrument from a keyboard, or drag the WAV ↗ and MIDI ↗ pills straight out of the stage onto your DAW timeline to print Beat-1-locked stereo fills or exact-hit MIDI patterns.",
    "Open the preset library from the top bar to browse 100 factory presets. Try the Stutter, Bass, Chords and Throws categories. Hold FIRE on Tin Can Riot and raise Rattle, play a kick through Earthmover and turn Quake, or try Wake in Midnight Ferry and Dial in Ghost Operator.",
  ],
  examples: [
    {
      title: "Save the drummer’s snare for the fourth bar",
      preset: "Break Fusion",
      setup:
        "Insert Hitglide on a four-bar break in 4/4 with an A bass line. Start at the first bar of the song. Keep the kick on another track so you can pull the break back during the fill.",
      steps: [
        "On Capture choose Live and keep Band at Mid. Play the break and click the numbered slots at the foot of the waveform to audition them. Select a snare with a clean attack, press PIN and check Source changes to Sample.",
        "On Trajectory keep Auto Bar, set Cycle to 4 Bars and Span to 2 Beats. The roll starts on beat three of bar four. Keep Release at Cut.",
        "Set Apex to 75% so the acceleration reaches its pitch halfway through beat four. Keep the target at MIDI note 45, A at 110 Hz. Leave a gap in the bass there for the sub an octave below.",
        "On Output, set Mix to 100% and compare Duck at 0% and 85%. Listen for how much of the original break remains under the fill.",
      ],
      listen:
        "Loop the join into bar one. If the kick returns under a wash despite Cut, go to the Space page and turn Space down from 22% to 5%. The room can outlast the roll.",
      controls: ["captureBand", "cycle", "span", "apex", "dryDuck"],
    },
    {
      title: "Turn the roll into the bass line",
      preset: "Snare To 808",
      setup:
        "For a half-time section, put Hitglide on an empty audio track and send it notes from a MIDI track. Leave a bar free of other bass. The first beat will be a roll and the next two a sustained low C.",
      steps: [
        "Choose Internal as Source and Snare as the hit. On Trajectory keep Accel, switch Trigger to MIDI and set Span to 1 Beat. Choose Cut for Release.",
        "Draw MIDI note 36 from beat one to beat four. The held key takes over the target pitch. Keep it down past the end of the acceleration to sustain the note at about 65 Hz.",
        "On Capture compare Pitch at 0 and −7 st with Climb at 0%. Listen to the individual snare hits dropping in pitch while the rate they build towards stays the same.",
        "On Fusion leave Carrier Tone at Pure and Sub Octave at Unison. Reduce Sub from 86% to 50% before bringing the kick back.",
      ],
      listen:
        "Shorten the MIDI note to half a beat for one pass. If you hear the roll but lose the sustained bass, extend the note past beat two. Leave beat four clear for the pickup.",
      controls: ["trigger", "span", "grainPitch", "pitchTrack", "subLevel"],
    },
  ],
  layout: [
    "Hitglide follows the studio layout: top bar, stage, deck of six pages and the macro bar. The stage’s headline displays the active shape, musical span, start-to-target frequency trajectory and solved integer hit count N.",
    "On the left sits the Playable Ballistic Stage: tactile FIRE (momentary), LATCH, TOUCH (mouse-press performance play), FREEZE and REV pills alongside Shape, Trigger, Span and Pitch pills above an interactive trajectory canvas showing the glowing cyan 30 Hz Temporal-Fusion Horizon, dynamics-contoured hit pillars, oscillating fused harmonic ribbon, Beat-1 lock bar, live sweeping playhead and WAV ↗ / MIDI ↗ drag-out pills.",
    "On the right sits the Fusion Core & Transient Sculptor: clickable Source, Kit/Sample (click to audition) and Carrier Tone pills above a live captured transient waveform (with ▸ audition badge, LOAD button, draggable Hit Offset, Last-4 Hit History chips 1–4 and PIN) and a 2D Cutoff × Fusion performance pad with scroll-wheel Sub Anchor control, tightening cyan phase-lock ring and live Mono Sub correlation badge.",
    "Six live stations run beneath the stage: Trajectory, Capture, Fusion, Filter, Space and Output. Click any station to open its page in the deck. The source strip at top right holds M1 to M4, Fus (live 0..1 fusion progress), Env, Key, Bnd, Whl, Sld, AT and Matrix. Hitglide opens at 1280 × 800 (or scaled to fit smaller screens), with a 70%–200% size menu remembered per session.",
  ],
  pages: [
    {
      title: "Trajectory",
      body: [
        "Trajectory configures the closed-loop ballistic boundary-value integrator. Choose among five kinematic curves: Accel (classic rhythm-to-pitch ratchet into Beat 1), Rebound (starts fused at pitch and decelerates back into discrete hits), Arc (rises into a pitched crest and falls back into rhythm), Gravity (hyperbolic bouncing-ball restitution kinematics; negative Curve gives anti-gravity rebound) and Stutter (direct live rate scrubbing).",
        "TRIGGER chooses how phrases fire: Perform (play manually via FIRE, LATCH or MIDI, with host beat-grid end quantization), Auto Bar (fires automatically on the final Span of every Cycle), MIDI (play pitched fills and sustain the fused pitch while holding notes) and Audio (fires on incoming drum transients above Audio Threshold).",
        "Drag the handle on the centre trajectory graph sideways for FUSION APEX (15% to 85%) and vertically for BALLISTIC CURVE (−100% early rise to +100% late whip-snap). DYNAMICS tilts amplitude across the phrase from −100% (physical bouncing-ball gravity decay) to +100% (dramatic club crescendo), RELEASE chooses how Beat 1 lands (Cut for a dry downbeat drop, Snap for a centred anchor impact, or Ring for a smooth fused tail), SPAN sets phrase length (1/4 Beat to 2 Bars), CYCLE sets Auto Bar repeat interval, and START selects synced note subdivisions (1/4 to 1/32) or Free Start Hz.",
      ],
      sections: ["Trajectory"],
    },
    {
      title: "Capture",
      body: [
        "Capture feeds the 16-voice sub-sample cubic-Hermite PSOLA grain pool from a 4-slot rolling stereo onset capture ring, any dropped audio file (embedded cleanly inside your DAW session), or six RMS-calibrated built-in studio hits (Snare, Rim, Hat, Clap, Cowbell and Bell).",
        "SOURCE switches between Auto (latches live incoming transients automatically and falls back to the Internal Kit on silence), Live (incoming audio only), Internal (built-in studio kit only) and Sample (user-loaded or pinned audio). BAND filters the onset detector to Full, Low (sub/kick), Mid (snare/rim/clap) or High (hats/tops) with a live detector level bar and threshold marker on the right edge of the waveform; click slots 1 to 4 on the stage to lock any of the last four live hits, or click Pin Live to save it permanently as a user Sample.",
        "Drag the handle on the live waveform display horizontally for HIT OFFSET (0 to 150 ms) and vertically for PSOLA GRAIN WIDTH (50% to 250%). GRAIN PITCH transposes the grain formant independently from the ballistic rate (−24 to +24 st), FORMANT CLIMB ties grain pitch to fusion progress, Freeze locks the live capture ring, and REVERSE flips every grain into backwards suction.",
      ],
      sections: ["Capture"],
    },
    {
      title: "Fusion",
      body: [
        "Fusion bridges the discrete transient grain pool into a rock-solid pitched tone above 30 Hz using a single-clock phase-synchronous harmonic carrier and a 24 dB/oct Linkwitz–Riley (LR4) mono sub anchor.",
        "TARGET PITCH sets the fused note from C1 (32.7 Hz) to C6 (1046.5 Hz) with FINE TUNE (±50 cents) and PITCH GLIDE (0 to 250 ms). CARRIER TONE selects Pure (clean fundamental + 2nd harmonic), Growl (saturated odd/even neuro stack), Saw (band-limited additive saw locked to the ballistic clock), Metal (inharmonic FM bell/percussion carrier) or Matched (an 8-harmonic additive carrier shaped directly from the active source’s measured spectral imprint). CHORD expands the fused upper carrier into quadrature stereo voicings (Mono, Octave, 5th, Minor, Major, Min7 or Sus2) with zero mono cancellation.",
        "SUB ANCHOR blends a phase-locked sine sub at −1 Oct, Unison or +1 Oct relative to the fused pitch, while Mono Sub Anchor (< split) enforces LR4 mono summing below SUB SPLIT (50 to 220 Hz) — scrubbing even post-saturation and post-reverb low-frequency stereo energy so club sub correlation stays above 0.995.",
      ],
      sections: ["Fusion"],
    },
    {
      title: "Filter",
      body: [
        "Filter shapes the upper ballistic band (> Sub Split) through Human Being Audio’s shared 23-model filterbank (SVF LP/HP/BP/Notch/Peak/Allpass/Morph, Ladder 6–24 dB, Sallen-Key, Vari-state, Vowel, Stagger 5, Comb+, Comb−, FreqShift and Thru), followed by analytic RMS-compensated ADAA2 tanh saturation and flat-magnitude allpass Dispersion + air sheen.",
        "The solid curve plots the filter’s resting frequency response while the translucent ghost trace shows the exact response at full fusion, calculated directly from FilterResponse. Drag the handle horizontally for CUTOFF (20 Hz to 20 kHz) and vertically for RESONANCE.",
        "FUSION SWEEP moves filter cutoff bidirectionally up to ±4 octaves as the ballistic trajectory crosses the 30 Hz fusion horizon, ADAA DRIVE saturates smoothly from clean warmth to aggressive neuro growl without aliasing or loudness jumps, and DISPERSION blends flat-magnitude allpass phase smear and top-end air.",
      ],
      sections: ["Filter"],
    },
    {
      title: "Space",
      body: [
        "Space pairs a sub-safe 4×4 unitary Hadamard stereo diffusion bloom (> Sub Split) with stereo grain width.",
        "Drag the handle on the diffusion tail plot horizontally for DECAY (60 ms to 3.60 s) and vertically for SPACE MIX (0% to 100%). Because the Hadamard bloom runs strictly above Sub Split and rings across Beat 1 after the phrase finishes, soaring rises dissolve smoothly into the next bar’s downbeat while the mono sub stays dry and centred.",
      ],
      sections: ["Space"],
    },
    {
      title: "Output",
      body: [
        "Output holds the wet/dry MIX, the INPUT trim before the capture and the OUTPUT trim after everything else. Lock Mix keeps your send/return blend when you load a preset.",
        "DUCK turns the dry drum loop down while a phrase plays, so fills cut through dense breaks. The Env source in the matrix follows the Input or the Sidechain. SENS raises or lowers what it hears, and ATTACK and RELEASE set how fast it rises and falls. The page shows the follower beside the output’s sample peaks.",
        "With Ceiling Limit on, a soft clipper holds the output at CEILING without adding latency. GR shows how much it takes off.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Four Motion modulators, Mod 1 to Mod 4, each provide Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift and ADSR shapes with Sync, Retrig, Envelope, Free and Free R modes, plus Follow and Ratio linking and Straight/Dotted/Triplet feel with Swing. Host automation reaches Mod 1–4 Speed and global Motion depth directly.",
        "The modulation matrix holds thirty-two routes with a custom response curve and optional via scaling source on every slot. Alongside Mod 1 to Mod 4, Env, Key, Bend, Wheel (CC1), Slide (CC74), Pressure and the eight macros, Hitglide provides a live Fusion source (0..1) that tracks the ballistic trajectory crossing the 30 Hz temporal-fusion horizon in real time.",
        "Every one of Hitglide’s 100 factory presets ships with eight bespoke, loudness-balanced performance macros mapped to host parameters 1 to 8 while leaving free matrix slots for your own routes.",
      ],
      sections: ["Matrix", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "A performance macro: drives its assigned routes in the modulation matrix. Mapped to the first eight host parameters.",
    shape:
      "Ballistic kinematic trajectory: Accel (rhythm to pitch), Rebound (pitch to rhythm), Arc (rise-crest-fall), Gravity (bouncing-ball restitution) or Stutter (continuous rate scrub).",
    trigger:
      "How ballistic phrases launch: Perform (FIRE/LATCH/MIDI with beat quantization), Auto Bar (last Span of every Cycle), MIDI (pitched note trigger + apex sustain) or Audio (transient threshold trigger). In Auto Bar, and while Fire or Latch is on, Hitglide tells your host its tail never ends.",
    span: "Musical length of one ballistic phrase, from 1/4 Beat to 2 Bars.",
    cycle:
      "Repeat period in Auto Bar mode, from 1 Bar to 8 Bars (the phrase occupies the final Span of each cycle).",
    startRate:
      "Host-synced starting rhythmic subdivision (1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32) or Free (uses Start Hz).",
    startHz:
      "Free-running starting pulse rate from 2.00 to 28.0 Hz when Start Rate is set to Free.",
    curve:
      "Warps ballistic timing from −100% (early rise into pitch) through 0% (pure geometric) to +100% (late whip-snap into Beat 1); in Gravity mode negative values engage anti-gravity rebound.",
    apex: "Normalised position along the phrase (15% to 85%) where the trajectory reaches full fused target pitch (or direct rate position in Stutter mode).",
    targetNote:
      "Target fused pitch from C1 (MIDI 24) to C6 (MIDI 84); accepts musical note names (F2, C#3) or Hz.",
    fineTune:
      "Fine pitch offset applied to the fused target pitch, from −50 to +50 cents.",
    fusionDrive:
      "Blend level of the phase-locked harmonic fusion carrier above the 30 Hz threshold, from 0% to 100%.",
    carrierTone:
      "Harmonic character of the single-clock fusion carrier: Pure, Growl, Saw, Metal or Matched (shaped live from the active transient’s 8-band spectral imprint).",
    subLevel:
      "Level of the phase-locked mono sine sub anchor blended during fusion, from 0% to 100%.",
    subOctave:
      "Octave relationship of the mono sub anchor relative to Target Pitch: −1 Oct, Unison or +1 Oct.",
    subSplitHz:
      "24 dB/oct Linkwitz–Riley crossover frequency (50 to 220 Hz) separating the mono sub anchor from upper stereo processing.",
    glideMs:
      "Portamento smoothing time for Target Pitch and live MIDI note changes, from 0.0 to 250 ms.",
    source:
      "Transient source for the PSOLA grain pool: Auto (live capture with internal kit fallback), Live (incoming audio only), Internal (built-in kit only) or Sample (loaded or pinned user audio).",
    kitHit:
      "Built-in RMS-calibrated studio percussion hit used in Internal or Auto fallback mode: Snare, Rim, Hat, Clap, Cowbell or Bell.",
    captureStart:
      "Playback start offset inside the captured or internal transient buffer, from 0.0 to 150 ms.",
    grainWidth:
      "PSOLA grain window overlap ratio relative to the instantaneous cycle period, from 50% to 250%.",
    grainPitch:
      "Independent formant/playback transposition of the PSOLA grains, from −24.0 to +24.0 semitones.",
    pitchTrack:
      "Amount of upward or downward grain pitch climb linked to live fusion progress (−100% to +100%).",
    reverse:
      "Plays every launched PSOLA transient grain backwards for suction fills and dreamwave swells.",
    freeze:
      "Locks the current stereo transient inside the rolling capture ring so incoming audio does not overwrite it.",
    filterModel:
      "Selects among 23 studio filter topologies (SVF, Ladder 6–24 dB, Sallen-Key, Vari-state, Vowel, Stagger 5, Comb+, Comb−, FreqShift and Thru).",
    filterCutoff:
      "Resting cutoff or tuning frequency of the upper-band studio filter, from 20.0 Hz to 20.0 kHz.",
    filterRes: "Filter resonance, feedback or emphasis amount, from 0% to 95%.",
    filterShape:
      "Moves the Morph model from low-pass to high-pass, or sets a Vari model's slope; other models ignore it (0% to 100%).",
    filterFusion:
      "Bidirectional cutoff sweep (±4 octaves) coupled directly to the live 30 Hz fusion curve (−100% to +100%).",
    satDrive:
      "Analytic RMS-compensated ADAA2 tanh harmonic drive on the upper ballistic band, from 0% to 100%.",
    character:
      "Blends flat-magnitude 8-pole allpass transient dispersion and top-end air sheen, from 0% to 100%.",
    stereoWidth:
      "Stereo mid/side width applied strictly above Sub Split, from 0% (mono) to 200% (extra wide).",
    spaceMix:
      "Equal-power blend of the 4×4 unitary Hadamard stereo diffusion bloom on the upper band, from 0% to 100%.",
    spaceDecay:
      "RT60 decay time of the Hadamard stereo diffusion tail, from 60 ms to 3.60 s.",
    spaceDamp:
      "Low-pass damping cutoff inside the Hadamard diffusion loop, from 1.20 to 18.0 kHz.",
    dryDuck:
      "Automatically ducks the dry input audio while a ballistic phrase is sounding, from 0% to 100%.",
    mix: "Overall wet/dry blend between the dry input and Hitglide’s ballistic output, from 0% to 100%.",
    outputGain: "Post-chain output trim from −18.0 to +12.0 dB.",
    fire: "Momentary performance trigger that launches a ballistic phrase immediately while pressed or automated.",
    latch:
      "Latches continuous triggering (and sustains fused pitch in MIDI/Stutter modes) until toggled off.",
    subLock:
      "Enforces 24 dB/oct Linkwitz–Riley mono summing below Sub Split across both the sub anchor and post-FX upper band.",
    envSens:
      "Input gain applied to the Env modulation follower, from −24.0 to +24.0 dB.",
    envSource:
      "Selects whether the Env modulation follower listens to the main Input or the external Sidechain bus.",
    envAttack:
      "Attack time of the Env modulation follower, from 1.0 to 120 ms.",
    envRelease:
      "Release time of the Env modulation follower, from 20.0 ms to 1.20 s.",
    inputGain: "Pre-capture input trim from −18.0 to +18.0 dB.",
    limit: "Engages the 0-sample linked C² output safety ceiling.",
    ceiling:
      "Ceiling threshold of the linked output safety clipper, from −12.0 to 0.0 dB.",
    mixLock:
      "Session-level toggle that preserves your current Mix percentage when loading presets (excluded from Undo and A/B).",
    audioThresh:
      "Level that launches a phrase in Audio trigger mode, from −48.0 to −3.0 dB.",
    dynamics:
      "Ballistic amplitude contour across the phrase from −100% (natural bouncing-ball gravity decay) through 0% (even) to +100% (dramatic club crescendo); modulatable in the matrix.",
    chordMode:
      "Harmonic voicing of the fused upper carrier above Sub Split: Mono, Octave, 5th, Minor, Major, Min7 or Sus2, using quadrature stereo voices that stay mono-compatible while the sub anchor stays mono.",
    releaseMode:
      "How the ballistic phrase concludes at Beat 1: Cut (clean downbeat drop), Snap (tight centred Beat-1 anchor impact) or Ring (smooth decaying fused pitch/chord tail).",
    captureBand:
      "Frequency band monitored by the live onset detector and Audio trigger: Full, Low (sub/kick), Mid (snare/rim/clap) or High (hats/percussion).",
    touchPlay:
      "Session workflow toggle (excluded from presets and Undo) that turns mouse drags on the Ballistic Stage and 2D Cutoff × Fusion pad into live momentary FIRE triggers.",
    internalBpm:
      "Fallback tempo (60 to 220 BPM) used when the host transport is stopped or in Standalone mode.",
    motion:
      "Global depth scaling all four Motion modulators together, from 0% to 100%.",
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
