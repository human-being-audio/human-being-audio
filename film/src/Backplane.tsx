import { Audio, Video } from "@remotion/media";
import type { CSSProperties } from "react";
import {
  AbsoluteFill,
  Img,
  Sequence,
  staticFile,
  useCurrentFrame,
} from "remotion";
import { Brand, face, mono, paper } from "./Design";
import data from "./backplane.json";
import {
  Card,
  FULL,
  Shots,
  Words,
  between,
  bg,
  dim,
  fr,
  show,
  type Label,
  type Look,
  type Shot,
  type Title,
} from "./liveFilm";

const blue = "#36b4f7";
const teal = "#35d6a4";
const amber = "#f79a3c";
const rule = "#3a3b42";
const { at, said, bar } = data;
const {
  title: T,
  setup: G,
  lanes: L,
  air: A,
  dirt: D,
  floor: F,
  phone: P,
  sing: S,
  end: E,
} = data.chapters;
export const backplaneFrames = fr(data.length);
const file = (f: string) => staticFile("bp/" + f);
const look: Look = { file, accent: blue };
const bars = (n: number) => n * bar;

// ---- picture ---------------------------------------------------------------------------------------------------
// Framings of the editor, as left, top and width in its own points.
const split: [number, number, number] = [0, 52, 1000];
const levels: [number, number, number] = [360, 100, 920];
const rows: [number, number, number] = [20, 236, 940];
const curve: [number, number, number] = [360, 440, 640];
const laneB = [40, 321, 1200, 32] as const;
const three = said.what3;

