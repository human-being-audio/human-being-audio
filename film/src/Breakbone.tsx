import { Audio } from "@remotion/media";
import { AbsoluteFill, Img, staticFile, useCurrentFrame } from "remotion";
import { Brand, face, mono, paper } from "./Design";
import data from "./breakbone.json";
import {
  Card,
  Close,
  FULL,
  Readout,
  Recap,
  Shots,
  Strip,
  Words,
  between,
  bg,
  dim,
  fr,
  note,
  rule,
  show,
  wave,
  type Label,
  type Look,
  type Rule,
  type Shot,
  type Title,
} from "./liveFilm";

// The plug-in's own lane colours, top to bottom.
const hue = (h: number) => `oklch(0.74 0.16 ${h})`;
const [kick, snare, ghost, hats, ride, toms, clap, room] = [
  45, 78, 56, 212, 162, 122, 328, 268,
].map(hue);
const { at, said, bar } = data;
const {
  title: T,
  setup: S,
  lanes: L,
  tune: N,
  ghosts: G,
  kicks: K,
  track: R,
  fix: X,
  play: P,
  end: E,
} = data.chapters;
export const breakboneFrames = fr(data.length);
const file = (f: string) => staticFile("bb/" + f);
const look: Look = { file, accent: kick };
const bars = (n: number) => n * bar;

// ---- picture ---------------------------------------------------------------------------------------------------
// Framings of the plug-in, as left, top and width in its own points.
type Frame = [number, number, number];
const lanes: Frame = [40, 62, 1200];
const buttons: Frame = [50, 112, 620];
const controls: Frame = [560, 420, 676];
const page: Frame = [40, 300, 888];
const upper: Frame = [40, 18, 1184];
const plugin: Frame = [600, 200, 1320]; // the plug-in as it sits in Live
const row = (n: number) => 146 + 30 * n;
const lane = (n: number): [number, number, number, number] => [
  60,
  row(n),
  1160,
  28,
];
const solo = (n: number) => ({ x: 193, y: row(n) + 15 });
const first = [918, 484, 146, 48] as const; // the page's top left control
const rescue = [1078, 542, 146, 48] as const;

const desk: Shot["cam"] = [
  [L + 0.2, ...FULL.editor],
  [L + 3.6, ...lanes],
  [at["start4.1"] - 0.5, ...lanes],
  [at["start4.1"] + 0.9, ...buttons],
  [L + bars(20), ...buttons],
  [L + bars(20) + 1.6, ...FULL.editor],
];
const routing: Shot["cam"] = [
  [at.track2, ...FULL.live],
  [said.track2[6] + 0.3, 1290, 262, 620],
];

