import {
  AbsoluteFill,
  Img,
  Interactive,
  staticFile,
  useCurrentFrame,
} from "remotion";
import { Video } from "@remotion/media";
import edit from "../edit.json";
import { face, ink, paper, move, ramp, Brand, mono, hot } from "./Design";
import { Trace, useMusic } from "./Signal";

export const Hook = () => {
  const f = useCurrentFrame();
  const gone = ramp(f, 119, 136);
  return (
    <AbsoluteFill style={{ overflow: "hidden", color: paper, background: ink }}>
      <Video
        muted
        disallowFallbackToOffthreadVideo
        name="Rings"
        src={staticFile("metal/hook.mp4")}
        style={{ width: "100%", height: "100%" }}
      />
      <AbsoluteFill
        style={{
          opacity: 1 - gone,
          background:
            "linear-gradient(25deg,rgba(2,3,5,.96) 4%,rgba(2,3,6,.86) 32%,transparent 64%),radial-gradient(ellipse at 9% 0%,#030405ee,transparent 42%)",
        }}
      >
        <div style={{ position: "absolute", left: 92, top: 74 }}>
          <Brand size={36} />
        </div>
        <div style={{ position: "absolute", left: 84, top: 543 + gone * 44 }}>
          {[edit.headline, edit.subhead].map((line, i) => {
            const start = 10 + 32 * i;
            const p = move(f, start, start + 18);
            return (
              <div key={i} style={{ height: 199, overflow: "hidden" }}>
                <div
                  style={{
                    ...face(167, 672, 99),
                    letterSpacing: "-.015em",
                    translate: "0 " + (14 + 202 * (1 - p)) + "px",
                    color: i ? "#ff6946" : paper,
                  }}
                >
                  {line}
                </div>
              </div>
            );
          })}
        </div>
      </AbsoluteFill>
      {edit.features.map(({ tint, slug }, i) => {
        const start = 139 + 2 * i;
        const p = move(f, start, start + 16);
        return (
          <div
            key={slug}
            style={{
              position: "absolute",
              top: 154 * i,
              left: 0,
              height: 156,
              width: 1920,
              display: "flex",
              alignItems: "center",
              background: ink,
              clipPath: "inset(0 " + (1 - p) * 100 + "% 0 0)",
            }}
          >
            <Trace
              track={slug}
              frame={f}
              tint={tint}
              width={1920}
              height={132}
              speed={1}
            />
            <div
              style={{
                position: "absolute",
                right: 0,
                top: 0,
                height: "100%",
                width: (1 - p) * 1920 + 6,
                background: tint,
              }}
            />
          </div>
        );
      })}
    </AbsoluteFill>
  );
};

export const Rise = () => {
  const f = useCurrentFrame();
  return (
    <AbsoluteFill style={{ background: ink }}>
      <Video
        muted
        disallowFallbackToOffthreadVideo
        name="Rim travel"
        src={staticFile("metal/rise.mp4")}
        style={{ width: "100%", height: "100%" }}
      />
      <AbsoluteFill
        style={{
          background: "linear-gradient(0deg,#000b,transparent 24%)",
          opacity: 1 - ramp(f, 126, 160),
        }}
      >
        <div style={{ position: "absolute", bottom: 59, left: 86 }}>
          <Trace
            track="mix"
            frame={1344 + f}
            width={1748}
            height={102}
            tint={paper}
            speed={1}
          />
        </div>
      </AbsoluteFill>
    </AbsoluteFill>
  );
};

export const Drop = () => {
  return (
    <AbsoluteFill>
      <Video
        muted
        disallowFallbackToOffthreadVideo
        name="Orbit"
        src={staticFile("metal/drop.mp4")}
        style={{ width: "100%", height: "100%" }}
      />
    </AbsoluteFill>
  );
};

export const Reprise = () => {
  const f = useCurrentFrame();
  const { names } = useMusic();
  return (
    <AbsoluteFill style={{ overflow: "hidden", background: ink, color: paper }}>
      {edit.features.map(({ tint, slug }, i) => {
        const y = move(f, i * 2, 14 + i * 2, 34, 0);
        const off = ramp(f, 70 + i, 78 + i);
        return (
          <div
            key={slug}
            style={{
              position: "absolute",
              display: "flex",
              alignItems: "center",
              justifyContent: "space-between",
              top: 60 + 137 * i + y,
              left: 100,
              width: 1720,
              height: 137,
              opacity: 1 - off,
            }}
          >
            <span style={{ ...face(54, 583, 92), color: tint }}>
              {names[slug]}
            </span>
            <Trace
              track={slug}
              frame={1680 + f}
              width={1260}
              height={114}
              tint={tint}
              speed={8}
            />
          </div>
        );
      })}
    </AbsoluteFill>
  );
};

