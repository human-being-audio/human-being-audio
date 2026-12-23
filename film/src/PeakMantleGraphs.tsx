import type { ReactNode } from "react";
import { AbsoluteFill, Easing, interpolate, useCurrentFrame } from "remotion";
import { face, paper } from "./Design";

// Every array is measured by peak-mantle/graphs.py from what Live played.
type Pair = {
  a: number[];
  b: number[];
  peakA: number;
  peakB: number;
  lufsA: number;
  lufsB: number;
};
export type Graphs = {
  gain: { wave: number[]; gr: number[]; bars: number };
  work: { a: number[]; b: number[]; maxA: number; maxB: number };
  shave: Pair;
  room: {
    a: number[];
    b: number[];
    gapA: number;
    gapB: number;
    lufsA: number;
    lufsB: number;
  };
  bass: Record<
    "kick" | "lowA" | "lowB" | "growlA" | "growlB" | "wholeLow" | "wholeGrowl",
    number[]
  > & { dropLow: number; dropGrowl: number };
  voice: { text: string; a: number; b: number }[];
  voicePeak: number[];
  snap: Pair & { samples: number };
  mixed: Pair;
  ab: Pair;
};
type Props = { name: string; graphs: Graphs; at: number; sync?: number };

const orange = "#f48221";
const teal = "#5cc8c2";
const green = "#8ccf75";
const grey = "#7d828e";
const soft = "#b9bcc4";
const X = 96;
const WIDE = 1728;
const ease = Easing.bezier(0.3, 0, 0.12, 1);
const go = (f: number, a: number, b: number, from = 0, to = 1) =>
  interpolate(f, [a, b], [from, to], {
    easing: ease,
    extrapolateLeft: "clamp",
    extrapolateRight: "clamp",
  });
const type = (size: number, weight = 480) => ({
  ...face(size, weight, 96),
  lineHeight: 1.15,
  letterSpacing: "-.008em",
});
const db = (v: number) => {
  const tenths = Math.round(v * 10);
  return (tenths > 0 ? "+" : tenths < 0 ? "−" : "") + Math.abs(v).toFixed(1);
};

const line = (v: number[], y: (n: number) => number, w = WIDE) =>
  v
    .map(
      (n, i) =>
        `${i ? "L" : "M"}${((i / (v.length - 1)) * w).toFixed(1)} ${y(n).toFixed(1)}`,
    )
    .join("");
const mirror = (v: number[], mid: number, tall: number) =>
  line(v, (n) => mid - n * tall) +
  [...v]
    .reverse()
    .map(
      (n, i) =>
        `L${((1 - i / (v.length - 1)) * WIDE).toFixed(1)} ${(mid + n * tall).toFixed(1)}`,
    )
    .join("") +
  "Z";
const under = (v: number[], y: (n: number) => number, base: number) =>
  `${line(v, y)}L${WIDE} ${base}L0 ${base}Z`;

const Page = ({
  title,
  foot,
  children,
}: {
  title: string;
  foot?: string;
  children: ReactNode;
}) => {
  const f = useCurrentFrame();
  const p = go(f, 0, 14);
  return (
    <AbsoluteFill style={{ background: "#08090b", color: paper }}>
      <div
        style={{
          ...face(68, 690, 94),
          position: "absolute",
          left: X,
          top: 84,
          opacity: p,
          transform: `translateY(${(1 - p) * 16}px)`,
          whiteSpace: "nowrap",
          lineHeight: 1.1,
        }}
      >
        {title}
      </div>
      {children}
      <div
        style={{
          ...type(27, 400),
          position: "absolute",
          left: X,
          bottom: 44,
          color: "#868a95",
        }}
      >
        {foot ?? "Measured from the recording you're hearing"}
      </div>
    </AbsoluteFill>
  );
};

const Plot = ({
  y,
  h,
  children,
  show = 1,
}: {
  y: number;
  h: number;
  children: ReactNode;
  show?: number;
}) => (
  <svg
    width={WIDE}
    height={h}
    viewBox={`0 0 ${WIDE} ${h}`}
    style={{ position: "absolute", left: X, top: y, overflow: "visible" }}
  >
    <defs>
      <clipPath id={`show${y}`}>
        <rect x={-4} y={-60} width={(WIDE + 8) * show} height={h + 120} />
      </clipPath>
    </defs>
    <g clipPath={`url(#show${y})`}>{children}</g>
  </svg>
);

