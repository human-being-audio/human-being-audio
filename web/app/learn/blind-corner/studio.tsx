"use client";

import type { CSSProperties } from "react";
import { useEffect, useRef, useState } from "react";

import { locations, stems } from "../../../lib/blind-corner.ts";
import type { Chapter } from "../../../lib/blind-corner.ts";
import { PLAY_EVENT, getPlayEventSlug } from "../../showcase-player.tsx";
import { useLoop, claim } from "../player.tsx";

const root = "blind-corner";
const duration = 179.2;
const barTime = 1.4;
const clock = (seconds: number) =>
  `${Math.floor(seconds / 60)}:${String(Math.floor(seconds % 60)).padStart(2, "0")}`;

export const Transport = () => {
  const ref = useRef<HTMLAudioElement>(null);
  const [position, setPosition] = useState(0);
  const [playing, setPlaying] = useState(false);
  const [error, setError] = useState(false);
  useEffect(() => {
    const pause = (e: Event) => {
      if (getPlayEventSlug(e) !== root) {
        ref.current?.pause();
      }
    };
    window.addEventListener(PLAY_EVENT, pause);
    return () => {
      window.removeEventListener(PLAY_EVENT, pause);
    };
  }, []);
  const cue = (seconds?: number) => {
    const deck = ref.current;
    if (!deck) {
      return;
    }
    if (seconds !== undefined) {
      deck.currentTime = seconds;
      setPosition(seconds);
    } else if (!deck.paused) {
      deck.pause();
      return;
    }
    setError(false);
    deck.play().catch((error_: unknown) => {
      if (!(error_ instanceof DOMException && error_.name === "AbortError")) {
        setError(true);
      }
    });
  };
  const wave: CSSProperties & { "--played": string } = {
    "--played": `${Math.min(100, (position / duration) * 100)}%`,
  };
  const current = locations.findLast(
    ([bar]) => position >= (bar - 1) * barTime
  );
  return (
    <div className="bc-deck bc-player">
      <audio
        aria-label="Blind Corner, full track"
        ref={ref}
        preload="none"
        src="/learn/blind-corner/blind-corner.m4a"
        onPlay={() => {
          setPlaying(true);
          claim(root);
        }}
        onPause={() => {
          setPlaying(false);
        }}
        onError={() => {
          setError(true);
        }}
        onTimeUpdate={(e) => {
          setPosition(e.currentTarget.currentTime);
        }}
      >
        <track
          kind="captions"
          src="/learn/blind-corner/track.vtt"
          srcLang="en"
          label="Instrumental sections"
        />
      </audio>
      <div className="listen-head">
        <button
          type="button"
          className="listen-play"
          onClick={() => {
            cue();
          }}
        >
          {playing ? "Pause" : "Play track"}
        </button>
        <div className="mono">{clock(position)} / 2:59</div>
      </div>
      <div className="bc-wave">
        <div style={wave} />
        <input
          aria-label="Track position"
          aria-valuetext={clock(position)}
          type="range"
          value={position}
          min={0}
          max={duration}
          step={0.1}
          onChange={(e) => {
            cue(e.currentTarget.valueAsNumber);
          }}
        />
      </div>
      <div className="bc-locations">
        {locations.map(([bar, name]) => (
          <button
            key={bar}
            type="button"
            aria-current={current?.[0] === bar ? "step" : undefined}
            onClick={() => {
              cue((bar - 1) * barTime);
            }}
          >
            <span className="mono">{String(bar).padStart(2, "0")}</span> {name}
          </button>
        ))}
      </div>
      {error && (
        <p role="alert">
          The track could not play. Check audio playback and reload this page.
        </p>
      )}
    </div>
  );
};

type Bank = ReturnType<typeof useLoop>;
const Switch = ({
  name,
  on,
  toggle,
  disabled,
}: {
  name: string;
  on: boolean;
  toggle: () => void;
  disabled?: boolean;
}) => (
  <button
    role="switch"
    type="button"
    className="listen-mix"
    aria-checked={on}
    disabled={disabled}
    onClick={toggle}
  >
    <span />
    {name}
  </button>
);

const Controls = ({
  bank,
  name,
  isolate,
}: {
  bank: Bank;
  name: string;
  isolate?: { on: boolean; toggle: () => void; disabled: boolean };
}) => {
  const { play, status, progress, select, choice } = bank;
  const running = status === "loading" || status === "playing";
  return (
    <>
      <div className="listen-head">
        <button
          type="button"
          className="listen-play"
          onClick={() => {
            void play();
          }}
        >
          {running ? "Stop" : "Play"} {name}
        </button>
        {isolate && <Switch name="Isolate" {...isolate} />}
        <Switch
          name="Mono"
          on={Boolean(choice.mono)}
          toggle={() => {
            select({ ...choice, mono: choice.mono !== true });
          }}
        />
      </div>
      <div className="listen-line" aria-hidden="true">
        <div ref={progress} />
      </div>
      {status === "error" && (
        <p role="alert">
          Couldn’t play these examples. Check your connection and FLAC playback.
        </p>
      )}
      {status === "loading" && <p className="mono">Loading aligned audio…</p>}
    </>
  );
};

