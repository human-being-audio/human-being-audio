import {
  AbsoluteFill,
  Audio,
  Composition,
  Img,
  OffthreadVideo,
  Sequence,
  registerRoot,
  staticFile,
  useCurrentFrame,
} from "remotion";
import chapters from "../learn/track/cuts.json";
import { face, mono, move, paper } from "./Design";

type Id = keyof typeof chapters;
const ids = Object.keys(chapters) as Id[];
const file = (id: Id, name: string) => staticFile("track/" + id + "/" + name);
const parts = [
  "Focus",
  "Isolate",
  "Take 1 / 3",
  "Take 2 / 3",
  "Take 3 / 3",
  "Editor detail",
  "Ableton Live 12",
  "Full mix",
  "Full mix",
  "Your turn",
];
const turns = ["x", "y", "z"];
const Compare = ({ id, active }: { id: Id; active: number }) => {
  const { accent } = chapters[id];
  const frame = useCurrentFrame();
  return (
    <div style={{ position: "absolute", top: 260, left: 90, right: 105 }}>
      {turns.map((name, i) => (
        <div
          key={name}
          style={{
            display: "flex",
            alignItems: "center",
            height: 186,
            color: i === active ? accent : paper,
            opacity: i === active ? 1 : 0.38,
          }}
        >
          <div style={{ width: 145, ...face(90, 670) }}>{"ABC"[i]}</div>
          <div style={{ flex: 1, position: "relative", height: 165 }}>
            <Img
              src={file(id, name + ".svg")}
              style={{ height: 165, width: "100%", opacity: 0.9 }}
            />
            {Array.from({ length: 65 }, (_, n) => (
              <div
                key={n}
                style={{
                  position: "absolute",
                  top: 0,
                  left: (n / 64) * 100 + "%",
                  bottom: 0,
                  width: n % 16 === 0 ? 3 : 2,
                  background: n % 16 === 0 ? "#ffffff55" : "#ffffff14",
                }}
              />
            ))}
            {i === active && (
              <div
                style={{
                  position: "absolute",
                  inset: 0,
                  right: (1 - frame / 168) * 100 + "%",
                  background: accent + "22",
                  borderRight: "5px solid " + accent,
                }}
              />
            )}
          </div>
        </div>
      ))}
    </div>
  );
};
const Shot = ({ id, index }: { id: Id; index: number }) => {
  const frame = useCurrentFrame();
  const edit = chapters[id];
  const [title, note] = edit.cuts[index];
  const { accent } = edit;
  const detail = index === 5;
  const step = Math.floor(frame / 10.5);
  const start = index === 1 || index === 8 ? 168 : 0;
  const end = index === 9;
  const focus = {
    "05": "25% 16%",
    "06": "25% 66%",
    "07": "29% 89%",
    "08": "70% 40%",
  }[id];
  return (
    <AbsoluteFill style={{ background: "#06090c", color: paper }}>
      {(index < 2 || index >= 7) && (
        <OffthreadVideo
          muted
          src={file(id, "plate.mp4")}
          trimBefore={start}
          style={{ width: 1920, height: 1080, opacity: end ? 0.29 : 1 }}
        />
      )}
      {index >= 2 && index <= 4 && <Compare id={id} active={index - 2} />}
      {(index === 5 || index === 6) && (
        <div
          style={{
            position: "absolute",
            left: 265,
            top: 218,
            width: 1390,
            height: 636,
            borderRadius: 17,
            overflow: "hidden",
            boxShadow: "0 0 130px " + accent + "28",
          }}
        >
          <Img
            src={file(id, detail ? "editor.webp" : "live.png")}
            style={{
              width: "100%",
              height: "100%",
              objectFit: detail ? "contain" : "cover",
              objectPosition: detail ? "50% 50%" : focus,
              transformOrigin: detail ? "50% 47%" : focus,
              transform:
                "scale(" + move(frame, 4, 153, 1, detail ? 1.32 : 1.85) + ")",
            }}
          />
        </div>
      )}
      <div
        style={{
          position: "absolute",
          top: 52,
          left: 80,
          right: 80,
          display: "flex",
          alignItems: "center",
          justifyContent: "space-between",
          ...mono(25),
        }}
      >
        <div
          style={{
            display: "flex",
            gap: 24,
            alignItems: "center",
            color: accent,
          }}
        >
          <Img src={staticFile("mark.svg")} style={{ width: 38, height: 38 }} />
          Blind Corner{"\u3000"} /{"\u3000"} {id}
          {"\u3000"} {edit.topic}
        </div>
        <div>{parts[index]}</div>
      </div>
      <div
        style={{
          position: "absolute",
          top: end ? 490 : 111,
          left: 80,
          right: 80,
          ...face(end ? 110 : 72, 700, 93),
          textAlign: end ? "center" : "left",
          transform: "translateY(" + move(frame, 0, 12, 12, 0) + "px)",
        }}
      >
        {title}
      </div>
      <div
        style={{
          position: "absolute",
          bottom: end ? 360 : 119,
          left: 60,
          right: 60,
          textAlign: "center",
          ...face(42, 520, 96),
          color: accent,
        }}
      >
        {note}
      </div>
      <div
        style={{
          display: "flex",
          gap: 19,
          position: "absolute",
          left: 80,
          right: 80,
          bottom: 61,
        }}
      >
        {Array.from({ length: 4 }, (_, bar) => (
          <div key={bar} style={{ display: "flex", flex: 1, gap: 5 }}>
            {Array.from({ length: 4 }, (_, beat) => (
              <div
                key={beat}
                style={{
                  flex: 1,
                  height: 9,
                  background: bar * 4 + beat <= step ? accent : "#ffffff30",
                  opacity: bar * 4 + beat === step ? 1 : 0.63,
                }}
              />
            ))}
          </div>
        ))}
      </div>
    </AbsoluteFill>
  );
};
const Lesson = ({ id }: { id: Id }) => (
  <AbsoluteFill>
    <Audio src={file(id, "lesson.wav")} />
    {chapters[id].cuts.map(([title], index) => (
      <Sequence
        key={title}
        from={index * 168}
        durationInFrames={168}
        name={title}
      >
        <Shot id={id} index={index} />
      </Sequence>
    ))}
  </AbsoluteFill>
);
const Root = () => (
  <>
    {ids.map((id) => (
      <Composition
        key={id}
        component={Lesson}
        id={"BlindCorner-" + id}
        defaultProps={{ id }}
        durationInFrames={1680}
        width={1920}
        height={1080}
        fps={30}
      />
    ))}
  </>
);
registerRoot(Root);