const shots: Shot[] = [
  // the loop: dry, all of it driven, then the hits left out
  {
    t: 0,
    src: "drums-live",
    cam: [
      [2.6, ...FULL.live],
      [5.4, 600, 330, 1320],
    ],
  },
  {
    t: 14.5,
    src: "drums-editor",
    from: 14.5,
    cam: [[14.5, ...rows]],
    rings: [{ from: 16.8, to: 19.6, box: [...laneB] }],
  },
  // what it does
  { t: T, src: "plate-title" },
  { t: 30.8, src: "plate-whole" },
  { t: 40.2, src: "plate-split" },
  { t: 50.0, src: "start-editor", from: 38, cam: [[50, ...split]] },
  { t: three[13], src: "start-editor", from: 46.25, cam: [[50, ...split]] },
  { t: three[23], src: "start-editor", from: 49.36, cam: [[50, ...split]] },
  { t: three[37], src: "start-editor", from: 53.03, cam: [[50, ...split]] },
  { t: 65.2, src: "plate-back" },
  // set it up
  { t: G, src: "plate-title", from: 3.6 },
  {
    t: G + 2.8,
    src: "start-live",
    from: 1.6,
    cam: [
      [G + 3.2, ...FULL.live],
      [G + 4.4, 0, 34, 760],
      [G + 7.0, 0, 34, 760],
      [G + 8.2, ...FULL.live],
    ],
    pointer: [
      { t: G + 3.6, x: 640, y: 420 },
      { t: G + 4.6, x: 232, y: 72, click: true },
      { t: G + 6.0, x: 232, y: 72 },
      { t: G + 7.0, x: 246, y: 170, click: true },
      { t: G + 7.22, x: 246, y: 170, click: true },
    ],
  },
  {
    t: at.start2 - 0.2,
    src: "loop-editor",
    hold: true,
    cam: [
      [at.start2, ...FULL.editor],
      [at.start2 + 1.4, 0, 40, 900],
    ],
    rings: [
      {
        from: at.start2 + 0.7,
        to: at.start2 + 3.0,
        box: [18, 64, 222, 28],
      },
      {
        from: at.start2 + 3.4,
        to: at.start2 + 5.7,
        box: [18, 64, 36, 28],
      },
      {
        from: at.start2 + 5.9,
        to: at.start2 + 8.2,
        box: [534, 112, 292, 22],
      },
    ],
  },
  {
    t: L,
    src: "loop-editor",
    cam: [
      [L + 2.6, 0, 40, 1240],
      [L + 4.6, ...levels],
    ],
    rings: [
      { from: at.start3 + 0.2, to: at.start3 + 2.3, box: [38, 281, 1204, 114] },
    ],
    pointer: [
      { t: L + 3.4, x: 900, y: 470 },
      { t: L + bars(4), x: 1217, y: 298, click: true },
      { t: L + bars(8) - 0.7, x: 1217, y: 298 },
      { t: L + bars(8), x: 1217, y: 337, click: true },
      { t: L + bars(12) - 0.7, x: 1217, y: 337 },
      { t: L + bars(12), x: 1217, y: 376, click: true },
      { t: L + bars(12) + 1.2, x: 1217, y: 376 },
    ],
  },
  {
    t: at.start6 - 0.2,
    src: "start-editor",
    from: 18.9,
    cam: [
      [at.start6 - 0.2, 0, 40, 1240],
      [at.start6 + 1.6, 0, 256, 860],
    ],
    pointer: [
      { t: at.start6 - 0.1, x: 700, y: 560 },
      { t: at.start6 + 0.72, x: 150, y: 337, click: true },
    ],
  },
  {
    t: at.start6 + 1.25,
    src: "start-editor",
    from: 20.3,
    hold: true,
    cam: [
      [at.start6 - 0.2, 0, 40, 1240],
      [at.start6 + 1.6, 0, 256, 860],
    ],
    rings: [
      {
        from: at.start6 + 2.0,
        to: at.start6 + 3.6,
        box: [262, 321, 310, 32],
      },
      {
        from: at.start6 + 2.35,
        to: at.start6 + 3.6,
        box: [608, 321, 310, 32],
      },
    ],
  },
  {
    t: at.start6 + 3.7,
    src: "start-editor",
    from: 20.33,
    cam: [[at.start6 + 3.7, 0, 256, 860]],
    pointer: [
      { t: at.start6 + 3.6, x: 210, y: 576 },
      { t: at.start6 + 3.8, x: 210, y: 576, click: true },
      { t: at.start6 + 5.6, x: 120, y: 530 },
    ],
  },
  // one: the loop you can't unmix
  { t: A, src: "plate-macro1" },
  {
    t: A + 3,
    src: "loop-live",
    from: bars(16) + 3,
    cam: [
      [A + 3.4, ...FULL.live],
      [A + 7.6, 400, 120, 1520],
    ],
  },
  {
    t: A + 8.9,
    src: "loop-editor",
    from: bars(16) + 8.9,
    cam: [
      [A + 9, ...FULL.editor],
      [A + 10.6, ...levels],
      [A + 14.8, ...levels],
      [A + 16, ...FULL.editor],
      [A + 23.4, ...FULL.editor],
      [A + 24.6, ...levels],
      [A + 34, ...levels],
      [A + 35.4, ...FULL.editor],
    ],
    rings: [
      { from: A + 10.9, to: A + 14.4, box: [1070, 365, 48, 22], color: teal },
      { from: A + 24.9, to: A + 28.4, box: [1070, 326, 48, 22], color: paper },
      { from: A + 30.4, to: A + 34, box: [1070, 326, 48, 22], color: paper },
    ],
  },
  {
    t: at.loop6 - 0.3,
    src: "loop-editor",
    from: bars(16) + at.loop6 - 0.3 - A,
    cam: [
      [at.loop6 + 0.6, ...FULL.editor],
      [at.loop6 + 2.4, 390, 424, 676],
    ],
    rings: [
      { from: at.loop6 + 2.7, to: at.loop6 + 8.4, box: [918, 484, 146, 48] },
    ],
  },
  // two: dirt without losing the hits
  { t: D, src: "plate-macro2" },
  {
    t: D + 3,
    src: "drums-live",
    from: 3,
    cam: [
      [D + 3, ...FULL.live],
      [D + 6, 400, 120, 1520],
    ],
  },
  {
    t: D + bars(4),
    src: "drums-editor",
    from: 0,
    cam: [
      [D + 8.6, ...FULL.editor],
      [D + 10.4, 20, 80, 1000],
    ],
    rings: [
      { from: D + 10.6, to: D + 13, box: [258, 282, 664, 112], color: amber },
      { from: D + 20.8, to: D + 25.4, box: [258, 321, 664, 32] },
    ],
    pointer: [
      { t: D + 20.2, x: 700, y: 460 },
      { t: D + bars(16), x: 360, y: 337, click: true },
      { t: D + bars(16) + 1.4, x: 360, y: 337 },
    ],
  },
  {
    t: D + 25.8,
    src: "drums-live",
    from: 25.8 - bars(4),
    cam: [
      [D + 26, 400, 120, 1520],
      [D + 30, ...FULL.live],
    ],
  },
  {
    t: at.drums5 - 0.2,
    src: "drums-live",
    from: at.drums5 - 0.2 - D - bars(4),
    shade: 0.975,
  },
  {
    t: at.drums6 - 0.3,
    src: "drums-editor",
    from: at.drums6 - 0.3 - D - bars(4),
    cam: [
      [at.drums6, ...FULL.editor],
      [at.drums6 + 1.8, ...levels],
    ],
    rings: [
      {
        from: at.drums6 + 2.6,
        to: at.drums6 + 6.8,
        box: [1070, 286, 48, 104],
      },
    ],
  },
  // three: a bass that keeps its floor
  { t: F, src: "plate-macro3" },
  {
    t: F + 3,
    src: "bass-live",
    from: 3,
    cam: [
      [F + 3, ...FULL.live],
      [F + 6, 400, 120, 1520],
    ],
  },
  {
    t: F + bars(4),
    src: "bass-editor",
    from: 0,
    cam: [
      [F + 8, ...FULL.editor],
      [F + 10.6, 0, 100, 1240],
    ],
  },
  {
    t: F + bars(16),
    src: "bass-editor",
    from: bars(4),
    cam: [
      [F + bars(16), 0, 100, 1240],
      [at.bass3 + 0.6, 0, 100, 1240],
      [at.bass3 + 1.6, 0, 40, 1100],
      [at.bass3 + 5.0, 0, 40, 1100],
      [at.bass3 + 6.4, 20, 80, 1000],
      [F + bars(24) + 0.4, 20, 80, 1000],
      [F + bars(24) + 2, 0, 100, 1240],
    ],
    rings: [
      { from: at.bass3 + 1.1, to: at.bass3 + 2.9, box: [114, 64, 70, 28] },
      { from: at.bass3 + 3.3, to: at.bass3 + 5.2, box: [918, 542, 146, 50] },
      { from: at.bass3 + 5.4, to: at.bass3 + 9.2, box: [40, 282, 880, 32] },
    ],
    pointer: [
      { t: at.bass3 + 7.2, x: 700, y: 460 },
      { t: F + bars(24), x: 360, y: 298, click: true },
      { t: F + bars(24) + 1.2, x: 360, y: 298 },
    ],
  },
  {
    t: F + bars(32),
    src: "bass-live",
    from: bars(20),
    cam: [
      [F + bars(32) + 1, ...FULL.live],
      [F + bars(32) + 9, 300, 80, 1620],
    ],
  },
  // four: a bass a phone can play
  { t: P, src: "plate-macro4" },
  {
    t: P + 3,
    src: "deep-live",
    from: 3,
    cam: [
      [P + 3, ...FULL.live],
      [P + 6, 400, 120, 1520],
    ],
  },
  { t: P + bars(4), src: "deep-editor", from: 0 },
  { t: P + 10.6, src: "deep-editor", from: 5, shade: 0.985 },
  {
    t: at.deep4 - 0.3,
    src: "deep-editor",
    from: 0,
    cam: [
      [at.deep4 - 0.3, ...FULL.editor],
      [at.deep4 + 1.2, ...split],
    ],
    rings: [
      { from: at.deep4 + 0.4, to: at.deep4 + 2.9, box: [184, 64, 64, 28] },
      { from: at.deep4 + 3.8, to: at.deep4 + 5.2, box: [262, 321, 310, 32] },
    ],
  },
  {
    t: at.deep4 + 5.3,
    src: "deep-editor",
    from: 4.45,
    cam: [
      [at.deep4 + 5.3, ...split],
      [at.deep4 + 7.0, ...FULL.editor],
    ],
    pointer: [
      { t: at.deep4 + 5.4, x: 620, y: 520 },
      { t: at.deep4 + 6.35, x: 817, y: 434, click: true },
      { t: at.deep4 + 7.1, x: 817, y: 434 },
    ],
  },
  {
    t: at.deep4 + 7.6,
    src: "deep-editor",
    from: at.deep4 + 7.6 - (P + 33.6 - data.bend),
    cam: [
      [at.deep4 + 7.6, ...FULL.editor],
      [at.deep4 + 9.2, ...curve],
      [P + 38.6, ...curve],
      [P + 40.2, ...FULL.editor],
    ],
  },
  {
    t: at.deep7 - 0.3,
    src: "deep-editor",
    from: at.deep7 - 0.3 - (P + 33.6 - data.bend),
    shade: 0.985,
  },
  // one more: the drums play a tune
  { t: S, src: "plate-macro5" },
  { t: S + 3, src: "song-editor", from: 3, cam: [[S + 3, 0, 40, 1240]] },
  {
    t: at.song2 - 0.2,
    src: "song-live",
    from: 0,
    hold: true,
    cam: [
      [at.song2, ...FULL.live],
      [at.song2 + 1.6, 1400, 130, 520],
    ],
    rings: [
      { from: at.song2 + 0.4, to: at.song2 + 1.7, box: [1621, 226, 92, 100] },
      { from: at.song2 + 1.8, to: at.song2 + 3.0, box: [1716, 276, 72, 17] },
      { from: at.song2 + 3.1, to: at.song2 + 5.2, box: [1716, 293, 72, 17] },
    ],
  },
  {
    t: at.song3 - 0.2,
    src: "start-editor",
    from: 20.9,
    cam: [
      [at.song3, 0, 256, 860],
      [at.song3 + 1.4, 0, 330, 640],
    ],
    rings: [
      { from: at.song3 + 1.5, to: at.song3 + 3.2, box: [76, 365, 112, 20] },
    ],
  },
  {
    t: at.song3 + 3.3,
    src: "song-editor",
    from: bars(4) + 0.3,
    hold: true,
    cam: [
      [at.song3 + 3.3, 0, 300, 860],
      [at.song3 + 6, 0, 330, 800],
    ],
    rings: [
      { from: at.song3 + 3.5, to: at.song3 + 5.6, box: [54, 565, 200, 24] },
      { from: at.song3 + 6.6, to: at.song3 + 8.6, box: [40, 321, 224, 32] },
    ],
  },
  {
    t: S + bars(16),
    src: "song-live",
    from: bars(4),
    cam: [
      [S + bars(16) + 1, ...FULL.live],
      [S + bars(16) + 5, 0, 50, 1330],
    ],
  },
  {
    t: S + bars(20),
    src: "song-editor",
    from: bars(8),
    cam: [
      [S + bars(20), 0, 40, 1240],
      [S + bars(20) + 4, 0, 270, 900],
    ],
  },
  {
    t: S + bars(24),
    src: "song-live",
    from: bars(12),
    cam: [
      [S + bars(24) + 1, ...FULL.live],
      [S + bars(24) + 8, 0, 40, 1500],
    ],
  },
  { t: S + bars(34), src: "song-editor", from: bars(22) },
  { t: S + bars(37), src: "song-live", from: bars(25) },
  // four things to remember
  { t: E - 0.2, src: "song-live", from: bars(12), shade: 0.94 },
  { t: at.end2 - 1.2, src: "plate-end" },
];

