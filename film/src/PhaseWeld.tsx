import { Audio, Video } from "@remotion/media";
import type { CSSProperties, ReactNode } from "react";
import {
  AbsoluteFill,
  Easing,
  Freeze,
  Img,
  Sequence,
  interpolate,
  staticFile,
  useCurrentFrame,
} from "remotion";
import { Brand, face, mono, paper } from "./Design";
import data from "./phase-weld.json";

const bg = "#09090b";
const green = "#48c063";
const amber = "#f0a04b";
const dim = "#9a9ca3";
const { at, dur, events } = data;
const {
  kick: K,
  voice: V,
  break_: B,
  peers: P,
  magnet: M,
  end: E,
} = data.chapters;
const fr = (s: number) => Math.round(s * 30);
export const weldFrames = fr(data.length);
const file = (f: string) => staticFile("pw/" + f);
const ease = Easing.bezier(0.4, 0, 0.15, 1);
const clamp = { extrapolateLeft: "clamp", extrapolateRight: "clamp" } as const;
const between = (t: number, a: number, b: number, from = 0, to = 1) =>
  interpolate(t, [a, b], [from, to], { ...clamp, easing: ease });
const show = (t: number, a: number, b: number, soft = 0.3) =>
  Math.min(between(t, a, a + soft), between(t, b - soft, b, 1, 0));

// The film's own clock, in seconds. Inside a <Sequence> the frame is local, so shots pass their start along.
type Cam = [number, number, number, number]; // at, left, top, width in the source's points
type Ring = {
  from: number;
  to: number;
  box: [number, number, number, number];
  color?: string;
};
type Point = { t: number; x: number; y: number; click?: boolean };
type Shot = {
  t: number;
  src: string;
  from?: number;
  hold?: boolean;
  cam?: Cam[];
  rings?: Ring[];
  pointer?: Point[];
  shade?: number;
};

const SIZE = {
  live: [1920, 989],
  editor: [1280, 800],
  plate: [1920, 1080],
} as const;
const kindOf = (src: string) =>
  src.startsWith("plate") ? "plate" : src.endsWith("live") ? "live" : "editor";
const FULL = {
  live: [0, -45, 1920],
  editor: [-71, 0, 1422],
  plate: [0, 0, 1920],
} as const;

const follow = <K extends string>(
  t: number,
  keys: ({ t: number } & Record<K, number>)[],
  k: K,
) =>
  keys.length === 1
    ? keys[0][k]
    : interpolate(
        t,
        keys.map((p) => p.t),
        keys.map((p) => p[k]),
        { ...clamp, easing: ease },
      );

const Pointer = ({
  t,
  points,
  scale,
}: {
  t: number;
  points: Point[];
  scale: number;
}) => {
  const x = follow(t, points, "x");
  const y = follow(t, points, "y");
  const size = 46 / scale;
  return (
    <>
      {points
        .filter((p) => p.click && t >= p.t && t < p.t + 0.6)
        .map((p) => {
          const g = between(t, p.t, p.t + 0.6);
          const r = ((14 + 46 * g) / scale) * 1;
          return (
            <div
              key={p.t}
              style={{
                position: "absolute",
                left: p.x - r,
                top: p.y - r,
                width: 2 * r,
                height: 2 * r,
                borderRadius: r,
                border: `${3.5 / scale}px solid ${paper}`,
                opacity: 1 - g,
              }}
            />
          );
        })}
      <svg
        viewBox="0 0 24 24"
        style={{
          position: "absolute",
          left: x,
          top: y,
          width: size,
          height: size,
          opacity: show(
            t,
            points[0].t - 0.4,
            points[points.length - 1].t + 1.1,
          ),
          filter: "drop-shadow(0 1px 2px #000a)",
        }}
      >
        <path
          d="M1 1 L1 18 L5.6 13.8 L8.6 20.6 L11.8 19.2 L8.9 12.6 L15 12.2 Z"
          fill="#fff"
          stroke="#111"
          strokeWidth="1.2"
        />
      </svg>
    </>
  );
};

const View = ({ shot, start }: { shot: Shot; start: number }) => {
  const f = useCurrentFrame();
  const t = start + f / 30;
  const kind = kindOf(shot.src);
  const [w, h] = SIZE[kind];
  const cam: Cam[] = shot.cam ?? [[start, ...FULL[kind]]];
  const keys = cam.map(([k, x, y, width]) => ({ t: k, x, y, w: width }));
  const scale = 1920 / follow(t, keys, "w");
  const movie = (
    <Video
      muted
      src={file(`${shot.src}.mp4`)}
      trimBefore={fr(shot.from ?? 0)}
      style={{ width: w, height: h }}
    />
  );
  return (
    <AbsoluteFill
      style={{
        background: kind === "live" ? "#0c0c0d" : bg,
        overflow: "hidden",
      }}
    >
      <div
        style={{
          position: "absolute",
          width: w,
          height: h,
          transformOrigin: "0 0",
          transform: `scale(${scale}) translate(${-follow(t, keys, "x")}px, ${-follow(t, keys, "y")}px)`,
        }}
      >
        {shot.hold ? <Freeze frame={0}>{movie}</Freeze> : movie}
        {shot.rings?.map((r) => {
          const pop = between(t, r.from, r.from + 0.35);
          const pad = 6 + 18 * (1 - pop);
          return (
            <div
              key={r.from + r.box.join()}
              style={{
                position: "absolute",
                left: r.box[0] - pad,
                top: r.box[1] - pad,
                width: r.box[2] + 2 * pad,
                height: r.box[3] + 2 * pad,
                borderRadius: 9,
                border: `${3.2 / scale}px solid ${r.color ?? green}`,
                boxShadow: `0 0 ${22 / scale}px ${r.color ?? green}77`,
                opacity: show(t, r.from, r.to),
              }}
            />
          );
        })}
        {shot.pointer && <Pointer t={t} points={shot.pointer} scale={scale} />}
      </div>
      {shot.shade ? (
        <AbsoluteFill style={{ background: `rgba(6,6,8,${shot.shade})` }} />
      ) : null}
    </AbsoluteFill>
  );
};

