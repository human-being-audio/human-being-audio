"use client";

import { useCallback, useEffect, useRef, useState } from "react";

import type { Takes } from "../../lib/lessons.ts";
import { PLAY_EVENT, getPlayEventSlug } from "../showcase-player.tsx";

const claim = (slug: string) => {
  window.dispatchEvent(new CustomEvent(PLAY_EVENT, { detail: { slug } }));
};

export const Film = ({
  slug,
  title,
  visual,
}: {
  slug: string;
  title: string;
  visual: string;
}) => {
  const ref = useRef<HTMLVideoElement>(null);
  const source = `${slug}:lesson`;
  useEffect(() => {
    const pause = (event: Event) => {
      if (getPlayEventSlug(event) !== source) {
        ref.current?.pause();
      }
    };
    window.addEventListener(PLAY_EVENT, pause);
    return () => {
      window.removeEventListener(PLAY_EVENT, pause);
    };
  }, [source]);
  const base = `/learn/${slug}`;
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
        Watch the lesson · 0:39 · English CC
        <span>{visual}</span>
      </figcaption>
    </figure>
  );
};

interface Session {
  context: AudioContext;
  gains: GainNode[];
  request: AbortController;
  frame: number;
}

interface Choice {
  take: number;
  mix: boolean;
}
const channels = ["a", "b", "c", "backing"];
const level = (index: number, { take, mix }: Choice) =>
  index === take || (mix && channels[index] === "backing") ? 0.74 : 0;

const switchTo = (session: Session, choice: Choice) => {
  const time = session.context.currentTime;
  for (const [i, gain] of session.gains.entries()) {
    gain.gain.cancelScheduledValues(time);
    gain.gain.setValueAtTime(gain.gain.value, time);
    gain.gain.linearRampToValueAtTime(level(i, choice), time + 0.016);
  }
};

export const Loop = ({
  slug,
  takes,
  clues,
  mixCue,
}: {
  slug: string;
  takes: Takes;
  clues: Takes;
  mixCue: string;
}) => {
  const session = useRef<Session | null>(null);
  const progress = useRef<HTMLDivElement>(null);
  const [choice, setChoice] = useState<Choice>({ take: 0, mix: false });
  const latest = useRef(choice);
  const select = (next: Choice) => {
    latest.current = next;
    setChoice(next);
    if (session.current) {
      switchTo(session.current, next);
    }
  };
  const [status, setStatus] = useState<
    "idle" | "loading" | "playing" | "error"
  >("idle");
  const [buffers, setBuffers] = useState<AudioBuffer[]>();
  const source = `${slug}:loop`;
  const close = useCallback(() => {
    const live = session.current;
    if (!live) {
      return;
    }
    session.current = null;
    cancelAnimationFrame(live.frame);
    live.request.abort();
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
    const pause = (e: Event) => {
      if (getPlayEventSlug(e) !== source) {
        stop();
      }
    };
    window.addEventListener(PLAY_EVENT, pause);
    return () => {
      window.removeEventListener(PLAY_EVENT, pause);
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
      request: new AbortController(),
      gains: [],
      frame: 0,
    };
    session.current = live;
    try {
      await ctx.resume();
      if (session.current !== live) {
        return;
      }
      const sounds =
        buffers ??
        (await Promise.all(
          channels.map(async (key) => {
            const response = await fetch(`/learn/${slug}/audio/${key}.flac`, {
              signal: live.request.signal,
            });
            if (!response.ok) {
              throw new Error("Missing example");
            }
            return await ctx.decodeAudioData(await response.arrayBuffer());
          })
        ));
      if (session.current !== live) {
        return;
      }
      setBuffers(sounds);
      const start = ctx.currentTime + 0.04;
      for (const [i, buffer] of sounds.entries()) {
        const voice = ctx.createBufferSource();
        voice.buffer = buffer;
        voice.loop = true;
        const gain = ctx.createGain();
        gain.gain.value = level(i, latest.current);
        voice.connect(gain).connect(ctx.destination);
        live.gains.push(gain);
        voice.start(start);
      }
      const animate = () => {
        const phase = Math.max(0, ctx.currentTime - start) / sounds[0].duration;
        if (progress.current) {
          progress.current.style.transform = `scaleX(${phase % 1})`;
        }
        live.frame = requestAnimationFrame(animate);
      };
      animate();
      setStatus("playing");
    } catch {
      if (session.current === live) {
        close();
        setStatus("error");
      }
    }
  };
  const cue = choice.mix ? mixCue : clues[choice.take];
  const running = status === "playing" || status === "loading";
  return (
    <div className="listen-deck">
      <div className="listen-head">
        <button
          className="listen-play"
          onClick={() => {
            void play();
          }}
          type="button"
        >
          <span aria-hidden="true">{running ? "■" : "▶"}</span>
          {running ? "Stop loop" : "Play loop"}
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
      <fieldset className="listen-tabs" aria-label="Switch takes">
        {takes.map((take, i) => (
          <button
            key={take}
            type="button"
            aria-label={take}
            aria-pressed={choice.take === i}
            onClick={() => {
              select({ ...choice, take: i });
            }}
          >
            <span aria-hidden="true" className="mono">
              {"ABC"[i]}
            </span>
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
    </div>
  );
};
