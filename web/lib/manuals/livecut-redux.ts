// Livecut Redux's manual: its pages and every parameter, as products/livecut-redux's code makes them
// (core/include/lc/params.h and modulation.h, src/engine, src/OutputMixer.h, ui/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Livecut Redux is a live beat slicer built for fast idea generation and resampling. Instead of chopping audio into equal slices, it re-edits whatever plays through it the way a jungle or drum & bass producer re-edits a break: it builds phrases of a few bars out of blocks of cuts, and each block repeats, stutters, rolls, granulates or tape-brakes according to the mode you pick. It is a ground-up port of Remy Muller’s Livecut, expanding Nick Collins’ BBCut algorithms.",
    "It follows your host. Phrases start on bar lines and stay locked through loops, scrubbing and tempo changes, and each phrase is drawn from the Seed and its bar, so a loop cuts the same way every time through. Every completed bar is captured into a 16-bar rolling strip you can click to audition when stopped, pin into protected slots, and drag straight onto a DAW track as a tempo-tagged WAV.",
  ],
  quickStart: [
    "Insert Livecut Redux on a track or bus with a drum break and press play in your host. It cuts while the host plays; stopped, the input passes through dry and you can click any captured bar to audition it.",
    "Switch between all eight modes in one click along the top of the stage (CutProc11, WarpCut, SQPusher, Bounce, Rush, Loops, Grain and Tape) — mode and seed switches crossfade cleanly on the next beat.",
    "Tap SEED on the stage (or use the ‹ and › seed history arrows) to try new rhythmic variations, tap Mutate in the top bar for level-checked patch variations, and tap or hold HOLD to lock the current bar or phrase.",
    "Adjust DE-CLICK on the stage (or open Slice → Envelope) to eliminate zero-crossing clicks on rapid repeats, shape slice attack and release, or add Repeat Decay so rolls naturally tail off.",
    "Hover the Recent Bars strip to pause incoming tiles, click any bar to audition it, click a tile’s corner dot to pin up to four keepers, or drag any tile, horizontal multi-bar selection, or Quick Export pad (1B, 2B, 4B, PHR) straight into your DAW as a WAV.",
    "Open the library from the preset name to explore the 32 factory presets and move their eight macros.",
  ],
  examples: [
    {
      title: "Catch just the last snare before the drop",
      preset: "Rush Drop",
      setup:
        "Insert Livecut Redux on a four-bar break at 172 BPM. Pick a loop with a clean snare on beat four. Keep the main kick on a separate track so the first beat after the roll stays intact.",
      steps: [
        "Set Play to Held on the stage. On Cut’s Phrase tab choose Bar under Lets go, with Latch and Straight off. Leave Mix at 100%.",
        "On the Mode tab, shorten Roll from three beats to one. Start with Curve at 0% and Rise at 0 ct. Rush will repeat the start of beat four in even sixteenths.",
        "In Live, automate Cut on at beat three of bar four and off halfway through beat four. Engaging early gives Rush the full snare attack. Bar keeps it rolling through the release.",
        "Listen once, then set Curve to +55% and Rise to +300 ct. The hits accelerate and the final repeat lands a minor third above the first.",
      ],
      listen:
        "Solo the break across the loop point. If the final repeats blur into a pitched buzz, ease Curve back to +20% and keep the same rise.",
      controls: ["play", "held", "quantize", "rollCurve", "rollPitch"],
    },
    {
      title: "Draw a C minor pad out of a break",
      preset: "Spectral Smear Pad",
      setup:
        "Duplicate a two-bar drum loop with a strong snare and put Livecut Redux on the copy. Keep the original dry. Leave the last beat of the copy empty so you can judge the tail.",
      steps: [
        "Start with the copy soloed. Set Output’s Sub Anchor to Off and the stage Mix to 100%. This removes the dry path below 100 Hz while you shape the ringing part.",
        "On Resonance, set the Resonator tab’s Mix to 100%. Keep Root at 130.8 Hz. On Voices lower Voice 2 from +5 to +3 st. The four notes now spell C, E flat, G and C.",
        "Set the Spectral tab’s Mix to 0% to hear the separate strikes. Bring it up to 75% with Smear at 350 ms and Freeze off. The snare now feeds a sustained chord.",
        "Pull the copy’s fader down, bring the dry loop back and raise the copy until the chord is audible between snares.",
      ],
      listen:
        "Listen through the empty beat on the copy while the transport runs. If the harmony obscures the next bass change, shorten Smear to 150 ms and Resonator Decay to 450 ms.",
      controls: [
        "subAnchor",
        "resonatorMix",
        "interval2",
        "spectralMix",
        "smear",
      ],
    },
  ],
  layout: [
    "The window follows the studio layout: the top bar (preset library, Mutate with adjustable amount, A/B, Undo/Redo, level meter and editor scale), the stage, the deck of pages and the macro bar.",
    "Across the top of the stage sit the one-click eight-mode strip and the modulation source strip (Mod 1, Mod 2, Phrase, Random, Wheel, AT, Slide and Matrix). Beneath them is the live performance strip: seed back/reseed/forward, Grid, Bars, De-click, Hold (tap to latch, press-and-hold for momentary hold), Mix and Play (Always or Held).",
    "In the centre of the stage, the live Cuts and Input lanes draw each block as a band and each cut as a card holding the waveform slice it replays, with repeats in Livecut’s light threaded to their source below and the rest of the phrase drawn fainter as an exact forecast. Beneath the lanes sits the Rolling Bar Capture strip (up to 16 recent bars plus 4 pinned clips) beside the Quick Export corner (1B, 2B, 4B, PHR). Along the stage’s foot are six stations — Cut, Slice, Impact, Glitch, Resonance and Output — with clickable power dots on Impact, Glitch and Resonance for instant one-click bypass.",
    "With Play set to Held, press and hold the phrase lane (or hold any MIDI note, or automate Cut) to cut on demand; release lets go on the next beat or bar. Livecut Redux opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size menu scales from 70 % to 200 %.",
  ],
  pages: [
    {
      title: "Cut",
      body: [
        "The Cut station holds two tabs: Mode (which automatically displays the active mode’s controls with no extra confirmation click) and Phrase. Switching modes on the stage switches the Mode tab immediately and crossfades on the next beat.",
        "CutProc11 (from BBCut) plays odd-length cuts and repeats them, with a stutter roll near the end of each phrase. WarpCut (BBCut) plays plain slices or rolls that run even, speed up or slow down by Accel and Ritard. SQPusher (BBCut) plays quavers and semiquavers scaled by Activity with a fill on the last bar. Bounce plays straight hits, triplet bounces, a climbing ratchet and the odd halftime bar. Rush plays the track straight and rolls its last beats into every bar line. Loops plays a pass, then folds it into its half, quarter and eighth. Grain plays each cut as a cloud of short grains around the read head. Tape varispeeds each cut across a Cycle, or brakes the track to a halt on the grid and spins it back up (Stops).",
        "The Phrase tab controls bar length (drag Shortest and Longest across the three-phrase forecast), Grid (6 to 32 units a bar), Play (Always or Held, with Beat/Bar release quantization and Latch), Seed, Swing, Straight (even divisions with no triplets) and Hold the loop (which locks on the next bar line even before a multi-bar phrase finishes).",
      ],
      sections: ["Cut"],
    },
    {
      title: "Slice",
      body: [
        "The Slice station has two tabs: Envelope and Scatter. Envelope shapes each cut’s amplitude directly from the same curve the engine runs: De-click sets the overlap crossfade and micro-fade floor (default 3.0 ms) that removes clicks on repeats without a zero-sample notch; Attack and Release shape each slice’s onset and fade-out along a Smooth (raised cosine), Tight (exponential) or Linear curve; Repeat Decay steps down successive repeats in a block so stutters and rolls breathe naturally; Gate and Fill Gate set the sounding share of regular and fill slices; Accent lifts downbeats and softens ghost notes. Drag Attack, Release and Gate right on the envelope graph.",
        "Scatter draws each cut’s gain, pan and pitch between two bounds (a block’s first cut keeps its pitch). Drag the low and high corners of the pan-by-pitch box while watching this phrase’s cuts appear inside it.",
      ],
      sections: ["Slice"],
    },
    {
      title: "Impact",
      body: [
        "Every cut triggers a modulation envelope (Mod Attack up, Mod Decay down to −60 dB) that drives Filter, Drive and Shift. Impact’s three tabs are Filter (Low-pass, Band-pass, High-pass, Suction’s squeezed band, or Sweep’s tuned rolling tail; drag Cutoff and Resonance on the curve), Drive (six anti-aliased shapes: Drive, Wavefold, Digital Wrap, Rectifier, Soft Bounce and Asym 4:1), and Transient (attack and sustain shaping per cut, alongside the interactive Mod Envelope graph). Each tab has its own On switch, Mix and per-block Chance, and Impact’s stage power dot toggles the active effects together.",
      ],
      sections: ["Impact"],
    },
    {
      title: "Glitch",
      body: [
        "Glitch has two tabs: Crusher & Comb and Shift. Crusher lowers bit depth and sample-and-hold rate across each block between Low and High bounds; Comb sweeps a Feedforward or Feedback delay between its bounds. Shift applies ring modulation or frequency shifting to the cuts, struck by the cut modulation envelope (Shift Env) and stepped across repeats (Shift Repeat), with its own Chance and Mix.",
      ],
      sections: ["Glitch"],
    },
    {
      title: "Resonance",
      body: [
        "Resonance has three tabs: Resonator, Voices and Spectral. The Resonator is four tuned voices the cuts strike — a chord over Root ringing for Decay, with Excite and Ring Mix, plus ORDER placing it before or after Impact and Shift. On the Voices tab, drag each voice horizontally for its semitone interval and vertically for its level.",
        "The Spectral tab freezes the spectrum (Freeze) or blurs it over time (Smear). Enabling the spectral engine adds FFT latency, reported to your host.",
      ],
      sections: ["Resonance"],
    },
    {
      title: "Output",
      body: [
        "Mix blends the cuts with the dry input, and Output trims the level. The zero-latency safety Limiter leaves the signal untouched below −1.1 dBFS and keeps peaks under 0 dBFS. Sub Anchor keeps the dry low end below its frequency mono and steady under the cuts (Off below 40 Hz). The display shows the transfer curve with a draggable Output handle beside live input, output, limiting and latency readouts.",
        "MODE chooses Live (zero look-ahead) or Studio (500 ms look-ahead, reported as latency), which enables Attack Align (snapping cuts onto input transients above Threshold) and Reverse.",
      ],
      sections: ["Output"],
    },
    {
      title: "Modulators and the matrix",
      body: [
        "Mod 1 and Mod 2 are Motion modulators synced to the host’s bars, with ninety factory shapes and custom drawable curves. Retrig restarts at every phrase, Envelope plays once per phrase, and Free R runs in Hz from each phrase’s start.",
        "The sixteen-route matrix connects Mod 1, Mod 2, Phrase (progress through the current phrase), Random (drawn deterministically per phrase from Seed and bar), mod wheel, pressure, slide (CC74) and the eight macros. Every route has a drawable response curve. A block reads its routes once at its start, keeping the stage forecast exact.",
      ],
      sections: ["Mod 1", "Mod 2"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, so a controller’s first bank holds them.",
    procedure:
      "CutProc11, WarpCut and SQPusher come from BBCut; Bounce, Rush, Loops, Grain and Tape are peer modes.",
    declick:
      "Overlap crossfade and micro-fade floor removing slice boundary clicks.",
    sliceCurve:
      "Smooth (raised cosine), Tight (exponential) or Linear ramps for Attack and Release.",
    repeatDecay:
      "Steps down successive repeats in a block, up to −6 dB per repeat at 100 %.",
    phraseMax: "Each phrase draws its length between the two.",
    swing: "Read at each phrase’s start.",
    accent: "Read at the start of each block.",
    pitchMin: "A block’s first cut keeps its pitch.",
    filterCutoff: "Shown with its note.",
    "mod{n}Speed": "The one modulator setting a host can automate.",
    mode: "Studio’s delay is reported to the host as latency.",
    filterType: "Sweep is a high-pass at 30 Hz into a low-pass.",
    "mod{n}Shape":
      "Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom (the drawn curve), Drift (a new random level each cycle, eased from one to the next) or ADSR.",
    "mod{n}Mode":
      "Sync, Retrig, Envelope and Free, in that order; Free R runs in Hz from each phrase’s start.",
  },
  // products/livecut-redux/README.md's Credits and License.
  credits: [
    [
      "Remy Muller (mdsp @ Smartelectronix) wrote the original Livecut (2003–2004), released under the GPL v2 or later.",
    ],
    ["Nick Collins designed the BBCut algorithms Livecut implements."],
    ["Livecut-GUI 0.1, a JUCE 6 fork, exposed every parameter in a GUI."],
    [
      "Sean Dearnaley wrote Livecut Redux, a ground-up rewrite, published by Human Being Audio.",
    ],
    [
      "The editor is set in ",
      { href: "https://rsms.me/inter/", text: "Inter" },
      ".",
    ],
    [
      "Livecut Redux builds on ",
      { href: "https://github.com/juce-framework/JUCE", text: "JUCE" },
      ", which is dual-licensed under the AGPLv3 and a commercial JUCE licence; Livecut Redux uses it under the AGPLv3, so a closed-source build would need a commercial JUCE licence. The VST3 SDK is MIT-licensed.",
    ],
  ],
};

export default manual;
