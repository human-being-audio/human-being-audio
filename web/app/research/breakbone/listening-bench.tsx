"use client";

import { useCallback, useEffect, useRef, useState } from "react";

import { AUDIO_DEMOS, STEMS } from "../../../lib/breakbone-paper.ts";
import type {
  AudioDemo,
  EvalCompareDemo,
  StemKey,
  StudioMixerDemo,
} from "../../../lib/breakbone-paper.ts";
import { dispatchPlay, onPlay } from "../../../lib/play-event.ts";

interface TrackSpec {
  readonly id: string;
  readonly src: string;
}

interface MixerState {
  readonly mode: string;
  readonly muted: Readonly<Record<StemKey, boolean>>;
  readonly solo: StemKey | null;
}

interface CompareState {
  readonly activeId: string;
}

interface AudioSession {
  readonly context: AudioContext;
  readonly gains: Map<string, GainNode>;
  readonly request: AbortController;
  frame: number;
}

const DEFAULT_MUTED: Readonly<Record<StemKey, boolean>> = {
  "clap-perc": false,
  "ghost-snare": false,
  hats: false,
  kick: false,
  "main-snare": false,
  "ride-crash": false,
  room: false,
  toms: false,
};

const SOURCE_KEY = "research:breakbone-bench";

const tracksForDemo = (demo: AudioDemo): readonly TrackSpec[] => {
  if (demo.kind === "mixer") {
    return [
      { id: "mix", src: demo.mixSrc },
      ...STEMS.map(({ key }) => ({ id: `stem:${key}`, src: demo.stems[key] })),
      ...demo.transforms.map(({ id, src }) => ({ id: `tx:${id}`, src })),
    ];
  }
  return [
    { id: "mix", src: demo.mixSrc },
    ...STEMS.flatMap(({ key }) => [
      { id: `ref:${key}`, src: demo.refStems[key] },
      { id: `bb:${key}`, src: demo.estStems[key] },
    ]),
  ];
};

const isStemKey = (value: string): value is StemKey => value in DEFAULT_MUTED;

const mixerGainFor = (trackId: string, state: MixerState): number => {
  if (state.mode === "mix") {
    return trackId === "mix" ? 0.92 : 0;
  }
  if (state.mode !== "mixer") {
    return trackId === `tx:${state.mode}` ? 0.92 : 0;
  }
  if (!trackId.startsWith("stem:")) {
    return 0;
  }
  const stem = trackId.slice(5);
  if (!isStemKey(stem)) {
    return 0;
  }
  if (state.solo !== null) {
    return state.solo === stem ? 0.92 : 0;
  }
  return state.muted[stem] ? 0 : 0.92;
};

const applyMixerGains = (session: AudioSession, state: MixerState): void => {
  const now = session.context.currentTime;
  for (const [id, gain] of session.gains.entries()) {
    gain.gain.cancelScheduledValues(now);
    gain.gain.setValueAtTime(gain.gain.value, now);
    gain.gain.linearRampToValueAtTime(mixerGainFor(id, state), now + 0.016);
  }
};

const applyCompareGains = (
  session: AudioSession,
  state: CompareState
): void => {
  const now = session.context.currentTime;
  for (const [id, gain] of session.gains.entries()) {
    gain.gain.cancelScheduledValues(now);
    gain.gain.setValueAtTime(gain.gain.value, now);
    gain.gain.linearRampToValueAtTime(
      id === state.activeId ? 0.92 : 0,
      now + 0.016
    );
  }
};

