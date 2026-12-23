"use client";

import { startLoopOrder } from "../lib/loop-order.ts";
import type { Hearing, Levels, LoopStatus } from "../lib/loop-order.ts";

export interface AlignedLoopOptions {
  readonly context: AudioContext;
  readonly output: AudioNode;
  // Each track's file by its id. All of a loop's files are one length.
  readonly files: ReadonlyMap<string, string>;
  // Kept by the caller between plays, so a track is decoded once.
  readonly loaded: Map<string, AudioBuffer>;
  readonly onError: () => void;
  readonly onStatus: (status: LoopStatus) => void;
}

export interface AlignedLoop {
  readonly hear: (next: Hearing) => void;
  // How far through the loop it is, from 0 to 1.
  readonly phase: () => number;
  readonly stop: () => void;
}

// A level's last move on the context's clock, so the next one starts from where it has got to.
interface Fade {
  readonly at: number;
  readonly from: number;
  readonly to: number;
}

interface Voice {
  readonly gain: AudioParam;
  // When its first frame plays.
  readonly start: number;
  fade: Fade;
}

// Far enough ahead that a source is scheduled before its first frame is due.
const LEAD_SECONDS = 0.04;
const FADE_SECONDS = 0.016;

const levelAt = ({ at, from, to }: Fade, time: number): number =>
  from + (to - from) * Math.min(1, Math.max(0, (time - at) / FADE_SECONDS));

// Plays a set of loops that share one position, whenever each of them arrives (lib/loop-order.ts
// says in which order).
export const startAlignedLoop = (
  { context, files, loaded, onError, onStatus, output }: AlignedLoopOptions,
  first: Hearing
): AlignedLoop => {
  const request = new AbortController();
  const voices = new Map<string, Voice>();
  let loop: { readonly duration: number; readonly start: number } | null = null;

  const load = async (id: string): Promise<AudioBuffer> => {
    const file = files.get(id);
    if (file === undefined) {
      throw new Error(`The loop has no track ${id}`);
    }
    const response = await fetch(file, { signal: request.signal });
    if (!response.ok) {
      throw new Error(`${file} answered ${response.status}`);
    }
    return await context.decodeAudioData(await response.arrayBuffer());
  };

  const join = (id: string, buffer: AudioBuffer): void => {
    // On a whole frame, so a late track is not resampled between two of them.
    const soonest =
      Math.ceil((context.currentTime + LEAD_SECONDS) * context.sampleRate) /
      context.sampleRate;
    loop ??= { duration: buffer.duration, start: soonest };
    const source = context.createBufferSource();
    source.buffer = buffer;
    source.loop = true;
    const silent = new GainNode(context, { gain: 0 });
    source.connect(silent).connect(output);
    const { gain } = silent;
    source.start(soonest, (soonest - loop.start) % loop.duration);
    voices.set(id, { fade: { at: 0, from: 0, to: 0 }, gain, start: soonest });
  };

  const setLevels = (levels: Levels): void => {
    const now = context.currentTime;
    const starts = Object.keys(levels).map((id) => voices.get(id)?.start ?? 0);
    const at = Math.max(now, ...starts);
    // The loop's own first frame is heard whole: there is nothing before it to fade from.
    const opening = at === loop?.start;
    for (const [id, voice] of voices) {
      const { fade, gain } = voice;
      const to = levels[id] ?? 0;
      if (to !== fade.to) {
        const from = opening ? to : levelAt(fade, now);
        gain.cancelScheduledValues(now);
        gain.setValueAtTime(from, now);
        gain.setValueAtTime(from, at);
        gain.linearRampToValueAtTime(to, at + FADE_SECONDS);
        voice.fade = { at, from, to };
      }
    }
  };

  const order = startLoopOrder(
    {
      join,
      load,
      loaded,
      onError,
      onStatus,
      setLevels,
      tracks: [...files.keys()],
    },
    first
  );

  return {
    hear: order.hear,
    phase: () =>
      loop === null
        ? 0
        : (Math.max(0, context.currentTime - loop.start) / loop.duration) % 1,
    stop: () => {
      order.stop();
      request.abort();
    },
  };
};
