"use client";

import { useCallback, useEffect, useRef, useState } from "react";
import { preload } from "react-dom";

import { stems } from "../../lib/arrangement.ts";
import type { Takes } from "../../lib/lessons.ts";
import type { Hearing, LoopStatus } from "../../lib/loop-order.ts";
import { dispatchPlay, onPlay } from "../../lib/play-event.ts";
import type { Practice, GuideSlug } from "../../lib/practice.ts";
import { startAlignedLoop } from "../aligned-loop.ts";
import type { AlignedLoop } from "../aligned-loop.ts";
import { TakeDiagram } from "./take-diagram.tsx";

export const claim = (slug: string) => {
  dispatchPlay(slug);
};

export const Film = ({
  slug,
  title,
  visual,
  duration = "0:39",
}: {
  slug: string;
  title: string;
  visual: string;
  duration?: string;
}) => {
  const ref = useRef<HTMLVideoElement>(null);
  const source = `${slug}:lesson`;
  useEffect(
    () =>
      onPlay((playing) => {
        if (playing !== source) {
          ref.current?.pause();
        }
      }),
    [source]
  );
  const base = `/learn/${slug}`;
  // The poster opens the guide and is the page's largest paint; a <video> with preload="none"
  // asks for it only once the element is parsed, and at low priority.
  preload(`${base}/poster.webp`, { as: "image", fetchPriority: "high" });
  return (
    <figure className="guide-film">
      <video
        aria-label={title}
        ref={ref}
        controls
        playsInline
        preload="none"
        width="1920"
        height="1080"
        poster={`${base}/poster.webp`}
        onPlay={() => {
          claim(source);
        }}
      >
        <source src={`${base}/film.mp4`} type="video/mp4" />
        <track
          kind="captions"
          label="English"
          srcLang="en"
          src={`${base}/film.vtt`}
        />
      </video>
      <figcaption className="mono">
        Watch the lesson · {duration} · English CC
        <span>{visual}</span>
      </figcaption>
    </figure>
  );
};

interface Session {
  context: AudioContext;
  bus: GainNode;
  loop: AlignedLoop | null;
  frame: number;
}

interface Choice {
  take: number;
  mix: boolean;
  mono?: boolean;
  audible?: boolean[];
  // The takes a blind test draws from.
  blind?: readonly number[];
}
const takes = ["x", "y", "z"];
const tracks = {
  stems: stems.map(([slug]) => slug),
  master: takes,
  comparison: [...takes, ...takes.map((id) => `solo-${id}`)],
  loop: ["a", "b", "c", "backing"],
  challenge: ["x", "y", "z", "backing"],
};
const hearingOf = (
  keys: readonly string[],
  { audible, blind = [], mix, take }: Choice
): Hearing => {
  const heard = keys.filter(
    (_, i) => audible?.[i] ?? (i === take || (mix && i === 3))
  );
  const level = audible ? 0.9 : 0.74;
  return {
    levels: Object.fromEntries(heard.map((key) => [key, level])),
    together: keys.filter((_, i) => blind.includes(i)),
  };
};

interface Intro {
  slug: string;
  takes: Takes;
  clues: Takes;
  mixCue: string;
}
interface Exercise {
  slug: GuideSlug;
  practice: Practice;
}

export const useLoop = (slug: string, mode: keyof typeof tracks) => {
  const session = useRef<Session | null>(null);
  const progress = useRef<HTMLDivElement>(null);
  const [choice, setChoice] = useState<Choice>({
    take: 0,
    mix: mode === "challenge",
    audible: mode === "stems" ? tracks.stems.map(() => true) : undefined,
  });
  const latest = useRef(choice);
  const select = (next: Choice) => {
    latest.current = next;
    setChoice(next);
    if (session.current) {
      session.current.bus.channelCount = next.mono === true ? 1 : 2;
      session.current.loop?.hear(hearingOf(tracks[mode], next));
    }
  };
  const [status, setStatus] = useState<"idle" | "error" | LoopStatus>("idle");
  const loaded = useRef(new Map<string, AudioBuffer>());
  const source = `${slug}:${mode}`;
  const close = useCallback(() => {
    const live = session.current;
    if (!live) {
      return;
    }
    session.current = null;
    cancelAnimationFrame(live.frame);
    live.loop?.stop();
    void live.context.close();
    if (progress.current) {
      progress.current.style.transform = "scaleX(0)";
    }
  }, []);
  const stop = useCallback(() => {
    close();
    setStatus("idle");
  }, [close]);
  useEffect(() => {
    const stopListening = onPlay((playing) => {
      if (playing !== source) {
        stop();
      }
    });
    return () => {
      stopListening();
      close();
    };
  }, [source, close, stop]);
  const play = async () => {
    if (session.current) {
      stop();
      return;
    }
    setStatus("loading");
    claim(source);
    let ctx: AudioContext;
    try {
      ctx = new AudioContext();
    } catch {
      setStatus("error");
      return;
    }
    const live: Session = {
      context: ctx,
      bus: ctx.createGain(),
      loop: null,
      frame: 0,
    };
    session.current = live;
    try {
      await ctx.resume();
      if (session.current !== live) {
        return;
      }
      const root =
        mode === "loop" || mode === "challenge" ? `${slug}/audio` : slug;
      live.bus.channelCountMode = "explicit";
      live.bus.channelCount = latest.current.mono === true ? 1 : 2;
      live.bus.connect(ctx.destination);
      const loop = startAlignedLoop(
        {
          context: ctx,
          files: new Map(
            tracks[mode].map((key) => [key, `/learn/${root}/${key}.flac`])
          ),
          loaded: loaded.current,
          onError: () => {
            close();
            setStatus("error");
          },
          onStatus: setStatus,
          output: live.bus,
        },
        hearingOf(tracks[mode], latest.current)
      );
      live.loop = loop;
      const animate = () => {
        if (progress.current) {
          progress.current.style.transform = `scaleX(${loop.phase()})`;
        }
        live.frame = requestAnimationFrame(animate);
      };
      animate();
    } catch {
      if (session.current === live) {
        close();
        setStatus("error");
      }
    }
  };
  return { choice, select, play, progress, status };
};