export const Collection = () => {
  const f = useCurrentFrame();
  const { names } = useMusic();
  const slugs = Object.keys(names);
  const pull = move(f, 0, 130, 1.87, 1.02) - (0.05 * f) / 168;
  const screens = [...slugs.slice(0, 9), "mark", ...slugs.slice(9)];
  return (
    <AbsoluteFill
      style={{ overflow: "hidden", background: "#111314", color: paper }}
    >
      <div
        style={{
          position: "absolute",
          top: 540 - 4 * 154,
          left: 960 - 6 * 244,
          width: 6 * 488,
          height: 4 * 308,
          transform:
            "perspective(3800px) rotateX(" +
            move(f, 0, 144, 24, 3) +
            "deg) rotateZ(" +
            move(f, 0, 168, -12, -3) +
            "deg) scale(" +
            pull +
            ")",
        }}
      >
        {screens.map((slug, i) => {
          const x = i % 6,
            y = Math.floor(i / 6);
          return (
            <div
              key={slug}
              style={{
                position: "absolute",
                width: 465,
                height: 291,
                background: ink,
                border: "1px solid #ffffff50",
                borderRadius: 10,
                boxShadow: "0 18px 32px #000b",
                overflow: "hidden",
                left: x * 488 + 12,
                top: y * 308 + 9,
                display: "flex",
                alignItems: "center",
                justifyContent: "center",
              }}
            >
              <Img
                src={staticFile(
                  slug === "mark" ? "mark.svg" : "ui/" + slug + ".webp",
                )}
                style={{ width: slug === "mark" ? 126 : "100%" }}
              />
            </div>
          );
        })}
      </div>
      <AbsoluteFill
        style={{
          background:
            "radial-gradient(ellipse at center,#030405f7 0%,#030405e8 35%,transparent 84%)",
          opacity: ramp(f, 17, 42),
          alignItems: "center",
          justifyContent: "center",
        }}
      >
        <div
          style={{
            display: "flex",
            alignItems: "center",
            gap: 55,
            translate: "0 " + move(f, 20, 68, 64, 0) + "px",
          }}
        >
          <span style={{ ...face(282, 680, 108), color: hot, paddingTop: 45 }}>
            {slugs.length}
          </span>
          <div>
            <Interactive.Div
              name="Catalog"
              style={{ ...face(103, 630, 96), marginTop: 38 }}
            >
              {edit.collection}
            </Interactive.Div>
            <Interactive.Div
              name="Formats"
              style={{ ...mono(27), color: "#ceced1", marginTop: 29 }}
            >
              {edit.formats}
            </Interactive.Div>
          </div>
        </div>
      </AbsoluteFill>
    </AbsoluteFill>
  );
};

export const Out = () => {
  const f = useCurrentFrame();
  return (
    <AbsoluteFill
      style={{
        background: ink,
        alignItems: "center",
        justifyContent: "center",
        color: paper,
      }}
    >
      <AbsoluteFill
        style={{
          background:
            "radial-gradient(ellipse 68% 70% at 50% 105%, #221931, transparent 75%)",
          opacity: move(f, 0, 60),
        }}
      />
      <div
        style={{
          position: "absolute",
          top: 389,
          opacity: ramp(f, 0, 14),
          scale: move(f, 0, 36, 0.93, 1),
        }}
      >
        <Brand size={87} />
      </div>
      <Interactive.Div
        name="URL"
        style={{
          ...face(59, 480, 103),
          color: paper,
          position: "absolute",
          top: 611,
          translate: "0 " + move(f, 17, 40, 21, 0) + "px",
          opacity: ramp(f, 17, 32),
        }}
      >
        {edit.url}
      </Interactive.Div>
      {edit.offer && (
        <div
          style={{ position: "absolute", top: 766, ...mono(28), color: hot }}
        >
          {edit.offer}
        </div>
      )}
    </AbsoluteFill>
  );
};
