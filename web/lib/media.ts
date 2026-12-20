// Product videos and screenshot galleries, keyed by catalog slug. Files live in
// web/public/media/<slug>/; tests/media.test.ts checks every path, size and budget.
// Full views are 2560 px wide; `detail: true` marks a 1:1 Retina crop of part of the interface.
import type { ProductSlug } from "./catalog.ts";
import { PRODUCTS_BY_SLUG } from "./catalog.ts";

export interface VideoSource {
  src: string;
  type: string;
}

export interface ProductVideoMedia {
  title: string;
  badge: string;
  seconds: number;
  uploadDate: string;
  chapters?: readonly { seconds: number; title: string }[];
  width: number;
  height: number;
  poster: string;
  posterAlt: string;
  captions: string;
  editorHost?: string;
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

// First-commit UTC timestamps of each demo video, kept immutable across unrelated plugin releases
// and independent of GitHub API availability for schema.org VideoObject.uploadDate.
const VIDEO_UPLOAD_DATES: Readonly<Record<ProductSlug, string>> = {
  kindred: "2026-12-20T01:47:09Z",
  sistrum: "2026-12-20T01:47:09Z",
  soliton: "2026-12-20T01:47:09Z",
  "hba-3x12": "2026-12-20T13:40:00Z",
  varactor: "2026-12-20T01:47:09Z",
  afterbar: "2026-12-13T06:41:53Z",
  aperture: "2026-12-08T09:48:34Z",
  bench: "2026-12-08T05:29:57Z",
  conduit: "2026-12-08T05:48:59Z",
  continuum: "2026-12-03T00:42:06Z",
  coriolis: "2026-12-08T22:54:43Z",
  crestline: "2026-12-08T10:17:12Z",
  cutline: "2026-11-28T03:03:33Z",
  datum: "2026-11-28T04:19:30Z",
  diptych: "2026-12-08T05:29:07Z",
  halide: "2026-12-08T22:11:32Z",
  lineage: "2026-11-28T04:03:07Z",
  "livecut-redux": "2026-12-20T08:14:16Z",
  "pole-field": "2026-11-28T02:43:09Z",
  "prism-vein": "2026-11-28T04:35:28Z",
  recoil: "2026-12-08T22:54:43Z",
  remanence: "2026-12-08T22:21:39Z",
  "strike-body": "2026-11-28T03:39:26Z",
  tessera: "2026-12-08T22:37:51Z",
  "torus-glide": "2026-11-28T03:28:26Z",
  "tract-form": "2026-11-28T00:37:44Z",
  valence: "2026-12-03T00:38:29Z",
  vernier: "2026-12-11T20:51:12Z",
  vitrelith: "2026-12-19T16:09:09Z",
};

const session = (
  slug: ProductSlug,
  badge: string,
  artwork: string,
  description: string,
  editorHost: string | null = "Ableton Live 12"
): ProductVideoMedia => {
  const { name } = PRODUCTS_BY_SLUG[slug];
  const base = `/media/${slug}/${slug}-demo`;
  return {
    title: `${name} · Product Sessions`,
    badge,
    seconds: 56,
    uploadDate: VIDEO_UPLOAD_DATES[slug],
    width: 1920,
    height: 1080,
    poster: `${base}-poster.webp`,
    posterAlt: `${name} ${artwork} above a waveform`,
    ...(editorHost === null ? {} : { editorHost }),
    captions: `${base}.vtt`,
    caption:
      editorHost === null
        ? description
        : `${description} The editor footage comes from a separate ${editorHost} session.`,
    sources: [
      { src: `${base}.webm`, type: 'video/webm; codecs="vp9, opus"' },
      {
        src: `${base}.mp4`,
        type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
      },
    ],
  };
};

const afterbarBase = "/media/afterbar/afterbar-demo";
const afterbarShots = [
  [
    "Start with a phrase",
    "Choose audio, MIDI or a file, then set the number of bars to record.",
  ],
  [
    "Live capture",
    "The stereo waveform fills the four-bar recording in time with the host.",
  ],
  [
    "Identify parts",
    "Afterbar suggests a chord part and a drum kit from one stereo recording.",
  ],
  [
    "One key bass",
    "The Close bass take follows the stereo piano above the typed brief.",
  ],
  [
    "Pick bars",
    "Two bars of Close lead into one bar of Lift and one of Twist.",
  ],
  ["Sound map", "Four quiet sixteenths in the last bar of the drum recording."],
  [
    "Kit map",
    "The drum notes mapped to their destinations in Addictive Drums 2.",
  ],
  [
    "Night Relay",
    "Electric piano, bass, break and lead playing together with the edited bass take selected.",
  ],
] as const;

const listeningSession = (
  slug: ProductSlug,
  art: string,
  caption: string,
  labels: readonly string[],
  chapters: readonly [number, string][]
): ProductMediaEntry => {
  const { name } = PRODUCTS_BY_SLUG[slug];
  return {
    video: {
      ...session(slug, `Hear ${name}`, art, caption, null),
      chapters: chapters.map(([seconds, title]) => ({ seconds, title })),
    },
    gallery: labels.map((label, index) => ({
      label,
      alt: `${name} with ${label} in the lower panel beneath the ${PRODUCTS_BY_SLUG[slug].kind.toLowerCase()} controls.`,
      src: `/media/${slug}/gallery/${index + 1}.webp`,
      width: 2560,
      height: 1600,
    })),
  };
};

export const PRODUCT_MEDIA: Partial<Record<ProductSlug, ProductMediaEntry>> = {
  kindred: listeningSession(
    "kindred",
    "with a blue metal loop",
    "Nine pads play original one-shots through six kit recipes. Load your own sample folders to play along.",
    [
      "Pattern A",
      "Kick waveform",
      "Kick envelope",
      "Find neighbours",
      "Sine motion",
      "Routing matrix",
      "Macro response",
      "Pad setup",
    ],
    [
      [0, "Pressure Breaks / Glass Current"],
      [17, "Dusty Bap / Grain Cloud"],
      [39, "Spectral Metal / Additive Bells"],
    ]
  ),
  sistrum: listeningSession(
    "sistrum",
    "with a flaring metal coil",
    "Hear a ride stop under pressure, then follow the hat, shaker and metal parts.",
    [
      "Metallic bank",
      "Titanium plate",
      "Egg shaker",
      "Top loop",
      "Drive",
      "GM kit",
      "Motion",
      "XOR bank",
    ],
    [
      [0, "MPE Palm Catch / Tight Club Ticker"],
      [16, "Dry Studio B20 / MPE Skipping Wire"],
      [33, "Acid Bandpass Needle / Brushed Vinyl Velvet"],
    ]
  ),
  soliton: listeningSession(
    "soliton",
    "with a ribbed metal wave",
    "Listen to the upper partials shift over a steady root in chords, bass and plucked notes.",
    [
      "Wavefront",
      "Imprint",
      "Spectral filter",
      "Vowels",
      "Contours",
      "Voice modes",
      "Crystal Space",
      "Custom motion",
    ],
    [
      [0, "Tidal Glass / Pressure Hull"],
      [17, "Felt and Wire / Humming Wires"],
      [36, "Meteor Shower / Snarling Dog"],
    ]
  ),
  "hba-3x12": {
    video: {
      ...session(
        "hba-3x12",
        "Hear the three clocks",
        "",
        "Hold a low F and listen for two, five and eight pulses a bar. Hear Split drift into free detune, push a chord forwards with Shear, then put the bass and arpeggio back over drums.",
        null
      ),
      posterAlt:
        "HBA-3X12 beside three concentric metal ribbons with two, five and eight crossings.",
      seconds: 88,
      chapters: [
        { seconds: 0, title: "Night Ferry on one low F" },
        { seconds: 18, title: "Split and free detune" },
        { seconds: 30, title: "Triptych and Shear" },
        { seconds: 42, title: "Fire Escape in seven steps" },
        { seconds: 54, title: "Call Sign and the vowel" },
        { seconds: 68, title: "The full riff" },
      ],
    },
    gallery: [
      [
        "Timing",
        "Night Ferry with two, five and eight pulses per bar and Split at 100%.",
      ],
      [
        "Oscillators",
        "Triptych with oscillator B pitched seven semitones above A.",
      ],
      [
        "Low-pass filter",
        "Night Ferry with the Edge LP 24 response over the harmonic spectrum.",
      ],
      [
        "Shaper",
        "Night Ferry with the Quartic transfer curve and drive controls.",
      ],
      [
        "Envelopes",
        "Triptych in Poly mode with separate amplitude and filter envelopes.",
      ],
      [
        "Crystal Space",
        "Triptych with the stereo delay taps and space controls.",
      ],
      [
        "Arpeggiator",
        "Fire Escape with a held chord above the seven-step velocity pattern.",
      ],
      [
        "Vowel",
        "Call Sign with the formant peaks beside the vowel and focus pad.",
      ],
    ].map(([label, alt], i) => ({
      label,
      alt,
      src: `/media/hba-3x12/gallery/${i + 1}.webp`,
      width: 2560,
      height: 1600,
    })),
  },
  varactor: listeningSession(
    "varactor",
    "with a folded metal ribbon",
    "Listen for the wavefolder changing the accents, then hear how the low-pass gate shapes short notes.",
    [
      "Triangle oscillator",
      "Five-cell folder",
      "Acid filter",
      "Step sequence",
      "Mono voice",
      "Echo time",
      "Sine motion",
      "Custom motion",
    ],
    [
      [0, "Berlin Warehouse 16 / Vactrol Bongo Poly"],
      [16, "Acid 303 Squelch / Rubber Vactrol Funk"],
      [32, "JP Feedback Shredder / Velvet Dub Chord Seq"],
    ]
  ),
  afterbar: {
    video: {
      title: "Afterbar · Product Sessions",
      badge: "Watch Afterbar",
      seconds: 58,
      uploadDate: VIDEO_UPLOAD_DATES.afterbar,
      chapters: [
        { seconds: 0, title: "From synth audio to MIDI" },
        { seconds: 12, title: "Tap a bass rhythm and write a brief" },
        { seconds: 27, title: "Hear three bass lines" },
        { seconds: 38, title: "Pick bars and drag into Live" },
      ],
      width: 1920,
      height: 1080,
      poster: `${afterbarBase}-poster.webp`,
      posterAlt:
        "Afterbar with the four-part arrangement beside the words Audio to MIDI and Write a brief.",
      captions: `${afterbarBase}.vtt`,
      editorHost: "Ableton Live 12",
      sources: [
        { src: `${afterbarBase}.webm`, type: 'video/webm; codecs="vp9, opus"' },
        {
          src: `${afterbarBase}.mp4`,
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Hear a synth phrase become MIDI, then watch a one-key bass rhythm take its pitches from a stereo piano. Recorded in Afterbar and Ableton Live 12. Model wait times cut.",
    },
    gallery: afterbarShots.map(([label, alt], index) => ({
      label,
      alt,
      src: `/media/afterbar/gallery/${String(index + 1).padStart(2, "0")}.webp`,
      width: 2980,
      height: 2050,
    })),
  },
  remanence: {
    video: session(
      "remanence",
      "Watch it echo",
      "tape echo with a spiral of gold fins",
      "Compare dry rim clicks and offbeat guitar with a single tape echo. Watch the Throw pad light up on beat three and hear the snare repeat in the gaps between bass notes.",
      null
    ),
    gallery: [
      {
        src: "/media/remanence/gallery/01-live-session-loop.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Dub Loop",
        alt: "Sendust in Ableton Live 12 on the Hits track: a clip of snare and rim hits with the automation lanes for Feedback and Dub Cutoff, and the editor on Spring Dub Chamber's Dub Loop page with Feedback at 95 %, its handle in the Echo Field's bloom band and the tape loop reading blooms",
      },
      {
        src: "/media/remanence/gallery/02-spring-dub-chamber-dub-loop.webp",
        width: 2560,
        height: 1596,
        label: "Spring Dub Chamber",
        alt: "Spring Dub Chamber on the Dub Loop page with Feedback at 105 %: the Echo Field's handle in the bloom band, which starts at 74 % with Resonance at 30 %, and the tape loop reading blooms, over the dub loop filter's response with its tank bar and Dub Cutoff at 1.00 kHz",
      },
      {
        src: "/media/remanence/gallery/03-motor-dive-echo-throw.webp",
        width: 2560,
        height: 1596,
        label: "Motor Dive Echo",
        alt: "Motor Dive Echo on the Tape page with the Throw pad lit: Ferric 15 IPS, Dotted 1/8 and Ping-Pong routing at 58 % Feedback on the stage, over the B–H loop of what the tape records beside Drive, Bias, Head Bump, Gap Loss, Wow and Flutter",
      },
      {
        src: "/media/remanence/gallery/04-dub-loop-filter-tank.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Dub loop filter",
        alt: "The Dub Loop page up close: the dub loop filter's response, its low-pass over the loop high-pass, with the tank bar across it, beside Feedback at 108 %, Dub Cutoff at 1.49 kHz, Loop HPF at 180 Hz, Cross-Feed and Resonance",
      },
      {
        src: "/media/remanence/gallery/05-reverse-spring-swell-space.webp",
        width: 2560,
        height: 1596,
        label: "Reverse Spring Swell",
        alt: "Reverse Spring Swell on the Space page with Reverse heads on: the Reverse pad lit and the tape loop reading Reverse, over the spring tank's decay line beside Spring at 100 % and Spring Decay at 7.00 s",
      },
      {
        src: "/media/remanence/gallery/06-spring-tank-decay.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Spring tank",
        alt: "The Space page up close: the spring tank's decay measured at 700 Hz, its line falling to -60 dB at 7 s with the Return bar above it, beside Spring at 100 %, Spring Decay at 7.00 s, Smear, Loop Shift, Varispeed and Motor",
      },
      {
        src: "/media/remanence/gallery/07-tape-loop-brake.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Tape brake",
        alt: "The stage up close mid-brake: the Brake pad lit, the tape loop reading Brake 60 % with the echoes' pitch at -8.6 st, and the Echo Field drawing the pitch drag, above the Dub Loop station reading Braked",
      },
      {
        src: "/media/remanence/gallery/08-live-session-space.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Space",
        alt: "Sendust in Ableton Live 12 on the Stabs track: a clip of chord stabs with the automation lanes for Spring and Spring Decay, and the editor on Reverse Spring Swell's Space page with Spring at 100 %",
      },
    ],
  },
  "livecut-redux": {
    video: {
      ...session(
        "livecut-redux",
        "Watch it cut",
        "3.0",
        "Hear a clean break at 172 BPM. Slide from Eighth to Ratchet, leave gaps in the pattern, then compare Classic with Phrase Player. Watch the same performance that made the drum track.",
        null
      ),
      posterAlt:
        "Livecut Redux 3.0 beside a mechanical slicer with eight pads and a waveform split into sixteen blocks.",
      seconds: 89,
      chapters: [
        { seconds: 0, title: "The original break" },
        { seconds: 11, title: "Eighth, Ratchet and Reverse" },
        { seconds: 28, title: "Leave beats 1 and 3 dry" },
        { seconds: 39, title: "Classic cuts" },
        { seconds: 50, title: "Four bars with Phrase Player" },
        { seconds: 61, title: "Play and export a fill" },
        { seconds: 73, title: "The full track" },
      ],
    },
    gallery: [
      {
        src: "/media/livecut-redux/gallery/01-live-session-modes.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Break 172 Chopper",
        alt: "Livecut Redux in Ableton Live 12 cutting a break clip with the Break 172 Chopper preset, the Procedure automation lane stepping through the eight modes across the clip behind it; the editor shows the SQPusher page",
      },
      {
        src: "/media/livecut-redux/gallery/02-cut-page-bounce.webp",
        width: 2560,
        height: 1596,
        label: "Cut · Bounce",
        alt: "Break 172 Chopper on the Cut station with Bounce lit on the mode strip: the stage draws the cuts as they play, straight hits with a Bounce ×3 and a Ratchet ×12 +7 st ahead, over the input they read; Recent Bars names bars 1 to 6 CUT11, CUT11, WARP, WARP, SQP and SQP; and the Bounce page shows Bounce 40 %, Climb 7 st, Ratchet 70 % and Halftime 15 % beside the next two phrases as it will cut them",
      },
      {
        src: "/media/livecut-redux/gallery/03-slice-station-envelope.webp",
        width: 2560,
        height: 1596,
        label: "Slice · Envelope",
        alt: "WarpCut Drill on the Slice station’s Envelope tab: the slice envelope drawn over 200 ms with Attack at 20.0 ms and two quieter copies for a roll’s repeats at Repeat Decay 80 %, beside De-click 2.00 ms, while the stage above marks its cuts Slice, Ritard, Accel and Roll",
      },
      {
        src: "/media/livecut-redux/gallery/04-rush-drop-cut-page.webp",
        width: 2560,
        height: 1596,
        label: "Cut · Rush",
        alt: "Rush Drop on its Rush page: the stage plays the track, then a Rush ×12 +9 st roll whose cuts step up from +0.8 to +8.8 semitones into the bar line, and the page draws the next two phrases the same way beside Roll 3 beats, Curve +56 % and Rise +280 ct, with Push at 100 and Grit at 80 in the macro bar",
      },
      {
        src: "/media/livecut-redux/gallery/05-mode-strip-recent-bars.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Mode strip and recent bars, 1:1",
        alt: "The Cut station at 1:1 with Loops lit on the mode strip: the stage plays the track, then loops it, over the input it reads, and the Recent Bars strip names bars 4 to 10 WARP, SQP, SQP, BOUNCE, BOUNCE, RUSH and RUSH as Live stepped through the modes",
      },
      {
        src: "/media/livecut-redux/gallery/06-slice-envelope-detail.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Slice envelope, 1:1",
        alt: "The Slice station’s envelope at 1:1: a 20 ms attack curve over a representative drum hit, two quieter copies for a roll’s repeats at Repeat Decay 80 %, and De-click 2.00 ms, Release 0.00 ms, Gate 100 %, Fill Gate 100 % and Accent 0.0 % beside it",
      },
      {
        src: "/media/livecut-redux/gallery/07-rush-roll-detail.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Rush roll, 1:1",
        alt: "Rush Drop’s stage at 1:1: the track, then a Rush ×12 +9 st roll whose cuts step up from +0.8 to +8.8 semitones into the bar line, eight of twelve played, over the input it reads, the Recent Bars strip and the Quick Export buttons 1B, 2B, 4B and PHR",
      },
      {
        src: "/media/livecut-redux/gallery/08-live-session-slice.webp",
        width: 2560,
        height: 1440,
        label: "In Live · WarpCut Drill",
        alt: "Livecut Redux in Ableton Live 12 with WarpCut Drill on its Slice station, the Attack and Repeat Decay automation lanes drawn across the break clip behind it",
      },
    ],
  },
  diptych: {
    video: session(
      "diptych",
      "Watch it filter",
      "dual filter with a yellow wave of metal fins",
      "Compare a dry Reese with two ladder filters in series. Listen for a different vowel in each ear, then a low-pass filter on the middle and a comb filter on the sides."
    ),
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
    video: session(
      "aperture",
      "Watch it breathe",
      "reverb with a fan of turquoise metal fins",
      "Compare each phrase dry and with reverb. A reverse swell fills the gaps between hits, a mono line opens into a stereo hall and shimmer rises an octave above the chords."
    ),
    gallery: [
      {
        src: "/media/aperture/gallery/01-live-session-inhale.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Half-Bar Inhale",
        alt: "Lumenverb in Ableton Live 12 on the hits track: the snare and rim clip with the Shape automation lane rising, and the Half-Bar Inhale editor on its Envelope page passing through Plate",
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
        alt: "Lumenverb in Ableton Live 12 on the stabs track: the Shimmer lane risen to its top and the Freeze lane stepping on at the playhead, with the Nonlinear Cathedral editor on its Shimmer page at +12 st 100 %",
      },
    ],
  },
  crestline: {
    video: session(
      "crestline",
      "Watch it level",
      "loudness processor with a ring of bronze metal fins",
      "Listen to the bass attack as different frequencies shift in time. Hear the break compressed in three bands, then compare the full mix at matched loudness with and without Streaming Glue."
    ),
    gallery: [
      {
        src: "/media/crestline/gallery/01-live-session-master.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Streaming Glue",
        alt: "Peak Mantle in Ableton Live 12 on the Mix track: the premaster mix clip with the Input lane's ramp risen to its +7 dB plateau and the Auto-Gain lane stepping on at bar 9 just ahead of the playhead, and the Streaming Glue editor on the Clip page's Bark 24 view reading −11.1 LUFS short-term",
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
    video: session(
      "tract-form",
      "Hear it speak",
      "formant synthesizer with a twisting band of turquoise fins",
      "Hear a bass sing, a single key play a jungle riff and a chord turn into an arpeggio. The instrument’s own editor follows the notes and automation in each solo.",
      null
    ),
    gallery: [
      {
        src: "/media/tract-form/gallery/01-mouthprint.webp",
        width: 2560,
        height: 1600,
        label: "Mouthprint · Fseq",
        alt: "Four curves for jaw, tongue, breath and level shape the vowel beneath the moving formant ribbon.",
      },
      {
        src: "/media/tract-form/gallery/02-jungle-telegraph.webp",
        width: 2560,
        height: 1600,
        label: "Jungle Telegraph · Pattern",
        alt: "Jungle Telegraph with the current step highlighted across the pitch and velocity lanes of its 16-step riff.",
      },
      {
        src: "/media/tract-form/gallery/03-prism-runner.webp",
        width: 2560,
        height: 1600,
        label: "Prism Runner · Pairs",
        alt: "Prism Runner with the first of eight peaks selected and controls for its bandwidth, skirt and noise partner.",
      },
      {
        src: "/media/tract-form/gallery/04-mouth.webp",
        width: 2560,
        height: 1600,
        label: "Crooner · Mouth",
        alt: "Crooner’s vowel path crosses a map of five mouth positions. Jaw and Tongue move the point on the map.",
      },
      {
        src: "/media/tract-form/gallery/05-formant-ribbon.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Formant ribbon",
        alt: "Close view of the teal and blue peaks rising along successive slices of the formant ribbon.",
      },
      {
        src: "/media/tract-form/gallery/06-filter.webp",
        width: 2560,
        height: 1600,
        label: "Circuit Breaker · Filter 1",
        alt: "A deep notch in the Morph 12 filter response over the spectrum of Circuit Breaker, with Sub Anchor at the right.",
      },
      {
        src: "/media/tract-form/gallery/07-space.webp",
        width: 2560,
        height: 1600,
        label: "Snow Choir · Space",
        alt: "Snow Choir’s Crystal Space page shows the timing of the echoes alongside ensemble, phaser and output controls.",
      },
      {
        src: "/media/tract-form/gallery/08-library.webp",
        width: 2560,
        height: 1600,
        label: "Factory library",
        alt: "Mirage FM selected in the library of 100 sounds, with tabs for bass, riffs, arpeggios, melodies and more.",
      },
    ],
  },
  bench: {
    video: session(
      "bench",
      "Watch it split",
      "modular effects with a twisting band of blue fins",
      "Compare the dry and processed parts of a break. Hear the drum transients separate from the tone and noise, the middle of a Reese hit a pedal and a parallel bus fold the chords."
    ),
    gallery: [
      {
        src: "/media/bench/gallery/01-live-session-stn.webp",
        width: 2560,
        height: 1440,
        label: "In Live · STN",
        alt: "Backplane in Ableton Live 12 on the break track: the stem's waveform with the automation lanes for macros 5 and 2 (Balance and Chirp), under the Backplane window on its Split page",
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
        alt: "Backplane in Ableton Live 12 on the chords track: the stem's waveform with the automation lanes for macros 2 and 4 (Pedal and Morph), under the Backplane window on its LUT Lab page",
      },
    ],
  },
  "pole-field": {
    video: session(
      "pole-field",
      "Watch it morph",
      "morphing filterbank with a pink wave of metal fins",
      "Compare dry and filtered phrases. A Reese moves through the Phase Razor cube, a held chord shifts slowly and Flange Jaw colours a pair of open fifths."
    ),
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
  cutline: {
    video: session(
      "cutline",
      "Watch it play",
      "drum machine with a ring of blue metal fins",
      "Bring up the ghost hits in Darkstep, pitch the Electro kick and roll the Ragga pattern on the play pad. The riff stays put as the kits switch beneath it."
    ),
    gallery: [
      {
        src: "/media/cutline/gallery/01-live-session-grid.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Darkstep",
        alt: "Cutline in Ableton Live 12 on a MIDI track with no notes, its Density lane ramping up to bar 9 and its Swing lane rising from bar 11, over the Darkstep grid playing at Density 92% on the Groove page",
      },
      {
        src: "/media/cutline/gallery/02-grid-darkstep.webp",
        width: 2560,
        height: 1598,
        label: "Grid · Darkstep",
        alt: "The Darkstep grid at Density 100% and Swing 0%: every hit drawn at its time and velocity, Core, Groove and Detail by shade, and the Groove page’s Density ladder below at 25 hits a bar",
      },
      {
        src: "/media/cutline/gallery/03-kit-kick.webp",
        width: 2560,
        height: 1598,
        label: "Kit · Electro kick",
        alt: "Electro’s kick on the Kit station with Zap at 100 and Drive at 61: the Oscillator engine drawn as it sounds, a spectrogram of the next hit under its pitch line, beside Pitch, Decay, Sweep and Sweep Time, the last two marked M5",
      },
      {
        src: "/media/cutline/gallery/04-play-roll.webp",
        width: 2560,
        height: 1598,
        label: "PLAY · Roll",
        alt: "Ragga with the PLAY pad holding Roll on the snare: the roll’s notes lit on the grid where they land, the pad’s zones (1/8 to 1/32 across, kick, snare and hat up) and audition pads for all eight lanes",
      },
      {
        src: "/media/cutline/gallery/05-grid-up-close.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Grid up close",
        alt: "The grid up close on Darkstep at Density 100%: the wordmark and preset, scenes A to D, the Core, Groove and Detail brush, lane names with their notes and pockets, mute and solo, bar 1 and the start of bar 2 with every hit at its real time, and the stations below",
      },
      {
        src: "/media/cutline/gallery/06-kit-up-close.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Kit up close",
        alt: "The Kit station up close on Electro with Zap at 100: the kick’s spectrogram from 50 Hz to 10 kHz over 5 ms to 1 s with its pitch line and two handles, beside Pitch, Decay, Sweep, Sweep Time, Level, Wave, FM, Click and Pan",
      },
      {
        src: "/media/cutline/gallery/07-play-pad-drop.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "PLAY · Drop",
        alt: "The PLAY pad up close playing Drop on Ragga, its puck in the No Kick column at High-pass: Silence, Kick, Kick + Snare and No Kick across, Low-pass to High-pass up, beside the audition pads",
      },
      {
        src: "/media/cutline/gallery/08-live-session-play.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Ragga",
        alt: "Cutline in Ableton Live 12 playing Ragga, its pad touch, program, X and Y lanes stepping the PLAY pad through its moves, as Roll plays the snare and the roll’s notes light on the grid",
      },
    ],
  },
  vitrelith: {
    video: session(
      "vitrelith",
      "Watch it ring",
      "physical modelling synth with a pink wave of metal fins",
      "Hear how dispersion changes a steel string, how the VPM index hardens a clav attack and how a vowel shifts under a held chord. The strings return around the choir."
    ),
    gallery: [
      {
        src: "/media/vitrelith/gallery/01-rose-crystal-ep.webp",
        width: 2560,
        height: 1600,
        label: "Rose Crystal EP",
        alt: "The mallet exciter plays a plucked string and glass plate in parallel. The lower panel shows the Cross Phase waveform and controls.",
      },
      {
        src: "/media/vitrelith/gallery/02-glossy-vpm-clav-exciter.webp",
        width: 2560,
        height: 1600,
        label: "Glossy VPM Clav",
        alt: "The Click exciter drives the hollow wood body. The VPM Fold waveform shows the changing shape of the clav attack.",
      },
      {
        src: "/media/vitrelith/gallery/03-steel-tension-arp-waveguide.webp",
        width: 2560,
        height: 1600,
        label: "Steel Tension Arp",
        alt: "The Resonator page shows a plucked string feeding a steel sheet in series, with partials at 62% dispersion and 24% damping.",
      },
      {
        src: "/media/vitrelith/gallery/04-breath-formant-choir-formant-skirt.webp",
        width: 2560,
        height: 1600,
        label: "Breath Formant Choir",
        alt: "The Breath exciter drives an open bore into a glass plate. The Body·Form page shows the three vowel peaks and filter response.",
      },
      {
        src: "/media/vitrelith/gallery/05-vpm-index-and-fold.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "VPM Fold waveform",
        alt: "The Exciter page up close: the VPM Fold waveform at VPM 6.00x, Index 100 % and Fold 81 %, over the Burst, Noise Hz, N Skirt, VPM FB and VPM Dir values, with VPM Index at 85 % beside Force, Hardness and VPM Ratio",
      },
      {
        src: "/media/vitrelith/gallery/06-waveguide-dispersion.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Waveguide partials",
        alt: "The Resonator page up close: the Pluck String's partials as bars at Dispersion 100 %, Damp 41 % and Nonlin 34 %, beside Dispersion at 90 %, WG Damp at 41 % and the Coupling, WG Level and Body values",
      },
      {
        src: "/media/vitrelith/gallery/07-formant-vowel-and-shift.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Formant skirt",
        alt: "The Body·Form page up close: the formant skirt's three peaks, the Warm LP 24 curve and their sum from 20 Hz to 20 kHz, beside Formant Mix 78 %, Vowel 62 %, Form Shift −5.0 st and Skirt 72 %",
      },
      {
        src: "/media/vitrelith/gallery/08-cyber-cello-motion.webp",
        width: 2560,
        height: 1600,
        label: "Cyber Cello MPE",
        alt: "A bowed string drives a hollow wood body. The Motion panel shows a sine wave synced to one bar and the timing controls.",
      },
    ],
  },
  conduit: {
    video: session(
      "conduit",
      "Watch it carve",
      "cross-track mixing effect with a spiral of green fins",
      "Hear three pairs of tracks before and after processing. The sub lines up with the kick, the bass makes room for the drums and competing mids move out to the sides."
    ),
    gallery: [
      {
        src: "/media/conduit/gallery/01-live-session-lock.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Lock",
        alt: "Phase Weld in Ableton Live 12 on the Sub track, keyed by the Kick track, with the automation lanes for Macro 3 (SubCarve) and Macro 6 (Punch) beside the editor on the Sub Phase page, its radar reading LOCKED 0°",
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
        alt: "Phase Weld in Ableton Live 12 on the reese track, keyed by the Break track, with the automation lanes for Macro 1 (Magnet) and Macro 8 (Air) beside the editor on the Field page, its force-field at Attract +28 %",
      },
    ],
  },
  coriolis: {
    video: session(
      "coriolis",
      "Watch it orbit",
      "modulation effects with a spiral of violet fins",
      "Hear a dry Reese, then follow the moving notches of the phaser. Three nodes feed into each other on open fifths and Slow Orbit Halo stretches short chords into swells."
    ),
    gallery: [
      {
        src: "/media/coriolis/gallery/01-live-session-phaser.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Phaser-DDL Neuro Split",
        alt: "Orbit Tension in Ableton Live 12 on the reese track: the Morph and Swirl automation lanes, and the Phaser-DDL Neuro Split editor on its Node C page with the orb at 59 % · 50 % and delays of 318 / 212 ms",
      },
      {
        src: "/media/coriolis/gallery/02-phaser-ddl-morph.webp",
        width: 2560,
        height: 1596,
        label: "Node C · Phaser-DDL Neuro Split",
        alt: "Phaser-DDL Neuro Split on the Node C page in the Dual topology: Morph at 85 % and Swirl at 62 %, the orb in the Orbital Morph Arena at 61 % · 62 %, and the six-stage Phaser-DDL draws three notches with delays of 316 / 211 ms",
      },
      {
        src: "/media/coriolis/gallery/03-cross-fb-cavity.webp",
        width: 2560,
        height: 1596,
        label: "Node A · Cross-FB Acid Cavity",
        alt: "Cross-FB Acid Cavity on the Node A page in the Cross topology: the Tunable Cavity's three resonances at 483 / 1440 / 14568 Hz, with Scale at 85 % and Peak at 95 %",
      },
      {
        src: "/media/coriolis/gallery/04-non-lin-halo-suction.webp",
        width: 2560,
        height: 1596,
        label: "Node B · Slow Orbit Halo",
        alt: "Slow Orbit Halo on the Node B page with Spring armed: the Non-Lin Halo at Reverse Suction, its envelope swelling toward the end of the window, with Contour at +90 % and Size at 80 %",
      },
      {
        src: "/media/coriolis/gallery/05-orbital-morph-arena.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Orbital Morph Arena · Phaser-DDL Neuro Split",
        alt: "Detail of the Orbital Morph Arena: Phaser-DDL on nodes A and C, nodes B and D muted, and the orb at 70 % · 67 % above the Node A to Routing stations",
      },
      {
        src: "/media/coriolis/gallery/06-tunable-cavity-response.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Tunable Cavity · Cross-FB Acid Cavity",
        alt: "Detail of the Tunable Cavity response: resonances at 310 / 924 / 9352 Hz, with Scale at 82 % and Peak at 97 %, below the Node C to Output stations",
      },
      {
        src: "/media/coriolis/gallery/07-halo-gated-slam.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Gated Slam · Slow Orbit Halo",
        alt: "Detail of the Non-Lin Halo at Gated Slam: the envelope falls away from 100 % at the start of the window, with Contour at −60 % and Size at 88 %",
      },
      {
        src: "/media/coriolis/gallery/08-live-session-halo.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Slow Orbit Halo",
        alt: "Orbit Tension in Ableton Live 12 on the stabs track: the Node B Feedback and Node B Rate lanes, which the Non-Lin Halo shows as Contour and Size, and the Slow Orbit Halo editor on its Node B page at Reverse Suction with Contour at +90 %",
      },
    ],
  },
  "torus-glide": {
    video: session(
      "torus-glide",
      "Watch it glide",
      "pitch glide synth with a spiral of turquoise fins",
      "Hear the bells keep climbing as a choir bends across the pad. A rising organ takes over and carries the spiral against a steady beat."
    ),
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
    video: session(
      "strike-body",
      "Watch it hit",
      "percussion synth with a ring of pink metal fins",
      "Start with the crack of a snare, tighten the attack with Steel Snap, then let the metal ring. Listen for the snare and anvil trading accents in the final bars."
    ),
    gallery: [
      {
        src: "/media/strike-body/gallery/01-live-session-snare.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Snare",
        alt: "Strike Body in Ableton Live 12 on the Neuro Snare track, with automation lanes for Strike Body Macro 4 and Macro 7 (its Punch and Tail macros) above the Clap on 4 and Hat 8ths clips, and the Neuro Crack 185Hz editor on the Body page",
      },
      {
        src: "/media/strike-body/gallery/02-the-drop-neuro-crack.webp",
        width: 2560,
        height: 1598,
        label: "Body · Neuro Crack",
        alt: "Neuro Crack 185Hz on the Body page: the hit as a heat map of frequency over time with the body’s falling pitch drawn on it, the first 12 ms of sum, body, shell and wire lined up, and the Warm Sine pitch-drop curve beside the Body, Decay, Drop, Drop Time, Drop Curve, Level, FM and FM Ratio values, with the Punch macro at 95 and Tail at 54",
      },
      {
        src: "/media/strike-body/gallery/03-punch-steel-snap.webp",
        width: 2560,
        height: 1598,
        label: "Punch · Steel Snap",
        alt: "Steel Snap on the Punch page: the hit’s heat map above the Disperse · scoop page, with its group-delay and scoop curves and the Disperse, Corner, Scoop, Punch and Smack values, and the Snap macro at 55 and Smack at 75 in the macro bar",
      },
      {
        src: "/media/strike-body/gallery/04-shell-kirchhoff-anvil.webp",
        width: 2560,
        height: 1598,
        label: "Shell · Kirchhoff Anvil",
        alt: "Kirchhoff Anvil Hit on the Shell page: a Kirchhoff Plate struck with a Metal Hammer, its 24 modes drawn as bars by level and frequency from a root of 304 Hz beside the Tune, Decay, Strike, Tension, Stretch, Hi Damp, Spread and Level values, with the Ring macro at 31 and Metal at 87",
      },
      {
        src: "/media/strike-body/gallery/05-lined-up-first-12-ms.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Lined up · first 12 ms",
        alt: "The right of the hit picture up close for Neuro Crack 185Hz: sum, body, shell and wire over the first 12 ms with Lock at 57 %, under the top bar’s preset name, CPU and Mutate readouts and above the Shell to Output stations",
      },
      {
        src: "/media/strike-body/gallery/06-disperse-and-scoop.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Disperse and scoop",
        alt: "The Punch page up close for Steel Snap: a group-delay curve and a scoop curve beside Disperse at 54 %, Corner at 460 Hz, Scoop at +42 %, Punch and Smack, above the Steel, Grit, Smack, Tail and Room macros with Smack at 75",
      },
      {
        src: "/media/strike-body/gallery/07-plate-modes.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Plate modes",
        alt: "The Shell page up close for Kirchhoff Anvil Hit: the Modes plot of a plate’s 24 modes from a root of 304 Hz D#4 beside the Tune, Decay, Strike, Tension, Stretch, Hi Damp, Spread and Level values, above the Choke, Metal, Thin, Grit and Room macros with Metal at 87",
      },
      {
        src: "/media/strike-body/gallery/08-live-session-metal.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Anvil",
        alt: "Kirchhoff Anvil Hit in Ableton Live 12 on the Anvil track, with automation lanes for Strike Body Macro 5 and Macro 3 (its Metal and Ring macros) above the Backbeat snare and Hat 8ths clips, and the editor on the Shell page",
      },
    ],
  },
  vernier: {
    video: session(
      "vernier",
      "Watch it sample",
      "sampler synth with a twisting band of blue fins",
      "Slow the converter clock on a break, move the sample start under a chord and bend the bass with the z-plane filter. The slices and bass lock together in the last phrase."
    ),
    gallery: [
      {
        src: "/media/vernier/gallery/01-live-session-crystal-field.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Crystal Field",
        alt: "Kymogram in Ableton Live 12 on the Crystal Field track: a clip of held chords with the automation lane for Kymogram's Start, and the editor on the Source page",
      },
      {
        src: "/media/vernier/gallery/02-crystal-field-wavescan.webp",
        width: 2560,
        height: 1598,
        label: "Crystal Field",
        alt: "Crystal Field on the Source page: Crystal Pad's scan table drawn as stacked frames with frame 39 of 64 lit, the two-cycle view of that frame, Wavescan play mode, Start at 75 % with LFO 1 on it, and 8 of 12 voices sounding",
      },
      {
        src: "/media/vernier/gallery/03-steel-snarl-z-plane-filter.webp",
        width: 2560,
        height: 1598,
        label: "Steel Snarl",
        alt: "Steel Snarl on the Filter page: the 12-pole Neuro Snarl model with Morph at 100 % and Frequency at 75 %, its response with a tall resonant peak between 1 and 2 kHz over the spectrum, and the z-plane card's map of its poles and zeros, playing the Acid Harmonic scan table in Mono",
      },
      {
        src: "/media/vernier/gallery/04-twelve-bit-rollers-converter.webp",
        width: 2560,
        height: 1598,
        label: "Twelve Bit Rollers",
        alt: "Twelve Bit Rollers on the Converter page: the Jungle Break cut into 16 slices from C4 with slice 4 lit, the converter at 6.0 kHz and 11 bits with Hold interpolation and no output filter, its step plot and preamp curve, and the converter card's held staircase",
      },
      {
        src: "/media/vernier/gallery/05-scan-table-caliper.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Scan table",
        alt: "The Source page up close for Crystal Field: Crystal Pad's scan table as stacked frames with frame 39 of 64 lit and the caliper under it marking the window, above the station strip and the two-cycle view of the frame",
      },
      {
        src: "/media/vernier/gallery/06-z-plane-pole-map.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Pole map",
        alt: "The Filter page up close for Steel Snarl: the z-plane card's map of the Neuro Snarl model's poles and zeros beside its response, above the Morph tape at 100 % and the Frequency tape at 75 %",
      },
      {
        src: "/media/vernier/gallery/07-converter-staircase.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Converter staircase",
        alt: "The Converter page up close for Twelve Bit Rollers: the converter card's held staircase at 6.0 kHz and 9 bits, the step plot with no output filter, the preamp curve, and the Clock and Bits tapes at 6.00 kHz and 8.7-bit",
      },
      {
        src: "/media/vernier/gallery/08-live-session-twelve-bit-rollers.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Twelve Bit Rollers",
        alt: "Kymogram in Ableton Live 12 on the Twelve Bit Rollers track: a clip of slice notes with the automation lanes for Kymogram's Clock and Bits, and the editor on the Converter page",
      },
    ],
  },
  lineage: {
    video: session(
      "lineage",
      "Watch it print",
      "Reese synth with a twisting band of green fins",
      "Pull the oscillators apart, freeze a bass print into a glassy tone and fold the riff into sharper harmonics. Listen for the bass voice changing every two bars."
    ),
    gallery: [
      {
        src: "/media/lineage/gallery/01-live-session-reese.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Reese",
        alt: "Subprint in Ableton Live 12 on the Bristol Chest Roller track: the bass line’s MIDI clip with the automation lanes for macro 1 (Open) and macro 6 (Detune) drawn across it, and the plug-in window on the Core page",
      },
      {
        src: "/media/lineage/gallery/02-core-bristol-chest-roller.webp",
        width: 2560,
        height: 1596,
        label: "Core · Bristol Chest Roller",
        alt: "Bristol Chest Roller on the Core page: the Sculpt terrain on the stage, the Strata card waiting for a print, and the Analog Reese core’s wave drawn over faint phase-shifted copies for its detuned voices, beside the core tone, unison, detune, motion, width and glide values",
      },
      {
        src: "/media/lineage/gallery/03-drive-west-fold-iron-fang.webp",
        width: 2560,
        height: 1596,
        label: "Drive · West Fold Iron Fang",
        alt: "West Fold Iron Fang on the Drive page: the Sculpt terrain on the stage, the Strata card waiting for a print, and the West Fold transfer curve as it plays, over its resting curve and the straight line it bends, beside the drive, asymmetry, post drive, post tone, output and ceiling values",
      },
      {
        src: "/media/lineage/gallery/04-strata-glass-freeze.webp",
        width: 2560,
        height: 1596,
        label: "Strata · Glass Freeze",
        alt: "Glass Freeze on the Strata page’s Grain tab in Freeze mode: the Strata world on the stage, the Strata card reading Gen 2 · G1 · 2b with Gen Mix at 55 %, and the two-bar print’s waveform beside the start, length, window, reverse, stretch, overlap, spray and grain pan values",
      },
      {
        src: "/media/lineage/gallery/05-core-reese.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Analog Reese core",
        alt: "The Analog Reese core up close for Bristol Chest Roller: the oscillator wave with core tone 45 %, unison 65 %, detune 18.0 ct, motion 100 %, width 60 % and glide 30.0 ms",
      },
      {
        src: "/media/lineage/gallery/06-west-fold-transfer.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "West Fold transfer",
        alt: "The Drive page up close for West Fold Iron Fang: the West Fold transfer curve with drive 50 %, asymmetry 0 %, post drive 0 %, post tone 0 %, output −1.3 dB and ceiling −0.3 dB",
      },
      {
        src: "/media/lineage/gallery/07-freeze-grains.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Freeze grains",
        alt: "The Freeze grain page up close for Glass Freeze: the print’s waveform with the grain window over it, start position 36 %, length 115 ms, window 50 %, reverse 0 %, stretch 0.00×, overlap 3.0×, spray 18 % and grain pan 30 %",
      },
      {
        src: "/media/lineage/gallery/08-live-session-strata.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Strata",
        alt: "Subprint in Ableton Live 12 on the Glass Freeze track: a clip of held notes with the automation lanes for macro 1 (Vowel) and macro 4 (Cloud), and the plug-in window on the Strata page",
      },
    ],
  },
  datum: {
    video: session(
      "datum",
      "Watch it hit",
      "kick synth with a ring of green metal fins",
      "Hear the pitch drop just after the beater hits. Compare the click of Neuro Core 52, the bite of Asym Bitten and the longer ring of Birch 22 Studio against one bass line."
    ),
    gallery: [
      {
        src: "/media/datum/gallery/01-live-session-neuro.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Neuro",
        alt: "Kick Stencil in Ableton Live 12 with the Neuro Core 52 preset, a MIDI clip of kick notes and automation lanes for the Click and Boom macros",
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
        alt: "Kick Stencil in Ableton Live 12 with the Birch 22 Studio preset, a MIDI clip of kick notes and automation lanes for the Click and Boom macros",
      },
    ],
  },
  halide: {
    video: session(
      "halide",
      "Watch it play",
      "wavetable and FM synth with a violet wave of metal fins",
      "Scan a wavetable under a chord, deepen the through-zero FM on the chimes and open the filter on an acid line. Hear the chimes against the bass riff in the final bars."
    ),
    gallery: [
      {
        src: "/media/halide/gallery/01-live-session-wave.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Wavetable",
        alt: "Nitride in Ableton Live 12 on the Crystalline Horizon track: a MIDI clip of pad chords, with the automation lanes for its Wave Pos and Warp",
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
        alt: "Nitride in Ableton Live 12 on the Diode Acid track: a MIDI clip of a bass figure, with the automation lanes for its Filter 1 Cutoff and Shaper Drive",
      },
    ],
  },
  continuum: {
    video: session(
      "continuum",
      "Watch it resolve",
      "spectral harmony effect with a gold wave of metal fins",
      "Compare the dry and processed phrases as partials slide into a chord. Each echo of a stab changes pitch, then a single melody spreads into staggered voices."
    ),
    gallery: [
      {
        src: "/media/continuum/gallery/01-live-session-chord-snap.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Chord Snap",
        alt: "Resolvent in Ableton Live 12 on the Chords track: the Held Chords clip with the automation lanes for Morph and Macro 2, Slide, and the editor on Chord Snap with Morph at 100 %",
      },
      {
        src: "/media/continuum/gallery/02-chord-snap-glide.webp",
        width: 2560,
        height: 1598,
        label: "Chord Snap",
        alt: "Chord Snap on the Glide page with Morph at 100 %: the Field's partial threads pulled onto the lanes of F major 7 above the five station plates, over the pitch-in to pitch-played staircase and the Morph, Glide 40.0 ms, Reach 1.4 st and Focus 40 % values",
      },
      {
        src: "/media/continuum/gallery/03-chord-echo-echo.webp",
        width: 2560,
        height: 1598,
        label: "Chord Echo",
        alt: "Chord Echo on the Echo page with the target on F minor 9 and Morph at 0: the Field's stabs and their repeats, over the Repeats chart of each echo's level, tilt and pitch, beside Echo and Feedback at 55 %, Resolve at 100 % and Ping-Pong at 40 %",
      },
      {
        src: "/media/continuum/gallery/04-strummed-glass-stack.webp",
        width: 2560,
        height: 1598,
        label: "Strummed Glass",
        alt: "Strummed Glass on the Stack page with the target on F minor's scale: Seventh 64 % at Register +1 Oct, one partial on F5 with its voices G#6, C7 and D#7 coming in one after another, beside Stack 64 %, Spread 85 %, Bloom 40.0 ms and Strum 90.0 ms",
      },
      {
        src: "/media/continuum/gallery/05-field-and-glide-values.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "The Field",
        alt: "The Field up close on Chord Snap: each partial drawn as a thread over the last three seconds, standing on the lanes of F major 7, with the Root F, Reach 1.4 st, Guard 110 Hz and Morph handles above the note strip and the Target, Stack, Echo and Output plates",
      },
      {
        src: "/media/continuum/gallery/06-echo-repeats-and-values.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Repeats chart",
        alt: "The Echo page up close: the Repeats chart, a bar for each repeat's lows and a mark for its highs, tagged L and R as they bounce, beside Echo 55 %, Feedback 55 %, Resolve 100 %, Echo Tilt −3.0 dB, Ping-Pong 40 % and Duck 10 %, with the Bounce macro at 78",
      },
      {
        src: "/media/continuum/gallery/07-stack-voices-and-voicing.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Stack voices",
        alt: "The Stack page up close: Seventh 61 % with the Seventh voicing and Register +1 Oct, and one partial on F5 with its three voices an octave up, G#6, C7 and D#7, each coming in after the last, with the Strum macro at 69",
      },
      {
        src: "/media/continuum/gallery/08-live-session-chord-echo.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Chord Echo",
        alt: "Resolvent in Ableton Live 12 on the Stabs track: the Chord Stabs clip with the automation lanes for Macro 2, Repeats, and Macro 6, Bounce, and the editor on Chord Echo with the target on F minor 9",
      },
    ],
  },
  "prism-vein": {
    video: session(
      "prism-vein",
      "Watch it colour",
      "chord resonator with a fan of turquoise metal fins",
      "Listen for chord tones ringing out of the bass. Compare the dry chords with a spectral freeze and a comb filter on each note, then hear MIDI chords guide the resonators."
    ),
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
  recoil: {
    video: session(
      "recoil",
      "Watch it fuse",
      "rhythm-to-pitch instrument with a ring of red metal fins",
      "Hear individual hits speed up until they become a growl. A drum break becomes a pitched line, then the grain start shifts before the rising tone meets the beat."
    ),
    gallery: [
      {
        src: "/media/recoil/gallery/01-live-session-break.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Break",
        alt: "Hitglide in Ableton Live 12 on the Break track: a jungle break clip with the automation lanes for Macro 2 and Ballistic Dynamics, and the Trajectory page in the plug-in window",
      },
      {
        src: "/media/recoil/gallery/02-break-fusion-trajectory.webp",
        width: 2560,
        height: 1596,
        label: "Break Fusion",
        alt: "Break Fusion on the Trajectory page: 84 hits speeding up from 11.5 Hz past the 30 Hz fusion line to A2, with Whip at 100 and Dynamics at -50 %",
      },
      {
        src: "/media/recoil/gallery/03-neuro-f2-drop-fusion.webp",
        width: 2560,
        height: 1596,
        label: "Neuro F2 Drop",
        alt: "Neuro F2 Drop on the Fusion page at G#2: the Growl carrier's harmonics over the LR4 mono sub split, sub octave -1 Oct, with the Pitch, Carrier, Sub and Split values",
      },
      {
        src: "/media/recoil/gallery/04-liquid-rise-capture.webp",
        width: 2560,
        height: 1596,
        label: "Liquid Rise",
        alt: "Liquid Rise on the Capture page: the live captured hit with its PSOLA window, Offset at 34.6 ms and Window at 185 %",
      },
      {
        src: "/media/recoil/gallery/05-rate-trajectory-dynamics.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Rate trajectory",
        alt: "The Trajectory page up close: the rate trajectory bending up past the 30 Hz fusion horizon to its plateau, beside the Curve, Dynamics, Apex, Pitch, Start Hz, Thresh and Int BPM values",
      },
      {
        src: "/media/recoil/gallery/06-sub-split-carrier.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "Mono sub split",
        alt: "The Fusion page up close: the carrier's harmonics at F2 over the LR4 mono sub split, beside the Pitch, Fine, Carrier, Sub, Split and Glide values",
      },
      {
        src: "/media/recoil/gallery/07-psola-window.webp",
        width: 1920,
        height: 1080,
        detail: true,
        label: "PSOLA window",
        alt: "The Capture page up close: the live captured hit with the PSOLA window narrowed to 90 % at a 34.6 ms offset, beside the Pitch, Climb, Glide and Thresh values",
      },
      {
        src: "/media/recoil/gallery/08-live-session-drop.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Hits",
        alt: "Hitglide in Ableton Live 12 on the Hits track: a snare and rim clip with the stepped Target Pitch automation lane, and the Fusion page at F2 in the plug-in window",
      },
    ],
  },
  valence: {
    video: session(
      "valence",
      "Watch it bloom",
      "polyphonic synth with a red wave of metal fins",
      "Spread a stack of saws across a chord, shift the vowel of a drifting choir and change the balance between two filters. The lead rises above the wide chords."
    ),
    gallery: [
      {
        src: "/media/valence/gallery/01-live-session-cathedral.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Cathedral",
        alt: "HBA-2X9 in Ableton Live 12 on the Saw Stack Cathedral track: its clip of F minor chords, one per bar, with the automation lanes for its Swarm and Motion macros drawn across it, and the plug-in window on its Filter 1 page",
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
        alt: "HBA-2X9 in Ableton Live 12 on the Split Horizon Lead track: a clip of a lead line, with the automation lanes for its Split and Motion macros",
      },
    ],
  },
  tessera: {
    video: session(
      "tessera",
      "Watch the terrain",
      "granular synth with a fan of green metal fins",
      "Move from an airy choir to the snarl of Fracture Roller. Listen for the short, scattered notes of Micro Crystal Loom weaving through the choir at the end."
    ),
    gallery: [
      {
        src: "/media/tessera/gallery/01-live-session-glacial-choir.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Glacial Choir",
        alt: "Delaunay in Ableton Live 12 on the Glacial Choir track: a clip of held chords, with the automation lanes for its Formant and Air macros",
      },
      {
        src: "/media/tessera/gallery/02-voronoi-terrain-glass-choir.webp",
        width: 2560,
        height: 1596,
        label: "Glacial Choir",
        alt: "Glacial Choir on the Terrain page: the Glass Choir soundscape's 96 Voronoi cells with the cursor at X 88 % inside its radius ring, the Silk grain window at 145 ms and 24 grains, the LP 12 sculpt curve over the spectrum, and the Formant macro at 60",
      },
      {
        src: "/media/tessera/gallery/03-terrain-orbit-detail.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Terrain and orbit",
        alt: "The Terrain page up close for Glacial Choir: the circle orbit path beside the Cursor X, Cursor Y, Radius, Orbit Depth, Orbit Rate, Pitch Lock and Cell Level values, under the LP 12 sculpt curve at 18.0 kHz",
      },
      {
        src: "/media/tessera/gallery/04-cloud-grains-micro-crystal-loom.webp",
        width: 2560,
        height: 1596,
        label: "Micro Crystal Loom",
        alt: "Micro Crystal Loom on the Grain page: the Pluck Harp soundscape's cells lit around the cursor, the Cloud engine's C2 window at 68 ms and 8.0x overlap, the Shimmer Interval on Oct + 5th, which pitches grains an octave up and a fifth up in turn, and the Micro macro at 100",
      },
      {
        src: "/media/tessera/gallery/05-grain-window-detail.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Grain window",
        alt: "The Grain page up close for Micro Crystal Loom: the C2 window drawn over the grain waveform at 70 ms and 8.0x overlap, beside the Size, Density, Smooth, Shimmer, Spread, Attack Snap, Jitter and Reverse values",
      },
      {
        src: "/media/tessera/gallery/06-ladder-filter-fracture-roller.webp",
        width: 2560,
        height: 1596,
        label: "Fracture Roller",
        alt: "Fracture Roller on the Filter page: the Reese Morph soundscape at 87 Hz with Prism grains, the Ladder 12 response with a tall resonant peak over the spectrum, warmth at 95 %, and the Snarl macro at 100",
      },
      {
        src: "/media/tessera/gallery/07-filter-response-detail.webp",
        detail: true,
        width: 1920,
        height: 1080,
        label: "Ladder 12 response",
        alt: "The Filter page up close for Fracture Roller: the Ladder 12 response with its resonant peak and the Sub Split line over the spectrum, beside the Cutoff, Resonance, Shape, Env Amt, Key Track, Warmth, Sub Level and Sub Split values",
      },
      {
        src: "/media/tessera/gallery/08-live-session-fracture-roller.webp",
        width: 2560,
        height: 1440,
        label: "In Live · Fracture Roller",
        alt: "Delaunay in Ableton Live 12 on the Fracture Roller track: a clip of a roller bass line in F, with the automation lanes for its Snarl and Terrain macros",
      },
    ],
  },
};
