"use client";

import type { ChangeEvent, PointerEvent } from "react";
import {
  useCallback,
  useEffect,
  useId,
  useRef,
  useState,
  useSyncExternalStore,
} from "react";

import type { ProductSlug } from "../lib/catalog.ts";
import type { ShowcaseTrack } from "./showcase/draw-spectrum.ts";
import { drawShowcaseFrame } from "./showcase/draw-spectrum.ts";

export interface AudioTrack extends ShowcaseTrack {
  id: string;
  title: string;
  tag: string;
  bpm: number;
  key: string;
  note: string;
  duration: number;
  src: string;
  peaks: readonly number[];
}

interface AudioContextWindow {
  AudioContext?: typeof AudioContext;
  webkitAudioContext?: typeof AudioContext;
}

// Whoever starts playing announces it and every other player (ProductMedia's videos too) pauses.
export const PLAY_EVENT = "hba:showcase-play";
const MEDIA_ACTIONS: readonly MediaSessionAction[] = [
  "play",
  "pause",
  "previoustrack",
  "nexttrack",
];

const ignoreAudioError = (): void => {
  // Autoplay, resume, suspend or decode errors are reflected by the media element state.
};

const noop = (): void => {
  // Static hydration store never fires updates.
};

// Hydration and the reduced-motion preference as external stores: the server snapshot keeps the
// first client render identical to the static HTML, then React re-renders with the live value.
const subscribeNothing = () => noop;
const onClient = () => true;
const onServer = () => false;
const REDUCED_MOTION = "(prefers-reduced-motion: reduce)";

const subscribeReducedMotion = (onChange: () => void) => {
  const mq = window.matchMedia(REDUCED_MOTION);
  mq.addEventListener("change", onChange);
  return () => {
    mq.removeEventListener("change", onChange);
  };
};

const prefersReducedMotion = () => window.matchMedia(REDUCED_MOTION).matches;

// Share a single AudioContext across all ShowcasePlayer decks so auditioning multiple
// products never hits browser per-tab AudioContext limits.
let sharedAudioCtx: AudioContext | null = null;
let sharedCtxUsers = 0;
const playingDecks = new Set<string>();

const getSharedAudioContext = (): AudioContext | null => {
  if (typeof window === "undefined") {
    return null;
  }
  if (sharedAudioCtx === null || sharedAudioCtx.state === "closed") {
    const audioWindow: AudioContextWindow = window;
    const AudioCtx = audioWindow.AudioContext ?? audioWindow.webkitAudioContext;
    if (AudioCtx === undefined) {
      return null;
    }
    sharedAudioCtx = new AudioCtx();
  }
  return sharedAudioCtx;
};

const formatTime = (sec: number): string => {
  if (!Number.isFinite(sec) || sec < 0) {
    return "0:00";
  }
  const whole = Math.floor(sec);
  const mins = Math.floor(whole / 60);
  const secs = whole % 60;
  return `${mins}:${secs.toString().padStart(2, "0")}`;
};

export const getPlayEventSlug = (event: Event): string | undefined => {
  if (!(event instanceof CustomEvent)) {
    return undefined;
  }
  const detail: unknown = event.detail;
  if (
    typeof detail === "object" &&
    detail !== null &&
    "slug" in detail &&
    typeof detail.slug === "string"
  ) {
    return detail.slug;
  }
  return undefined;
};

const isSkippedContentVisibility = (event: Event): boolean =>
  "skipped" in event && event.skipped === true;

export interface ShowcasePlayerProps {
  slug: ProductSlug;
  productName: string;
  hue: number;
  tracks: readonly AudioTrack[];
}

