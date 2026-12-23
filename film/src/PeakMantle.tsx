import type { CSSProperties, ReactNode } from "react";
import {
  AbsoluteFill,
  Easing,
  Img,
  Sequence,
  interpolate,
  staticFile,
  useCurrentFrame,
} from "remotion";
import { Audio, Video } from "@remotion/media";
import { Brand, face, paper } from "./Design";
import data from "../peak-mantle/film.json";
import { Graph, type Graphs } from "./PeakMantleGraphs";

type Key = [number, number, number, number, number];
type Ring = {
  a: number;
  b: number;
  x: number;
  y: number;
  w: number;
  h: number;
};
type Shot = {
  at: number;
  kind: "blend" | "live" | "ui" | "still" | "graph";
  src: string;
  from: number;
  cam?: Key[];
  label?: [string, string];
  rings?: Ring[];
  clicks?: number[][];
  dim?: number;
  still?: boolean;
  stages?: boolean;
  sync?: number;
  since?: number;
  hold?: boolean;
};
type Mark = {
  a: number;
  b: number;
  kind: "chapter" | "word" | "note" | "ab" | "title" | "stage" | "end";
  text?: string;
  title?: string;
  color?: string;
  n?: number;
  side?: number;
  note?: string;
  x?: number;
};

const film = data as unknown as {
  frames: number;
  shots: Shot[];
  marks: Mark[];
  graphs: Graphs;
};
export const peakMantleFrames = film.frames;
const bg = "#08090b";
export const orange = "#f48221";
const asset = (name: string) => staticFile("pm/" + name);
const ease = Easing.bezier(0.3, 0, 0.12, 1);
const glide = (f: number, a: number, b: number, from = 0, to = 1) =>
  interpolate(f, [a, b], [from, to], {
    easing: ease,
    extrapolateLeft: "clamp",
    extrapolateRight: "clamp",
  });
const clamp = {
  extrapolateLeft: "clamp",
  extrapolateRight: "clamp",
} as const;
export const text = (size: number, weight = 520): CSSProperties => ({
  ...face(size, weight, 96),
  letterSpacing: "-.008em",
  lineHeight: 1.16,
});

// The lower band of the frame belongs to the label, so a camera key asks for its area to fit above it.
const top = 34;
const bottom = 912;
const view = ([, x, y, w, h]: Key, whole: boolean) => {
  if (whole) return { s: 1920 / w, x: x + w / 2, y: y + h / 2, mid: 540 };
  const s = Math.min(1800 / w, (bottom - top) / h);
  return { s, x: x + w / 2, y: y + h / 2, mid: (top + bottom) / 2 };
};

const cameraAt = (f: number, cam: Key[], full: (k: Key) => boolean) => {
  let now = view(cam[0], full(cam[0]));
  for (const key of cam.slice(1)) {
    const at = key[0] * 30;
    const p = glide(f, at, at + 34);
    const next = view(key, full(key));
    now = {
      s: Math.exp(Math.log(now.s) * (1 - p) + Math.log(next.s) * p),
      x: now.x * (1 - p) + next.x * p,
      y: now.y * (1 - p) + next.y * p,
      mid: now.mid * (1 - p) + next.mid * p,
    };
  }
  return now;
};

const Rings = ({ f, rings, s }: { f: number; rings: Ring[]; s: number }) => {
  return rings.map((r, i) => {
    const p = glide(f, r.a, r.a + 12) * (1 - glide(f, r.b - 8, r.b));
    if (p <= 0) return null;
    const grow = (1 - glide(f, r.a, r.a + 12)) * 14;
    return (
      <div
        key={i}
        style={{
          position: "absolute",
          left: r.x * s - grow - 6,
          top: r.y * s - grow - 6,
          width: r.w * s + 2 * grow + 12,
          height: r.h * s + 2 * grow + 12,
          borderRadius: 12,
          border: "3px solid " + orange,
          boxShadow: `0 0 0 4000px rgba(5,6,8,${0.42 * p})`,
          opacity: p,
        }}
      />
    );
  });
};