const drawn = 1 / 30; // the plug-in shows a new solo a frame after the bar
const startFrames: Shot["cam"] = [
  [at.start2, ...FULL.live],
  [at.start2 + 1.6, ...FULL.live],
  [at.start2 + 3.0, 614, 190, 1306],
];
const wrong = { x: 973, y: 133 }; // the label the fill gets wrong
const relabel = X + bars(6) + 7.45 - bar; // the right-click, a bar into the take
const shots: Shot[] = [
  // the break, four of its drums, and the break again with three of them changed
  {
    t: 0,
    src: "hook-live",
    cam: [
      [2.0, ...FULL.live],
      [5.2, ...plugin],
    ],
  },
  {
    t: bars(4),
    src: "hook-editor",
    from: bars(4),
    cam: [[0, ...lanes]],
    rings: [0, 1, 2, 3].map((n) => ({
      from: bars(4 + 2 * n) + 0.1,
      to: bars(6 + 2 * n) - 0.05,
      box: lane(n),
      color: [kick, snare, ghost, hats][n],
    })),
  },
  {
    t: bars(12),
    src: "hook-live",
    from: bars(12),
    cam: [
      [bars(12) + 0.4, ...plugin],
      [bars(12) + 4, ...FULL.live],
    ],
  },
  // what it does
  { t: T, src: "plate-title" },
  { t: at.what1 - 0.4, src: "plate-whole" },
  { t: at.what2 - 0.2, src: "plate-split" },
  { t: at.what3 - 0.3, src: "plate-back" },
  {
    t: at.what4 - 0.2,
    src: "lanes-editor",
    from: bars(16) + 1,
    hold: true,
    cam: [
      [at.what4, ...FULL.editor],
      [S, 40, 40, 1216],
    ],
  },
  // set it up
  { t: S, src: "plate-title", from: 3.6 },
  {
    t: S + 2.8,
    src: "start-live",
    from: 1.57,
    cam: [
      [S + 2.8, ...FULL.live],
      [S + 4.2, ...FULL.live],
      [said.start1[7], 0, 0, 1920],
    ],
    rings: [
      { from: said.start1[6], to: said.start1[10], box: [1620, 119, 292, 152] },
    ],
    pointer: [
      { t: said.start1[7], x: 620, y: 480 },
      { t: said.start1[10] - 0.1, x: 246, y: 171, click: true },
      { t: S + 6.85, x: 897, y: 196, click: true },
      { t: S + 7.6, x: 897, y: 196 },
    ],
  },
  {
    t: at.start2 - 0.3,
    src: "start-live",
    from: 18.27,
    cam: startFrames,
    pointer: [
      { t: at.start2 - 0.2, x: 520, y: 420 },
      { t: at.start2 + 0.5, x: 282, y: 228, click: true },
      { t: at.start2 + 1.95, x: 1139, y: 427, click: true },
      { t: at.start2 + 2.6, x: 1139, y: 427 },
    ],
    rings: [{ from: at.start2 + 2.4, to: L - 1.5, box: [690, 266, 176, 20] }],
  },
  { t: L - 1.7, src: "start-live", from: 26.83, cam: startFrames },
  { t: L, src: "lanes-editor", cam: desk },
  {
    t: L + bars(4),
    src: "lanes-editor",
    cut: true,
    cam: desk,
    rings: [
      { from: said.start4[4], to: said.start4[8], box: [238, 104, 982, 40] },
      {
        from: said.start4[9],
        to: said.start4[14] + 0.8,
        box: [60, 144, 1160, 242],
      },
    ],
    pointer: [
      { t: at["start4.1"] + 0.4, x: 420, y: 300 },
      { t: L + bars(8), ...solo(0), click: true },
    ],
  },
  {
    t: L + bars(8),
    src: "lanes-editor",
    from: bars(4),
    cam: desk,
    pointer: [
      { t: L + bars(8), ...solo(0), click: true },
      { t: L + bars(10) - 0.8, ...solo(0) },
      { t: L + bars(10), ...solo(1), click: true },
      { t: L + bars(12) - 0.8, ...solo(1) },
      { t: L + bars(12), ...solo(2), click: true },
      { t: L + bars(14) + 1, ...solo(2) },
    ],
  },
  {
    t: L + bars(14),
    src: "lanes-editor",
    cut: true,
    from: bars(8) + drawn,
    cam: desk,
    pointer: [
      { t: L + bars(14), ...solo(2) },
      { t: L + bars(16) - 0.8, ...solo(2) },
      { t: L + bars(16), ...solo(3), click: true },
    ],
  },
  {
    t: L + bars(16),
    src: "lanes-editor",
    from: bars(10),
    cam: desk,
    pointer: [
      { t: L + bars(16), ...solo(3), click: true },
      { t: L + bars(18) - 0.9, ...solo(3) },
      { t: L + bars(18), ...solo(7), click: true },
      { t: L + bars(20) - 0.4, ...solo(7) },
      { t: L + bars(20), ...solo(7), click: true },
      { t: L + bars(20) + 0.6, ...solo(7) },
    ],
  },
  {
    t: L + bars(20),
    src: "lanes-editor",
    cut: true,
    from: bars(16) + drawn,
    cam: desk,
  },
  // one: a snare in the wrong key
  { t: N, src: "plate-macro1" },
  {
    t: N + 3,
    src: "tune-live",
    from: 3,
    cam: [
      [N + 3, ...FULL.live],
      [N + 6, ...plugin],
    ],
  },
  {
    t: at.tune1 + 3.4,
    src: "tune-editor",
    from: at.tune1 + 3.4 - N,
    shade: 0.985,
  },
  {
    t: at.tune2 - 0.1,
    src: "tune-editor",
    from: at.tune2 - 0.1 - N,
    cam: [
      [at.tune2, ...FULL.editor],
      [at.tune2 + 1.6, 420, 250, 816],
      [at.tune3 + 1.2, 420, 250, 816],
      [at.tune3 + 3.0, ...controls],
      [N + bars(21) + 0.6, ...controls],
      [N + bars(21) + 2.0, 420, 250, 816],
    ],
    rings: [
      { from: N + bars(8), to: N + bars(16), box: [790, 398, 138, 56] },
      {
        from: at["tune3.1"],
        to: N + bars(21) + 1.4,
        box: [...first],
        color: snare,
      },
    ],
  },
  { t: N + bars(22), src: "tune-editor", from: bars(22), shade: 0.985 },
  {
    t: N + bars(27) - 0.2,
    src: "tune-live",
    from: bars(27) - 0.2,
    cam: [
      [N + bars(27), ...plugin],
      [N + bars(30), ...FULL.live],
    ],
  },
  // two: ghost notes
  { t: G, src: "plate-macro2" },
  {
    t: G + 3,
    src: "ghosts-live",
    from: 3,
    cam: [
      [G + 3, ...FULL.live],
      [G + 6, ...plugin],
    ],
  },
  {
    t: at.ghost2 - 0.3,
    src: "ghosts-editor",
    from: at.ghost2 - 0.3 - G,
    cam: [
      [at.ghost2, ...FULL.editor],
      [at.ghost2 + 1.6, ...page],
      [at.ghost2 + 2.4, ...page],
      [at.ghost2 + 3.6, 344, 344, 892],
      [G + bars(16) - 1.6, 344, 344, 892],
      [G + bars(16) - 0.4, ...lanes],
    ],
    rings: [
      { from: at.ghost2 + 0.3, to: at.ghost2 + 2.2, box: [207, 399, 137, 54] },
      {
        from: at.ghost2 + 2.5,
        to: G + bars(9) + 1,
        box: [...rescue],
        color: ghost,
      },
      { from: G + bars(20), to: G + bars(26), box: lane(2), color: ghost },
    ],
  },
  // three: the kick
  { t: K, src: "plate-macro3" },
  {
    t: K + 3,
    src: "kicks-live",
    from: 3,
    cam: [
      [K + 3, ...FULL.live],
      [K + 6, ...plugin],
    ],
  },
  {
    t: at.kick2 - 0.3,
    src: "kicks-editor",
    from: at.kick2 - 0.3 - K,
    cam: [
      [at.kick2, ...FULL.editor],
      [at.kick2 + 1.8, 344, 344, 892],
    ],
    rings: [
      { from: K + bars(8) - 0.2, to: K + bars(8) + 2.6, box: [...first] },
    ],
  },
  {
    t: at.kick3 - 0.3,
    src: "kicks-editor",
    from: at.kick3 - 0.3 - K,
    shade: 0.985,
  },
  {
    t: K + bars(16),
    src: "kicks-editor",
    from: bars(16),
    cam: [
      [K + bars(16), ...FULL.editor],
      [K + bars(20) + 1, 40, 100, 1200],
    ],
    rings: [
      { from: at["kick3.1"], to: at["kick3.1"] + 3, box: lane(7), color: room },
    ],
  },
  // four: a snare with a track of its own
  { t: R, src: "plate-macro4" },
  {
    t: R + 3,
    src: "channel-live",
    from: 3,
    cam: [
      [R + 3, ...FULL.live],
      [R + 6, ...plugin],
    ],
  },
  {
    t: at.track2 - 0.2,
    src: "route-live",
    from: 0.3,
    hold: true,
    cam: routing,
  },
  { t: said.track2[11] - 1.7, src: "route-live", from: 0.3, cam: routing },
  { t: 256.4, src: "route-live", from: 7.25, cam: routing },
  { t: 257.7, src: "route-live", from: 15.4, cam: routing },
  {
    t: at.track3 - 0.4,
    src: "route-editor",
    from: 26.98 - (said.track3[2] + 0.1 - (at.track3 - 0.4)),
    cam: [
      [at.track3 - 0.3, ...FULL.editor],
      [at.track3 + 0.7, ...buttons],
    ],
    pointer: [
      { t: at.track3 - 0.2, x: 520, y: 330 },
      { t: said.track3[2] + 0.1, x: 215, y: row(1) + 15, click: true },
      { t: said.track3[2] + 2, x: 215, y: row(1) + 15 },
    ],
  },
  {
    t: at["track3.1"] - 0.2,
    src: "snare-live",
    from: at["track3.1"] - 0.2 - R - bars(8),
    cam: [
      [at["track3.1"], ...FULL.live],
      [at["track3.1"] + 2.2, ...FULL.live],
      [R + bars(16) + 0.4, 0, 758, 600],
    ],
    rings: [
      {
        from: R + bars(16),
        to: R + bars(20),
        box: [466, 896, 52, 52],
        color: snare,
      },
    ],
  },
  {
    t: R + bars(20),
    src: "snare-live",
    from: bars(20),
    cam: [[R, 0, 758, 600]],
  },
  {
    t: R + bars(22),
    src: "snare-live",
    from: bars(26),
    cam: [
      [R + bars(22), 0, 758, 600],
      [R + bars(24), ...FULL.live],
    ],
  },
  { t: R + bars(24), src: "snare-live", from: bars(24) },
  // when it's wrong
  { t: X, src: "plate-macro5" },
  {
    t: X + 3,
    src: "lanes-editor",
    from: 3,
    cam: [
      [X + 3, ...FULL.editor],
      [X + 5, ...lanes],
    ],
  },
  {
    t: X + bars(4),
    src: "lanes-editor",
    cut: true,
    from: bars(3),
    cam: [[X, ...lanes]],
    rings: [
      {
        from: X + bars(4),
        to: X + bars(6),
        box: [975, 102, 246, 284],
        color: toms,
      },
    ],
  },
  {
    t: X + bars(5),
    src: "lanes-editor",
    cut: true,
    from: bars(3),
    cam: [[X, ...lanes]],
    rings: [
      {
        from: X + bars(3),
        to: X + bars(6),
        box: [975, 102, 246, 284],
        color: toms,
      },
    ],
  },
  {
    t: X + bars(6),
    src: "fix-editor",
    cut: true,
    from: bar,
    cam: [
      [at.fix2 - 0.6, ...lanes],
      [at.fix2 + 0.3, 560, 62, 680],
      [at.fix3 + 1.0, 560, 62, 680],
      [at.fix3 + 2.4, ...lanes],
    ],
    rings: [
      {
        from: X + bars(6) + 0.4,
        to: at.fix2 - 0.6,
        box: [958, 176, 262, 28],
        color: snare,
      },
      {
        from: said.fix3[5],
        to: said.fix3[5] + 2.6,
        box: [958, 296, 262, 28],
        color: toms,
      },
    ],
    pointer: [
      { t: at.fix2 - 0.1, x: 800, y: 260 },
      { t: relabel, ...wrong, click: true },
      { t: relabel + 0.9, ...wrong },
      { t: relabel + 2.32, x: 1007, y: 301, click: true },
      { t: relabel + 3.2, x: 1007, y: 301 },
    ],
  },
  {
    t: X + bars(16),
    src: "lanes-live",
    cam: [
      [X + bars(16), ...plugin],
      [X + bars(20), ...FULL.live],
    ],
  },
  // one more: play it
  { t: P, src: "plate-macro6" },
  { t: P + 3, src: "play-editor", from: 3, cam: [[P + 3, ...upper]] },
  {
    t: at.play2 - 0.3,
    src: "play-editor",
    from: at.play2 - 0.3 - P,
    cam: [
      [at.play2 - 0.2, ...upper],
      [at.play2 + 0.8, 40, 390, 520],
    ],
    rings: [{ from: P + bars(8), to: P + bars(8) + 2, box: [96, 614, 36, 24] }],
  },
  {
    t: said.play2[7] - 0.2,
    src: "pattern-live",
    from: said.play2[7] - 0.2 - P,
    cam: [
      [said.play2[7], ...FULL.live],
      [said.play2[7] + 1.8, 300, 60, 800],
    ],
  },
  {
    t: P + bars(12),
    src: "pattern-live",
    from: bars(8),
    cam: [
      [P + bars(12), 300, 60, 800],
      [P + bars(12) + 3.4, 300, 60, 800],
      [P + bars(12) + 6, ...FULL.live],
    ],
  },
  {
    t: at.play4 - 0.2,
    src: "play-editor",
    from: at.play4 - 0.2 - P - bars(4),
    cam: [
      [at.play4, ...upper],
      [at.play4 + 1.6, 40, 200, 860],
      [P + bars(20) + 2.6, 40, 200, 860],
    ],
    rings: [
      {
        from: P + bars(20),
        to: P + bars(20) + 2.8,
        box: [206, 398, 138, 56],
        color: snare,
      },
      {
        from: P + bars(20) + 0.3,
        to: P + bars(20) + 2.8,
        box: [352, 398, 138, 56],
      },
    ],
  },
  {
    t: P + bars(22),
    src: "pattern-live",
    from: bars(18),
    cam: [
      [P + bars(22) + 1, ...FULL.live],
      [P + bars(25), 0, 0, 1700],
    ],
  },
  {
    t: at.out1 - 0.2,
    src: "play-editor",
    from: at.out1 - 0.2 - P - bars(4),
    cam: [
      [at.out1, ...upper],
      [at.out1 + 1.6, 720, 210, 520],
    ],
    rings: [
      { from: said.out1[7], to: said.out1[12] + 0.2, box: [943, 398, 134, 56] },
      { from: said.out1[13], to: E - 0.5, box: [1087, 398, 134, 56] },
    ],
  },
  { t: E, src: "pattern-live", from: bars(28), shade: 0.985 },
  { t: at.end2 - 0.6, src: "plate-end" },
];

