import {
  AbsoluteFill,
  Sequence,
  staticFile,
  useCurrentFrame,
  Img,
} from "remotion";
import { Audio, Video } from "@remotion/media";
import { Brand, face, mono, move, paper } from "./Design";

const asset = (f: string) => staticFile("lc3/" + f);
const frame = (b: number) => Math.round((b * 30 * 240) / 172);
export const length = frame(64);
const hot = "#ff865a";
const bg = "#090a0d";
const aqua = "#5ee4d6";
const gold = "#ffc055";
const pink = "#ff88ad";
const violet = "#cd9aff";
const blue = "#68ccff";

// A camera rectangle is defined in the editor's own 1280 × 800 coordinates.
type Shot = [number, string, string, string, number, number, number];
const shots: Shot[] = [
  [4, "First Response", "The original break", hot, 0, 0, 1280],
  [6.65, "Pads   /   Hold", "Eighth → Ratchet", aqua, 55, 122, 585],
  [8.5, "03   /   Ratchet", "Tighten the roll", gold, 55, 122, 585],
  [9, "Pads   /   Release", "Back to the loop", hot, 0, 0, 1280],
  [10.48, "03   /   Ratchet", "Roll into the downbeat", gold, 200, 122, 585],
  [11.42, "04   /   Reverse", "Flip the last two beats", pink, 200, 122, 585],
  [15.08, "06   /   Half time", "Stretch out the groove", violet, 635, 122, 585],
  [18.32, "Pads   /   Hold", "Play the gaps", aqua, 0, 0, 1280],
  [20, "16 steps   /   Eighth", "Leave beats 1 and 3 dry", aqua, 0, 56, 1280],
  [22, "Eighth   /   Pad held", "Only 2 and 4 repeat", aqua, 0, 56, 1280],
  [26, "First Response", "Throw in a reverse", pink, 55, 55, 875],
  [27.3, "First Response", "Let it run", hot, 0, 0, 1280],
  [28, "Classic   /   Cut Breaks", "Follow the cuts", hot, 0, 0, 1280],
  [30.5, "CutProc11", "Cuts above. Input below.", aqua, 23, 55, 1234],
  [34, "Classic   /   Cut Breaks", "Listen for the stutter", gold, 0, 0, 1280],
  [
    36,
    "Phrase Player   /   Seed 360",
    "A four-bar conversation",
    violet,
    0,
    0,
    1280,
  ],
  [38, "Stretch   /   Reply", "Hold a hit, then answer", blue, 21, 55, 1238],
  [40, "Phrase Player   /   Bar 1", "Stretch on beat 4", violet, 54, 114, 586],
  [41, "Phrase Player   /   Bar 2", "Reply on beat 4", blue, 54, 114, 586],
  [42, "Phrase Player   /   Bar 3", "Stretch on beat 2", violet, 640, 114, 586],
  [43, "Phrase Player   /   Bar 4", "One more reply", blue, 640, 114, 586],
  [44, "First Response   /   Hold", "Play a fill", hot, 0, 0, 1280],
  [
    45,
    "Pads   /   MIDI notes 36–43",
    "Eight pads, eight notes",
    gold,
    26,
    55,
    1228,
  ],
  [48, "Recent Bars   /   WAV", "Choose 4B, then drag", hot, 615, 283, 640],
  [50, "Recent Bars   /   WAV", "Shift-drag one hit", hot, 54, 283, 758],
  [52, "First Response   /   In the mix", "The full break", hot, 0, 0, 1280],
  [
    54,
    "First Response   /   In the mix",
    "Ratchet → Half time",
    gold,
    200,
    55,
    880,
  ],
  [
    57,
    "First Response   /   In the mix",
    "Eighth → Reverse",
    pink,
    55,
    55,
    875,
  ],
  [59, "Livecut Redux 3.0", "Back to the one", hot, 0, 0, 1280],
];

const screens: [number, number, string][] = [
  [4, 20, "play"],
  [20, 28, "steps"],
  [28, 36, "classic"],
  [36, 44, "phrase"],
  [44, 52, "take"],
  [52, 60, "drop"],
];
const Movie = ({ name, start = 0 }: { name: string; start?: number }) => (
  <Video
    muted
    disallowFallbackToOffthreadVideo
    src={asset(name + ".mp4")}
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

const Editor = ({ name, from }: { name: string; from: number }) => {
  const f = useCurrentFrame() + frame(from);
  const bar = (f * 172) / 7200;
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
          <Movie name={name} />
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
          <span>
            Livecut Redux <span style={{ color: hot }}>3.0</span>
          </span>
          <span>172 BPM</span>
        </div>
        <Ruler bar={bar} color={color} />
      </div>
    </AbsoluteFill>
  );
};
export const LivecutPoster = () => (
  <AbsoluteFill style={{ background: bg, color: paper }}>
    <Img src={asset("machine.jpg")} style={{ width: 1920 }} />
    <AbsoluteFill
      style={{
        background:
          "linear-gradient(90deg,#040608f7 2%,#040608d9 31%,transparent 78%),linear-gradient(0deg,#050608a6,transparent 40%)",
      }}
    />
    <div style={{ position: "absolute", left: 90, top: 82 }}>
      <Brand size={43} />
    </div>
    <div style={{ position: "absolute", left: 83, top: 355 }}>
      <div style={{ ...mono(36), marginBottom: 42, color: hot }}>
        Free beat slicer
      </div>
      <div style={face(215, 780, 82)}>
        Livecut
        <br />
        Redux <span style={{ color: hot }}>3.0</span>
      </div>
    </div>
  </AbsoluteFill>
);

export const Livecut = () => {
  const f = useCurrentFrame();
  return (
    <AbsoluteFill style={{ color: paper, background: bg }}>
      <Audio src={asset("mix.wav")} />
      <Sequence durationInFrames={frame(4)}>
        <Movie name="machine" />
        <AbsoluteFill
          style={{
            background: "linear-gradient(0deg,#040509fd 0%,transparent 66%)",
          }}
        />
        <div
          style={{
            position: "absolute",
            left: 88,
            bottom: 85,
            transform: "translateY(" + move(f, 0, 15, 20, 0) + "px)",
          }}
        >
          <div style={{ ...mono(29), color: hot, marginBottom: 22 }}>
            Human Being Audio / Beat slicer
          </div>
          <div style={face(165, 730, 89)}>
            Livecut Redux <span style={{ color: hot }}>3.0</span>
          </div>
        </div>
      </Sequence>
      {screens.map(([a, b, name]) => (
        <Sequence
          key={name}
          from={frame(a)}
          durationInFrames={frame(b) - frame(a)}
        >
          <Editor name={name} from={a} />
        </Sequence>
      ))}
      <Sequence from={frame(52)} durationInFrames={frame(54) - frame(52)}>
        <Movie name="machine" start={168} />
      </Sequence>
      <Sequence from={frame(60)}>
        <Movie name="machine" start={168} />
        <AbsoluteFill
          style={{
            background: "#04050ad6",
            alignItems: "center",
            justifyContent: "center",
            opacity: move(f, frame(60), frame(60) + 12, 0, 1),
          }}
        >
          <Brand size={58} />
          <div style={{ ...face(134, 700, 95), marginTop: 88 }}>
            Livecut Redux <span style={{ color: hot }}>3.0</span>
          </div>
          <div style={{ ...mono(31), marginTop: 62 }}>Free download</div>
          <div style={{ ...face(61, 500), marginTop: 23, color: hot }}>
            humanbeingaudio.com
          </div>
        </AbsoluteFill>
      </Sequence>
    </AbsoluteFill>
  );
};
