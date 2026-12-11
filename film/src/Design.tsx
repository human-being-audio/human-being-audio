import { loadFont } from "@remotion/fonts";
import {
  AbsoluteFill,
  Img,
  Interactive,
  staticFile,
  interpolate,
  Easing,
} from "remotion";
import edit from "../edit.json";
import type { CSSProperties } from "react";

void loadFont({
  family: "Anybody",
  url: staticFile("anybody.woff2"),
  weight: "100 900",
  stretch: "50% 150%",
});
void loadFont({
  family: "Martian Mono",
  url: staticFile("martian-mono.woff2"),
  weight: "100 800",
  stretch: "75% 112.5%",
});

export const ink = "#07080a";
export const paper = "#f8f8f5";
export const hot = "#ff5b35";
export const face = (
  size: number,
  weight = 650,
  width = 100,
): CSSProperties => ({
  fontFamily: "Anybody",
  fontSize: size,
  fontWeight: weight,
  fontVariationSettings: '"wdth" ' + width,
  letterSpacing: "-.018em",
  lineHeight: 0.92,
});
export const mono = (size: number): CSSProperties => ({
  fontFamily: "Martian Mono",
  fontSize: size,
  fontWeight: 480,
  letterSpacing: ".025em",
  textTransform: "uppercase",
});
export const move = (f: number, start: number, end: number, from = 0, to = 1) =>
  interpolate(f, [start, end], [from, to], {
    easing: Easing.bezier(0.18, 0.75, 0.14, 1),
    extrapolateLeft: "clamp",
    extrapolateRight: "clamp",
  });
export const ramp = (f: number, start: number, end: number) =>
  interpolate(f, [start, end], [0, 1], {
    extrapolateLeft: "clamp",
    extrapolateRight: "clamp",
  });

export const Brand = ({ size }: { size: number }) => (
  <div
    style={{
      display: "flex",
      alignItems: "center",
      gap: size * 0.45,
      whiteSpace: "nowrap",
      color: paper,
      ...face(size, 760, 140),
      letterSpacing: "-.01em",
    }}
  >
    <Img src={staticFile("mark.svg")} style={{ width: size * 1.6 }} />
    <span style={{ paddingTop: size * 0.18 }}>
      Human Being <span style={{ fontWeight: 360 }}>Audio</span>
    </span>
  </div>
);

export const Thumbnail = () => (
  <AbsoluteFill style={{ background: ink, color: paper, overflow: "hidden" }}>
    <Img
      src={staticFile("metal/thumb.png")}
      style={{ position: "absolute", width: 2310, left: 922, top: -92 }}
    />
    <AbsoluteFill
      style={{
        background:
          "linear-gradient(90deg,#030506 8%,rgba(3,5,6,.97) 37%,rgba(3,5,6,0) 62%)",
      }}
    />
    <div style={{ position: "absolute", left: 96, top: 93 }}>
      <Brand size={48} />
    </div>
    <div style={{ position: "absolute", left: 88, top: 366 }}>
      <Interactive.Div
        name="Products"
        style={{
          ...face(212, 695, 77),
          letterSpacing: ".002em",
          textTransform: "uppercase",
          whiteSpace: "nowrap",
        }}
      >
        {edit.features.length} plugins
      </Interactive.Div>
      <Interactive.Div
        name="Drop"
        style={{
          ...face(268, 710, 83),
          letterSpacing: ".002em",
          textTransform: "uppercase",
          color: hot,
        }}
      >
        {edit.cover}
      </Interactive.Div>
    </div>
  </AbsoluteFill>
);