const from = (
  a: number,
  b: number,
  tag: string,
  text: string,
  color?: string,
): Label => ({
  a,
  b,
  tag,
  text,
  color,
});
const inTune = N + bars(27);
const labels: Label[] = [
  from(
    at.what4 + 0.2,
    said.what4[9] - 0.2,
    "Nothing is uploaded",
    "It runs on your computer",
  ),
  from(said.what4[9], S - 0.2, "Breakbone 0.2.0", "Still in development"),
  from(
    L + 0.4,
    at.start4 - 0.3,
    "MIDI track, Breakbone, one break",
    "In time with your set",
  ),
  from(
    L + bars(12) + 0.4,
    L + bars(16) - 0.2,
    "S solos a lane",
    "The ghost notes",
    ghost,
  ),
  from(L + bars(18) + 0.3, L + bars(20), "S solos a lane", "The room", room),
  from(
    N + bars(8) + 0.2,
    N + bars(16) - 0.3,
    "Break Pitch: +4 semitones",
    "Now everything has moved",
  ),
  from(
    N + bars(16) + 0.1,
    at["tune3.2"] - 0.2,
    "Break Pitch: back to 0",
    "Only the snare this time",
    snare,
  ),
  from(
    N + bars(20),
    N + bars(22) - 0.2,
    "Snare Tune: +4 semitones",
    "One drum, tuned",
    snare,
  ),
  from(
    inTune + 0.2,
    G - 0.3,
    "Snare Tune: +4 semitones",
    "In the song’s key",
    snare,
  ),
  from(
    G + 3.2,
    at.ghost2 - 0.5,
    "The break as it was",
    "Buried ghost notes",
    ghost,
  ),
  from(G + bars(16), G + bars(20) - 0.1, "Ghost Rescue: off", "Without"),
  from(
    G + bars(20),
    G + bars(25),
    "Ghost Rescue: 80 %, Ghost Level: +3 dB",
    "With",
    ghost,
  ),
  from(K + 3.2, at.kick2 - 0.5, "The break as it was", "A kick with no weight"),
  from(K + bars(16) + 0.1, K + bars(20) - 0.1, "Kick Swap: off", "Without"),
  from(K + bars(20), at["kick3.1"] - 0.2, "Kick Swap: 100 %, 49 Hz", "With"),
  from(
    at["kick3.1"],
    K + bars(26),
    "The room lane is left alone",
    "Still one kit",
    room,
  ),
  from(
    said.track2[6],
    at.track3 - 0.5,
    "Audio From: Breakbone, then Main Snare. Monitor: In",
    "Give the snare a track",
    snare,
  ),
  from(
    R + bars(16) + 0.5,
    R + bars(20),
    "Live’s own Reverb, on the snare’s track",
    "Reverb on the snare only",
    snare,
  ),
  from(R + bars(20), R + bars(22), "Dry/Wet: 0 %", "Without"),
  from(R + bars(22), R + bars(26) - 0.6, "Dry/Wet: 50 %", "With", snare),
  from(
    X + bars(6) + 0.2,
    at.fix2 - 0.3,
    "Main Snare, soloed",
    "That second hit is a tom",
    snare,
  ),
  from(
    said.play2[7] + 0.4,
    at.play3 - 0.2,
    "Each note is a hit from the break",
    "A new pattern",
  ),
  from(
    at.play3,
    at.play4 - 0.4,
    "Same recording",
    "A break nobody ever played",
  ),
  from(
    P + bars(22) + 0.6,
    at.out1 - 0.5,
    "Tuned snare, ghost notes, new kick",
    "And a song around it",
  ),
];