const Name = ({
  x = X,
  y,
  children,
  color = soft,
  size = 36,
  right,
  p = 1,
  weight = 540,
}: {
  x?: number;
  y: number;
  children: ReactNode;
  color?: string;
  size?: number;
  right?: boolean;
  p?: number;
  weight?: number;
}) => (
  <div
    style={{
      ...type(size, weight),
      position: "absolute",
      ...(right ? { right: X } : { left: x }),
      top: y,
      color,
      opacity: p,
      whiteSpace: "nowrap",
      fontVariantNumeric: "tabular-nums",
    }}
  >
    {children}
  </div>
);

const useHead = (at: number, sync?: number) =>
  ((((useCurrentFrame() + at - (sync ?? at)) % 168) + 168) % 168) / 168;

const Gain = ({ graphs, at, sync }: Props) => {
  const { wave, gr } = graphs.gain;
  const head = useHead(at, sync);
  const i = Math.min(gr.length - 1, Math.floor(head * gr.length));
  const held = Math.max(...gr.slice(Math.max(0, i - 6), i + 1));
  return (
    <Page title="Every big hit turns the whole kit down">
      <Plot y={250} h={620}>
        <path d={mirror(wave, 330, 250)} fill="#3a3d46" />
        {[0, 3, 6, 9, 12].map((n) => (
          <g key={n}>
            <line
              x1={0}
              x2={WIDE}
              y1={n * 42}
              y2={n * 42}
              stroke="#262931"
              strokeWidth={2}
            />
          </g>
        ))}
        <path
          d={`${line(gr, (n) => n * 42)}L${WIDE} 0L0 0Z`}
          fill={orange}
          fillOpacity={0.24}
        />
        <path
          d={line(gr, (n) => n * 42)}
          fill="none"
          stroke={orange}
          strokeWidth={5}
          strokeLinejoin="round"
        />
        <line
          x1={head * WIDE}
          x2={head * WIDE}
          y1={-20}
          y2={620}
          stroke={paper}
          strokeWidth={4}
        />
        <circle cx={head * WIDE} cy={gr[i] * 42} r={12} fill={paper} />
      </Plot>
      <Name y={884} color={orange} size={44} weight={660}>
        Gain taken by the limiter
      </Name>
      <Name y={872} right color={orange} size={64} weight={720}>
        {held < 0.05 ? "0.0" : "−" + held.toFixed(1)} dB
      </Name>
    </Page>
  );
};

const Work = ({ graphs }: Props) => {
  const f = useCurrentFrame();
  const { a, b, maxA, maxB } = graphs.work;
  const rows: [string, number[], number, number, string][] = [
    ["Limiter on its own", a, maxA, 0, grey],
    ["Peaks clipped first", b, maxB, 82, orange],
  ];
  return (
    <Page title="How hard the limiter is working">
      {rows.map(([name, v, most, start, color], k) => {
        const p = go(f, start, start + 14);
        const y = 262 + k * 350;
        return (
          <div key={name} style={{ opacity: p }}>
            <Name y={y - 6} size={42} color={paper} weight={600}>
              {name}
            </Name>
            <Name
              y={y - 28}
              right
              size={74}
              weight={720}
              color={k ? orange : paper}
            >
              {(most * go(f, start + 4, start + 40)).toFixed(1)} dB
            </Name>
            <Plot y={y + 76} h={208} show={go(f, start + 4, start + 48)}>
              <line
                x1={0}
                x2={WIDE}
                y1={0}
                y2={0}
                stroke="#3a3d46"
                strokeWidth={2}
              />
              <path
                d={under(v, (n) => n * 16, 0)}
                fill={color}
                fillOpacity={0.3}
              />
              <path
                d={line(v, (n) => n * 16)}
                fill="none"
                stroke={color}
                strokeWidth={4}
              />
            </Plot>
          </div>
        );
      })}
    </Page>
  );
};

