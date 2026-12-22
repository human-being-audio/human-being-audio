import { useEffect, useState } from "react";
import {
  AbsoluteFill,
  Img,
  Sequence,
  staticFile,
  useCurrentFrame,
  useDelayRender,
} from "remotion";
import { loadFont } from "@remotion/fonts";
import { Wordmark } from "./Wordmark";
import { Video, Audio } from "@remotion/media";
import { Brand, face, ink, mono, move, paper, ramp } from "./Design";
import direction from "../series/direction.json";
import cuts from "../series/takes/cuts.json";
import effects from "../series/effects/chapters.json";
import instruments from "../series/instruments/chapters.json";
import studio from "../../studio.json";

void loadFont({
  family: "Editor Inter",
  url: new URL(
    "../../modules/visage-ui/fonts/Inter-Regular.ttf",
    import.meta.url,
  ).href,
  weight: "400",
});

type Slug = keyof typeof direction;
type Props = { slug: Slug };
type Chapter = {
  title: string;
  detail: string;
  before?: string;
  after?: string;
  source: string;
};
const chapters: Record<Slug, Chapter[]> = { ...effects, ...instruments };
export const slugs = Object.keys(direction) as Slug[];
const title = (slug: Slug) => studio.products[slug].name;
const path = (slug: Slug, name: string) =>
  staticFile("sessions/" + slug + "/" + name);
const num = (n: number) => String(n).padStart(2, "0");
const full = {
  position: "absolute",
  width: 1920,
  height: 1080,
  left: 0,
  top: 0,
} as const;
const mask =
  "linear-gradient(32deg,#040509fa 6%,#040509d9 28%,transparent 70%),radial-gradient(ellipse at 5% 0%,#080912e8,transparent 50%)";
const pad = (x: number, y: number) => ({
  position: "absolute" as const,
  left: x,
  top: y,
});
const variants: Record<string, number> = {
  pulse: 14,
  orbit: 204,
  fold: 159,
  bloom: 198,
  flare: 338,
  drift: 257,
};
const look = (slug: Slug) => {
  const { tint, metal } = direction[slug];
  const [r, g, b] = [1, 3, 5].map((i) => parseInt(tint.slice(i, i + 2), 16));
  const hue =
    (Math.atan2(Math.sqrt(3) * (g - b), 2 * r - g - b) * 180) / Math.PI;
  return "hue-rotate(" + Math.round(hue - variants[metal]) + "deg)";
};
const Header = ({ slug }: { slug: Slug }) => (
  <div
    style={{
      ...pad(80, 57),
      width: 1760,
      display: "flex",
      alignItems: "center",
      justifyContent: "space-between",
    }}
  >
    <Brand size={35} />
    <span style={{ ...mono(23), textShadow: "0 0 16px black,0 1px 3px black" }}>
      Session {num(slugs.indexOf(slug) + 1)}
      <span style={{ color: direction[slug].tint }}>
        {" "}
        / {num(slugs.length)}
      </span>
    </span>
  </div>
);

type Wave = { trace: number[][] };
const Scope = ({
  trace,
  now,
  tint,
  w,
  h,
  step = 4,
}: {
  trace: number[][];
  now: number;
  tint: string;
  w: number;
  h: number;
  step?: number;
}) => {
  const count = Math.ceil(w / 5),
    mid = Math.floor(count * 0.38);
  const line = Array.from({ length: count }, (_, i) => {
    const pos = now * 8 + (i - mid) * step;
    const row = trace[Math.floor(pos / 8)];
    const n = row ? Math.max(...row.slice(pos % 8, (pos % 8) + step)) : 0;
    const v = Math.max(1, Math.round((n * h) / 514));
    return "M" + (5 * i + 1) + " " + (h / 2 - v) + "v" + 2 * v;
  });
  return (
    <svg width={w} height={h}>
      <path d={line.slice(0, mid).join("")} stroke={tint} strokeWidth={3} />
      <path
        d={line.slice(mid).join("")}
        stroke={tint}
        strokeOpacity={0.34}
        strokeWidth={3}
      />
      <path
        stroke={paper}
        strokeWidth={2}
        d={"M" + (5 * mid + 1) + " 0v" + h}
      />
    </svg>
  );
};