// ---- words -----------------------------------------------------------------------------------------------------
const from = (
  a: number,
  b: number,
  tag: string,
  text: string,
  color?: string,
): Label => ({ a, b, tag, text, color });
const labels: Label[] = [
  from(three[0], three[13] - 0.1, "Split: STN", "By character"),
  from(three[13], three[23] - 0.1, "Split: 3-Band", "By pitch"),
  from(three[23], three[37] - 0.1, "Split: M/S + Sub", "Sub, middle and sides"),
  from(three[37], 65.1, "Split: Parallel", "Three copies"),
  from(at.what4 + 1.2, G - 0.3, "No effects loaded", "What goes in comes out"),
  from(
    at.start1 + 5.3,
    at.start2 - 0.3,
    "Step 1",
    "Put it on the track you want to change",
  ),
  from(at.start2 + 0.8, L - 0.3, "Step 2", "Choose a split"),
  from(L + bars(4) + 0.3, L + bars(8) - 0.2, "Lane A", "The steady tones"),
  from(L + bars(8) + 0.2, L + bars(12) - 0.2, "Lane B", "The hits", paper),
  from(L + bars(12) + 0.2, L + bars(16) - 0.1, "Lane C", "The air", teal),
  from(at.start6 + 4.0, A - 0.2, "Step 3", "Eleven effects, or Bypass"),
  from(A + 10.9, at.loop3 - 0.4, "Noise lane, gain", "Down 18 dB", teal),
  from(A + 25.0, at.loop5 - 0.2, "Hits lane, gain", "Up 6 dB", paper),
  from(
    at.loop6 + 2.8,
    at.loop6 + 8.6,
    "Split Focus",
    "Decides what counts as a hit",
  ),
  from(
    D + bars(8) + 1.2,
    at.drums3 - 0.2,
    "Pedal Drive, twice, on every lane",
    "Loud, dirty, flat",
    amber,
  ),
  from(
    D + bars(16) + 0.6,
    at.drums5 - 0.4,
    "Hits lane on Bypass",
    "Dirt around the hits",
  ),
  from(
    at.drums6 + 2.6,
    F - 0.4,
    "Lane gain, −24 to +12 dB",
    "Match the level, then judge",
  ),
  from(
    F + bars(32) + 1.4,
    P - 0.6,
    "Sub lane on Bypass",
    "The filter moves, the floor stays",
  ),
  from(
    P + 2.9,
    P + 9.2,
    "Headphones on for this one",
    "Pure low end, nothing above it",
  ),
  from(
    at.deep4 + 3.7,
    at.deep4 + 5.5,
    "Lane B, slot 1",
    "LUT-ADAA is the waveshaper",
  ),
  from(P + 34.0, at.deep7 - 0.4, "LUT Lab", "Bend the line, add overtones"),
  from(
    at.song2 + 1.9,
    at.song3 - 0.3,
    "Notes track, MIDI To",
    "Drum loop, then Backplane",
  ),
  from(
    S + bars(16) + 2.6,
    S + bars(23),
    "Schumann PLL on the hits lane",
    "The drums play the tune",
  ),
  from(S + bars(24) + 1, S + bars(37), "Drum loop, pad, bass", "No lead synth"),
];

