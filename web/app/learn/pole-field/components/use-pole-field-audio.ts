"use client";

import { useCallback, useEffect, useRef, useState } from "react";

import { POLE_FIELD_WORKLET_CODE } from "../dsp-math.ts";
import type {
  AdaaOversampleRate,
  AdaaShaperKind,
  DipoleStage,
} from "../dsp-math.ts";

export type AudioLabId = "lab1" | "lab3" | "lab4" | "lab5";
export type AudioSourceKind = "reese" | "chord" | "drums";
export type ReadingDepth = "musician" | "both" | "engineer";

export interface SingleDipoleAudioState {
  mode: "single";
  source: AudioSourceKind;
  drive: number;
  drivePos: number;
  subLock: boolean;
  makeup: number;
  stages: readonly DipoleStage[];
}

export interface LatticeAudioState {
  mode: "lattice";
  source: AudioSourceKind;
  topology: number;
  activeStages: number;
  drive: number;
  drivePos: number;
  subLock: boolean;
  makeup: number;
  stages: readonly DipoleStage[];
}

export interface AdaaAudioState {
  mode: "adaa";
  adaaEnabled: boolean;
  adaaDrive: number;
  adaaFreq: number;
  adaaShaper: AdaaShaperKind;
  adaaOs: AdaaOversampleRate;
}

export type LabAudioState =
  | SingleDipoleAudioState
  | LatticeAudioState
  | AdaaAudioState;

export interface SharedLabProps {
  depth: ReadingDepth;
  showMusician: boolean;
  showEngineer: boolean;
  activeAudioLab: AudioLabId | null;
  toggleLabAudio: (labId: AudioLabId) => void;
  postAudioState: (labId: AudioLabId, state: LabAudioState) => void;
}

export interface PoleFieldAudioController {
  activeAudioLab: AudioLabId | null;
  audioStatus: string;
  toggleLabAudio: (labId: AudioLabId) => void;
  stopAllAudio: () => void;
  postAudioState: (labId: AudioLabId, state: LabAudioState) => void;
}

interface WebkitAudioWindow extends Window {
  webkitAudioContext?: typeof AudioContext;
}

export const getAudioContextConstructor = ():
  | typeof AudioContext
  | undefined => {
  if (typeof window.AudioContext === "function") {
    return window.AudioContext;
  }
  const webkitWindow: WebkitAudioWindow = window;
  return webkitWindow.webkitAudioContext;
};

export const closeContextQuietly = (ctx: AudioContext): void => {
  void ctx.close().catch(() => null);
};

const addWorkletModule = async (ctx: AudioContext): Promise<void> => {
  const blob = new Blob([POLE_FIELD_WORKLET_CODE], {
    type: "application/javascript",
  });
  const url = URL.createObjectURL(blob);
  try {
    await ctx.audioWorklet.addModule(url);
    URL.revokeObjectURL(url);
  } catch (error: unknown) {
    URL.revokeObjectURL(url);
    closeContextQuietly(ctx);
    throw error;
  }
};

const createAudioContext = (AudioCtx: typeof AudioContext): AudioContext => {
  try {
    return new AudioCtx({ sampleRate: 48_000 });
  } catch {
    return new AudioCtx();
  }
};

const LAB_STATUS_LABELS: Record<AudioLabId, string> = {
  lab1: "Playing Lab 1 Dipole",
  lab3: "Playing 14-Pole Lattice",
  lab4: "Playing ADAA2 Tone",
  lab5: "Playing Burg LPC Imprint",
};

/**
 * Manages the shared Web Audio / AudioWorklet instance across all interactive
 * Pole Field Field Guide labs, serialized against double-init races.
 */