const Hero = ({ slug, trace }: Props & Wave) => {
  const f = useCurrentFrame();
  const { role, metal, tint } = direction[slug];
  const name = title(slug);
  const show = move(f, 4, 23);
  const end = move(f, 148, 168);
  const size = Math.min(288, Math.round(2540 / name.length));
  const k = slugs.indexOf(slug);
  return (
    <AbsoluteFill style={{ background: ink, color: paper, overflow: "hidden" }}>
      <Video
        muted
        disallowFallbackToOffthreadVideo
        src={staticFile("sessions/" + metal + ".mp4")}
        style={{
          ...full,
          filter: look(slug),
          transform:
            "scale(" +
            (1.06 + end * 0.21) +
            ") scaleX(" +
            (k % 2 ? -1 : 1) +
            ")",
        }}
      />
      <AbsoluteFill style={{ background: mask }} />
      <Header slug={slug} />
      <div
        style={{
          ...pad(76, 0),
          top: "auto",
          bottom: 168 - 70 * end,
          opacity: 1 - end,
        }}
      >
        <div
          style={{
            ...mono(31),
            color: tint,
            marginLeft: 7,
            marginBottom: 22,
            opacity: move(f, 16, 30),
          }}
        >
          {role}
        </div>
        <div style={{ overflow: "hidden", paddingTop: 15 }}>
          <div
            style={{
              ...face(size, 710, 85),
              whiteSpace: "nowrap",
              transform: "translateY(" + (1 - show) * 1.2 + "em)",
            }}
          >
            {name}
          </div>
        </div>
      </div>
      <div style={{ ...pad(80, 914), width: 1760, opacity: 1 - end }}>
        <Scope trace={trace} now={f} tint={tint} w={1760} h={100} step={2} />
      </div>
      {[0, 1, 2, 3].map((i) => (
        <div
          key={i}
          style={{
            ...pad(0, 270 * i),
            height: 271,
            width: 1920 * move(f, 152 + 2 * i, 167),
            background: ink,
          }}
        />
      ))}
    </AbsoluteFill>
  );
};