// ---- picture ---------------------------------------------------------------------------------------------------
const field: [number, number, number] = [10, 72, 900];
const radar: [number, number, number] = [700, 64, 560];
const deck: [number, number, number] = [330, 440, 640];
const panel: [number, number, number] = [720, 200, 540];
const send = at.peer1 + 9.6;
const keyed = at.peer2 + 2.05;
const demoAt = 118.3;

const shots: Shot[] = [
  // the loop, as it is and then locked
  {
    t: 0,
    src: "kick-live",
    cam: [
      [0, 0, -45, 1920],
      [10, 0, 0, 1380],
    ],
  },
  {
    t: 13.4,
    src: "kick-editor",
    from: 13.4,
    cam: [
      [13.4, ...FULL.editor],
      [15.8, 640, 52, 640],
    ],
  },
  // what it does
  { t: 24, src: "plate-title" },
  { t: 33.4, src: "plate-duck" },
  { t: 46.2, src: "plate-key" },
  { t: 56.5, src: "plate-carve" },
  { t: 61.2, src: "plate-part" },
  { t: 65.5, src: "plate-lock" },
  { t: 74.9, src: "plate-part", from: 2 },
  // set it up
  {
    t: 78.3,
    src: "start1-live",
    from: 3,
    hold: true,
    cam: [
      [79.4, 0, -45, 1920],
      [81.6, 0, 34, 760],
    ],
    pointer: [
      { t: 80.6, x: 620, y: 480 },
      { t: 82.6, x: 262, y: 236 },
      { t: 84.2, x: 262, y: 236 },
      { t: 85.2, x: 262, y: 254 },
    ],
  },
  {
    t: 85.9,
    src: "start1-live",
    from: 4.7,
    cam: [
      [86.6, 0, 34, 760],
      [88.2, 0, -45, 1920],
    ],
    pointer: [
      { t: 86.4, x: 262, y: 254, click: true },
      { t: 86.62, x: 262, y: 254, click: true },
    ],
  },
  {
    t: 90.3,
    src: "route-live",
    from: 1.5,
    hold: true,
    cam: [
      [90.9, 0, -45, 1920],
      [93.0, 320, 560, 760],
    ],
    pointer: [
      { t: 91.4, x: 1000, y: 800 },
      { t: 93.6, x: 552, y: 832 },
    ],
    rings: [{ from: 92.6, to: 94.0, box: [470, 780, 150, 72], color: amber }],
  },
  {
    t: 94.0,
    src: "route-live",
    from: 3.93,
    cam: [[94, 320, 560, 760]],
    pointer: [
      { t: 94.02, x: 552, y: 832, click: true },
      { t: 94.6, x: 552, y: 832 },
      { t: 95.5, x: 520, y: 688 },
    ],
  },
  {
    t: 95.55,
    src: "route-live",
    from: 11.25,
    cam: [[95, 320, 560, 760]],
    pointer: [
      { t: 95.0, x: 520, y: 688 },
      { t: 96.0, x: 520, y: 688, click: true },
    ],
  },
  {
    t: 96.2,
    src: "kick2-live",
    from: 0,
    hold: true,
    cam: [
      [96.2, 150, 716, 480],
      [98.8, 170, 722, 450],
    ],
    rings: [{ from: 96.35, to: 98.7, box: [250, 786, 82, 42], color: amber }],
  },
  {
    t: 98.85,
    src: "kick2-editor",
    from: 0,
    hold: true,
    cam: [[98.85, ...field]],
  },
  {
    t: 99.3,
    src: "kick2-editor",
    from: 0,
    cam: [
      [99.3, ...field],
      [106, 0, 66, 960],
    ],
  },
  {
    t: 106.5,
    src: "demo-editor",
    from: 0.4,
    pointer: [
      { t: 106.6, x: 760, y: 220 },
      { t: 107.25, x: 624, y: 32, click: true },
    ],
  },
  {
    t: 107.35,
    src: "library-editor",
    from: 1,
    hold: true,
    cam: [
      [107.6, ...FULL.editor],
      [110, 0, 110, 1226],
    ],
    pointer: [
      { t: 109.4, x: 700, y: 560 },
      { t: 110.9, x: 962, y: 500 },
    ],
  },
  {
    t: 110.9,
    src: "library-editor",
    from: 5.43,
    cam: [[110.9, 0, 110, 1226]],
    pointer: [
      { t: 110.98, x: 962, y: 500, click: true },
      { t: 113, x: 962, y: 500 },
    ],
  },
  {
    t: 116.1,
    src: "demo-editor",
    from: 0.4,
    cam: [
      [116.3, ...FULL.editor],
      [117.4, 0, 40, 860],
    ],
    pointer: [
      { t: 116.4, x: 640, y: 300 },
      { t: 117.35, x: 240, y: 84 },
    ],
  },
  {
    t: 117.35,
    src: "demo-editor",
    from: events.menu - 0.05,
    cam: [[117.3, 0, 40, 860]],
    pointer: [
      { t: 117.4, x: 240, y: 84, click: true },
      { t: 118.2, x: 232, y: 155 },
    ],
  },
  {
    t: demoAt,
    src: "demo-editor",
    from: events.choose,
    cam: [[demoAt, 0, 40, 860]],
    pointer: [
      { t: demoAt, x: 232, y: 155, click: true },
      { t: 119.6, x: 380, y: 85 },
    ],
  },
  {
    t: 119.7,
    src: "demo-editor",
    from: events.hear - 0.1,
    cam: [
      [120.6, 0, 40, 860],
      [122.6, ...FULL.editor],
    ],
    pointer: [
      { t: 119.8, x: 380, y: 85, click: true },
      { t: 120.6, x: 380, y: 85 },
    ],
  },
  // one: the kick
  { t: 127.4, src: "plate-macro1" },
  {
    t: K + 0.2,
    src: "kick2-live",
    from: 0.2,
    cam: [
      [K, 0, -45, 1920],
      [K + 5, 0, 20, 1300],
    ],
  },
  {
    t: K + 3.7,
    src: "kick2-editor",
    from: 3.7,
    cam: [
      [K + 5.4, ...FULL.editor],
      [K + 7, ...radar],
    ],
    rings: [{ from: K + 4.2, to: K + 5.6, box: [378, 412, 170, 44] }],
    pointer: [
      { t: K + 3.9, x: 640, y: 560 },
      { t: K + 4.9, x: 470, y: 436, click: true },
    ],
  },
  {
    t: K + 9.0,
    src: "kick2-editor",
    from: 9,
    cam: [[K + 9, ...radar]],
    shade: 0.972,
  },
  {
    t: K + 21.0,
    src: "kick2-editor",
    from: 21,
    cam: [[K + 21, 500, 92, 780]],
    rings: [{ from: K + 21.2, to: K + 24.5, box: [914, 481, 134, 38] }],
  },
  {
    t: K + 31.2,
    src: "kick2-editor",
    from: 31.2,
    cam: [[K + 31.2, ...radar]],
    shade: 0.972,
  },
  {
    t: K + 42.6,
    src: "kick2-editor",
    from: 42.6,
    cam: [[K + 42.6, 820, 92, 500]],
  },
  {
    t: K + 46.4,
    src: "kick2-live",
    from: 46.4,
    cam: [
      [K + 47, 0, -45, 1920],
      [K + 58, 0, 0, 1560],
    ],
  },
  { t: K + 58, src: "kick2-editor", from: 58 },
  {
    t: K + 64.2,
    src: "kick2-editor",
    from: 64.2,
    cam: [
      [K + 65, ...FULL.editor],
      [K + 67, 620, 440, 640],
    ],
    rings: [{ from: K + 67, to: K + 71.4, box: [914, 596, 134, 38] }],
  },
  { t: K + 74.6, src: "kick2-live", from: 74.6 },
  // two: the voice
  { t: V - 2.4, src: "plate-macro2" },
  {
    t: V + 0.4,
    src: "voice-live",
    from: 0.4,
    cam: [
      [V + 1, 0, -45, 1920],
      [V + 8, 0, 40, 1000],
    ],
  },
  {
    t: V + 13.4,
    src: "ducker-live",
    from: 1.4,
    cam: [
      [V + 14.5, 0, -45, 1920],
      [V + 17, 180, 618, 660],
    ],
  },
  { t: V + 25.3, src: "voice-editor", from: 25.3, cam: [[V + 25.3, ...field]] },
  { t: at.voice3 + 170 / 30, src: "plate-macro4" },
  {
    t: at.voice3 + 254 / 30,
    src: "voice-editor",
    from: at.voice3 - V + 254 / 30,
    cam: [[V, ...field]],
  },
  {
    t: at.voice4 + 1.7,
    src: "voice-editor",
    from: at.voice4 - V + 1.7,
    cam: [[at.voice4 + 1.7, 560, 430, 700]],
    rings: [
      { from: at.voice4 + 1.9, to: at.voice4 + 4.2, box: [914, 481, 134, 38] },
    ],
  },
  {
    t: at.voice4 + 4.4,
    src: "voice-editor",
    from: at.voice4 - V + 4.4,
    cam: [[at.voice4 + 4.4, ...field]],
  },
  {
    t: at.voice4 + 7.5,
    src: "voice-live",
    from: at.voice4 - V + 7.5,
    shade: 0.972,
  },
  { t: at.voice5 - 0.4, src: "voice-editor", from: at.voice5 - V - 0.4 },
  // three: the break
  { t: B - 2.4, src: "plate-macro3" },
  {
    t: B + 0.4,
    src: "break-live",
    from: 0.4,
    cam: [
      [B + 1, 0, -45, 1920],
      [B + 10, 0, 0, 1500],
    ],
  },
  {
    t: B + 11,
    src: "break-editor",
    from: 11,
    cam: [
      [B + 15.6, ...FULL.editor],
      [B + 17, ...field],
    ],
    rings: [{ from: B + 12.3, to: B + 15.8, box: [914, 481, 134, 38] }],
  },
  { t: B + 23, src: "break-editor", from: 23, cam: [[B + 23, ...deck]] },
  {
    t: B + 28.4,
    src: "break-editor",
    from: 28.4,
    cam: [
      [B + 29, ...FULL.editor],
      [B + 30.4, 0, 40, 960],
    ],
    rings: [{ from: B + 30.3, to: B + 34, box: [444, 72, 62, 22] }],
  },
  {
    t: B + 39.6,
    src: "break-editor",
    from: 39.6,
    cam: [[B + 39.6, ...deck]],
    rings: [
      { from: B + 40.2, to: B + 42.4, box: [497, 567, 32, 32] },
      { from: B + 41.2, to: B + 43.2, box: [806, 567, 32, 32] },
    ],
  },
  { t: B + 47.6, src: "break-live", from: 47.6 },
  // four: several tracks
  { t: P - 2.3, src: "plate-part", from: 2.2 },
  {
    t: P + 0.4,
    src: "peers-live",
    from: 0.4,
    cam: [
      [P + 1, 0, -45, 1920],
      [P + 7, 0, 40, 1000],
    ],
  },
  {
    t: send - 1.6,
    src: "clicksA-editor",
    from: events.send - 1.6,
    cam: [
      [send - 1.6, ...FULL.editor],
      [send - 0.5, ...panel],
    ],
    pointer: [
      { t: send - 1.5, x: 900, y: 430 },
      { t: send, x: 1228, y: 312, click: true },
      { t: send + 0.7, x: 1228, y: 312 },
      { t: send + 1.76, x: 1230, y: 291, click: true },
    ],
  },
  {
    t: at.peer1 + 14.8,
    src: "clicksB-editor",
    from: events.key - 3.8,
    cam: [[at.peer1 + 14.8, ...panel]],
    pointer: [
      { t: keyed - 1.4, x: 1000, y: 420 },
      { t: keyed, x: 1187, y: 312, click: true },
    ],
  },
  {
    t: keyed + 1.2,
    src: "peers-editor",
    from: keyed + 1.2 - P,
    cam: [
      [keyed + 1.4, ...panel],
      [keyed + 3, ...FULL.editor],
    ],
  },
  { t: P + 26.5, src: "peers-live", from: 26.5 },
  // and one more
  { t: M - 2.3, src: "plate-macro5" },
  {
    t: M + 0.4,
    src: "magnet-editor",
    from: 0.4,
    cam: [
      [M + 6, ...FULL.editor],
      [M + 7.5, ...field],
    ],
    rings: [{ from: M + 3.2, to: M + 5.9, box: [914, 481, 134, 38] }],
  },
  {
    t: M + 18.2,
    src: "magnet-editor",
    from: 18.2,
    cam: [[M + 18.4, 0, 40, 960]],
    rings: [{ from: M + 19.6, to: M + 23, box: [444, 72, 62, 22] }],
  },
  {
    t: M + 24,
    src: "magnet-live",
    from: 24,
    cam: [
      [M + 24.5, 0, -45, 1920],
      [M + 31, 0, 20, 1300],
    ],
  },
  {
    t: M + 32.4,
    src: "magnet-editor",
    from: 32.4,
    cam: [[M + 32.4, ...field]],
  },
  { t: M + 39.7, src: "magnet-live", from: 39.7 },
  { t: E - 0.4, src: "plate-end", from: 0, shade: 0.86 },
  { t: 443.6, src: "plate-end" },
];