const initial = [0, 1, 2];

export const Loop = (props: Intro | Exercise) => {
  const exercise = "practice" in props;
  const mode = exercise ? "challenge" : "loop";
  const { choice, select, play, progress, status } = useLoop(props.slug, mode);
  const playButton = useRef<HTMLButtonElement>(null);
  const [order, setOrder] = useState(initial);
  const [revealed, setRevealed] = useState(false);
  const retry = () => {
    const [a, b, c] = order;
    const options = [
      [a, c, b],
      [b, a, c],
      [b, c, a],
      [c, a, b],
      [c, b, a],
    ];
    const next = options[Math.floor(Math.random() * options.length)];
    setOrder(next);
    select({ take: next[0], mix: true });
    setRevealed(false);
    playButton.current?.focus({ preventScroll: true });
    playButton.current?.scrollIntoView({ block: "nearest" });
  };
  const labels = exercise ? ["Take 1", "Take 2", "Take 3"] : props.takes;
  let cue: string;
  if (exercise) {
    cue = props.practice.listen;
  } else {
    cue = choice.mix ? props.mixCue : props.clues[choice.take];
  }
  const running = status === "playing" || status === "loading";
  return (
    <div className="listen-deck">
      <div className="listen-head">
        <button
          ref={playButton}
          className="listen-play"
          onClick={() => {
            void play();
          }}
          type="button"
        >
          <span aria-hidden="true">{running ? "■" : "▶"}</span>
          {running ? "Stop" : "Play"} {mode}
        </button>
        <button
          className="listen-mix"
          type="button"
          role="switch"
          aria-checked={choice.mix}
          onClick={() => {
            select({ ...choice, mix: !choice.mix });
          }}
        >
          In the mix <span aria-hidden="true" />
        </button>
      </div>
      <div className="listen-line" aria-hidden="true">
        <div ref={progress} />
      </div>
      <fieldset
        className="listen-tabs"
        aria-label={exercise ? "Compare takes" : "Switch takes"}
      >
        {labels.map((take, i) => (
          <button
            key={take}
            type="button"
            aria-label={take}
            aria-pressed={choice.take === order[i]}
            onClick={() => {
              select({ ...choice, take: order[i] });
            }}
          >
            {!exercise && (
              <span aria-hidden="true" className="mono">
                {"ABC"[i]}
              </span>
            )}
            {take}
          </button>
        ))}
      </fieldset>
      {status === "error" ? (
        <p role="alert">
          The audio couldn’t play. Check your audio settings and connection,
          then try again.
        </p>
      ) : (
        <p aria-live="polite">
          {status === "loading" ? "Loading audio…" : cue}
        </p>
      )}
      {exercise && (
        <div className="challenge-result">
          {revealed && (
            <>
              <output>
                <strong>
                  Take {order.indexOf(choice.take) + 1} ·{" "}
                  {props.practice.settings[choice.take]}
                </strong>{" "}
                {props.practice.reasons[choice.take]}
              </output>
              <p className="target-take">
                {choice.take === props.practice.target
                  ? "Your pick matches the brief."
                  : `Compare with take ${order.indexOf(props.practice.target) + 1} for the brief.`}
              </p>
              <figure>
                {order.map((take, slot) => (
                  <div
                    key={take}
                    className={choice.take === take ? "is-chosen" : ""}
                  >
                    <span>
                      {slot + 1} · {props.practice.settings[take]}
                    </span>
                    <TakeDiagram slug={props.slug} take={take} />
                  </div>
                ))}
                <figcaption>{props.practice.caption}</figcaption>
              </figure>
              <p>{props.practice.principle}</p>
            </>
          )}
          <button
            type="button"
            aria-expanded={revealed}
            onClick={() => {
              if (revealed) {
                retry();
                return;
              }
              setRevealed(true);
            }}
          >
            {revealed ? "Shuffle and retry" : "Reveal the settings"}
          </button>
        </div>
      )}
    </div>
  );
};
