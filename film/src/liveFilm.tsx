import { Video } from "@remotion/media";
import type { ReactNode } from "react";
import {
  AbsoluteFill,
  Easing,
  Freeze,
  Sequence,
  interpolate,
  useCurrentFrame,
} from "remotion";
import { face, mono, paper } from "./Design";

// What the narrated walkthroughs share: shots cut from Live's takes with a moving camera, a pointer and rings over them,
// the captions that name what is on screen, and the chapter cards.

export const bg = "#09090b";
export const dim = "#9a9ca3";
export const fr = (s: number) => Math.round(s * 30);
/** Where a film keeps its media and the colour it lights things with. */
export type Look = { file: (name: string) => string; accent: string };

const ease = Easing.bezier(0.4, 0, 0.15, 1);
export const clamp = {
  extrapolateLeft: "clamp",
  extrapolateRight: "clamp",
} as const;
export const between = (t: number, a: number, b: number, from = 0, to = 1) =>
  interpolate(t, [a, b], [from, to], { ...clamp, easing: ease });
export const show = (t: number, a: number, b: number, soft = 0.3) =>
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
export type Shot = {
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
export const FULL = {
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

const View = ({
  shot,
  start,
  look,
}: {
  shot: Shot;
  start: number;
  look: Look;
}) => {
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
      src={look.file(`${shot.src}.mp4`)}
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
                border: `${3.2 / scale}px solid ${r.color ?? look.accent}`,
                boxShadow: `0 0 ${22 / scale}px ${r.color ?? look.accent}77`,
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

export type Label = {
  a: number;
  b: number;
  tag?: string;
  text: ReactNode;
  color?: string;
};

export const Words = ({
  t,
  labels,
  look,
}: {
  t: number;
  labels: Label[];
  look: Look;
}) => {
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
            color: l.color ?? look.accent,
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

export type Title = [at: number, tag: string, text: string];
export const Card = ({
  t,
  cards,
  look,
}: {
  t: number;
  cards: Title[];
  look: Look;
}) => {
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
        <div style={{ ...mono(28), color: look.accent, textTransform: "none" }}>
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

const SOFT = 7; // frames each shot dissolves over the last
const Cut = ({
  shot,
  start,
  hard,
  look,
}: {
  shot: Shot;
  start: number;
  hard: boolean;
  look: Look;
}) => {
  const f = useCurrentFrame();
  return (
    <AbsoluteFill
      style={{ opacity: hard ? 1 : interpolate(f, [0, SOFT], [0, 1], clamp) }}
    >
      <View shot={shot} start={start} look={look} />
    </AbsoluteFill>
  );
};

/** Every shot in its place, each dissolving over the last. */
export const Shots = ({
  shots,
  frames,
  look,
}: {
  shots: Shot[];
  frames: number;
  look: Look;
}) => (
  <>
    {shots.map((shot, i) => {
      const next = shots[i + 1];
      const from = fr(shot.t);
      const end = next ? fr(next.t) + SOFT : frames;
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
          <Cut shot={shot} start={shot.t} hard={hard} look={look} />
        </Sequence>
      );
    })}
  </>
);
