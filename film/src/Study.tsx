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
import chapters from "../learn/edits.json";
import { face, mono, move, paper } from "./Design";

const order = "cabcbcc";
const phases = [
  "The question",
  "A   /   Reference",
  "B   /   Change",
  "C   /   Listen",
  "Starting preset",
  "Listen again",
  "Try it",
];
type Slug = keyof typeof chapters;
const slugs = Object.keys(chapters) as Slug[];
const Plate = ({ slug, index }: { slug: Slug; index: number }) => {
  const frame = useCurrentFrame();
  const edit = chapters[slug];
  const [title, note] = edit.cards[index];
  const path = (asset: string) => staticFile("learn/" + slug + "/" + asset);
  const beat = frame / 10.5;
  const accent = edit.accent;
  const [x, y] = edit.focus;
  const zoom = move(frame, 12, 138, 1, 1.65);
  const card = index === 4;
  return (
    <AbsoluteFill style={{ backgroundColor: "#06090d", color: paper }}>
      {card ? (
        <div
          style={{
            position: "absolute",
            left: 290,
            top: 208,
            width: 1340,
            height: 645,
            overflow: "hidden",
            borderRadius: 16,
            boxShadow: "0 0 120px " + accent + "21",
            border: "2px solid #ffffff20",
          }}
        >
          <Img
            src={path("editor.webp")}
            style={{
              width: "100%",
              height: "100%",
              objectFit: "cover",
              objectPosition: `${x * 100}% ${y * 100}%`,
              transform: `scale(${zoom})`,
              transformOrigin: `${x * 100}% ${y * 100}%`,
            }}
          />
        </div>
      ) : (
        <OffthreadVideo
          src={path(order[index] + ".mp4")}
          muted
          style={{ width: 1920, height: 1080 }}
        />
      )}
      <div
        style={{
          position: "absolute",
          top: 55,
          left: 80,
          right: 80,
          display: "flex",
          alignItems: "center",
          justifyContent: "space-between",
          ...mono(23),
        }}
      >
        <div
          style={{
            display: "flex",
            gap: 20,
            alignItems: "center",
            color: accent,
          }}
        >
          <Img src={staticFile("mark.svg")} style={{ width: 36, height: 36 }} />
          Field Guides{"\u3000"}/{"\u3000"}0{slugs.indexOf(slug) + 1}
          {"\u3000"} {edit.name}
        </div>
        <div>
          {phases[index]}
          {card ? "   /   " + edit.preset : ""}
        </div>
      </div>
      <div
        style={{
          position: "absolute",
          top: 109,
          left: 80,
          ...face(75, 690, 94),
          transform: `translateY(${move(frame, 0, 13, 11, 0)}px)`,
        }}
      >
        {title}
      </div>
      <div
        style={{
          position: "absolute",
          bottom: 125,
          left: 80,
          right: 80,
          textAlign: "center",
          ...face(42, 525, 99),
          color: accent,
        }}
      >
        {note}
      </div>
      <div
        style={{
          position: "absolute",
          left: 80,
          right: 80,
          bottom: 62,
          display: "flex",
          gap: 20,
        }}
      >
        {[0, 1, 2, 3].map((bar) => (
          <div key={bar} style={{ flex: 1, display: "flex", gap: 6 }}>
            {[0, 1, 2, 3].map((n) => (
              <div
                key={n}
                style={{
                  height: 8,
                  flex: 1,
                  background: bar * 4 + n <= beat ? accent : "#ffffff26",
                  opacity: bar * 4 + n === Math.floor(beat) ? 1 : 0.65,
                }}
              />
            ))}
          </div>
        ))}
      </div>
    </AbsoluteFill>
  );
};
const Study = ({ slug }: { slug: Slug }) => (
  <AbsoluteFill>
    <Audio src={staticFile("learn/" + slug + "/lesson.wav")} />
    {chapters[slug].cards.map(([title], i) => (
      <Sequence key={title} from={i * 168} durationInFrames={168} name={title}>
        <Plate slug={slug} index={i} />
      </Sequence>
    ))}
  </AbsoluteFill>
);
const Root = () => (
  <>
    {slugs.map((slug) => (
      <Composition
        key={slug}
        component={Study}
        id={"Study-" + slug}
        defaultProps={{ slug }}
        durationInFrames={168 * order.length}
        width={1920}
        height={1080}
        fps={30}
      />
    ))}
  </>
);
registerRoot(Root);