const cards: Title[] = [
  [G, "Getting started", "Set it up in Live"],
  [A, "Problem one", "The loop you can’t unmix"],
  [D, "Problem two", "Dirt without losing the hits"],
  [F, "Problem three", "A bass that keeps its floor"],
  [P, "Problem four", "A bass a phone can play"],
  [S, "And one more", "Make the drums play a tune"],
];

// ---- measured pictures -----------------------------------------------------------------------------------------
const note = (size: number, color = dim): CSSProperties => ({
  ...mono(size),
  color,
  textTransform: "none",
  whiteSpace: "nowrap",
});

/** Peaks above and below a middle line, as one closed shape. */
const wave = (values: number[], w: number, h: number) => {
  const step = w / (values.length - 1);
  const top = values.map(
    (v, i) => `${(i * step).toFixed(1)} ${(h / 2 - (v * h) / 2).toFixed(1)}`,
  );
  const low = values
    .map(
      (v, i) => `${(i * step).toFixed(1)} ${(h / 2 + (v * h) / 2).toFixed(1)}`,
    )
    .reverse();
  return `M${top.join("L")}L${low.join("L")}Z`;
};

const hookSeconds = 22.4;
const hookWave = wave(
  data.hits.slice(0, hookSeconds * 60).map((v) => Math.min(1, v * 1.1)),
  1700,
  250,
);
const Hook = ({ t }: { t: number }) => {
  const parts = [
    { a: 0, b: bars(4), color: paper, name: "The loop" },
    { a: bars(4), b: bars(12), color: amber, name: "All of it distorted" },
    { a: bars(12), b: bars(16), color: blue, name: "Hits left alone" },
  ];
  const x = (s: number) => (s / hookSeconds) * 1700;
  return (
    <AbsoluteFill style={{ opacity: show(t, 0.9, 22.9, 0.5) }}>
      <AbsoluteFill
        style={{
          background:
            "linear-gradient(0deg,#050506fe 0%,#050506f8 36%,#050506aa 46%,transparent 60%)",
        }}
      />
      <svg
        viewBox="0 0 1920 1080"
        style={{ position: "absolute", inset: 0, width: 1920 }}
      >
        <defs>
          {parts.map((p) => (
            <clipPath id={p.name} key={p.name}>
              <rect
                x={x(p.a)}
                y={-20}
                width={Math.max(0, x(Math.min(t, p.b)) - x(p.a))}
                height={300}
              />
            </clipPath>
          ))}
        </defs>
        <g transform="translate(110 748)">
          <path d={hookWave} fill="#24252b" />
          {parts.map((p) => (
            <path
              key={p.name}
              d={hookWave}
              fill={p.color}
              clipPath={`url(#${CSS.escape(p.name)})`}
            />
          ))}
        </g>
      </svg>
      {parts.map((p) => (
        <div
          key={p.name}
          style={{
            position: "absolute",
            left: 110 + x(p.a),
            top: 690,
            ...note(23, p.color),
            opacity: between(t, p.a + 0.3, p.a + 0.7),
          }}
        >
          {p.name}
        </div>
      ))}
    </AbsoluteFill>
  );
};