// ---- words -----------------------------------------------------------------------------------------------------
type Label = {
  a: number;
  b: number;
  tag?: string;
  text: ReactNode;
  color?: string;
};
const labels: Label[] = [
  {
    a: 34.8,
    b: 45.8,
    tag: "The usual fix",
    text: "Turn the whole thing down",
    color: amber,
  },
  { a: 57.9, b: 61.1, tag: "One", text: "Carve" },
  { a: 61.4, b: 65.4, tag: "Two", text: "Part" },
  { a: 66.8, b: 74.2, tag: "Three", text: "Lock" },
  {
    a: 87.6,
    b: 90.1,
    tag: "Step 1",
    text: "Put it on the track that should move",
  },
  { a: 96.4, b: 98.7, tag: "Step 2", text: "Sidechain: Kick" },
  {
    a: 100.2,
    b: 105.6,
    tag: "Step 3",
    text: "Orange moving? You’re connected",
    color: amber,
  },
  { a: 111.4, b: 115.8, tag: "100 presets", text: "Sixteen for every pair" },
  { a: 121.6, b: 126.8, tag: "Demo: Vocal + Pad", text: "Hear adds the key" },
  {
    a: K + 42.9,
    b: K + 46.3,
    tag: "Sub Phase radar",
    text: "Orange wanders, green stays put",
  },
  {
    a: K + 48.2,
    b: K + 57.4,
    tag: "Kick, sub, tops, pad, keys",
    text: "Every kick lands the same",
  },
  {
    a: K + 67.2,
    b: K + 74.2,
    tag: "Coherence",
    text: "Below this, it holds its last reading",
  },
  {
    a: V + 2.6,
    b: V + 12.6,
    tag: "No processing",
    text: "Voice and pad, both in the middle",
    color: amber,
  },
  {
    a: V + 15,
    b: V + 24.8,
    tag: "Live’s Compressor",
    text: "The pad drops 7 dB",
    color: amber,
  },
  {
    a: V + 26.6,
    b: at.voice3 + 5.5,
    tag: "Phase Weld, Center Out",
    text: "Each bar is a band moving aside",
  },
  {
    a: at.voice4 + 2,
    b: at.voice4 + 4.3,
    tag: "Parting page",
    text: "How far it moves",
  },
  {
    a: at.voice4 + 4.6,
    b: at.voice4 + 7.3,
    tag: "Field page",
    text: "Sensitivity: how hard the voice pushes",
  },
  {
    a: at.voice5 + 0.4,
    b: at.voice5 + 8.4,
    tag: "Check it in mono",
    text: "Thin? Bring Parting down",
  },
  {
    a: B + 6.9,
    b: B + 10.8,
    tag: "No processing",
    text: "Break and reese",
    color: amber,
  },
  { a: B + 13, b: B + 16.6, tag: "Force −90 %", text: "Pull left to repel" },
  {
    a: B + 20.4,
    b: B + 28,
    tag: "Band by band",
    text: "Dents up to 18 dB, gone between hits",
  },
  {
    a: B + 31,
    b: B + 39.2,
    tag: "Delta on",
    text: "Only what changed",
    color: amber,
  },
  {
    a: B + 42.2,
    b: B + 47.4,
    tag: "Focus Low, Focus High",
    text: "300 Hz to 5 kHz",
  },
  {
    a: B + 48.2,
    b: B + 55.4,
    tag: "Break and reese",
    text: "Both of them, at once",
  },
  {
    a: P + 2.4,
    b: P + 8.6,
    tag: "One voice, two instruments",
    text: "No sidechains routed",
  },
  {
    a: keyed + 3.2,
    b: P + 31,
    tag: "Key: Peer 1",
    text: "Pad and keys, both listening",
  },
  {
    a: M + 4.4,
    b: M + 10.6,
    tag: "Force +100 %",
    text: "Pull right to attract",
  },
  {
    a: M + 20.4,
    b: M + 23.8,
    tag: "Delta on",
    text: "Only what moves",
    color: amber,
  },
  {
    a: M + 24.4,
    b: M + 32,
    tag: "The melody track is silent now",
    text: "This is the held chord",
  },
  {
    a: M + 41,
    b: M + 54.4,
    tag: "One chord, plus drums",
    text: "A part you didn’t have before",
  },
];

