import { Audio } from "@remotion/media";
import {
  AbsoluteFill,
  Img,
  Sequence,
  staticFile,
  useCurrentFrame,
} from "remotion";
import { Brand, face, mono, move, paper, ramp } from "./Design";
import { Editor, Movie, type Shot } from "./Performance";

const asset = (name: string) => staticFile("hx/" + name);
const copper = "#ffab77",
  sand = "#ffda94",
  ice = "#76eee4";
const shots: Shot[] = [
  [3, "Night Ferry   /   Bass", "One low F", copper, 0, 0, 1280],
  [
    3.85,
    "Night Ferry   /   Harmonics 3–7",
    "Listen for two pulses",
    copper,
    15,
    47,
    900,
  ],
  [
    6.65,
    "Night Ferry   /   Harmonics 8–20",
    "Bring in five",
    sand,
    15,
    47,
    900,
  ],
  [
    7.45,
    "Night Ferry   /   Harmonics 21–128",
    "Eight at the top",
    ice,
    15,
    47,
    900,
  ],
  [8.88, "Night Ferry   /   Timing", "Pull Split down", copper, 365, 405, 911],
  [10.97, "Night Ferry   /   Split 0%", "Free detune", sand, 0, 55, 1280],
  [12.37, "Night Ferry   /   Timing", "Lock to the bar", ice, 15, 47, 900],
  [
    13.93,
    "Night Ferry   /   Split 100%",
    "Change the pitch",
    copper,
    0,
    0,
    1280,
  ],
  [15, "Triptych   /   Chords", "Hold F minor 7", sand, 0, 0, 1280],
  [15.95, "Triptych   /   Shear", "Lean back", sand, 370, 390, 900],
  [17.48, "Triptych   /   Shear", "Push forward", ice, 15, 47, 900],
  [18.96, "Triptych   /   Chords", "Keep the pulse", copper, 0, 0, 1280],
  [21, "Fire Escape   /   Arpeggiator", "Four held notes", ice, 0, 0, 1280],
  [22, "Fire Escape   /   Velocity", "Seven steps", copper, 370, 397, 900],
  [24, "Fire Escape   /   Velocity", "Three rests", sand, 370, 397, 900],
  [25, "Fire Escape   /   Arpeggiator", "Change the chord", ice, 0, 0, 1280],
  [27, "Call Sign   /   Lead", "Land on F", copper, 0, 0, 1280],
  [28.32, "Call Sign   /   Vowel", "Open the vowel", ice, 364, 410, 900],
  [30.91, "Call Sign   /   Vowel", "Keep the pitch", sand, 365, 410, 900],
  [32.55, "Call Sign   /   Lead", "Let go", copper, 0, 0, 1280],
  [35, "Night Ferry   /   In the mix", "Follow the bass", copper, 0, 0, 1280],
  [
    36.96,
    "Night Ferry   /   In the mix",
    "Bass, chords and arp",
    ice,
    15,
    47,
    900,
  ],
  [39.94, "Night Ferry   /   In the mix", "One last turn", sand, 0, 0, 1280],
];
const sections: [number, number, string, number][] = [
  [3, 15, "ferry", 60],
  [15, 21, "chord", 0],
  [21, 27, "seven", 0],
  [27, 33, "vowel", 0],
  [35, 41, "riff", 60],
];

const Name = ({ end = false }: { end?: boolean }) => (
  <AbsoluteFill
    style={{
      background:
        "linear-gradient(90deg,#05070afa 1%,#05070adc 27%,#05070a58 49%,transparent 69%)",
      color: paper,
    }}
  >
    <div style={{ position: "absolute", left: 88, top: 80 }}>
      <Brand size={41} />
    </div>
    <div style={{ position: "absolute", left: 82, top: 421 }}>
      <div style={{ ...mono(32), color: copper, marginBottom: 35 }}>
        Additive synthesizer
      </div>
      <div style={face(170, 780, 78)}>HBA-3X12</div>
      {end ? (
        <div style={{ ...face(45, 560, 95), marginTop: 63, color: ice }}>
          humanbeingaudio.com
        </div>
      ) : (
        <div style={{ ...face(62, 550, 93), marginTop: 40 }}>
          Three clocks. One note.
        </div>
      )}
    </div>
  </AbsoluteFill>
);
export const HarmonicsPoster = () => (
  <AbsoluteFill>
    <Img src={asset("machine.jpg")} style={{ width: 1920 }} />
    <Name />
  </AbsoluteFill>
);

export const Harmonics = () => {
  const f = useCurrentFrame();
  return (
    <AbsoluteFill style={{ background: "#06080b", color: paper }}>
      <Audio src={asset("mix.wav")} />
      <Sequence durationInFrames={180}>
        <Movie src={asset("machine.mp4")} />
        <AbsoluteFill
          style={{ opacity: move(f, 72, 86) * (1 - ramp(f, 164, 180)) }}
        >
          <Name />
        </AbsoluteFill>
      </Sequence>
      {sections.map(([from, to, take, start]) => (
        <Sequence
          key={take}
          from={from * 60}
          durationInFrames={(to - from) * 60}
        >
          <Editor
            src={asset(take + ".mp4")}
            from={from}
            shots={shots}
            bpm={120}
            start={start}
            title="HBA-3X12"
          />
        </Sequence>
      ))}
      <Sequence from={33 * 60} durationInFrames={120}>
        <Movie src={asset("machine.mp4")} start={180} />
      </Sequence>
      <Sequence from={41 * 60}>
        <AbsoluteFill style={{ opacity: 1 - ramp(f, 2540, 2580) }}>
          <Sequence durationInFrames={120}>
            <Movie src={asset("machine.mp4")} start={300} />
          </Sequence>
        </AbsoluteFill>
        <AbsoluteFill
          style={{ opacity: move(f, 2460, 2474) * (1 - ramp(f, 2625, 2639)) }}
        >
          <Name end />
        </AbsoluteFill>
      </Sequence>
    </AbsoluteFill>
  );
};