const cards: Title[] = [
  [S, "Getting started", "Set it up in Live"],
  [N, "Problem one", "The snare fights your song"],
  [G, "Problem two", "The groove is buried"],
  [K, "Problem three", "A kick with no weight"],
  [R, "Problem four", "Reverb on one drum"],
  [X, "When it’s wrong", "Put a label right"],
  [P, "And one more", "Play the break yourself"],
];

// ---- measured pictures -----------------------------------------------------------------------------------------
const strip = wave(
  data.hits.map((v) => Math.min(1, v * 1.1)),
  1700,
  250,
);
const parts = [
  { a: 0, b: bars(4), color: paper, name: "The break" },
  { a: bars(4), b: bars(6), color: kick, name: "Kick" },
  { a: bars(6), b: bars(8), color: snare, name: "Snare" },
  { a: bars(8), b: bars(10), color: ghost, name: "Ghosts" },
  { a: bars(10), b: bars(12), color: hats, name: "Hats" },
  { a: bars(12), b: 28, color: paper, name: "Together, three drums changed" },
];

const NOTES = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
const inChords = new Set(data.tune.chords.flat());
const percent = (v: number) => `${Math.round(v * 100)} %`;
/** What the snare rings, note by note, against the notes of the chords under it. */
const Ring = ({ t }: { t: number }) => {
  const again = N + bars(22);
  const o = Math.max(
    show(t, at.tune1 + 3.5, at.tune2 - 0.1, 0.35),
    show(t, again, inTune, 0.4),
  );
  if (o <= 0) return null;
  const move = between(t, at.tune4 + 0.1, at.tune4 + 1.3);
  const later = t > again;
  const top = Math.max(...data.tune.before, ...data.tune.after);
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <div style={{ position: "absolute", left: 130, top: 78, ...note(24) }}>
        What the snare rings, note by note, measured from Live’s output
      </div>
      {NOTES.map((name, n) => {
        const v = data.tune.before[n] * (1 - move) + data.tune.after[n] * move;
        const lit = inChords.has(n);
        const h = Math.max(6, (v / top) * 540);
        return (
          <div key={name}>
            <div
              style={{
                position: "absolute",
                left: 130 + n * 139,
                top: 168,
                width: 118,
                height: 560,
                borderRadius: 10,
                background: lit ? "oklch(0.74 0.16 78 / 0.13)" : "#101115",
              }}
            />
            <div
              style={{
                position: "absolute",
                left: 130 + n * 139,
                top: 728 - h,
                width: 118,
                height: h,
                borderRadius: 10,
                background: lit ? snare : "#73757d",
              }}
            />
            <div
              style={{
                position: "absolute",
                left: 130 + n * 139,
                top: 752,
                width: 118,
                textAlign: "center",
                ...face(36, 640, 92),
                color: lit ? paper : dim,
              }}
            >
              {name}
            </div>
          </div>
        );
      })}
      <div
        style={{
          position: "absolute",
          left: 130,
          top: 826,
          ...note(23, snare),
        }}
      >
        Gold columns are the notes in the song’s chords
      </div>
      <div
        style={{
          position: "absolute",
          left: 130,
          bottom: 66,
          ...face(66, 660, 90),
          color: paper,
        }}
      >
        {move < 0.5
          ? "Loudest on B, which is in none of the chords"
          : "Loudest on F♯, which is in every chord"}
      </div>
      <div
        style={{
          position: "absolute",
          right: 130,
          top: 826,
          ...note(23),
          opacity: later ? 1 : 0,
        }}
      >
        On the chord’s notes: {percent(data.tune.fitsBefore)}
        <span style={{ color: snare, opacity: move }}>
          {" "}
          to {percent(data.tune.fitsAfter)}
        </span>
      </div>
    </AbsoluteFill>
  );
};