const Words = ({ t }: { t: number }) => {
  const l = labels.find((x) => t >= x.a && t < x.b);
  if (!l) return null;
  const up = between(t, l.a, l.a + 0.5, 26, 0);
  return (
    <>
      <AbsoluteFill
        style={{
          background:
            "linear-gradient(0deg,#050506fc 0%,#050506f0 17%,#05050699 25%,transparent 38%)",
          opacity: show(t, l.a, l.b, 0.35),
        }}
      />
      <div
        style={{
          position: "absolute",
          left: 84,
          bottom: 66,
          opacity: show(t, l.a, l.b),
          transform: `translateY(${up}px)`,
        }}
      >
        <div
          style={{
            ...mono(23),
            color: l.color ?? green,
            marginBottom: 18,
            textTransform: "none",
          }}
        >
          {l.tag}
        </div>
        <div style={{ ...face(70, 640, 92), color: paper, lineHeight: 1 }}>
          {l.text}
        </div>
      </div>
    </>
  );
};

const cards: [number, string, string][] = [
  [75.0, "Getting started", "Set it up in Live"],
  [127.4, "Problem one", "The kick that disappears"],
  [V - 2.4, "Problem two", "Music under a voice"],
  [B - 2.4, "Problem three", "A break and a bass"],
  [P - 2.3, "Problem four", "Many tracks, one voice"],
  [M - 2.3, "And one more", "Make a chord follow a tune"],
];
const Card = ({ t }: { t: number }) => {
  const c = cards.find(([a]) => t >= a && t < a + 2.8);
  if (!c) return null;
  const [a, tag, text] = c;
  const o = show(t, a + 0.15, a + 2.8, 0.35);
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <AbsoluteFill
        style={{
          background:
            "linear-gradient(90deg,#040506ee 0%,#040506aa 45%,transparent 85%)",
        }}
      />
      <div
        style={{
          position: "absolute",
          left: 120,
          top: 400,
          transform: `translateX(${between(t, a, a + 0.8, -30, 0)}px)`,
        }}
      >
        <div style={{ ...mono(28), color: green, textTransform: "none" }}>
          {tag}
        </div>
        <div
          style={{
            ...face(122, 690, 88),
            color: paper,
            marginTop: 34,
            width: 1200,
            lineHeight: 0.98,
          }}
        >
          {text}
        </div>
      </div>
    </AbsoluteFill>
  );
};