const activeLabelFor = (
  demo: AudioDemo,
  mixer: MixerState,
  compare: CompareState
): string => {
  if (demo.kind === "mixer") {
    if (mixer.mode === "mix") {
      return "Original Mix";
    }
    if (mixer.mode !== "mixer") {
      return (
        demo.transforms.find((t) => t.id === mixer.mode)?.label ?? mixer.mode
      );
    }
    if (mixer.solo !== null) {
      const meta = STEMS.find((s) => s.key === mixer.solo);
      return `Solo · ${meta?.label ?? mixer.solo}`;
    }
    const mutedCount = Object.values(mixer.muted).filter(Boolean).length;
    return mutedCount === 0
      ? "All 8 Stems Summed (Unity)"
      : `8-Stem Mixer (${STEMS.length - mutedCount}/${STEMS.length} active)`;
  }
  if (compare.activeId === "mix") {
    return "Original Mix";
  }
  const [prefix, stemKey] = compare.activeId.split(":");
  const meta = STEMS.find((s) => s.key === stemKey);
  const tag = prefix === "ref" ? "Ground-Truth Reference" : "Breakbone C++20";
  return `${meta?.label ?? stemKey} · ${tag}`;
};

const formatSdr = (value: number): string =>
  `${value >= 0 ? "+" : "−"}${Math.abs(value).toFixed(2)} dB`;

const formatLeak = (value: number): string =>
  `−${Math.abs(value).toFixed(1)} dB`;

const sdrPercent = (value: number): number =>
  Math.max(4, Math.min(100, ((value + 6) / 20) * 100));

const initialGainFor = (
  target: AudioDemo,
  trackId: string,
  mixer: MixerState,
  compare: CompareState
): number => {
  if (target.kind === "mixer") {
    return mixerGainFor(trackId, mixer);
  }
  return trackId === compare.activeId ? 0.92 : 0;
};

const playButtonLabel = (
  status: "idle" | "loading" | "playing" | "error"
): string => {
  if (status === "playing") {
    return "Stop";
  }
  if (status === "loading") {
    return "Loading…";
  }
  return "Play Loop";
};

interface MixerPanelProps {
  readonly demo: StudioMixerDemo;
  readonly state: MixerState;
  readonly onChange: (next: MixerState) => void;
}

const MixerPanel = ({ demo, onChange, state }: MixerPanelProps) => {
  const activeTransform =
    state.mode !== "mixer" && state.mode !== "mix"
      ? demo.transforms.find((t) => t.id === state.mode)
      : undefined;

  return (
    <>
      <div className="codex-mode-row">
        <button
          aria-pressed={
            state.mode === "mixer" &&
            state.solo === null &&
            Object.values(state.muted).every((m) => !m)
          }
          className="codex-mode-btn"
          onClick={() => {
            onChange({ mode: "mixer", muted: DEFAULT_MUTED, solo: null });
          }}
          type="button"
        >
          All 8 Stems (Unity Sum)
        </button>
        <button
          aria-pressed={state.mode === "mix"}
          className="codex-mode-btn"
          onClick={() => {
            onChange({ ...state, mode: "mix" });
          }}
          type="button"
        >
          Original Mix
        </button>
        {demo.transforms.map((transform) => (
          <button
            aria-pressed={state.mode === transform.id}
            className="codex-mode-btn"
            key={transform.id}
            onClick={() => {
              onChange({ ...state, mode: transform.id });
            }}
            type="button"
          >
            {transform.label}
          </button>
        ))}
      </div>

      <div className="codex-stems-grid">
        {STEMS.map((stem) => {
          const isSolo = state.mode === "mixer" && state.solo === stem.key;
          const isMuted =
            state.mode !== "mixer" ||
            (state.solo === null
              ? state.muted[stem.key]
              : state.solo !== stem.key);
          return (
            <div
              className="codex-stem-card"
              data-muted={isMuted ? "true" : "false"}
              data-stem={stem.key}
              key={stem.key}
            >
              <div className="codex-stem-card__head">
                <span className="codex-stem-card__name">
                  <span className="codex-stem-tag">{stem.short}</span>
                  {stem.label}
                </span>
              </div>
              <p className="codex-stem-card__role">{stem.role}</p>
              <div className="codex-stem-card__btns">
                <button
                  aria-label={`Solo ${stem.label}`}
                  aria-pressed={isSolo}
                  className="codex-mini-btn"
                  onClick={() => {
                    onChange({
                      ...state,
                      mode: "mixer",
                      solo: isSolo ? null : stem.key,
                    });
                  }}
                  type="button"
                >
                  Solo
                </button>
                <button
                  aria-label={`Mute ${stem.label}`}
                  aria-pressed={state.mode === "mixer" && state.muted[stem.key]}
                  className="codex-mini-btn codex-mini-btn--lapis"
                  onClick={() => {
                    onChange({
                      mode: "mixer",
                      muted: {
                        ...state.muted,
                        [stem.key]: !state.muted[stem.key],
                      },
                      solo: null,
                    });
                  }}
                  type="button"
                >
                  Mute
                </button>
              </div>
            </div>
          );
        })}
      </div>

      {activeTransform !== undefined && (
        <p className="codex-transform-note">
          <strong>{activeTransform.label}:</strong> {activeTransform.summary}
        </p>
      )}
    </>
  );
};