const LOW = 25;
const HIGH = 2000;
/** The whole break's spectrum with the old kick and the new one. */
const Weight = ({ t }: { t: number }) => {
  const o = show(t, at.kick3 - 0.2, K + bars(16) - 0.1, 0.4);
  if (o <= 0) return null;
  const [X0, W, Y, H] = [130, 1100, 170, 620];
  const x = (hz: number) =>
    X0 + (Math.log(hz / LOW) / Math.log(HIGH / LOW)) * W;
  const y = (v: number) => Y + H * Math.min(1, Math.max(0, (-24 - v) / 52));
  const path = (values: number[]) =>
    values
      .map((v, i) => {
        const hz = LOW * (HIGH / LOW) ** ((i + 0.5) / values.length);
        return `${i ? "L" : "M"}${x(hz).toFixed(1)} ${y(v).toFixed(1)}`;
      })
      .join("");
  const grow = between(t, at.kick3 + 0.8, at.kick3 + 2.0);
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <div style={{ position: "absolute", left: X0, top: 78, ...note(24) }}>
        The whole break, low notes on the left, measured from Live’s output
      </div>
      <svg
        viewBox="0 0 1920 1080"
        style={{ position: "absolute", inset: 0, width: 1920 }}
      >
        <rect
          x={X0}
          y={Y}
          width={x(60) - X0}
          height={H}
          fill="oklch(0.74 0.16 45 / 0.12)"
        />
        {[30, 60, 100, 300, 1000].map((hz) => (
          <g key={hz}>
            <line
              x1={x(hz)}
              x2={x(hz)}
              y1={Y}
              y2={Y + H}
              stroke="#1d1e23"
              strokeWidth={2}
            />
            <text
              x={x(hz)}
              y={Y + H + 44}
              fill={dim}
              textAnchor="middle"
              style={mono(20)}
            >
              {hz < 1000 ? hz : "1K"}
            </text>
          </g>
        ))}
        <clipPath id="weight">
          <rect x={X0} y={Y} width={W} height={H} />
        </clipPath>
        <g
          clipPath="url(#weight)"
          fill="none"
          strokeWidth={7}
          strokeLinejoin="round"
        >
          <path
            d={path(data.kick.curves.dry)}
            stroke={paper}
            opacity={1 - 0.45 * grow}
          />
          <path d={path(data.kick.curves.new)} stroke={kick} opacity={grow} />
        </g>
        <line
          x1={X0}
          x2={X0 + W}
          y1={Y + H}
          y2={Y + H}
          stroke={rule}
          strokeWidth={2}
        />
      </svg>
      <div
        style={{ position: "absolute", left: 1330, top: 250, opacity: grow }}
      >
        <div style={note(25, kick)}>Below 60 Hz</div>
        <div
          style={{
            ...face(150, 700, 84),
            color: paper,
            marginTop: 24,
            whiteSpace: "nowrap",
          }}
        >
          +{(data.kick.up * grow).toFixed(0)} dB
        </div>
        <div
          style={{
            ...note(23),
            marginTop: 40,
            whiteSpace: "normal",
            width: 460,
            lineHeight: 1.6,
          }}
        >
          Copper: Kick Swap on. White: the break as it was.
        </div>
      </div>
      <div
        style={{
          position: "absolute",
          left: X0,
          bottom: 66,
          ...face(66, 660, 90),
          color: paper,
        }}
      >
        A floor that wasn’t in the recording
      </div>
    </AbsoluteFill>
  );
};