// ---- measured pictures -----------------------------------------------------------------------------------------
const tall = (level: number, h: number) => Math.max(5, ((level + 21) / 9) * h);

const Hits = ({
  t,
  start,
  from,
  to,
  lock,
  levels,
  box,
  title,
}: {
  t: number;
  start: number;
  from: number;
  to: number;
  lock: number;
  levels: number[];
  title: string;
  box: { left: number; top: number; width: number; height: number };
}) => {
  const count = to - from;
  const gap = 0.3;
  const w = box.width / count;
  return (
    <div style={{ position: "absolute", ...box }}>
      <div
        style={{
          ...mono(20),
          color: dim,
          textTransform: "none",
          position: "absolute",
          top: -44,
        }}
      >
        {title}
      </div>
      {Array.from({ length: count }, (_, i) => {
        const beat = from + i;
        const born = start + beat * 0.5;
        const h =
          tall(levels[beat], box.height) * between(t, born, born + 0.14);
        const color = beat >= lock ? green : amber;
        return (
          <div
            key={beat}
            style={{
              position: "absolute",
              bottom: 0,
              left: i * w,
              width: w * (1 - gap),
              height: h,
              borderRadius: 3,
              background: color,
              opacity: t < born ? 0 : between(t, born, born + 0.5, 1, 0.72),
            }}
          />
        );
      })}
      <div
        style={{
          position: "absolute",
          left: 0,
          right: 0,
          bottom: -6,
          height: 2,
          background: "#3a3b42",
        }}
      />
    </div>
  );
};

const line = (values: number[], x: number, y: number, w: number, h: number) =>
  values
    .map(
      (v, i) =>
        `${i ? "L" : "M"}${(x + (i / (values.length - 1)) * w).toFixed(1)} ${(y - v * h).toFixed(1)}`,
    )
    .join("");