const Waves = ({
  title,
  a,
  b,
  tone,
  second,
  foot,
  left,
  right,
  roof,
  gain = 1,
  over,
}: {
  title: string;
  a: number[];
  b: number[];
  tone: string;
  second: number;
  foot?: string;
  left: [string, string, string];
  right: [string, string, string];
  roof?: number;
  gain?: number;
  over?: boolean;
}) => {
  const f = useCurrentFrame();
  const q = go(f, second, second + 22);
  const p = go(f, 2, 24);
  const before = (
    <path
      d={mirror(a, 200, 190 * gain)}
      fill={grey}
      fillOpacity={over ? 1 : 0.62}
    />
  );
  return (
    <Page title={title} foot={foot}>
      <Plot y={270} h={400} show={p}>
        {roof && (
          <>
            <line
              x1={0}
              x2={WIDE}
              y1={200 - roof * 190 * gain}
              y2={200 - roof * 190 * gain}
              stroke={paper}
              strokeWidth={3}
              strokeDasharray="4 12"
            />
            <line
              x1={0}
              x2={WIDE}
              y1={200 + roof * 190 * gain}
              y2={200 + roof * 190 * gain}
              stroke={paper}
              strokeWidth={3}
              strokeDasharray="4 12"
            />
          </>
        )}
        {!over && before}
        <path
          d={mirror(b, 200, 190 * gain * q)}
          fill={tone}
          fillOpacity={0.9 * q}
        />
        {over && before}
      </Plot>
      {[left, right].map(([name, big, small], k) => (
        <div key={name} style={{ opacity: k ? q : p }}>
          <Name
            x={X + k * 900}
            y={716}
            size={38}
            color={k ? tone : soft}
            weight={600}
          >
            {name}
          </Name>
          <Name
            x={X + k * 900}
            y={766}
            size={92}
            color={k ? tone : paper}
            weight={730}
          >
            {big}
          </Name>
          <Name x={X + k * 900} y={886} size={36} color={soft} weight={460}>
            {small}
          </Name>
        </div>
      ))}
    </Page>
  );
};

const Room = ({ graphs }: Props) => {
  const f = useCurrentFrame();
  const { a, b, gapA, gapB, lufsA, lufsB } = graphs.room;
  const y = (n: number) => 500 * Math.min(1, Math.max(0, (-6 - n) / 58));
  const q = go(f, 128, 156);
  const mix = a.map((v, i) => v + (b[i] - v) * q);
  return (
    <Page title="The gaps come up, the hits stay put">
      <Plot y={256} h={500} show={go(f, 0, 30)}>
        {[-12, -24, -36, -48, -60].map((n) => (
          <line
            key={n}
            x1={0}
            x2={WIDE}
            y1={y(n)}
            y2={y(n)}
            stroke="#1e2027"
            strokeWidth={2}
          />
        ))}
        <path d={under(mix, y, 500)} fill={green} fillOpacity={0.62} />
        <path d={under(a, y, 500)} fill="#555a66" />
        <path
          d={line(mix, y)}
          fill="none"
          stroke={green}
          strokeWidth={4}
          strokeLinejoin="round"
        />
      </Plot>
      <Name y={794} size={36}>
        Level between the hits
      </Name>
      <Name y={840} size={78} weight={720} color={paper}>
        {db(gapA)}
        <span style={{ color: green, opacity: q }}>
          {"  →  "}
          {db(gapB)} dB
        </span>
      </Name>
      <Name x={1130} y={794} size={36} p={go(f, 200, 222)}>
        Loudness overall
      </Name>
      <Name
        x={1130}
        y={840}
        size={78}
        weight={720}
        color={paper}
        p={go(f, 200, 222)}
      >
        {db(lufsA)}
        {"  →  "}
        {db(lufsB)} LUFS
      </Name>
    </Page>
  );
};

const Kicks = ({ kick, h }: { kick: number[]; h: number }) => (
  <path d={under(kick, (n) => h - n * h, h)} fill={paper} fillOpacity={0.13} />
);