type Move = { name: string; db: number; color: string };
const Readout = ({
  t,
  a,
  b,
  title,
  moves,
}: {
  t: number;
  a: number;
  b: number;
  title: string;
  moves: Move[];
}) => {
  const o = show(t, a, b, 0.35);
  if (o <= 0) return null;
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <AbsoluteFill
        style={{
          background:
            "linear-gradient(0deg,#050506fe 0%,#050506f6 30%,#050506aa 42%,transparent 56%)",
        }}
      />
      <div
        style={{ position: "absolute", left: 110, bottom: 306, ...note(23) }}
      >
        {title}
      </div>
      {moves.map((m, i) => {
        const g = between(t, a + 0.2 + i * 0.35, a + 0.9 + i * 0.35);
        const w = Math.max(4, Math.abs(m.db) * 38 * g);
        return (
          <div
            key={m.name}
            style={{
              position: "absolute",
              left: 110,
              right: 110,
              bottom: 176 - i * 104,
              height: 84,
              opacity: g,
            }}
          >
            <div
              style={{
                ...face(58, 650, 90),
                color: paper,
                position: "absolute",
                top: 14,
                whiteSpace: "nowrap",
              }}
            >
              {m.name}
            </div>
            <div
              style={{
                position: "absolute",
                left: 1130,
                top: 0,
                width: 2,
                height: 84,
                background: rule,
              }}
            />
            <div
              style={{
                position: "absolute",
                left: m.db < 0 ? 1130 - w : 1132,
                width: w,
                top: 14,
                height: 56,
                borderRadius: 4,
                background: m.color,
              }}
            />
            <div
              style={{
                ...face(58, 690, 90),
                color: paper,
                position: "absolute",
                left: m.db < 0 ? 1160 : 1160 + w,
                top: 14,
                whiteSpace: "nowrap",
              }}
            >
              {m.db > 0 ? "+" : m.db < 0 ? "−" : ""}
              {Math.abs(m.db).toFixed(1)} dB
            </div>
          </div>
        );
      })}
    </AbsoluteFill>
  );
};

const loudest = Math.max(...Object.values(data.shapes).flat());
const Punch = ({ t }: { t: number }) => {
  const a = at.drums5;
  const o = show(t, a, at.drums6 - 0.35, 0.4);
  if (o <= 0) return null;
  const all = [
    { key: "dry", name: "The loop", color: paper, when: a + 0.2 },
    {
      key: "all",
      name: "All of it distorted",
      color: amber,
      when: at["drums5.1"],
    },
    { key: "kept", name: "Hits left alone", color: blue, when: at["drums5.2"] },
  ] as const;
  const now = all.filter((r) => t >= r.when).length - 1;
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <div style={{ position: "absolute", left: 130, top: 74, ...note(24) }}>
        How far each hit stands above what follows it, measured from Live’s
        output
      </div>
      {all.map((r, i) => {
        const g = between(t, r.when, r.when + 0.9);
        return (
          <div
            key={r.key}
            style={{
              position: "absolute",
              left: 130,
              top: 168 + i * 292,
              opacity: between(t, r.when, r.when + 0.3) * (i === now ? 1 : 0.6),
            }}
          >
            <svg width={1080} height={236} viewBox="0 0 1080 236">
              <line y1={118} y2={118} x2={1080} stroke={rule} strokeWidth={2} />
              <path
                d={wave(
                  data.shapes[r.key].map((v) => v / loudest),
                  1080,
                  236,
                )}
                fill={r.color}
                style={{ clipPath: `inset(0 ${100 - 100 * g}% 0 0)` }}
              />
            </svg>
            <div style={{ position: "absolute", left: 1160, top: 26 }}>
              <div style={note(25, r.color)}>{r.name}</div>
              <div
                style={{
                  ...face(118, 700, 86),
                  color: paper,
                  marginTop: 24,
                  whiteSpace: "nowrap",
                }}
              >
                {(data.punch[r.key] * between(t, r.when, r.when + 0.7)).toFixed(
                  1,
                )}{" "}
                dB
              </div>
            </div>
          </div>
        );
      })}
    </AbsoluteFill>
  );
};

