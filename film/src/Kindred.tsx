import {
  AbsoluteFill,
  Easing,
  Img,
  Sequence,
  interpolate,
  staticFile,
  useCurrentFrame,
  useVideoConfig,
} from "remotion";
import { Audio, Video } from "@remotion/media";
import cut from "../kindred/cut.json";
import { Brand, face, mono, move, paper } from "./Design";

const asset = (name: string) => staticFile("kindred/" + name);
const bg = "#07070b";
const violet = "#a78bfa";
export const length = Math.round(cut.seconds * 30);

// Live's own points: the takes are 1920 x 1080 of them, two pixels each.
type Shot = {
  clip: string;
  at: number;
  seconds: number;
  start: number;
  rate: number;
  cam: number[][];
  even: boolean;
  cover: (number | string)[][];
  pointer?: number[][];
  presses?: number[][];
};
const shots = cut.shots as unknown as Shot[];

const between = (
  keys: number[][],
  t: number,
  ease = Easing.inOut(Easing.cubic),
) => {
  const next = keys.findIndex((k) => k[0] > t);
  if (next === 0 || keys.length === 1) return keys[0].slice(1);
  if (next < 0) return keys[keys.length - 1].slice(1);
  const a = keys[next - 1];
  const b = keys[next];
  const u = ease((t - a[0]) / Math.max(1e-6, b[0] - a[0]));
  return a.slice(1).map((v, i) => v + (b[i + 1] - v) * u);
};

const Arrow = ({ x, y, press }: { x: number; y: number; press: number }) => (
  <>
    {press < 1 && (
      <div
        style={{
          position: "absolute",
          left: x - 26,
          top: y - 26,
          width: 52,
          height: 52,
          borderRadius: 26,
          border: `2.5px solid ${violet}`,
          transform: `scale(${0.3 + press * 0.9})`,
          opacity: 1 - press,
        }}
      />
    )}
    <svg
      width={26}
      height={34}
      viewBox="0 0 26 34"
      style={{
        position: "absolute",
        left: x - 2.5,
        top: y - 2,
        filter: "drop-shadow(0 2px 3px #000a)",
      }}
    >
      <path
        d="M2.5 2 V25.5 L8.3 20.2 L12.2 29.4 L16.6 27.5 L12.7 18.5 H20.6 Z"
        fill="#fff"
        stroke="#111"
        strokeWidth={1.6}
        strokeLinejoin="round"
      />
    </svg>
  </>
);

const Take = ({ shot }: { shot: Shot }) => {
  const f = useCurrentFrame();
  const { fps } = useVideoConfig();
  const t = f / fps;
  const [x, y, w] = between(shot.cam, t, shot.even ? Easing.linear : undefined);
  const own = t * shot.rate;
  const press = Math.min(
    1,
    ...(shot.presses ?? [])
      .filter((p) => own >= p[0])
      .map((p) => (own - p[0]) / shot.rate / 0.45),
  );
  const at = shot.pointer?.length ? between(shot.pointer, own) : undefined;
  return (
    <AbsoluteFill style={{ background: bg, overflow: "hidden" }}>
      <div
        style={{
          position: "absolute",
          width: 1920,
          height: 1080,
          transformOrigin: "0 0",
          transform: `scale(${1920 / w}) translate(${-x}px, ${-y}px)`,
        }}
      >
        <Video
          muted
          disallowFallbackToOffthreadVideo
          src={asset(shot.clip + ".mp4")}
          trimBefore={Math.round(shot.start * fps)}
          playbackRate={shot.rate}
          style={{ width: 1920, height: 1080 }}
        />
        {shot.cover
          .filter(([a, b]) => t >= Number(a) && t < Number(b))
          .map(([, , left, top, width, height, color], i) => (
            <div
              key={i}
              style={{
                position: "absolute",
                left: Number(left),
                top: Number(top),
                width: Number(width),
                height: Number(height),
                ...(color === "blur"
                  ? { backdropFilter: "blur(9px)", background: "#1f1f21d8" }
                  : { background: String(color) }),
              }}
            />
          ))}
        {at && <Arrow x={at[0]} y={at[1]} press={press} />}
      </div>
    </AbsoluteFill>
  );
};

const Label = ({ title, seconds }: { title: string; seconds: number }) => {
  const f = useCurrentFrame();
  const out = seconds * 30;
  const u =
    move(f, 0, 14) *
    interpolate(f, [out - 10, out], [1, 0], {
      extrapolateLeft: "clamp",
      extrapolateRight: "clamp",
    });
  return (
    <div
      style={{
        position: "absolute",
        left: 72,
        bottom: 66,
        padding: "24px 34px 20px 30px",
        background: "#0a0a10f2",
        borderLeft: `5px solid ${violet}`,
        color: paper,
        opacity: u,
        transform: `translateX(${(1 - u) * -26}px)`,
      }}
    >
      <div style={face(58, 660, 96)}>{title}</div>
    </div>
  );
};

const End = () => {
  const f = useCurrentFrame();
  return (
    <AbsoluteFill
      style={{
        background: "#05050ac9",
        alignItems: "center",
        justifyContent: "center",
        color: paper,
        opacity: move(f, 0, 24),
      }}
    >
      <Brand size={52} />
      <div style={{ ...face(210, 720, 92), marginTop: 74 }}>Kindred</div>
      <div style={{ ...mono(28), marginTop: 46, color: violet }}>
        humanbeingaudio.com
      </div>
    </AbsoluteFill>
  );
};

export const KindredPoster = () => (
  <AbsoluteFill style={{ background: bg, color: paper }}>
    <Img src={asset("poster-beads.png")} style={{ opacity: 0.92 }} />
    <AbsoluteFill
      style={{
        background:
          "linear-gradient(90deg, #07070bf5 0%, #07070bd9 36%, #07070b00 74%)",
      }}
    />
    <div style={{ position: "absolute", left: 104, top: 96 }}>
      <Brand size={34} />
    </div>
    <div style={{ position: "absolute", left: 96, bottom: 108, width: 1100 }}>
      <div style={face(232, 720, 92)}>Kindred</div>
      <div style={{ ...face(66, 600, 96), marginTop: 34 }}>
        Your samples, by how they sound
      </div>
      <div style={{ ...mono(27), marginTop: 40, color: violet }}>
        Walkthrough in Ableton Live 12
      </div>
    </div>
  </AbsoluteFill>
);

export const Kindred = ({ sound = true }: { sound?: boolean }) => {
  const at = (s: number) => Math.round(s * 30);
  const end = cut.lines.find((l) => l.cue === "end2");
  return (
    <AbsoluteFill style={{ background: bg }}>
      {sound && <Audio src={asset("mix.wav")} />}
      {shots.map((s) => (
        <Sequence
          key={s.at}
          from={at(s.at)}
          durationInFrames={at(s.at + s.seconds) - at(s.at)}
          name={s.clip}
          premountFor={30}
        >
          <Take shot={s} />
        </Sequence>
      ))}
      {cut.labels.map((l) => (
        <Sequence
          key={l.at}
          from={at(l.at)}
          durationInFrames={at(l.seconds)}
          name={l.title}
        >
          <Label title={l.title} seconds={l.seconds} />
        </Sequence>
      ))}
      {end && (
        <Sequence from={at(end.at)} name="End">
          <End />
        </Sequence>
      )}
    </AbsoluteFill>
  );
};
