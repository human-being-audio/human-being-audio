import type { ReactNode } from "react";
import { AbsoluteFill, useCurrentFrame } from "remotion";
import { Video } from "@remotion/media";
import { face, mono, move, paper } from "./Design";
const bg = "#090a0d";
// A camera rectangle is defined in the editor's own 1280 × 800 coordinates.
export type Shot = [number, string, string, string, number, number, number];
export const Movie = ({ src, start = 0 }: { src: string; start?: number }) => (
  <Video
    muted
    disallowFallbackToOffthreadVideo
    src={src}
    trimBefore={start}
    style={{ width: "100%", height: "100%" }}
  />
);
const Ruler = ({ bar, color }: { bar: number; color: string }) => (
  <div style={{ display: "flex", gap: 9, marginTop: 21 }}>
    {Array.from({ length: 16 }, (_, i) => (
      <div
        key={i}
        style={{
          height: 14,
          width: 32,
          background:
            i === Math.floor((bar % 1) * 16)
              ? color
              : i % 4 === 0
                ? "#83848a"
                : "#3a3c44",
        }}
      />
    ))}
  </div>
);

type Timeline = {
  src: string;
  from: number;
  bpm: number;
  title: ReactNode;
  shots: Shot[];
  start?: number;
};
export const Editor = ({ src, from, bpm, title, shots, start }: Timeline) => {
  const frame = (b: number) => Math.round((b * 30 * 240) / bpm);
  const f = useCurrentFrame() + frame(from);
  const bar = (f * bpm) / 7200;
  const j = shots.filter(([at]) => frame(at) <= f).length - 1;
  const [at, tag, text, color, ...rect] = shots[j];
  const last = shots[j - 1];
  const [x, y, w] = rect.map((v, k) =>
    last && at !== from
      ? move(f, frame(at), frame(at) + 10, Number(last[k + 4]), v)
      : v,
  );
  const wide = w === 1280 && y === 0;
  const zoom = move(w, 1238, 1280, 0, 1) * move(y, 0, 48, 1, 0);
  const width = 1752 - 480 * zoom;
  const height = (width * 800) / w;
  const inside = (width * 1280) / w;
  const top = 42;
  const edge = 796;
  return (
    <AbsoluteFill style={{ background: bg }}>
      <div
        style={{
          position: "absolute",
          top,
          left: (1920 - width) / 2,
          width,
          height: edge,
          overflow: "hidden",
          boxShadow: "0 0 0 1px #30323a,0 15px 50px #0007",
          borderRadius: wide ? 12 : 6,
        }}
      >
        <div
          style={{
            position: "absolute",
            width: inside,
            height,
            left: (-x * width) / w,
            top: (-y * width) / w,
          }}
        >
          <Movie src={src} start={start} />
        </div>
        {!wide && (
          <AbsoluteFill
            style={{
              background: "linear-gradient(transparent 88%,#090a0d 100%)",
            }}
          />
        )}
      </div>
      <div style={{ position: "absolute", top: 886, left: 84, color }}>
        <div style={mono(25)}>{tag}</div>
        <div style={{ ...face(69, 670, 96), color: paper, paddingTop: 20 }}>
          {text}
        </div>
      </div>
      <div style={{ position: "absolute", top: 911, right: 84, color: paper }}>
        <div
          style={{
            ...mono(22),
            display: "flex",
            justifyContent: "space-between",
          }}
        >
          <span>{title}</span>
          <span>{bpm} BPM</span>
        </div>
        <Ruler bar={bar} color={color} />
      </div>
    </AbsoluteFill>
  );
};