// The bass chapter plays bars of its take more than once: [film second, take second, colour] for each stretch.
const stretches = [
  { a: 0, b: bars(4), take: 0, color: paper },
  { a: bars(4), b: bars(8), take: 0, color: paper },
  { a: bars(8), b: bars(16), take: bars(4), color: amber },
  { a: bars(16), b: bars(24), take: bars(4), color: amber },
  { a: bars(24), b: bars(32), take: bars(12), color: blue },
];
const Floor = ({ t }: { t: number }) => {
  const s = t - F;
  const o = Math.max(
    show(t, F + bars(8) - 0.4, at.bass3 - 0.2, 0.4),
    show(t, F + bars(24) + 1.4, F + bars(32), 0.4),
  );
  if (o <= 0) return null;
  // eight bars across, so each half of the comparison fills the width
  const first = s < bars(20) ? bars(8) : bars(24);
  const shown = stretches.filter(
    (p) => p.a < first + bars(12) && p.b > first - bars(4) && p.a <= s,
  );
  const x = (v: number) => ((v - first + bars(4)) / bars(12)) * 1700;
  const y = (level: number) => 250 - ((Math.max(-62, level) + 62) / 44) * 250;
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <AbsoluteFill
        style={{
          background:
            "linear-gradient(0deg,#050506fe 0%,#050506f8 34%,#050506aa 44%,transparent 58%)",
        }}
      />
      <div style={{ position: "absolute", left: 110, top: 690, ...note(23) }}>
        Level below 75 Hz, measured from Live’s output
      </div>
      <svg
        viewBox="0 0 1920 1080"
        style={{ position: "absolute", inset: 0, width: 1920 }}
      >
        <clipPath id="floor">
          <rect x={-6} y={-20} width={1712} height={300} />
        </clipPath>
        <g transform="translate(110 760)" clipPath="url(#floor)">
          <line y1={256} y2={256} x2={1700} stroke={rule} strokeWidth={2} />
          {shown.map((p) => {
            const steps = Math.floor((Math.min(s, p.b) - p.a) * 10);
            const points = Array.from({ length: steps + 1 }, (_, i) => {
              const v = data.floor[Math.round(p.take * 10) + i];
              return `${x(p.a + i / 10).toFixed(1)} ${y(v).toFixed(1)}`;
            });
            return points.length > 1 ? (
              <path
                key={p.a}
                d={`M${points.join("L")}`}
                fill="none"
                stroke={p.color}
                strokeWidth={8}
                strokeLinejoin="round"
                strokeLinecap="round"
              />
            ) : null;
          })}
        </g>
      </svg>
      <div
        style={{
          position: "absolute",
          right: 110,
          top: 686,
          ...note(23, s < bars(20) ? amber : blue),
          opacity: between(t, F + bars(8), F + bars(8) + 0.4),
        }}
      >
        {s < bars(20) ? "Filter on everything" : "Sub lane on Bypass"}
      </div>
    </AbsoluteFill>
  );
};

const LOW = 25,
  HIGH = 8000,
  SMALL = 300;