const Lane = ({
  y,
  h,
  name,
  ghost,
  v,
  kick,
  color,
  head,
  number,
  p = 1,
}: {
  y: number;
  h: number;
  name: string;
  ghost?: number[];
  v: number[];
  kick: number[];
  color: string;
  head: number;
  number?: string;
  p?: number;
}) => (
  <div style={{ opacity: p }}>
    <Name y={y - 60} size={40} color={color} weight={620}>
      {name}
    </Name>
    {number && (
      <Name y={y - 80} right size={66} color={color} weight={720}>
        {number}
      </Name>
    )}
    <Plot y={y} h={h}>
      <Kicks kick={kick} h={h} />
      {ghost && (
        <path
          d={line(ghost, (n) => h - n * h)}
          fill="none"
          stroke={grey}
          strokeWidth={3}
          strokeDasharray="3 9"
        />
      )}
      <path d={under(v, (n) => h - n * h, h)} fill={color} fillOpacity={0.34} />
      <path
        d={line(v, (n) => h - n * h)}
        fill="none"
        stroke={color}
        strokeWidth={4}
        strokeLinejoin="round"
      />
      <line x1={0} x2={WIDE} y1={h} y2={h} stroke="#3a3d46" strokeWidth={2} />
      <line
        x1={head * WIDE}
        x2={head * WIDE}
        y1={-14}
        y2={h + 14}
        stroke={paper}
        strokeWidth={4}
      />
    </Plot>
  </div>
);

const yellow = "#e8d34a";
const Bass = ({ name, graphs, at, sync }: Props) => {
  const f = useCurrentFrame();
  const g = graphs.bass;
  const head = useHead(at, sync);
  if (name === "clash")
    return (
      <Page title="The kick and the bass, below 110 Hz">
        <Lane
          y={360}
          h={540}
          name="Bass"
          v={g.lowA}
          kick={[]}
          color={yellow}
          head={head}
        />
        <Plot y={360} h={540}>
          <path
            d={under(g.kick, (n) => 540 - n * 540, 540)}
            fill={paper}
            fillOpacity={0.62}
          />
          <line
            x1={head * WIDE}
            x2={head * WIDE}
            y1={-14}
            y2={554}
            stroke={orange}
            strokeWidth={4}
          />
        </Plot>
        <Name x={X + 130} y={300} size={40} color={paper} weight={620}>
          Kick
        </Name>
      </Page>
    );
  const all = name === "whole";
  const p = go(f, all ? 58 : 130, all ? 74 : 148);
  return (
    <Page
      title={
        all ? "Duck the whole bass, and everything dips" : "Only the lows move"
      }
      foot={
        all
          ? "An illustration: the same dip applied to the whole bass"
          : "Deepest point after each kick, measured from the recording you're hearing"
      }
    >
      <Lane
        y={360}
        h={210}
        name="Lows"
        ghost={g.lowA}
        v={all ? g.wholeLow : g.lowB}
        kick={g.kick}
        color={yellow}
        head={head}
        number={all ? undefined : db(g.dropLow) + " dB"}
      />
      <Lane
        y={720}
        h={210}
        name="Growl, 400 Hz and up"
        ghost={g.growlA}
        v={all ? g.wholeGrowl : g.growlB}
        kick={g.kick}
        color={orange}
        head={head}
        number={all ? undefined : db(g.dropGrowl) + " dB"}
        p={p}
      />
    </Page>
  );
};

const Voice = ({ graphs }: Props) => {
  const f = useCurrentFrame();
  const w = (n: number) => ((n + 34) / 26) * 980;
  return (
    <Page
      title="Quiet lines come up most"
      foot="Loudness of each line in the recording you just heard, in LUFS"
    >
      {graphs.voice.map((v, i) => {
        const y = 268 + i * 166;
        const p = go(f, 4 + i * 6, 24 + i * 6);
        const q = go(f, 36 + i * 8, 66 + i * 8);
        return (
          <div key={v.text} style={{ opacity: p }}>
            <Name y={y + 4} size={36} color={paper} weight={520}>
              <div style={{ whiteSpace: "normal", width: 560 }}>{v.text}</div>
            </Name>
            <Plot y={y} h={110}>
              <rect
                x={620}
                y={0}
                width={w(v.a) * p}
                height={40}
                rx={4}
                fill={grey}
              />
              <rect
                x={620}
                y={52}
                width={(w(v.a) + (w(v.b) - w(v.a)) * q) * (q > 0 ? 1 : 0)}
                height={40}
                rx={4}
                fill={green}
              />
            </Plot>
            <Name x={X + 640 + w(v.a)} y={y - 1} size={34}>
              {db(v.a)}
            </Name>
            <Name
              x={X + 640 + w(v.b)}
              y={y + 51}
              size={34}
              color={green}
              weight={680}
              p={q}
            >
              {db(v.b)}
            </Name>
          </div>
        );
      })}
    </Page>
  );
};

