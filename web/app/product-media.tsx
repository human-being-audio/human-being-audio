"use client";

import Image from "next/image";
import type { MouseEvent } from "react";
import { useEffect, useRef, useState } from "react";
import { flushSync } from "react-dom";

import type { GalleryItem, ProductVideoMedia } from "../lib/media.ts";
import { dispatchPlay, onPlay } from "../lib/play-event.ts";

// The product card's picture width, shared with page.tsx's screenshot fallback.
export const CARD_SIZES =
  "(max-width: 800px) 93vw, (max-width: 1152px) 92vw, 760px";

const MEDIA_ACTIONS: readonly MediaSessionAction[] = [
  "play",
  "pause",
  "previoustrack",
  "nexttrack",
];

const ignorePlaybackError = (): void => {
  // Autoplay or decode failures are reflected by the media element itself.
};

const plainClick = (event: MouseEvent): boolean =>
  event.button === 0 &&
  !event.metaKey &&
  !event.ctrlKey &&
  !event.shiftKey &&
  !event.altKey;

const clock = (seconds: number): string => {
  const whole = Math.round(seconds);
  return `${Math.floor(whole / 60)}:${String(whole % 60).padStart(2, "0")}`;
};

// The video owns the system media controls while it plays (keyboard media keys, lock screen),
// so they stop reaching an audio deck that ShowcasePlayer registered earlier.
const claimMediaSession = (video: HTMLVideoElement, title: string): void => {
  if (!("mediaSession" in navigator)) {
    return;
  }
  try {
    navigator.mediaSession.metadata = new MediaMetadata({
      album: "Video",
      artist: "Human Being Audio",
      title,
    });
    navigator.mediaSession.setActionHandler("play", () => {
      video.play().catch(ignorePlaybackError);
    });
    navigator.mediaSession.setActionHandler("pause", () => {
      video.pause();
    });
    navigator.mediaSession.setActionHandler("previoustrack", null);
    navigator.mediaSession.setActionHandler("nexttrack", null);
  } catch {
    // MediaSession actions are optional
  }
};

export interface ProductVideoProps {
  slug: string;
  name: string;
  video: ProductVideoMedia;
}

const TIME_FRAGMENT = /^#t=(?<seconds>\d+)$/u;

const hashSeekSeconds = (duration: number): number | null => {
  const raw = TIME_FRAGMENT.exec(window.location.hash)?.groups?.seconds;
  if (raw === undefined) {
    return null;
  }
  const seconds = Number(raw);
  return seconds > 0 && seconds < duration ? seconds : null;
};