const Phone = ({ t }: { t: number }) => {
  const again = at.deep7 - 0.1;
  const o = Math.max(
    show(t, P + 10.8, at.deep4 - 0.2, 0.4),
    show(t, again, S - 0.2, 0.4),
  );
  if (o <= 0) return null;
  const X = 130,
    W = 1240,
    Y = 190,
    H = 640;
  const x = (hz: number) => X + (Math.log(hz / LOW) / Math.log(HIGH / LOW)) * W;
  const y = (level: number) =>
    Y + H * Math.min(1, Math.max(0, (-14 - level) / 66));
  const path = (values: number[]) =>
    values
      .map((v, i) => {
        const hz = LOW * (HIGH / LOW) ** ((i + 0.5) / values.length);
        return `${i ? "L" : "M"}${x(hz).toFixed(1)} ${y(v).toFixed(1)}`;
      })
      .join("");
  const bent = between(t, again + 0.6, again + 1.8);
  // the shutter over what a phone can't play lifts once we are back on real speakers
  const shut = 1 - between(t, P + 51.6, P + 52.6);
  const loud = t > again && shut > 0.5;
  // how loud the bent bass is above 300 Hz at this frame, from Live's output
  const pulse = loud
    ? Math.max(
        0,
        ((data.heard[Math.round((t - data.heardFrom) * 30)] ?? 0.5) - 0.5) /
          0.6,
      )
    : 0;
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <div style={{ position: "absolute", left: X, top: 74, ...note(24) }}>
        The bass, low notes on the left, measured from Live’s output
      </div>
      <svg
        viewBox="0 0 1920 1080"
        style={{ position: "absolute", inset: 0, width: 1920 }}
      >
        <defs>
          <linearGradient id="fill" x1="0" x2="0" y1="0" y2="1">
            <stop offset="0" stopColor={blue} stopOpacity={0.55} />
            <stop offset="1" stopColor={blue} stopOpacity={0.05} />
          </linearGradient>
          <clipPath id="plot">
            <rect x={X} y={Y - 10} width={W} height={H + 10} />
          </clipPath>
        </defs>
        {[50, 100, 300, 1000, 3000].map((hz) => (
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
              {hz < 1000 ? hz : `${hz / 1000}K`}
            </text>
          </g>
        ))}
        <g clipPath="url(#plot)">
          <path
            d={`${path(data.spectrum.bent)}L${x(HIGH)} ${Y + H}L${x(LOW)} ${Y + H}Z`}
            fill="url(#fill)"
            opacity={bent * (loud ? 0.45 + 0.55 * pulse : 1)}
          />
          <path
            d={path(data.spectrum.bent)}
            fill="none"
            stroke={blue}
            strokeWidth={7}
            strokeLinejoin="round"
            opacity={bent}
          />
          <path
            d={path(data.spectrum.dry)}
            fill="none"
            stroke={paper}
            strokeWidth={7}
            strokeLinejoin="round"
            opacity={1 - 0.65 * bent}
          />
        </g>
        <rect
          x={X}
          y={Y - 10}
          width={x(SMALL) - X}
          height={H + 10}
          fill="#0c0d10"
          opacity={0.92 * shut * (t < again ? between(t, P + 11.4, P + 12) : 1)}
        />
        <line
          x1={X}
          x2={X + W}
          y1={Y + H}
          y2={Y + H}
          stroke={rule}
          strokeWidth={2}
        />
        <g transform="translate(1500 230)">
          <rect
            width={270}
            height={540}
            rx={40}
            fill="#0d0e12"
            stroke="#4a4c55"
            strokeWidth={5}
          />
          <rect x={95} y={24} width={80} height={16} rx={8} fill="#24262d" />
          {[0, 1, 2, 3, 4, 5, 6].map((i) => (
            <circle
              key={i}
              cx={84 + i * 17}
              cy={510}
              r={4}
              fill={loud ? blue : "#3a3c44"}
            />
          ))}
          {[60, 100, 140].map((r, i) => (
            <path
              key={r}
              d={`M${135 - r * 0.7} ${290 + r * 0.35}A${r} ${r} 0 0 1 ${135 + r * 0.7} ${290 + r * 0.35}`}
              fill="none"
              stroke={blue}
              strokeWidth={9}
              strokeLinecap="round"
              opacity={
                0.08 + 0.92 * Math.max(0, Math.min(1, pulse * 1.6 - i * 0.3))
              }
            />
          ))}
        </g>
      </svg>
      <div
        style={{
          position: "absolute",
          left: X + 34,
          top: Y + 250,
          width: x(SMALL) - X - 40,
          ...face(44, 640, 90),
          lineHeight: 1.05,
          color: dim,
          opacity: shut * (t < again ? between(t, P + 11.8, P + 12.4) : 1),
        }}
      >
        Too low for a phone’s speaker
      </div>
      <div
        style={{
          position: "absolute",
          left: X,
          bottom: 62,
          ...face(62, 650, 92),
          color: paper,
        }}
      >
        {t < again
          ? "On a phone, nothing is left"
          : shut > 0.5
            ? "Now there is a tune to follow"
            : "And the real low end is still there"}
      </div>
      <div
        style={{
          position: "absolute",
          right: 130,
          bottom: 72,
          ...note(19),
          opacity: shut,
        }}
      >
        Phone parts: 300 Hz and up, turned up 22 dB both times
      </div>
    </AbsoluteFill>
  );
};

const Tags = ({ t }: { t: number }) => {
  const parts = [
    { a: said.what2[6], text: "Steady", color: blue, left: 250 },
    { a: said.what2[6] + 0.25, text: "Hits", color: paper, left: 800 },
    { a: said.what2[6] + 0.5, text: "Air", color: teal, left: 1240 },
  ];
  return (
    <>
      <div
        style={{
          position: "absolute",
          left: 0,
          right: 0,
          top: 116,
          textAlign: "center",
          opacity: show(t, T + 0.9, 30.7, 0.6),
        }}
      >
        <Img src={file("logotype.svg")} style={{ width: 900 }} />
        <div
          style={{
            ...note(27, blue),
            marginTop: 30,
            opacity: between(t, at.title + 1.6, at.title + 2.4),
          }}
        >
          change one part of a sound, leave the rest
        </div>
      </div>
      {parts.map((p) => (
        <div
          key={p.text}
          style={{
            position: "absolute",
            left: p.left,
            top: 110,
            ...face(66, 660, 90),
            color: p.color,
            opacity: show(t, p.a, said.what2[13], 0.35),
          }}
        >
          {p.text}
        </div>
      ))}
      <div
        style={{
          position: "absolute",
          right: 110,
          top: 690,
          ...note(22, paper),
          opacity: show(t, 0.5, 5.4, 0.5),
        }}
      >
        Best on headphones
      </div>
      <div
        style={{
          position: "absolute",
          right: 84,
          bottom: 80,
          ...note(20),
          opacity: show(t, at.what4 + 2.6, G - 0.3, 0.4),
        }}
      >
        Within 0.2 dB, 30 Hz to 16 kHz
      </div>
    </>
  );
};