const Waves = ({ t }: { t: number }) => {
  const a = at.kick2;
  const o = show(t, K + 9.05, K + 21, 0.4);
  if (o <= 0) return null;
  const together = between(t, a + 6.3, a + 7.0) - between(t, a + 9.1, a + 9.8);
  const { strong, weak } = data.waves;
  const mix = (k: "kick" | "bass") =>
    strong[k].map((v, i) => v * together + weak[k][i] * (1 - together));
  const slide = t < a + 6.3 ? Math.sin((t - a) * 1.1) : 0;
  const n = strong.bass.length;
  const bass = mix("bass").map((v, i, all) => {
    const j = Math.max(0, Math.min(n - 1, i + slide * 16));
    return t < a + 6.3 ? all[Math.round(j)] * 0.92 + v * 0.08 : v;
  });
  const kick = mix("kick").map((v) => v * between(t, a + 2.2, a + 2.9));
  const sum = kick.map((v, i) => v + bass[i]);
  const said =
    t > a + 6.3
      ? together > 0.5
        ? "Together: weight"
        : "Apart: they cancel"
      : t > a + 2.2
        ? "Each kick meets it somewhere new"
        : "Low notes are slow waves";
  const X = 180,
    W = 1560,
    H = 520;
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <svg viewBox="0 0 1920 1080" style={{ position: "absolute", inset: 0 }}>
        <line
          x1={X}
          x2={X + W}
          y1={360}
          y2={360}
          stroke="#2b2c33"
          strokeWidth={2}
        />
        <line
          x1={X}
          x2={X + W}
          y1={740}
          y2={740}
          stroke="#2b2c33"
          strokeWidth={2}
        />
        <path
          d={line(bass, X, 360, W, H)}
          fill="none"
          stroke={green}
          strokeWidth={7}
          strokeLinecap="round"
        />
        <path
          d={line(kick, X, 360, W, H)}
          fill="none"
          stroke={amber}
          strokeWidth={7}
          strokeLinecap="round"
        />
        <path
          d={line(sum, X, 740, W, H * 0.5)}
          fill="none"
          stroke={paper}
          strokeWidth={9}
          strokeLinecap="round"
          opacity={between(t, a + 6.2, a + 6.8)}
        />
      </svg>
      <div
        style={{
          position: "absolute",
          left: X,
          top: 96,
          display: "flex",
          gap: 54,
          ...mono(24),
          textTransform: "none",
        }}
      >
        <span style={{ color: green }}>Bass</span>
        <span style={{ color: amber, opacity: between(t, a + 2.2, a + 2.9) }}>
          Kick
        </span>
        <span style={{ color: paper, opacity: between(t, a + 6.2, a + 6.8) }}>
          What you hear, below
        </span>
      </div>
      <div
        style={{
          position: "absolute",
          left: X,
          bottom: 56,
          ...face(66, 640, 92),
          color: paper,
        }}
      >
        {said}
      </div>
      <div
        style={{
          position: "absolute",
          right: X,
          bottom: 64,
          ...mono(19),
          color: dim,
          textTransform: "none",
        }}
      >
        150 ms of this loop, below 115 Hz
      </div>
    </AbsoluteFill>
  );
};

const BeforeAfter = ({ t }: { t: number }) => {
  const a = at.kick4;
  const o = show(t, K + 31.25, K + 42.6, 0.4);
  if (o <= 0) return null;
  const rows = [
    { name: "Before", from: 2, color: amber, spread: "6.5 dB", when: a + 0.3 },
    {
      name: "Sub Lock on",
      from: 48,
      color: green,
      spread: "0.3 dB",
      when: a + 4.6,
    },
  ];
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <div
        style={{
          position: "absolute",
          left: 150,
          top: 84,
          ...mono(24),
          color: dim,
          textTransform: "none",
        }}
      >
        Low-end level of 40 kicks in a row, measured from Live’s output
      </div>
      {rows.map((r, j) => (
        <div
          key={r.name}
          style={{
            position: "absolute",
            left: 150,
            top: 200 + j * 400,
            opacity: between(t, r.when, r.when + 0.4),
          }}
        >
          <div style={{ position: "relative", width: 1150, height: 280 }}>
            {Array.from({ length: 40 }, (_, i) => (
              <div
                key={i}
                style={{
                  position: "absolute",
                  bottom: 0,
                  left: i * 28.75,
                  width: 19,
                  borderRadius: 3,
                  background: r.color,
                  height:
                    tall(data.hits[r.from + i], 280) *
                    between(t, r.when + i * 0.03, r.when + i * 0.03 + 0.4),
                }}
              />
            ))}
          </div>
          <div
            style={{ position: "absolute", left: 1235, bottom: 4, width: 460 }}
          >
            <div style={{ ...mono(24), color: r.color, textTransform: "none" }}>
              {r.name}
            </div>
            <div
              style={{
                ...face(124, 700, 86),
                color: paper,
                marginTop: 18,
                whiteSpace: "nowrap",
              }}
            >
              {r.spread}
            </div>
            <div
              style={{
                ...mono(20),
                color: dim,
                textTransform: "none",
                marginTop: 20,
                whiteSpace: "nowrap",
              }}
            >
              strongest to weakest
            </div>
          </div>
        </div>
      ))}
    </AbsoluteFill>
  );
};