const Take = ({ slug, i, trace }: Props & Wave & { i: number }) => {
  const f = useCurrentFrame();
  const now = 168 + 336 * i + f;
  const chapter = chapters[slug][i];
  const dry = Boolean(chapter.before) && f < 168;
  const status = dry ? chapter.before : chapter.after;
  const tint = dry ? "#e1e4ef" : direction[slug].tint;
  const shot = cuts[slug].shots[i];
  const [x, y, w, h] = "focus" in shot && shot.focus ? shot.focus : cuts[slug].focus;
  const tight = chapter.before
    ? f < 168 || f >= 252
    : i === 1
      ? f < 168
      : f >= 168;
  const t = chapter.before && f >= 252 ? f - 252 : f % 168;
  const duration = chapter.before && f >= 168 ? 84 : 168;
  const e = move(t, 0, 15),
    d = ramp(t, 0, duration);
  const dx = (i % 2 ? -1 : 1) * (d - 0.5);
  const power = Math.max(...trace[now]) / 255;
  const type = chapter.title;
  const width = Math.min(1728 / w, 600 / h);
  const long = type.split(" ").reduce((n, v) => Math.max(v.length, n), 0);
  const angle = dx * (tight ? 3.1 : 7);
  const box = tight
    ? {
        ...pad((1920 - width * w) / 2, 472 - (h * width) / 2),
        width: w * width,
        height: h * width,
      }
    : { ...pad(502, 104), width: 1392, height: 870 };
  const gain = tight ? width : 1392 / 2560;
  return (
    <AbsoluteFill style={{ color: paper, background: ink, overflow: "hidden" }}>
      <Img
        src={staticFile("metal/thumb.png")}
        style={{
          ...full,
          opacity: 0.09,
          transform: "scale(1.48) translateX(" + dx * 9 + "%)",
          filter: "grayscale(1)",
        }}
      />
      <AbsoluteFill
        style={{
          background:
            "radial-gradient(ellipse at " +
            (tight ? "44% 30%" : "83% 61%") +
            ", " +
            tint +
            "39,transparent 72%)",
          opacity: 0.54 + power * 0.3,
        }}
      />
      <div
        style={{
          ...box,
          overflow: "hidden",
          outline: "1px solid #ffffff38",
          borderRadius: 13,
          boxShadow: "0px 24px 50px #000a",
          transform:
            "perspective(4700px) rotateY(" +
            angle +
            "deg) scale(" +
            (1.014 - 0.024 * d + 0.028 * (1 - e)) +
            ")",
          filter: dry ? "grayscale(1) brightness(.78)" : "none",
        }}
      >
        <Video
          muted
          disallowFallbackToOffthreadVideo
          name="Instrument or effect editor"
          src={path(slug, i + 1 + ".mp4")}
          style={{
            ...pad(tight ? -x * gain : 0, tight ? -y * gain : 0),
            width: 2560 * gain,
            height: 1600 * gain,
          }}
        />
        {!tight && <Wordmark title={title(slug)} gain={gain} />}
        {!tight && slug === "hba-2x9" && i === 2 && (
          <svg
            style={{ ...pad(114 * gain, 1143 * gain), background: "#0b0b0d" }}
            width={612 * gain}
            height={34 * gain}
            viewBox="0 0 612 34"
          >
            <text
              x={6}
              y={26}
              fontFamily="Editor Inter"
              fontSize={23}
              fontWeight={400}
              fill="#727174"
            >
              LFOs and macros to {title(slug)}&apos;s continuous controls.
            </text>
          </svg>
        )}
      </div>
      {tight ? (
        <>
          <div style={{ ...pad(80, 65), ...mono(26), color: tint }}>
            {num(i + 1)} / {title(slug)}
          </div>
          <div
            style={{
              position: "absolute",
              right: 84,
              top: 62,
              ...mono(29),
              color: tint,
            }}
          >
            {status ?? direction[slug].role}
          </div>
          <div style={{ ...pad(80, 833 + 24 * (1 - e)), opacity: e }}>
            <div style={{ ...face(type.length > 20 ? 76 : 88, 645, 88) }}>
              {type}
            </div>
            <div style={{ ...face(42, 450, 94), marginTop: 24, color: paper }}>
              {chapter.detail}
            </div>
          </div>
          <div style={{ ...pad(1340, 850) }}>
            <Scope
              trace={trace}
              tint={tint}
              w={498}
              h={128}
              now={now}
              step={2}
            />
          </div>
        </>
      ) : (
        <div style={{ ...pad(68, 0), width: 396, height: 1080 }}>
          <div style={{ ...pad(0, 94), ...mono(24), color: tint }}>
            {num(i + 1)} / {title(slug)}
          </div>
          <div
            style={{
              ...pad(0, 0),
              top: "48%",
              transform: "translateY(-46%) translateX(" + -30 * (1 - e) + "px)",
              opacity: e,
              width: 396,
            }}
          >
            {status ? (
              <div style={{ ...mono(24), marginBottom: 25, color: tint }}>
                {status}
              </div>
            ) : null}
            <div
              style={{
                ...face(Math.min(96, Math.floor(650 / long)), 692, 82),
                lineHeight: 1.02,
                textWrap: "balance",
              }}
            >
              {type}
            </div>
            <div
              style={{
                ...face(38, 445, 94),
                lineHeight: 1.2,
                marginTop: 29,
                width: 372,
                textWrap: "balance",
                color: "#e4e4e9",
              }}
            >
              {chapter.detail}
            </div>
          </div>
          <div style={pad(0, 804)}>
            <Scope trace={trace} tint={tint} w={355} h={134} now={now} />
          </div>
        </div>
      )}
      <div
        style={{
          ...pad(0, 1074),
          height: 6,
          width: (1920 * (f + 1)) / 336,
          background: tint,
        }}
      />
    </AbsoluteFill>
  );
};

const Detail = ({ slug }: Props) => {
  const f = useCurrentFrame();
  const { detail, shots, focus } = cuts[slug];
  if (typeof detail === "string") {
    return (
      <Img
        src={path(slug, "detail.webp")}
        style={{
          ...full,
          transform: "scale(" + (1.14 - 0.14 * ramp(f, 0, 84)) + ")",
        }}
      />
    );
  }
  const shot = shots[detail.shot - 1];
  const [x, y, w, h] = "focus" in shot && shot.focus ? shot.focus : focus;
  const zoom = Math.max(1920 / w, 1080 / h) * (1.01 - 0.01 * ramp(f, 0, 84));
  return (
    <Video
      muted
      disallowFallbackToOffthreadVideo
      src={path(slug, detail.shot + ".mp4")}
      trimBefore={detail.trim}
      style={{
        ...pad(960 - (x + w / 2) * zoom, 540 - (y + h / 2) * zoom),
        width: 2560 * zoom,
        height: 1600 * zoom,
      }}
    />
  );
};