const rules = [
  {
    when: said.end1[5],
    text: "Split it the way you’d describe it",
    src: "start-editor",
    from: 38,
    crop: [0, 40, 560],
  },
  {
    when: said.end1[13],
    text: "Solo each lane first",
    src: "loop-editor",
    from: bars(4) + 1,
    crop: [960, 270, 300],
  },
  {
    when: said.end1[20],
    text: "Leave what matters on Bypass",
    src: "drums-editor",
    from: bars(12) + 1,
    crop: [30, 262, 480],
  },
  {
    when: said.end1[28],
    text: "Match your levels",
    src: "drums-editor",
    from: bars(24) + 1,
    crop: [1030, 272, 240],
  },
];
const Recap = ({ t }: { t: number }) => {
  const o = show(t, at.end1 - 0.6, at.end2 - 0.8, 0.5);
  if (o <= 0) return null;
  return (
    <AbsoluteFill style={{ opacity: o }}>
      {rules.map((r, i) => {
        const lit = between(t, r.when - 0.1, r.when + 0.4);
        const zoom = 400 / r.crop[2];
        return (
          <div
            key={r.text}
            style={{
              position: "absolute",
              left: 120,
              top: 66 + i * 242,
              opacity: 0.16 + 0.84 * lit,
              transform: `translateX(${-18 * (1 - lit)}px)`,
            }}
          >
            <div
              style={{
                position: "relative",
                width: 400,
                height: 216,
                overflow: "hidden",
                borderRadius: 12,
                boxShadow: `0 0 0 ${2 + lit}px ${lit > 0.5 ? blue : "#26272d"}`,
              }}
            >
              <Sequence from={fr(at.end1 - 0.6)} layout="none">
                <Video
                  muted
                  src={file(`${r.src}.mp4`)}
                  trimBefore={fr(r.from)}
                  style={{
                    position: "absolute",
                    width: 1280 * zoom,
                    height: 800 * zoom,
                    left: -r.crop[0] * zoom,
                    top: -r.crop[1] * zoom,
                    maxWidth: "none",
                  }}
                />
              </Sequence>
            </div>
            <div
              style={{
                position: "absolute",
                left: 470,
                top: 38,
                whiteSpace: "nowrap",
              }}
            >
              <div style={note(24, blue)}>{i + 1}</div>
              <div
                style={{ ...face(74, 660, 90), color: paper, marginTop: 22 }}
              >
                {r.text}
              </div>
            </div>
          </div>
        );
      })}
    </AbsoluteFill>
  );
};

const Close = ({ t }: { t: number }) => {
  const a = at.end2 - 0.4;
  const o =
    between(t, a, a + 1) *
    between(t, data.length - 1.5, data.length - 0.2, 1, 0);
  const center: CSSProperties = {
    position: "absolute",
    left: 0,
    right: 0,
    display: "flex",
    justifyContent: "center",
  };
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <AbsoluteFill
        style={{
          background:
            "linear-gradient(180deg,#040506ee 0%,#040506b0 40%,transparent 62%)",
        }}
      />
      <div style={{ ...center, top: 74 }}>
        <Img src={file("logotype.svg")} style={{ width: 800 }} />
      </div>
      <div style={{ ...center, top: 254, opacity: between(t, a + 1.2, a + 2) }}>
        <Brand size={36} />
      </div>
      <div
        style={{
          ...center,
          top: 332,
          ...note(24, blue),
          opacity: between(t, a + 2.2, a + 3),
        }}
      >
        humanbeingaudio.com
      </div>
      <div
        style={{
          ...center,
          bottom: 44,
          ...note(16, "#8a8b92"),
          opacity: between(t, a + 2.8, a + 3.6),
        }}
      >
        Backplane 1.2.2, recorded in Ableton Live 12. Synthetic narration. The
        streams follow Backplane’s own split of the drum loop.
      </div>
    </AbsoluteFill>
  );
};

const Overlay = () => {
  const t = useCurrentFrame() / 30;
  return (
    <>
      <Hook t={t} />
      <Tags t={t} />
      <Readout
        t={t}
        a={at.loop3 - 0.1}
        b={at.loop4 - 0.2}
        title="Noise lane down 18 dB, measured from Live’s output"
        moves={[
          { name: "Cymbals", db: data.moved.air.cymbals, color: teal },
          { name: "Hits", db: data.moved.air.hits, color: paper },
        ]}
      />
      <Readout
        t={t}
        a={A + bars(24) + 1.4}
        b={A + bars(29) + 0.4}
        title="Hits lane down 18 dB"
        moves={[
          { name: "Hits", db: data.moved.gone.hits, color: paper },
          { name: "In between", db: data.moved.gone.between, color: teal },
        ]}
      />
      <Punch t={t} />
      <Floor t={t} />
      <Phone t={t} />
      <Words t={t} labels={labels} look={look} />
      <Card t={t} cards={cards} look={look} />
      <Recap t={t} />
      <Close t={t} />
      <AbsoluteFill
        style={{
          background: "#000",
          opacity: between(t, data.length - 1.4, data.length - 0.3),
        }}
      />
    </>
  );
};

export const Backplane = () => (
  <AbsoluteFill style={{ background: bg }}>
    <Shots shots={shots} frames={backplaneFrames} look={look} />
    <Overlay />
    <Audio src={file("mix.wav")} />
  </AbsoluteFill>
);

export const BackplanePoster = () => (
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
      <div style={note(32, blue)}>Backplane in Ableton Live</div>
      <div
        style={{
          ...face(168, 740, 80),
          color: paper,
          marginTop: 40,
          lineHeight: 0.92,
        }}
      >
        Change one part of a sound
      </div>
    </div>
  </AbsoluteFill>
);