const names = [
  "Kick",
  "Snare",
  "Ghosts",
  "Hats",
  "Cymbals",
  "Toms",
  "Percussion",
  "Room",
];
const colors = [kick, snare, ghost, hats, ride, toms, clap, room];
const spoken = [22, 23, 24, 26, 27, 28, 29, 30];
const Tags = ({ t }: { t: number }) => {
  const crop = show(t, said.what1[10] + 0.1, said.what1[13] + 0.5, 0.3);
  const inset = between(t, said.what1[10] + 0.1, said.what1[12] + 0.2);
  return (
    <>
      <div
        style={{
          position: "absolute",
          left: 0,
          right: 0,
          top: 84,
          textAlign: "center",
          opacity: show(t, T + 0.9, at.what1 - 0.5, 0.6),
        }}
      >
        <Img src={file("logotype.svg")} style={{ width: 900 }} />
        <div
          style={{
            ...note(27, kick),
            marginTop: 26,
            opacity: between(t, at.title + 1.6, at.title + 2.4),
          }}
        >
          change one drum, leave the rest
        </div>
      </div>
      <div
        style={{
          position: "absolute",
          left: 420 + 330 * inset,
          top: 60 + 230 * inset,
          width: 1080 - 560 * inset,
          height: 960 - 480 * inset,
          border: `4px solid ${paper}`,
          boxShadow: "0 0 0 2000px rgba(4,4,6,0.78)",
          opacity: crop,
        }}
      />
      {names.map((name, n) => (
        <div
          key={name}
          style={{
            position: "absolute",
            left: (data.spots[n]?.[0] ?? 0) * 1920 - 150,
            width: 300,
            top: 958,
            textAlign: "center",
            ...face(37, 650, 90),
            color: colors[n],
            opacity: show(
              t,
              said.what2[spoken[n]] - 0.05,
              at.what3 - 0.1,
              0.25,
            ),
          }}
        >
          {name}
        </div>
      ))}
      <div
        style={{
          position: "absolute",
          right: 110,
          top: 690,
          ...note(22, paper),
          opacity: show(t, 0.5, 5.2, 0.5),
        }}
      >
        Best on headphones
      </div>
      <AbsoluteFill
        style={{
          background:
            "linear-gradient(0deg,#040506f7 0%,#040506e0 9%,transparent 22%)",
          opacity: show(t, said.what3[13], at.what4 - 0.3, 0.4),
        }}
      />
      <div
        style={{
          position: "absolute",
          left: 0,
          right: 0,
          bottom: 60,
          textAlign: "center",
          ...note(23),
          opacity: show(t, said.what3[13], at.what4 - 0.3, 0.4),
        }}
      >
        Played back through the plug-in, the difference is 84 dB down
      </div>
    </>
  );
};

