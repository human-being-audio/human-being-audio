// Crestline's manual: its pages and every parameter, as products/crestline's code makes them
// (core/include/cr/params.h, crest.h and modulation.h, engine/src/engine.cpp, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Crestline is a four-stage mastering and bus dynamics workstation. It cascades a flat-magnitude dispersive allpass chirp stage, a phase-coherent three-band upward-downward OTT compressor, a 24-band Bark perceptual masking clipper with up to 8× oversampled ADAA2 shaping, and a 4× oversampled inter-sample peak safety limiter.",
    "The Waveform Horizon and 24-Band Bark Masking display at the top of the window render live from the engine’s audio path, while every stage’s interactive graph is computed directly from the shared equations in crest.h. Run Precision mode for exact 256-sample latency with 257-tap Blackman–Harris FIR crossovers and 4× lookahead limiting, or switch to Direct mode for 0-sample latency tracking.",
  ],
  quickStart: [
    "Insert Crestline on a master bus, drum bus, bass group or vocal track. It processes stereo to stereo, mono to mono, or a mono track widened onto a stereo output, with an optional stereo sidechain input for the envelope follower.",
    "A new instance opens on Init in Precision mode (256 samples total latency, 8× clipper oversampling) with the safety limiter active at −0.3 dB and eight loudness-compensated macros ready along the foot of the window.",
    "Raise Dispersion on the Chirp page while watching the cyan Chirp contour drop inside the Waveform Horizon: unity-magnitude allpass dispersion reduces peak-to-RMS crest factor without changing tonal balance, while Sub Anchor keeps sub-bass phase locked below your chosen frequency.",
    "Open Multiband to dial in upward-downward OTT density without crossover phase smear, then open Clip to push Perceptual Bark Drive — the 24-band masking meter at top right shows exactly where distortion stays hidden beneath the masking floor.",
    "Toggle Auto-Gain to audition loudness-matched processing against bypassed audio, or switch on Delta to isolate the exact residual Crestline is removing and shaping.",
    "Open the preset library from the top bar to browse 34 factory presets across Master, Drum Bus, Bass / OTT, Vocal and Creative, every one level-matched and ceiling-safe.",
  ],
  layout: [
    "Crestline follows the studio layout: top bar, stage, deck of five pages and the macro bar. The stage’s headline summarises the active chain (Chirp order and dispersion, OTT depth, Clipper mode and drive, and Limiter ceiling). On the left sits the Waveform Horizon scrolling over the past three seconds: raw input peak in faint ink, post-Chirp dispersed peak in ice cyan, final limited output in warm amber, and momentary ITU-R BS.1770-4 loudness in emerald, with draggable Clip Threshold and Limiter Ceiling handles right on the trace.",
    "On the right of the stage sits the 24-Band Bark Masking and BS.1770-4 Loudness panel: each bar displays available perceptual masking headroom per critical band from 50 Hz to 14 kHz (emerald when safely masked, amber and crimson tips where clipping residual rises toward audibility), above Short-Term LUFS, Integrated LUFS, PLR (Peak-to-Loudness Ratio), Chirp peak reduction Δ, and the Auto-Gain and Delta switches.",
    "Five live stations run beneath the stage: Chirp, Multiband, Clip, Limit and Output. Click any station to open its page in the deck. The source strip at top right holds M1 to M4, Env, Key, Bnd, Whl, Sld, AT and Matrix: modulator chips open their Motion pages, Env opens Output, and the others open the 32-slot matrix. The macro bar’s right readout shows live LUFS, active latency and Key glide time and opens Output. Crestline opens at 1280 × 800 (or scaled to fit smaller screens), with a 70%–200% size menu remembered per session.",
  ],
  pages: [
    {
      title: "Chirp",
      body: [
        "Stage 1 conditions peak-to-RMS crest factor before nonlinear dynamics using a cascade of 4, 8, 12 or 16 unity-magnitude biquad allpass sections. Magnitude response stays flat to ±0.001 dB from 20 Hz to 20 kHz, so tonal balance does not change while phase-aligned harmonic spikes spread cleanly in time to reclaim several decibels of headroom.",
        "Drag the Focus handle on the Group Delay graph sideways for FOCUS (80 Hz to 6 kHz) and up and down for DISPERSION (0% to 100%). Drag the vertical Sub Anchor line sideways for SUB ANCHOR (20 to 250 Hz): frequencies below Sub Anchor stay protected in phase so club kicks and sub bass remain punchy and tight.",
        "SPREAD widens the frequency span across the allpass poles. CHIRP DIRECTION switches between Down (matched stereo allpass dispersion) and Split (opposing pole offsets across left and right for subtle phase-decorrelated width).",
      ],
      sections: ["Chirp"],
    },
    {
      title: "Multiband",
      body: [
        "Stage 2 is a phase-coherent three-band upward-downward OTT compressor. In Precision mode it splits Low, Mid and High with 257-tap Blackman–Harris FIR crossovers; in Direct mode it switches to zero-delay Linkwitz–Riley 4th-order crossovers. At 0% Depth both crossover engines null against the latency-aligned dry path below −110 dB.",
        "Switch the centre display between Transfer (showing the exact upward and downward compression curves and live band operating dots) and Bands (showing the Low, Mid and High crossover responses and real-time per-band gain meters). Drag the handles on the Transfer graph for DOWN RATIO / THRESHOLD and UP RATIO / THRESHOLD, or drag the crossovers directly on the Bands graph.",
        "DEPTH scales total OTT compression from 0% to 100%, TIME scales attack and release proportionally from 10% to 400%, and TILT shifts tonal balance smoothly across the three bands without leaving the crossover phase budget.",
      ],
      sections: ["Multiband"],
    },
    {
      title: "Clip",
      body: [
        "Stage 3 pairs a real-time 24-band Zwicker critical-band masking analyzer (with Terhardt threshold-in-quiet) against an 8×/4×/1× HIIR oversampled ADAA2 ceiling clipper. In Perceptual mode, peak overshoot is split across four phase-coherent Bark regions and allocated proportionally to masked energy before the oversampled ceiling catches any remainder, reducing audible intermodulation distortion above the masking floor compared with memoryless hard clipping.",
        "MODE chooses between Perceptual (Bark-weighted four-region shaving plus ADAA2 ceiling), Hard (oversampled ADAA2 brickwall clip), Soft (C² runtime-knee ADAA2 soft clip) and Warm (asymmetric harmonic saturation with DC blocking). Switch the centre graph between Shaper (exact transfer curve, live drive dot and draggable Drive/Threshold handles) and Masking (live 24-band critical-band masking floor vs clipping residual).",
        "MASKING blends how strongly Perceptual mode weights the Bark masking floor, KNEE rounds the ceiling transition, CLIP TONE applies a post-clip tilt shelf, and CLIP MIX blends parallel unclipped signal.",
      ],
      sections: ["Clip"],
    },
    {
      title: "Limit",
      body: [
        "Stage 4 enforces your output ceiling with a 4× inter-sample peak lookahead safety limiter in Precision mode (exact 64-sample stage delay within the 256-sample total budget) and a zero-delay causal inter-sample peak guard in Direct mode.",
        "CEILING sets the output limit from −12.0 to 0.0 dB. RELEASE sets the base recovery time (10 to 500 ms), while Auto Rel engages a dual-stage program-dependent release that stays fast on isolated drum peaks and slows smoothly on sustained loud masters to avoid pumping.",
        "LINK blends stereo gain-reduction linking continuously from 0% (independent dual-mono limiting) to 100% (locked stereo image). LATENCY switches the entire plugin cleanly between Precision (256 smp) and Direct (0 smp), and OVERSAMPLE selects 1×, 4× or 8× HIIR processing inside Stage 3 without altering the 256-sample precision latency budget. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step.",
      ],
      sections: ["Limit"],
    },
    {
      title: "Output",
      body: [
        "Output gathers INPUT and OUTPUT gain staging, dry/wet parallel MIX with session-level Lock Mix, LUFS-matched Auto-Gain, sample-aligned Delta audition, the envelope follower, Peer Bus publishing and MIDI Key GLIDE.",
        "Turn on Auto-Gain to match momentary BS.1770-4 output loudness back to the post-Input reference so louder processing never tricks your ears during A/B comparisons. Turn on Delta to hear only the difference between Crestline’s processed signal and its latency-matched input — ideal for judging exactly what Chirp, OTT and Bark clipping are touching.",
        "Lock Mix preserves your dry/wet parallel blend whenever you load or browse presets. Follower Source switches the Env modulator between Input and the external Sidechain bus, and Peer Bus publishes Crestline’s live envelope and band energy to slots Peer 1–4 for cross-track coordination with compatible Human Being Audio plugins.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Four Motion modulators, Mod 1 to Mod 4, each provide Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift and ADSR shapes with Sync, Retrig, Envelope, Free and Free R modes, plus Follow and Ratio linking and Straight/Dotted/Triplet feel with Swing. Host automation reaches Mod 1–4 Speed and global Motion depth directly.",
        "The modulation matrix holds thirty-two routes with a custom response curve and optional via scaling source on every slot. Sources are Mod 1 to Mod 4, Env, Key (glided by Glide), Bend, Wheel (CC1), Slide (CC74), Pressure and the eight macros. Continuous controls across Chirp, Multiband, Clip, Limit, Output and Motion are destinations.",
        "Every one of Crestline’s 34 factory presets ships with eight bespoke, loudness-compensated macros mapped to host parameters 1 to 8 while leaving at least four free matrix slots for your own performance routes.",
      ],
      sections: ["Matrix", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, so a controller’s first bank holds them.",
    chirpOrder: "Each section is a biquad allpass.",
    chirpOn: "The latency stays the same.",
    ottDownRatio: "One ratio for all three bands.",
    ottUpRatio: "One ratio for all three bands.",
    ottAttack: "Each band’s detector reads its RMS level.",
    clipMode: "All four curves are antialiased with ADAA2.",
    latencyMode:
      "Precision splits the bands with 257-tap FIR crossovers and catches peaks between samples; Direct uses LR4 crossovers and an instant-attack limiter.",
    autoGain: "Loudness is measured to ITU-R BS.1770-4.",
    mixLock: "It is a session setting, left alone by Undo and A/B.",
    delta: "It is left alone by Undo and A/B.",
    peerBus: "Off, or Peer 1 to Peer 4.",
  },
};

export default manual;
