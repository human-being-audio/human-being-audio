// Product videos and screenshot galleries, keyed by catalog slug. Files live in
// web/public/media/<slug>/; tests/media.test.ts checks every path, size and budget.
// Full views are 2560 px wide; `detail: true` marks a 1:1 Retina crop of part of the interface.
import type { ProductSlug } from "./catalog.ts";

export interface VideoSource {
  src: string;
  type: string;
}

export interface ProductVideoMedia {
  title: string;
  badge: string;
  seconds: number;
  width: number;
  height: number;
  poster: string;
  sources: readonly VideoSource[];
  caption: string;
}

export interface GalleryItem {
  src: string;
  width: number;
  height: number;
  label: string;
  alt: string;
  detail?: boolean;
}

export interface ProductMediaEntry {
  video?: ProductVideoMedia;
  gallery?: readonly GalleryItem[];
}

export const PRODUCT_MEDIA: Partial<Record<ProductSlug, ProductMediaEntry>> = {
  remanence: {
    video: {
      title: "Remanence in Ableton Live 12",
      badge: "Watch it echo",
      seconds: 38,
      width: 1920,
      height: 1080,
      poster: "/media/remanence/remanence-demo-poster.webp",
      sources: [
        {
          src: "/media/remanence/remanence-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/remanence/remanence-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: dry chord stabs, hits and a mono lead play through Remanence while arrangement automation moves one or two of its controls per take. Kingston Space Dub's Feedback pushed from 72 % to 110 % on the Dub Loop page, Halftime Sub Step's Division stepping from 1/4. to 1/8. on Heads, and Worn 3.75 Memory's Drive and Wow raised on the Tape page.",
    },
    gallery: [
      {
        src: "/media/remanence/gallery/01-live-session-dub.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Dub",
        alt: "Remanence in Ableton Live 12 on the Stabs track: a clip of chord stabs with the automation lanes for Feedback and Dub Cutoff, and the editor on Kingston Space Dub with Feedback at 110 %",
      },
      {
        src: "/media/remanence/gallery/02-kingston-space-dub-dub-loop.webp",
        width: 2560,
        height: 1596,
        label: "Kingston Space Dub",
        alt: "Kingston Space Dub on the Dub Loop page: the four-head transport and B–H loop on the stage, over the dub loop filter's response with its tank bar, Feedback at 110 % and Dub Cutoff at 1.17 kHz",
      },
      {
        src: "/media/remanence/gallery/03-halftime-sub-step-heads.webp",
        width: 2560,
        height: 1596,
        label: "Halftime Sub Step",
        alt: "Halftime Sub Step on the Heads page with Division at 1/8.: the four playback heads' times and levels on a log time axis, beside Head 1 to Head 4 at 92, 62, 45 and 32 %",
      },
      {
        src: "/media/remanence/gallery/04-dub-loop-filter-tank.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Dub loop filter",
        alt: "The Dub Loop page up close: the dub loop filter's response with the tank bar across it, beside Feedback at 110 %, Dub Cutoff at 984 Hz, Loop HPF, Cross-Feed and Resonance",
      },
      {
        src: "/media/remanence/gallery/05-worn-375-memory-tape.webp",
        width: 2560,
        height: 1596,
        label: "Worn 3.75 Memory",
        alt: "Worn 3.75 Memory on the Tape page with Tape Bus on: the B–H hysteresis loop beside Drive at 75 %, Wow at 85 % and the Bias, Head Bump, Gap Loss and Flutter values",
      },
      {
        src: "/media/remanence/gallery/06-bh-hysteresis-loop.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "B–H hysteresis loop",
        alt: "The Tape page up close: the B–H hysteresis loop at Drive 75 %, beside the Bias, Head Bump, Gap Loss, Wow and Flutter values",
      },
      {
        src: "/media/remanence/gallery/07-playback-heads.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Playback heads",
        alt: "The Heads page up close: the four playback heads' times and levels synced to 1/8., beside Head 1 to Head 4 at 92, 62, 45 and 32 % and the dimmed Tap Time",
      },
      {
        src: "/media/remanence/gallery/08-live-session-tape.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Tape",
        alt: "Remanence in Ableton Live 12 on the Lead track: a clip of a mono lead with the automation lanes for Tape Drive and Wow, and the editor on Worn 3.75 Memory with Drive at 75 %",
      },
    ],
  },
  "livecut-redux": {
    video: {
      title: "Livecut Redux in Ableton Live 12",
      badge: "Watch it cut",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/livecut-redux/livecut-redux-demo-poster.webp",
      // WebM first: Chromium builds without H.264 take it, Safari and the rest fall through to MP4.
      sources: [
        {
          src: "/media/livecut-redux/livecut-redux-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/livecut-redux/livecut-redux-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: a jungle break from the studio’s own synthesized drum kit plays through three factory presets. Break 172 Chopper shows the Cut page, with the cuts as they play and the next phrases as CutProc11 will cut them, while Live automates the Chop and Repeat macros. WarpCut Drill shows the Shape page, with Slices and Warp automated. Rush Drop shows the Matrix page, with Push and Grit automated.",
    },
    gallery: [
      {
        src: "/media/livecut-redux/gallery/01-live-session-amen.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Break 172 Chopper",
        alt: "Livecut Redux in Ableton Live 12 cutting a break clip with the Break 172 Chopper preset on its Cut page, the Macro 1 and Macro 2 automation lanes drawn across the clip behind it",
      },
      {
        src: "/media/livecut-redux/gallery/02-amen-chopper-cut.webp",
        width: 2560,
        height: 1596,
        label: "Cut · CutProc11",
        alt: "Break 172 Chopper on the Cut page: the stage draws the cuts as they play, with repeats and an upcoming stutter, over the input they read, and CutProc11 draws the next phrases below it, with Chop at 65 and Repeat at 19 in the macro bar",
      },
      {
        src: "/media/livecut-redux/gallery/03-warpcut-drill-shape.webp",
        width: 2560,
        height: 1596,
        label: "Shape · WarpCut",
        alt: "WarpCut Drill on the Shape page: the stage shows slices, a roll and a ritard, and the Shape plot places each cut’s pitch and pan between Pitch −700 to +1200 ct and Pan −65 to +65 %, with Slices at 63 and Warp at 32",
      },
      {
        src: "/media/livecut-redux/gallery/04-rush-drop-matrix.webp",
        width: 2560,
        height: 1596,
        label: "Matrix · Rush",
        alt: "Rush Drop, a Perform preset, on the Motion Matrix page: the stage shows the track and then a twelve-step roll rising in semitones, and sixteen route slots list eleven routes from Macros 1 to 8, with Push at 61 and Grit at 29",
      },
      {
        src: "/media/livecut-redux/gallery/05-next-phrases-forecast.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Next phrases, 1:1",
        alt: "The Cut page’s forecast at 1:1: two rows of upcoming bars drawn as CutProc11 will cut them, with repeats, cuts and stutters, beside Stutter 85 %, Stutter Area 50 %, Fewest Repeats 0, Most Repeats 2 and Gate 100 %",
      },
      {
        src: "/media/livecut-redux/gallery/06-shape-pitch-and-pan.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Pitch and pan, 1:1",
        alt: "The Shape page at 1:1: a plot of each WarpCut cut’s pitch against pan inside its low and high bounds, beside Pan Left −65 %, Pan Right +65 %, Pitch Low −700 ct, Pitch High +1200 ct, Gain and Fade",
      },
      {
        src: "/media/livecut-redux/gallery/07-matrix-routes.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Matrix routes, 1:1",
        alt: "The Matrix page at 1:1: routes from Macro 1 to Curve and Rise, Macro 2 to Roll, Macro 3 to Curve and Rise, Macro 4 to Drive Mix, Macro 5 to Shift Mix, Macro 6 to Swing, Macro 7 to Drive Mix and Drive and Macro 8 to Mix, each with its amount",
      },
      {
        src: "/media/livecut-redux/gallery/08-live-session-warpcut.webp",
        width: 2560,
        height: 1440,
        label: "In Live · WarpCut",
        alt: "Livecut Redux in Ableton Live 12 cutting a break clip with WarpCut Drill on its Shape page, the Macro 2 and Macro 4 automation lanes drawn across the clip behind it",
      },
    ],
  },
  diptych: {
    video: {
      title: "Diptych in Ableton Live 12",
      badge: "Watch it filter",
      seconds: 36,
      width: 1920,
      height: 1080,
      poster: "/media/diptych/diptych-demo-poster.webp",
      sources: [
        {
          src: "/media/diptych/diptych-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/diptych/diptych-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: dry stems through three factory presets, one per circuit, with two macros automated on each. Hot Ladder runs a held reese through a driven Ladder 24 into a Ladder 6 (Serial) with Close and Reso automated, Twin Choir gives each side of saw fifths its own Vowel filter (Left/Right) with Vowel and Chew automated, and Halo Sides puts an LP 12 on the mid of held chords and a Comb− on the side (Mid/Side) with Halo and Sweep automated.",
    },
    gallery: [
      {
        src: "/media/diptych/gallery/01-live-session-ladder.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Hot Ladder",
        alt: "Diptych in Ableton Live 12 on the reese track: the held reese clip with the automation lanes for the Close and Reso macros, and the Hot Ladder editor open on its Motion Mod 1 page",
      },
      {
        src: "/media/diptych/gallery/02-hot-ladder-serial.webp",
        width: 2560,
        height: 1596,
        label: "Serial · Hot Ladder",
        alt: "Hot Ladder on the Serial circuit, a Ladder 24 into a Ladder 6, with each filter's response and what the circuit does drawn over the input spectrum, above the Motion Mod 1 page: a one-bar sine in Sync mode, and the Close and Reso macros raised",
      },
      {
        src: "/media/diptych/gallery/03-twin-choir-left-right.webp",
        width: 2560,
        height: 1596,
        label: "Left/Right · Twin Choir",
        alt: "Twin Choir on the Left/Right circuit, a Vowel filter on each side, with the Circuit page open: the left and right responses in to out, beside Balance, Mix, Cutoff 1 at 300 Hz, Cutoff 2 at 1.40 kHz, both resonances and Motion, and the Vowel and Chew macros raised",
      },
      {
        src: "/media/diptych/gallery/04-halo-sides-mid-side.webp",
        width: 2560,
        height: 1596,
        label: "Mid/Side · Halo Sides",
        alt: "Halo Sides on the Mid/Side circuit, an LP 12 on the mid and a Comb− on the side, its comb's teeth drawn across the response, with the Motion Matrix page listing route slots 1 to 16 of 32, and the Halo and Sweep macros raised",
      },
      {
        src: "/media/diptych/gallery/05-mod1-sine.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Mod 1 · one-bar sine",
        alt: "Hot Ladder up close: the Mod 1 sine with its playhead, beside Length 1 bar, Speed ×1, Straight feel, Phase 0°, Swing 50 % and Depth 100 %, under the Ladder 24 into Ladder 6 circuit and the right half of the response",
      },
      {
        src: "/media/diptych/gallery/06-left-right-circuit.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Left/Right · two vowels",
        alt: "Twin Choir up close: the two Vowel responses and their handles on the response graph, beside the Circuit panel with Vowel on the left channel and Vowel on the right and Left/Right selected",
      },
      {
        src: "/media/diptych/gallery/07-matrix-routes.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Matrix routes",
        alt: "Halo Sides up close: matrix slots 1 to 16, among them Macro 2 to Filter 2 Resonance at +70 %, Macro 2 to Balance at +45 % and Macro 5 to Motion at +100 %, each with its amount and response curve, above the macro bar with Sweep raised",
      },
      {
        src: "/media/diptych/gallery/08-live-session-halo.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Halo Sides",
        alt: "Diptych in Ableton Live 12 on the chords track: the held chords clip with the automation lanes for the Halo and Sweep macros, and the Halo Sides editor open on its Motion Matrix page",
      },
    ],
  },
  aperture: {
    video: {
      title: "Aperture in Ableton Live 12",
      badge: "Watch it breathe",
      seconds: 36,
      width: 1920,
      height: 1080,
      poster: "/media/aperture/aperture-demo-poster.webp",
      sources: [
        {
          src: "/media/aperture/aperture-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/aperture/aperture-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: each take plays a dry stem through Aperture while arrangement automation moves its controls. Half-Bar Inhale moves Shape from Decay through Plate to Suction on dry snare and rim hits on the Envelope page, Breathing Vault turns a mono lead into a stereo Cathedral hall on the Space page with the Tail and Darken macros automated, and Nonlinear Cathedral raises an octave shimmer and freezes its tail under chord stabs on the Shimmer page.",
    },
    gallery: [
      {
        src: "/media/aperture/gallery/01-live-session-inhale.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Half-Bar Inhale",
        alt: "Aperture in Ableton Live 12 on the hits track: the snare and rim clip with the Shape automation lane rising, and the Half-Bar Inhale editor on its Envelope page passing through Plate",
      },
      {
        src: "/media/aperture/gallery/02-half-bar-inhale-envelope.webp",
        width: 2560,
        height: 1596,
        label: "Envelope · Half-Bar Inhale",
        alt: "Half-Bar Inhale on the Envelope page at Suction: the space envelope swells through a half-note window and cuts off, the velvet noise contour rises with it, and Sync window to tempo is on with the window at 1/2",
      },
      {
        src: "/media/aperture/gallery/03-breathing-vault-decay-eq.webp",
        width: 2560,
        height: 1596,
        label: "Decay EQ · Breathing Vault",
        alt: "Breathing Vault on the Space page's Decay EQ view: the eight-line Cathedral network with Decay set to 4.60 s, the Darken and Tail macros raised, and the decay curve falling from the lows to the highs",
      },
      {
        src: "/media/aperture/gallery/04-nonlinear-cathedral-shimmer.webp",
        width: 2560,
        height: 1596,
        label: "Shimmer · Nonlinear Cathedral",
        alt: "Nonlinear Cathedral on the Shimmer page with Freeze on: a +12 st shimmer at 100 %, the nonlinear transfer curve above its passive energy tank, and the stage reading Cathedral Frozen",
      },
      {
        src: "/media/aperture/gallery/05-space-envelope-suction.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Suction · Half-Bar Inhale",
        alt: "Detail of the space envelope at Suction: the velvet noise swells to the half-note grid line and cuts off, with the stage reading 1/2 Suction",
      },
      {
        src: "/media/aperture/gallery/06-decay-eq-curve.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "RT60 curve · Breathing Vault",
        alt: "Detail of the multiband RT60 curve: longer than the plot's 24 s top line below 200 Hz, falling to about 7 s above 2 kHz, beside the Size, Decay and Decay Tilt controls, with the Tail macro at 83",
      },
      {
        src: "/media/aperture/gallery/07-shimmer-frozen.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Freeze · Nonlinear Cathedral",
        alt: "Detail of Nonlinear Cathedral frozen: the network's tail drawn as a flat frozen cloud, the Freeze switch on, and the stage reading Cathedral Frozen and Shimmer +12 st 100 %",
      },
      {
        src: "/media/aperture/gallery/08-live-session-halo.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Nonlinear Cathedral",
        alt: "Aperture in Ableton Live 12 on the stabs track: the Shimmer lane risen to its top and the Freeze lane stepping on at the playhead, with the Nonlinear Cathedral editor on its Shimmer page at +12 st 100 %",
      },
    ],
  },
  crestline: {
    video: {
      title: "Crestline in Ableton Live 12",
      badge: "Watch it level",
      seconds: 36,
      width: 1920,
      height: 1080,
      poster: "/media/crestline/crestline-demo-poster.webp",
      sources: [
        {
          src: "/media/crestline/crestline-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/crestline/crestline-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: each take plays a dry stem or mix through Crestline while arrangement automation moves two of its controls. Streaming Glue drives a premaster mix into its ceiling on the Clip page's Bark view with Input automated and Auto-Gain switched on at bar 9, Neuro Snap compresses a break on the Multiband page with OTT Depth and the Drive macro automated, and Dispersive Weight runs a reese through a 16-order chirp on the Chirp page with Dispersion and the Drive macro automated.",
    },
    gallery: [
      {
        src: "/media/crestline/gallery/01-live-session-master.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Streaming Glue",
        alt: "Crestline in Ableton Live 12 on the Mix track: the premaster mix clip with the Input lane's ramp risen to its +7 dB plateau and the Auto-Gain lane stepping on at bar 9 just ahead of the playhead, and the Streaming Glue editor on the Clip page's Bark 24 view reading −11.1 LUFS short-term",
      },
      {
        src: "/media/crestline/gallery/02-dispersive-weight-chirp.webp",
        width: 2560,
        height: 1596,
        label: "Chirp · Dispersive Weight",
        alt: "Dispersive Weight on the Chirp page: a 16-order downward chirp at Dispersion 88 %, its group-delay curve peaking near 100 Hz at about 37 ms on a 44 ms scale, beneath the header |H(f)| = 0.00 dB flat, beside Spread, Focus and Sub Anchor, with the reese drawn on the Waveform Horizon",
      },
      {
        src: "/media/crestline/gallery/03-neuro-snap-multiband.webp",
        width: 2560,
        height: 1596,
        label: "Multiband · Neuro Snap",
        alt: "Neuro Snap on the Multiband page in Precision (256 smp): the 257-tap FIR crossover plot with its splits at 160 Hz and 2.60 kHz, OTT Depth 100 %, Down Ratio 4.00×, Attack 14 ms and Release 85 ms, the Multiband station's three bars showing each band's gain, and the break's hits on the Waveform Horizon",
      },
      {
        src: "/media/crestline/gallery/04-bark-masking-auto-gain.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Bark 24 · Auto-Gain on",
        alt: "Detail of the Clip page's Bark 24 view with Auto-Gain on: 24 masking bars from 50 Hz to 15 kHz, green where masked and amber to red in the top three bands, Tonality 23 %, beside Drive, Threshold, Knee, Masking, Clip Mix and Clip Tone, with the stage reading −19.1 LUFS short-term",
      },
      {
        src: "/media/crestline/gallery/05-streaming-glue-limit.webp",
        width: 2560,
        height: 1596,
        label: "Limit · Streaming Glue",
        alt: "Streaming Glue on the Limit page: the Adaptive 4× limiter's transfer curve bending flat at its ceiling, set to −1.0 dB, in the Precision (256 smp) latency mode, beside Release 90 ms, Stereo Link 100 % and Input +7.0 dB, with the output trace's peaks meeting the ceiling line on the Waveform Horizon",
      },
      {
        src: "/media/crestline/gallery/06-output-levels.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Output · Auto-Gain on",
        alt: "Detail of the Output page with Auto-Gain on: sample-peak bars for the input and output, the shave and limiter reductions, momentary −17.7, short-term −18.9 and integrated −14.5 LUFS, and the readout Auto-Gain −7.8 dB · Latency 256 samples (5.33 ms at 48.0 kHz), beside Mix, Input, Output and Ceiling",
      },
      {
        src: "/media/crestline/gallery/07-motion-matrix.webp",
        width: 2560,
        height: 1596,
        label: "Matrix · Streaming Glue",
        alt: "Streaming Glue's modulation matrix, routes 1 to 16 of 32: Macro 1 (Warmth) to Tilt, High Gain and Output, Macro 2 (Squeeze) to Depth, Mid Down and High Down, Macro 3 (Drive) to Drive +82 %, Clip Tone +70 % and Output −38 %, Macros 4 and 5 to the band gains and Output, and Macro 6 (Disperse) to Dispersion +92 %, each with its amount and response curve",
      },
      {
        src: "/media/crestline/gallery/08-preset-library.webp",
        width: 2560,
        height: 1596,
        label: "Library",
        alt: "The preset library open over the stage with Streaming Glue selected: the All tab (34 presets) showing 005 to 028, the Init, Bass / OTT, Creative, Drum Bus, Master and Vocal categories, a measured fingerprint beside each preset, and Import, Export, Rename, Move to Trash and Show Folder",
      },
    ],
  },
  "tract-form": {
    video: {
      title: "Tract Form in Ableton Live 12",
      badge: "Watch it roll",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/tract-form/tract-form-demo-poster.webp",
      sources: [
        {
          src: "/media/tract-form/tract-form-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/tract-form/tract-form-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: a 16-bar bass line in F plays alone, with no drums, while Live automates two macros on each preset. Dark Techstep Roller shows the Voices page, with the Open and Roll macros. Throat Wobble shows Motion’s Mod 2, a sine at 1/8, with the Vowel and Gargle macros. Vowel Slap shows the Matrix, with the Vowel and Slap macros.",
    },
    gallery: [
      {
        src: "/media/tract-form/gallery/01-live-session-roller.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Roller",
        alt: "Tract Form in Ableton Live 12 on the Dark Techstep Roller track: a 16-bar bass line in the MIDI clip, with the automation lanes for its Open and Roll macros drawn across it",
      },
      {
        src: "/media/tract-form/gallery/02-voices-dark-techstep-roller.webp",
        width: 2560,
        height: 1596,
        label: "Voices · Dark Techstep Roller",
        alt: "Dark Techstep Roller on the Voices page: the stage waveform above, and the Saw reese panel with two shaped saw curves, coupling, spread, detune, phase modulation and ratio, with the Open and Roll macros in the macro bar",
      },
      {
        src: "/media/tract-form/gallery/03-motion-throat-wobble.webp",
        width: 2560,
        height: 1596,
        label: "Motion · Throat Wobble",
        alt: "Throat Wobble on the Motion Mod 2 page: a sine at 1/8 in Sync mode with +90 % depth, its speed, feel, phase and swing, under the stage waveform",
      },
      {
        src: "/media/tract-form/gallery/04-matrix-vowel-slap.webp",
        width: 2560,
        height: 1596,
        label: "Matrix · Vowel Slap",
        alt: "Vowel Slap on the Motion Matrix page, which lists thirty-two routes with sixteen shown, under the stage waveform and above the macro bar with the Vowel and Slap macros",
      },
      {
        src: "/media/tract-form/gallery/05-voices-saws.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Two shaped saws",
        alt: "The Saw reese panel up close for Dark Techstep Roller: two shaped saw curves with A and B shape at 52 %, phase 0° and 180°, detune +18 and −18 ct, and both ratios at ×1.000",
      },
      {
        src: "/media/tract-form/gallery/06-mod2-sine.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Mod 2 sine",
        alt: "The Mod 2 page up close for Throat Wobble: a sine curve in Sync mode with length 1/8, speed ×1, straight feel, phase 0°, swing 50 % and depth +90 %",
      },
      {
        src: "/media/tract-form/gallery/07-matrix-routes.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Matrix routes",
        alt: "The Matrix routes up close for Vowel Slap: Mod 1, Mod 2, velocity, wheel, pressure and macro sources routed to Morph, Shift, Reach, Drive, Coupling, Sculpt and others, each with its amount",
      },
      {
        src: "/media/tract-form/gallery/08-live-session-slap.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Slap",
        alt: "Tract Form in Ableton Live 12 on the Vowel Slap track: a 16-bar bass line in the MIDI clip, with macro automation lanes drawn across it",
      },
    ],
  },
  bench: {
    video: {
      title: "Bench in Ableton Live 12",
      badge: "Watch it split",
      seconds: 36,
      width: 1920,
      height: 1080,
      poster: "/media/bench/bench-demo-poster.webp",
      sources: [
        {
          src: "/media/bench/bench-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/bench/bench-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: dry stems through three factory presets, each on a different split mode, with two macros automated on each. Drum Bus Snap Bench splits a break into sines, transients and noise (Balance and Chirp), Reese Z-Plane Furnace runs a reese's mid band through the Z-Plane shown on the Lane B page (Formant and Morph), and West-Coast Fold Bench shapes the chords through the LUT Lab's drawn curve (Pedal and Morph).",
    },
    gallery: [
      {
        src: "/media/bench/gallery/01-live-session-stn.webp",
        width: 2560,
        height: 1440,
        label: "In Live · STN",
        alt: "Bench in Ableton Live 12 on the break track: the stem's waveform with the automation lanes for macros 5 and 2 (Balance and Chirp), under the Bench window on its Split page",
      },
      {
        src: "/media/bench/gallery/02-drum-bus-snap-stn-split.webp",
        width: 2560,
        height: 1596,
        label: "Drum Bus Snap Bench",
        alt: "Drum Bus Snap Bench on the Split page in STN mode: the break's spectrum over the Sines, Transients and Noise lanes (LUT-ADAA; Trans Chirp into Pedal Drive; Pedal Drive), the seven station plates, and the 3-way fuzzy STN masks graph beside the Split focus, Morph, Mix and Output values",
      },
      {
        src: "/media/bench/gallery/03-reese-zplane-furnace-lane-b.webp",
        width: 2560,
        height: 1596,
        label: "Reese Z-Plane Furnace",
        alt: "Reese Z-Plane Furnace on the Lane B page in 3-Band mode: the reese's spectrum over the Low, Mid and High lanes (LUT-ADAA; Z-Plane into Pedal Drive; Bode Shift into 12-Pole Phaser) and the Z-Plane's response graph beside both slots' Amount, Tone and Character values",
      },
      {
        src: "/media/bench/gallery/04-west-coast-fold-lut-lab.webp",
        width: 2560,
        height: 1596,
        label: "West-Coast Fold Bench",
        alt: "West-Coast Fold Bench on the LUT Lab page in Parallel mode: the chords' spectrum over Bus A, B and C (LUT-ADAA, Pedal Drive, Trans Chirp) and the five-point Fold curve in the Poly-ADAA2 LUT graph beside the LUT drive, Morph and Mix values",
      },
      {
        src: "/media/bench/gallery/05-stn-masks-and-lanes.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "STN masks",
        alt: "The Split deck up close: the 3-way fuzzy STN masks graph at 64 % focus beside the Split focus, Bus feedback, Morph X and Y, Mix and Output values, under the lane rows and station plates",
      },
      {
        src: "/media/bench/gallery/06-zplane-response.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Z-Plane response",
        alt: "The Lane B deck up close: the Z-Plane's response graph, its peaks and notches drawn from 35 Hz to 16 kHz, beside each slot's Amount, Tone and Character, Lane gain and Lane width values",
      },
      {
        src: "/media/bench/gallery/07-drawn-lut-curve.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Drawn LUT curve",
        alt: "The LUT Lab up close: the five-point Fold curve in the Poly-ADAA2 LUT graph, from -1 to +1 in, beside the LUT drive, Lane A amount, tone and character, Morph X and Y, Mix and Output values",
      },
      {
        src: "/media/bench/gallery/08-live-session-lut.webp",
        width: 2560,
        height: 1440,
        label: "In Live · LUT Lab",
        alt: "Bench in Ableton Live 12 on the chords track: the stem's waveform with the automation lanes for macros 2 and 4 (Pedal and Morph), under the Bench window on its LUT Lab page",
      },
    ],
  },
  "pole-field": {
    video: {
      title: "Pole Field in Ableton Live 12",
      badge: "Watch it morph",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/pole-field/pole-field-demo-poster.webp",
      sources: [
        {
          src: "/media/pole-field/pole-field-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/pole-field/pole-field-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: a held reese, held chords and held saw fifths run through three factory presets (Ocean Phase Halo, Free Drift Choir and Side Phase Halo) while Motion modulators and Live’s macro automation move the morph and the response. The Matrix page shows the routes behind it. The held notes come from the studio’s showcase synth and Tract Form.",
    },
    gallery: [
      {
        src: "/media/pole-field/gallery/01-live-session-halo.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Halo",
        alt: "Pole Field in Ableton Live 12 over a track of a held reese, with Ocean Phase Halo open on its Morph page and Macro 2 and Macro 6 automation lanes behind it",
      },
      {
        src: "/media/pole-field/gallery/02-ocean-phase-halo.webp",
        width: 2560,
        height: 1600,
        label: "Ocean Phase Halo",
        alt: "Ocean Phase Halo: the Phase Razor cube in Serial at 14 poles, the dot inside the cube, the filter's response over the reese's spectrum, the Z-plane, and the Rip to Width macro bar",
      },
      {
        src: "/media/pole-field/gallery/03-free-drift-choir-motion.webp",
        width: 2560,
        height: 1600,
        label: "Motion 1 · Choir",
        alt: "Free Drift Choir on the Motion 1 page: a sine curve with its playhead, Rate 0.34 Hz in Free mode, Speed, Phase and Depth, under the Liquid Choir cube and its response and Z-plane",
      },
      {
        src: "/media/pole-field/gallery/04-side-phase-halo-matrix.webp",
        width: 2560,
        height: 1600,
        label: "Matrix · Side Phase",
        alt: "Side Phase Halo on the Matrix page: sixteen of its thirty-two routes, each with its source, destination, depth and response curve, under the Flange Jaw cube",
      },
      {
        src: "/media/pole-field/gallery/05-morph-response-z-plane.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Response & Z-plane",
        alt: "The response and Z-plane up close in Ocean Phase Halo: the 14-pole magnitude response over the reese's spectrum beside the poles and zeros on the unit circle, with the Motion tabs above",
      },
      {
        src: "/media/pole-field/gallery/06-motion-curve.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Motion curve",
        alt: "The Motion 1 curve up close in Free Drift Choir: a sine with its playhead, the next seconds of the cycle below it, and Rate, Speed, Feel, Phase, Depth and Shape on the right",
      },
      {
        src: "/media/pole-field/gallery/07-matrix-routes.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Matrix routes",
        alt: "The matrix up close in Side Phase Halo: routes from Mod 1, Mod 2, Wheel, Slide, Pressure, Bend and Macros 1 to 5 to Morph X, Morph Y, Morph Z, Transform, Drive, Output, Fit and Freq, each with a response curve",
      },
      {
        src: "/media/pole-field/gallery/08-live-session-choir.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Choir",
        alt: "Pole Field in Ableton Live 12 over a track of held chords, with Free Drift Choir open on its Motion 1 page and Macro 3 and Macro 6 automation lanes",
      },
    ],
  },
  ligature: {
    video: {
      title: "Ligature in Ableton Live 12",
      badge: "Watch it modulate",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/ligature/ligature-demo-poster.webp",
      sources: [
        {
          src: "/media/ligature/ligature-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/ligature/ligature-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: the track's clip is empty and Ligature plays its own factory songs through its built-in sound, while arrangement automation launches sections through the Scene parameter and moves two macros per take. Quartz Roller on the Chords page, Rain on Glass's three keys on the Section page (which turns to the Bridge page while each bridge plays), and DnB — Liquid Sunrise's eight-bar bridge on the Bridge page.",
    },
    gallery: [
      {
        src: "/media/ligature/gallery/01-live-session-roller.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Quartz Roller",
        alt: "Ligature in Ableton Live 12 on the Quartz Roller track, with the automation lanes for its Scene parameter and Macro 2 (Stab) beside the editor open on the Chords page",
      },
      {
        src: "/media/ligature/gallery/02-chords-quartz-roller.webp",
        width: 2560,
        height: 1596,
        label: "Quartz Roller",
        alt: "Quartz Roller on the Chords page: the Switch section in Bb minor playing after the stutter slam, its chords drawn as played in the score, and the Chords part's notes with velocity stems and its velocity, length, octave and density values",
      },
      {
        src: "/media/ligature/gallery/03-section-rain-on-glass.webp",
        width: 2560,
        height: 1596,
        label: "Rain on Glass",
        alt: "Rain on Glass on the Section page: the C Lift section in Ab major, with every section's key on the circle of fifths and the bridges between them, and the Lift macro at 70",
      },
      {
        src: "/media/ligature/gallery/04-bridge-liquid-sunrise.webp",
        width: 2560,
        height: 1596,
        label: "DnB — Liquid Sunrise",
        alt: "DnB — Liquid Sunrise on the Bridge page: the eight-bar Breakdown → Build bridge from E minor into G major, its eight chords, and what each part plays in each quarter",
      },
      {
        src: "/media/ligature/gallery/05-chords-played-notes.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Chords as played",
        alt: "The Chords page up close: the part's notes as played with a velocity stem under each, beside its velocity, length, octave, density and strum values and four new takes",
      },
      {
        src: "/media/ligature/gallery/06-circle-of-fifths.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Circle of fifths",
        alt: "The Section page up close: sections A to D on the circle of fifths in Eb major, F major, Ab major and C minor, joined by their bridges, beside the progression library",
      },
      {
        src: "/media/ligature/gallery/07-bridge-quarters.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Bridge quarters",
        alt: "The Bridge page up close: the Breakdown → Build chords over each part's play, build, fill or drop in each quarter, beside the E minor to G major arrangement note",
      },
      {
        src: "/media/ligature/gallery/08-live-session-liquid.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Liquid Sunrise",
        alt: "Ligature in Ableton Live 12 on the Liquid Sunrise track, with the automation lanes for its Scene parameter and Macro 7 (Sparkle) beside the editor open on the Bridge page",
      },
    ],
  },
  cutline: {
    video: {
      title: "Cutline in Ableton Live 12",
      badge: "Watch it play",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/cutline/cutline-demo-poster.webp",
      sources: [
        {
          src: "/media/cutline/cutline-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/cutline/cutline-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM through Cutline’s built-in audition kit and stab synth: the Build macro opens an eight-bar Motion ramp onto Density in Rollers, automation plays the PLAY pad on Jungle Break (a snare roll, double time, a hat roll in triplets), and held Fm(add9) and D♭maj7 chords run through the MIDI Slicer as Stab Chop, Strum / Flam and Break Arp in Slicer: UKG Chord Stabs.",
    },
    gallery: [
      {
        src: "/media/cutline/gallery/01-live-session-rollers.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Rollers",
        alt: "Cutline in Ableton Live 12 on a MIDI track, its Macro 3 (Build) lane ramping up to bar 9 and its Scene lane stepping to B there, over the Rollers grid playing at Density 85% with the bar-8 fill lit",
      },
      {
        src: "/media/cutline/gallery/02-grid-rollers.webp",
        width: 2560,
        height: 1600,
        label: "Grid · Rollers",
        alt: "The Rollers grid playing at Density 68%: every hit drawn at its real time and velocity, Core, Groove and Detail by shade, the silent Detail steps as outlines, a hovered hat explaining itself, and the Groove page’s Density ladder below",
      },
      {
        src: "/media/cutline/gallery/03-play-roll.webp",
        width: 2560,
        height: 1600,
        label: "PLAY · Roll",
        alt: "Jungle Break with Roll held on the snare: the roll’s notes light up on the grid where they land, the PLAY pad draws what Cutline sent, and audition pads for all eight lanes",
      },
      {
        src: "/media/cutline/gallery/04-midi-slicer.webp",
        width: 2560,
        height: 1600,
        label: "MIDI Slicer",
        alt: "Slicer: UKG Chord Stabs with F3, G#3, C4 and G4 held: the 16-step gate and the chord it chops, one row per note, above the Slicer page’s strum",
      },
      {
        src: "/media/cutline/gallery/05-grid-up-close.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Grid up close",
        alt: "The grid up close: the wordmark and preset, scenes A to D, the brush, lane names with their notes and pockets, mute and solo, and the first bar’s hits drawn at their real times",
      },
      {
        src: "/media/cutline/gallery/06-play-pads.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "PLAY pad",
        alt: "The PLAY pad up close on Roll, its zones named (1/8 to 1/32 across, kick, snare and hat up) over the notes it sent, beside the audition pads, under the grid’s last lanes and the stations",
      },
      {
        src: "/media/cutline/gallery/07-motion-build.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Motion · Build",
        alt: "Motion 1 up close: a ramp over eight bars with its playhead at bar 6, opened by the Build macro, which routes it to Density",
      },
      {
        src: "/media/cutline/gallery/08-live-session-slicer.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Slicer",
        alt: "Cutline in Ableton Live 12 slicing a clip of held chords, its Slicer lane stepping at bars 9 and 13 and its Gate lane ramping, as Stab Chop plays D♭maj7 (C#3, F3, G#3, C4) through the 16-step gate",
      },
    ],
  },
  conduit: {
    video: {
      title: "Conduit in Ableton Live 12",
      badge: "Watch it carve",
      seconds: 36,
      width: 1920,
      height: 1080,
      poster: "/media/conduit/conduit-demo-poster.webp",
      sources: [
        {
          src: "/media/conduit/conduit-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/conduit/conduit-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: each take routes a second track into Conduit's sidechain while arrangement automation moves two macros. 0-Deg Kick-Sub Lock turns an F1 sub's phase onto an F1 kick on the Sub Phase page with Punch and SubCarve automated, Neuro Break Carve carves a reese against a break on the Field page with Magnet and Air automated, and Chord Curtain Part parts held chords around a centred lead on the Parting page with Focus and Contour automated.",
    },
    gallery: [
      {
        src: "/media/conduit/gallery/01-live-session-lock.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Lock",
        alt: "Conduit in Ableton Live 12 on the Sub track, keyed by the Kick track, with the automation lanes for Macro 3 (SubCarve) and Macro 6 (Punch) beside the editor on the Sub Phase page, its radar reading LOCKED 0°",
      },
      {
        src: "/media/conduit/gallery/02-zero-deg-kick-sub-lock-sub-phase.webp",
        width: 2560,
        height: 1596,
        label: "0-Deg Kick-Sub Lock",
        alt: "0-Deg Kick-Sub Lock on the Sub Phase page: the 0° sub phase radar at Lock 100 % reading LOCKED 0°, the LR4 sub split at 115 Hz, and the Sub Lock, Phase Trim, Coherence and Sub Duck values, with Punch at 80 on the macro bar",
      },
      {
        src: "/media/conduit/gallery/03-neuro-break-carve-field.webp",
        width: 2560,
        height: 1596,
        label: "Neuro Break Carve",
        alt: "Neuro Break Carve on the Field page at Repel −72 %: the green force-field line dips below 0 dB against the amber key trace of the break, above the Repel Carve detector curve and its Force, Attack, Release and Carve Floor values",
      },
      {
        src: "/media/conduit/gallery/04-chord-curtain-part-parting.webp",
        width: 2560,
        height: 1596,
        label: "Chord Curtain Part",
        alt: "Chord Curtain Part on the Parting page in Center Out at 92 %: the green curve of the parting applied band by band, beside the Parting, Part Width, Part Floor and Part Slope values",
      },
      {
        src: "/media/conduit/gallery/05-sub-phase-radar-locked.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Sub phase radar",
        alt: "The Sub Phase page up close: the 0° sub phase radar at Lock 100 % reading LOCKED 0°, the Peer Field Bus panel and the station plates, above the Sub Lock and Sub Split values",
      },
      {
        src: "/media/conduit/gallery/06-force-field-attract.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Force-field at Attract",
        alt: "The Field page up close with the Magnet macro raised: the force-field header reads Attract +22 % and the green line runs above 0 dB, with the key set to Sidechain",
      },
      {
        src: "/media/conduit/gallery/07-stereo-parting-curve.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Parting curve",
        alt: "The Parting page up close: Parting 92 %, Floor 250 Hz and Width 185 % over the curve of parting applied per band, beside the Parting, Part Width, Part Floor, Part Slope, Stereo Link and Focus Low values",
      },
      {
        src: "/media/conduit/gallery/08-live-session-carve.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Carve",
        alt: "Conduit in Ableton Live 12 on the reese track, keyed by the Break track, with the automation lanes for Macro 1 (Magnet) and Macro 8 (Air) beside the editor on the Field page, its force-field at Attract +28 %",
      },
    ],
  },
  "torus-glide": {
    video: {
      title: "Torus Glide in Ableton Live 12",
      badge: "Watch it glide",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/torus-glide/torus-glide-demo-poster.webp",
      sources: [
        {
          src: "/media/torus-glide/torus-glide-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/torus-glide/torus-glide-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM with no MIDI notes: Drone Hold is on, so the instrument plays itself while Live automates the pad’s X and Y and one macro. Glass Bell Shepard Halo shows the Spiral world and its bell, with the Climb macro. Super Organ Risset Cathedral shows Motion’s Mod 1 in the Möbius world, with the Pull macro. Velvet Choir Space Bloom shows the Matrix and the Copedent chords, with the Scene macro.",
    },
    gallery: [
      {
        src: "/media/torus-glide/gallery/01-live-session-spiral.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Spiral",
        alt: "Torus Glide in Ableton Live 12 on the Glass Bell Halo track, a drone clip with no notes, its Drone Hold, Pad X and Pad Y automation lanes drawn across the clip",
      },
      {
        src: "/media/torus-glide/gallery/02-spiral-glass-bell-halo.webp",
        width: 2560,
        height: 1596,
        label: "Spiral · Glass Bell",
        alt: "Glass Bell Shepard Halo on the Spiral world with the drone latched: the spiral’s partials climbing through the bell, the Bell panel with its octave (2:1) weighting, and the Climb macro at 60 in the macro bar",
      },
      {
        src: "/media/torus-glide/gallery/03-motion-super-organ.webp",
        width: 2560,
        height: 1596,
        label: "Motion · Super Organ",
        alt: "Super Organ Risset Cathedral in the Möbius world, D diminished: five voices on the wrapped strip, the Mobius Dim7 chord scenes, and the Motion Mod 1 page with its drawn eight-bar ramp",
      },
      {
        src: "/media/torus-glide/gallery/04-matrix-velvet-choir.webp",
        width: 2560,
        height: 1596,
        label: "Matrix · Velvet Choir",
        alt: "Velvet Choir Space Bloom in the Copedent world: five voice ribbons bending through chord scenes A to D, with the Motion Matrix page listing thirty-two routes",
      },
      {
        src: "/media/torus-glide/gallery/05-spiral-world-and-bell.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "World and bell",
        alt: "The Spiral world and Bell panel up close for Glass Bell Shepard Halo: the stage’s climbing partials and Velocity readout, the bell curve at 480 Hz, and the stations below with the Glide and Amp curves",
      },
      {
        src: "/media/torus-glide/gallery/06-motion-ramp.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Mod 1 ramp",
        alt: "The Motion Mod 1 page up close for Super Organ Risset Cathedral: a Custom shape drawn as an eight-bar ramp, with its length, speed, feel, phase, swing and depth",
      },
      {
        src: "/media/torus-glide/gallery/07-matrix-routes.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Matrix routes",
        alt: "The Matrix page up close for Velvet Choir Space Bloom: routes from Mod 1, Mod 2, the wheel, pressure and macros to Morph, Stereo Space, Filter, ADAA Drive and others, each with its amount",
      },
      {
        src: "/media/torus-glide/gallery/08-live-session-matrix.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Matrix",
        alt: "Velvet Choir Space Bloom in Ableton Live 12 on the Velvet Choir track, a drone clip with no notes, with Drone Hold and Pad X automation lanes",
      },
    ],
  },
  "strike-body": {
    video: {
      title: "Strike Body in Ableton Live 12",
      badge: "Watch it hit",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/strike-body/strike-body-demo-poster.webp",
      sources: [
        {
          src: "/media/strike-body/strike-body-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/strike-body/strike-body-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: three kits of three Strike Body instances (a snare or anvil, a clap or second snare, and a hat) play a drum-and-bass pattern with no kick. Neuro Crack 185Hz shows the Body page and its measured hit while Live automates Metal and Smack. Steel Snap shows the Punch page, with Punch and Tight automated. Kirchhoff Anvil Hit shows the Shell page’s 24 modes, with Metal and Smack automated.",
    },
    gallery: [
      {
        src: "/media/strike-body/gallery/01-live-session-snare.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Snare",
        alt: "Strike Body in Ableton Live 12 on the Neuro Crack 185Hz snare track, with its Metal and Smack automation lanes above the Clap and Hat tracks",
      },
      {
        src: "/media/strike-body/gallery/02-the-hit-neuro-crack.webp",
        width: 2560,
        height: 1596,
        label: "The hit · Neuro Crack",
        alt: "Neuro Crack 185Hz on the Body page: the hit as a heat map of frequency over time with the body’s falling pitch drawn on it, the first 12 ms of sum, body, shell and wire lined up, and the Warm Sine pitch-drop curve below",
      },
      {
        src: "/media/strike-body/gallery/03-punch-steel-snap.webp",
        width: 2560,
        height: 1596,
        label: "Punch · Steel Snap",
        alt: "Steel Snap on the Punch page: the hit’s heat map above the Disperse and Scoop page, with its group-delay and scoop curves and the Disperse, Corner, Scoop, Punch and Smack values",
      },
      {
        src: "/media/strike-body/gallery/04-shell-kirchhoff-anvil.webp",
        width: 2560,
        height: 1596,
        label: "Shell · Kirchhoff Anvil",
        alt: "Kirchhoff Anvil Hit on the Shell page: a Kirchhoff Plate struck with a Metal Hammer, its 24 modes drawn as bars by level and frequency beside the Tune, Decay, Strike, Tension, Stretch, Hi Damp, Spread and Level values",
      },
      {
        src: "/media/strike-body/gallery/05-lined-up-first-12-ms.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Lined up · first 12 ms",
        alt: "The right of the hit picture up close: sum, body, shell and wire waveforms over the first 12 ms for Neuro Crack 185Hz, with the Lock readout and the Play to Output stations below",
      },
      {
        src: "/media/strike-body/gallery/06-disperse-and-scoop.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Disperse and scoop",
        alt: "The Punch page up close for Steel Snap: a group-delay curve and a scoop curve beside the Disperse, Corner, Scoop, Punch and Smack values",
      },
      {
        src: "/media/strike-body/gallery/07-plate-modes.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Plate modes",
        alt: "The Shell page up close for Kirchhoff Anvil Hit: the Modes plot of a plate’s 24 modes from 50 Hz to 20 kHz beside the Tune, Decay, Strike, Tension, Stretch, Hi Damp, Spread and Level values",
      },
      {
        src: "/media/strike-body/gallery/08-live-session-metal.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Anvil",
        alt: "Kirchhoff Anvil Hit in Ableton Live 12 on the Anvil track, with Metal and Smack automation lanes above the Backbeat snare and Hat clips",
      },
    ],
  },
  lineage: {
    video: {
      title: "Lineage in Ableton Live 12",
      badge: "Watch it print",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/lineage/lineage-demo-poster.webp",
      sources: [
        {
          src: "/media/lineage/lineage-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/lineage/lineage-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM, with two macros automated on each preset. Bristol Chest Roller and Formant Crawler play bass lines in F: the first shows the Core page’s seven-voice reese, the second shows Motion’s drawn one-bar Mod 1 curve. Glass Freeze plays held notes: its two-bar Gen 2 print is played through the granular Freeze on the Strata page.",
    },
    gallery: [
      {
        src: "/media/lineage/gallery/01-live-session-reese.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Reese",
        alt: "Lineage in Ableton Live 12 on the Bristol Chest Roller track: a 16-bar bass line in the MIDI clip, with the automation lanes for its Open and Chest macros drawn across it",
      },
      {
        src: "/media/lineage/gallery/02-core-bristol-chest-roller.webp",
        width: 2560,
        height: 1596,
        label: "Core · Bristol Chest Roller",
        alt: "Bristol Chest Roller on the Core page: the stage’s seven-voice detuned reese drawn as stereo plasma, the Strata card waiting for a print, and the Analog Reese core panel below",
      },
      {
        src: "/media/lineage/gallery/03-motion-formant-crawler.webp",
        width: 2560,
        height: 1596,
        label: "Motion · Formant Crawler",
        alt: "Formant Crawler on the Motion Mod 1 page: a drawn one-bar custom curve below the Sculpt terrain stage, with the Strata card waiting for a print",
      },
      {
        src: "/media/lineage/gallery/04-strata-glass-freeze.webp",
        width: 2560,
        height: 1596,
        label: "Strata · Glass Freeze",
        alt: "Glass Freeze on the Strata page in Freeze mode: the stage’s Strata window over the printed waveform, the Strata card reading Gen 2, and the Grain tab’s waveform with its start, length, window, stretch, overlap, spray and reverse controls",
      },
      {
        src: "/media/lineage/gallery/05-core-reese.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Analog Reese core",
        alt: "The Analog Reese core panel up close for Bristol Chest Roller: the oscillator wave with core tone 42 %, unison 68 %, detune 19 ct, motion 68 %, width 64 % and glide 34 ms",
      },
      {
        src: "/media/lineage/gallery/06-mod1-curve.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Mod 1 curve",
        alt: "The Mod 1 page up close for Formant Crawler: a drawn custom curve one bar long, with length 1 bar, speed ×1, straight feel, phase 0°, swing 50 % and depth 54 %",
      },
      {
        src: "/media/lineage/gallery/07-freeze-grains.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Freeze grains",
        alt: "The Freeze grain page up close for Glass Freeze: the print’s waveform with its start and length handles, start position 36 %, length 115 ms, window 56 %, stretch +0.20×, overlap 3.0×, spray 18 % and reverse 15 %",
      },
      {
        src: "/media/lineage/gallery/08-live-session-strata.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Strata",
        alt: "Lineage in Ableton Live 12 on the Glass Freeze track: a clip of held notes, with the automation lanes for its Stretch and Cloud macros",
      },
    ],
  },
  datum: {
    video: {
      title: "Datum in Ableton Live 12",
      badge: "Watch it hit",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/datum/datum-demo-poster.webp",
      sources: [
        {
          src: "/media/datum/datum-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/datum/datum-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: a MIDI clip plays each preset's own kick pattern into Datum while arrangement automation moves two macros per take. Neuro Core 52's Harmonic core on the Core page, Asym Bitten's shaper on the Shape page, and Birch 22 Studio's four kit slots on Compose.",
    },
    gallery: [
      {
        src: "/media/datum/gallery/01-live-session-neuro.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Neuro",
        alt: "Datum in Ableton Live 12 on the Neuro Core 52 track: a MIDI clip of kick notes, with the automation lanes for its Click and Boom macros",
      },
      {
        src: "/media/datum/gallery/02-neuro-core-52-core.webp",
        width: 2560,
        height: 1596,
        label: "Neuro Core 52",
        alt: "Neuro Core 52 on the Core page: the hit plotted as frequency over time on the stage, the Harmonic core's pitch sweep graph, and the Tune, Punch, Length and Pitch depth values",
      },
      {
        src: "/media/datum/gallery/03-asym-bitten-shape.webp",
        width: 2560,
        height: 1596,
        label: "Asym Bitten",
        alt: "Asym Bitten on the Shape page, Shaper tab: the Asym shaper's transfer curve beside the Drive, Glue, Body and Sub values, under the hit picture",
      },
      {
        src: "/media/datum/gallery/04-birch-22-studio-compose.webp",
        width: 2560,
        height: 1596,
        label: "Birch 22 Studio",
        alt: "Birch 22 Studio on the Compose page: sixteen sequencer steps with kit slots A and B struck, over the A Main, B Ghost, C Double and D Sub slot settings",
      },
      {
        src: "/media/datum/gallery/05-harmonic-core-sweep.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Harmonic core sweep",
        alt: "The Core page up close: the Harmonic core's pitch sweep graph beside the Tune, Punch, Length, Pitch depth, Start phase, Tension, Cavity tune and Cavity values",
      },
      {
        src: "/media/datum/gallery/06-asym-transfer-curve.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Asym transfer curve",
        alt: "The Shape page up close: the Asym transfer curve with its Drive as it plays readout, beside the Drive, Glue, Body and Sub values",
      },
      {
        src: "/media/datum/gallery/07-compose-kit-slots.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Kit slots",
        alt: "The Compose page up close: the struck steps over the Tune, Length, Click, Drive and Level settings of the four kit slots, with the Swing and Morph values and the MIDI and Loop WAV drag-outs",
      },
      {
        src: "/media/datum/gallery/08-live-session-birch.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Birch",
        alt: "Datum in Ableton Live 12 on the Birch 22 Studio track: a MIDI clip of kick notes, with the automation lanes for its Click and Boom macros",
      },
    ],
  },
  halide: {
    video: {
      title: "Halide in Ableton Live 12",
      badge: "Watch it play",
      seconds: 36,
      width: 1920,
      height: 1080,
      poster: "/media/halide/halide-demo-poster.webp",
      sources: [
        {
          src: "/media/halide/halide-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/halide/halide-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: a MIDI clip plays each preset while arrangement automation moves its controls. Crystalline Horizon's Wave Pos sweeps the Crystal Glass wavetable, Zero Chimes' TZ-FM Depth rises to 95 %, and Diode Acid's Diode 18 filter opens to 2.99 kHz before its Cubic shaper is driven harder.",
    },
    gallery: [
      {
        src: "/media/halide/gallery/01-live-session-wave.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Wavetable",
        alt: "Halide in Ableton Live 12 on the Crystalline Horizon track: a MIDI clip of pad chords, with the automation lanes for its Wave Pos and Warp",
      },
      {
        src: "/media/halide/gallery/02-crystalline-horizon-wavetable.webp",
        width: 2560,
        height: 1598,
        label: "Crystalline Horizon",
        alt: "Crystalline Horizon on the Osc A page: the Crystal Glass wavetable drawn as stacked frames on the stage, the PhaseBend modifier, and the Wave Pos, Warp, Level and Detune values",
      },
      {
        src: "/media/halide/gallery/03-zero-chimes-thru-zero-fm.webp",
        width: 2560,
        height: 1598,
        label: "Zero Chimes",
        alt: "Zero Chimes on the Osc B page: the sine modulator and the frequency-modulated wave it makes, beside the Ratio, TZ-FM Depth at 95 %, Ring Mod, Feedback and Strike values",
      },
      {
        src: "/media/halide/gallery/04-diode-acid-filter-1.webp",
        width: 2560,
        height: 1598,
        label: "Diode Acid",
        alt: "Diode Acid on the Filter 1 page: the Diode 18 filter's response over the live spectrum with its resonant peak near 3 kHz, the Cubic inter-stage shaper chosen, and the cutoff, resonance and Shaper Drive values",
      },
      {
        src: "/media/halide/gallery/05-wavetable-and-warp.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Wave Pos and Warp",
        alt: "The Osc A page up close: the played Crystal Glass frame with its PhaseBend warp, beside Wave Pos at 90 %, Warp, Osc A Level, Pan, Detune and Octave",
      },
      {
        src: "/media/halide/gallery/06-thru-zero-fm-depth.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Thru-zero FM depth",
        alt: "The Osc B page up close: the sine modulator over Osc A's thru-zero modulated wave, beside TZ-FM Depth at 95 %, Ratio, Ring Mod, Osc B Level, Feedback and the Strike exciter",
      },
      {
        src: "/media/halide/gallery/07-diode-filter-and-shaper.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Diode filter and shaper",
        alt: "The Filter 1 page up close: the Diode 18 response with the Cubic shaper's transfer curve above it, beside F1 Cutoff at 2.99 kHz, resonance 74 %, Diode Bias and Shaper Drive",
      },
      {
        src: "/media/halide/gallery/08-live-session-acid.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Diode Acid",
        alt: "Halide in Ableton Live 12 on the Diode Acid track: a MIDI clip of a bass figure, with the automation lanes for its Filter 1 Cutoff and Shaper Drive",
      },
    ],
  },
  continuum: {
    video: {
      title: "Continuum in Ableton Live 12",
      badge: "Watch it reshape",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/continuum/continuum-demo-poster.webp",
      sources: [
        {
          src: "/media/continuum/continuum-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/continuum/continuum-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: dry stems through three factory presets, one per engine, with two macros automated on each. Geodesic Choir transports a reese toward Glass Choir, Industrial Foley Skin convolves a break with a foley corpus, and Slow Gravity Melt runs the first four bars of the chords through the giant FFT's Group Delay, with the Filter and Tilt macros automated.",
    },
    gallery: [
      {
        src: "/media/continuum/gallery/01-live-session-transport.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Transport",
        alt: "Continuum in Ableton Live 12 on the reese track: the stem's waveform with the automation lanes for the Morph and Bloom macros",
      },
      {
        src: "/media/continuum/gallery/02-geodesic-choir-transport.webp",
        width: 2560,
        height: 1596,
        label: "Geodesic Choir",
        alt: "Geodesic Choir on the Transport page: arcs gliding the reese's spectrum toward Glass Choir over the six station plates, with the W1 Geodesic graph and the Morph, Coherence, Amp lock and Bloom values",
      },
      {
        src: "/media/continuum/gallery/03-industrial-foley-skin-corpus.webp",
        width: 2560,
        height: 1596,
        label: "Industrial Foley Skin",
        alt: "Industrial Foley Skin on the Corpus page: the 6x6 corpus map with its tracking cursor beside the minimum-phase kernel and its response, over the UPOLS decay graph and the Brightness, Roughness and Kernel length values",
      },
      {
        src: "/media/continuum/gallery/04-slow-gravity-melt-sculpt.webp",
        width: 2560,
        height: 1596,
        label: "Slow Gravity Melt",
        alt: "Slow Gravity Melt on the Sculpt page: the giant-FFT time-sculpture grid with its playhead, above the Group Delay graph and the Time warp, Dispersion and Scrub values",
      },
      {
        src: "/media/continuum/gallery/05-glass-choir-transport-graph.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Transport graph",
        alt: "The Transport deck up close: the W1 Geodesic graph of Glass Choir beside the Morph, Pitch shift, Coherence, Focus, Amp lock, Formant, Bloom and Cascade values",
      },
      {
        src: "/media/continuum/gallery/06-foley-kernel-decay.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Corpus decay",
        alt: "The Corpus deck up close: the UPOLS decay curve beside the Brightness, Roughness, Auto-track, Kernel length, Damping, Decorrelate, Cascade and Mix values",
      },
      {
        src: "/media/continuum/gallery/07-group-delay-curve.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Group Delay graph",
        alt: "The Sculpt deck up close: the Group Delay graph, a straight line sloping across frequency, beside the Time warp, Echo div, Dispersion, Peak bias, Scrub, Morph, Mix and Output values, under the sculpture grid",
      },
      {
        src: "/media/continuum/gallery/08-live-session-sculpt.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Sculpt",
        alt: "Continuum in Ableton Live 12 on the chords track: the stem's waveform with the automation lanes for the Filter and Tilt macros",
      },
    ],
  },
  "prism-vein": {
    video: {
      title: "Prism Vein in Ableton Live 12",
      badge: "Watch it colour",
      seconds: 34,
      width: 1920,
      height: 1080,
      poster: "/media/prism-vein/prism-vein-demo-poster.webp",
      sources: [
        {
          src: "/media/prism-vein/prism-vein-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/prism-vein/prism-vein-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: dry stems of a reese, held chords and saw fifths through three factory presets, two of them with their chords set to the track’s. Iridescent Nines rings the reese through the Lattice on the Colour page, with Color and the Bright and Swirl macros automated. Endless Cloud holds a Freeze cloud of the chords, with Live switching Freeze on at bar 9 and automating the Bright and Stretch macros. Talking Reese runs the Comb on saw fifths, with Color and the Vowel and Growl macros automated.",
    },
    gallery: [
      {
        src: "/media/prism-vein/gallery/01-live-session-lattice.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Lattice",
        alt: "Prism Vein in Ableton Live 12 on a dry reese clip, with Iridescent Nines open on its Colour page and the Color, Macro 1 and Macro 5 automation lanes drawn across the clip behind it",
      },
      {
        src: "/media/prism-vein/gallery/02-iridescent-nines-lattice.webp",
        width: 2560,
        height: 1596,
        label: "Lattice · Colour",
        alt: "Iridescent Nines on the Colour page with the Lattice engine: the output spectrogram with the chord’s notes labelled, the F m9 chord keys above four chord slots (F m9, Db maj7, Ab add9, Eb sus2), the Lattice response and ring plots, and Decay at 1.60 s above the eight macros from Bright to Space",
      },
      {
        src: "/media/prism-vein/gallery/03-endless-cloud-freeze.webp",
        width: 2560,
        height: 1596,
        label: "Freeze · Colour",
        alt: "Endless Cloud on the Colour page with the Freeze engine and its Freeze toggle on: the held partials drawn as vertical lines, four chord slots (F m7, Db maj7, Eb sus2, C 7), and Decay at 6.00 s above the eight macros from Bright to Focus",
      },
      {
        src: "/media/prism-vein/gallery/04-talking-reese-comb.webp",
        width: 2560,
        height: 1596,
        label: "Comb · Colour",
        alt: "Talking Reese on the Colour page with the Comb engine: the comb’s response with a peak at the harmonics of each chord note, its ring curve, four chord slots (F m, Db, Eb, C), Decay at 900 ms and Drive at 35 %",
      },
      {
        src: "/media/prism-vein/gallery/05-chord-panel-and-spectrum.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Chord panel, 1:1",
        alt: "The stage at 1:1 on Iridescent Nines: the output spectrogram with the chord’s notes labelled beside the F m9 chord keys and four chord slots, the Motion sources along the top and the Space, Vowel, Shield, Sub, Tame and Output stations below",
      },
      {
        src: "/media/prism-vein/gallery/06-freeze-held-partials.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Held partials, 1:1",
        alt: "The Freeze engine page at 1:1: the Lattice, Comb, Vocoder and Freeze tabs with Freeze selected and its toggle on, beside the plot of the held partials, with the Bright and Stretch macros along the bottom",
      },
      {
        src: "/media/prism-vein/gallery/07-comb-response-and-ring.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Comb response, 1:1",
        alt: "The Comb engine page at 1:1: the comb’s response before the drive and the ring time of the root’s harmonics, beside Color, Decay at 900 ms, Damp, Drive at 35 %, Detune, Shift, Width and Spin",
      },
      {
        src: "/media/prism-vein/gallery/08-live-session-freeze.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Freeze",
        alt: "Endless Cloud in Ableton Live 12 on a held-chord clip, with its Colour page open on the Freeze engine and the Freeze, Macro 1 and Macro 2 automation lanes drawn across the clip behind it",
      },
    ],
  },
  valence: {
    video: {
      title: "Valence in Ableton Live 12",
      badge: "Watch it bloom",
      seconds: 39,
      width: 1920,
      height: 1080,
      poster: "/media/valence/valence-demo-poster.webp",
      sources: [
        {
          src: "/media/valence/valence-demo.webm",
          type: 'video/webm; codecs="vp9, opus"',
        },
        {
          src: "/media/valence/valence-demo.mp4",
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Recorded live in Ableton Live 12 at 172 BPM: F minor chords (Fm9, D♭maj7, E♭add9, Cm7) play Saw Stack Cathedral and Formant Choir Drift, and a lead line plays Split Horizon Lead, with two macros automated on each preset. Cathedral shows the bench’s signal path and the Filter 1 page, Choir shows Motion’s LFO 1, and Horizon shows the Matrix.",
    },
    gallery: [
      {
        src: "/media/valence/gallery/01-live-session-cathedral.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Cathedral",
        alt: "Valence in Ableton Live 12 on the Saw Stack Cathedral track: a 16-bar clip of F minor chords, with the automation lanes for its Swarm and Motion macros drawn across it",
      },
      {
        src: "/media/valence/gallery/02-bench-saw-stack-cathedral.webp",
        width: 2560,
        height: 1596,
        label: "Bench · Saw Stack Cathedral",
        alt: "Saw Stack Cathedral on the Serial 4 route: the Saw Stack, second oscillator, sub and noise emitters feeding Filter 1, Saturate, Filter 2 and Space as drawn light, with the Filter 1 page, a Ladder 24, below",
      },
      {
        src: "/media/valence/gallery/03-motion-formant-choir-drift.webp",
        width: 2560,
        height: 1596,
        label: "Motion · Formant Choir Drift",
        alt: "Formant Choir Drift on the Parallel route with the Motion LFO 1 page: a sine at 0.28 Hz that moves Wave Morph, above the macro bar with the Vowel and Drift macros",
      },
      {
        src: "/media/valence/gallery/04-matrix-split-horizon-lead.webp",
        width: 2560,
        height: 1596,
        label: "Matrix · Split Horizon Lead",
        alt: "Split Horizon Lead on the Split route with the Motion Matrix page: sixteen route slots, thirteen in use, sending the macros to Cutoff 2, filter balance, FM amount, wavetable morph, LFO depth and rate and more",
      },
      {
        src: "/media/valence/gallery/05-filter1-ladder.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Filter 1 · Ladder 24",
        alt: "The Filter 1 page up close for Saw Stack Cathedral: the Ladder 24 response drawn over the spectrum, the cutoff, resonance, envelope and key track tapes, and the filter envelope",
      },
      {
        src: "/media/valence/gallery/06-lfo1-sine.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "LFO 1 sine",
        alt: "The LFO 1 page up close for Formant Choir Drift: a sine drawn on the curve editor, with rate 0.28 Hz, speed ×1, straight feel, phase 0° and depth +52 %",
      },
      {
        src: "/media/valence/gallery/07-matrix-routes.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Matrix routes",
        alt: "The Matrix page up close for Split Horizon Lead: sixteen route slots, with macros routed to Cutoff 2, filter balance, FM amount, wavetable morph, LFO 1 depth and rate, detune, density, glide, amp release, delay and reverb, and three slots off",
      },
      {
        src: "/media/valence/gallery/08-live-session-horizon.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Horizon",
        alt: "Valence in Ableton Live 12 on the Split Horizon Lead track: a clip of a lead line, with the automation lanes for its Split and Motion macros",
      },
    ],
  },
};