const Snap = ({ graphs }: Props) => {
  const f = useCurrentFrame();
  const s = graphs.snap;
  const q = go(f, 16, 50);
  const y = (n: number) => 230 - n * 250;
  const pk = (d: number) => 10 ** (d / 20);
  return (
    <Page
      title="The same snap, spread out in time"
      foot={`20 milliseconds of the recording you're hearing. The plug-in counts stored samples, so it reads ${db(s.samples)} dB`}
    >
      <Plot y={240} h={460}>
        <line
          x1={0}
          x2={WIDE}
          y1={y(0)}
          y2={y(0)}
          stroke="#262931"
          strokeWidth={2}
        />
        <path d={line(s.a, y)} fill="none" stroke={grey} strokeWidth={3} />
        <path
          d={line(s.b, y)}
          fill="none"
          stroke={teal}
          strokeWidth={5}
          opacity={q}
        />
        <line
          x1={0}
          x2={WIDE}
          y1={y(pk(s.peakA))}
          y2={y(pk(s.peakA))}
          stroke={grey}
          strokeWidth={2}
          strokeDasharray="4 12"
        />
        <line
          x1={0}
          x2={WIDE}
          y1={y(pk(s.peakB))}
          y2={y(pk(s.peakB))}
          stroke={teal}
          strokeWidth={2}
          strokeDasharray="4 12"
          opacity={q}
        />
      </Plot>
      <Name y={750} size={36}>
        True peak
      </Name>
      <Name y={796} size={84} weight={720} color={paper}>
        {db(s.peakA)}
        <span style={{ color: teal, opacity: q }}>
          {"  →  "}
          {db(s.peakB)} dB
        </span>
      </Name>
      <Name x={1080} y={750} size={36} p={go(f, 92, 112)}>
        Loudness
      </Name>
      <Name
        x={1080}
        y={796}
        size={84}
        weight={720}
        color={paper}
        p={go(f, 92, 112)}
      >
        {db(s.lufsA)}
        {"  →  "}
        {db(s.lufsB)}
        <span style={{ fontSize: 48 }}> LUFS</span>
      </Name>
    </Page>
  );
};

export const Graph = (props: Props) => {
  const g = props.graphs;
  switch (props.name) {
    case "gain":
      return <Gain {...props} />;
    case "work":
      return <Work {...props} />;
    case "room":
      return <Room {...props} />;
    case "voice":
      return <Voice {...props} />;
    case "snap":
      return <Snap {...props} />;
    case "shave":
      return (
        <Waves
          title="What's gone is the tips"
          a={g.shave.a}
          b={g.shave.b}
          tone={orange}
          second={20}
          left={[
            "Before",
            db(g.shave.peakA) + " dB peak",
            db(g.shave.lufsA) + " LUFS",
          ]}
          right={[
            "12 dB of Drive, Auto-Gain on",
            db(g.shave.peakB) + " dB peak",
            db(g.shave.lufsB) + " LUFS",
          ]}
          gain={1.3}
        />
      );
    case "mixed":
      return (
        <Waves
          title="On a finished drum loop, the peaks grow"
          foot="The drum loop from the start, through the plug-in's engine. The dotted line is 0 dB."
          a={g.mixed.a}
          b={g.mixed.b}
          tone={teal}
          second={46}
          left={["Before", db(g.mixed.peakA) + " dB peak", ""]}
          right={["Dispersion at 100%", db(g.mixed.peakB) + " dB peak", ""]}
          roof={1}
          over
          gain={0.9}
        />
      );
    case "ab":
      return (
        <Waves
          title="Same loudness, lower peaks"
          a={g.ab.a}
          b={g.ab.b}
          tone={orange}
          second={34}
          left={[
            "Before",
            db(g.ab.peakA) + " dB peak",
            db(g.ab.lufsA) + " LUFS",
          ]}
          right={[
            "After",
            db(g.ab.peakB) + " dB peak",
            db(g.ab.lufsB) + " LUFS",
          ]}
          gain={2.3}
        />
      );
    default:
      return <Bass {...props} />;
  }
};