interface ComparePanelProps {
  readonly demo: EvalCompareDemo;
  readonly state: CompareState;
  readonly onSelect: (trackId: string) => void;
}

const ComparePanel = ({ demo, onSelect, state }: ComparePanelProps) => (
  <>
    <div className="codex-mode-row">
      <button
        aria-pressed={state.activeId === "mix"}
        className="codex-mode-btn"
        onClick={() => {
          onSelect("mix");
        }}
        type="button"
      >
        Original Mix
      </button>
    </div>

    <div className="codex-compare-grid">
      {STEMS.map((stem) => {
        const metric = demo.stemMetrics[stem.key];
        const refId = `ref:${stem.key}`;
        const bbId = `bb:${stem.key}`;
        return (
          <div
            className="codex-compare-row"
            data-silent={metric.active ? "false" : "true"}
            data-stem={stem.key}
            key={stem.key}
          >
            <span className="codex-stem-card__name">
              <span className="codex-stem-tag">{stem.short}</span>
              {stem.label}
            </span>
            <button
              aria-label={`Listen to ${stem.label} ground-truth reference`}
              aria-pressed={state.activeId === refId}
              className="codex-mini-btn codex-mini-btn--lapis"
              onClick={() => {
                onSelect(refId);
              }}
              type="button"
            >
              Reference
            </button>
            <button
              aria-label={`Listen to ${stem.label} Breakbone C++20 output`}
              aria-pressed={state.activeId === bbId}
              className="codex-mini-btn"
              onClick={() => {
                onSelect(bbId);
              }}
              type="button"
            >
              Breakbone C++20
            </button>
            <div className="codex-sdr-cell">
              {metric.active ? (
                <>
                  <span>{formatSdr(metric.sisdrDb)}</span>
                  <div aria-hidden="true" className="codex-sdr-bar">
                    <div
                      className="codex-sdr-bar__fill"
                      style={{
                        inlineSize: `${sdrPercent(metric.sisdrDb).toFixed(0)}%`,
                      }}
                    />
                  </div>
                </>
              ) : (
                <>
                  <span className="codex-sdr-silent">
                    Silent · {formatLeak(metric.leakDb)}
                  </span>
                  <span className="codex-sdr-silent__sub">
                    unused stem leak
                  </span>
                </>
              )}
            </div>
          </div>
        );
      })}
    </div>
  </>
);