const rules: Rule[] = [
  {
    when: said.end1[5],
    text: "Solo the lanes first",
    src: "lanes-editor",
    from: bars(4) + 1,
    crop: [58, 142, 300],
  },
  {
    when: said.end1[15],
    text: "Change one drum, leave the rest",
    src: "tune-editor",
    from: bars(22),
    crop: [912, 470, 330],
  },
  {
    when: said.end1[22],
    text: "Keep some of the room",
    src: "lanes-editor",
    from: bars(12) + 0.5,
    crop: [58, 232, 300],
  },
  {
    when: said.end1[33],
    text: "Give it a track of its own",
    src: "channel-editor",
    from: bars(8),
    crop: [62, 150, 200],
  },
];

const Overlay = () => {
  const t = useCurrentFrame() / 30;
  return (
    <>
      <Strip t={t} shape={strip} seconds={27.4} parts={parts} />
      <Tags t={t} />
      <Ring t={t} />
      <Weight t={t} />
      <Readout
        t={t}
        a={at.ghost3 - 0.1}
        b={G + bars(16) - 1.4}
        title="Each lane alone, measured from Live’s output"
        moves={[
          { name: "Ghost notes", db: data.ghosts.ghosts, color: ghost },
          { name: "Main snare", db: data.ghosts.snare, color: snare },
        ]}
      />
      <Words t={t} labels={labels} look={look} />
      <Card t={t} cards={cards} look={look} />
      <Recap
        t={t}
        a={at.end1 - 0.6}
        b={at.end2 - 0.8}
        rules={rules}
        look={look}
      />
      <AbsoluteFill
        style={{
          background:
            "linear-gradient(0deg,#040506f2 0%,#040506b0 7%,transparent 17%)",
          opacity: between(t, at.end2 - 0.4, at.end2 + 0.6),
        }}
      />
      <Close
        t={t}
        a={at.end2 - 0.4}
        length={data.length}
        look={look}
        credit="Breakbone 0.2.0, in development, recorded in Ableton Live 12. Synthetic narration. The rings follow Breakbone’s own split of the break."
      />
      <AbsoluteFill
        style={{
          background: "#000",
          opacity: between(t, data.length - 1.4, data.length - 0.3),
        }}
      />
    </>
  );
};

export const Breakbone = () => (
  <AbsoluteFill style={{ background: bg }}>
    <Shots shots={shots} frames={breakboneFrames} look={look} />
    <Overlay />
    <Audio src={file("mix.wav")} />
  </AbsoluteFill>
);

export const BreakbonePoster = () => (
  <AbsoluteFill style={{ background: bg }}>
    <Img src={file("poster.png")} style={{ width: 1920 }} />
    <AbsoluteFill
      style={{
        background:
          "linear-gradient(90deg,#040506fa 0%,#040506e6 38%,#04050680 54%,transparent 76%)",
      }}
    />
    <div style={{ position: "absolute", left: 100, top: 90 }}>
      <Brand size={42} />
    </div>
    <div style={{ position: "absolute", left: 96, top: 400, width: 1150 }}>
      <div style={note(32, kick)}>Breakbone in Ableton Live</div>
      <div
        style={{
          ...face(168, 740, 80),
          color: paper,
          marginTop: 40,
          lineHeight: 0.92,
        }}
      >
        Take a drum break apart
      </div>
    </div>
  </AbsoluteFill>
);
