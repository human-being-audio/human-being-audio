import {
  AbsoluteFill,
  Interactive,
  staticFile,
  useCurrentFrame,
} from "remotion";
import { Video } from "@remotion/media";
import { face, ink, mono, move, paper, ramp } from "./Design";
import { Trace, useMusic } from "./Signal";
import { Wordmark } from "./Wordmark";
import edit from "../edit.json";

export const Feature = ({ index }: { index: number }) => {
  const shot = edit.features[index];
  const { slug, role, tint, focus, dry, states } = shot;
  const f = useCurrentFrame();
  const frame = (index + 1) * 168 + f;
  const { names, traces } = useMusic();
  const title = names[slug];
  const bypass = dry !== undefined && f < dry;
  const line = states && dry ? states[bypass ? 0 : 1] : shot.line;
  const colour = bypass ? "#ebebed" : tint;
  const split = shot.cut;
  const reverse = shot.detailFirst;
  const close = reverse ? f < split : f >= split;
  const local = f >= split ? f - split : f;
  const p = move(local, 0, 18);
  const [x, y, w, h] = focus;
  const factor = 1780 / w;
  const slide = move(local, 0, 15, 38, 0);
  const nameSize =
    title.length > 7 && !title.includes(" ")
      ? Math.floor(784 / title.length)
      : 115;
  const pulse = Math.max(...traces[bypass ? "mix" : slug][frame]) / 255;
  const chapter = String(index + 1).padStart(2, "0");
  const meter = (
    <Trace
      track={bypass ? "mix" : slug}
      frame={frame}
      tint={colour}
      width={close ? 556 : 354}
      height={close ? 96 : 124}
      speed={close ? 2 : 4}
    />
  );
  return (
    <AbsoluteFill style={{ color: paper, background: ink, overflow: "hidden" }}>
      <AbsoluteFill
        style={{
          opacity: (close ? 0.19 : 0.135) + 0.044 * pulse,
          maskImage: close
            ? "linear-gradient(163deg,#0006,transparent 59%,#000)"
            : "linear-gradient(115deg,transparent 4%,#000 56%,#000)",
        }}
      >
        <Video
          name="Reflections"
          src={staticFile("metal/hook.mp4")}
          muted
          disallowFallbackToOffthreadVideo
          style={{
            width: 2400,
            height: 1350,
            position: "absolute",
            left: -170,
            top: -80,
            transform:
              "scaleX(" +
              (index % 2 === 0 ? 1 : -1) +
              ") rotate(" +
              (27 + index * 47) +
              "deg) scale(1.7)",
          }}
        />
      </AbsoluteFill>
      <AbsoluteFill
        style={{
          background:
            "radial-gradient(ellipse at " +
            (close ? "50% 34%" : "76% 46%") +
            ", " +
            colour +
            "36, " +
            colour +
            "10 44%, transparent 76%)",
          opacity: 0.66 + 0.28 * pulse,
        }}
      />
      <div
        style={{
          position: "absolute",
          left: 88,
          top: close ? 68 : 109,
          display: "flex",
          alignItems: "center",
          gap: 22,
          ...mono(25),
          color: colour,
        }}
      >
        <span>{chapter}</span>
        <div style={{ width: 66, height: 2, background: colour }} />
        {role}
      </div>
      <div
        style={
          close
            ? {
                position: "absolute",
                top: 459 - (h * factor) / 2,
                left: 70,
                scale: 1.025 - 0.045 * ramp(local, 0, 88),
                transform:
                  "perspective(4600px) rotateY(" +
                  (index % 2 === 0 ? -1 : 1) *
                    (2.3 - 4.6 * ramp(local, 0, 88)) +
                  "deg)",
                width: 1780,
                height: h * factor,
                overflow: "hidden",
                boxShadow: "0 20px 70px #0009",
                borderRadius: 12,
                outline: "1px solid #ffffff25",
              }
            : {
                position: "absolute",
                width: 1356,
                height: 847.5,
                top: 116,
                left: 507 + slide * 0.45,
                transform:
                  "perspective(3600px) rotateY(" +
                  (-7 + 7 * ramp(local, 0, 90)) +
                  "deg)",
                scale: 1.016 - 0.016 * p,
                overflow: "hidden",
                borderRadius: 13,
                outline: "1px solid #ffffff38",
                boxShadow: "0 36px 84px #000a,0 1px 2px #000",
              }
        }
      >
        <Video
          name="Live editor"
          muted
          disallowFallbackToOffthreadVideo
          src={staticFile("ui/" + slug + ".mp4")}
          style={{
            position: "absolute",
            left: close ? -x * factor : 0,
            top: close ? -y * factor : 0,
            width: close ? 2560 * factor : 1356,
            height: close ? 1600 * factor : 847.5,
          }}
        />
        {!close && <Wordmark title={title} gain={1356 / 2560} />}
      </div>
      {close ? (
        <>
          <div
            style={{
              position: "absolute",
              right: 88,
              top: 64,
              ...face(42, 620, 111),
            }}
          >
            {title}
          </div>
          <div
            style={{
              position: "absolute",
              left: 88,
              top: 844 + slide * 0.43,
              ...face(106, 585, 94),
              whiteSpace: "nowrap",
            }}
          >
            {shot.detail}
          </div>
          <div style={{ position: "absolute", right: 88, top: 828 }}>
            {meter}
          </div>
        </>
      ) : (
        <>
          <div
            style={{
              position: "absolute",
              top: 235,
              left: 84,
              width: 408,
              height: 301,
              display: "flex",
              justifyContent: "flex-end",
              flexDirection: "column",
            }}
          >
            {title.split(" ").map((word, i) => (
              <div
                key={word}
                style={{
                  overflow: "hidden",
                  paddingBottom: 19,
                  marginBottom: -19,
                }}
              >
                <Interactive.Div
                  name="Product name"
                  style={{
                    ...face(nameSize, 645, 79),
                    letterSpacing: "-.004em",
                    paddingTop: 10,
                    translate:
                      "0 " + move(local, i * 2, 14 + i * 2, 46, 0) + "px",
                  }}
                >
                  {word}
                </Interactive.Div>
              </div>
            ))}
          </div>
          <div
            style={{
              position: "absolute",
              top: 590,
              left: 88,
              width: 418,
              ...face(46, 475, 89),
              lineHeight: 1.15,
              color: colour,
            }}
          >
            {line}
          </div>
          <div style={{ position: "absolute", top: 810, left: 88 }}>
            {meter}
          </div>
        </>
      )}
    </AbsoluteFill>
  );
};
