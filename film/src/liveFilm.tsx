import { Video } from "@remotion/media";
import type { CSSProperties, ReactNode } from "react";
import {
  AbsoluteFill,
  Easing,
  Freeze,
  Img,
  Sequence,
  interpolate,
  useCurrentFrame,
} from "remotion";
import { Brand, face, mono, paper } from "./Design";

// What the narrated walkthroughs share: shots cut from Live's takes with a moving camera, a pointer and rings over them,
// the captions that name what is on screen, and the chapter cards.

export const bg = "#09090b";
export const dim = "#9a9ca3";
export const rule = "#3a3b42";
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
  cut?: boolean; // no dissolve: where a take jumps back, what comes next in it would show through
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
        i === 0 ||
        !!shot.cut ||
        (last.src === shot.src && !!last.hold !== !!shot.hold);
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

/** The small mono words beside a picture. */
export const note = (size: number, color = dim): CSSProperties => ({
  ...mono(size),
  color,
  textTransform: "none",
  whiteSpace: "nowrap",
});

/** Peaks above and below a middle line, as one closed shape. */
export const wave = (values: number[], w: number, h: number) => {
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

type Part = { a: number; b: number; color: string; name: string };
/** The opening's sound as one waveform, each part lit in its own colour as it plays. `shape` is a `wave` 1700 x 250. */
export const Strip = ({
  t,
  shape,
  seconds,
  parts,
}: {
  t: number;
  shape: string;
  seconds: number;
  parts: Part[];
}) => {
  const x = (s: number) => (s / seconds) * 1700;
  return (
    <AbsoluteFill style={{ opacity: show(t, 0.9, seconds + 0.5, 0.5) }}>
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
          <path d={shape} fill="#24252b" />
          {parts.map((p) => (
            <path
              key={p.name}
              d={shape}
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

export type Move = { name: string; db: number; color: string };
/** Measured changes as bars either side of nothing. */
export const Readout = ({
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

export type Rule = {
  when: number;
  text: string;
  src: string;
  from: number;
  crop: [number, number, number];
};
/** What to remember, each line lighting as it is said beside the piece of the plug-in it is about. */
export const Recap = ({
  t,
  a,
  b,
  rules,
  look,
}: {
  t: number;
  a: number;
  b: number;
  rules: Rule[];
  look: Look;
}) => {
  const o = show(t, a, b, 0.5);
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
                boxShadow: `0 0 0 ${2 + lit}px ${lit > 0.5 ? look.accent : "#26272d"}`,
              }}
            >
              <Sequence from={fr(a)} layout="none">
                <Video
                  muted
                  src={look.file(`${r.src}.mp4`)}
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
              <div style={note(24, look.accent)}>{i + 1}</div>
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

/** The last card: the product, the studio, and what the film was made with. */
export const Close = ({
  t,
  a,
  length,
  look,
  credit,
}: {
  t: number;
  a: number;
  length: number;
  look: Look;
  credit: string;
}) => {
  const o = between(t, a, a + 1) * between(t, length - 1.5, length - 0.2, 1, 0);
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
        <Img src={look.file("logotype.svg")} style={{ width: 800 }} />
      </div>
      <div style={{ ...center, top: 254, opacity: between(t, a + 1.2, a + 2) }}>
        <Brand size={36} />
      </div>
      <div
        style={{
          ...center,
          top: 332,
          ...note(24, look.accent),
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
        {credit}
      </div>
    </AbsoluteFill>
  );
};