const Compare = ({ t }: { t: number }) => {
  const a = at.voice4 + 7.6;
  const o = show(t, a, at.voice5 - 0.35, 0.35);
  if (o <= 0) return null;
  const rows: [string, string, number, string][] = [
    ["Compressor", "whole pad", -7.4, amber],
    ["Phase Weld", "whole pad", -1.8, green],
    ["Phase Weld", "middle", -11.2, green],
    ["Phase Weld", "sides", 9.3, green],
  ];
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <div
        style={{
          position: "absolute",
          left: 150,
          top: 110,
          ...mono(24),
          color: dim,
          textTransform: "none",
        }}
      >
        The pad while the voice speaks, 300 Hz to 5 kHz, measured from Live’s
        output
      </div>
      {rows.map(([who, what, v, color], i) => {
        const g = between(t, a + 0.25 + i * 0.25, a + 0.9 + i * 0.25);
        const w = Math.abs(v) * 52 * g;
        return (
          <div
            key={who + what}
            style={{
              position: "absolute",
              left: 150,
              top: 236 + i * 172,
              width: 1620,
              height: 120,
              opacity: g,
            }}
          >
            <div
              style={{
                position: "absolute",
                left: 0,
                top: 6,
                ...face(42, 640, 92),
                color: paper,
              }}
            >
              {who}
            </div>
            <div
              style={{
                position: "absolute",
                left: 0,
                top: 64,
                ...mono(22),
                color: dim,
                textTransform: "none",
              }}
            >
              {what}
            </div>
            <div
              style={{
                position: "absolute",
                left: 1040,
                top: -8,
                width: 2,
                height: 124,
                background: "#3a3b42",
              }}
            />
            <div
              style={{
                position: "absolute",
                top: 14,
                height: 78,
                borderRadius: 5,
                background: color,
                width: w,
                left: v < 0 ? 1040 - w : 1042,
              }}
            />
            <div
              style={{
                position: "absolute",
                top: 26,
                left: v < 0 ? 1066 : 1042 + w + 24,
                ...face(54, 690, 90),
                color: paper,
                whiteSpace: "nowrap",
              }}
            >
              {v > 0 ? "+" : "−"}
              {Math.abs(v)} dB
            </div>
          </div>
        );
      })}
    </AbsoluteFill>
  );
};

const Tags = ({ t }: { t: number }) => (
  <>
    <div
      style={{
        position: "absolute",
        left: 0,
        right: 0,
        top: 150,
        textAlign: "center",
        opacity: show(t, 24.5, 33.3, 0.6),
      }}
    >
      <Img src={file("logotype.svg")} style={{ width: 860 }} />
      <div
        style={{
          ...mono(27),
          color: green,
          textTransform: "none",
          marginTop: 40,
          opacity: between(t, 26.6, 27.4),
        }}
      >
        helps two sounds share the same space
      </div>
    </div>
    {[
      {
        a: at.what2 + 0.6,
        text: "The track that makes room",
        color: green,
        left: 150,
        top: 812,
      },
      {
        a: at.what2 + 5.2,
        text: "The key",
        color: amber,
        left: 1190,
        top: 196,
      },
    ].map((l) => (
      <div
        key={l.text}
        style={{
          position: "absolute",
          left: l.left,
          top: l.top,
          ...face(54, 650, 92),
          color: l.color,
          opacity: show(t, l.a, 56.4, 0.45),
        }}
      >
        {l.text}
      </div>
    ))}
    <div
      style={{
        position: "absolute",
        right: 84,
        top: 74,
        ...mono(22),
        color: paper,
        textTransform: "none",
        opacity: show(t, 0.5, 6.4, 0.5),
      }}
    >
      Best on headphones
    </div>
  </>
);

const rules: [number, string][] = [
  [2.4, "Put it on the track that should move"],
  [4.8, "Feed it the sound that matters most"],
  [7.3, "Carve, part, lock or attract"],
  [10.8, "Use Delta to check your work"],
];
const moves: [string, number][] = [
  ["carve", 8.1],
  ["part", 8.95],
  ["lock", 9.65],
  ["attract", 10.3],
];
const Recap = ({ t }: { t: number }) => {
  const a = at.end1;
  const o = show(t, a - 1.2, 443.7, 0.5);
  if (o <= 0) return null;
  return (
    <AbsoluteFill style={{ opacity: o }}>
      {rules.map(([s, text], i) => (
        <div
          key={text}
          style={{
            position: "absolute",
            left: 120,
            top: 200 + i * 186,
            width: 860,
            opacity: between(t, a + s, a + s + 0.5),
            transform: `translateX(${between(t, a + s, a + s + 0.6, -24, 0)}px)`,
          }}
        >
          <div style={{ ...mono(24), color: green }}>{i + 1}</div>
          <div
            style={{
              ...face(48, 640, 88),
              color: paper,
              marginTop: 14,
              whiteSpace: "nowrap",
            }}
          >
            {text}
          </div>
        </div>
      ))}
      {moves.map(([name, s], i) => {
        const lit = between(t, a + s, a + s + 0.3);
        return (
          <div
            key={name}
            style={{
              position: "absolute",
              left: 1000 + (i % 2) * 416,
              top: 236 + Math.floor(i / 2) * 304,
              width: 400,
              height: 288,
              overflow: "hidden",
              borderRadius: 12,
              opacity: between(t, a + 6.6, a + 7.4) * (0.3 + 0.7 * lit),
              boxShadow: `0 0 0 ${2 + lit}px ${lit > 0.5 ? green : "#26272d"}`,
            }}
          >
            <Sequence from={fr(a + 6.4)} layout="none">
              <Video
                muted
                src={file(`plate-${name}.mp4`)}
                trimBefore={name === "lock" ? 95 : 0}
                style={{
                  position: "absolute",
                  width: 512,
                  height: 288,
                  left: -56,
                }}
              />
            </Sequence>
            <div
              style={{
                position: "absolute",
                left: 18,
                bottom: 14,
                ...face(32, 660, 92),
                color: paper,
                textTransform: "capitalize",
                textShadow: "0 0 12px #000",
              }}
            >
              {name}
            </div>
          </div>
        );
      })}
    </AbsoluteFill>
  );
};