const Coda = ({ slug, trace }: Props & Wave) => {
  const f = useCurrentFrame(),
    now = f + 1176;
  const { tint } = direction[slug];
  const a = chapters[slug][3];
  const k = slugs.indexOf(slug);
  return (
    <AbsoluteFill style={{ background: ink, color: paper, overflow: "hidden" }}>
      <Sequence durationInFrames={168} name="Full mix">
        <Video
          muted
          disallowFallbackToOffthreadVideo
          name="Resonator"
          src={staticFile("metal/" + ["drop", "hook", "rise"][k % 3] + ".mp4")}
          style={{ ...full, transform: "scaleX(" + (k % 2 ? -1 : 1) + ")" }}
        />
        <AbsoluteFill style={{ background: mask }} />
        <div style={{ ...pad(80, 72), ...mono(26) }}>04 / {title(slug)}</div>
        <div
          style={{
            ...pad(76, 668 + move(f, 0, 18, 54, 0)),
            opacity: move(f, 0, 12),
          }}
        >
          <div
            style={{
              ...face(
                Math.min(166, Math.floor(2550 / a.title.length)),
                700,
                83,
              ),
              whiteSpace: "nowrap",
            }}
          >
            {a.title}
          </div>
          <div style={{ ...face(47, 480), marginTop: 15 }}>{a.detail}</div>
        </div>
        <div style={{ ...pad(78, 916) }}>
          <Scope
            trace={trace}
            tint={tint}
            w={1760}
            h={110}
            now={now}
            step={2}
          />
        </div>
      </Sequence>
      <Sequence from={168} durationInFrames={84} name="Detail">
        <Detail slug={slug} />
        <AbsoluteFill
          style={{
            background: "linear-gradient(transparent 47%,#050508f0 99%)",
          }}
        />
        <div style={pad(0, 826)}>
          <Scope
            trace={trace}
            tint={tint}
            w={1920}
            h={198}
            now={now}
            step={2}
          />
        </div>
      </Sequence>
      <Video
        muted
        disallowFallbackToOffthreadVideo
        name="Through the rings"
        src={staticFile("metal/tunnel.mp4")}
        from={252}
        durationInFrames={84}
        style={full}
      />
      <Sequence from={336} name="Signature">
        <AbsoluteFill
          style={{
            justifyContent: "center",
            alignItems: "center",
            opacity: move(f, 336, 355),
            transform: "translateY(" + move(f, 336, 362, 42, 0) + "px)",
          }}
        >
          <Brand size={104} />
          <div style={{ ...face(54, 540, 105), color: tint, marginTop: 47 }}>
            humanbeingaudio.com
          </div>
        </AbsoluteFill>
      </Sequence>
    </AbsoluteFill>
  );
};

export const Session = ({ slug }: Props) => {
  const { delayRender, continueRender, cancelRender } = useDelayRender();
  const [id] = useState(() => delayRender("Read musical transients"));
  const [traces, set] = useState<Wave>();
  useEffect(() => {
    fetch(path(slug, "measurements.json"))
      .then((r) => {
        if (!r.ok) throw Error("Mix " + slug + " before rendering");
        return r.json();
      })
      .then((data) => {
        set(data);
        continueRender(id);
      })
      .catch(cancelRender);
  }, [slug, continueRender, cancelRender, id]);
  if (!traces) return null;
  return (
    <AbsoluteFill style={{ backgroundColor: ink }}>
      <Sequence name="Title" durationInFrames={168}>
        <Hero slug={slug} {...traces} />
      </Sequence>
      {[0, 1, 2].map((i) => (
        <Sequence
          key={i}
          name={chapters[slug][i].title}
          from={168 + 336 * i}
          durationInFrames={336}
        >
          <Take slug={slug} i={i} {...traces} />
        </Sequence>
      ))}
      <Sequence name="Return" from={1176}>
        <Coda slug={slug} {...traces} />
      </Sequence>
      <Audio disallowFallbackToHtml5Audio src={path(slug, "mix.wav")} />
    </AbsoluteFill>
  );
};