export const ListeningBench = () => {
  const [demoIndex, setDemoIndex] = useState(0);
  const demo = AUDIO_DEMOS[demoIndex] ?? AUDIO_DEMOS[0];

  const [mixerState, setMixerState] = useState<MixerState>({
    mode: "mixer",
    muted: DEFAULT_MUTED,
    solo: null,
  });
  const [compareState, setCompareState] = useState<CompareState>({
    activeId: "bb:main-snare",
  });
  const [status, setStatus] = useState<
    "idle" | "loading" | "playing" | "error"
  >("idle");
  const [elapsedSec, setElapsedSec] = useState(0);

  const sessionRef = useRef<AudioSession | null>(null);
  const cacheRef = useRef<Map<string, Map<string, AudioBuffer>>>(new Map());
  const progressRef = useRef<HTMLDivElement>(null);
  const mixerRef = useRef(mixerState);
  const compareRef = useRef(compareState);

  const closeSession = useCallback(() => {
    const live = sessionRef.current;
    if (!live) {
      return;
    }
    sessionRef.current = null;
    cancelAnimationFrame(live.frame);
    live.request.abort();
    void live.context.close();
    if (progressRef.current) {
      progressRef.current.style.transform = "scaleX(0)";
    }
    setElapsedSec(0);
  }, []);

  const stopPlayback = useCallback(() => {
    closeSession();
    setStatus("idle");
  }, [closeSession]);

  useEffect(() => {
    const unsub = onPlay((playing) => {
      if (playing !== SOURCE_KEY) {
        stopPlayback();
      }
    });
    return () => {
      unsub();
      closeSession();
    };
  }, [closeSession, stopPlayback]);

  const startDemo = useCallback(
    async (target: AudioDemo) => {
      closeSession();
      setStatus("loading");
      dispatchPlay(SOURCE_KEY);

      let ctx: AudioContext;
      try {
        ctx = new AudioContext();
      } catch {
        setStatus("error");
        return;
      }

      const live: AudioSession = {
        context: ctx,
        frame: 0,
        gains: new Map(),
        request: new AbortController(),
      };
      sessionRef.current = live;

      try {
        await ctx.resume();
        if (sessionRef.current !== live) {
          return;
        }

        let decoded = cacheRef.current.get(target.id);
        if (!decoded) {
          const specs = tracksForDemo(target);
          const entries = await Promise.all(
            specs.map(async ({ id, src }) => {
              const res = await fetch(src, { signal: live.request.signal });
              if (!res.ok) {
                throw new Error(`Failed to fetch ${src}`);
              }
              const buf = await ctx.decodeAudioData(await res.arrayBuffer());
              return [id, buf] as const;
            })
          );
          decoded = new Map(entries);
          cacheRef.current.set(target.id, decoded);
        }

        if (sessionRef.current !== live) {
          return;
        }

        const startAt = ctx.currentTime + 0.04;
        const duration = decoded.get("mix")?.duration ?? target.durationSec;

        for (const [id, buffer] of decoded.entries()) {
          const srcNode = ctx.createBufferSource();
          srcNode.buffer = buffer;
          srcNode.loop = true;
          const gain = ctx.createGain();
          gain.gain.value = initialGainFor(
            target,
            id,
            mixerRef.current,
            compareRef.current
          );
          srcNode.connect(gain).connect(ctx.destination);
          live.gains.set(id, gain);
          srcNode.start(startAt);
        }

        let lastDisplay = -1;
        const tick = () => {
          const pos = Math.max(0, ctx.currentTime - startAt) % duration;
          if (progressRef.current) {
            progressRef.current.style.transform = `scaleX(${pos / duration})`;
          }
          const tenth = Math.round(pos * 10) / 10;
          if (tenth !== lastDisplay) {
            lastDisplay = tenth;
            setElapsedSec(tenth);
          }
          live.frame = requestAnimationFrame(tick);
        };
        tick();
        setStatus("playing");
      } catch {
        if (sessionRef.current === live) {
          closeSession();
          setStatus("error");
        }
      }
    },
    [closeSession]
  );

  const togglePlay = () => {
    if (sessionRef.current) {
      stopPlayback();
      return;
    }
    void startDemo(demo);
  };

  const selectDemo = (nextIndex: number) => {
    const nextDemo = AUDIO_DEMOS[nextIndex];
    if (nextDemo === undefined || nextIndex === demoIndex) {
      return;
    }
    const wasPlaying = sessionRef.current !== null;
    stopPlayback();
    setDemoIndex(nextIndex);
    if (nextDemo.kind === "mixer") {
      const reset: MixerState = {
        mode: "mixer",
        muted: DEFAULT_MUTED,
        solo: null,
      };
      mixerRef.current = reset;
      setMixerState(reset);
    } else {
      const reset: CompareState = { activeId: "bb:main-snare" };
      compareRef.current = reset;
      setCompareState(reset);
    }
    if (wasPlaying) {
      void startDemo(nextDemo);
    }
  };

  const updateMixer = (next: MixerState) => {
    mixerRef.current = next;
    setMixerState(next);
    if (sessionRef.current) {
      applyMixerGains(sessionRef.current, next);
    } else {
      void startDemo(demo);
    }
  };

  const selectCompare = (trackId: string) => {
    const next: CompareState = { activeId: trackId };
    compareRef.current = next;
    setCompareState(next);
    if (sessionRef.current) {
      applyCompareGains(sessionRef.current, next);
    } else {
      void startDemo(demo);
    }
  };

  const buttonLabel = playButtonLabel(status);

  return (
    <div className="codex-bench">
      <fieldset className="codex-bench__selector">
        <legend className="codex-sr">Select audio benchmark example</legend>
        {AUDIO_DEMOS.map((item, idx) => (
          <button
            aria-pressed={idx === demoIndex}
            className="codex-bench__tab"
            key={item.id}
            onClick={() => {
              selectDemo(idx);
            }}
            type="button"
          >
            <span>
              {item.kind === "mixer"
                ? "Interactive 8-Stem Mixer"
                : item.benchmarkCode}
            </span>
            <small>
              {item.kind === "mixer"
                ? "174 BPM + 4 Edits"
                : `Active +${item.avgSisdrDb.toFixed(2)} dB · ${item.unityNullDb.toFixed(1)} dB null`}
            </small>
          </button>
        ))}
      </fieldset>

      <div className="codex-bench__header">
        <div>
          <h3 className="codex-bench__title">{demo.title}</h3>
          <p className="codex-bench__sub">{demo.subtitle}</p>
        </div>
        <div className="codex-bench__stats">
          <span className="codex-chip codex-chip--gold">
            Unity Null {demo.unityNullDb.toFixed(1)} dB
          </span>
          <span className="codex-chip">
            {demo.detectedEvents} events detected
          </span>
          <span className="codex-chip">48 kHz lossless FLAC</span>
        </div>
      </div>

      <div className="codex-transport">
        <button className="codex-play-btn" onClick={togglePlay} type="button">
          {buttonLabel}
        </button>
        <div className="codex-transport__track">
          <div className="codex-transport__now">
            <span>{activeLabelFor(demo, mixerState, compareState)}</span>
            <span>
              {elapsedSec.toFixed(1)} s / {demo.durationSec.toFixed(1)} s
            </span>
          </div>
          <div aria-hidden="true" className="codex-rail">
            <div className="codex-rail__fill" ref={progressRef} />
          </div>
        </div>
      </div>

      {demo.kind === "mixer" ? (
        <MixerPanel demo={demo} onChange={updateMixer} state={mixerState} />
      ) : (
        <ComparePanel
          demo={demo}
          onSelect={selectCompare}
          state={compareState}
        />
      )}

      <p className="codex-bench__sub" style={{ marginBlockStart: "0.95rem" }}>
        <strong>Provenance:</strong> {demo.provenance}. Click any stem,
        reference, or edit while playing to switch instantaneously at the exact
        same sample position.
      </p>

      <div aria-live="polite">
        {status === "error" && (
          <p className="codex-bench__error">
            Audio playback could not initialize in this browser. Try clicking
            Play Loop again.
          </p>
        )}
      </div>
    </div>
  );
};