const Clicks = ({
  f,
  clicks,
  s,
}: {
  f: number;
  clicks: number[][];
  s: number;
}) => {
  return clicks.map(([at, x, y], i) => {
    if (f < at - 5 || f > at + 18) return null;
    const p = interpolate(f, [at - 5, at + 18], [0, 1], clamp);
    return (
      <div
        key={i}
        style={{
          position: "absolute",
          left: x * s - 46,
          top: y * s - 46,
          width: 92,
          height: 92,
          borderRadius: 46,
          background: "rgba(248,248,245,.2)",
          border: "3px solid rgba(248,248,245,.95)",
          transform: `scale(${0.3 + 0.7 * p})`,
          opacity: 1 - p * p,
        }}
      />
    );
  });
};

const Label = ({ f, label }: { f: number; label: [string, string] }) => {
  if (!label[0]) return null;
  const p = glide(f, 3, 19);
  return (
    <>
      <AbsoluteFill
        style={{
          background:
            "linear-gradient(0deg,rgba(8,9,11,1) 0,rgba(8,9,11,.98) 12%,rgba(8,9,11,0) 21%)",
        }}
      />
      <div
        style={{
          position: "absolute",
          left: 96,
          bottom: 48,
          display: "flex",
          alignItems: "baseline",
          gap: 34,
          color: paper,
          opacity: p,
          transform: `translateY(${(1 - p) * 14}px)`,
          whiteSpace: "nowrap",
        }}
      >
        <span style={text(50, 640)}>{label[0]}</span>
        <span style={{ ...text(33, 420), color: "#b9bcc4" }}>{label[1]}</span>
      </div>
    </>
  );
};

const Plane = ({ shot, length }: { shot: Shot; length: number }) => {
  // a shot that carries on past a loop in the sound keeps its own clock
  const f = useCurrentFrame() + (shot.since ?? 0);
  const live =
    shot.kind === "live" ||
    ["browser", "voice", "snap", "device", "wrench"].includes(
      shot.kind === "still" ? shot.src : "",
    );
  const size = live ? { w: 2560, h: 1349 } : { w: 1280, h: 800 };
  const wide = (k: Key) => live && k[3] >= 1400;
  const cam = cameraAt(f, shot.cam ?? [[0, 0, 0, size.w, size.h]], wide);
  const drift = live ? 1 + 0.012 * (f / Math.max(length, 90)) : 1;
  const s = cam.s * drift * (live && size.w * cam.s <= 1925 ? 1.0675 : 1);
  // the source always fills the frame it is shown in, down to the label
  const inside = (v: number, long: number, from: number, to: number) =>
    long > to - from ? Math.min(from, Math.max(to - long, v)) : v;
  const [x0, x1, y0, y1] = live ? [0, 1920, 0, 1080] : [60, 1860, top, bottom];
  const left = inside(960 - cam.x * s, size.w * s, x0, x1);
  const y = inside(cam.mid - cam.y * s, size.h * s, y0, y1);
  const name = live ? shot.src + "-live" : shot.src;
  return (
    <AbsoluteFill style={{ background: bg, overflow: "hidden" }}>
      <div
        style={{
          position: "absolute",
          left,
          top: y,
          width: size.w * s,
          height: size.h * s,
          borderRadius: live ? 0 : 9 * s,
          overflow: "hidden",
          boxShadow: live
            ? undefined
            : "0 0 0 1px #2a2c33,0 30px 90px rgba(0,0,0,.6)",
        }}
      >
        {shot.kind === "still" || shot.still ? (
          <Img
            src={asset(name + (shot.still ? "-" + shot.from : "") + ".jpg")}
            style={{ width: "100%", height: "100%" }}
          />
        ) : (
          <Video
            muted
            src={asset(name + ".mp4")}
            trimBefore={shot.from}
            style={{ width: "100%", height: "100%" }}
          />
        )}
        <Rings f={f} rings={shot.rings ?? []} s={s} />
        <Clicks f={f} clicks={shot.clicks ?? []} s={s} />
      </div>
      {shot.stages && <Stages s={s} left={left} top={y} at={shot.at} />}
      {shot.dim && (
        <AbsoluteFill
          style={{
            background: "#050608",
            opacity:
              0.8 * (1 - glide(f, shot.dim * 30 - 12, shot.dim * 30 + 10)),
          }}
        />
      )}
      {shot.label && !shot.dim && (
        <Label f={shot.hold ? 99 : f} label={shot.label} />
      )}
    </AbsoluteFill>
  );
};

