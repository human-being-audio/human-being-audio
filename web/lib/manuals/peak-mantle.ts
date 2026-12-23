// Peak Mantle's manual: its pages and every parameter, as products/peak-mantle's code makes them
// (core/include/cr/params.h, crest.h and modulation.h, engine/src/engine.cpp, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Peak Mantle is a four-stage mastering and bus dynamics workstation. It cascades a flat-magnitude dispersive allpass chirp stage, a phase-coherent three-band upward-downward OTT compressor, a 24-band Bark perceptual masking clipper with up to 8× oversampled ADAA2 shaping, and a 4× oversampled inter-sample peak safety limiter.",
    "The Waveform Horizon and 24-Band Bark Masking display at the top of the window render live from the engine’s audio path, while every stage’s interactive graph is computed directly from the shared equations in crest.h. Run Precision mode for exact 256-sample latency with 257-tap Blackman–Harris FIR crossovers and 4× lookahead limiting, or switch to Direct mode for 0-sample latency tracking.",
  ],
  quickStart: [
    "Insert Peak Mantle on a master bus, drum bus, bass group or vocal track. It processes stereo to stereo, mono to mono, or a mono track widened onto a stereo output, with an optional stereo sidechain input for the envelope follower.",
    "A new instance opens on Init in Precision mode (256 samples total latency, 8× clipper oversampling) with the safety limiter active at −0.3 dB and eight loudness-compensated macros ready along the foot of the window.",
    "Raise Dispersion on the Chirp page. Compare the cyan trace with the input in Waveform Horizon. Some peaks will fall as their harmonics spread out in time. Others can rise if the harmonics line up.",
    "Open Multiband to dial in upward-downward OTT density without crossover phase smear, then open Clip to push Perceptual Bark Drive — the 24-band display compares the clipping residual with an estimate of what the music can mask. Check the quietest hits by ear.",
    "Toggle Auto-Gain to audition loudness-matched processing against bypassed audio, or switch on Delta to isolate the exact residual Peak Mantle is removing and shaping.",
    "Open the preset library from the top bar to browse 34 factory presets across Master, Drum Bus, Bass / OTT, Vocal and Creative, every one level-matched and ceiling-safe.",
  ],
  examples: [
    {
      title: "Trade a snare peak for headroom before clipping",
      preset: "Phase Headroom",
      setup:
        "Loop the loudest two bars of your drum group with one bare snare followed by a kick and snare together. Leave the master chain out while you compare. A phase change that helps one hit can raise the next.",
      steps: [
        "Keep Mix at 100% and Auto-Gain off. Turn Chirp off, set Multiband Depth to 0% and leave the clipper and limiter in place. If SHAVE stays dark, raise Input until the bare snare loses about 1 dB. On Output, compare SHAVE and LIM GR on both hits.",
        "Turn Chirp on. Start with Order 8, Focus 340 Hz, Sub Anchor 95 Hz and Dispersion 25%. Follow the cyan peak against the input on the scrolling display. You’re spreading the arrival times of the snare’s harmonics before they reach the clipper.",
        "Increase Dispersion in small moves toward 60%. Stop at the first setting where SHAVE drops on the snare without extra limiting on the combined hit. Check both bars again with Chirp off.",
        "Compare the two passes at the same perceived volume using a trim after Peak Mantle. Leave Input fixed so the clipper sees the same drive.",
      ],
      listen:
        "The stick should still feel locked to the hats. If it turns into a soft double hit, lower Order to 4 or reduce Dispersion. If neither peak improves, leave Chirp off for this group.",
      controls: [
        "chirpOn",
        "chirpOrder",
        "chirpFocus",
        "dispersion",
        "subAnchor",
      ],
    },
    {
      title: "Pull a room sound out of the gaps in a break",
      preset: "Room Lift",
      setup:
        "Loop a break with a quiet room tail, a ghost snare and a full beat of silence. Put Peak Mantle on the break alone. Keep the main kick separate so its decay can’t drive the low band.",
      steps: [
        "Turn Chirp and Clipper off. Set Input to 0 dB, Mix to 100%, Multiband Tilt to 0 dB and Depth to 45%. Check Bands as the ghost note passes. The middle band covers 160 Hz to 2.6 kHz here.",
        "Set Low Up and High Up to −55 dB. Start Mid Up at −40 dB and raise it toward −26 dB. As more of the room falls below that threshold, the quiet part of each snare comes forward.",
        "Try Attack at 12 ms and Release at 70 ms with Time at 100%. Listen for the lift to let go as the next snare arrives. Use Delta briefly to hear how much of the first stick hit also changed.",
        "Turn Delta off. Automate Mix from 25% in the verse to 70% in the fill, then pull it back on beat one.",
      ],
      listen:
        "If the space after every snare fills with steady hiss, lower Mid Up by 4 dB and check the empty beat again. If the ghost gets lost at the drop, start the Mix rise one eighth earlier.",
      controls: ["midUpThresh", "highUpThresh", "ottRelease", "delta", "mix"],
    },
  ],
  layout: [
    "Peak Mantle follows the studio layout: top bar, stage, deck of five pages and the macro bar. The stage’s headline summarises the active chain (Chirp order and dispersion, OTT depth, Clipper mode and drive, and Limiter ceiling). On the left sits the Waveform Horizon scrolling over the past three seconds: raw input peak in faint ink, post-Chirp dispersed peak in ice cyan, final limited output in warm amber, and momentary ITU-R BS.1770-4 loudness in emerald, with draggable Clip Threshold and Limiter Ceiling handles right on the trace.",
    "On the right of the stage sits the 24-Band Bark Masking and BS.1770-4 Loudness panel: each bar displays available perceptual masking headroom per critical band from 50 Hz to 14 kHz (emerald when safely masked, amber and crimson tips where clipping residual rises toward audibility), above Short-Term LUFS, Integrated LUFS, PSR (peak over short-term loudness, both over the last 3 seconds), Chirp peak reduction Δ, and the Auto-Gain and Delta switches.",
    "Five live stations run beneath the stage: Chirp, Multiband, Clip, Limit and Output. Click any station to open its page in the deck. The source strip at top right holds M1 to M4, Env, Key, Bnd, Whl, Sld, AT and Matrix: modulator chips open their Motion pages, Env opens Output, and the others open the 32-slot matrix. The macro bar’s right readout shows live LUFS, active latency and Key glide time and opens Output. Peak Mantle opens at 1280 × 800 (or scaled to fit smaller screens), with a 70%–200% size menu remembered per session.",
  ],
  pages: [
    {
      title: "Chirp",
      body: [
        "Chirp changes how the frequencies in a sound line up in time. Order selects 4, 8, 12 or 16 allpass sections. Each delays some frequencies more than others while preserving their individual levels. This can change the height and shape of a transient before it reaches the compressor and clipper.",
        "Drag the Focus handle on the Group Delay graph sideways for FOCUS (80 Hz to 6 kHz) and up and down for DISPERSION (0% to 100%). Drag the vertical Sub Anchor line sideways to move the strongest delays away from the bass. At 100 Hz, the lowest section is centred at 145 Hz or higher. Some phase shift still reaches below that point.",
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
        `LINK blends stereo gain-reduction linking continuously from 0% (independent dual-mono limiting) to 100% (locked stereo image). LATENCY switches the entire plugin cleanly between Precision (256 smp) and Direct (0 smp), and OVERSAMPLE selects 1×, 4× or 8× HIIR processing inside Stage 3 without altering the 256-sample precision latency budget. Presets, Undo and A/B leave both alone, so a track you play through live stays Direct while you browse. ${ON_RENDER}`,
      ],
      sections: ["Limit"],
    },
    {
      title: "Output",
      body: [
        "Output gathers INPUT and OUTPUT gain staging, dry/wet parallel MIX with session-level Lock Mix, LUFS-matched Auto-Gain, sample-aligned Delta audition, the envelope follower, Peer Bus publishing and MIDI Key GLIDE.",
        "Turn on Auto-Gain to match momentary BS.1770-4 output loudness back to the post-Input reference so louder processing never tricks your ears during A/B comparisons. Turn on Delta to hear only the difference between Peak Mantle’s processed signal and its latency-matched input — ideal for judging exactly what Chirp, OTT and Bark clipping are touching.",
        "Lock Mix preserves your dry/wet parallel blend whenever you load or browse presets. Follower Source switches the Env modulator between Input and the external Sidechain bus, and Peer Bus publishes Peak Mantle’s live envelope and band energy to slots Peer 1–4 for cross-track coordination with compatible Human Being Audio plugins.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Four Motion modulators, Mod 1 to Mod 4, each provide Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift and ADSR shapes with Sync, Retrig, Envelope, Free and Free R modes, plus Follow and Ratio linking and Straight/Dotted/Triplet feel with Swing. Host automation reaches Mod 1–4 Speed and global Motion depth directly.",
        "The modulation matrix holds thirty-two routes with a custom response curve and optional via scaling source on every slot. Sources are Mod 1 to Mod 4, Env, Key (glided by Glide), Bend, Wheel (CC1), Slide (CC74), Pressure and the eight macros. Continuous controls across Chirp, Multiband, Clip, Limit, Output and Motion are destinations.",
        "Every one of Peak Mantle’s 34 factory presets ships with eight bespoke, loudness-compensated macros mapped to host parameters 1 to 8 while leaving at least four free matrix slots for your own performance routes.",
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
      "Precision splits the bands with 257-tap FIR crossovers and catches peaks between samples; Direct uses LR4 crossovers and an instant-attack limiter. Presets, Undo and A/B leave it alone.",
    oversample: "Presets, Undo and A/B leave it alone.",
    autoGain: "Loudness is measured to ITU-R BS.1770-4.",
    mixLock: "It is a session setting, left alone by Undo and A/B.",
    delta: "It is left alone by Undo and A/B.",
    peerBus: "Off, or Peer 1 to Peer 4.",
  },
};

export default manual;