export const Rack = () => {
  const bank = useLoop(`${root}/stems`, "stems");
  const { select, choice } = bank;
  const { audible } = choice;
  const group = (from: number, to: number) => {
    select({ ...choice, audible: stems.map((_, i) => i >= from && i <= to) });
  };
  return (
    <div className="bc-deck">
      <Controls bank={bank} name="stems" />
      <div className="bc-stems">
        {stems.map(([slug, label], i) => (
          <button
            type="button"
            key={slug}
            className="bc-key"
            aria-pressed={audible?.[i]}
            onClick={() => {
              select({
                ...choice,
                audible: audible?.map((on, j) => (j === i ? !on : on)),
              });
            }}
          >
            {label}
          </button>
        ))}
      </div>
      <div className="bc-presets">
        <button
          type="button"
          onClick={() => {
            group(0, 7);
          }}
        >
          All in
        </button>
        <button
          type="button"
          onClick={() => {
            group(0, 2);
          }}
        >
          Drums
        </button>
        <button
          type="button"
          onClick={() => {
            group(3, 4);
          }}
        >
          Bass pair
        </button>
        <button
          type="button"
          onClick={() => {
            group(5, 7);
          }}
        >
          Hook + FX
        </button>
      </div>
    </div>
  );
};

const trials = 5;
const letters = ["A", "B", "C"];
const toss = () => crypto.getRandomValues(new Uint8Array(1))[0] % 2;
interface Trial {
  answer: number;
  pick: number;
}

export const Comparison = ({
  chapter,
}: {
  chapter: Pick<Chapter, "options" | "id" | "pair">;
}) => {
  const { options, id, pair } = chapter;
  const bank = useLoop(`${root}/${id}`, id === "08" ? "master" : "comparison");
  const { choice, select } = bank;
  const [hidden, setHidden] = useState<number | null>(null);
  const [history, setHistory] = useState<Trial[]>([]);
  const [selected, setSelected] = useState(0);
  const testing = hidden !== null;
  const done = history.length === trials;
  const solo = choice.take >= 3;
  const practice = (i: number, isolated: boolean) => {
    setSelected(i);
    select({ ...choice, take: i + (isolated ? 3 : 0) });
  };
  const reset = () => {
    setHidden(null);
    setHistory([]);
    practice(0, false);
  };
  const newTrial = () => {
    const answer = toss();
    setHidden(answer);
    setSelected(2);
    select({ ...choice, take: pair[answer] });
  };
  const startTest = () => {
    newTrial();
    if (bank.status === "idle" || bank.status === "error") {
      void bank.play();
    }
  };
  const pick = (index: number) => {
    if (hidden === null || done) {
      return;
    }
    setHistory([...history, { answer: hidden, pick: index }]);
    if (history.length + 1 < trials) {
      newTrial();
    }
  };
  const listen = (i: number) => {
    if (hidden === null) {
      return;
    }
    setSelected(i);
    select({ ...choice, take: pair[i === 2 ? hidden : i] });
  };
  const score = history.filter((t) => t.answer === t.pick).length;
  return (
    <div className="bc-deck">
      <Controls
        name="comparison"
        bank={bank}
        isolate={
          id === "08"
            ? undefined
            : {
                on: solo,
                disabled: testing,
                toggle: () => {
                  practice(selected, !solo);
                },
              }
        }
      />
      {testing ? (
        <>
          {done ? (
            <>
              <output>{score} out of 5</output>
              <p>
                A · {options[pair[0]]}
                <br />B · {options[pair[1]]}
              </p>
              <p>
                Answer key {history.map((t) => letters[t.answer]).join(" · ")}
                <br />
                Your picks {history.map((t) => letters[t.pick]).join(" · ")}
              </p>
              <p>
                Five correct by guessing has a 1 in 32 chance on one run. This
                tests whether you can tell them apart. You still get to choose
                the better take.
              </p>
            </>
          ) : (
            <>
              <div className="mono" aria-live="polite">
                Round {history.length + 1} of 5 · Full mix
              </div>
              <div className="bc-takes">
                {["A", "B", "X"].map((name, i) => (
                  <button
                    key={name}
                    type="button"
                    className="bc-key"
                    aria-pressed={selected === i}
                    onClick={() => {
                      listen(i);
                    }}
                  >
                    {name}
                  </button>
                ))}
              </div>
              <p>
                X is a fresh draw from A and B each round. Switch as often as
                you like. Can you match it?
              </p>
              <div className="bc-vote">
                {[0, 1].map((i) => (
                  <button
                    key={i}
                    type="button"
                    className="bc-key"
                    disabled={bank.status !== "playing"}
                    onClick={() => {
                      pick(i);
                    }}
                  >
                    X is {letters[i]}
                  </button>
                ))}
              </div>
            </>
          )}
          <button className="bc-link" type="button" onClick={reset}>
            Review settings
          </button>
        </>
      ) : (
        <>
          <div className="bc-options">
            {options.map((option, i) => (
              <button
                key={option}
                type="button"
                className="bc-key"
                aria-pressed={selected === i}
                onClick={() => {
                  practice(i, solo);
                }}
              >
                <span className="mono">{i + 1}</span>
                {option}
              </button>
            ))}
          </div>
          <p>
            Test {pair[0] + 1} against {pair[1] + 1} in the full mix. Five
            rounds, one hidden match each time.
          </p>
          <button type="button" className="listen-play" onClick={startTest}>
            Start blind test
          </button>
        </>
      )}
    </div>
  );
};