export const usePoleFieldAudio = (): PoleFieldAudioController => {
  const [activeAudioLab, setActiveAudioLab] = useState<AudioLabId | null>(null);
  const [audioStatus, setAudioStatus] = useState("Idle");
  const audioCtxRef = useRef<AudioContext | null>(null);
  const workletRef = useRef<AudioWorkletNode | null>(null);
  const audioInitPromiseRef = useRef<Promise<AudioWorkletNode | null> | null>(
    null
  );
  const requestIdRef = useRef(0);
  const pendingLabRef = useRef<AudioLabId | null>(null);
  const unmountedRef = useRef(false);

  const initAudioEngine =
    useCallback(async (): Promise<AudioWorkletNode | null> => {
      const AudioCtx = getAudioContextConstructor();
      if (AudioCtx === undefined) {
        setAudioStatus("Web Audio unavailable");
        return null;
      }
      const ctx = createAudioContext(AudioCtx);
      if (typeof ctx.audioWorklet?.addModule !== "function") {
        closeContextQuietly(ctx);
        setAudioStatus("AudioWorklet unsupported");
        return null;
      }
      await addWorkletModule(ctx);
      if (unmountedRef.current) {
        closeContextQuietly(ctx);
        return null;
      }
      try {
        const node = new AudioWorkletNode(ctx, "pole-field-bench", {
          numberOfInputs: 0,
          numberOfOutputs: 1,
          outputChannelCount: [2],
        });
        node.connect(ctx.destination);
        audioCtxRef.current = ctx;
        workletRef.current = node;
        return node;
      } catch (error: unknown) {
        closeContextQuietly(ctx);
        throw error;
      }
    }, []);

  const ensureAudioEngine =
    useCallback(async (): Promise<AudioWorkletNode | null> => {
      if (unmountedRef.current) {
        return null;
      }
      if (workletRef.current !== null && audioCtxRef.current !== null) {
        if (audioCtxRef.current.state === "suspended") {
          await audioCtxRef.current.resume();
        }
        return workletRef.current;
      }
      if (audioInitPromiseRef.current !== null) {
        return await audioInitPromiseRef.current;
      }
      const init = initAudioEngine();
      audioInitPromiseRef.current = init;
      try {
        const node = await init;
        audioInitPromiseRef.current = null;
        return node;
      } catch (error: unknown) {
        audioInitPromiseRef.current = null;
        throw error;
      }
    }, [initAudioEngine]);

  const stopAllAudio = useCallback(() => {
    requestIdRef.current += 1;
    pendingLabRef.current = null;
    setActiveAudioLab(null);
    setAudioStatus("Idle");
    if (workletRef.current !== null) {
      workletRef.current.port.postMessage(
        { type: "state", playing: false },
        []
      );
    }
    if (audioCtxRef.current?.state === "running") {
      void audioCtxRef.current.suspend().catch(() => null);
    }
  }, []);

  const startLabAudio = useCallback(
    async (labId: AudioLabId): Promise<void> => {
      const reqId = requestIdRef.current + 1;
      requestIdRef.current = reqId;
      pendingLabRef.current = labId;
      try {
        const node = await ensureAudioEngine();
        if (unmountedRef.current || requestIdRef.current !== reqId) {
          if (node !== null && pendingLabRef.current === null) {
            node.port.postMessage({ type: "state", playing: false }, []);
            if (audioCtxRef.current?.state === "running") {
              void audioCtxRef.current.suspend().catch(() => null);
            }
          }
          return;
        }
        pendingLabRef.current = null;
        if (node === null) {
          return;
        }
        setActiveAudioLab(labId);
        setAudioStatus(LAB_STATUS_LABELS[labId]);
      } catch {
        if (requestIdRef.current === reqId) {
          pendingLabRef.current = null;
          setAudioStatus("Audio blocked");
        }
      }
    },
    [ensureAudioEngine]
  );

  const toggleLabAudio = useCallback(
    (labId: AudioLabId) => {
      if (activeAudioLab === labId || pendingLabRef.current === labId) {
        stopAllAudio();
        return;
      }
      void startLabAudio(labId);
    },
    [activeAudioLab, startLabAudio, stopAllAudio]
  );

  const postAudioState = useCallback(
    (labId: AudioLabId, state: LabAudioState) => {
      const node = workletRef.current;
      if (node === null || activeAudioLab !== labId) {
        return;
      }
      node.port.postMessage({ type: "state", playing: true, ...state }, []);
    },
    [activeAudioLab]
  );

  useEffect(() => {
    unmountedRef.current = false;
    return () => {
      unmountedRef.current = true;
      if (audioCtxRef.current !== null) {
        closeContextQuietly(audioCtxRef.current);
        audioCtxRef.current = null;
        workletRef.current = null;
      }
    };
  }, []);

  return {
    activeAudioLab,
    audioStatus,
    toggleLabAudio,
    stopAllAudio,
    postAudioState,
  };
};