// The poster is a link to the MP4, so the demo still plays without JavaScript. With it, the
// click swaps in a <video>; nothing of the video downloads until then, and it starts with sound
// only because the visitor asked for it.
export const ProductVideo = ({ slug, name, video }: ProductVideoProps) => {
  const [started, setStarted] = useState(false);
  const videoRef = useRef<HTMLVideoElement>(null);
  const pendingSeek = useRef<number | null>(null);
  const source = `${slug}:video`;
  const mp4 =
    video.sources.find((s) => s.src.endsWith(".mp4")) ?? video.sources[0];

  useEffect(() => {
    const stopListening = onPlay((playing) => {
      if (playing !== source) {
        videoRef.current?.pause();
      }
    });
    return () => {
      stopListening();
      if (typeof navigator !== "undefined" && "mediaSession" in navigator) {
        try {
          if (navigator.mediaSession.metadata?.title === video.title) {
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
  }, [source, video.title]);

  return (
    <figure className="product-video" data-product-video={slug}>
      <div className="product-video__frame">
        {started ? (
          <video
            aria-label={video.title}
            autoPlay
            className="product-video__media"
            controls
            height={video.height}
            onLoadedMetadata={(event) => {
              if (pendingSeek.current !== null) {
                event.currentTarget.currentTime = pendingSeek.current;
                pendingSeek.current = null;
              }
            }}
            onPlay={(event) => {
              dispatchPlay(source);
              claimMediaSession(event.currentTarget, video.title);
            }}
            playsInline
            poster={video.poster}
            preload="auto"
            ref={videoRef}
            width={video.width}
          >
            {video.sources.map((s) => (
              <source key={s.src} src={s.src} type={s.type} />
            ))}
            <track
              kind="captions"
              label="English"
              src={video.captions}
              srcLang="en"
            />
          </video>
        ) : (
          <a
            aria-label={`Play the ${clock(video.seconds)} ${name} demo video, with sound`}
            className="product-video__poster"
            href={mp4?.src ?? video.poster}
            onClick={(event) => {
              if (!plainClick(event)) {
                return;
              }
              event.preventDefault();
              pendingSeek.current = hashSeekSeconds(video.seconds);
              // Mount and start the video inside the click, so Safari counts it as user-initiated.
              flushSync(() => {
                setStarted(true);
              });
              videoRef.current?.focus({ preventScroll: true });
              videoRef.current?.play().catch(ignorePlaybackError);
            }}
          >
            <Image
              alt={video.posterAlt}
              className="studio-interface product-video__media"
              fetchPriority="high"
              height={video.height}
              loading="eager"
              sizes={CARD_SIZES}
              src={video.poster}
              width={video.width}
            />
            <span aria-hidden="true" className="product-video__play">
              <svg height="28" viewBox="0 0 24 24" width="28">
                <path d="M8 5.5v13l10.5-6.5z" fill="currentColor" />
              </svg>
            </span>
            <span aria-hidden="true" className="product-video__badge mono">
              <span>{video.badge} · </span>
              {clock(video.seconds)} · sound on
            </span>
          </a>
        )}
      </div>
      <figcaption className="product-video__caption">
        {video.caption}
      </figcaption>
    </figure>
  );
};

export interface ProductGalleryProps {
  name: string;
  items: readonly GalleryItem[];
}

// Thumbnails link to the full-size files (useful without JavaScript); with it they open a
// native modal <dialog> that steps through the set with the arrow keys and closes on Escape.
export const ProductGallery = ({ name, items }: ProductGalleryProps) => {
  const dialogRef = useRef<HTMLDialogElement>(null);
  const figureRef = useRef<HTMLElement>(null);
  const pressedBackdrop = useRef(false);
  const [index, setIndex] = useState(0);
  const [open, setOpen] = useState(false);
  const item = items[index];
  const count = items.length;

  const step = (delta: number) => {
    setIndex((i) => (i + delta + count) % count);
  };

  // Start on the picture so a screen reader announces the shot rather than the first button,
  // and bind backdrop click-to-close plus arrow-key stepping while the modal <dialog> is open.
  useEffect(() => {
    const dialog = dialogRef.current;
    if (open) {
      figureRef.current?.focus({ preventScroll: true });
    }
    const onPointerDown = (event: globalThis.PointerEvent) => {
      pressedBackdrop.current = event.target === dialog;
    };
    const onClick = (event: globalThis.MouseEvent) => {
      if (pressedBackdrop.current && event.target === dialog) {
        dialog?.close();
      }
      pressedBackdrop.current = false;
    };
    const onKeyDown = (event: globalThis.KeyboardEvent) => {
      if (event.key === "ArrowRight") {
        setIndex((i) => (i + 1 + count) % count);
      } else if (event.key === "ArrowLeft") {
        setIndex((i) => (i - 1 + count) % count);
      }
    };
    if (open && dialog !== null) {
      dialog.addEventListener("pointerdown", onPointerDown);
      dialog.addEventListener("click", onClick);
      dialog.addEventListener("keydown", onKeyDown);
    }
    return () => {
      dialog?.removeEventListener("pointerdown", onPointerDown);
      dialog?.removeEventListener("click", onClick);
      dialog?.removeEventListener("keydown", onKeyDown);
    };
  }, [count, open]);

  return (
    <div className="product-gallery">
      <ul aria-label={`${name} screenshots`} className="product-gallery__grid">
        {items.map((shot, i) => (
          <li key={shot.src}>
            <a
              className="product-gallery__thumb"
              href={shot.src}
              onClick={(event) => {
                if (!plainClick(event)) {
                  return;
                }
                event.preventDefault();
                setIndex(i);
                setOpen(true);
                dialogRef.current?.showModal();
              }}
            >
              <Image
                alt={shot.alt}
                height={shot.height}
                sizes="(max-width: 40rem) 46vw, (max-width: 1152px) 24vw, 186px"
                src={shot.src}
                width={shot.width}
              />
              <span className="product-gallery__label mono">{shot.label}</span>
            </a>
          </li>
        ))}
      </ul>
      {/* The dialog has no padding, so only a press that starts and ends on the backdrop closes it. */}
      <dialog
        aria-label={`${name} screenshots`}
        className="product-lightbox"
        onClose={() => {
          setOpen(false);
        }}
        ref={dialogRef}
      >
        <div className="product-lightbox__panel">
          {open && item !== undefined && (
            <figure
              className="product-lightbox__figure"
              ref={figureRef}
              tabIndex={-1}
            >
              <Image
                alt={item.alt}
                className="product-lightbox__image"
                height={item.height}
                key={item.src}
                sizes="(max-width: 1700px) 94vw, 1600px"
                src={item.src}
                width={item.width}
              />
              <figcaption
                aria-live="polite"
                className="product-lightbox__caption"
              >
                <span className="mono">
                  {index + 1} / {items.length} · {item.label}
                </span>
                <span>{item.alt}</span>
              </figcaption>
            </figure>
          )}
          <div className="product-lightbox__controls">
            <button
              aria-label="Previous screenshot"
              className="btn"
              onClick={() => {
                step(-1);
              }}
              type="button"
            >
              ←
            </button>
            <button
              aria-label="Next screenshot"
              className="btn"
              onClick={() => {
                step(1);
              }}
              type="button"
            >
              →
            </button>
            <button
              className="btn"
              onClick={() => {
                dialogRef.current?.close();
              }}
              type="button"
            >
              Close
            </button>
          </div>
        </div>
      </dialog>
    </div>
  );
};