const Close = ({ t }: { t: number }) => {
  const o = between(t, 444.6, 445.8) * between(t, 455.6, 456.9, 1, 0);
  const center: CSSProperties = {
    position: "absolute",
    left: 0,
    right: 0,
    display: "flex",
    justifyContent: "center",
  };
  return (
    <AbsoluteFill style={{ opacity: o }}>
      <div style={{ ...center, top: 130 }}>
        <Img src={file("logotype.svg")} style={{ width: 760 }} />
      </div>
      <div style={{ ...center, top: 330, opacity: between(t, 447, 448) }}>
        <Brand size={36} />
      </div>
      <div
        style={{
          ...center,
          top: 424,
          ...mono(24),
          textTransform: "none",
          color: green,
          opacity: between(t, 448, 449),
        }}
      >
        humanbeingaudio.com
      </div>
      <div
        style={{
          ...center,
          bottom: 44,
          ...mono(16),
          textTransform: "none",
          color: "#8a8b92",
          opacity: between(t, 448.6, 449.6),
        }}
      >
        Phase Weld 1.2.1, recorded in Ableton Live 12. Synthetic narration. The
        sculpture moves to Phase Weld’s own readings.
      </div>
    </AbsoluteFill>
  );
};

const Overlay = () => {
  const t = useCurrentFrame() / 30;
  return (
    <>
      <div
        style={{
          position: "absolute",
          inset: 0,
          opacity: show(t, 1.2, 23.9, 0.5),
        }}
      >
        <AbsoluteFill
          style={{
            background:
              "linear-gradient(0deg,#050506fe 0%,#050506f7 36%,#050506aa 46%,transparent 60%)",
          }}
        />
        <Hits
          t={t}
          start={0}
          from={0}
          to={46}
          lock={33}
          levels={data.hook}
          title="How much low end each kick has"
          box={{ left: 110, top: 716, width: 1700, height: 270 }}
        />
        <div
          style={{
            position: "absolute",
            right: 110,
            top: 672,
            ...mono(20),
            textTransform: "none",
            color: green,
            opacity: between(t, 16.6, 17.2),
          }}
        >
          Sub Lock on
        </div>
      </div>
      <div
        style={{
          position: "absolute",
          inset: 0,
          opacity: show(t, K + 21.1, K + 31.2, 0.4),
        }}
      >
        <AbsoluteFill
          style={{
            background:
              "linear-gradient(90deg,#070709fb 0%,#070709f2 38%,transparent 56%)",
          }}
        />
        <Hits
          t={t}
          start={K}
          from={38}
          to={62}
          lock={46}
          levels={data.hits}
          title="How much low end each kick has"
          box={{ left: 90, top: 420, width: 800, height: 300 }}
        />
      </div>
      <Waves t={t} />
      <BeforeAfter t={t} />
      <Compare t={t} />
      <Tags t={t} />
      <Words t={t} />
      <Card t={t} />
      <Recap t={t} />
      <Close t={t} />
    </>
  );
};

const SOFT = 7; // frames each shot dissolves over the last
const Cut = ({
  shot,
  start,
  hard,
}: {
  shot: Shot;
  start: number;
  hard: boolean;
}) => {
  const f = useCurrentFrame();
  return (
    <AbsoluteFill
      style={{ opacity: hard ? 1 : interpolate(f, [0, SOFT], [0, 1], clamp) }}
    >
      <View shot={shot} start={start} />
    </AbsoluteFill>
  );
};

export const PhaseWeld = () => (
  <AbsoluteFill style={{ background: bg }}>
    {shots.map((shot, i) => {
      const next = shots[i + 1];
      const from = fr(shot.t);
      const end = next ? fr(next.t) + SOFT : weldFrames;
      const last = shots[i - 1];
      // the same take carrying on needs no dissolve
      const hard =
        i === 0 || (last.src === shot.src && !!last.hold !== !!shot.hold);
      return (
        <Sequence
          key={shot.t}
          from={from}
          durationInFrames={end - from}
          premountFor={20}
        >
          <Cut shot={shot} start={shot.t} hard={hard} />
        </Sequence>
      );
    })}
    <Overlay />
    <Audio src={file("mix.wav")} />
  </AbsoluteFill>
);

export const PhaseWeldPoster = () => (
  <AbsoluteFill style={{ background: bg }}>
    <Img src={file("poster.png")} style={{ width: 1920 }} />
    <AbsoluteFill
      style={{
        background:
          "linear-gradient(90deg,#040506f2 0%,#040506a6 42%,transparent 78%)",
      }}
    />
    <div style={{ position: "absolute", left: 100, top: 90 }}>
      <Brand size={42} />
    </div>
    <div style={{ position: "absolute", left: 96, top: 400, width: 1150 }}>
      <div style={{ ...mono(32), color: green, textTransform: "none" }}>
        Phase Weld in Ableton Live
      </div>
      <div
        style={{
          ...face(168, 740, 80),
          color: paper,
          marginTop: 40,
          lineHeight: 0.92,
        }}
      >
        Stop turning things down
      </div>
    </div>
  </AbsoluteFill>
);

export const duration = dur;