const Stages = ({
  s,
  left,
  top: y,
  at,
}: {
  s: number;
  left: number;
  top: number;
  at: number;
}) => {
  const f = useCurrentFrame() + at;
  return film.marks
    .filter((m) => m.kind === "stage")
    .map((m, i) => {
      const p = glide(f, m.a, m.a + 7) * (1 - glide(f, m.b - 5, m.b + 3));
      return (
        <div
          key={i}
          style={{
            position: "absolute",
            left: left + (m.x ?? 0) * s,
            top: y + 366 * s,
            width: 228 * s,
            height: 92 * s,
            borderRadius: 14,
            border: "4px solid " + m.color,
            background: m.color + "1c",
            opacity: p,
          }}
        />
      );
    });
};

const Blend = ({ src }: { src: string }) => (
  <AbsoluteFill style={{ background: "#000" }}>
    <Video
      muted
      src={asset("land-" + src + ".mp4")}
      style={{ width: "100%", height: "100%" }}
    />
  </AbsoluteFill>
);

const Fade = ({
  children,
  a,
  b,
  rise = 20,
  out = 10,
}: {
  children: ReactNode;
  a: number;
  b: number;
  rise?: number;
  out?: number;
}) => {
  const f = useCurrentFrame();
  const p = glide(f, a, a + 16);
  return (
    <div
      style={{
        opacity: p * (1 - glide(f, b - out, b)),
        transform: `translateY(${(1 - p) * rise}px)`,
      }}
    >
      {children}
    </div>
  );
};

const Marks = () => {
  const f = useCurrentFrame();
  return film.marks
    .filter((m) => m.kind !== "stage" && f >= m.a && f < m.b)
    .map((m) => {
      const key = m.kind + m.a;
      if (m.kind === "chapter")
        return (
          <div key={key} style={{ position: "absolute", left: 130, top: 356 }}>
            <Fade a={m.a + 4} b={m.b - 6}>
              <div style={{ ...text(34, 500), color: orange }}>{m.n} of 6</div>
            </Fade>
            <Fade a={m.a + 9} b={m.b - 6} rise={34}>
              <div
                style={{
                  ...face(126, 720, 92),
                  lineHeight: 1,
                  color: paper,
                  whiteSpace: "pre",
                  paddingTop: 26,
                }}
              >
                {m.title}
              </div>
            </Fade>
          </div>
        );
      if (m.kind === "word")
        return (
          <div
            key={key}
            style={{ position: "absolute", left: 110, bottom: 84 }}
          >
            <Fade a={m.a} b={m.b} out={7}>
              <div
                style={{
                  ...face((m.text ?? "").length > 18 ? 72 : 82, 690, 94),
                  color: m.color,
                  textShadow: "0 2px 34px #000,0 0 90px #000",
                }}
              >
                {m.text}
              </div>
            </Fade>
          </div>
        );
      if (m.kind === "note")
        return (
          <div key={key} style={{ position: "absolute", left: 112, top: 72 }}>
            <Fade a={m.a} b={m.b} rise={0}>
              <div style={{ ...text(29, 430), color: "#aeb2bb" }}>{m.text}</div>
            </Fade>
          </div>
        );
      if (m.kind === "ab")
        return (
          <div
            key={key}
            style={{
              position: "absolute",
              left: 0,
              right: 0,
              bottom: 0,
              height: 158,
              background:
                "linear-gradient(0deg,rgba(8,9,11,1) 0,rgba(8,9,11,.97) 62%,transparent)",
            }}
          >
            <div
              style={{
                position: "absolute",
                left: 96,
                bottom: 40,
                display: "flex",
                alignItems: "center",
                gap: 40,
                ...face(62, 720, 94),
              }}
            >
              {["Before", "After"].map((name, i) => (
                <span
                  key={name}
                  style={{
                    color: i === m.side ? (i ? orange : paper) : "#4b4e57",
                  }}
                >
                  {name}
                </span>
              ))}
              {m.note && (
                <span style={{ ...text(33, 430), color: "#b9bcc4" }}>
                  {m.note}
                </span>
              )}
            </div>
          </div>
        );
      if (m.kind === "title")
        return (
          <AbsoluteFill key={key}>
            <AbsoluteFill
              style={{
                background:
                  "linear-gradient(90deg,rgba(0,0,0,.82),rgba(0,0,0,.35) 48%,transparent 75%)",
              }}
            />
            <div style={{ position: "absolute", left: 124, top: 366 }}>
              <Fade a={m.a} b={m.b} rise={46}>
                <div style={{ ...face(214, 760, 86), color: paper }}>
                  Peak
                  <br />
                  Mantle
                </div>
              </Fade>
              <Fade a={m.a + 14} b={m.b}>
                <div style={{ paddingTop: 40 }}>
                  <Brand size={36} />
                </div>
              </Fade>
            </div>
          </AbsoluteFill>
        );
      return (
        <AbsoluteFill key={key}>
          <AbsoluteFill
            style={{
              background: "#000",
              opacity: 0.5 * glide(f, m.a, m.a + 30),
            }}
          />
          <AbsoluteFill
            style={{ alignItems: "center", justifyContent: "center" }}
          >
            <Fade a={m.a} b={m.b + 99} rise={34}>
              <div
                style={{
                  ...face(190, 760, 90),
                  color: paper,
                  whiteSpace: "nowrap",
                }}
              >
                Peak Mantle
              </div>
            </Fade>
            <Fade a={m.a + 22} b={m.b + 99}>
              <div style={{ paddingTop: 62 }}>
                <Brand size={44} />
              </div>
            </Fade>
            <Fade a={m.a + 40} b={m.b + 99}>
              <div
                style={{ ...text(38, 460), color: "#c4c7ce", paddingTop: 44 }}
              >
                humanbeingaudio.com
              </div>
            </Fade>
          </AbsoluteFill>
        </AbsoluteFill>
      );
    });
};