const ShowcasePlayer = ({
  slug,
  productName,
  hue,
  tracks,
}: ShowcasePlayerProps) => {
  const [activeIndex, setActiveIndex] = useState(0);
  const [isPlaying, setIsPlaying] = useState(false);
  const [currentTime, setCurrentTime] = useState(0);
  const [duration, setDuration] = useState(tracks[0]?.duration ?? 0);
  const [autoAdvance, setAutoAdvance] = useState(true);
  const hydrated = useSyncExternalStore(subscribeNothing, onClient, onServer);
  const reducedMotion = useSyncExternalStore(
    subscribeReducedMotion,
    prefersReducedMotion,
    onServer
  );

  const rootRef = useRef<HTMLElement>(null);
  const audioRef = useRef<HTMLAudioElement>(null);
  const canvasRef = useRef<HTMLCanvasElement>(null);
  // The canvas's CSS size, kept by a ResizeObserver so drawing never forces layout.
  const canvasSizeRef = useRef({ height: 0, width: 0 });

  // Lazy Web Audio graph refs (connected only on first real playback)
  const hasAudioGraphRef = useRef(false);
  const analyserRef = useRef<AnalyserNode | null>(null);
  const freqDataRef = useRef<Uint8Array<ArrayBuffer> | null>(null);
  const sourceNodeRef = useRef<MediaElementAudioSourceNode | null>(null);

  // Canvas animation, seek & visibility refs
  const rafRef = useRef(0);
  const visibleRef = useRef(true);
  const playingRef = useRef(false);
  const energyRef = useRef(0);
  const writtenEnergyRef = useRef(0);
  const hoverRef = useRef<number | null>(null);
  const activeIndexRef = useRef(0);
  const activeTrackRef = useRef<AudioTrack | undefined>(tracks[0]);
  const currentTimeRef = useRef(0);
  const durationRef = useRef(tracks[0]?.duration ?? 0);
  const pendingSeekRef = useRef<number | null>(null);
  const reducedMotionRef = useRef(false);
  const selectTrackRef = useRef<
    ((index: number, shouldPlay: boolean) => void) | null
  >(null);

  const headingId = useId();
  const activeTrack = tracks[activeIndex] ?? tracks[0];

  const ensureAnalyser = useCallback(() => {
    if (analyserRef.current !== null) {
      if (sharedAudioCtx !== null && sharedAudioCtx.state !== "closed") {
        sharedAudioCtx.resume().catch(ignoreAudioError);
      }
      return;
    }
    const audio = audioRef.current;
    if (audio === null) {
      return;
    }
    try {
      const ctx = getSharedAudioContext();
      if (ctx === null) {
        return;
      }
      const source = ctx.createMediaElementSource(audio);
      const analyser = ctx.createAnalyser();
      analyser.fftSize = 256;
      analyser.smoothingTimeConstant = 0.78;
      source.connect(analyser);
      analyser.connect(ctx.destination);
      sourceNodeRef.current = source;
      analyserRef.current = analyser;
      freqDataRef.current = new Uint8Array(analyser.frequencyBinCount);
      if (!hasAudioGraphRef.current) {
        hasAudioGraphRef.current = true;
        sharedCtxUsers += 1;
      }
      if (ctx.state !== "closed") {
        ctx.resume().catch(ignoreAudioError);
      }
    } catch {
      // Fallback gracefully to waveform progress without FFT if Web Audio is restricted
    }
  }, []);

  const drawFrame = useCallback(() => {
    drawShowcaseFrame({
      analyser: analyserRef.current,
      audio: audioRef.current,
      canvas: canvasRef.current,
      currentTime: currentTimeRef.current,
      duration: durationRef.current,
      energyRef,
      freqData: freqDataRef.current,
      height: canvasSizeRef.current.height,
      hover: hoverRef.current,
      hue,
      isPlaying: playingRef.current,
      reducedMotion: reducedMotionRef.current,
      root: rootRef.current,
      track: activeTrackRef.current,
      width: canvasSizeRef.current.width,
      writtenEnergyRef,
    });
  }, [hue]);

  // Sync latest render state into refs and redraw static frame when RAF is idle.
  useEffect(() => {
    activeIndexRef.current = activeIndex;
    activeTrackRef.current = activeTrack;
    let resolvedDuration = 1;
    if (duration > 0) {
      resolvedDuration = duration;
    } else if (activeTrack !== undefined && activeTrack.duration > 0) {
      resolvedDuration = activeTrack.duration;
    }
    durationRef.current = resolvedDuration;
    currentTimeRef.current = currentTime;
    playingRef.current = isPlaying;
    reducedMotionRef.current = reducedMotion;
    if (rafRef.current === 0) {
      drawFrame();
    }
  }, [
    activeIndex,
    activeTrack,
    currentTime,
    drawFrame,
    duration,
    isPlaying,
    reducedMotion,
  ]);

  const stopLoop = useCallback(() => {
    if (rafRef.current !== 0) {
      cancelAnimationFrame(rafRef.current);
      rafRef.current = 0;
    }
  }, []);

  const startLoop = useCallback(() => {
    stopLoop();
    if (!visibleRef.current || document.hidden) {
      return;
    }
    const tick = () => {
      drawFrame();
      rafRef.current =
        playingRef.current &&
        !reducedMotionRef.current &&
        visibleRef.current &&
        !document.hidden
          ? requestAnimationFrame(tick)
          : 0;
    };
    rafRef.current = requestAnimationFrame(tick);
  }, [drawFrame, stopLoop]);

  useEffect(() => {
    const canvas = canvasRef.current;
    const measure = (width: number, height: number) => {
      canvasSizeRef.current = { height, width };
      drawFrame();
    };
    let ro: ResizeObserver | null = null;
    if (canvas !== null) {
      if (typeof ResizeObserver === "undefined") {
        measure(canvas.clientWidth, canvas.clientHeight);
      } else {
        ro = new ResizeObserver((entries) => {
          const [entry] = entries;
          if (entry !== undefined) {
            measure(entry.contentRect.width, entry.contentRect.height);
          }
        });
        ro.observe(canvas);
      }
    }
    return () => {
      ro?.disconnect();
    };
  }, [drawFrame]);

  // Efficient background processing: pause canvas RAF when offscreen via
  // contentvisibilityautostatechange (direct listener; does not bubble) + IO fallback.
  useEffect(() => {
    const root = rootRef.current;

    const handleVisibility = (isVisible: boolean) => {
      visibleRef.current = isVisible;
      if (!isVisible) {
        stopLoop();
      } else if (playingRef.current && !reducedMotionRef.current) {
        startLoop();
      } else {
        drawFrame();
      }
    };

    const onContentVisibility = (event: Event) => {
      handleVisibility(!isSkippedContentVisibility(event));
    };

    let observer: IntersectionObserver | null = null;
    if (root !== null) {
      root.addEventListener(
        "contentvisibilityautostatechange",
        onContentVisibility
      );
      const supportsCV = "contentVisibility" in document.documentElement.style;
      if (!supportsCV && typeof IntersectionObserver !== "undefined") {
        observer = new IntersectionObserver(
          (entries) => {
            for (const entry of entries) {
              handleVisibility(entry.isIntersecting);
            }
          },
          { rootMargin: "200px" }
        );
        observer.observe(root);
      }
    }

    const onDocVis = () => {
      if (document.hidden) {
        stopLoop();
      } else if (
        playingRef.current &&
        !reducedMotionRef.current &&
        visibleRef.current
      ) {
        startLoop();
      }
    };
    document.addEventListener("visibilitychange", onDocVis);

    return () => {
      root?.removeEventListener(
        "contentvisibilityautostatechange",
        onContentVisibility
      );
      observer?.disconnect();
      document.removeEventListener("visibilitychange", onDocVis);
      stopLoop();
    };
  }, [drawFrame, startLoop, stopLoop]);

  // Exclusive global playback: starting another product's player pauses this one
  useEffect(() => {
    const onOtherPlay = (event: Event) => {
      if (
        getPlayEventSlug(event) !== slug &&
        audioRef.current !== null &&
        !audioRef.current.paused
      ) {
        audioRef.current.pause();
      }
    };
    window.addEventListener(PLAY_EVENT, onOtherPlay);
    return () => {
      window.removeEventListener(PLAY_EVENT, onOtherPlay);
    };
  }, [slug]);

  const startPlayback = useCallback(() => {
    const audio = audioRef.current;
    if (audio === null) {
      return;
    }
    window.dispatchEvent(new CustomEvent(PLAY_EVENT, { detail: { slug } }));
    ensureAnalyser();
    audio.play().catch(ignoreAudioError);
  }, [ensureAnalyser, slug]);

  const togglePlay = useCallback(() => {
    const audio = audioRef.current;
    if (audio === null) {
      return;
    }
    if (audio.paused) {
      startPlayback();
    } else {
      audio.pause();
    }
  }, [startPlayback]);

  const selectTrack = useCallback(
    (index: number, shouldPlay: boolean) => {
      if (tracks.length === 0) {
        return;
      }
      const bounded = ((index % tracks.length) + tracks.length) % tracks.length;
      const audio = audioRef.current;
      const nextTrack = tracks[bounded];
      if (bounded === activeIndexRef.current) {
        if (shouldPlay) {
          togglePlay();
        }
        return;
      }
      activeIndexRef.current = bounded;
      activeTrackRef.current = nextTrack;
      currentTimeRef.current = 0;
      durationRef.current = nextTrack?.duration ?? 1;
      pendingSeekRef.current = null;
      setActiveIndex(bounded);
      setCurrentTime(0);
      setDuration(nextTrack?.duration ?? 0);
      if (audio !== null && nextTrack !== undefined) {
        audio.pause();
        audio.setAttribute("src", nextTrack.src);
        audio.load();
        if (shouldPlay) {
          // Call play synchronously inside user gesture so iOS Safari preserves activation.
          startPlayback();
        }
      }
    },
    [startPlayback, togglePlay, tracks]
  );

  // Media Session and `ended` handlers call the latest selectTrack through this ref.
  useEffect(() => {
    selectTrackRef.current = selectTrack;
  }, [selectTrack]);

  // Release Web Audio graph & MediaSession handlers on unmount
  useEffect(() => {
    const audio = audioRef.current;
    return () => {
      audio?.pause();
      playingDecks.delete(slug);
      sourceNodeRef.current?.disconnect();
      analyserRef.current?.disconnect();
      sourceNodeRef.current = null;
      analyserRef.current = null;
      if (hasAudioGraphRef.current) {
        hasAudioGraphRef.current = false;
        sharedCtxUsers = Math.max(0, sharedCtxUsers - 1);
        if (sharedCtxUsers === 0 && sharedAudioCtx !== null) {
          sharedAudioCtx.close().catch(ignoreAudioError);
          sharedAudioCtx = null;
        }
      } else if (
        playingDecks.size === 0 &&
        sharedAudioCtx?.state === "running"
      ) {
        sharedAudioCtx.suspend().catch(ignoreAudioError);
      }
      if (typeof navigator !== "undefined" && "mediaSession" in navigator) {
        try {
          if (navigator.mediaSession.metadata?.album === productName) {
            navigator.mediaSession.metadata = null;
            for (const action of MEDIA_ACTIONS) {
              navigator.mediaSession.setActionHandler(action, null);
            }
          }
        } catch {
          // Ignore unsupported MediaSession cleanup
        }
      }
    };
  }, [productName, slug]);

  // Media Session metadata and hardware media keys read live refs, so they are never stale after a track switch.
  const syncMediaSession = useCallback(() => {
    const track = activeTrackRef.current;
    if (
      typeof navigator === "undefined" ||
      !("mediaSession" in navigator) ||
      track === undefined
    ) {
      return;
    }
    try {
      navigator.mediaSession.metadata = new MediaMetadata({
        album: productName,
        artist: "Human Being Audio",
        title: track.title,
      });
      navigator.mediaSession.setActionHandler("play", () => {
        startPlayback();
      });
      navigator.mediaSession.setActionHandler("pause", () => {
        audioRef.current?.pause();
      });
      navigator.mediaSession.setActionHandler("previoustrack", () => {
        selectTrackRef.current?.(activeIndexRef.current - 1, true);
      });
      navigator.mediaSession.setActionHandler("nexttrack", () => {
        selectTrackRef.current?.(activeIndexRef.current + 1, true);
      });
    } catch {
      // Ignore if MediaSession actions are unsupported
    }
  }, [productName, startPlayback]);

  // Wire native <audio> events
  useEffect(() => {
    const audio = audioRef.current;

    const onPlay = () => {
      playingRef.current = true;
      playingDecks.add(slug);
      setIsPlaying(true);
      window.dispatchEvent(new CustomEvent(PLAY_EVENT, { detail: { slug } }));
      if (sharedAudioCtx !== null && sharedAudioCtx.state !== "closed") {
        sharedAudioCtx.resume().catch(ignoreAudioError);
      }
      syncMediaSession();
      if (!reducedMotionRef.current) {
        startLoop();
      }
    };
    const onPause = () => {
      playingRef.current = false;
      playingDecks.delete(slug);
      setIsPlaying(false);
      energyRef.current = 0;
      writtenEnergyRef.current = 0;
      if (rootRef.current !== null) {
        rootRef.current.style.setProperty("--energy", "0");
      }
      if (playingDecks.size === 0 && sharedAudioCtx?.state === "running") {
        sharedAudioCtx.suspend().catch(ignoreAudioError);
      }
      stopLoop();
      drawFrame();
    };
    const onTimeUpdate = () => {
      if (audio === null) {
        return;
      }
      currentTimeRef.current = audio.currentTime;
      setCurrentTime(audio.currentTime);
    };
    const onLoadedMetadata = () => {
      if (audio === null) {
        return;
      }
      if (Number.isFinite(audio.duration) && audio.duration > 0) {
        durationRef.current = audio.duration;
        setDuration(audio.duration);
      }
      if (pendingSeekRef.current !== null) {
        const target =
          Number.isFinite(audio.duration) && audio.duration > 0
            ? Math.min(pendingSeekRef.current, audio.duration)
            : pendingSeekRef.current;
        pendingSeekRef.current = null;
        audio.currentTime = target;
        currentTimeRef.current = target;
        setCurrentTime(target);
      }
    };
    const onError = () => {
      playingRef.current = false;
      playingDecks.delete(slug);
      setIsPlaying(false);
      stopLoop();
    };
    const onEnded = () => {
      if (autoAdvance && tracks.length > 1) {
        selectTrackRef.current?.(activeIndexRef.current + 1, true);
      } else {
        setIsPlaying(false);
        setCurrentTime(0);
      }
    };

    if (audio !== null) {
      audio.addEventListener("play", onPlay);
      audio.addEventListener("pause", onPause);
      audio.addEventListener("timeupdate", onTimeUpdate);
      audio.addEventListener("loadedmetadata", onLoadedMetadata);
      audio.addEventListener("error", onError);
      audio.addEventListener("ended", onEnded);
    }
    return () => {
      audio?.removeEventListener("play", onPlay);
      audio?.removeEventListener("pause", onPause);
      audio?.removeEventListener("timeupdate", onTimeUpdate);
      audio?.removeEventListener("loadedmetadata", onLoadedMetadata);
      audio?.removeEventListener("error", onError);
      audio?.removeEventListener("ended", onEnded);
    };
  }, [
    autoAdvance,
    drawFrame,
    slug,
    startLoop,
    stopLoop,
    syncMediaSession,
    tracks.length,
  ]);

  const handleScrub = (event: ChangeEvent<HTMLInputElement>) => {
    const next = Number(event.target.value);
    currentTimeRef.current = next;
    setCurrentTime(next);
    const audio = audioRef.current;
    if (audio !== null) {
      if (audio.readyState > 0) {
        pendingSeekRef.current = null;
        audio.currentTime = next;
      } else {
        pendingSeekRef.current = next;
      }
    }
    if (rafRef.current === 0) {
      drawFrame();
    }
  };

  const handlePointerMove = (event: PointerEvent<HTMLDivElement>) => {
    const rect = event.currentTarget.getBoundingClientRect();
    const usable = rect.width - 20;
    if (usable <= 0) {
      return;
    }
    hoverRef.current = Math.max(
      0,
      Math.min(1, (event.clientX - rect.left - 10) / usable)
    );
    if (rafRef.current === 0) {
      drawFrame();
    }
  };

  const handlePointerLeave = () => {
    hoverRef.current = null;
    if (rafRef.current === 0) {
      drawFrame();
    }
  };

  if (activeTrack === undefined) {
    return null;
  }

  let effectiveDur = 1;
  if (duration > 0) {
    effectiveDur = duration;
  } else if (activeTrack.duration > 0) {
    effectiveDur = activeTrack.duration;
  }

  return (
    <figure
      aria-labelledby={headingId}
      className="showcase"
      data-playing={isPlaying ? "true" : "false"}
      data-ready={hydrated ? "true" : "false"}
      data-showcase={slug}
      ref={rootRef}
    >
      <figcaption className="showcase__kicker" id={headingId}>
        <span className="showcase__kicker-label">
          <span aria-hidden="true" className="showcase__led" />
          Hear {productName}
        </span>
        <span className="mono showcase__count">
          {String(activeIndex + 1).padStart(2, "0")} /{" "}
          {String(tracks.length).padStart(2, "0")} clips
        </span>
      </figcaption>

      {/* Native <audio controls> stays visible without JS; hidden visually once custom deck hydrates.
          Keep initial src fixed in JSX so React does not re-set the src attribute on track switch
          and abort the synchronous user-gesture play() initiated in selectTrack(). */}
      <div className="showcase__native">
        {/* oxlint-disable-next-line jsx-a11y/media-has-caption -- instrumental plugin audio previews with no speech */}
        <audio
          aria-label={`${productName} audio example`}
          controls
          preload="none"
          ref={audioRef}
          src={tracks[0]?.src}
        />
      </div>

      {/* Interactive animated studio deck */}
      <div className="showcase__deck">
        <div aria-hidden="true" className="showcase__ambient" />

        <div className="showcase__top">
          <button
            aria-label={
              isPlaying
                ? `Pause ${activeTrack.title}`
                : `Play ${activeTrack.title}`
            }
            className="showcase__play"
            onClick={togglePlay}
            type="button"
          >
            {isPlaying ? (
              <svg
                aria-hidden="true"
                className="showcase__icon"
                viewBox="0 0 20 20"
              >
                <rect height="13" rx="1.2" width="3.8" x="4.5" y="3.5" />
                <rect height="13" rx="1.2" width="3.8" x="11.7" y="3.5" />
              </svg>
            ) : (
              <svg
                aria-hidden="true"
                className="showcase__icon showcase__icon--play"
                viewBox="0 0 20 20"
              >
                <path d="M5.5 3.6c0-.8.9-1.3 1.6-.9l9.5 6.4c.6.4.6 1.4 0 1.8l-9.5 6.4c-.7.4-1.6-.1-1.6-.9V3.6z" />
              </svg>
            )}
          </button>

          <div className="showcase__now">
            {tracks.map((track) => (
              <div aria-hidden={track !== activeTrack} key={track.id}>
                <div className="showcase__title-row">
                  <span className="showcase__title">{track.title}</span>
                  <span className="showcase__badge">{track.tag}</span>
                </div>
                <div className="showcase__meta mono">
                  <span>{Math.round(track.bpm)} BPM</span>
                  <span aria-hidden="true">·</span>
                  <span>{track.key}</span>
                </div>
              </div>
            ))}
          </div>

          <div className="showcase__transport">
            <button
              aria-label={`Previous ${productName} clip`}
              className="showcase__step"
              onClick={() => {
                selectTrack(activeIndex - 1, isPlaying);
              }}
              type="button"
            >
              <svg aria-hidden="true" viewBox="0 0 16 16">
                <rect height="10" rx="0.6" width="1.8" x="2.5" y="3" />
                <path d="M12.5 3.4 6 8l6.5 4.6V3.4z" />
              </svg>
            </button>
            <button
              aria-label={`Next ${productName} clip`}
              className="showcase__step"
              onClick={() => {
                selectTrack(activeIndex + 1, isPlaying);
              }}
              type="button"
            >
              <svg aria-hidden="true" viewBox="0 0 16 16">
                <path d="M3.5 3.4 10 8l-6.5 4.6V3.4z" />
                <rect height="10" rx="0.6" width="1.8" x="11.7" y="3" />
              </svg>
            </button>
            <button
              aria-label="Auto-advance clips"
              aria-pressed={autoAdvance ? "true" : "false"}
              className="showcase__auto"
              onClick={() => {
                setAutoAdvance((v) => !v);
              }}
              title={
                autoAdvance
                  ? "Auto-advance to next clip"
                  : "Stop after current clip"
              }
              type="button"
            >
              <span aria-hidden={!autoAdvance}>Auto</span>
              <span aria-hidden={autoAdvance}>1×</span>
            </button>
            <span aria-live="off" className="showcase__time mono">
              {formatTime(currentTime)} / {formatTime(effectiveDur)}
            </span>
          </div>
        </div>

        <div
          className="showcase__stage"
          onPointerLeave={handlePointerLeave}
          onPointerMove={handlePointerMove}
        >
          <canvas
            aria-hidden="true"
            className="showcase__canvas"
            ref={canvasRef}
          />
          <input
            aria-label={`Seek ${activeTrack.title}`}
            aria-valuetext={`${formatTime(currentTime)} of ${formatTime(effectiveDur)}`}
            className="showcase__scrub"
            max={effectiveDur}
            min={0}
            onChange={handleScrub}
            step={0.05}
            type="range"
            value={Math.min(currentTime, effectiveDur)}
          />
        </div>

        <p className="showcase__note">
          {tracks.map((track) => (
            <span aria-hidden={track !== activeTrack} key={track.id}>
              {track.note}
            </span>
          ))}
        </p>

        <ul
          aria-label={`${productName} audio clips`}
          className="showcase__tracks"
          // oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver
          role="list"
        >
          {tracks.map((track, idx) => {
            const isSelected = idx === activeIndex;
            const isTrackPlaying = isSelected && isPlaying;
            return (
              <li key={track.id}>
                <button
                  aria-current={isSelected ? "true" : undefined}
                  className="showcase__track"
                  onClick={() => {
                    selectTrack(idx, true);
                  }}
                  type="button"
                >
                  <span aria-hidden="true" className="showcase__track-idx mono">
                    {isTrackPlaying ? (
                      <span className="showcase__eq">
                        <i />
                        <i />
                        <i />
                      </span>
                    ) : (
                      String(idx + 1).padStart(2, "0")
                    )}
                  </span>
                  <span className="showcase__track-main">
                    <span className="showcase__track-title">{track.title}</span>
                    <span className="showcase__track-sub mono">
                      {track.tag} · {Math.round(track.bpm)} BPM
                    </span>
                  </span>
                  <span className="showcase__track-dur mono">
                    {formatTime(track.duration)}
                  </span>
                </button>
              </li>
            );
          })}
        </ul>
      </div>
    </figure>
  );
};

export default ShowcasePlayer;