export const PeakMantle = () => {
  const f = useCurrentFrame();
  return (
    <AbsoluteFill style={{ background: bg }}>
      {film.shots.map((shot, i) => {
        const end = film.shots[i + 1]?.at ?? film.frames;
        return (
          <Sequence
            key={i}
            from={shot.at}
            durationInFrames={end - shot.at}
            premountFor={20}
          >
            {shot.kind === "blend" ? (
              <Blend src={shot.src} />
            ) : shot.kind === "graph" ? (
              <Graph
                name={shot.src}
                graphs={film.graphs}
                at={shot.at}
                sync={shot.sync}
              />
            ) : (
              <Plane shot={shot} length={end - shot.at} />
            )}
          </Sequence>
        );
      })}
      <Marks />
      <AbsoluteFill
        style={{
          background: "#000",
          opacity:
            1 -
            glide(f, 0, 10) * (1 - glide(f, film.frames - 26, film.frames - 2)),
        }}
      />
      <Audio src={asset("mix.wav")} />
    </AbsoluteFill>
  );
};

export const PeakMantlePoster = () => (
  <AbsoluteFill style={{ background: "#000", color: paper }}>
    <Img src={asset("poster-land.jpg")} style={{ width: 1920 }} />
    <AbsoluteFill
      style={{
        background:
          "linear-gradient(90deg,rgba(0,0,0,.9) 8%,rgba(0,0,0,.55) 42%,transparent 72%)",
      }}
    />
    <div style={{ position: "absolute", left: 96, top: 88 }}>
      <Brand size={42} />
    </div>
    <div style={{ position: "absolute", left: 88, top: 330 }}>
      <div style={face(238, 770, 84)}>
        Peak
        <br />
        Mantle
      </div>
      <div style={{ ...text(58, 560), color: orange, paddingTop: 48 }}>
        Loud, without going soft
      </div>
    </div>
  </AbsoluteFill>
);
